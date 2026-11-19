#!/usr/bin/env python3
"""Provenance sealing and verification for Phase 4A-4C, Phase 5A, and Phase 5B."""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VALIDATION_DIR = ROOT / "docs" / "validation" / "phase4"
SOURCE_MANIFEST = VALIDATION_DIR / "source-integrity.json"
RETAINED_MANIFEST = VALIDATION_DIR / "retained-sha256.json"
RETAINED_REQUIRED = (
    "source-integrity.json",
    "qualification-summary.md",
    "logs/full-release-ctest.log",
    "logs/vhdl-release-ctest.log",
    "logs/vhdl-ubsan-ctest.log",
    "logs/display-diagnostics.log",
)
BASELINE_TAG_SHA = "9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52"
FROZEN_MAIN_SHA = "eaa59d1e8deadf3c87472f0b75520dc30209f7dc"
SEALED_BASE_COMMIT = "33105740e952f2ace2f086be9154e8cbdd368c2d"

SEALED_SOURCES = tuple(
    sorted(
        (
            # Phase 4A-4C (17)
            "apps/bench/main.cpp",
            "src/bench/controls.hpp",
            "src/bench/waveform.hpp",
            "src/bench/workspace.hpp",
            "src/ipc/protocol.hpp",
            "src/sim/net.cpp",
            "src/sim/net.hpp",
            "src/trace/analyzer.cpp",
            "src/trace/analyzer.hpp",
            "src/trace/capture.cpp",
            "src/trace/capture.hpp",
            "src/trace/decoder.cpp",
            "src/trace/decoder.hpp",
            "tests/analyzer_tests.cpp",
            "tests/bench_controls.cpp",
            "tests/decoder_tests.cpp",
            "tests/phase4c_tests.cpp",
            # Phase 5A (22)
            "boards/zedboard/phase5a/guest.dts",
            "boards/zedboard/phase5a/hardware.dts",
            "cmake/Gem.cmake",
            "guest/gem/init.c",
            "guest/gem/kernel.config",
            "scripts/bootstrap_gem.py",
            "src/gem/cadence_gem.cpp",
            "src/gem/cadence_gem.hpp",
            "src/gem/gem_bus.hpp",
            "src/gem/gem_dma.hpp",
            "src/gem/gem_regs.hpp",
            "src/gem/phy_88e1512.hpp",
            "src/gem/tap_bridge.cpp",
            "src/gem/tap_bridge.hpp",
            "tests/gem/CMakeLists.txt",
            "tests/gem/integration.py",
            "tests/gem/test_gem_dma.cpp",
            "tests/gem/test_gem_platform.cpp",
            "tests/gem/test_gem_regs.cpp",
            "tests/gem/test_gem_tap.cpp",
            "tools/gem_image.py",
            "tools/gem_provenance.py",
            # Phase 5B (11)
            "cmake/Pmod.cmake",
            "include/vzlab/pmod_acl_ext_v1.h",
            "include/vzlab/pmod_oled_ext_v1.h",
            "plugins/pmod_acl/acl.c",
            "plugins/pmod_oled/oled.c",
            "src/bench/pmod_widgets.hpp",
            "src/sim/pmod_mux.hpp",
            "tests/pmod/test_pmod_acl.cpp",
            "tests/pmod/test_pmod_mux.cpp",
            "tests/pmod/test_pmod_oled.cpp",
            "tests/pmod/test_pmod_widgets.cpp",
        )
    )
)


def sha256_file(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as fh:
        while chunk := fh.read(65536):
            digest.update(chunk)
    return digest.hexdigest()


def write_json_atomic(path: Path, payload: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    encoded = json.dumps(payload, indent=2, sort_keys=True) + "\n"
    tmp_path: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(
            mode="w",
            encoding="utf-8",
            dir=path.parent,
            prefix=f".{path.name}.",
            suffix=".tmp",
            delete=False,
        ) as tmp:
            tmp_path = Path(tmp.name)
            tmp.write(encoded)
            tmp.flush()
            os.fsync(tmp.fileno())
        os.replace(tmp_path, path)
    except Exception:
        if tmp_path is not None and tmp_path.exists():
            tmp_path.unlink(missing_ok=True)
        raise


def fail(msg: str) -> int:
    print(f"FAIL: {msg}", file=sys.stderr)
    return 1


def git_rev_parse(ref: str) -> str | None:
    proc = subprocess.run(
        ["git", "-C", str(ROOT), "rev-parse", "--verify", "--quiet", ref],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    return proc.stdout.strip()


def git_blob_sha256(commit: str, rel: str) -> str | None:
    proc = subprocess.run(
        ["git", "-C", str(ROOT), "show", f"{commit}:{rel}"],
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    return hashlib.sha256(proc.stdout).hexdigest()


def cmd_seal_sources() -> int:
    hashes: dict[str, str] = {}
    missing: list[str] = []
    for rel in SEALED_SOURCES:
        target = ROOT / rel
        if not target.is_file():
            missing.append(rel)
        else:
            hashes[rel] = sha256_file(target)
    if missing:
        return fail(f"missing sealed source(s): {', '.join(missing)}")

    if (ROOT / ".git").exists() and git_rev_parse(f"{SEALED_BASE_COMMIT}^{{commit}}") == SEALED_BASE_COMMIT:
        base_mismatches: list[str] = []
        for rel in SEALED_SOURCES:
            base_hash = git_blob_sha256(SEALED_BASE_COMMIT, rel)
            if base_hash is None:
                base_mismatches.append(f"missing in {SEALED_BASE_COMMIT}: {rel}")
            elif hashes[rel] != base_hash:
                base_mismatches.append(
                    f"{rel} differs from {SEALED_BASE_COMMIT} (worktree={hashes[rel]}, base={base_hash})"
                )
        if base_mismatches:
            return fail("; ".join(base_mismatches))

    manifest = {
        "schema_version": 1,
        "baseline_tag": BASELINE_TAG_SHA,
        "frozen_main": FROZEN_MAIN_SHA,
        "sealed_base_commit": SEALED_BASE_COMMIT,
        "file_count": len(SEALED_SOURCES),
        "source_sha256": hashes,
    }
    write_json_atomic(SOURCE_MANIFEST, manifest)
    print(f"SEALED {SOURCE_MANIFEST.relative_to(ROOT)} ({len(hashes)} files)")
    return 0


def cmd_seal_retained() -> int:
    if not VALIDATION_DIR.is_dir():
        return fail(f"validation directory does not exist: {VALIDATION_DIR}")
    for required in RETAINED_REQUIRED:
        if not (VALIDATION_DIR / required).is_file():
            return fail(f"missing required validation artifact: {required}")

    hashes: dict[str, str] = {}
    for item in sorted(VALIDATION_DIR.rglob("*")):
        if not item.is_file():
            continue
        rel = item.relative_to(VALIDATION_DIR).as_posix()
        if rel == "retained-sha256.json":
            continue
        hashes[rel] = sha256_file(item)

    write_json_atomic(RETAINED_MANIFEST, hashes)
    print(f"SEALED {RETAINED_MANIFEST.relative_to(ROOT)} ({len(hashes)} artifacts)")
    return 0


def cmd_verify_sources() -> int:
    if not SOURCE_MANIFEST.is_file():
        return fail(f"missing source manifest: {SOURCE_MANIFEST}")
    try:
        data = json.loads(SOURCE_MANIFEST.read_text(encoding="utf-8"))
    except Exception as exc:
        return fail(f"cannot parse {SOURCE_MANIFEST}: {exc}")

    if not isinstance(data, dict):
        return fail("source manifest root must be a JSON object")
    if data.get("schema_version") != 1:
        return fail(f"unexpected schema_version: {data.get('schema_version')!r}")
    if data.get("baseline_tag") != BASELINE_TAG_SHA:
        return fail(
            f"baseline_tag mismatch: expected {BASELINE_TAG_SHA}, got {data.get('baseline_tag')!r}"
        )
    if data.get("frozen_main") != FROZEN_MAIN_SHA:
        return fail(
            f"frozen_main mismatch: expected {FROZEN_MAIN_SHA}, got {data.get('frozen_main')!r}"
        )
    if data.get("sealed_base_commit") != SEALED_BASE_COMMIT:
        return fail(
            f"sealed_base_commit mismatch: expected {SEALED_BASE_COMMIT}, got {data.get('sealed_base_commit')!r}"
        )

    source_sha256 = data.get("source_sha256")
    if not isinstance(source_sha256, dict):
        return fail("source_sha256 must be a JSON object")
    if data.get("file_count") != len(source_sha256):
        return fail(
            f"file_count ({data.get('file_count')!r}) != len(source_sha256) ({len(source_sha256)})"
        )

    expected_keys = set(SEALED_SOURCES)
    actual_keys = set(source_sha256.keys())
    if actual_keys != expected_keys:
        missing_keys = sorted(expected_keys - actual_keys)
        extra_keys = sorted(actual_keys - expected_keys)
        return fail(
            f"sealed source set mismatch (missing={missing_keys}, extra={extra_keys})"
        )

    errors: list[str] = []
    for rel in SEALED_SOURCES:
        expected_hash = source_sha256[rel]
        target = ROOT / rel
        if not target.is_file():
            errors.append(f"missing file: {rel}")
            continue
        actual_hash = sha256_file(target)
        if actual_hash != expected_hash:
            errors.append(
                f"hash mismatch for {rel}: expected {expected_hash}, got {actual_hash}"
            )

    if errors:
        return fail("; ".join(errors))

    print(f"PASS phase4.source-integrity ({len(SEALED_SOURCES)} files verified)")
    return 0


def cmd_verify_retained() -> int:
    if not RETAINED_MANIFEST.is_file():
        return fail(f"missing retained manifest: {RETAINED_MANIFEST}")
    try:
        data = json.loads(RETAINED_MANIFEST.read_text(encoding="utf-8"))
    except Exception as exc:
        return fail(f"cannot parse {RETAINED_MANIFEST}: {exc}")

    if not isinstance(data, dict) or not data:
        return fail("retained manifest must be a non-empty flat JSON object")
    if not all(isinstance(k, str) and isinstance(v, str) for k, v in data.items()):
        return fail("retained manifest entries must map string paths to string SHA-256 digests")

    for required in RETAINED_REQUIRED:
        if required not in data:
            return fail(f"missing required entry in retained-sha256.json: {required}")

    errors: list[str] = []
    for rel, expected_hash in sorted(data.items()):
        if rel == "retained-sha256.json":
            errors.append("retained-sha256.json must not list itself")
            continue
        candidate = (VALIDATION_DIR / rel).resolve()
        try:
            candidate.relative_to(VALIDATION_DIR.resolve())
        except ValueError:
            errors.append(f"path escapes validation directory: {rel}")
            continue
        if not candidate.is_file():
            errors.append(f"missing retained artifact: {rel}")
            continue
        actual_hash = sha256_file(candidate)
        if actual_hash != expected_hash:
            errors.append(
                f"hash mismatch for {rel}: expected {expected_hash}, got {actual_hash}"
            )

    disk_files = {
        p.relative_to(VALIDATION_DIR).as_posix()
        for p in VALIDATION_DIR.rglob("*")
        if p.is_file() and p.relative_to(VALIDATION_DIR).as_posix() != "retained-sha256.json"
    }
    extra_files = sorted(disk_files - set(data.keys()))
    if extra_files:
        errors.append(f"unlisted file(s) in {VALIDATION_DIR.relative_to(ROOT)}: {extra_files}")

    if (ROOT / ".git").exists():
        tag_sha = git_rev_parse("phase-1a-baseline^{commit}") or git_rev_parse("phase-1a-baseline")
        if tag_sha is not None and tag_sha != BASELINE_TAG_SHA:
            errors.append(
                f"phase-1a-baseline mismatch: expected {BASELINE_TAG_SHA}, got {tag_sha!r}"
            )
        for ref_label, ref_name in (
            ("main", "refs/heads/main"),
            ("origin/main", "refs/remotes/origin/main"),
        ):
            ref_sha = git_rev_parse(ref_name)
            if ref_sha is not None and ref_sha != FROZEN_MAIN_SHA:
                errors.append(
                    f"{ref_label} mismatch: expected {FROZEN_MAIN_SHA}, got {ref_sha!r}"
                )

    if errors:
        return fail("; ".join(errors))

    print(f"PASS phase4.retained-evidence ({len(data)} artifacts verified)")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "action",
        choices=["seal-sources", "seal-retained", "verify-sources", "verify-retained"],
    )
    args = parser.parse_args()
    dispatch = {
        "seal-sources": cmd_seal_sources,
        "seal-retained": cmd_seal_retained,
        "verify-sources": cmd_verify_sources,
        "verify-retained": cmd_verify_retained,
    }
    return dispatch[args.action]()


if __name__ == "__main__":
    raise SystemExit(main())

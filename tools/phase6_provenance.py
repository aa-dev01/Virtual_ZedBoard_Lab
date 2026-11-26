#!/usr/bin/env python3
"""Provenance sealing and verification for Phase 6 (M1-M4 3D ZedBoard Workbench)."""

import argparse
import hashlib
import json
import os
import subprocess
import sys
import tempfile
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]
PHASE4_SOURCE_MANIFEST = REPO_ROOT / "docs" / "validation" / "phase4" / "source-integrity.json"
PHASE6_VALIDATION_DIR = REPO_ROOT / "docs" / "validation" / "phase6"
SOURCE_MANIFEST = PHASE6_VALIDATION_DIR / "source-integrity.json"
RETAINED_MANIFEST = PHASE6_VALIDATION_DIR / "retained-sha256.json"
RETAINED_REQUIRED = (
    "source-integrity.json",
    "qualification-summary.md",
    "logs/full-release-ctest.log",
    "logs/vhdl-ubsan-ctest.log",
    "logs/gpu-screenshot-probe.log",
)
BASELINE_TAG_SHA = "9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52"
FROZEN_MAIN_SHA = "eaa59d1e8deadf3c87472f0b75520dc30209f7dc"
SEALED_BASE_COMMIT = "070aafdcd121cc15ec8f6630eda85b864fb381e4"
PHASE6_QUALIFIED_COMMIT = "0d0ac3f615684403429258c876facb78b220d44b"

PHASE6_SEALED_FILES = tuple(
    sorted(
        (
            # Phase 6 Bench3D Application (2)
            "apps/bench3d/main.cpp",
            "apps/bench3d/ui_widgets.hpp",
            # Phase 6 CMake Integration (1)
            "cmake/Bench3d.cmake",
            # Phase 6 3D Core, GL Renderer, Pmod Cards, PNG & Workspace3D (15)
            "src/bench/3d/board_model.hpp",
            "src/bench/3d/control_client.hpp",
            "src/bench/3d/gl3_procs.hpp",
            "src/bench/3d/gl_renderer.cpp",
            "src/bench/3d/gl_renderer.hpp",
            "src/bench/3d/math.hpp",
            "src/bench/3d/meshgen.hpp",
            "src/bench/3d/pmod_cards.hpp",
            "src/bench/3d/png_writer.hpp",
            "src/bench/3d/probe_mask_sync.hpp",
            "src/bench/3d/scene.hpp",
            "src/bench/3d/silkscreen.hpp",
            "src/bench/3d/theme.hpp",
            "src/bench/3d/workbench_layout.hpp",
            "src/bench/3d/workspace3d.hpp",
            # Phase 6 Companion IPC v12 & Worker Bridges (3)
            "src/ipc/board_visual.hpp",
            "src/worker/pmod_card_runtime.hpp",
            "src/worker/pmod_visual_bridge.hpp",
            # Phase 6 Tests & Verification Harnesses (5)
            "tests/bench3d/check_boundary.py",
            "tests/bench3d/cli_usage.py",
            "tests/bench3d/gl_smoke.py",
            "tests/bench3d/test_bench3d_headless.cpp",
            "tests/control/supervisor_status_order.cpp",
        )
    )
)


def sha256_bytes(payload: bytes) -> str:
    return hashlib.sha256(payload).hexdigest()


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
        ["git", "-C", str(REPO_ROOT), "rev-parse", "--verify", "--quiet", ref],
        capture_output=True,
        text=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    return proc.stdout.strip()


def git_is_ancestor(ancestor: str, descendant: str) -> bool:
    proc = subprocess.run(
        ["git", "-C", str(REPO_ROOT), "merge-base", "--is-ancestor", ancestor, descendant],
        capture_output=True,
        text=True,
        check=False,
    )
    return proc.returncode == 0


def git_cat_file_blob(commit: str, relpath: str) -> bytes | None:
    proc = subprocess.run(
        ["git", "-C", str(REPO_ROOT), "cat-file", "blob", f"{commit}:{relpath}"],
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0:
        return None
    return proc.stdout


def check_no_phase4_overlap() -> str | None:
    if not PHASE4_SOURCE_MANIFEST.is_file():
        return None
    try:
        p4_data = json.loads(PHASE4_SOURCE_MANIFEST.read_text(encoding="utf-8"))
    except Exception as exc:
        return f"cannot parse {PHASE4_SOURCE_MANIFEST}: {exc}"
    p4_sources = p4_data.get("source_sha256")
    if not isinstance(p4_sources, dict):
        return f"invalid source_sha256 in {PHASE4_SOURCE_MANIFEST}"
    overlap = sorted(set(PHASE6_SEALED_FILES) & set(p4_sources.keys()))
    if overlap:
        return f"overlap with Phase 4/5 sealed files: {overlap}"
    return None


def cmd_seal_sources() -> int:
    overlap_err = check_no_phase4_overlap()
    if overlap_err is not None:
        return fail(overlap_err)

    hashes: dict[str, str] = {}
    missing: list[str] = []
    for rel in PHASE6_SEALED_FILES:
        target = REPO_ROOT / rel
        if not target.is_file():
            missing.append(rel)
        else:
            hashes[rel] = sha256_file(target)
    if missing:
        return fail(f"missing sealed source(s): {', '.join(missing)}")

    manifest = {
        "schema_version": 1,
        "baseline_tag": BASELINE_TAG_SHA,
        "frozen_main": FROZEN_MAIN_SHA,
        "sealed_base_commit": SEALED_BASE_COMMIT,
        "file_count": len(PHASE6_SEALED_FILES),
        "source_sha256": hashes,
    }
    write_json_atomic(SOURCE_MANIFEST, manifest)
    print(f"SEALED {SOURCE_MANIFEST.relative_to(REPO_ROOT)} ({len(hashes)} files)")
    return 0


def cmd_seal_retained() -> int:
    if not PHASE6_VALIDATION_DIR.is_dir():
        return fail(f"validation directory does not exist: {PHASE6_VALIDATION_DIR}")
    for required in RETAINED_REQUIRED:
        if not (PHASE6_VALIDATION_DIR / required).is_file():
            return fail(f"missing required validation artifact: {required}")

    hashes: dict[str, str] = {}
    for item in sorted(PHASE6_VALIDATION_DIR.rglob("*")):
        if not item.is_file():
            continue
        rel = item.relative_to(PHASE6_VALIDATION_DIR).as_posix()
        if rel == "retained-sha256.json":
            continue
        hashes[rel] = sha256_file(item)

    write_json_atomic(RETAINED_MANIFEST, hashes)
    print(f"SEALED {RETAINED_MANIFEST.relative_to(REPO_ROOT)} ({len(hashes)} artifacts)")
    return 0


def cmd_verify_sources(live_tree: bool = False) -> int:
    overlap_err = check_no_phase4_overlap()
    if overlap_err is not None:
        return fail(overlap_err)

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

    expected_keys = set(PHASE6_SEALED_FILES)
    actual_keys = set(source_sha256.keys())
    if actual_keys != expected_keys:
        missing_keys = sorted(expected_keys - actual_keys)
        extra_keys = sorted(actual_keys - expected_keys)
        return fail(
            f"sealed source set mismatch (missing={missing_keys}, extra={extra_keys})"
        )

    errors: list[str] = []
    if live_tree:
        for rel in PHASE6_SEALED_FILES:
            expected_hash = source_sha256[rel]
            target = REPO_ROOT / rel
            if not target.is_file():
                errors.append(f"missing file: {rel}")
                continue
            actual_hash = sha256_file(target)
            if actual_hash != expected_hash:
                errors.append(
                    f"hash mismatch for {rel}: expected {expected_hash}, got {actual_hash}"
                )
    else:
        commit_sha = git_rev_parse(f"{PHASE6_QUALIFIED_COMMIT}^{{commit}}")
        if commit_sha != PHASE6_QUALIFIED_COMMIT:
            return fail(
                f"Phase 6 qualified commit not found in repository: {PHASE6_QUALIFIED_COMMIT}"
            )
        head_sha = git_rev_parse("HEAD^{commit}")
        if head_sha is None:
            return fail("cannot resolve HEAD commit to verify Phase 6 ancestry")
        if not git_is_ancestor(PHASE6_QUALIFIED_COMMIT, head_sha):
            return fail(
                f"HEAD ({head_sha}) is not a descendant of Phase 6 qualified commit {PHASE6_QUALIFIED_COMMIT}"
            )
        for rel in PHASE6_SEALED_FILES:
            expected_hash = source_sha256[rel]
            blob = git_cat_file_blob(PHASE6_QUALIFIED_COMMIT, rel)
            if blob is None:
                errors.append(f"missing blob at {PHASE6_QUALIFIED_COMMIT[:12]}:{rel}")
                continue
            actual_hash = sha256_bytes(blob)
            if actual_hash != expected_hash:
                errors.append(
                    f"hash mismatch for {PHASE6_QUALIFIED_COMMIT[:12]}:{rel}: "
                    f"expected {expected_hash}, got {actual_hash}"
                )

    if errors:
        return fail("; ".join(errors))

    mode_label = (
        "live-tree files verified"
        if live_tree
        else f"files verified at {PHASE6_QUALIFIED_COMMIT[:12]}"
    )
    print(f"PASS phase6.source-integrity ({len(PHASE6_SEALED_FILES)} {mode_label})")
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
        candidate = (PHASE6_VALIDATION_DIR / rel).resolve()
        try:
            candidate.relative_to(PHASE6_VALIDATION_DIR.resolve())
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
        p.relative_to(PHASE6_VALIDATION_DIR).as_posix()
        for p in PHASE6_VALIDATION_DIR.rglob("*")
        if p.is_file() and p.relative_to(PHASE6_VALIDATION_DIR).as_posix() != "retained-sha256.json"
    }
    extra_files = sorted(disk_files - set(data.keys()))
    if extra_files:
        errors.append(f"unlisted file(s) in {PHASE6_VALIDATION_DIR.relative_to(REPO_ROOT)}: {extra_files}")

    if (REPO_ROOT / ".git").exists():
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

    print(f"PASS phase6.retained-evidence ({len(data)} artifacts verified)")
    return 0


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "action",
        choices=["seal-sources", "seal-retained", "verify-sources", "verify-retained"],
    )
    parser.add_argument(
        "--live-tree",
        action="store_true",
        help="For verify-sources, hash working-tree files instead of the historical Phase 6 qualified commit",
    )
    args = parser.parse_args()
    if args.live_tree and args.action != "verify-sources":
        parser.error("--live-tree is only valid with verify-sources")
    if args.action == "verify-sources":
        return cmd_verify_sources(live_tree=args.live_tree)
    dispatch = {
        "seal-sources": cmd_seal_sources,
        "seal-retained": cmd_seal_retained,
        "verify-retained": cmd_verify_retained,
    }
    return dispatch[args.action]()


if __name__ == "__main__":
    raise SystemExit(main())

#!/usr/bin/env python3
"""Provenance sealing and verification for Phase 7 (M0a-M4c User RTL, Firmware, Pmod SSD & Virtual VGA)."""

from __future__ import annotations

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
PHASE7_VALIDATION_DIR = REPO_ROOT / "docs" / "validation" / "phase7"
SOURCE_MANIFEST = PHASE7_VALIDATION_DIR / "source-integrity.json"
RETAINED_MANIFEST = PHASE7_VALIDATION_DIR / "retained-sha256.json"
RETAINED_REQUIRED = (
    "source-integrity.json",
    "qualification-summary.md",
    "logs/full-release-ctest.log",
    "logs/vhdl-ubsan-ctest.log",
    "logs/gpu-screenshot-probe.log",
)
BASELINE_TAG_SHA = "9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52"
FROZEN_MAIN_SHA = "eaa59d1e8deadf3c87472f0b75520dc30209f7dc"
SEALED_BASE_COMMIT = "0d0ac3f615684403429258c876facb78b220d44b"
PHASE7_QUALIFIED_COMMIT: str | None = "7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a"

PHASE7_SEALED_FILES = tuple(
    sorted(
        (
            # Phase 7 Bench3D Modularized Application & UI (17)
            "apps/bench3d/app.hpp",
            "apps/bench3d/app_core.cpp",
            "apps/bench3d/app_demo.cpp",
            "apps/bench3d/app_session.cpp",
            "apps/bench3d/artifacts.cpp",
            "apps/bench3d/artifacts.hpp",
            "apps/bench3d/cli.cpp",
            "apps/bench3d/cli.hpp",
            "apps/bench3d/fonts.cpp",
            "apps/bench3d/fonts.hpp",
            "apps/bench3d/main.cpp",
            "apps/bench3d/net_meta.cpp",
            "apps/bench3d/net_meta.hpp",
            "apps/bench3d/ui_analyzer.cpp",
            "apps/bench3d/ui_inspector.cpp",
            "apps/bench3d/ui_vga.cpp",
            "apps/bench3d/ui_viewport.cpp",
            # Phase 7 CLI & PL Simulator Integration (2)
            "apps/ctl/launch_info.hpp",
            "apps/plsim/main.cpp",
            # Phase 7 CMake Build & Test Integration (10)
            "cmake/Bench3d.cmake",
            "cmake/Launch.cmake",
            "cmake/ParallelTestLimits.cmake",
            "cmake/Phase1cReceipts.cmake",
            "cmake/Phase7Provenance.cmake",
            "cmake/Phase7Ssd.cmake",
            "cmake/Phase7Vga.cmake",
            "cmake/Plugins.cmake",
            "cmake/UserFirmware.cmake",
            "cmake/UserRtl.cmake",
            # Phase 7 Bare-Metal Firmware & Linux Guest Templates (6)
            "firmware/template/example_blink.c",
            "firmware/template/link.ld",
            "firmware/template/start.S",
            "firmware/template/vzlab_bare.h",
            "guest/linux/user_boot.c",
            "guest/linux/user_init.c",
            # Phase 7 Pmod Seven-Segment Display (SSD) C11 Plugin (2)
            "include/vzlab/pmod_ssd_ext_v1.h",
            "plugins/pmod_ssd/ssd.c",
            # Phase 7 Unified Lab Launch & Tooling (5)
            "scripts/lab.py",
            "tools/phase7_provenance.py",
            "tools/user_firmware.py",
            "tools/user_rtl.py",
            "tools/zedboard_xdc.py",
            # Phase 7 Core Simulation, ARM, Model ABI, IPC, Control & Worker Bridges (29)
            "src/arm/model_abi.h",
            "src/arm/platform.cpp",
            "src/arm/platform.hpp",
            "src/arm/worker.cpp",
            "src/arm/worker.hpp",
            "src/bench/3d/control_client.hpp",
            "src/bench/3d/gl_renderer.cpp",
            "src/bench/3d/gl_renderer.hpp",
            "src/bench/3d/pmod_cards.hpp",
            "src/bench/3d/scene.hpp",
            "src/bench/3d/vga_test_pattern.hpp",
            "src/bench/3d/vga_texture.cpp",
            "src/bench/3d/vga_texture.hpp",
            "src/bench/3d/workspace3d.hpp",
            "src/control/supervisor.cpp",
            "src/ipc/board_visual.hpp",
            "src/ipc/transport.cpp",
            "src/ipc/transport.hpp",
            "src/ipc/vga_visual.hpp",
            "src/model/loader.cpp",
            "src/model/loader.hpp",
            "src/model/private_abi.h",
            "src/sim/session.cpp",
            "src/sim/session.hpp",
            "src/worker/pmod_card_runtime.hpp",
            "src/worker/pmod_visual_bridge.hpp",
            "src/worker/vga_capture.hpp",
            "src/worker/worker.cpp",
            "src/worker/worker.hpp",
            # Phase 7 Verification Suites & VGA RTL/Firmware Fixtures (25)
            "tests/bench3d/cli_usage.py",
            "tests/bench3d/gl_smoke.py",
            "tests/bench3d/test_bench3d_headless.cpp",
            "tests/launch/lifecycle.py",
            "tests/plugin_tests.cpp",
            "tests/pmod_ssd/check_symbols.py",
            "tests/pmod_ssd/test_pmod_ssd.cpp",
            "tests/smp/probe.py",
            "tests/user_firmware/test_user_firmware.py",
            "tests/user_rtl/probe.cpp",
            "tests/user_rtl/test_user_rtl.py",
            "tests/vga/fixtures/arm_fast160/arm_vga_fw.c",
            "tests/vga/fixtures/arm_fast160/arm_vga_top.v",
            "tests/vga/fixtures/vga160_div1/vga160_div1.v",
            "tests/vga/fixtures/vga160_div4/vga160_div4.v",
            "tests/vga/fixtures/vga640_div2/vga640_div2.v",
            "tests/vga/fixtures/vga640_div4/vga640_div4.v",
            "tests/vga/fixtures/vga_bars.vhd",
            "tests/vga/fixtures/vga_bars_core.v",
            "tests/vga/fixtures/vga_custom/vga_custom.v",
            "tests/vga/fixtures/vga_skew/vga_skew.v",
            "tests/vga/fixtures/zedboard_vga.xdc",
            "tests/vga/test_vga_capture.cpp",
            "tests/vga/test_vga_e2e.py",
            "tests/vga/vga_probe.cpp",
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


GIT_TIMEOUT_SECONDS = 30


class GitCommandTimeoutError(RuntimeError):
    """Raised when a Git provenance subprocess exceeds GIT_TIMEOUT_SECONDS."""


def git_rev_parse(ref: str) -> str | None:
    try:
        proc = subprocess.run(
            ["git", "-C", str(REPO_ROOT), "rev-parse", "--verify", "--quiet", ref],
            capture_output=True,
            text=True,
            check=False,
            timeout=GIT_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        raise GitCommandTimeoutError(f"git rev-parse {ref!r} timed out after {GIT_TIMEOUT_SECONDS}s") from exc
    if proc.returncode != 0:
        return None
    return proc.stdout.strip()


def git_is_ancestor(ancestor: str, descendant: str) -> bool:
    try:
        proc = subprocess.run(
            ["git", "-C", str(REPO_ROOT), "merge-base", "--is-ancestor", ancestor, descendant],
            capture_output=True,
            text=True,
            check=False,
            timeout=GIT_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        raise GitCommandTimeoutError(
            f"git merge-base --is-ancestor {ancestor!r} {descendant!r} timed out after {GIT_TIMEOUT_SECONDS}s"
        ) from exc
    return proc.returncode == 0


def git_is_shallow() -> bool:
    try:
        proc = subprocess.run(
            ["git", "-C", str(REPO_ROOT), "rev-parse", "--is-shallow-repository"],
            capture_output=True,
            text=True,
            check=False,
            timeout=GIT_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        raise GitCommandTimeoutError(
            f"git rev-parse --is-shallow-repository timed out after {GIT_TIMEOUT_SECONDS}s"
        ) from exc
    return proc.returncode == 0 and proc.stdout.strip() == "true"


def git_cat_file_blob(commit: str, relpath: str) -> bytes | None:
    try:
        proc = subprocess.run(
            ["git", "-C", str(REPO_ROOT), "cat-file", "blob", f"{commit}:{relpath}"],
            capture_output=True,
            check=False,
            timeout=GIT_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        raise GitCommandTimeoutError(
            f"git cat-file blob {commit}:{relpath} timed out after {GIT_TIMEOUT_SECONDS}s"
        ) from exc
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
    overlap = sorted(set(PHASE7_SEALED_FILES) & set(p4_sources.keys()))
    if overlap:
        return f"overlap with Phase 4/5 sealed files: {overlap}"
    return None


def cmd_seal_sources() -> int:
    overlap_err = check_no_phase4_overlap()
    if overlap_err is not None:
        return fail(overlap_err)

    hashes: dict[str, str] = {}
    missing: list[str] = []
    for rel in PHASE7_SEALED_FILES:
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
        "file_count": len(PHASE7_SEALED_FILES),
        "source_sha256": hashes,
    }
    write_json_atomic(SOURCE_MANIFEST, manifest)
    print(f"SEALED {SOURCE_MANIFEST.relative_to(REPO_ROOT)} ({len(hashes)} files)")
    return 0


def cmd_seal_retained() -> int:
    if not PHASE7_VALIDATION_DIR.is_dir():
        return fail(f"validation directory does not exist: {PHASE7_VALIDATION_DIR}")
    resolved_dir = PHASE7_VALIDATION_DIR.resolve()
    for required in RETAINED_REQUIRED:
        req_path = PHASE7_VALIDATION_DIR / required
        if not req_path.is_file():
            return fail(f"missing required validation artifact: {required}")
        try:
            req_path.resolve().relative_to(resolved_dir)
        except ValueError:
            return fail(f"required validation artifact escapes validation directory: {required}")

    hashes: dict[str, str] = {}
    for item in sorted(PHASE7_VALIDATION_DIR.rglob("*")):
        if not item.is_file():
            continue
        rel = item.relative_to(PHASE7_VALIDATION_DIR).as_posix()
        if rel == "retained-sha256.json":
            continue
        resolved_item = item.resolve()
        try:
            resolved_item.relative_to(resolved_dir)
        except ValueError:
            return fail(f"retained artifact escapes validation directory: {rel}")
        hashes[rel] = sha256_file(resolved_item)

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

    expected_keys = set(PHASE7_SEALED_FILES)
    actual_keys = set(source_sha256.keys())
    if actual_keys != expected_keys:
        missing_keys = sorted(expected_keys - actual_keys)
        extra_keys = sorted(actual_keys - expected_keys)
        return fail(
            f"sealed source set mismatch (missing={missing_keys}, extra={extra_keys})"
        )

    errors: list[str] = []
    use_live_tree = live_tree or PHASE7_QUALIFIED_COMMIT is None
    if use_live_tree:
        for rel in PHASE7_SEALED_FILES:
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
        assert PHASE7_QUALIFIED_COMMIT is not None
        commit_sha = git_rev_parse(f"{PHASE7_QUALIFIED_COMMIT}^{{commit}}")
        if commit_sha != PHASE7_QUALIFIED_COMMIT:
            return fail(
                f"Phase 7 qualified commit not found in repository: {PHASE7_QUALIFIED_COMMIT}"
            )
        head_sha = git_rev_parse("HEAD^{commit}")
        if head_sha is None:
            return fail("cannot resolve HEAD commit to verify Phase 7 ancestry")
        if not git_is_ancestor(PHASE7_QUALIFIED_COMMIT, head_sha):
            return fail(
                f"HEAD ({head_sha}) is not a descendant of Phase 7 qualified commit {PHASE7_QUALIFIED_COMMIT}"
            )
        for rel in PHASE7_SEALED_FILES:
            expected_hash = source_sha256[rel]
            blob = git_cat_file_blob(PHASE7_QUALIFIED_COMMIT, rel)
            if blob is None:
                errors.append(f"missing blob at {PHASE7_QUALIFIED_COMMIT[:12]}:{rel}")
                continue
            actual_hash = sha256_bytes(blob)
            if actual_hash != expected_hash:
                errors.append(
                    f"hash mismatch for {PHASE7_QUALIFIED_COMMIT[:12]}:{rel}: "
                    f"expected {expected_hash}, got {actual_hash}"
                )

    if errors:
        return fail("; ".join(errors))

    mode_label = (
        "live-tree files verified"
        if use_live_tree
        else f"files verified at {PHASE7_QUALIFIED_COMMIT[:12]}"
    )
    print(f"PASS phase7.source-integrity ({len(PHASE7_SEALED_FILES)} {mode_label})")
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
        candidate = (PHASE7_VALIDATION_DIR / rel).resolve()
        try:
            candidate.relative_to(PHASE7_VALIDATION_DIR.resolve())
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
        p.relative_to(PHASE7_VALIDATION_DIR).as_posix()
        for p in PHASE7_VALIDATION_DIR.rglob("*")
        if p.is_file() and p.relative_to(PHASE7_VALIDATION_DIR).as_posix() != "retained-sha256.json"
    }
    extra_files = sorted(disk_files - set(data.keys()))
    if extra_files:
        errors.append(f"unlisted file(s) in {PHASE7_VALIDATION_DIR.relative_to(REPO_ROOT)}: {extra_files}")

    root_notes: list[str] = []
    if (REPO_ROOT / ".git").exists():
        shallow = git_is_shallow()
        verified_roots: list[str] = []
        missing_roots: list[str] = []

        tag_sha = git_rev_parse("phase-1a-baseline^{commit}") or git_rev_parse("phase-1a-baseline")
        if tag_sha is None:
            if not shallow:
                errors.append("missing required immutable root tag: phase-1a-baseline")
            else:
                missing_roots.append("phase-1a-baseline")
        elif tag_sha != BASELINE_TAG_SHA:
            errors.append(
                f"phase-1a-baseline mismatch: expected {BASELINE_TAG_SHA}, got {tag_sha!r}"
            )
        else:
            verified_roots.append("phase-1a-baseline")

        main_resolved = False
        for ref_label, ref_name in (
            ("main", "refs/heads/main"),
            ("origin/main", "refs/remotes/origin/main"),
        ):
            ref_sha = git_rev_parse(ref_name)
            if ref_sha is not None:
                main_resolved = True
                if ref_sha != FROZEN_MAIN_SHA:
                    errors.append(
                        f"{ref_label} mismatch: expected {FROZEN_MAIN_SHA}, got {ref_sha!r}"
                    )
                else:
                    verified_roots.append(ref_label)
        if not main_resolved:
            if not shallow:
                errors.append("missing required frozen main ref (main or origin/main)")
            else:
                missing_roots.append("main/origin/main")

        if verified_roots:
            root_notes.append(f"roots verified: {', '.join(verified_roots)}")
        if missing_roots:
            root_notes.append(f"roots unverified (shallow): {', '.join(missing_roots)}")
    else:
        root_notes.append("roots unverified (no .git)")

    if errors:
        return fail("; ".join(errors))

    notes_suffix = f"; {'; '.join(root_notes)}" if root_notes else ""
    print(f"PASS phase7.retained-evidence ({len(data)} artifacts verified{notes_suffix})")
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
        help="For verify-sources, hash working-tree files instead of the historical Phase 7 qualified commit",
    )
    args = parser.parse_args()
    if args.live_tree and args.action != "verify-sources":
        parser.error("--live-tree is only valid with verify-sources")
    try:
        if args.action == "verify-sources":
            return cmd_verify_sources(live_tree=args.live_tree)
        dispatch = {
            "seal-sources": cmd_seal_sources,
            "seal-retained": cmd_seal_retained,
            "verify-retained": cmd_verify_retained,
        }
        return dispatch[args.action]()
    except GitCommandTimeoutError as exc:
        return fail(str(exc))


if __name__ == "__main__":
    raise SystemExit(main())

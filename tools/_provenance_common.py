#!/usr/bin/env python3
"""Shared hardened provenance sealing & verification engine for Phase 4, 6, and 7."""
from __future__ import annotations

import argparse
from dataclasses import dataclass
import json
from pathlib import Path
import subprocess
import sys

from _build_common import ROOT, sha256_bytes, sha256_file, write_json_atomic

BASELINE_TAG_SHA = "9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52"
FROZEN_MAIN_SHA = "eaa59d1e8deadf3c87472f0b75520dc30209f7dc"
PHASE4_SOURCE_MANIFEST = ROOT / "docs" / "validation" / "phase4" / "source-integrity.json"
GIT_TIMEOUT_SECONDS = 30


class GitCommandTimeoutError(RuntimeError):
    """Raised when a Git provenance subprocess exceeds GIT_TIMEOUT_SECONDS."""


@dataclass(frozen=True)
class ProvenanceSpec:
    phase: str
    description: str
    validation_dir: Path
    retained_required: tuple[str, ...]
    sealed_base_commit: str
    sealed_files: tuple[str, ...]
    qualified_commit: str | None = None
    supports_live_tree: bool = False
    check_phase4_overlap: bool = False
    verify_base_on_seal: bool = False
    strict_shallow_roots: bool = True

    @property
    def source_manifest(self) -> Path:
        return self.validation_dir / "source-integrity.json"

    @property
    def retained_manifest(self) -> Path:
        return self.validation_dir / "retained-sha256.json"


def _fail(msg: str) -> int:
    print(f"FAIL: {msg}", file=sys.stderr)
    return 1


def _git_run(args: list[str], *, text: bool = True) -> subprocess.CompletedProcess:
    try:
        return subprocess.run(
            ["git", "-C", str(ROOT), *args],
            capture_output=True,
            text=text,
            check=False,
            timeout=GIT_TIMEOUT_SECONDS,
        )
    except subprocess.TimeoutExpired as exc:
        raise GitCommandTimeoutError(
            f"git {' '.join(args)} timed out after {GIT_TIMEOUT_SECONDS}s"
        ) from exc


def git_rev_parse(ref: str) -> str | None:
    proc = _git_run(["rev-parse", "--verify", "--quiet", ref])
    return proc.stdout.strip() if proc.returncode == 0 else None


def git_is_ancestor(ancestor: str, descendant: str) -> bool:
    return _git_run(["merge-base", "--is-ancestor", ancestor, descendant]).returncode == 0


def git_is_shallow() -> bool:
    proc = _git_run(["rev-parse", "--is-shallow-repository"])
    return proc.returncode == 0 and proc.stdout.strip() == "true"


def git_cat_file_blob(commit: str, relpath: str) -> bytes | None:
    proc = _git_run(["cat-file", "blob", f"{commit}:{relpath}"], text=False)
    return proc.stdout if proc.returncode == 0 else None


def _check_no_phase4_overlap(spec: ProvenanceSpec) -> str | None:
    if not spec.check_phase4_overlap or not PHASE4_SOURCE_MANIFEST.is_file():
        return None
    try:
        p4_data = json.loads(PHASE4_SOURCE_MANIFEST.read_text(encoding="utf-8"))
    except Exception as exc:
        return f"cannot parse {PHASE4_SOURCE_MANIFEST}: {exc}"
    p4_sources = p4_data.get("source_sha256")
    if not isinstance(p4_sources, dict):
        return f"invalid source_sha256 in {PHASE4_SOURCE_MANIFEST}"
    overlap = sorted(set(spec.sealed_files) & set(p4_sources.keys()))
    if overlap:
        return f"overlap with Phase 4/5 sealed files: {overlap}"
    return None


def _is_confined(candidate: Path, root_resolved: Path) -> bool:
    try:
        candidate.resolve().relative_to(root_resolved)
        return True
    except ValueError:
        return False


def cmd_seal_sources(spec: ProvenanceSpec) -> int:
    overlap_err = _check_no_phase4_overlap(spec)
    if overlap_err is not None:
        return _fail(overlap_err)

    hashes: dict[str, str] = {}
    missing: list[str] = []
    for rel in spec.sealed_files:
        target = ROOT / rel
        if not target.is_file():
            missing.append(rel)
        else:
            hashes[rel] = sha256_file(target)
    if missing:
        return _fail(f"missing sealed source(s): {', '.join(missing)}")

    if (
        spec.verify_base_on_seal
        and (ROOT / ".git").exists()
        and git_rev_parse(f"{spec.sealed_base_commit}^{{commit}}") == spec.sealed_base_commit
    ):
        base_mismatches: list[str] = []
        for rel in spec.sealed_files:
            blob = git_cat_file_blob(spec.sealed_base_commit, rel)
            if blob is None:
                base_mismatches.append(f"missing in {spec.sealed_base_commit}: {rel}")
            else:
                base_hash = sha256_bytes(blob)
                if hashes[rel] != base_hash:
                    base_mismatches.append(
                        f"{rel} differs from {spec.sealed_base_commit} "
                        f"(worktree={hashes[rel]}, base={base_hash})"
                    )
        if base_mismatches:
            return _fail("; ".join(base_mismatches))

    manifest = {
        "schema_version": 1,
        "baseline_tag": BASELINE_TAG_SHA,
        "frozen_main": FROZEN_MAIN_SHA,
        "sealed_base_commit": spec.sealed_base_commit,
        "file_count": len(spec.sealed_files),
        "source_sha256": hashes,
    }
    write_json_atomic(spec.source_manifest, manifest)
    print(f"SEALED {spec.source_manifest.relative_to(ROOT)} ({len(hashes)} files)")
    return 0


def cmd_seal_retained(spec: ProvenanceSpec) -> int:
    if not spec.validation_dir.is_dir():
        return _fail(f"validation directory does not exist: {spec.validation_dir}")
    resolved_dir = spec.validation_dir.resolve()
    for required in spec.retained_required:
        req_path = spec.validation_dir / required
        if not req_path.is_file():
            return _fail(f"missing required validation artifact: {required}")
        if not _is_confined(req_path, resolved_dir):
            return _fail(f"required validation artifact escapes validation directory: {required}")

    hashes: dict[str, str] = {}
    for item in sorted(spec.validation_dir.rglob("*")):
        if not item.is_file():
            continue
        rel = item.relative_to(spec.validation_dir).as_posix()
        if rel == "retained-sha256.json":
            continue
        if not _is_confined(item, resolved_dir):
            return _fail(f"retained artifact escapes validation directory: {rel}")
        hashes[rel] = sha256_file(item.resolve())

    write_json_atomic(spec.retained_manifest, hashes)
    print(f"SEALED {spec.retained_manifest.relative_to(ROOT)} ({len(hashes)} artifacts)")
    return 0


def cmd_verify_sources(spec: ProvenanceSpec, *, live_tree: bool = False) -> int:
    overlap_err = _check_no_phase4_overlap(spec)
    if overlap_err is not None:
        return _fail(overlap_err)

    if not spec.source_manifest.is_file():
        return _fail(f"missing source manifest: {spec.source_manifest}")
    try:
        data = json.loads(spec.source_manifest.read_text(encoding="utf-8"))
    except Exception as exc:
        return _fail(f"cannot parse {spec.source_manifest}: {exc}")

    if not isinstance(data, dict):
        return _fail("source manifest root must be a JSON object")
    for key, expected in (
        ("schema_version", 1),
        ("baseline_tag", BASELINE_TAG_SHA),
        ("frozen_main", FROZEN_MAIN_SHA),
        ("sealed_base_commit", spec.sealed_base_commit),
    ):
        if data.get(key) != expected:
            return _fail(f"{key} mismatch: expected {expected!r}, got {data.get(key)!r}")

    source_sha256 = data.get("source_sha256")
    if not isinstance(source_sha256, dict):
        return _fail("source_sha256 must be a JSON object")
    if data.get("file_count") != len(source_sha256):
        return _fail(
            f"file_count ({data.get('file_count')!r}) != len(source_sha256) ({len(source_sha256)})"
        )

    expected_keys = set(spec.sealed_files)
    actual_keys = set(source_sha256.keys())
    if actual_keys != expected_keys:
        return _fail(
            f"sealed source set mismatch (missing={sorted(expected_keys - actual_keys)}, "
            f"extra={sorted(actual_keys - expected_keys)})"
        )

    errors: list[str] = []
    use_live = live_tree or spec.qualified_commit is None
    if use_live:
        for rel in spec.sealed_files:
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
    else:
        qcommit = spec.qualified_commit
        if qcommit is None:
            return _fail("qualified_commit is unset")
        if git_rev_parse(f"{qcommit}^{{commit}}") != qcommit:
            return _fail(f"{spec.phase} qualified commit not found in repository: {qcommit}")
        head_sha = git_rev_parse("HEAD^{commit}")
        if head_sha is None:
            return _fail(f"cannot resolve HEAD commit to verify {spec.phase} ancestry")
        if not git_is_ancestor(qcommit, head_sha):
            return _fail(
                f"HEAD ({head_sha}) is not a descendant of {spec.phase} qualified commit {qcommit}"
            )
        for rel in spec.sealed_files:
            expected_hash = source_sha256[rel]
            blob = git_cat_file_blob(qcommit, rel)
            if blob is None:
                errors.append(f"missing blob at {qcommit[:12]}:{rel}")
                continue
            actual_hash = sha256_bytes(blob)
            if actual_hash != expected_hash:
                errors.append(
                    f"hash mismatch for {qcommit[:12]}:{rel}: "
                    f"expected {expected_hash}, got {actual_hash}"
                )

    if errors:
        return _fail("; ".join(errors))

    if spec.qualified_commit is None and not spec.supports_live_tree:
        label = "files verified"
    elif use_live:
        label = "live-tree files verified"
    else:
        label = f"files verified at {spec.qualified_commit[:12]}"
    print(f"PASS {spec.phase}.source-integrity ({len(spec.sealed_files)} {label})")
    return 0


def cmd_verify_retained(spec: ProvenanceSpec) -> int:
    if not spec.retained_manifest.is_file():
        return _fail(f"missing retained manifest: {spec.retained_manifest}")
    try:
        data = json.loads(spec.retained_manifest.read_text(encoding="utf-8"))
    except Exception as exc:
        return _fail(f"cannot parse {spec.retained_manifest}: {exc}")

    if not isinstance(data, dict) or not data:
        return _fail("retained manifest must be a non-empty flat JSON object")
    if not all(isinstance(k, str) and isinstance(v, str) for k, v in data.items()):
        return _fail("retained manifest entries must map string paths to string SHA-256 digests")

    for required in spec.retained_required:
        if required not in data:
            return _fail(f"missing required entry in retained-sha256.json: {required}")

    resolved_dir = spec.validation_dir.resolve()
    errors: list[str] = []
    for rel, expected_hash in sorted(data.items()):
        if rel == "retained-sha256.json":
            errors.append("retained-sha256.json must not list itself")
            continue
        candidate = (spec.validation_dir / rel).resolve()
        if not _is_confined(candidate, resolved_dir):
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
        p.relative_to(spec.validation_dir).as_posix()
        for p in spec.validation_dir.rglob("*")
        if p.is_file() and p.relative_to(spec.validation_dir).as_posix() != "retained-sha256.json"
    }
    extra_files = sorted(disk_files - set(data.keys()))
    if extra_files:
        errors.append(
            f"unlisted file(s) in {spec.validation_dir.relative_to(ROOT)}: {extra_files}"
        )

    root_notes: list[str] = []
    if (ROOT / ".git").exists():
        shallow = git_is_shallow()
        verified_roots: list[str] = []
        missing_roots: list[str] = []

        tag_sha = git_rev_parse("phase-1a-baseline^{commit}") or git_rev_parse("phase-1a-baseline")
        if tag_sha is None:
            if spec.strict_shallow_roots and not shallow:
                errors.append("missing required immutable root tag: phase-1a-baseline")
            elif spec.strict_shallow_roots:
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
        if not main_resolved and spec.strict_shallow_roots:
            if not shallow:
                errors.append("missing required frozen main ref (main or origin/main)")
            else:
                missing_roots.append("main/origin/main")

        if verified_roots:
            root_notes.append(f"roots verified: {', '.join(verified_roots)}")
        if missing_roots:
            root_notes.append(f"roots unverified (shallow): {', '.join(missing_roots)}")
    elif spec.strict_shallow_roots:
        root_notes.append("roots unverified (no .git)")

    if errors:
        return _fail("; ".join(errors))

    notes_suffix = f"; {'; '.join(root_notes)}" if root_notes else ""
    print(f"PASS {spec.phase}.retained-evidence ({len(data)} artifacts verified{notes_suffix})")
    return 0


def run_provenance_cli(spec: ProvenanceSpec, argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=spec.description)
    parser.add_argument(
        "action",
        choices=["seal-sources", "seal-retained", "verify-sources", "verify-retained"],
    )
    if spec.supports_live_tree:
        parser.add_argument(
            "--live-tree",
            action="store_true",
            help=f"For verify-sources, hash working-tree files instead of the historical {spec.phase} qualified commit",
        )
    args = parser.parse_args(argv)
    live_tree = getattr(args, "live_tree", False)
    if live_tree and args.action != "verify-sources":
        parser.error("--live-tree is only valid with verify-sources")
    try:
        if args.action == "verify-sources":
            return cmd_verify_sources(spec, live_tree=live_tree)
        if args.action == "seal-sources":
            return cmd_seal_sources(spec)
        if args.action == "seal-retained":
            return cmd_seal_retained(spec)
        return cmd_verify_retained(spec)
    except GitCommandTimeoutError as exc:
        return _fail(str(exc))

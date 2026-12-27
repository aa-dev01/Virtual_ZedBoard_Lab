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
PHASE4_SOURCE_MANIFEST = ROOT / "docs/validation/phase4/source-integrity.json"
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
        return subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True, text=text, check=False, timeout=GIT_TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired as exc:
        raise GitCommandTimeoutError(f"git {' '.join(args)} timed out after {GIT_TIMEOUT_SECONDS}s") from exc


def git_rev_parse(ref: str) -> str | None:
    p = _git_run(["rev-parse", "--verify", "--quiet", ref])
    return p.stdout.strip() if p.returncode == 0 else None


def git_is_ancestor(ancestor: str, descendant: str) -> bool:
    return _git_run(["merge-base", "--is-ancestor", ancestor, descendant]).returncode == 0


def git_is_shallow() -> bool:
    p = _git_run(["rev-parse", "--is-shallow-repository"])
    return p.returncode == 0 and p.stdout.strip() == "true"


def git_cat_file_blob(commit: str, relpath: str) -> bytes | None:
    p = _git_run(["cat-file", "blob", f"{commit}:{relpath}"], text=False)
    return p.stdout if p.returncode == 0 else None


def _check_no_phase4_overlap(spec: ProvenanceSpec) -> str | None:
    if not spec.check_phase4_overlap or not PHASE4_SOURCE_MANIFEST.is_file():
        return None
    try:
        p4_sources = json.loads(PHASE4_SOURCE_MANIFEST.read_text(encoding="utf-8")).get("source_sha256")
    except Exception as exc:
        return f"cannot parse {PHASE4_SOURCE_MANIFEST}: {exc}"
    if not isinstance(p4_sources, dict):
        return f"invalid source_sha256 in {PHASE4_SOURCE_MANIFEST}"
    if overlap := sorted(set(spec.sealed_files) & set(p4_sources)):
        return f"overlap with Phase 4/5 sealed files: {overlap}"
    return None


def _is_confined(candidate: Path, root_resolved: Path) -> bool:
    return candidate.resolve().is_relative_to(root_resolved)


def cmd_seal_sources(spec: ProvenanceSpec) -> int:
    if (err := _check_no_phase4_overlap(spec)) is not None:
        return _fail(err)
    missing = [rel for rel in spec.sealed_files if not (ROOT / rel).is_file()]
    if missing:
        return _fail(f"missing sealed source(s): {', '.join(missing)}")
    hashes = {rel: sha256_file(ROOT / rel) for rel in spec.sealed_files}
    if (spec.verify_base_on_seal and (ROOT / ".git").exists()
            and git_rev_parse(f"{spec.sealed_base_commit}^{{commit}}") == spec.sealed_base_commit):
        mismatches = []
        for rel in spec.sealed_files:
            blob = git_cat_file_blob(spec.sealed_base_commit, rel)
            if blob is None:
                mismatches.append(f"missing in {spec.sealed_base_commit}: {rel}")
            elif (bh := sha256_bytes(blob)) != hashes[rel]:
                mismatches.append(f"{rel} differs from {spec.sealed_base_commit} (worktree={hashes[rel]}, base={bh})")
        if mismatches:
            return _fail("; ".join(mismatches))
    manifest = {
        "schema_version": 1, "baseline_tag": BASELINE_TAG_SHA, "frozen_main": FROZEN_MAIN_SHA,
        "sealed_base_commit": spec.sealed_base_commit, "file_count": len(spec.sealed_files), "source_sha256": hashes,
    }
    write_json_atomic(spec.source_manifest, manifest)
    print(f"SEALED {spec.source_manifest.relative_to(ROOT)} ({len(hashes)} files)")
    return 0


def cmd_seal_retained(spec: ProvenanceSpec) -> int:
    if not spec.validation_dir.is_dir():
        return _fail(f"validation directory does not exist: {spec.validation_dir}")
    resolved_dir = spec.validation_dir.resolve()
    for req in spec.retained_required:
        rp = spec.validation_dir / req
        if not rp.is_file():
            return _fail(f"missing required validation artifact: {req}")
        if not _is_confined(rp, resolved_dir):
            return _fail(f"required validation artifact escapes validation directory: {req}")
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
    if (err := _check_no_phase4_overlap(spec)) is not None:
        return _fail(err)
    if not spec.source_manifest.is_file():
        return _fail(f"missing source manifest: {spec.source_manifest}")
    try:
        data = json.loads(spec.source_manifest.read_text(encoding="utf-8"))
    except Exception as exc:
        return _fail(f"cannot parse {spec.source_manifest}: {exc}")
    if not isinstance(data, dict):
        return _fail("source manifest root must be a JSON object")
    for k, exp in (("schema_version", 1), ("baseline_tag", BASELINE_TAG_SHA),
                   ("frozen_main", FROZEN_MAIN_SHA), ("sealed_base_commit", spec.sealed_base_commit)):
        if data.get(k) != exp:
            return _fail(f"{k} mismatch: expected {exp!r}, got {data.get(k)!r}")
    src_sha = data.get("source_sha256")
    if not isinstance(src_sha, dict):
        return _fail("source_sha256 must be a JSON object")
    if data.get("file_count") != len(src_sha):
        return _fail(f"file_count ({data.get('file_count')!r}) != len(source_sha256) ({len(src_sha)})")
    exp_keys, act_keys = set(spec.sealed_files), set(src_sha)
    if act_keys != exp_keys:
        return _fail(f"sealed source set mismatch (missing={sorted(exp_keys - act_keys)}, extra={sorted(act_keys - exp_keys)})")

    errors: list[str] = []
    use_live = live_tree or spec.qualified_commit is None
    if use_live:
        for rel in spec.sealed_files:
            target = ROOT / rel
            if not target.is_file():
                errors.append(f"missing file: {rel}")
            elif (actual := sha256_file(target)) != src_sha[rel]:
                errors.append(f"hash mismatch for {rel}: expected {src_sha[rel]}, got {actual}")
    else:
        qcommit = spec.qualified_commit
        assert qcommit is not None
        if git_rev_parse(f"{qcommit}^{{commit}}") != qcommit:
            return _fail(f"{spec.phase} qualified commit not found in repository: {qcommit}")
        head_sha = git_rev_parse("HEAD^{commit}")
        if head_sha is None:
            return _fail(f"cannot resolve HEAD commit to verify {spec.phase} ancestry")
        if not git_is_ancestor(qcommit, head_sha):
            return _fail(f"HEAD ({head_sha}) is not a descendant of {spec.phase} qualified commit {qcommit}")
        for rel in spec.sealed_files:
            blob = git_cat_file_blob(qcommit, rel)
            if blob is None:
                errors.append(f"missing blob at {qcommit[:12]}:{rel}")
            elif (actual := sha256_bytes(blob)) != src_sha[rel]:
                errors.append(f"hash mismatch for {qcommit[:12]}:{rel}: expected {src_sha[rel]}, got {actual}")
    if errors:
        return _fail("; ".join(errors))
    label = ("files verified" if spec.qualified_commit is None and not spec.supports_live_tree
             else "live-tree files verified" if use_live
             else f"files verified at {spec.qualified_commit[:12]}")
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
    for req in spec.retained_required:
        if req not in data:
            return _fail(f"missing required entry in retained-sha256.json: {req}")

    resolved_dir = spec.validation_dir.resolve()
    errors: list[str] = []
    for rel, expected_hash in sorted(data.items()):
        if rel == "retained-sha256.json":
            errors.append("retained-sha256.json must not list itself")
            continue
        cand = (spec.validation_dir / rel).resolve()
        if not _is_confined(cand, resolved_dir):
            errors.append(f"path escapes validation directory: {rel}")
        elif not cand.is_file():
            errors.append(f"missing retained artifact: {rel}")
        elif (actual := sha256_file(cand)) != expected_hash:
            errors.append(f"hash mismatch for {rel}: expected {expected_hash}, got {actual}")
    disk_files = {p.relative_to(spec.validation_dir).as_posix()
                  for p in spec.validation_dir.rglob("*") if p.is_file()} - {"retained-sha256.json"}
    if extra := sorted(disk_files - set(data)):
        errors.append(f"unlisted file(s) in {spec.validation_dir.relative_to(ROOT)}: {extra}")

    root_notes: list[str] = []
    if (ROOT / ".git").exists():
        shallow, verified, missing = git_is_shallow(), [], []
        tag_sha = git_rev_parse("phase-1a-baseline^{commit}") or git_rev_parse("phase-1a-baseline")
        if tag_sha is None:
            if spec.strict_shallow_roots:
                (missing if shallow else errors).append("phase-1a-baseline" if shallow else "missing required immutable root tag: phase-1a-baseline")
        elif tag_sha != BASELINE_TAG_SHA:
            errors.append(f"phase-1a-baseline mismatch: expected {BASELINE_TAG_SHA}, got {tag_sha!r}")
        else:
            verified.append("phase-1a-baseline")
        main_ok = False
        for lbl, ref in (("main", "refs/heads/main"), ("origin/main", "refs/remotes/origin/main")):
            if (rsha := git_rev_parse(ref)) is not None:
                main_ok = True
                if rsha != FROZEN_MAIN_SHA:
                    errors.append(f"{lbl} mismatch: expected {FROZEN_MAIN_SHA}, got {rsha!r}")
                else:
                    verified.append(lbl)
        if not main_ok and spec.strict_shallow_roots:
            (missing if shallow else errors).append("main/origin/main" if shallow else "missing required frozen main ref (main or origin/main)")
        if verified:
            root_notes.append(f"roots verified: {', '.join(verified)}")
        if missing:
            root_notes.append(f"roots unverified (shallow): {', '.join(missing)}")
    elif spec.strict_shallow_roots:
        root_notes.append("roots unverified (no .git)")

    if errors:
        return _fail("; ".join(errors))
    suffix = f"; {'; '.join(root_notes)}" if root_notes else ""
    print(f"PASS {spec.phase}.retained-evidence ({len(data)} artifacts verified{suffix})")
    return 0


def run_provenance_cli(spec: ProvenanceSpec, argv: list[str] | None = None) -> int:
    p = argparse.ArgumentParser(description=spec.description)
    p.add_argument("action", choices=["seal-sources", "seal-retained", "verify-sources", "verify-retained"])
    if spec.supports_live_tree:
        p.add_argument("--live-tree", action="store_true",
                       help=f"For verify-sources, hash working-tree files instead of the historical {spec.phase} qualified commit")
    args = p.parse_args(argv)
    live = getattr(args, "live_tree", False)
    if live and args.action != "verify-sources":
        p.error("--live-tree is only valid with verify-sources")
    try:
        actions = {
            "verify-sources": lambda: cmd_verify_sources(spec, live_tree=live),
            "seal-sources": lambda: cmd_seal_sources(spec),
            "seal-retained": lambda: cmd_seal_retained(spec),
            "verify-retained": lambda: cmd_verify_retained(spec),
        }
        return actions[args.action]()
    except GitCommandTimeoutError as exc:
        return _fail(str(exc))

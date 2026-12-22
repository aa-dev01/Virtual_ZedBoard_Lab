#!/usr/bin/env python3
"""Seal and verify the retained source and evidence manifests of qualified phases."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from typing import NamedTuple

ROOT = Path(__file__).resolve().parents[1]
ROOTS = {
    "phase-1a-baseline": "9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52",
    "main": "eaa59d1e8deadf3c87472f0b75520dc30209f7dc",
}
GIT_TIMEOUT_SECONDS = 30


class Phase(NamedTuple):
    source_manifest: str  # SHA-256 of source-integrity.json: pins its file set, base commit and hashes
    retained_manifest: str  # SHA-256 of retained-sha256.json: pins the evidence set and hashes
    commit: str | None  # qualified commit whose blobs must match; None checks the working tree


PHASES = {
    "4": Phase("c33cb5efd84efff5d6e0b8f1dc3008c2a2f84fa1ebb6b228096130e7cb1f16e4", "9e5aa2522d6ab281a7b52b8cdcaf47f26bdccac9d7719c5f649d5e54198e67b6", None),
    "6": Phase("03d6839f205b219c78fceaf993ef52a1419166b78bb530721f29c18d96fad98d", "f258348d00852b23ec68bf880fbe96abe9dd0948086c976e239e12e19599787c", "0d0ac3f615684403429258c876facb78b220d44b"),
    "7": Phase("973e1389858ddc6810777a06cac165e583ff43f20f5bf2fbb82a3cb85b6e6acc", "cebf35b7b3d5f734606c8607d7ccd83b40c9a059ed36b9dee9132aee9997b7fe", "7a1ce32ed319dd5c251a2de7ceeb2ad32b5b7d6a"),
}


class ProvenanceError(RuntimeError):
    pass


def sha256(payload: bytes) -> str:
    return hashlib.sha256(payload).hexdigest()


def git(*args: str) -> bytes | None:
    """Output of a Git query, or None when Git reports failure."""
    try:
        proc = subprocess.run(["git", "-C", str(ROOT), *args], capture_output=True,
                              check=False, timeout=GIT_TIMEOUT_SECONDS)
    except subprocess.TimeoutExpired as exc:
        raise ProvenanceError(f"git {args[0]} timed out after {GIT_TIMEOUT_SECONDS}s") from exc
    return proc.stdout if proc.returncode == 0 else None


def rev_parse(ref: str) -> str | None:
    out = git("rev-parse", "--verify", "--quiet", f"{ref}^{{commit}}")
    return out.decode().strip() if out else None


def evidence_dir(phase: str) -> Path:
    return ROOT / "docs" / "validation" / f"phase{phase}"


def load_pinned(path: Path, pin: str) -> dict:
    if not path.is_file():
        raise ProvenanceError(f"missing manifest: {path}")
    payload = path.read_bytes()
    if sha256(payload) != pin:
        raise ProvenanceError(f"{path.relative_to(ROOT)} does not match its pinned digest: "
                              f"expected {pin}, got {sha256(payload)}")
    return json.loads(payload)


def compare(expected: dict[str, str], read) -> None:
    """Hash every listed file through read(rel) and report all differences together."""
    errors = []
    for rel, digest in sorted(expected.items()):
        payload = read(rel)
        if payload is None:
            errors.append(f"missing file: {rel}")
        elif sha256(payload) != digest:
            errors.append(f"hash mismatch for {rel}: expected {digest}, got {sha256(payload)}")
    if errors:
        raise ProvenanceError("; ".join(errors))


def read_under(root: Path):
    def read(rel: str) -> bytes | None:
        path = (root / rel).resolve()
        if not path.is_relative_to(root.resolve()):
            raise ProvenanceError(f"path escapes {root}: {rel}")
        return path.read_bytes() if path.is_file() else None
    return read


def verify_sources(phase: str, live_tree: bool) -> str:
    spec = PHASES[phase]
    expected = load_pinned(evidence_dir(phase) / "source-integrity.json", spec.source_manifest)["source_sha256"]
    if live_tree or spec.commit is None:
        compare(expected, read_under(ROOT))
        return f"{len(expected)} live-tree files verified"
    if rev_parse(spec.commit) != spec.commit:
        raise ProvenanceError(f"qualified commit not found in repository: {spec.commit}")
    if git("merge-base", "--is-ancestor", spec.commit, "HEAD") is None:
        raise ProvenanceError(f"HEAD is not a descendant of qualified commit {spec.commit}")
    compare(expected, lambda rel: git("cat-file", "blob", f"{spec.commit}:{rel}"))
    return f"{len(expected)} files verified at {spec.commit[:12]}"


def verify_roots() -> str:
    """The immutable tag and frozen main; only a shallow clone may lack them."""
    if not (ROOT / ".git").exists():
        return "roots unverified (no .git)"
    shallow = (git("rev-parse", "--is-shallow-repository") or b"").strip() == b"true"
    notes = []
    for name, expected in ROOTS.items():
        refs = [f"refs/tags/{name}"] if name != "main" else ["refs/heads/main", "refs/remotes/origin/main"]
        found = {ref: sha for ref in refs if (sha := rev_parse(ref))}
        if wrong := {ref: sha for ref, sha in found.items() if sha != expected}:
            raise ProvenanceError(f"{name} mismatch: expected {expected}, got {wrong}")
        if not found and not shallow:
            raise ProvenanceError(f"missing required immutable root: {name}")
        notes.append(f"{name} {'verified' if found else 'unverified (shallow)'}")
    return ", ".join(notes)


def evidence_files(directory: Path) -> set[str]:
    return {p.relative_to(directory).as_posix() for p in directory.rglob("*")
            if p.is_file() and p != directory / "retained-sha256.json"}


def verify_retained(phase: str) -> str:
    directory = evidence_dir(phase)
    expected = load_pinned(directory / "retained-sha256.json", PHASES[phase].retained_manifest)
    compare(expected, read_under(directory))
    if extra := sorted(evidence_files(directory) - set(expected)):
        raise ProvenanceError(f"unlisted file(s) in {directory.relative_to(ROOT)}: {extra}")
    return f"{len(expected)} artifacts verified; {verify_roots()}"


def write_manifest(path: Path, payload: object) -> str:
    """Replace a manifest atomically; the printed digest must then be pinned in PHASES."""
    encoded = (json.dumps(payload, indent=2, sort_keys=True) + "\n").encode()
    with tempfile.NamedTemporaryFile(dir=path.parent, prefix=f".{path.name}.", delete=False) as tmp:
        try:
            tmp.write(encoded)
            tmp.flush()
            os.fsync(tmp.fileno())
            os.replace(tmp.name, path)
        except BaseException:
            Path(tmp.name).unlink(missing_ok=True)
            raise
    return f"wrote {path.relative_to(ROOT)}; pin sha256 {sha256(encoded)}"


def seal_sources(phase: str, base: str, files: list[str]) -> str:
    read = read_under(ROOT)
    hashes = {rel: payload for rel in files if (payload := read(rel)) is not None}
    if missing := sorted(set(files) - set(hashes)):
        raise ProvenanceError(f"missing sealed source(s): {', '.join(missing)}")
    commit = rev_parse(base)
    if commit is None:
        raise ProvenanceError(f"unknown base commit: {base}")
    directory = evidence_dir(phase)
    directory.mkdir(parents=True, exist_ok=True)
    return write_manifest(directory / "source-integrity.json", {
        "schema_version": 1, "baseline_tag": ROOTS["phase-1a-baseline"], "frozen_main": ROOTS["main"],
        "sealed_base_commit": commit, "file_count": len(hashes),
        "source_sha256": {rel: sha256(payload) for rel, payload in hashes.items()}})


def seal_retained(phase: str) -> str:
    directory = evidence_dir(phase)
    files = evidence_files(directory)
    if missing := sorted({"source-integrity.json", "qualification-summary.md"} - files):
        raise ProvenanceError(f"missing required validation artifact(s): {', '.join(missing)}")
    read = read_under(directory)
    return write_manifest(directory / "retained-sha256.json", {rel: sha256(read(rel)) for rel in files})


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    actions = parser.add_subparsers(dest="action", required=True)
    for name in ("verify-sources", "verify-retained"):
        actions.add_parser(name).add_argument("phase", choices=PHASES)
    actions.choices["verify-sources"].add_argument(
        "--live-tree", action="store_true", help="hash the working tree instead of the qualified commit")
    seal = actions.add_parser("seal-sources")
    seal.add_argument("phase")
    seal.add_argument("--base", required=True, help="commit the sealed work started from")
    seal.add_argument("files", nargs="+")
    actions.add_parser("seal-retained").add_argument("phase")
    args = parser.parse_args()
    label = args.action.replace("verify-sources", "source-integrity").replace("verify-retained", "retained-evidence")
    try:
        result = {
            "verify-sources": lambda: verify_sources(args.phase, args.live_tree),
            "verify-retained": lambda: verify_retained(args.phase),
            "seal-sources": lambda: seal_sources(args.phase, args.base, args.files),
            "seal-retained": lambda: seal_retained(args.phase),
        }[args.action]()
    except (ProvenanceError, OSError, ValueError) as exc:
        print(f"FAIL: {exc}", file=sys.stderr)
        return 1
    print(f"PASS phase{args.phase}.{label} ({result})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

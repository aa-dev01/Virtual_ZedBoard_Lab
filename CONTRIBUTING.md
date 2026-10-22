# Working on Virtual ZedBoard Lab

Repository: <https://github.com/aa-dev01/Virtual_ZedBoard_Lab> (private; reviewers
and agents need their own authorized GitHub access). Start with
[IMPLEMENTATION.md](IMPLEMENTATION.md) and [docs/PROGRESS.md](docs/PROGRESS.md).
The original README and audit contain historical claims, not proof of the
implementation or of the particular commit under review.

## Branches and preserved history

- `stable` is the default, reviewed integration baseline. PR #1's approved head
  `65cf590cd049d53edd61228a2b94ab7a935ff2ea` was merged as
  `7629b16766941c55e89aaab6cc56760a8d909fdc` with a head-SHA guard.
  Merge later changes through reviewed PRs.
- `fix/qualification-hardening` contains the completed hardening commit
  `eaa59d1e8deadf3c87472f0b75520dc30209f7dc`, based on `edd3c32`, and incorporates
  these instructions. Its PR addresses
  [Virtual_ZedBoard_edd3c32_Review.md](docs/reviews/Virtual_ZedBoard_edd3c32_Review.md).
- The original `main` remains at `eaa59d1` as a historical branch, not the default
  integration branch. No commits were reset or rewritten.
- `phase-1a-baseline` remains
  `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52`. Keep this tag unchanged.

The hardening fixes are already implemented. Read the current branch and its
evidence before acting on the older review; do not redo completed work.

## Setup and validation (Fedora WSL)

Authenticate outside chat; never put credentials in files or messages. For a new
checkout with the GitHub CLI:

```bash
gh auth status
gh auth setup-git --hostname github.com
git clone https://github.com/aa-dev01/Virtual_ZedBoard_Lab.git
cd Virtual_ZedBoard_Lab
python3 scripts/bootstrap.py --jobs 4
```

Host prerequisites are in [docs/BUILD.md](docs/BUILD.md). `dependencies.lock.json`
pins SystemC 3.0.2, Verilator 5.052 and GHDL 6.0.0. Bootstrap verifies downloads
and installs under ignored `.deps/`; CMake does not download dependencies.
Reconfigure/rebuild after moving a checkout or changing branches or bound inputs.

Run all three full suites, including VHDL:

```bash
(
  set -e
  for profile in vhdl-debug vhdl-release vhdl-ubsan; do
    cmake --preset "$profile"
    cmake --build --preset "$profile"
    ctest --preset "$profile"
  done
)
```

Phase-1A-only presets are `headless-debug`, `release` and `ubsan`. The hardening
branch retains 48-test results per profile in `docs/HARDENING.md` and
`docs/validation/hardening/`. Before merge, `stable` has the earlier 45-test VHDL
  suite. PR #1 is now merged; stable includes its 48-test suite. These counts
  describe those revisions, not all future commits. Public plugin work lives on
  `feat/public-device-plugins`; see [docs/PLUGINS.md](docs/PLUGINS.md) on that branch.

To capture new evidence on the hardening branch or after it is merged:

```bash
python3 scripts/validate_vhdl.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output build/review-evidence --skip-benchmarks
```

Keep historical evidence intact: default validation output can replace older
records. Use a fresh destination and commit intentional evidence only. Do not
commit dependencies, build trees, caches, secrets or compiled binaries. Reviewed
source, generated text netlists and validation evidence are intentionally tracked.

## Change, push and request review

Start a new slice from `stable` after its prerequisite PR is merged. Example:

```bash
git switch stable
git pull --ff-only origin stable
git switch -c feat/public-device-plugins
# Implement a coherent checkpoint, validate, and inspect the diff.
git status --short
git diff --check
git add path/to/changed-file
git commit -m "Describe the concrete change"
git push -u origin HEAD
git rev-parse HEAD
gh pr create --base stable --draft \
  --title "Describe the slice" --body-file /path/to/review-description.md
```

Push coherent checkpoints with ordinary `git push`. Preserve local work; use
another checkout/worktree if switching would interfere with edits. Do not
force-push or rewrite reviewed commits. Add follow-up commits and rerun relevant
checks. Keep incomplete work in a draft PR; when ready, mark it ready and request
the intended reviewer. Opening a PR does not launch an agent review by itself.

Use separate branches/PRs for public plugins and later GUI/shared-memory work.
Shared memory remains Phase 1C; ARM/QEMU remains Phase 2. CI and automatic Codex
reviews are separate follow-ups; neither is configured here. Local test evidence
is not a GitHub CI check or review approval.

## Exact review identity and document precedence

Every review request must give the PR URL, full **head commit SHA**, base SHA,
commands actually run, observed results and limitations. Use a pinned
`/tree/<full-sha>` or `/commit/<full-sha>` URL. Fetch a PR without changing a checkout:

```bash
git fetch origin pull/1/head:review/pr-1
git rev-parse review/pr-1
git show --stat <full-reviewed-sha>
git diff <full-reviewed-sha>..origin/fix/qualification-hardening
```

Replace the PR number/ref/SHA as appropriate. Later commits are additional work,
not covered by an older review. Evidence manifests bind source hashes; check
them against the reviewed tree. A later handoff-only merge does not change the
identity of the original hardening run.

Current explicit user instructions and the **v2.1 amendment** in
`Virtual_ZedBoard_New_Chat_Prompt.md` take precedence over conflicting older text
in `Master_Architecture_v2.md`, `Architecture_Audit.md` and the original README.
External reviews apply to their named SHA; their suggested next steps do not
automatically authorize a new milestone.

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
- Reviewed PR #2 head `68b06d5e0192c30134520f8aa2c42fc7147e4ada` was merged with
  an exact head guard as `4c6b7b018a2486cdd7e492904a81afc4881d0353`.
  PR #3's approved head `438c3c7b64217fa3d53e1e0331e467a4c36a41e5` was merged
  with an exact head guard as `954f0a06c24150e614d0d9804f65b625a57e1664`.
  Independent review passed 95 tests/profile and 20,520 direct-worker comparisons/
  profile. Full 108-test suites and GUI runs are retained author evidence; no tests
  were rerun merely to merge. Phase 2A uses `feat/arm-pl-bringup` and a separate PR.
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

Phase-1A-only presets are `headless-debug`, `release` and `ubsan`. PR #1's merged
baseline retains 48-test results in `docs/HARDENING.md` and
`docs/validation/hardening/`. The `feat/public-device-plugins` branch adds 38
checks at the original reviewed head (86 tests/profile). The timer-retirement
follow-up adds three regressions (89 tests/profile); see
[docs/TIMER_RETIREMENT.md](docs/TIMER_RETIREMENT.md) and [docs/PLUGINS.md](docs/PLUGINS.md).
Those counts describe these revisions, not all future commits.

Phase 1C's desktop-enabled full builds pass 108 tests per profile, including all
89 previous checks. Desktop dependencies are optional and separately pinned;
see [docs/PHASE1C.md](docs/PHASE1C.md) for SDL3/ImGui/OpenGL setup, supervisor,
bench and CLI commands, and [docs/NATIVE_BENCH_RESULTS.md](docs/NATIVE_BENCH_RESULTS.md)
for actual GUI/sanitizer coverage. Use `-DVZLAB_BENCH=OFF` for headless builds.

Optional Phase 2A builds use `VZLAB_ARM=ON` after explicit
`scripts/bootstrap_arm.py`. PL-only builds require no integration or firmware
SDK. See [docs/PHASE2A.md](docs/PHASE2A.md) for dependency pins, production launch,
direct GDB and full `validate_phase2a.py` commands. Fresh author results are in
[docs/PHASE2A_RESULTS.md](docs/PHASE2A_RESULTS.md): 124 tests/profile, actual-display
checks and explicit timing/sanitizer limits. PR #4 was merged with an exact head guard
as `75b48b81f7fe23893f6fb6d982e1e7a7fa7311e4`, preserving approved head
`68394337f3d8b86c391a4278fd4460680526144f`. Independent re-review closed R1–R3;
95 selected Debug tests and focused control probes are separate from author full
suites/GUI. No tests were rerun merely to merge. Phase 2B is on
`feat/linux-pl-bringup`; see [PHASE2B.md](docs/PHASE2B.md).
Its `79ee547` independent review requested three control fixes; see
[PHASE2A_HARDENING.md](docs/PHASE2A_HARDENING.md) for the follow-up's 130-test
suites, focused ASan prerequisites, paired/GDB/GUI reruns and fresh evidence.
The original Phase 2A evidence is preserved separately.

Phase 2B adds optional `VZLAB_LINUX=ON` after explicit
`python3 scripts/bootstrap_linux.py --jobs 6`; it requires `VZLAB_ARM=ON`.
The real Linux/UIO → QEMU/Remote-Port → compiled VHDL path is qualified on
reviewed PR #5, merged as `3b2b8d3859e44fc624728bae76fb0f28e7ac995d` with an
exact-head guard on approved `212b6d9a8935643625228b9dd703048493b8af3b`.
See [PHASE2B.md](docs/PHASE2B.md) for pinned setup, guest/host DTs and launch/GDB
commands; [PHASE2B_RESULTS.md](docs/PHASE2B_RESULTS.md) records 138/138 per full
profile, 91/91 separate PL-only and actual-display GUI in all three modes/profiles.
The independent audit of `5dd65a7` verified 148 hashes/95 selected tests and found
two P2 verdict/debugger-gate defects. Their correction and fresh **144/144** per
full profile, **91/91** PL-only and strict Linux GDB/actual-display results are in
[PHASE2B_HARDENING.md](docs/PHASE2B_HARDENING.md). The original 138-test evidence
is historical; its Linux marker gate did not prove attachment. All 138 test names
remain, with six new checks. Independent re-review closed F1/F2 without new
blocking findings; author suites/display evidence remains separately attributed.
No tests were rerun merely for the merge. Phase 2C proceeds separately on
`feat/managed-pl-dma`; see [PHASE2C.md](docs/PHASE2C.md).
To reproduce every gate without overwriting historical evidence:

```bash
python3 scripts/validate_linux.py --output build/new-linux-evidence
```

The existing full commands above use the current cache settings. Explicitly set
`-DVZLAB_LINUX=OFF` when reusing a Linux-enabled cache for an ARM-only build.
Fresh PL-only/headless caches have all integration/desktop options disabled.

Phase 2C adds optional `VZLAB_DMA=ON` after the explicit
`python3 scripts/bootstrap_dma.py --jobs 8` overlay/kernel build. It requires
ARM and Linux; installed core and integration pins stay unchanged. The real
coherent-buffer/VHDL/managed-DDR path and its narrow contract are documented in
[PHASE2C.md](docs/PHASE2C.md); [the author report](docs/PHASE2C_RESULTS.md)
records 169/169 per full profile, 91/91 PL-only and actual-display/direct-GDB
checks with precise sanitizer scope. Use a fresh output for the complete gates:

```bash
python3 scripts/validate_dma.py --output build/new-dma-evidence
```

When reusing a DMA cache for an older profile, explicitly disable `VZLAB_DMA`
before disabling Linux/ARM. Fresh PL-only caches need none of these dependencies.
PR #7 merged approved `523c9bdcb93cf1ef42b73245604f98cb33d7b68e` as
`1d8cd735fdda483c45a85aeb1bcc7777ae853471` with an exact head guard and identical
190-hash tree. Independent focused re-review and author full 180-test/display
evidence remain separate; no tests were rerun merely for merge. Phase 2D proceeds
separately on `feat/dual-core-bringup`; see [PHASE2D.md](docs/PHASE2D.md).
Its independent R1 cancellation finding supersedes the older169-test coverage
claim for response-coincident CANCEL; see [the correction](docs/PHASE2C_R1.md)
for fresh 180/180 per full profile, 91/91 PL-only, genuine-GDB/display evidence
and requalification limits.

Phase 2D adds optional `VZLAB_SMP=ON` after
`python3 scripts/bootstrap_smp.py --jobs 8`, retaining every earlier profile and
all dependency pins. It requires ARM/Linux/DMA. The two-core contract and exact
startup/GDB/memory limits are in [PHASE2D.md](docs/PHASE2D.md);
[author results](docs/PHASE2D_RESULTS.md) record 191/191 per full profile,
91/91 PL-only and actual two-core/direct-GDB display checks. Use a fresh output:

```bash
python3 scripts/validate_smp.py --output build/new-smp-evidence
```

Disable `VZLAB_SMP` before disabling DMA/Linux/ARM when reusing such a cache.
`--smp` selects the two-core production supervisor profile; status identifies
configured CPUs separately from the guest participation evidence. PR #8 merged
exact approved `25022a233ec5e40d3fe33a33e3051f0cef27c2a6` as
`7e12833242e72d33d0a18d5548c751e5e9c89db3`, identical tree/all 209 hashes.
Independent source/evidence/focused host-script review remains separate from
author full suites/live SMP/GDB/GUI. No tests were rerun merely to merge.
Phase 3A proceeds on `feat/host-uart-pty`; see [PHASE3A.md](docs/PHASE3A.md).

Phase 3A adds runtime `--uart-pty` to ARM-family sessions; `VZLAB_UART=ON`
builds the optional real Linux/bare UART fixtures and requires ARM/Linux.
[PHASE3A.md](docs/PHASE3A.md) covers terminal/client commands, bounded ownership,
pause/debugger/lifecycle policy and troubleshooting. [Author results](docs/PHASE3A_RESULTS.md)
record 209/209 per full profile, all 191 previous names,97/97 PL-only and actual
PTY/display/two-context-GDB/DMA checks. No new dependency bootstrap is required.
Use a fresh destination, and disable VZLAB_UART before Linux/ARM in reused caches:

```bash
python3 scripts/validate_uart.py --output build/new-uart-evidence
```

PR #9 merged exact approved `a941cdd18e04df905fc90b40cdbe00500b89eb4b` as
`2e961a81c1eb71ec639942a3117850ddf17bb417` with an exact-head guard, identical tree and all221 hashes.
Independent focused review and author full execution remain separate; no tests
were rerun merely to merge. Phase3B proceeds on `feat/spi-device-plugin`. A PTY is a WSL/Linux endpoint,
not a Windows COM relay; no GUI terminal panel is included.

To capture new evidence:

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
git switch -c feat/next-authorized-slice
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

Phase3B adds optional `VZLAB_SPI=ON` (requires ARM/Linux) and runtime `--spi`.
It uses the same pinned GHDL/Verilator, resolver, public C11 host and paired
supervision; no new dependency bootstrap or patch. See [PHASE3B.md](docs/PHASE3B.md)
for the project EEPROM protocol, register map, reset/cancellation framing and
launch/troubleshooting. `scripts/validate_spi.py --output <fresh-directory>` runs
the complete profiles, all209 prior names, separate97-name PL-only baseline,
SPI actual-display/direct-GDB and existing UART/SMP/DMA/display qualification.
That initial Phase3B handoff kept PR10 unmerged; the later approved merge is recorded below.

PR10's R1 correction uses `scripts/validate_spi_r1.py --output <fresh-directory>`.
It preserves the reviewed233 full-suite and97 PL-only names. Use `--focused
--skip-gui` for development checks only; the full entry includes the required
live SPI/SMP/UART/DMA/GDB/display gates. See [PHASE3B_R1.md](docs/PHASE3B_R1.md)
for reproduction, strict shared capture quota and attribution.

PR10 merged approved48043e1061a80bf813c30f08d28f85ea64012462 as
fca5cef9042fdb0af5b79a8970933a9d3717dd7d with an exact-head guard, identical
tree/all250 hashes. Independent re-review closed R1; author full suites remain
separately attributed. No tests rerun merely to merge. Phase3C proceeds separately
on `feat/i2c-device-plugin`; see [PHASE3C.md](docs/PHASE3C.md).

Phase3C adds `VZLAB_I2C=ON` (requires ARM/Linux), runtime `--i2c` and optional
`--smp`. No additional dependency bootstrap. See [PHASE3C.md](docs/PHASE3C.md)
for byte commands, public register peripheral, reset sideband, stretching/error
policy and launch/GDB commands. `python3 scripts/validate_i2c.py --output <fresh>`
runs new and retained236 full-suite checks, separate97-name PL-only baseline,
and live I2C/SPI/UART/SMP/DMA/display/direct-GDB gates. The new PR stays draft
until those gates pass and remains unmerged for independent review.

PR11 merged exact approved c39a08be6250f6f3d5517721affb5dd6a4dc69ec as
588f1994746fcd8d246ff4af300426ab3f3277fd with an exact-head guard, identical
merged tree and all272 implementation hashes. Independent focused audit remains
separate from author full execution. No tests rerun merely to merge. Phase3D
uses `feat/lab-launch-workflow`; see [PHASE3D.md](docs/PHASE3D.md).

Phase3D uses the existing pinned builds without automatic configuration or
downloads. See [manual launch](docs/MANUAL_QUICKSTART.md),
[desktop diagnosis](docs/DESKTOP_DIAGNOSTICS.md) and the explicitly unverified
[native Fedora guide](docs/NATIVE_FEDORA.md). Its fresh validation entry is:

```bash
python3 scripts/validate_launch.py --output build/new-launch-evidence --jobs 4
```

The default entry runs all full profiles, live launch/failure/display/direct-GDB
checks, separate PL-only and optional UP/headless I2C. `--focused` or
`--skip-gui` are development runs and cannot establish milestone completion.
Use a fresh output directory for every attempt; preserve prior failures.

Phase3D author results are in [PHASE3D_RESULTS.md](docs/PHASE3D_RESULTS.md):
281/281 per full profile (all267 previous names),111/111 separate PL-only
(all97),43/43 selected optional UP/headless I2C (all29), with required live
launch/failure/display/GDB gates. PR12 stays unmerged for independent review;
279 implementation inputs bind checkpoint `a610254ef7ac9ab46c2d4b2ab479d48453c00567`.
Manual PL/X11 preview confirmation is separate from author automated evidence.

# Phase 6 (M1–M4) 3D ZedBoard Workbench Qualification Summary (Phase 6 Provenance Sealing)

## 1. Host & Toolchain Environment

- **OS / Kernel:** Native Fedora Linux 44 (Workstation Edition), `Linux fedora 7.3.3-200.fc44.x86_64 #1 SMP PREEMPT_DYNAMIC Fri Nov 6 20:34:09 UTC 2026 x86_64 GNU/Linux`
- **Host Compiler:** `gcc (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)` (`-std=c++20` / `-std=c11`, `-Wall -Wextra -Wpedantic -Werror`, 0 compiler warnings across both profiles)
- **Cross Compiler:** `arm-none-eabi-gcc (Fedora 15.2.0-4.fc44) 15.2.0`
- **Build System:** `CMake 4.3.0` + `Ninja 1.13.2` (clean `PATH` without `ccache`, bounded `-j6` builds, sequential CTest execution)
- **Live GPU Native `--screenshot` Probe (`vzlab-bench-3d --size 1440x900 --screenshot`):**
  - Session env: `DISPLAY=:0`, `WAYLAND_DISPLAY=wayland-0`, `XDG_RUNTIME_DIR=/run/user/1000`
  - Renderer: `AMD Radeon 860M Graphics (radeonsi, krackan1, ACO, DRM 3.64, 7.3.3-200.fc44.x86_64)` (`tier=gpu`, `msaa_samples=4`, `id_mrt_active=True`, `pcb_tex_res=4096`, `shadow_map_res=2048`, `max_anisotropy=16`, `font_backend=freetype-light`)
  - Verified `1440×900` RGBA8 PNG captures (signature, IHDR, CRC32, `zlib` IDAT `5,184,900` raw bytes, IEND, `0600` permissions, clean `pgrep -x 'vzlabctl|vzlab-plsim'`):
    - `m4_seal_demo_dark.png` (`5,185,363` bytes, SHA-256 `79a74bc98fe10bea4ccea956f8663bfee60fdf826e96602f4f1db429a02e655a`)
    - `m4_seal_demo_light.png` (`5,185,363` bytes, SHA-256 `be0a9167a47a9d488ef2687ed74a28ece37d638f94970fdbb39ee7aabb01b7a3`)
    - `m4_seal_live_worker.png` (`5,185,363` bytes, SHA-256 `29b24f4de731d3a066a4d5a343578771ce723f100cc0fce7ce372eee65d0fba5`)
    - Negative live-readiness probe (`negative_unsettled_card_timeout`): `rc=1`, `png_written=False`, exact timeout diagnostic naming missing requested `Pmod ACL on JD`.
  - Probe log: [`logs/gpu-screenshot-probe.log`](logs/gpu-screenshot-probe.log)

## 2. Sealed Source Scope (`source-integrity.json`)

- **Manifest:** [`source-integrity.json`](source-integrity.json) (`schema_version: 1`)
- **Sealed Base Commit:** `070aafdcd121cc15ec8f6630eda85b864fb381e4` (`origin/stable`, PR #29)
- **File Count:** **26** sealed Phase 6 M1–M4 files (`tools/phase6_provenance.py seal-sources`), with **0** overlap against the **50** sealed Phase 4/5 files in `docs/validation/phase4/source-integrity.json`:
  - **Bench3D Application (2 files):** `apps/bench3d/main.cpp`, `apps/bench3d/ui_widgets.hpp`
  - **CMake Integration (1 file):** `cmake/Bench3d.cmake`
  - **3D Core, GL Renderer, Pmod Cards, PNG & Workspace3D (15 files):** `src/bench/3d/board_model.hpp`, `src/bench/3d/control_client.hpp`, `src/bench/3d/gl3_procs.hpp`, `src/bench/3d/gl_renderer.cpp`, `src/bench/3d/gl_renderer.hpp`, `src/bench/3d/math.hpp`, `src/bench/3d/meshgen.hpp`, `src/bench/3d/pmod_cards.hpp`, `src/bench/3d/png_writer.hpp`, `src/bench/3d/probe_mask_sync.hpp`, `src/bench/3d/scene.hpp`, `src/bench/3d/silkscreen.hpp`, `src/bench/3d/theme.hpp`, `src/bench/3d/workbench_layout.hpp`, `src/bench/3d/workspace3d.hpp`
  - **Companion IPC v12 & Worker Bridges (3 files):** `src/ipc/board_visual.hpp`, `src/worker/pmod_card_runtime.hpp`, `src/worker/pmod_visual_bridge.hpp`
  - **Tests & Verification Harnesses (5 files):** `tests/bench3d/check_boundary.py`, `tests/bench3d/cli_usage.py`, `tests/bench3d/gl_smoke.py`, `tests/bench3d/test_bench3d_headless.cpp`, `tests/control/supervisor_status_order.cpp`

## 3. Qualification Results

### Pre-Seal Verbatim Sequential CTest Logs (`-E "^phase6\\.retained-evidence$"`)

| Profile | Build Warnings | Pre-Seal CTest Result | Elapsed | Log |
|---|---:|---|---:|---|
| `full-release` | 0 | **359 / 359 passed** | 357.21 s | [`logs/full-release-ctest.log`](logs/full-release-ctest.log) |
| `vhdl-ubsan` | 0 | **201 / 201 passed** | 28.42 s | [`logs/vhdl-ubsan-ctest.log`](logs/vhdl-ubsan-ctest.log) |

(`full-release` executed sequentially with a fresh temporary `VZLAB_SMP_TEST_OUTPUT` directory and includes **18** `bench3d.*` CTests after adding `bench3d.pmod-card-runtime`; `vhdl-ubsan` executed sequentially with 0 UBSan runtime errors and includes **15** headless `bench3d.*` CTests.)

### Post-Seal Verification (After `seal-retained`)

Verified immediately after sealing [`retained-sha256.json`](retained-sha256.json) with zero edits to any sealed source or retained artifact afterward (`+1` test for `phase6.retained-evidence`, bringing registered totals to **360** in `full-release` and **202** in `vhdl-ubsan`):
- `ctest --test-dir build/full-release --output-on-failure -R "phase4\.|phase6\.|bench3d\."`: **22 / 22 passed** (`phase4.source-integrity` **50** files + `phase4.retained-evidence` **6** artifacts + `phase6.source-integrity` **26** files + `phase6.retained-evidence` **5** artifacts + **18 / 18** `bench3d.*`)
- `ctest --test-dir build/vhdl-ubsan --output-on-failure -R "phase4\.|phase6\.|bench3d\."`: **19 / 19 passed** (`phase4.*` + `phase6.*` + **15 / 15** headless `bench3d.*`, 0 UBSan runtime errors)

### CodeRabbit PR #30 Round 1 Review Hardening Summary

- **`apps/bench3d/main.cpp`:** Strict CLI live capture card readiness (no 1800 ms silent fallback; explicit missing-card timeout diagnostic), config revision tracking (`pmod_cards_config_rev_`) preserving newer edits across rejected IPC replies, retained one-shot Shock Impulse (`pending_pmod_acl_shock_`) with queue-busy toast, mouse-release hit revalidation, port-matched live ACL telemetry (`has_matching_live_pmod_acl`), `--screenshot` dash-leading operand rejection, atomic no-replace GUI PNG export, and base-first workspace restore with refused-command reporting and shared camera bounds.
- **`src/bench/3d/png_writer.hpp`:** Atomic POSIX `link()`/`unlink()` no-replace publish mode (`fail_if_exists`, `already_exists`).
- **`src/worker/pmod_card_runtime.hpp`:** Zero-dt (`step_sample(0.0)`) immediate ACL telemetry refresh, plugin pre-loading prior to state mutation, transactional snapshot/rollback & safe detach, and `started` guards on all stepping/pin/query paths.
- **`src/bench/3d/pmod_cards.hpp`:** Dual tight card-local picking OBBs for Pmod OLED (connector collar + PCB body).
- **`src/bench/3d/workspace3d.hpp`:** 1 MiB file cap + POSIX `O_RDONLY|O_NONBLOCK|O_CLOEXEC` + `S_ISREG` + non-throwing `ELOOP` handling, RFC 8259 `\uXXXX`/UTF-16 surrogate pair decoding & strict control/escape rejection, and shared camera range constants.
- **`cmake/Bench3d.cmake`, `tests/bench3d/cli_usage.py`, `tests/bench3d/test_bench3d_headless.cpp`:** Plugin-target-guarded `bench3d.pmod-card-runtime` & `bench3d.pmod-cards-live-worker`, strict PNG chunk-order verifier, vertex bounds before UV dereference, non-aliasing `wait_visual`, controlled-timestamp `PmodCardRuntime` unit tests, and Unicode/FIFO/`ELOOP`/size-cap/dual-OBB regression tests.

### CodeRabbit PR #30 Round 2 Review Hardening Summary

- **`src/bench/3d/pmod_cards.hpp` & `apps/bench3d/main.cpp`:** Added `PmodCardCommandTracker` tracking queued/in-flight `kOpPmodAclSet` revisions and the last worker-accepted `(oled_port, acl_port)` pair so rejected moves restore the last accepted worker state rather than a potentially lagging `BoardVisualState` sample (falling back to visual state only before any command is accepted).
- **`apps/bench3d/main.cpp`:** Suppressed live Shock Impulse acceptance, deferred `tick()` dispatch, and command enqueueing while Free-Fall is enabled, with explicit error toasts; switched GUI screenshot export to single-encode `write_png_rgba_unique(...)`.
- **`src/bench/3d/png_writer.hpp`:** Extracted shared temp-file staging helper and added `write_png_rgba_unique(...)` so GUI screenshot suffix retries (`<base>.png`, `<base>_1.png`, …) encode and stage the `0600` temp PNG once before atomic `link()`/`unlink()` publication.
- **`cmake/Bench3d.cmake`:** Set `VZLAB_PMOD_PLUGIN_DIR=$<TARGET_FILE_DIR:vzlab_pmod_acl>` explicitly on `bench3d.pmod-card-runtime` and `bench3d.pmod-cards-live-worker`.
- **`tests/bench3d/cli_usage.py`:** Resolved `--bin` to an absolute path before changing `cwd=tmpdir`, added a display-free `./--software` parser acceptance check (`--screenshot ./--software --size 0x0`), and gated end-to-end PNG render verification on `DISPLAY` / `WAYLAND_DISPLAY` / `SDL_VIDEO_DRIVER` / `xvfb-run`.
- **`tests/bench3d/test_bench3d_headless.cpp`:** Upgraded `workspace3d` size-cap test to verify valid unpadded serialized JSON succeeds and trailing-whitespace-padded valid JSON `> kMaxWorkspace3dBytes` fails with the size-limit diagnostic; added regression tests for `PmodCardCommandTracker` and `write_png_rgba_unique(...)`.

## 4. Retained Artifacts & Omissions

- [`retained-sha256.json`](retained-sha256.json) seals all **5** files under `docs/validation/phase6/` (excluding itself): `source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, and `logs/gpu-screenshot-probe.log`.
- Raw `~5.18 MB` uncompressed RGBA8 PNG captures (`m4_seal_demo_dark.png`, `m4_seal_demo_light.png`, `m4_seal_live_worker.png`, `~15.5 MB` total) are verified in scratch storage via [`logs/gpu-screenshot-probe.log`](logs/gpu-screenshot-probe.log) (full PNG chunk/CRC32/zlib/permission verification + SHA-256 digests) rather than committed as large binary blobs in git.

## 5. Immutable Baseline Preservation

- `phase-1a-baseline` tag SHA: `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52` (immutable; verified by both `phase4.retained-evidence` and `phase6.retained-evidence`)
- Frozen `main` / `origin/main` SHA: `eaa59d1e8deadf3c87472f0b75520dc30209f7dc` (immutable; verified by both `phase4.retained-evidence` and `phase6.retained-evidence`)
- All **50** sealed Phase 4/5 sources in `docs/validation/phase4/source-integrity.json` and all retained qualification evidence under `docs/validation/phase4/**` remain untouched.

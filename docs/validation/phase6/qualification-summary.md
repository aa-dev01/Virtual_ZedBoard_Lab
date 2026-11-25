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
    - `m4_seal_demo_dark.png` (`5,185,363` bytes, SHA-256 `16a9c1fc548cc65b398d5e958bb6563764df6bbf71004c7abd1d5312bb0f68ec`)
    - `m4_seal_demo_light.png` (`5,185,363` bytes, SHA-256 `3828caddaf3a8ba6cb9e1105e2c67ed367e623708434d776db6244118d6eb6c0`)
    - `m4_seal_live_worker.png` (`5,185,363` bytes, SHA-256 `2926630c6a8e41d70c5c440e129453bd7a112abe580469e865c433f26aba5cd4`)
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
| `full-release` | 0 | **358 / 358 passed** | 350.71 s | [`logs/full-release-ctest.log`](logs/full-release-ctest.log) |
| `vhdl-ubsan` | 0 | **200 / 200 passed** | 28.15 s | [`logs/vhdl-ubsan-ctest.log`](logs/vhdl-ubsan-ctest.log) |

(`full-release` executed sequentially with a fresh temporary `VZLAB_SMP_TEST_OUTPUT` directory; `vhdl-ubsan` executed sequentially with 0 UBSan runtime errors.)

### Post-Seal Full Unfiltered Qualification (After `seal-retained`)

Verified immediately after sealing [`retained-sha256.json`](retained-sha256.json) with zero edits to any sealed source or retained artifact afterward (`+1` test for `phase6.retained-evidence`):
- `cmake --build build/full-release --target test_phase4_provenance`: exit 0 (`phase4.source-integrity` **50** files + `phase4.retained-evidence` **6** artifacts verified)
- `cmake --build build/full-release --target test_phase6_provenance`: exit 0 (`phase6.source-integrity` **26** files + `phase6.retained-evidence` **5** artifacts verified)
- `ctest --test-dir build/vhdl-ubsan --output-on-failure`: **201 / 201 passed**
- `VZLAB_SMP_TEST_OUTPUT="$SMP_TMP" ctest --test-dir build/full-release --output-on-failure`: **359 / 359 passed**

## 4. Retained Artifacts & Omissions

- [`retained-sha256.json`](retained-sha256.json) seals all **5** files under `docs/validation/phase6/` (excluding itself): `source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, and `logs/gpu-screenshot-probe.log`.
- Raw `~5.18 MB` uncompressed RGBA8 PNG captures (`m4_seal_demo_dark.png`, `m4_seal_demo_light.png`, `m4_seal_live_worker.png`, `~15.5 MB` total) are verified in scratch storage via [`logs/gpu-screenshot-probe.log`](logs/gpu-screenshot-probe.log) (full PNG chunk/CRC32/zlib/permission verification + SHA-256 digests) rather than committed as large binary blobs in git.

## 5. Immutable Baseline Preservation

- `phase-1a-baseline` tag SHA: `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52` (immutable; verified by both `phase4.retained-evidence` and `phase6.retained-evidence`)
- Frozen `main` / `origin/main` SHA: `eaa59d1e8deadf3c87472f0b75520dc30209f7dc` (immutable; verified by both `phase4.retained-evidence` and `phase6.retained-evidence`)
- All **50** sealed Phase 4/5 sources in `docs/validation/phase4/source-integrity.json` and all retained qualification evidence under `docs/validation/phase4/**` remain untouched.

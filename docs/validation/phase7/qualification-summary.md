# Phase 7 (M0a–M4c) User RTL/Firmware Drop-In, Pmod SSD & Live Virtual VGA Qualification Summary (Phase 7 Provenance Sealing)

## 1. Host & Toolchain Environment

- **OS / Kernel:** Native Fedora Linux 44 (Workstation Edition), `Linux fedora 7.3.3-200.fc44.x86_64 #1 SMP PREEMPT_DYNAMIC Fri Nov  6 20:34:09 UTC 2026 x86_64 GNU/Linux`
- **Host Compiler:** `gcc (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)` (`-std=c++20` / `-std=c11`, `-Wall -Wextra -Wpedantic -Werror`, **0** compiler warnings across both profiles)
- **Cross Compiler:** `arm-none-eabi-gcc (Fedora 15.2.0-4.fc44) 15.2.0`
- **Build System:** `CMake 4.3.0` + `Ninja 1.13.2` (clean `PATH=/usr/bin:/bin:/usr/local/bin` without `ccache`, bounded `-j6` builds, `-j4` parallel-safe CTest execution via `cmake/ParallelTestLimits.cmake`)
- **Live GPU Native `--screenshot` Probe (`vzlab-bench-3d --size 1440x900 --screenshot` without `--software` or `llvmpipe`):**
  - Session env: `DISPLAY=:0`, `WAYLAND_DISPLAY=wayland-0`, `XDG_RUNTIME_DIR=/run/user/1000`
  - Renderer: `AMD Radeon 860M Graphics (radeonsi, krackan1, ACO, DRM 3.64, 7.3.3-200.fc44.x86_64)` (`tier=gpu`, `msaa_samples=4`, `msaa_fallback=False`, `id_mrt_active=True`, `pcb_tex_res=4096`, `shadow_map_res=2048`, `max_anisotropy=16`, `font_backend=freetype-light`)
  - Verified `1440×900` RGBA8 PNG captures (signature, IHDR, CRC32, `zlib` IDAT `5,184,900` raw bytes, IEND, `0600` permissions, clean `pgrep -a vzlab`):
    - `phase7_seal_demo_dark.png` (`5,185,363` bytes, SHA-256 `5f5d538d187fe2f7d684ec69f674b01c176465012132cf9e6eb6db2a43818be2`, `--demo --deterministic --vga-monitor --pmod-ssd JA`, `Obsidian Studio`)
    - `phase7_seal_demo_light.png` (`5,185,363` bytes, SHA-256 `c9a1e3647de213df06ccd17d501940351a2336d5a149deef01424de572141f69`, `--theme light --demo --deterministic --vga-monitor --pmod-ssd JA`, `Precision Lab`)
    - `phase7_seal_live_vga160.png` (`5,185,363` bytes, SHA-256 `9c675d413e7b484e100225cbe26f741c77d4b68c59bfeb382a32b5a8ac128e4a`, live `vga160_div1.v` via `tools/user_rtl.py` + `vzlabctl serve` + `vzlab-vga-probe capture --no-pause`, `source=2`, `signal=3`, `frame=160×120`, `timing_id=6`, `cpp_q8=256`, `frame_seq=2`, `content_fnv1a64=14472745457160908121`, measured active VGA bounding box `(557,133)..(1036,492)` = **`480×360` (`3.00×` integer scale)**)
    - `phase7_seal_live_novga_light.png` (`5,185,363` bytes, SHA-256 `df036c715d59d9f4bb7b3e95d2166a598c07010d062e59ed0fd73154cad7cf9e`, live built-in No-VGA model, `--theme light --vga-monitor`)
  - Probe log: [`logs/gpu-screenshot-probe.log`](logs/gpu-screenshot-probe.log)

## 2. Sealed Source Scope (`source-integrity.json`)

- **Manifest:** [`source-integrity.json`](source-integrity.json) (`schema_version: 1`)
- **Sealed Base Commit:** `0d0ac3f615684403429258c876facb78b220d44b` (`origin/stable`, Phase 6 M4 PR #30)
- **File Count:** **96** sealed Phase 7 M0a–M4c files (`tools/phase7_provenance.py seal-sources`), computed from `git diff --name-only 0d0ac3f615684403429258c876facb78b220d44b..0a9a56787d18bda2d94bd08a09b68e74c7b9242a` (excluding `.coderabbit.yaml`, `AGENTS.md`, `CMakeLists.txt`, `docs/**`, `tools/phase1c_provenance.py`, and `tools/phase6_provenance.py`, plus `tools/phase7_provenance.py` and `cmake/Phase7Provenance.cmake`), with **0** overlap against the **50** sealed Phase 4/5 files in `docs/validation/phase4/source-integrity.json`:
  - **Bench3D Modularized Application & UI (17 files):** `apps/bench3d/app.hpp`, `apps/bench3d/app_core.cpp`, `apps/bench3d/app_demo.cpp`, `apps/bench3d/app_session.cpp`, `apps/bench3d/artifacts.cpp`, `apps/bench3d/artifacts.hpp`, `apps/bench3d/cli.cpp`, `apps/bench3d/cli.hpp`, `apps/bench3d/fonts.cpp`, `apps/bench3d/fonts.hpp`, `apps/bench3d/main.cpp`, `apps/bench3d/net_meta.cpp`, `apps/bench3d/net_meta.hpp`, `apps/bench3d/ui_analyzer.cpp`, `apps/bench3d/ui_inspector.cpp`, `apps/bench3d/ui_vga.cpp`, `apps/bench3d/ui_viewport.cpp`
  - **CLI & PL Simulator Integration (2 files):** `apps/ctl/launch_info.hpp`, `apps/plsim/main.cpp`
  - **CMake Build & Test Integration (10 files):** `cmake/Bench3d.cmake`, `cmake/Launch.cmake`, `cmake/ParallelTestLimits.cmake`, `cmake/Phase1cReceipts.cmake`, `cmake/Phase7Provenance.cmake`, `cmake/Phase7Ssd.cmake`, `cmake/Phase7Vga.cmake`, `cmake/Plugins.cmake`, `cmake/UserFirmware.cmake`, `cmake/UserRtl.cmake`
  - **Bare-Metal Firmware & Linux Guest Templates (6 files):** `firmware/template/example_blink.c`, `firmware/template/link.ld`, `firmware/template/start.S`, `firmware/template/vzlab_bare.h`, `guest/linux/user_boot.c`, `guest/linux/user_init.c`
  - **Pmod Dual 7-Segment Display Plugin (2 files):** `include/vzlab/pmod_ssd_ext_v1.h`, `plugins/pmod_ssd/ssd.c`
  - **Unified Lab Launch & Tooling (5 files):** `scripts/lab.py`, `tools/phase7_provenance.py`, `tools/user_firmware.py`, `tools/user_rtl.py`, `tools/zedboard_xdc.py`
  - **Core Simulation, ARM, Model ABI, IPC, Control & Worker Bridges (29 files):** `src/arm/model_abi.h`, `src/arm/platform.cpp`, `src/arm/platform.hpp`, `src/arm/worker.cpp`, `src/arm/worker.hpp`, `src/bench/3d/control_client.hpp`, `src/bench/3d/gl_renderer.cpp`, `src/bench/3d/gl_renderer.hpp`, `src/bench/3d/pmod_cards.hpp`, `src/bench/3d/scene.hpp`, `src/bench/3d/vga_test_pattern.hpp`, `src/bench/3d/vga_texture.cpp`, `src/bench/3d/vga_texture.hpp`, `src/bench/3d/workspace3d.hpp`, `src/control/supervisor.cpp`, `src/ipc/board_visual.hpp`, `src/ipc/transport.cpp`, `src/ipc/transport.hpp`, `src/ipc/vga_visual.hpp`, `src/model/loader.cpp`, `src/model/loader.hpp`, `src/model/private_abi.h`, `src/sim/session.cpp`, `src/sim/session.hpp`, `src/worker/pmod_card_runtime.hpp`, `src/worker/pmod_visual_bridge.hpp`, `src/worker/vga_capture.hpp`, `src/worker/worker.cpp`, `src/worker/worker.hpp`
  - **Verification Suites & VGA RTL/Firmware Fixtures (25 files):** `tests/bench3d/cli_usage.py`, `tests/bench3d/gl_smoke.py`, `tests/bench3d/test_bench3d_headless.cpp`, `tests/launch/lifecycle.py`, `tests/plugin_tests.cpp`, `tests/pmod_ssd/check_symbols.py`, `tests/pmod_ssd/test_pmod_ssd.cpp`, `tests/smp/probe.py`, `tests/user_firmware/test_user_firmware.py`, `tests/user_rtl/probe.cpp`, `tests/user_rtl/test_user_rtl.py`, `tests/vga/fixtures/arm_fast160/arm_vga_fw.c`, `tests/vga/fixtures/arm_fast160/arm_vga_top.v`, `tests/vga/fixtures/vga160_div1/vga160_div1.v`, `tests/vga/fixtures/vga160_div4/vga160_div4.v`, `tests/vga/fixtures/vga640_div2/vga640_div2.v`, `tests/vga/fixtures/vga640_div4/vga640_div4.v`, `tests/vga/fixtures/vga_bars.vhd`, `tests/vga/fixtures/vga_bars_core.v`, `tests/vga/fixtures/vga_custom/vga_custom.v`, `tests/vga/fixtures/vga_skew/vga_skew.v`, `tests/vga/fixtures/zedboard_vga.xdc`, `tests/vga/test_vga_capture.cpp`, `tests/vga/test_vga_e2e.py`, `tests/vga/vga_probe.cpp`

## 3. Qualification Results

### Pre-Seal Verbatim Parallel-Safe CTest Logs (`-j4 -E '^phase7\.retained-evidence$'`)

| Profile | Build Warnings | Pre-Seal CTest Result | Elapsed | Log |
|---|---:|---|---:|---|
| `full-release` | 0 | **406 / 406 passed** | 256.89 s | [`logs/full-release-ctest.log`](logs/full-release-ctest.log) |
| `vhdl-ubsan` | 0 | **242 / 242 passed** | 126.11 s | [`logs/vhdl-ubsan-ctest.log`](logs/vhdl-ubsan-ctest.log) |

(`full-release` includes **23** `bench3d.*`, **23** `vga.*`, **4** `pmod_ssd.*`, **7** `user_rtl.*`, **5** `user_fw.*`, and **5** pre-seal provenance tests; `vhdl-ubsan` runs with **0** UBSan runtime errors and includes **19** headless `bench3d.*`, **22** `vga.*`, **4** `pmod_ssd.*`, **7** `user_rtl.*`, and **1** `user_fw.*` test.)

### Post-Seal Verification (After `seal-retained`)

Verified after sealing [`retained-sha256.json`](retained-sha256.json) (registered totals **407** in `full-release` and **243** in `vhdl-ubsan`):
- `ctest --test-dir build/full-release --output-on-failure -R '^phase(4|6|7)\.'`: **6 / 6 passed** (`phase4.source-integrity` **50** files, `phase4.retained-evidence` **6** artifacts, `phase6.source-integrity` **26** files verified at `0d0ac3f61568`, `phase6.retained-evidence` **5** artifacts, `phase7.source-integrity` **96** live-tree files, `phase7.retained-evidence` **5** artifacts)
- `ctest --test-dir build/vhdl-ubsan --output-on-failure -R '^phase(4|6|7)\.'`: **6 / 6 passed** (0 UBSan runtime errors)
- Targeted `bench3d.vga-demo-smoke` (`llvmpipe`, `1440×900`): `smpte_combined=10.14%` (`0xBBB`: 1.54%, `0xBB0`: 1.36%, `0x0BB`: 1.53%, `0x0B0`: 1.31%, `0xB0B`: 1.53%, `0xB00`: 1.34%, `0x00B`: 1.53%).

### Phase 7 Merged PR Ledger (`stable` History from `0d0ac3f6` to `0a9a5678`)

| PR | Merge Commit | Branch / Scope |
|---|---|---|
| **PR #37** | `daccb042ac900f487a233df0a30a414bf230cd9c` | `chore/phase7-m0a-velocity-agents-ctest` — `AGENTS.md` routing, `ADR-0002`, historical Phase 6 provenance (`0d0ac3f6`), parallel-safe CTest (`cmake/ParallelTestLimits.cmake`) |
| **PR #38** | `3f5ce72ee38c00386f6461ffd2b66302edb02a72` | `refactor/phase7-m0b-bench3d-modules-lab3d` (closes `#32`) — Modularized `apps/bench3d/` (`app_core`, `app_demo`, `app_session`, `artifacts`, `cli`, `fonts`, `net_meta`, `ui_*`) and defaulted `scripts/lab.py` to 3D workbench (`--legacy-2d` retained) |
| **PR #39** | `f3601c6c00c84c337f43ef60c352676e7e2069a7` | `feat/phase7-m1-user-rtl-xdc` (closes `#33`) — Custom user Verilog/SV/VHDL RTL drop-in (`tools/user_rtl.py`, `tools/zedboard_xdc.py`, `--rtl`/`--top`/`--xdc`/`--vhdl-std`), optional model ext ABI |
| **PR #40** | `b9737c0266a67ceb0541230d0622f43a72cb3115` | `feat/phase7-m2-firmware-linux-app` (closes `#34`) — Bare-metal `--firmware`, `--linux-app` userspace overlay, and `--rtl --mode arm`/`linux` AXI4-Lite PL co-sim (`tools/user_firmware.py`, `firmware/template/`, `guest/linux/`) |
| **PR #41** | `ebd54fdc9c74644e23f3c9e07996ac0fab4aeba2` | `feat/phase7-m3-pmod-ssd` (closes `#35`) — C11 `vzlab_pmod_ssd.so` plugin (`plugins/pmod_ssd/ssd.c`), POV mux runtime (`PmodCardRuntime`), and glowing 3D dual 7-segment card (`--pmod-ssd JA..JD|JA+JB|JC+JD`) |
| **PR #42** | `da49e21b9b92250601483bb3386e5e376e30b5c4` | `feat/phase7-m4a-vga-capture-backend` — Additive VGA capture backend (`src/worker/vga_capture.hpp`), companion SHM (`src/ipc/vga_visual.hpp`), PL & ARM VGA ABI, and 23 `vga.*` CTests |
| **PR #43** | `1d51a96750e4bdc5f01c0c94815a94938b46ea5c` | `chore/coderabbit-config` — Validated `.coderabbit.yaml` configuration |
| **PR #44** | `0a9a56787d18bda2d94bd08a09b68e74c7b9242a` | `feat/phase7-m4b-vga-monitor-ui` — Collapsible Virtual VGA Monitor UI (`apps/bench3d/ui_vga.cpp`), crisp nearest/smooth GL texture (`src/bench/3d/vga_texture.{hpp,cpp}`), `--vga-monitor`, and E2E/GL smoke CTests |

### Wise-Owl (`Claude Opus 5.5`, `high`) Native-GPU Visual Critique & PR #44 v3 Layout/Scaling Fixes

- **`apps/bench3d/ui_vga.cpp` (`feaf0716`, `54cf95a3`) & `tests/bench3d/gl_smoke.py`:** Following native-GPU visual inspection of the initial PR #44 VGA Monitor window, `feaf0716` cleared the floating bottom camera pill (`cam_bar_clear`), disabled window scrollbars (`ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse`), tightened window padding (`10×8`), and pre-measured wrapped footer height; `54cf95a3` tightened vertical chrome (`cam_bar_clear` `66→62 px`, `def_h` `484→488 px`, reduced footer gap/reserve) so the live `160×120` RTL VGA capture renders at an exact **`3.00×` (`480×360`)** integer-scaled bounding box inside the `1440×900` window.

## 4. Retained Artifacts & Omissions

- [`retained-sha256.json`](retained-sha256.json) seals all **5** files under `docs/validation/phase7/` (excluding itself): `source-integrity.json`, `qualification-summary.md`, `logs/full-release-ctest.log`, `logs/vhdl-ubsan-ctest.log`, and `logs/gpu-screenshot-probe.log`.
- Raw `~5.18 MB` uncompressed RGBA8 PNG captures (`phase7_seal_demo_dark.png`, `phase7_seal_demo_light.png`, `phase7_seal_live_vga160.png`, `phase7_seal_live_novga_light.png`, `~20.7 MB` total) are verified in scratch storage via [`logs/gpu-screenshot-probe.log`](logs/gpu-screenshot-probe.log) (full PNG chunk/CRC32/zlib/`0600` permission verification + SHA-256 digests + measured `480×360` VGA bounding box) rather than committed as large binary blobs in git.

## 5. Immutable Baseline Preservation

- `phase-1a-baseline` tag SHA: `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52` (immutable; verified by `phase4.retained-evidence`, `phase6.retained-evidence`, and `phase7.retained-evidence`)
- Frozen `main` / `origin/main` SHA: `eaa59d1e8deadf3c87472f0b75520dc30209f7dc` (immutable; verified by `phase4.retained-evidence`, `phase6.retained-evidence`, and `phase7.retained-evidence`)
- All **50** sealed Phase 4/5 sources in `docs/validation/phase4/source-integrity.json`, all retained qualification evidence under `docs/validation/phase4/**` and `docs/validation/phase6/**`, and historical Phase 6 source verification at `0d0ac3f615684403429258c876facb78b220d44b` remain untouched.

# Phase 4A–4C, Phase 5A & Phase 5B Qualification Summary (Phase 5C Provenance Sealing)

## 1. Host & Toolchain Environment

- **OS / Kernel:** Native Fedora release 44 (Forty Four), `Linux-7.3.3-200.fc44.x86_64-x86_64-with-glibc2.43`
- **Host Compiler:** `gcc (GCC) 16.2.1 20261029 (Red Hat 16.2.1-3)` (`-std=c++20` / `-std=c11`, `-Wall -Wextra -Wpedantic -Werror`, 0 compiler warnings across all 3 profiles)
- **Cross Compiler:** `arm-none-eabi-gcc (Fedora 15.2.0-4.fc44) 15.2.0`
- **Build System:** `CMake` + `Ninja 1.13.2` (clean `PATH=/usr/local/bin:/usr/bin:/bin`, no `ccache`)
- **Display & Live OpenGL Probe (`scripts/lab.py doctor --build build/full-release --probe --backend wayland`):**
  - Session env: `DISPLAY=:0`, `WAYLAND_DISPLAY=wayland-0`, `XDG_RUNTIME_DIR=/run/user/1000`
  - Probe result: `driver=wayland`, `frames=3`, `width=1160`, `height=800`, `phase=first-frame`, `close_reason=""`
  - Renderer: `AMD Radeon 860M Graphics (radeonsi, krackan1, ACO, DRM 3.64, 7.3.3-200.fc44.x86_64)`
  - OpenGL: `4.6 (Core Profile) Mesa 26.2.7`
  - Diagnostic log: [`logs/display-diagnostics.log`](logs/display-diagnostics.log)
- **TUN/TAP Device:** `/dev/net/tun` present (`crw-rw-rw-`)

## 2. Sealed Source Scope (`source-integrity.json`)

- **Manifest:** [`source-integrity.json`](source-integrity.json) (`schema_version: 1`)
- **Sealed Base Commit:** `33105740e952f2ace2f086be9154e8cbdd368c2d`
- **File Count:** 50 sealed files (`tools/phase4_provenance.py seal-sources`):
  - **Phase 4A–4C (17 files):** `apps/bench/main.cpp`, `src/bench/{controls,waveform,workspace}.hpp`, `src/ipc/protocol.hpp`, `src/sim/net.{cpp,hpp}`, `src/trace/{analyzer,capture,decoder}.{cpp,hpp}`, `tests/{analyzer_tests,bench_controls,decoder_tests,phase4c_tests}.cpp`
  - **Phase 5A (22 files):** `boards/zedboard/phase5a/{guest,hardware}.dts`, `cmake/Gem.cmake`, `guest/gem/{init.c,kernel.config}`, `scripts/bootstrap_gem.py`, `src/gem/{cadence_gem,tap_bridge}.{cpp,hpp}`, `src/gem/{gem_bus,gem_dma,gem_regs,phy_88e1512}.hpp`, `tests/gem/{CMakeLists.txt,integration.py,test_gem_dma.cpp,test_gem_platform.cpp,test_gem_regs.cpp,test_gem_tap.cpp}`, `tools/gem_{image,provenance}.py`
  - **Phase 5B (11 files):** `cmake/Pmod.cmake`, `include/vzlab/pmod_{acl,oled}_ext_v1.h`, `plugins/pmod_{acl/acl.c,oled/oled.c}`, `src/bench/pmod_widgets.hpp`, `src/sim/pmod_mux.hpp`, `tests/pmod/test_pmod_{acl,mux,oled,widgets}.cpp`

## 3. Qualification Results

### Pre-Seal Verbatim CTest Logs (`-E "^phase4\\.retained-evidence$"`)

| Profile | Build Warnings | Pre-Seal CTest Result | Elapsed | Log |
|---|---:|---|---:|---|
| `full-release` | 0 | **338 / 338 passed** | 82.54 s | [`logs/full-release-ctest.log`](logs/full-release-ctest.log) |
| `vhdl-release` | 0 | **183 / 183 passed** | 7.06 s | [`logs/vhdl-release-ctest.log`](logs/vhdl-release-ctest.log) |
| `vhdl-ubsan` | 0 | **183 / 183 passed** | 6.59 s | [`logs/vhdl-ubsan-ctest.log`](logs/vhdl-ubsan-ctest.log) |

### Post-Seal Full Unfiltered Qualification (After `seal-retained`)

Verified immediately after sealing [`retained-sha256.json`](retained-sha256.json):
- `ctest --preset vhdl-release -j4 --output-on-failure`: **184 / 184 passed**
- `ctest --preset vhdl-ubsan -j4 --output-on-failure`: **184 / 184 passed**
- `ctest --test-dir build/full-release -j4 --output-on-failure`: **339 / 339 passed**
- `cmake --build build/full-release --target test_phase4_provenance`: exit 0 (`phase4.source-integrity` + `phase4.retained-evidence` verified)

## 4. Retained Artifacts & Omissions

- [`retained-sha256.json`](retained-sha256.json) seals every file under `docs/validation/phase4/` (excluding itself).
- `docs/validation/phase4/screenshots/` is intentionally omitted (not fabricated) because `bench.qualify` produces headless simulation/IPC evidence and `scripts/lab.py doctor --probe` produces live OpenGL diagnostics without static PNG emission.

## 5. Immutable Baseline Preservation

- `phase-1a-baseline` tag SHA: `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52` (immutable; verified by `phase4.retained-evidence`)
- Frozen `main` / `origin/main` SHA: `eaa59d1e8deadf3c87472f0b75520dc30209f7dc` (immutable; verified by `phase4.retained-evidence`)
- Pre-existing qualification evidence under `docs/validation/**` outside `docs/validation/phase4/` remains untouched.

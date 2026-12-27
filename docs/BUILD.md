# Build and Setup Guide

Work in the root of your Linux or WSL2 checkout:

```bash
cd Virtual_ZedBoard_Lab
```

## Dependencies

SystemC **3.0.2**, Verilator **5.052**, and GHDL **6.0.0** are installed under `.deps/install/`.
Their exact upstream commits, download URLs, and archive SHA-256 values are in
`dependencies.lock.json` (use `vhdl-debug`, `vhdl-release`, `vhdl-ubsan`, or `studio-release` in `CMakePresets.json` for VHDL builds). The SystemC CMake package includes its release date:
`3.0.2.20251031`. Both the worker and SystemC use C++20 and the same host compiler;
SystemC's API/ABI check is enabled.

On the initial Fedora environment, install these small host build prerequisites
(the compiler, CMake, Ninja, make, Python and base Perl were already available):

```bash
sudo dnf install -y autoconf flex bison help2man perl-FindBin perl-Pod-Usage perl-Time-HiRes perl-JSON-PP libubsan
python3 scripts/bootstrap.py --jobs 4
```

The core bootstrap is explicit and idempotent, checks locked archive hashes, and
builds pinned sources locally under `.deps/`. CMake does not fetch dependencies.
Full dependency build logs are `.deps/logs/systemc.log` and `.deps/logs/verilator.log`;
`.deps/toolchain.json` records the observed build tools.

### Bootstrap Script Directory
Optional features use dedicated bootstrap scripts:
- `python3 scripts/bootstrap.py --jobs 4`: Core SystemC, Verilator, GHDL toolchains.
- `python3 scripts/bootstrap_desktop.py --jobs 4`: Desktop ImGui/SDL3 dependencies (`VZLAB_BENCH=ON`).
- `python3 scripts/bootstrap_arm.py --jobs 4`: Pinned QEMU Remote-Port & Cortex-A9 toolchain (`VZLAB_ARM=ON`).
- `python3 scripts/bootstrap_linux.py --jobs 6`: Minimal Linux kernel, device trees, and musl initramfs (`VZLAB_LINUX=ON`).
- `python3 scripts/bootstrap_dma.py --jobs 8`: Coherent DMA kernel drivers & overlays (`VZLAB_DMA=ON`).
- `python3 scripts/bootstrap_smp.py --jobs 8`: Dual-core SMP kernel & PSCI configuration (`VZLAB_SMP=ON`).
- `python3 scripts/bootstrap_gem.py --jobs 4`: Cadence GEM Ethernet Linux `macb` kernel & initramfs (`VZLAB_GEM=ON`, `VZLAB_GEM_LINUX=ON`).
Phase 3 features (`VZLAB_UART`, `VZLAB_SPI`, `VZLAB_I2C`) reuse existing ARM/Linux dependencies without new bootstrap steps.

The first source archives were retrieved by immutable commit from the official
repositories. Their hashes are locally recorded download identities, not an
independent upstream signature verification. The `vUNKNOWN-built...` suffix in
Verilator's banner is expected for a commit archive without a `.git` directory;
the lock identifies its exact source. Reproduction means pinned source, commands
and semantic results; bit-for-bit binary reproducibility is not claimed.

## Debug build and tests

```bash
cmake --preset headless-debug
cmake --build --preset headless-debug
ctest --preset headless-debug
```

Every semantic case gets a fresh OS process. CTest timeouts contain each process;
the negative-control wrapper also has an independent child-process timeout. A
crash, signal, unexpected error, or timeout is a failure, never a successful
negative control.

## Demonstration

```bash
./build/headless-debug/vzlab-plsim --cycles 8 --trace build/headless-debug/demo.csv
./build/headless-debug/vzlab-plsim --until-ps 25000
./build/headless-debug/vzlab-plsim --step-edges 6
./build/headless-debug/vzlab-plsim --cycles 8 --pause-at-ps 12000
./build/headless-debug/vzlab-plsim --interactive --trace build/headless-debug/interactive.csv
```

The CLI fixture uses a 100 MHz clock (10,000 ps period), with its first rising edge
at 5,000 ps. Reset releases at 2,000 ps. It schedules stimulus changes exactly at
5,000 and 25,000 ps, plus an open-drain pull-low at 32,000 ps and release at 42,000 ps.
All displayed states are settled, paused boundaries. No time advances while the
interactive command loop waits for input. `step` advances to the next source-clock
transition, so two steps normally make a full clock cycle.

Interactive examples:

```text
run 5000
pause
snapshot
drive 15000 stimulus 0
step
run 35000
trace build/headless-debug/interactive-checkpoint.csv
quit
```

External drives must be scheduled strictly after the current committed time.
Edge-coincident drives at future times are supported and have post-edge semantics.
The console is synchronous; asynchronous command admission belongs to later IPC.
Paths with whitespace are supported by the `--trace`/`--model` arguments, but the
minimal interactive command parser does not implement shell-style path quoting.

## Release and undefined-behavior checks

```bash
cmake --preset release
cmake --build --preset release
ctest --preset release
cmake --preset ubsan
cmake --build --preset ubsan
ctest --preset ubsan
```

UBSan instruments the project, model adapter, generated RTL and Verilator runtime.
The pinned SystemC dependency remains a normal release build. This is not a claim
of ASan/TSan coverage or a sanitizer-instrumented SystemC build.

To capture all build/test logs, a source-hash manifest, host package inventory,
demo output and three benchmark trials per capture mode:

```bash
python3 scripts/validate.py
```

This explicitly reruns verification and replaces the generated evidence in
`docs/validation/`; ordinary configure/build does not run it.

## Throughput

```bash
./build/release/vzlab-plsim --cycles 100000 --benchmark
./build/release/vzlab-plsim --cycles 100000 --benchmark --trace build/release/benchmark.csv
```

Metrics report source rising edges per wall second and simulated seconds per wall
second for the standalone unbatched `vzlab-plsim` fixture. The measured interval
includes simulation, trace collection/canonicalizing when enabled, and final
console reporting, excluding dependency setup, process startup/elaboration, and
writing CSV to disk.

For 100 MHz real-time (`1× RT`) and GHz-class batched PL execution (`1,648.22 Mcyc/s`
Turbo on `teiler_zaehler_top`), Phase 7.5 provides the additive
`vzlab_model_batch_entry_v1` fast-path ABI and `--pacing realtime|max`; see
[the Phase 7.5 benchmark dossier](benchmarks/phase75-realtime-100mhz-pl.md).

## Primary build references

The build uses the official [SystemC CMake installation guidance](https://github.com/accellera-official/systemc/blob/3.0.2/INSTALL.md)
and [Verilator Linux source installation](https://verilator.org/guide/latest/install.html).
The generated model uses Verilator's [CMake integration and plain C++ output](https://verilator.org/guide/latest/verilating.html).

## Optional pin-level SPI fixture

`VZLAB_SPI=ON` requires the existing ARM/Linux optional dependencies. There is
no extra download or upstream patch. Add it to the existing full configuration,
then launch `build/spi-debug/vzlabctl --spi --uart-pty serve` (or `scripts/lab.py --profile spi`) and resume through
the CLI or bench. `--spi --smp` preserves the two-core profile. The controller
(`0x43C20000`, `designs/spi/registers.json`) and external EEPROM are compiled from project VHDL and public C11 sources;
see [ARCHITECTURE_V2_1.md](ARCHITECTURE_V2_1.md) and [MANUAL_QUICKSTART.md](MANUAL_QUICKSTART.md).
Keep VZLAB_SPI=OFF for independent PL-only builds; fresh caches default OFF.

## Optional I2C peripheral fixture

`VZLAB_I2C=ON` requires ARM/Linux dependencies. It integrates a synthesizable
I2C master (`0x43C30000`, `designs/i2c/registers.json`) with open-drain SCL/SDA pin resolution and the public C11 register device.
Launch with `--profile i2c` in `scripts/lab.py`; the lower-level `vzlabctl` takes `--i2c serve` instead. See [ARCHITECTURE_V2_1.md](ARCHITECTURE_V2_1.md) and [MANUAL_QUICKSTART.md](MANUAL_QUICKSTART.md).


## Foreground lab launch

The 3D Studio PL build also has a named CMake preset (no manual `-D` flags; enables `VZLAB_VHDL=ON` and `VZLAB_BENCH=ON` in `build/studio-release`):

```bash
python3 scripts/bootstrap_desktop.py --jobs 4
cmake --preset studio-release
cmake --build --preset studio-release
python3 scripts/lab.py --build build/studio-release --profile pl
```

The explicit equivalent follows.

After the explicit pinned bootstrap, a graphical PL build needs only:

```bash
python3 scripts/bootstrap_desktop.py --jobs 4
cmake -S . -B build/launch-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON
cmake --build build/launch-release -j4
python3 scripts/lab.py --build build/launch-release --profile pl
```

For the existing ARM demos, perform their explicit bootstrap from the phase
contracts, then add `VZLAB_ARM`, `VZLAB_LINUX`, `VZLAB_DMA`, `VZLAB_SMP`,
`VZLAB_UART`, `VZLAB_SPI` and `VZLAB_I2C` as needed. The launcher verifies the
chosen build's compiled paths and receipts; it never configures/builds/downloads.
Use `--headless` with a desktop-disabled build. See the
[manual quickstart](MANUAL_QUICKSTART.md) for all eight profiles, private status,
controls, current UART endpoint and cleanup; [diagnostics](DESKTOP_DIAGNOSTICS.md)
for the rendering/visibility distinction; and [native Fedora](NATIVE_FEDORA.md) for the
qualified native Fedora 44 setup. Use fresh validation output:

```bash
python3 scripts/validate_launch.py --output build/new-launch-evidence --jobs 4
```

## Building the Linux download

`packaging/build.sh [version]` creates `build/package/virtual-zedboard-<version>-linux-x86_64.tar.xz` and its checksum. It needs `podman` and `rsync`. Everything compiles in an Ubuntu 24.04 container from a copy of the working tree, so this checkout and its `.deps/` stay as they are.

- `VZLAB_PORTABLE=ON` lets the programs find their files relative to themselves (`src/common/installed_path.hpp`). It covers the PL profile only. Normal builds keep their compiled paths and the build identity check.
- `packaging/smoke.sh <download> [image ...]` unpacks the download in clean containers as a normal user, installs only the packages named in the student guide, and opens designs with and without the studio.

# Native Fedora Setup — Qualified on Native Fedora 44

The native Linux x86-64 workstation path is **Qualified on Native Fedora 44** (`x86_64`, kernel `7.3.3-200.fc44.x86_64`) using the pinned offline dependencies and CMake presets:
- **Host & Cross Toolchains:** GCC `16.2.1`, `arm-none-eabi-gcc` `15.2.0`, Ninja `1.13.2`, `/dev/net/tun` present.
- **Wayland / OpenGL Live Probe:** `driver=wayland`, `frames=3` (`1160x800`) on `AMD Radeon 860M Graphics` (`OpenGL 4.6 (Core Profile) Mesa 26.2.7`).
- **Qualified CTest Suites:** **339 / 339** `build/full-release`, **184 / 184** `build/vhdl-release`, **184 / 184** `build/vhdl-ubsan` (retained in [`validation/phase4/qualification-summary.md`](validation/phase4/qualification-summary.md)).
- **Clean Checkout Hygiene:** Use a clean native checkout and fresh `.deps`/builds; do not reuse absolute-path WSL binaries or receipts.

On a native Fedora graphical login, install build/display prerequisites explicitly
(package versions come from that host; record `rpm -q`/compiler versions):

```bash
sudo dnf install gcc gcc-c++ cmake ninja-build make git python3 perl autoconf \
  flex bison help2man patch dtc libubsan zlib-devel glib2-devel pixman-devel \
  perl-FindBin perl-Pod-Usage perl-Time-HiRes perl-JSON-PP \
  libX11-devel libXext-devel libXcursor-devel libXfixes-devel libXi-devel \
  libXrandr-devel libXScrnSaver-devel libXtst-devel libXinerama-devel \
  wayland-devel wayland-protocols-devel libxkbcommon-devel libdrm-devel \
  mesa-libEGL-devel mesa-libGL-devel libglvnd-devel
```

Authenticate GitHub outside chat, then clone the private repository using your
existing authorized account. For the PL-only graphical lab:

```bash
git clone https://github.com/aa-dev01/Virtual_ZedBoard_Lab.git
cd Virtual_ZedBoard_Lab
python3 scripts/bootstrap.py --jobs 4
python3 scripts/bootstrap_desktop.py --jobs 4
cmake -S . -B build/native-release -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DVZLAB_VHDL=ON -DVZLAB_BENCH=ON
cmake --build build/native-release -j4
python3 scripts/lab.py doctor --build build/native-release --probe \
  --output build/native-doctor-NEW
python3 scripts/lab.py --build build/native-release --profile pl
```

The explicit bootstrap verifies locked source/archive hashes. Normal configuration
and launch never download. Core pins are SystemC 3.0.2/Verilator 5.052/GHDL 6.0.0;
SDL 3.2.28/ImGui 1.92.6 provide the existing OpenGL3.3 bench. No QEMU or ARM SDK is
needed for this PL profile. Use the real desktop's DISPLAY/WAYLAND_DISPLAY and
XDG_RUNTIME_DIR; don't invent them in an SSH/text-only session. Choose
`--backend x11` for XWayland or `--backend wayland` only when the actual backend
and socket are available. Both require qualification on that native host.

For the full ARM-family, GEM Ethernet, and Pmod demos, add the explicitly needed setup:

```bash
python3 scripts/bootstrap_arm.py --jobs 4
python3 scripts/bootstrap_linux.py --jobs 4
# For DMA, SMP, and GEM Ethernet:
python3 scripts/bootstrap_dma.py --jobs 4
python3 scripts/bootstrap_smp.py --jobs 4
python3 scripts/bootstrap_gem.py --jobs 4
cmake -S . -B build/native-release -DVZLAB_ARM=ON -DVZLAB_LINUX=ON \
  -DVZLAB_DMA=ON -DVZLAB_SMP=ON -DVZLAB_UART=ON -DVZLAB_SPI=ON -DVZLAB_I2C=ON \
  -DVZLAB_GEM=ON -DVZLAB_GEM_LINUX=ON -DVZLAB_PMOD=ON
cmake --build build/native-release -j4
python3 scripts/lab.py --build build/native-release --profile i2c
python3 scripts/lab.py --build build/native-release --profile gem
```

ARM-only requires ARM bootstrap/`VZLAB_ARM`; Linux/SPI/I2C additionally require the
Linux bootstrap/`VZLAB_LINUX`; GEM Ethernet requires `bootstrap_gem.py`/`VZLAB_GEM`
(and `VZLAB_GEM_LINUX` for Linux `macb` integration); Pmod plugins require `VZLAB_PMOD`.
DMA and SMP require their existing overlays/kernels.
The full example intentionally enables all demos; no automatic broad workspace
configuration is introduced. See the phase contracts for boot/GDB and fixed-time
limits. QEMU remains the pinned AMD integration and guest code remains ordinary.

Note on display qualification: Wayland + OpenGL 4.6 (`Mesa 26.2.7` on `AMD Radeon 860M Graphics`)
is qualified on Native Fedora 44; when deploying on a different GPU driver, XWayland/X11 session,
or high-DPI display configuration, retain a fresh `scripts/lab.py doctor --probe` log and manual
rendering check for that host.

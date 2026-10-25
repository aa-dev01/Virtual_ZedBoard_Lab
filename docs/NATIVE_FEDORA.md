# Native Fedora setup — prepared, not yet natively qualified

The available development host is Fedora 44 **inside WSL2**. It is not evidence
of a native Fedora boot/graphics session. These commands prepare a reproducible
native Linux x86-64 path using the same pinned dependencies; actual native Fedora
qualification remains **unverified** unless separately executed and recorded.
No emulator backend or dependency pin is changed. Use a separate native checkout
and fresh `.deps`/builds; do not reuse absolute-path WSL binaries/receipts.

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

For the existing ARM-family demos, add only the explicitly needed setup:

```bash
python3 scripts/bootstrap_arm.py --jobs 4
python3 scripts/bootstrap_linux.py --jobs 4
# For DMA and SMP as well:
python3 scripts/bootstrap_dma.py --jobs 4
python3 scripts/bootstrap_smp.py --jobs 4
cmake -S . -B build/native-release -DVZLAB_ARM=ON -DVZLAB_LINUX=ON \
  -DVZLAB_DMA=ON -DVZLAB_SMP=ON -DVZLAB_UART=ON -DVZLAB_SPI=ON -DVZLAB_I2C=ON
cmake --build build/native-release -j4
python3 scripts/lab.py --build build/native-release --profile i2c
```

ARM-only requires ARM bootstrap/VZLAB_ARM; Linux/SPI/I2C additionally require the
Linux bootstrap/VZLAB_LINUX. DMA and SMP require their existing overlays/kernels.
The full example intentionally enables all demos; no automatic broad workspace
configuration is introduced. See the phase contracts for boot/GDB and fixed-time
limits. QEMU remains the pinned AMD integration and guest code remains ordinary.

Before calling the native setup qualified, retain a fresh full validation run,
actual backend/driver versions and a genuine visible/manual-input observation,
separate from rendering probes. WSLg screenshots and author WSL execution cannot
certify native Fedora, Wayland, high-DPI or another GPU driver.

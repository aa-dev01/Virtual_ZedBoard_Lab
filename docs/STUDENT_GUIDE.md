**English** | [Deutsch](STUDENT_GUIDE.de.md)

# Student guide

A ZedBoard on your screen. Open your VHDL or Verilog design, flip a switch, see the LED light up. You need no board and no Vivado.

## 1. What you need

- 64-bit Linux on an Intel or AMD processor: Ubuntu 24.04, Fedora 40, Debian 13 or newer
- About 400 MB of free disk space, most of it for the C++ compiler
- Python 3, a C++ compiler and two graphics libraries. Install them once:

| System | Command |
| :--- | :--- |
| Ubuntu, Debian, Mint | `sudo apt install python3 g++ libfreetype6 libgl1` |
| Fedora | `sudo dnf install python3 gcc-c++ freetype libglvnd-glx` |
| Arch | `sudo pacman -S python gcc freetype2 libglvnd` |

Windows (through WSL2) has not been tested with this version. macOS is not supported.

## 2. Install and start

1. Download `virtual-zedboard-…-linux-x86_64.tar.xz` from the [releases page](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/releases).
2. Unpack it, for example in your home folder. A double click works, or use a terminal:
   ```bash
   tar -xf virtual-zedboard-*-linux-x86_64.tar.xz
   cd virtual-zedboard-*-linux-x86_64
   ```
3. Start it:
   ```bash
   ./virtual-zedboard
   ```

If something is missing, the program tells you what to install. To remove it, delete the folder.

## 3. Your first design

```bash
./virtual-zedboard example
```

This opens `example/switches_and_leds.vhd`. The first start compiles the design, which takes a few seconds.

1. Click a switch on the board, or press a key from `1` to `8`. The LED above it lights up.
2. Hold the centre button (or the `Enter` key). The LEDs now show a running counter.
3. Open `example/switches_and_leds.vhd` in an editor and change `led <= sw;` to `led <= not sw;`. Save it, then press `F5` in the studio. The new design replaces the old one.

## 4. Open your own project

Press `Ctrl+O`, or drag one of these onto the window:

- a Vivado project (`.xpr`) or a project archive (`.xpr.zip`)
- a folder with your `.vhd` or `.v` files and one `.xdc`
- a single VHDL or Verilog file

It also works from the terminal: `./virtual-zedboard path/to/my_project.xpr`

**Pins:** your `.xdc` file is used, as in Vivado. Without one, ports are matched by name: `clk`, `sw`, `led`, `btnc`, `btnu`, …

## 5. The most useful keys

| Key | Action |
| :--- | :--- |
| `Ctrl +` / `Ctrl -` | Larger or smaller text |
| `Space` | Run or pause |
| `S` | One clock cycle (10 ns) |
| `1` to `8` | Switches SW7 to SW0, from left to right |
| Arrow keys, `Enter` | Push buttons |
| `Ctrl+1` / `Ctrl+2` / `Ctrl+3` | Board, waveforms, VGA monitor |
| `F5` | Rebuild after you changed your code |
| `F1` | All shortcuts |

**Too fast to see?** Your design runs at 100 MHz. Choose a slow-motion speed next to the clock in the top bar to watch a counter step by step.

## 6. When something does not work

| Problem | What to do |
| :--- | :--- |
| A build error appears | The message names the file and line. Fix it there, save, press `F5`. |
| An LED or switch does nothing | Press `I`. The **Board** tab lists inputs that have no pin. Compare the names in your `.xdc` with your ports. |
| "Uses Xilinx IP" | IP cores (Clocking Wizard, Block RAM Generator, …) and block designs cannot be simulated here. Use plain VHDL or Verilog instead. |
| The 3D view is slow or stays black | Start with `./virtual-zedboard --software`. It is slower, but works without a graphics driver. |
| Something else | Run `./virtual-zedboard doctor` and add its output to an [issue](https://github.com/aa-dev01/Virtual_ZedBoard_Lab/issues). It contains details of your system, so read it first. |

## 7. What it does not replace

This is for learning and testing at home. It simulates your logic, not the chip: it does not check timing, chip usage, or whether Vivado accepts the design. Before you hand something in, run it through Vivado and on the real board.

Only open designs you trust. They are compiled and run as a program with your user rights.

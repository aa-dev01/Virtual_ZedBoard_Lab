# Third-party software

Virtual ZedBoard Lab itself is under the [MIT License](LICENSE). The parts below belong to other
projects and keep their own licenses.

## In this repository

| Part | License |
| :--- | :--- |
| `assets/fonts/` (Inter, Adwaita Mono) | SIL Open Font License 1.1, see the license files next to the fonts |
| `patches/` | Each patch follows the license of the project it changes (QEMU: GPL-2.0-or-later, libsystemctlm-soc: MIT) |

## Included in the Linux download

The license texts are in its `licenses/` folder. Exact versions, source addresses and checksums are
in `dependencies.lock.json` and `desktop-dependencies.lock.json`.

| Part | Used for | License | Source code |
| :--- | :--- | :--- | :--- |
| GHDL 6.0.0 | Reads VHDL (separate program) | GPL-2.0-or-later | <https://github.com/ghdl/ghdl/tree/v6.0.0> |
| Verilator 5.052 | Turns Verilog into a simulation (separate program and headers) | LGPL-3.0-only or Artistic-2.0 | <https://github.com/verilator/verilator/tree/ea338be98e1e838d3518809ce8899f85a009963c> |
| SystemC 3.0.2 | Simulation kernel | Apache-2.0 | <https://github.com/accellera-official/systemc/tree/70b0fc8e4a74acc677b0fc73cea08f940c2115d5> |
| SDL 3.2.28 | Window and input | Zlib | <https://github.com/libsdl-org/SDL/tree/7f3ae3d57459e59943a4ecfefc8f6277ec6bf540> |
| Dear ImGui 1.92.6 | User interface | MIT | <https://github.com/ocornut/imgui/tree/6ded5230d043aa32c755e65c910c2af5002fb9f9> |

## Names

ZedBoard, Digilent, Avnet, Xilinx, AMD, Zynq and Vivado are names of their owners. This is an
independent student project. It is not made or endorsed by them.

# Audit experiments: reproduction notes

All runs: 20 Oct 2026, macOS 26.4.1 arm64 (Apple M1 Max), Apple clang 21.0.0, `-std=c++20`.
**Not the target OS.** Rerun on the Linux CI image before relying on any timing number.

| Tool | Version / provenance | Integrity |
|---|---|---|
| Verilator | 5.052 (2026-09-05), Homebrew bottle `arm64_tahoe`, run from a local folder with `VERILATOR_ROOT=…/share/verilator` | sha256 `e7feb1dd658e25f1fb18ee4b1ef4f54e865685041f59f02c1f1b19aa6acba3bb` (matches Homebrew metadata) |
| SystemC | 3.0.2, Accellera source tag `3.0.2`, CMake Release, static, `CMAKE_CXX_STANDARD=20` | sha256 `9b3693ed286aab958b9e5d79bb0ad3bc523bbc46931100553275352038f4a0c4` |
| GHDL | 6.0.0 (`6.0.0.r0.ge589c698c`), `ghdl-llvm-6.0.0-macos15-aarch64.tar.gz`, GitHub release | sha256 `69beb5913a490b5971980bd045af6a63b6f52e861b444fa990bffac436587478` (matches Homebrew cask) |
| libsystemctlm-soc | `788e8b24b5d658780a55e97511082b1540fe92ab` (2026-06-26) | git |
| Xilinx/qemu | `488775712d92e26f0bae2af8993a2f073371004b` (2026-10-01), `VERSION` 10.2.4 | git (sparse; read only) |
| qemu-devicetrees | `f5fc4213431edb730a8b808119c693f34d863822` (2026-10-09) | git (read only) |
| systemctlm-cosim-demo | `b36e1dd35265528918b32c8924baa6bf2f41e3c6` (2026-06-23) | git (read only) |
| libsigrokdecode | `71f451443029322d57376214c330b518efd84f88` (2024-10-01), `configure.ac` says 0.6.0 | git (read only) |

Environment used by every command below:

```bash
export VERILATOR_ROOT=<verilator>/share/verilator SYSTEMC_HOME=<systemc-install>
export PATH=<verilator>/bin:<ghdl>/bin:$PATH
```

macOS-only link quirk: SystemC 3.0.2 `sc_cor_qt.cpp` uses `__attribute__((weakref))` for the ASan fiber hooks. A non-ASan Mach-O link therefore needs
`-Wl,-U,___sanitizer_start_switch_fiber -Wl,-U,___sanitizer_finish_switch_fiber`. ELF/Linux does not need this.

## E1: SystemC/Verilator boundary (`e1_systemc_verilator/`)

```bash
verilator --cc --build -j 8 --prefix Ve1 --top-module e1_top -CFLAGS "-O2 -std=c++20" e1_top.v
./build.sh e1_main.cpp -o e1
for m in uniform oneeval skew stim-hop immediate-adapter-first+hop immediate-dev-first+hop \
         uniform-dev-first+hop loop watchdog boundary; do E1_ORDER=1 ./e1 $m; done
./build.sh e1_bench.cpp -o e1_bench && for m in bare sc sc+dev; do ./e1_bench $m; done
```

The expected values are derived in the header comment of `e1_main.cpp` from flop semantics (a flop samples the pre-edge value). They do not come from any implementation. Observed output: `e1_output.txt`.

## E2: VHDL ingestion (`e2_vhdl_ingest/`)

```bash
ghdl -a --std=08 e2_init.vhd e2_od.vhd e2_meta.vhd tb_e2.vhd
for tb in tb_init tb_od tb_meta; do ghdl -e --std=08 $tb && ./$tb > ref_$tb.txt; done     # native reference
for top in e2_init e2_od e2_meta; do ghdl --synth --std=08 --out=verilog $top.vhd -e $top > ${top}_synth.v; done
verilator --cc --build --assert --threads 1 --pins-inout-enables --x-assign unique --x-initial unique \
  --top-module e2_od --prefix Ve2_od -Mdir obj_e2_od e2_od_synth.v            # doc's verification profile
# harness: clang++ -DE2_OD|-DE2_INIT|-DE2_META|-DE2_OD3 e2_harness.cpp <model>.a libverilated.a
./run_e2_init +verilator+seed+N +verilator+rand+reset+2 > dut.txt
python3 -I compare.py ref_tb_init.txt dut.txt 2
# reduced tristate repro:
verilator --cc --pins-inout-enables --top-module t_two tri/t_two.v  # -> sda__en = 1U
```

Observed output: `e2_output.txt`.

## E3: tlm2axilite bridge under reset (`e3_axilite_transactor/`)

```bash
clang++ -std=c++20 -O1 -DSC_ALLOW_DEPRECATED_IEEE_API -I $SYSTEMC_HOME/include -I <libsystemctlm-soc> \
  e3_main.cpp $SYSTEMC_HOME/lib/libsystemc.a -o e3
./e3 widths; ./e3 reset-during-AW; ./e3 reset-during-W
```

`reset-during-AW` is the control: it must return an error and recover. `reset-during-W` is the probe. Observed output: `e3_results.txt`.

## E4: SystemC single elaboration (`e4_systemc_restart/`), a follow-up probe after the audit

```bash
clang++ -std=c++20 -O1 -I $SYSTEMC_HOME/include restart_probe.cpp $SYSTEMC_HOME/lib/libsystemc.a -o restart_probe && ./restart_probe
```

Observed on SystemC 3.0.2: creating a module after `sc_start` is rejected ("insert module failed: simulation running"), and calling `sc_start` after `sc_stop` is rejected. In-process "worker restart" is therefore impossible; a restart must restart the process. Output: `restart_probe_output.txt`.

### E1 follow-up (after the audit): `clkres-all+hop`

The clock is resolved for every consumer (RTL adapter and device), and stimulus also goes through the resolver. Observed: the flop chain stays correct, but stimulus at an edge timestamp is sampled at that edge (`s_cap=n`). Kernel clocks therefore have to bypass the resolver for post-edge stimulus semantics to hold. Output: `e1_systemc_verilator/e1_clkres_output.txt`.

# Virtual ZedBoard Lab — headless core and native engineering bench

This is the project entry point for the **new headless implementation**. The four
original handoff/audit documents, including the original `README.md`, are preserved.
The v2.1 amendment in `Virtual_ZedBoard_New_Chat_Prompt.md` governs conflicts.

Start with [build and run instructions](docs/BUILD.md), the
[semantic contracts and test map](docs/PHASE1A.md), and the
[current progress record](docs/PROGRESS.md).

For branch conventions, dependency setup, full validation and reviews pinned to
an exact commit, see [CONTRIBUTING.md](CONTRIBUTING.md).

`vzlab-plsim` runs real compiled SystemVerilog through a private model module, a
SystemC clock/reset source, external combinational ROM, an external clocked flop,
and an open-drain pin. It provides bounded runs, edge stepping, pause/resume,
four-state resolution, canonical raw CSV traces, and passive oscillation detection.

These are **fresh fixtures written from the documented contracts**. None is a copy
or reproduction of Claude's unavailable experiment sources. Historical performance
and ABI claims are not counted as current verification.

The VHDL ingestion and public device plugin slices of Phase 1B are implemented;
see [VHDL build and qualification](docs/VHDL.md), [observed VHDL results](docs/VHDL_RESULTS.md)
and [public C ABI, lifecycle and validation](docs/PLUGINS.md). Reviewed Phase 1B
is merged into `stable`. Phase 1C's native bench, supervised simulation worker
and shared-memory IPC are implemented on `feat/native-bench-ipc`; see
[contracts and launch commands](docs/PHASE1C.md) and
[actual validation results](docs/NATIVE_BENCH_RESULTS.md). PR #3 remains unmerged
for independent review. ARM/QEMU and physical-board fidelity remain outside scope.

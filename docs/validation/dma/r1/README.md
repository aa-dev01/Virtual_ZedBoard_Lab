# Phase 2C R1 evidence — author execution

Reviewed head 329da610 and base 3b2b8d3 are preserved. Qualification source is
`7081d82c8a686d02f691bc760d2055aea2646466`; the final documentation/evidence
commit must match all 190 implementation hashes. See
[PHASE2C_R1.md](../../../PHASE2C_R1.md) for results, contract and limits.

- `reproduction-reviewed/`: before production edits, all 188 hashes matched;
  native GHDL, frozen compiled RTL and unchanged production adapter reproduced
  later-edge issue. Adapter CANCEL 210ns -> new write 220ns. Initial fixture
  snapshots/hashes and its corrected second-read test datum remain preserved.
- `final-regression-sensitivity/`: final regression oracle against the reviewed
  VHDL/DSO detects read/write response-coincident issue and final-write outcome
  specifically, without treating a timeout as detection. All original native/
  compiled observation files and nine adapter case logs are retained.
- `focused-attempt1/`, `focused-attempt2/`, `focused-attempt3/`: successive
  focused author runs. Final focused 11/11 includes 15 native cases, 270 compiled
  case/seed pairs and nine real-adapter timing cases with subsequent transfers.
- `full-attempt1/`: fresh Debug/Release/UBSan 180/180 each, all 169 reviewed
  names, PL-only 91/91, actual QEMU/Linux/RTL/IRQ/lifecycle/GDB and WSLg display.
  Release additionally runs original Linux/UIO and PL-only display. All190 source
  hashes and per-profile dependency/netlist/compiler/artifact receipts are saved.
  The deep source check verifies actual kernel/SDK trees, archive, ancestry/tag.

Each full profile has 1,199,088 new cancellation full-field native/compiled
comparisons (zero, one and 16 recorded random seeds), plus the retained original
621,720 DMA comparisons. All expected-known metavalues fail. Native and compiled
outputs additionally face independent handshake/memory/byte/IRQ assertions.

`evidence-sha256.json` covers retained evidence except itself and disposable
`work/` caches. Earlier Phase 2C evidence remains unchanged. These runs are author
execution; independent review supplied R1 and has not approved the correction.
The PR remains unmerged. No next milestone is started.

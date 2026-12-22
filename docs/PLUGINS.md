# Phase 1B public device boundary

This is a fresh, **provisional** native ABI. The historical candidate header and
experiment sources remain unavailable; no compatibility with unseen bytes is
claimed. The v2.1 lifecycle amendment governs this implementation. PR #1 was
merged with the approved head-SHA guard as
`7629b16766941c55e89aaab6cc56760a8d909fdc`; this slice starts there.

## ABI decisions

`include/vzlab/plugin_v1.h` is independent of SystemC and C++ headers. It compiles
under strict C11 and C++20. There is one exported DSO symbol,
`vzlab_plugin_entry_v1`. Tables use major/minor/size headers; major mismatch,
truncated required prefixes, unsupported flags and missing callbacks are rejected.
Newer minors can use the complete required prefix; optional tails are size-checked.
Unknown extensions return NULL. Host/plugin tables are immutable borrowed storage;
the plugin owns its opaque instance and destroys it with its own allocator.

The supported local layout is 64-bit little-endian with 8-byte value alignment:
16-byte ABI header, 32-byte logic/value, 80-byte timestamped event, 48-byte typed
inline message, 32-byte event batch/instance descriptor and 88-byte host/plugin
tables. Required table prefixes are 80 bytes. Static assertions cover offsets and
sizes in both languages. Event arrays have explicit aligned strides and a 4,096
record consumer limit. These native pointers/layouts are not IPC or serialization.
No STL, exceptions, kernel, renderer or GUI objects cross the boundary.

Only connect may resolve names and acquire integer pin/driver handles. The host
supplies a per-instance name-to-net grant map with read/subscription/drive rights,
width and drive mode. Hot calls use only handles. Every call checks callback phase,
owner thread/context, handle slot/generation, instance ownership and rights. Values
must have canonical disjoint bits/X/Z masks and width 1..64. Open drain accepts
zero or Z release. X/Z reaching a binary RTL input produces the central diagnostic.

## Transactions and lifecycle

The order is create, transactional connect, reset/start under asserted RTL reset,
settle, then normal clock progression. The existing unpublished initial eval first
establishes reset-edge history; cold plugin setup follows the real assertion edge.
Push-pull ports have a declared host setup zero, open drain starts released; this
does not initialize arbitrary internal RTL registers. Failed connect retires all
bindings and native driver rights and destroys the unconnected instance safely.

Reset/start/dispatch calls stage drives, timer changes and inline headless telemetry.
Each callback snapshots committed resolved channel values. Reads never observe
its staged drives. Success commits the complete transaction into deferred Net
updates; failure discards it, preserves private plugin mutations, faults the whole
session and prevents all normal admission/advancement/publication. No retry occurs.
The host retains the diagnostic. Host storage is preallocated and service requests
reserve logical capacity before returning OK; rejected requests change no staged
state or output arguments. A plugin can handle a capacity rejection and return OK
to commit its earlier accepted requests. Process-wide memory exhaustion or native
plugin corruption is not a recoverable transaction guarantee.

Limits per instance are bounded by 128 service operations/bindings/publications
and 64 timers; defaults are 64 operations, 128 bindings/publications and 64 timers.
There are at most 32 cold instance slots and shared fixed pools of 128 bindings,
128 telemetry messages and 64 timers. Telemetry is bounded retained headless data,
not UI delivery; a full queue returns E_CAPACITY. Bulk buffers, extension-backed
state/checkpoints and optional presentation factories are not implemented.

Timers use instance cookies and relative ps delays. Rearming replaces a cookie;
cancellation is transactional. Equal deadlines follow accepted insertion order.
The kernel advances to each admission horizon and settles scheduled clock work
before due timers dispatch. Each timer's deferred drives settle before the next
timer reads. Timers precede the same-time external command batch; both are after
scheduled clock activity. Zero timers run after callback return/settling. The
passive per-time callback budget catches zero-timer loops without a watchdog.
Actual pending deadlines schedule a SystemC wakeup; no idle polling event exists.
If a pin callback arms an earlier deadline inside sc_start, that wakeup requests
sc_pause and returns to the owner. The owner settles current kernel work, admits
the timer transaction and continues toward the original run target. This also
covers dynamically armed zero timers without giving the timer callback recursive
kernel access or relying on a guessed delta count.

Pause preserves timers and pending drives. Stop is a separate lifecycle callback,
not sc_stop; its service effects are unavailable. Retirement invalidates the instance
generation and frees its timer slots synchronously, before the stop callback. Each
retired entry increments the stale-event diagnostic exactly once. This cleanup also
survives stop callback failure; the next device callback can use the slots without
an intervening settle or time advance. Dispatch retains defensive generation checks.
The callback runs once after successful connect, including fault cleanup, followed
by driver release and destroy. Teardown
never resumes a failed session. Adding/replacing devices after elaboration is
rejected. Modules remain mapped for process lifetime; replacement requires a fresh
worker process and never relies on dlclose unmapping code. Native plugins are
trusted process participants, not a memory-safety or crash-containment sandbox.

## Devices and reproduction

`plugins/rom/rom.c` responds to subscribed address changes with `(addr*13+7)&255`.
It also offers the optional extension `vzlab.combinational-rom/1`
(`include/vzlab/combinational_rom_ext_v1.h`): a pure `lookup(address)` that must return what a dispatch
would. With it, and with every other plugin limited to `sda`, the host batches clock cycles instead of
dispatching one event per address. A ROM without the extension works as before, only slower.

The C11 open-drain device uses distinct input, output=0 and enable semantics,
pulling low at 7/17 ps and releasing at 12/22 ps via host timers. Its telemetry
records committed input before each output change. The private RTL/model ABI is
unchanged and remains separate.

```bash
python3 scripts/bootstrap.py --jobs 4
cmake --preset vhdl-debug
cmake --build --preset vhdl-debug
ctest --preset vhdl-debug
./build/vhdl-debug/vzlab-device-demo \
  build/vhdl-debug/vzlab_semantic_model.so \
  build/vhdl-debug/vzlab_device_rom.so \
  build/vhdl-debug/vzlab_device_open_drain.so build/vhdl-debug/devices.csv
```

The public boundary supports an independently compiled DSO, without CMake or
SystemC headers:

```bash
cc -std=c11 -pedantic-errors -Wall -Wextra -Werror -fPIC -shared \
  -fvisibility=hidden -I include plugins/rom/rom.c \
  -Wl,--version-script=src/plugin/exports.map -o build/external-rom.so
```

`tests/plugin_tests.cpp` supplies independent expected results. Fresh C11 probe
fixtures exercise failures, stale/foreign handles, capacities and timers; two
mutant sample builds deliberately corrupt ROM output and hold open drain low.
These are new controls, not historical experiment reproductions. Process and
child timeouts contain potential hangs.

## Validation and provenance

The timer-retirement follow-up adds three two-device regressions and passes
**89/89** tests in each profile. See [TIMER_RETIREMENT.md](TIMER_RETIREMENT.md) for
the reproduced defect, fix and new evidence. Reproduce into a fresh directory:

```bash
python3 scripts/validate_vhdl.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output build/new-review-evidence --skip-benchmarks
```

The following **historical** 86-test record describes the original PR #2 head,
`8a5602127c26611c589498c89725e3f482695da4`. Its full run used this command;
preserve the existing output when validating a later revision:

```bash
python3 scripts/validate_vhdl.py \
  --profiles vhdl-debug vhdl-release vhdl-ubsan \
  --output docs/validation/public-plugins --skip-benchmarks
```

All three profiles pass **86/86 tests**, including all 48 previous checks and 38
public-boundary tests. These cover C11/C++20 layout compilation, 4,096 inline
events/future stride, independently compiled C11 ROM feedback, sole DSO exports,
newer minor/prefix negotiation, six invalid ABI forms, null/failed create, connect
rollback, stale/foreign handles and context/thread rights, cold setup, transaction
failure across drives/timer cancellation/addition/publication, committed reads,
operation/timer/publication capacities, timer order/cancellation/epoch retirement,
exact-edge and pin-armed/zero timers, pause/resume, cleanup and sticky session
faults. Both deliberately broken ROM and open-drain implementations are caught
by their specific assertions; crashes/timeouts do not count as successful controls.
Both actor construction orders produce byte-identical canonical ROM traces.

| Profile | Passed | Recorded CTest elapsed |
|---|---:|---:|
| vhdl-debug | 86/86 | 3.52 s |
| vhdl-release | 86/86 | 3.33 s |
| vhdl-ubsan | 86/86 | 3.66 s |

The [evidence integrity check](validation/public-plugins/evidence-integrity.json)
matches all 58 source-file hashes, 12 C DSO receipts per profile and the completed
qualification bundles. [results.json](validation/public-plugins/results.json)
indexes the full run. Host compiler commands and exact compiler/dependency
versions are retained alongside it. Dependency versions remain unchanged.

The earlier VHDL suite still produces 431,424 seeded signal comparisons per
profile plus 23,968 construction-order checks, and detects all seven old mutants
in 18 runs each. This is finite fixture evidence, not an arbitrary-plugin proof.
UBSan instruments project code, generated models, the C devices and the separately
compiled C11 fixture; SystemC/GHDL dependency builds remain ordinary binaries.

`docs/validation/public-plugins/` contains full logs/JUnit, source hashes, C device
and private model build receipts, native/representative fast traces and the new
timestamped `device-demo.csv`/`device-demo.log`. Full per-seed CSVs/frontend trees
remain reproducible in `build/`. The C device receipts bind public/test headers,
source, exports, recipe, C compiler/version/settings, a compiled private identity,
actual compile commands and DSO bytes. VHDL/host inventories now include public
headers, plugin sources and build inputs. Changed public headers or swapped DSOs
are rejected by the provenance controls. Third-party C plugins need not carry a
project receipt: loader ABI negotiation is not source certification or sandboxing.
Throughput was not rebenchmarked; previous figures remain historical.

## Scope

The host currently connects the fixed semantic board graph through explicit
grants, not arbitrary board wiring or automatic port ingestion. One source clock
and existing initialization restrictions remain. Capture is unbounded. The native
VHDL qualification's edge restriction remains; SystemC plugin timers have their
own exact-edge regressions. GUI/shared-memory IPC remain Phase 1C, ARM/QEMU Phase 2.
No bulk buffers, checkpoint or in-process replacement is implemented.

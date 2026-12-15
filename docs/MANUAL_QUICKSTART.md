# Open and explore the lab

Run from the WSL/Linux checkout, using a build directory you chose explicitly:

```bash
python3 scripts/lab.py --build build/launch-release --profile pl
```

One command opens the native bench, starts its own supervisor/worker and resumes
that new session. It never attaches another running lab. Missing binaries,
optional dependencies or display access produce an explanation and retained
report, rather than silently opening nothing. Setup is explicit; the launcher
does not build, download, install or restart WSL. See [native Fedora setup](NATIVE_FEDORA.md)
or [existing pinned setup](BUILD.md) before a first build.

Choose one of these existing demos:

| `--profile` | What to expect |
|---|---|
| `pl` | No QEMU. Switches/buttons drive the compiled counter/debounce fixture and PL LEDs; seven-segment panel is an external virtual peripheral. Edge stepping is supported. |
| `bare` | One Cortex-A9 runs direct-entry firmware, verifies real RTL registers/counter/IRQ and prints a UART verdict. Firmware eventually waits; controls do not turn it into a Linux demo. |
| `linux` | One CPU boots minimal Linux/PID1; UIO checks registers/interrupts, then switch/button changes appear in GPIO LEDs. |
| `dma` | One Linux CPU verifies managed-DDR DMA jobs through compiled VHDL, guards/byte counts and IRQs. DMA status/counters are shown. |
| `smp` | Two active Cortex-A9s run the qualified SMP handoff/MMIO/DMA/IRQ workload. Status identifies two configured CPUs. |
| `spi` | Linux verifies the project-defined external SPI EEPROM-style plugin through real mode0 pin transfers. Status shows chip select/completed bytes. |
| `i2c` | Linux verifies the external register plugin through open-drain resolved SCL/SDA, ACK/NACK and finite stretching. Status shows bus levels/completed bytes. |

Example: replace `pl` with `i2c`. SPI and I2C are separate finite demo profiles,
not a general device graph editor. A first launch is paused until setup succeeds;
then one initial resume is sent. Guest boot and qualification can take tens of
seconds or longer with UBSan. `running` is not a claim that guest checks passed:
watch the UART verdict and the separate diagnostic/status text. Throughput is
simulation progress; rendering frame rate is separate.

If you can actually see the window and its controls, press **F2** (3D bench: the
**Verify window visibility: F2** chip at the top-left of the board view; legacy 2D
bench: **Window visible / F2**).
This records your explicit acknowledgement. Rendering, window flags or a process
in the taskbar are not visibility proof. If the window is invisible, keep this
state unconfirmed and follow [desktop diagnostics](DESKTOP_DIAGNOSTICS.md).

The board and status panels scroll independently if lower indicators or text do
not fit the current window.

Controls:

- Click switches, or use number keys1–8. Hold Q/W/E/R/T for the five PL buttons.
  Confirmed input/indicator state comes from settled worker snapshots.
- F5 resumes; F8 pauses. F7 steps one edge and F6 advances six cycles in PL-only.
  ARM profiles preserve joint QEMU/worker pause semantics; edge stepping is disabled.
- F9 cold restarts the owned platform with a fresh session generation and paused
  state. Firmware, RAM and device state are lost. Press F5 explicitly to resume;
  old pending actions are not replayed.
- F10 shuts down the simulated platform. The bench remains available for F9 or
  closing. A peer loss is clearly shown; F9 is the explicit whole-platform recovery.
- Closing the bench or Ctrl+C in its launcher terminal cleans up that launch's
  owned supervisor/peers and GUI. Other lab/agent processes are not terminated.

`--paused` leaves the initial session paused. `--headless` omits the bench and
requires no desktop target. `--duration 5` deliberately stops after five seconds
of active launch monitoring; it is useful for a bounded smoke run, not a guest
PASS or desktop visibility gate.

### Hybrid GPU Selection on WSL 3 (`MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA`)

On dual-GPU systems (e.g. integrated graphics + discrete NVIDIA RTX GPU), Mesa D3D12
under WSL 3 may bind to the integrated adapter by default. To explicitly select the
NVIDIA adapter for desktop rendering:

```bash
export MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA
python3 scripts/lab.py --build build/launch-release --profile pl
```

Every launch prints a private run report path and exact status/control commands:

```bash
python3 scripts/lab.py status /absolute/path/to/session.json
# Or the printed private socket, while this run is alive:
build/launch-release/vzlabctl --socket /tmp/vzlab-launch-XXXXXX/control status
```

The report contains profile/build, GUI rendering vs visibility, current generation,
CPU/peer identities, current UART endpoint, diagnostics and cleanup result. Logs
are bounded and retain recent tails even after truncation. Reports remain under
`<build>/lab-sessions/<run>/` unless a fresh `--output DIRECTORY` is supplied.
Never reuse an old endpoint after cold restart. Never stop processes by name.
A killed launcher can leave its report stale; status detects this and does not
adopt it. SIGKILL cannot run filesystem cleanup; its empty private runtime may
remain, although parent-death handling stops its supervisor/GUI.

ARM-family launch profiles enable the existing local PTY. Copy the current
`endpoint=` from status, then attach **one** raw terminal reader:

```bash
picocom --flow n --baud 115200 /tmp/vzarm-XXXXXX/uart
```

Picocom is optional (`sudo dnf install picocom` if desired). Linux demo guests
primarily print results; these are not shells and do not necessarily echo input.
The separate UART fixture/client example is in [PHASE3A.md](PHASE3A.md). The PTY
mirror may drop output under pressure, with counters; supervisor verdict parsing
remains independent. Paused/debugger-stopped input follows the existing queued-
input policy and is discarded on cold restart. A WSL PTY is not a Windows COM port.

Capture stays off by default. `--capture` opts into the existing ARM bus/UART
capture files and their declared quotas; no GUI waveform or terminal is added.
Direct QEMU GDB remains available at the session-owned socket printed in
supervisor.log. See the profile contracts before halting; a GUI that renders
while GDB is stopped does not itself prove platform pause.

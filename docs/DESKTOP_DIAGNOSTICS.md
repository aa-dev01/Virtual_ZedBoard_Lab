# Desktop readiness and invisible WSLg windows

Use the same selected build and profile as the intended launch:

```bash
python3 scripts/lab.py doctor --build build/launch-release --profile pl \
  --output build/doctor-readonly-NEW
python3 scripts/lab.py doctor --build build/launch-release --profile pl \
  --backend x11 --probe --output build/doctor-x11-NEW
python3 scripts/lab.py doctor --build build/launch-release --profile pl \
  --backend x11 --software --probe --output build/doctor-software-NEW
```

Use fresh output directories. The first command checks paths/dependencies and
collects a selected, read-only display report. `--probe` opens an owned rendering-
only bench for three frames and exits, without connecting any simulation session.
A successful probe proves only that this process initialized and rendered/swapped
frames. It does not prove the Windows desktop displayed them or that manual input
works. An ordinary launch separately reports the first frame, the worker session
and an explicit **F2** acknowledgement (3D bench: **Verify window visibility: F2**
chip; legacy 2D bench: **Window visible / F2**). Do not claim visibility
from a screenshot read out of OpenGL, SDL focus/visibility flags or a taskbar icon.

The launcher never changes global environment, mounts, Windows/WSL settings or
compositor state. `--backend x11|wayland` and `--software` affect only its child
bench. It does not restart WSL/Weston, install drivers or kill unrelated processes.
Use `--headless` to continue functional work when a desktop is unavailable.

## Interpret failure stages

- Missing build/metadata: select the intended directory, reconfigure and complete
  its build. Copied/mixed binaries or missing optional targets are rejected.
- Missing dynamic dependency: the error names the binary/library. Complete the
  pinned bootstrap/runtime packages; don't guess another installed executable.
- Missing DISPLAY/Wayland socket: launch in the graphical login/WSLg environment.
  Avoid running the bench with sudo or copying another user's display variables.
- GUI process exited: read `gui.log` and the report's retained tail; SDL/GL errors
  are failures, not a ready session.
- First-frame deadline: initialization may be stuck even if a process/taskbar
  exists. The owned process is cleaned up; diagnostics remain.
- First frame succeeded but invisible: rendering succeeded; desktop integration
  remains unconfirmed. Alt+Tab to the uniquely labelled lab window; its ordinary
  Alt+Space window menu can maximize/move it if off-screen. Confirm only if usable.
- Supervisor/worker failed: inspect supervisor.log and status; the selected profile
  is separate from display readiness. Peer loss permits explicit F9 cold restart;
  supervisor death ends this launcher and cleans its owned groups.

## Reported COPY MODE symptom

Microsoft's [WSLg explanation](https://github.com/microsoft/wslg/discussions/312)
identifies COPY MODE as RAIL pixel-copy transport rather than VAIL shared transport,
independent of Mesa/GPU acceleration. The current [WSLg issue1456](https://github.com/microsoft/wslg/issues/1456)
contains reports matching invisible windows under both D3D12 and llvmpipe, with
shared-memory allocation failures. These are primary external reports, not proof
that this host has that exact cause or that a workaround is safe here.

The diagnostic report retains WSLg version, selected display variables/socket
facts and relevant bounded Weston lines. `enable_copy_warning_title=1` merely
enables a warning; it is not proof of COPY MODE. Distinguish actual
`use_gfxredir`/`rdp_allocate_shared_memory` failures, renderer identity and observed
visibility. A software GL renderer is a comparison experiment, not a promised
WSLg transport repair. No global workaround from an issue comment is applied.

Useful read-only manual information:

```bash
uname -r
cat /mnt/wslg/versions.txt
rg 'use_gfxredir|copy_warning|rdp_allocate_shared_memory|Failed.*shared_memory' \
  /mnt/wslg/weston.log
```

Retain the launch report, probe report, exact command and relevant logs, separating
first-frame success from what you actually saw. Global Windows/WSL maintenance is
a separate user decision after saving/closing relevant work; this launcher never
initiates it. This milestone does not claim a universal fix for an invisible
WSLg desktop. Native Fedora is an alternative documented route, explicitly
unverified until run on a genuine native host.


## Current desktop observation (25 October 2026)

The user ran the PL preview with `build/launch-dev --profile pl --backend x11`
and reported **"Visible and usable; pressed F2"**. Its matching report records the
operator acknowledgement and clean shutdown. This is direct human observation of
that current WSLg PL preview, separate from author rendering probes and final
profile-build identities; see `validation/launch/manual-visibility.json`.

The read-only local checks found WSLg 1.0.79, `use_gfxredir=1` and warning-title
enablement, without a matching shared-allocation failure in the retained bounded
Weston lines. Client rendering identified D3D12/AMD Mesa 26.2.5 and, when explicitly
selected, llvmpipe LLVM 22.1.8. WSLg's system-distro Mesa version is a different
component. This does not establish the cause of the earlier invisible-window
symptom or a universal repair. No global workaround was applied. The Windows
inspection helper was unavailable because its tool rejected the WSL cwd URI;
that failed tool attempt is retained, not counted as a desktop observation.

## Hybrid GPU Selection on WSL 3 (`MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA`)

On hybrid graphics systems (such as integrated graphics alongside a discrete NVIDIA RTX GPU),
Mesa D3D12 under WSL 3 may default to the integrated GPU. To direct Mesa to initialize on
the discrete NVIDIA adapter:

```bash
export MESA_D3D12_DEFAULT_ADAPTER_NAME=NVIDIA
```

Confirm adapter selection in `gui.log` or the generated launch diagnostics report.

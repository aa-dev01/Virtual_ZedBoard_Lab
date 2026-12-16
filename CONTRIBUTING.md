# Working on Virtual ZedBoard Lab

Repository: <https://github.com/aa-dev01/Virtual_ZedBoard_Lab> (public repository; [`AGENTS.md`](AGENTS.md) defines multi-agent orchestration and review conventions).
Start with [`README.md`](README.md), [`IMPLEMENTATION.md`](IMPLEMENTATION.md), [`docs/INDEX.md`](docs/INDEX.md), and [`docs/PROGRESS.md`](docs/PROGRESS.md).
Historical audit findings, early architecture drafts, and resolved review notes are preserved in [`docs/archive/`](docs/archive/).

---

## 1. Branch Model & Preserved History

- **`stable`:** The default, reviewed integration baseline. All new development branches fork from `stable`, and all pull requests must target `stable`.
- **`main`:** Permanently frozen at commit `eaa59d1e8deadf3c87472f0b75520dc30209f7dc` (the historical 3-commit VHDL baseline prior to PR #2's C11 ABI integration). `main` must never receive new commits, branches, or PR merges.
- **`phase-1a-baseline` Tag:** `9abeea37e2705c4cd9b8dda4d3b550e3f58e2e52` is immutable.
- **Exact Head-SHA Guard:** Every pull request merged into `stable` is gated on an exact head-SHA verification check to ensure no unauthorized commits or race conditions exist.

---

## 2. Setup, Build & Validation Conventions

### Environment & Dependencies
1. **Native Linux Environment (WSL2 Compatible):** Standard development runs on Native Linux (Fedora 44 / Ubuntu first-class; WSL2/WSLg compatible) with GCC/Clang and Ninja.
2. **Deterministic Tooling & `ccache`-Free `PATH`:** Verify that `PATH` is free of `ccache` symlinks or wrappers (`PATH=/usr/bin:/bin:/usr/local/bin`) so compilation timestamps and provenance remain deterministic.
3. **Hermetic Pinned Dependencies:** Pinned dependencies (SystemC 3.0.2, Verilator 5.052, GHDL 6.0.0, SDL3 3.2.28, ImGui 1.92.6, QEMU Remote-Port) install under the untracked `.deps/` directory via the individual bootstrap scripts (`scripts/bootstrap.py`, `scripts/bootstrap_desktop.py`, and optional SoC scripts listed in [`README.md`](README.md) and [`docs/BUILD.md`](docs/BUILD.md)). CMake does not download dependencies at configure time.

### Build Presets & Bounded Parallelism
- Never build directly in the repository root or unbounded `-j$(nproc)`.
- Use CMake Presets or isolated profile build directories (`build/<profile>`, e.g., `build/launch-release`):
  ```bash
  cmake --preset vhdl-release
  cmake --build --preset vhdl-release -j4
  ctest --preset vhdl-release --output-on-failure
  ```

### Cache Reuse Order (Leaf-First Disable Rule)
When reusing an existing build cache for an earlier or narrower configuration, disable optional components in reverse-dependency (leaf-first) order:
- Disable `VZLAB_SMP` before disabling `VZLAB_DMA`.
- Disable `VZLAB_DMA` before disabling `VZLAB_LINUX`.
- Disable `VZLAB_GEM_LINUX` before disabling `VZLAB_GEM`, `VZLAB_ARM`, or `VZLAB_LINUX`.
- Disable `VZLAB_UART`, `VZLAB_SPI`, or `VZLAB_I2C` before disabling `VZLAB_LINUX` or `VZLAB_ARM`.
- Disable `VZLAB_PMOD` independently (leaf Pmod multiplexer and C11 OLED/ACL plugins).

### Validation Integrity & Honest Attribution
- Validation evidence stored in `docs/validation/**` is permanent qualification history.
- Never overwrite existing validation evidence. Always pass a fresh, dedicated directory (e.g. `--output build/new-evidence`) when running validation scripts (`validate_launch.py`, `validate_vhdl.py`, etc.).
- Maintain strict attribution: distinguish author execution and automated test suites from independent third-party reviews.

---

## 3. Development & Pull Request Workflow

1. **Sync Integration Baseline:**
   ```bash
   git switch stable
   git pull --ff-only origin stable
   ```
2. **Create a Dedicated Branch:**
   ```bash
   git switch -c feat/my-feature-topic  # or fix/*, refactor/*, docs/*
   ```
3. **Verify Changes & Test Suite:**
   ```bash
   git status --short
   git diff --check
   ctest --preset vhdl-release --output-on-failure
   ```
4. **Commit & Push:**
   ```bash
   git add path/to/changed-files
   git commit -m "feat(scope): concise imperative description"
   git push -u origin HEAD
   ```
5. **Open Pull Request:**
   Every PR description must include the base commit, full reviewed head commit SHA, exact commands executed, observed results, and known limitations.

---

## 4. Merged Pull Request Ledger (#1 – #20 Historical; #21 – #50 in `docs/PROGRESS.md`)

Every pull request merged into `stable` has been verified with exact head-SHA guards. For PRs #21–#50 (Phase 5C provenance sealing, Phase 6 3D Studio, Phase 7 User RTL/Firmware/VGA/SSD, Phase 7.5 100 MHz PL engine, and Studio UI Slices 1–4 up to `stable @ 190265cc`), see [`docs/PROGRESS.md`](docs/PROGRESS.md) and [`IMPLEMENTATION.md`](IMPLEMENTATION.md).

| PR | Branch | Approved Head SHA | Merged Commit SHA | Milestone / Architectural Scope | Verified CTests |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **#1** | `fix/qualification-hardening` | `65cf590cd049` | `7629b1676694` | Headless C++20/SystemC baseline & timing fixes | 48 / 48 |
| **#2** | `feat/c11-plugin-abi` | `68b06d5e0192` | `4c6b7b018a24` | C11 public device plugin ABI (`plugin_v1.h`) | 86 / 86 |
| **#3** | `feat/public-device-plugins` | `438c3c7b6421` | `954f0a06c241` | Dynamic timer pool retirement & transactional host | 89 / 89 |
| **#4** | `feat/arm-pl-bringup` | `68394337f3d8` | `75b48b81f7fe` | ARM Cortex-A9 Remote-Port & AXI-Lite bridge | 130 / 130 |
| **#5** | `feat/linux-pl-bringup` | `212b6d9a8935` | `3b2b8d3859e4` | Linux UIO driver, Remote-Port IRQs & GDB gates | 144 / 144 |
| **#7** | `feat/managed-pl-dma` | `523c9bdcb93c` | `1d8cd735fdda` | Coherent scatter-gather DMA & R1 cancellation fix | 180 / 180 |
| **#8** | `feat/dual-core-bringup` | `25022a233ec5` | `7e12833242e7` | Dual-core Cortex-A9 SMP & PSCI secondary boot | 191 / 191 |
| **#9** | `feat/host-uart-pty` | `a941cdd18e04` | `2e961a81c1eb` | Bounded host Linux PTY UART endpoint | 209 / 209 |
| **#10** | `feat/spi-device-plugin` | `48043e1061a8` | `fca5cef9042f` | Mode-0 SPI master, EEPROM plugin & 1MiB quota | 233 / 233 |
| **#11** | `feat/i2c-device-plugin` | `c39a08be6250` | `588f1994746f` | Synthesizable I2C master & register slave plugin | 236 / 236 |
| **#12** | `feat/lab-launch-workflow` | `d485d9fa77db` | `89da920509f1` | Unified `lab.py` CLI & launch profile hardening | **283 / 283** |
| **#13** | `docs/repo-hygiene-and-phase3d-sync` | `89423d7cd8f9` | `d9874c89ac56` | Repository hygiene & Phase 3D documentation sync | — (docs) |
| **#14** | `feat/raw-event-analyzer` | `e6832bff06b9` | `4b2c41c922c2` | Phase 4A: 1 MiB SHM seqlock analyzer & 4-state trigger | **290 / 290** |
| **#15** | `feat/protocol-decoders-and-waveforms` | `e4d5dfb81f55` | `e5d193ebe022` | Phase 4B: clean-room 0/1/X/Z decoders & LOD waveform pyramid | **295 / 295** |
| **#16** | `feat/composable-workspace-and-faults` | `a722fcefe15b` | `19f4c63ee7f5` | Phase 4C: JSON workspaces & pin/protocol fault injection | **300 / 300** |
| **#17** | `feat/gemini4-hydrogen-and-roadmap` | `2b31421ed29e` | `26335556c53b` | Subagent upgrade & Phase 5 architectural roadmap | — (docs) |
| **#18** | `fix/cloud-agent-frontmatter` | `a84ffec64cdb` | `17cfd2f76f96` | Antigravity Cloud subagent frontmatter alignment | — (config) |
| **#19** | `feat/phase5a-gem-tap` | `fef4155e553c` | `20c6d4db1ff5` | Phase 5A: Cadence GEM0/GEM1 Ethernet, Marvell 88E1512 PHY, TAP/socketpair bridge | **322 / 322** (`full-release`) / **167 / 167** (`vhdl-ubsan`) |
| **#20** | `feat/phase5b-pmod-plugins` | `fbe57fb12b73` | `33105740e952` | Phase 5B: Pmod JA–JD mux / IPC v11, OLED/ACL C11 plugins, bench widgets | **337 / 337** (`full-release`) / **182 / 182** (`vhdl-ubsan`) |

# Working on Virtual ZedBoard Lab

Repository: <https://github.com/aa-dev01/Virtual_ZedBoard_Lab> (private; reviewers and agents require authorized GitHub access).
Start with [`IMPLEMENTATION.md`](IMPLEMENTATION.md), [`docs/INDEX.md`](docs/INDEX.md), and [`docs/PROGRESS.md`](docs/PROGRESS.md).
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
1. **WSL Fedora Linux Environment:** Standard development runs on WSL2/WSLg Fedora with GCC/Clang and Ninja.
2. **Deterministic Tooling & `ccache`-Free `PATH`:** Verify that `PATH` is free of `ccache` symlinks or wrappers so compilation timestamps and provenance remain deterministic.
3. **Hermetic Pinned Dependencies:** Pinned dependencies (SystemC 3.0.2, Verilator 5.052, GHDL 6.0.0, QEMU Remote-Port) install under the untracked `.deps/` directory via `python3 scripts/bootstrap*.py`. CMake does not download dependencies at configure time.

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
- Disable `VZLAB_UART`, `VZLAB_SPI`, or `VZLAB_I2C` before disabling `VZLAB_LINUX` or `VZLAB_ARM`.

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

## 4. Merged Pull Request Ledger (#1 – #12)

Every pull request merged into `stable` has been verified with exact head-SHA guards:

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
| **#10**| `feat/spi-device-plugin` | `48043e1061a8` | `fca5cef9042f` | Mode-0 SPI master, EEPROM plugin & 1MiB quota | 233 / 233 |
| **#11**| `feat/i2c-device-plugin` | `c39a08be6250` | `588f1994746f` | Synthesizable I2C master & register slave plugin | 236 / 236 |
| **#12**| `feat/lab-launch-workflow`| `d485d9fa77db` | `89da920509f1` | Unified `lab.py` CLI & launch profile hardening | **283 / 283** |

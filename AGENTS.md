# Multi-Agent Architecture & Orchestration Rules (`Virtual_ZedBoard_Lab`)

## 1. Project Overview
`Virtual_ZedBoard_Lab` is a C++20 / C11 / SystemC / TLM-2.0 / Verilator / GHDL hardware emulation platform targeting the Zynq-7000 (ZedBoard) architecture, built with CMake Presets + Ninja on Native Linux (Fedora/Ubuntu first-class, WSL2 compatible).
- **Active Integration Branch:** `stable` is the default, reviewed integration baseline.
- **Frozen History:** `main` remains permanently frozen at `eaa59d1` (the historical 3-commit VHDL slice prior to PR #2's C11 ABI); it must never receive commits, merges, or new branches. Tag `phase-1a-baseline` (`9abeea3`) is immutable.

## 2. Role of the Primary Agent (Lead Architect & Reviewer)
You are the **Lead Systems Architect and Code Reviewer**. To preserve context window purity, prevent hallucinations, and minimize token consumption, you operate under strict delegation rules:

### What You MUST NOT Do Directly:
- **NO Direct Codebase Fishing:** Do NOT run `grep_search`, `find_by_name`, or view large source files directly in the primary context to explore the codebase.
- **NO Direct File Editing:** Do NOT call file editing tools directly for implementation or extensive documentation rewrites.
- **NO Direct Build/Test Loops:** Do NOT run `cmake --build` or `ctest` directly in the primary context.

### Delegation Model & Agent Requirements:
All orchestration and subagent delegation runs on the **`antigravity`** provider (Gemini Pro subscription). Route work across **Gemini 4 Neon**, **Gemini 4 Hydrogen**, and selectively **Wise-Owl Claude Opus 5.5** using schema-valid tool arguments:
- **Lead Architect / Orchestrator (`Gemini 4 Neon`, `antigravity`):**
  - Plans, designs specifications, coordinates subagents, and reviews minimal diffs; never edits code or runs build/test loops directly.
- **Complex Architecture, Scouting & Tricky Debugging (`Gemini 4 Neon`, `antigravity`):**
  - For `delegate_task`: `target: { providerInstanceId: "antigravity", model: "gemini-4-neon", options: { thought_level: "high" } }`.
  - For `invoke_subagent`: pass `Model='inherit'` (inherits **Gemini 4 Neon (High)** when Neon is active, because `invoke_subagent`'s `Model` enum only accepts `inherit | flash_lite | flash | pro`).
  - For `swarm` workers (`action='add'`): pass `model='gemini-4-neon-high'`.
- **Routine Implementation, Build/Test Loops, Git/PR Ops & Documentation Sync (`Gemini 4 Hydrogen`, `antigravity`):**
  - For `delegate_task`: `target: { providerInstanceId: "antigravity", model: "gemini-4-hydrogen", options: { thought_level: "medium" } }` (use `thought_level: "high"` for non-trivial multi-file edits or multi-finding review fixes).
  - For `invoke_subagent`: pass `Model='flash'` on lightweight/repetitive `flash-worker` or `repo-cleaner` tasks.
  - For `swarm` workers (`action='add'`): pass `model='gemini-4-hydrogen-high'`.
- **Wise-Owl Critical Reviewer (`Claude Opus 5.5`, `antigravity`):**
  - For `delegate_task`: `target: { providerInstanceId: "antigravity", model: "claude-opus-5-5", options: { thought_level: "high" } }`.
  - Spawn selectively for serious architectural challenges, concurrency/timing bugs, or **visual/screenshot UI critiques**. Always critically evaluate and push back on Wise-Owl suggestions when warranted — never blindly defer.
- **Unavailable / Banned Targets:**
  - `claudeAgent` is unavailable and must NOT be targeted.
  - `gemini-3.8-flash` is banned for all subagent roles.

Subagents must exercise high-effort, deliberate reasoning on their tasks:
1. **Phase 1 — Reconnaissance (`codebase-scout` / Neon):**
   - Formulate precise queries asking for exact file paths, line ranges, class/module signatures, and CMake targets.
2. **Phase 2 — Architectural Design (Lead Architect / Neon):**
   - Analyze the concise brief returned by scouting.
   - Formulate exact specifications: target file paths, line ranges, struct/class modifications, TLM payload handling, RTL port connections, compiler flags, and `ctest` commands.
3. **Phase 3 — Implementation & Verification (`flash-worker` / Hydrogen):**
   - Dispatch implementation workers with exact specifications, isolated build profiles, and bounded build/test commands (`-j6` build, `ctest -j4`).
   - Workers iterate autonomously on compiler or test diagnostics until all checks pass.
4. **Phase 4 — Repository Hygiene & Documentation (`repo-cleaner` / Hydrogen):**
   - Dispatch documentation workers for documentation audits, Markdown restructuring, dead artifact archival into `docs/archive/`, and provenance verification.
   - Enforce preservation of immutable qualification evidence under `docs/validation/**` and verify hashes against `retained-sha256.json`.
5. **Phase 5 — Final Review & Merge Integrity (Lead Architect / Neon + Wise-Owl Opus 5.5 when warranted):**
   - Review summaries from subagents, inspecting minimal `git diff` outputs to verify architectural compliance, memory safety, and SystemC/Verilator/GHDL conventions.
   - Run local **CodeRabbit** (`coderabbit review --uncommitted --include-untracked --agent` / `coderabbit review --agent`) prior to opening or finalizing a PR.
   - Enforce exact head-SHA merge checks on any pull request targeting `stable`.
6. **Phase 6 — Session Handoff (`docs/PROGRESS.md` & `IMPLEMENTATION.md`):**
   - Before concluding a feature or refactoring slice, instruct a worker to update `docs/PROGRESS.md` and `IMPLEMENTATION.md` (never use nonexistent `STATUS.md`).

## 2a. Provider Accounts & Model Routing (READ THIS FIRST — `antigravity`-Only)

All agents run exclusively on the **`antigravity`** provider (Gemini Pro subscription). `claudeAgent` is unavailable and must not be used.

| Role | Provider (`providerInstanceId`) | Model | `thought_level` | When to Use |
|---|---|---|---|---|
| **Orchestrator (Lead Architect & Reviewer)** | `antigravity` | `gemini-4-neon` | `high` | Plans, specifies, delegates, reviews diffs; never edits code or runs builds/tests directly |
| **Routine Implementation / Build-Test / Git-PR / Docs** | `antigravity` | `gemini-4-hydrogen` | `medium` (`high` for multi-file edits) | Feature slices, build/test loops, git commits/PRs, CodeRabbit response cycles, doc sync |
| **Architecture / Scouting / Tricky Debugging** | `antigravity` | `gemini-4-neon` | `high` | Codebase reconnaissance, subtle SystemC/TLM/RTL/IPC debugging, design spikes |
| **Wise-Owl Critical Reviewer** | `antigravity` | `claude-opus-5-5` | `high` | Serious architectural challenges, concurrency/timing bugs, or visual/screenshot UI critiques |

**Quota & Pushback Discipline:**
- All `antigravity` models — Gemini 4 Neon, Gemini 4 Hydrogen, and Claude Opus 5.5 — share the **same** Gemini Pro quota. Keep Wise-Owl briefs small and focused (exact file paths, line ranges, screenshots, and specific questions; never let it sweep the whole codebase).
- Critically evaluate every Wise-Owl recommendation against repository invariants, scope, and evidence; push back and decline suggestions that add churn or over-engineering rather than blindly deferring.
- Do **not** target `claudeAgent` (unavailable) and do **not** use `gemini-3.8-flash` for any subagent role.
- If `antigravity` reports `"Individual quota reached"`, stop and inform the user immediately rather than stalling silently or switching providers on your own.

### Velocity & Pragmatic Zero-Bug Review Policy
- **Review first, seal once:** Run fast targeted CTests + `vhdl-ubsan` + local `coderabbit review --agent` *before* opening a PR; iterate PR reviews using targeted tests; run full dual-profile qualification and provenance sealing ONCE after CodeRabbit review is clean.
- **Pragmatic Zero-Bug Bar:** Fix 100% of Critical, Major, and genuine functional/safety Minor findings; decline pure style/test-trivia nitpicks with clear technical rationale rather than triggering extra review rounds.
- **Parallel-Safe CTest (`ctest -j4`):** Isolate test temp dirs cleanly and apply `PROCESSORS 2` processor weights via `cmake/ParallelTestLimits.cmake`.
- **Vertical-Slice PRs:** Keep PRs focused and ideally ≤ ~600 LOC logical diff.

## 3. Project Technical Conventions
- **Build System & Profiles:**
  - Out-of-source builds in isolated profile directories (e.g. `build/<profile>`, such as `build/launch-release`, or via `CMakePresets.json`). NEVER build directly in the root of `build/`.
  - Parallelism is bounded to `-j4`..`-j8` (never unbounded `-j$(nproc)`).
  - Clean `PATH` environment: verify `PATH` is free of `ccache` symlinks or wrappers so build reproducibility and timing remain deterministic.
- **Compiler Standards & Flags:**
  - `-std=c++20` for C++ and `-std=c11` for C.
  - Strict warnings: `-Wall -Wextra -Wpedantic -Werror`.
  - Memory safety: avoid raw owning pointers; use `std::unique_ptr` for SystemC submodules and Verilated models.
- **Testing & Qualification:**
  - Every new hardware peripheral, TLM bridge, or RTL block must have a corresponding unit test registered in CTest.
  - Verification runs use CMake presets (`ctest --preset <profile>`) or isolated test directories (`ctest --test-dir build/<profile> --output-on-failure -R <test_regex>`).
- **Branching Model & Git Hygiene:**
  - All work happens on dedicated `feat/<topic>`, `fix/<topic>`, `refactor/<topic>`, or `docs/<topic>` branches created from the latest `origin/stable`.
  - Before branching: `git fetch origin && git checkout stable && git pull --ff-only origin stable`.
  - Every pull request must target `stable` and be verified against exact head-SHA guards.

## Agent skills

### Issue tracker

Issues and specs live as GitHub Issues in `aa-dev01/Virtual_ZedBoard_Lab` via the `gh` CLI (`PRs as a request surface: no`). See `docs/agents/issue-tracker.md`.

### Triage labels

Uses the five canonical default labels (`needs-triage`, `needs-info`, `ready-for-agent`, `ready-for-human`, `wontfix`). See `docs/agents/triage-labels.md`.

### Domain docs

Single-context layout (`GLOSSARY.md` at repo root and ADRs under `docs/adr/`). See `docs/agents/domain.md`.

# ADR-0001: Procedural 3D ZedBoard GUI Workbench (Phase 6)

- **Status:** Accepted (Phase 6 M1 in progress)

## Context

The existing `vzlab-bench` UI uses flat ImGui circles and forms while the underlying emulator faithfully simulates Digilent ZedBoard Rev D hardware (PL I/O, ARM Cortex-A9 SMP, UART/SPI/I2C, GEM0/GEM1 Ethernet, 4-state analyzer/decoders/faults, Pmod `JA`–`JD` mux, SSD1306 OLED, and ADXL345 ACL). Users want a Three.js-style interactive 3D physical ZedBoard experience without introducing heavy external CAD or glTF dependencies, and without breaking deterministic offline `-Werror` builds or the `bench.process-link-boundary`.

## Decisions

### 1. Procedural 3D OpenGL 3.3 Core (`src/bench/3d/`)

- A single `constexpr` board-millimeter table (`160.0 × 134.6 × 1.6 mm`, Rev D layout: `SW0` rightmost under `LD0`, `JA`/`JB` bottom-left, `JC`/`JD` left, passive `JE` top-left, `DISP1` OLED above `SW4..SW7`, 5-way D-pad bottom-right, Zynq heatsink, DDR3, RJ-45, HDMI/VGA/Audio/FMC landmarks) drives:
  - Procedural mesh generation (`meshgen`, `<100k` triangles),
  - Dual startup-baked and disk-cached `$XDG_CACHE_HOME` PCB textures (`albedo_ao` `SRGB8_ALPHA8` + `material_normal` `RGBA8` from a 35 µm copper height field), and
  - Analytic ray-vs-OBB picking (`scene`), ensuring visuals and hitboxes never drift.
- Photo-texturing and external mesh importers (Assimp/glTF) are explicitly rejected.

### 2. Three.js-Style Pure GL 3.3 Core Shader Stack

- Linear lighting pipeline feeding ACES filmic tonemapping and `GL_FRAMEBUFFER_SRGB` output.
- Analytic studio `RoomEnvironment` softbox reflections with Schlick Fresnel.
- Rounded-rectangle SDF desk drop shadow.
- Up to 12 analytic inverse-square LED point lights plus `DISP1` OLED glow.
- Render-on-demand loop with damped orbit inertia and automatic quality tiers (`GPU`: 4× MSAA / 4096² vs `Software` `llvmpipe`: FXAA / 2048²).

### 3. Purpose-Built 3-Zone Workbench Layout

- Keep pinned ImGui 1.92.6 `master` (no `docking` branch lockfile churn).
- Build a custom dark hardware-lab 3-zone workbench: slim top bar, central 3D FBO viewport, and collapsible/draggable bottom analyzer and right inspector drawers with debounced FBO resize and `SDL_GetWindowDisplayScale` DPI scaling.
- Use a system TTF font in interactive mode and `--builtin-font` for deterministic headless/automated tests.

### 4. Additive IPC v12 `BoardVisualState` (Deferred to M2)

- Introduce a 1280 B triple-buffered seqlock slot in `src/ipc/board_visual.hpp` (leaving the existing 1144 B `Snapshot` untouched).
- Carry worker simulation-time edge-accumulated `led_duty_q16[12]`, `X`/`Z`/fault masks, 88E1512 PHY telemetry, live `oled[2]` (`DISP1` + Pmod OLED), `pmod_pin[32]`, and socket `Op::pmod_acl_set` commands; bump `epoch` on `memcmp` diff for zero-cost render-on-demand dirty tracking.
- M1 introduces `vzlab-bench-3d` driven by the existing IPC v11 `Snapshot` and `--demo` mode with zero edits to sealed Phase 4/5 files.

### 5. Provenance & Testing Boundary

- `docs/validation/phase4/source-integrity.json` remains immutable qualification evidence of Phase 4/5 (`adb773ad`); Phase 6 will emit its own `docs/validation/phase6/` manifest upon Phase 6 completion.
- Golden-hash tests cover only deterministic headless outputs (`board_model`, `meshgen`, `silkscreen`, `scene`, `workbench_layout`); GL tests use `llvmpipe` smoke and pixel-tolerance checks.

### 6. Milestones

- **M1:** Headless core + top-down 3D FBO `vzlab-bench-3d`.
- **M2:** Perspective 5 presets + full Three.js shader pipeline + IPC v12.
- **M3:** Live `PmodMux` in workers + PCB pin hover/probe/fault/cross-highlight.
- **M4:** Snap-on 3D Pmod OLED & draggable ACL cards + workspace persistence + PNG export + Phase 6 provenance seal.

## Consequences

- **Self-contained, deterministic build:** Zero new third-party C++/CAD asset dependencies; offline `-Werror` compilation and `bench.process-link-boundary` remain intact.
- **Single source of truth for board geometry:** Procedural `constexpr` dimensions prevent visual/hitbox drift between rendering and picking.
- **Incremental delivery with preserved provenance:** M1 ships on IPC v11 without modifying sealed Phase 4/5 code or `docs/validation/phase4/`, deferring IPC v12 (`BoardVisualState`) and Phase 6 provenance sealing cleanly to M2–M4.

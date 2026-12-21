#pragma once

#include "cli.hpp"
#include "fonts.hpp"
#include "project_launcher.hpp"
#include "rtl_bindings.hpp"

#include "bench/3d/studio_settings.hpp"
#include "bench/3d/control_client.hpp"
#include "bench/3d/board_power.hpp"
#include "bench/3d/deck_layout.hpp"
#include "bench/3d/gl_renderer.hpp"
#include "bench/3d/highlight_bus.hpp"
#include "bench/3d/hud_layout.hpp"
#include "bench/3d/keymap.hpp"
#include "bench/3d/label_layout.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/onboarding.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/probe_mask_sync.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/scope_markers.hpp"
#include "bench/3d/slow_motion.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/top_bar_plan.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/3d/workspace3d.hpp"
#include "bench/controls.hpp"
#include "bench/pmod_widgets.hpp"
#include "bench/workspace.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"
#include "ipc/vga_visual.hpp"
#include "trace/decoder.hpp"
#include "ui_widgets.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vzlab::bench3d_app {

// Which input path holds a momentary board button. The three sources are OR-ed so a
// keyboard press, a 3D-board click and a panel hold/latch never release each other.
enum class ButtonSource : uint8_t {
    Keyboard = 0,
    Pointer3d = 1,
    Panel = 2,
};

// AR pin labels on the 3D board (key P). Separate from the Pmod pin overlays.
enum class ArPinMode : int { Off = 0, Bound = 1, All = 2 };

class Bench3dApp {
public:
    using Options = Bench3dOptions;

    explicit Bench3dApp(Options opts);
    ~Bench3dApp() = default;

    void init_gl();
    void shutdown_gl();

    bench::d3d::GlRenderer& renderer() noexcept { return renderer_; }
    const bench::d3d::GlRenderer& renderer() const noexcept { return renderer_; }
    bool quit_requested() const noexcept { return quit_requested_; }
    bool camera_moving() const noexcept { return scene_.camera().is_animating(); }
    bench::d3d::ThemeId active_theme() const noexcept { return active_theme_; }

    bool live_cli_cards_satisfied(std::string* missing_reason = nullptr) const;
    std::string describe_live_not_ready_reason() const;
    bool is_live_ready() const;
    bool workspace_preload_failed() const noexcept { return workspace_preload_failed_; }
    const std::string& workspace_status() const noexcept { return workspace_status_; }

    void set_fonts(const StudioFonts& f) noexcept;
    bool visibility_confirmed() const noexcept { return visibility_confirmed_; }
    void set_visibility_confirmed(bool v) noexcept;

    bool wants_redraw() const noexcept;
    bool needs_active_poll() const noexcept;

    bool tick(float dt_s);
    void handle_sdl_event(const SDL_Event& ev);
    void render_frame(SDL_Window* window, float dt_s, bool force_sync_bake = false);

    bool write_smoke_artifacts(const std::filesystem::path& out_dir) const;
    bool write_window_artifacts(const std::filesystem::path& out_dir, uint32_t win_w, uint32_t win_h) const;
    bool write_screenshot_png(
        const std::filesystem::path& png_path,
        uint32_t win_w,
        uint32_t win_h,
        std::string& err) const;

private:
    struct CalloutDetails {
        std::string badge;
        std::string title;
        std::string status_line;
        std::string fault_badge;
        bool probed_badge{false};
        uint8_t logic_level{ipc::PmodPinLevel::kLow};
        bool has_logic_level{false};
        std::string hint;
        bench::d3d::Vec3 world_anchor{};
    };

    static bool same_rect(const bench::d3d::Rect& a, const bench::d3d::Rect& b) noexcept;

    void set_theme(bench::d3d::ThemeId next);
    void set_lighting_rig(bench::d3d::LightingRig next);
    // Text size: Ctrl + / Ctrl - / Ctrl 0 and the ••• menu. Persisted with theme and rig.
    void set_text_zoom(float zoom);
    void load_studio_settings();
    void save_studio_settings(std::string_view opened_project = {});
    // First-frame panel requested with --show (captures of states a click normally opens).
    void open_requested_panel();
    void release_ui_held_buttons();
    // Panel (Hardware Deck / Inspector) momentary holds + Shift+Click latches.
    bool ui_button_engaged(unsigned bit) const noexcept;
    void set_ui_button_hold(unsigned bit, bool held);
    void set_ui_button_latch(unsigned bit, bool latched);
    void unlatch_all_buttons();
    void apply_panel_button_holds();
    // Momentary-hold / Shift+Click-latch handling for the item submitted last (Deck D-pad lobes,
    // Inspector keys). `active` = the item is held this frame. Returns true for a momentary hold.
    bool handle_panel_button_input(unsigned bit, bool active);
    bool draw_panel_button(
        unsigned bit,
        const char* id,
        const char* label,
        const char* tooltip,
        const bench::d3d::SceneInput& sin,
        float size_logical,
        float width_logical = 0.0f,
        int label_px = 12);
    void clear_live_oled() noexcept;
    void clear_live_pmod_cards() noexcept;
    bool has_pending_pmod_cards_command() const noexcept;
    bool has_pending_workspace_restore() const noexcept;
    void pop_front_control_action() noexcept;
    void mark_action_from_preload(bench::Action& act);
    void mark_pmod_cards_edited(
        bench::d3d::PmodCardCmdScope scope = bench::d3d::PmodCardCmdScope::all) noexcept;
    bool is_card_hit_valid(const bench::d3d::PickHit& hit) const noexcept;
    bool has_matching_live_pmod_acl(int expected_port) const noexcept;
    void prune_stale_card_selection() noexcept;

    bench::d3d::PmodCardTrackedState current_tracked_pmod_state() const noexcept;
    void apply_tracked_pmod_state(const bench::d3d::PmodCardTrackedState& st) noexcept;
    void apply_pmod_rollback(
        const bench::d3d::PmodCardTrackedState& restore_state,
        bool rollback_acl_oled,
        bool rollback_ssd,
        bool& cancelled_deferred_shock) noexcept;
    void sync_demo_acl_from_state() noexcept;
    bool enqueue_pmod_cards_command(bool include_shock, uint16_t shock_mg = 4000u, uint16_t shock_dur_ms = 40u);
    bool enqueue_pmod_ssd_detach();
    bool send_pmod_cards_command();
    bool send_pmod_ssd_command();
    bool send_pmod_restore_transition(bool from_preload, bool& out_acl_oled_pending, bool& out_ssd_pending, bool& out_ssd_detach_pending);
    void request_pmod_acl_shock(uint16_t amp_mg = 4000u, uint16_t dur_ms = 40u);
    // Collision-safe Pmod attach/detach shared by the Hardware Deck rack and the Inspector.
    // Each refuses (toast) a header already used by another card and returns false.
    bool set_pmod_oled_port(int port);
    bool set_pmod_acl_port(int port);
    bool set_pmod_ssd_port(int port, int dual_port);
    void detach_pmod_bay(int bay);
    const char* pmod_bay_occupant(int bay) const noexcept;

    void reset_session_state() noexcept;
    bool live() const noexcept;
    void select_preset(int idx) noexcept;
    // Workspace modes (Bench | Scope | Video) + Pmod-aware board framing.
    void set_workspace_mode(bench::d3d::WorkspaceMode m) noexcept;
    void sync_workspace_mode_from_layout() noexcept;
    void request_board_fit(bool instant = false) noexcept;
    // "Fit" (Home): whole-board framing; from a close-up preset it first returns to Hero.
    void fit_board_to_view() noexcept;
    void apply_pending_board_fit(const bench::d3d::WorkbenchRects& rects, float win_w, float win_h) noexcept;
    bench::d3d::FramingInsets board_fit_insets() const noexcept;
    void note_viewport_interaction() noexcept;
    void open_vga_monitor() noexcept;
    void close_vga_monitor() noexcept;
    void toggle_vga_monitor() noexcept;
    void toggle_help_overlay() noexcept;
    void open_command_palette() noexcept;
    bool dispatch_shortcut(const bench::d3d::KeymapEntry& entry, bool nav_focused_item);
    bool pacing_available() const noexcept;
    void toggle_switch(unsigned bit);
    void press_button(unsigned bit, bool down, ButtonSource src);
    void trigger_reset();
    // SW8 / PWR_SW: power the board on/off (Pause/Reset over the existing IPC only).
    void set_board_power(bool on);
    void toggle_board_power();
    // PROG (BTN6): replay the cosmetic DONE low->high pulse and reset PL (Demo) / restart (Live).
    void trigger_prog_reconfigure();
    // Open the Hardware Inspector on a given tab index (shared by 3D clicks and the Pmod cards).
    void open_inspector_for_part(uint32_t part_id) noexcept;
    void trigger_step();
    // Advances Demo time by whole 100 MHz PL cycles (Step / slow motion share this).
    void demo_advance_cycles(uint32_t cycles);
    // Demo trigger evaluation on a real Demo transition of `net_id` (see scope_truth.hpp).
    void demo_check_trigger(const ipc::EventSlot& ev);
    void demo_poll_clock_trigger();
    bool demo_qualifier_passes(const ipc::TriggerConfig& cfg, uint64_t at_ps, const ipc::EventSlot* incoming) const;
    void demo_end_acquisition(uint64_t end_ps);
    void demo_begin_acquisition();
    // The Scope's "now": the Demo acquisition end (frozen capture) or the running Demo time.
    uint64_t demo_scope_now_ps() const noexcept { return demo_capture_end_ps_.value_or(demo_time_ps_); }
    // The physical SW0..SW7 positions: Demo switches, the frozen positions while SW8 is off, or
    // the worker's switch net. The one accessor the Deck, Inspector presets and 3D hover use.
    uint8_t physical_switches() const noexcept;
    void trigger_run_pause();
    bool request_board_restart(bool preserve_slow_run);
    void trigger_arm_or_disarm();
    // Armed live trigger edited: disarm and re-send Configure so the worker uses the new condition.
    void reconfigure_armed_trigger();
    bool queue_trigger_reconfigure();
    void toggle_pl_pacing();
    // Speed selector: 0.5 / 2 / 10 / 100 Hz slow motion (client-side Op::advance) or 1x RT /
    // Turbo worker pacing. Slow motion works in Demo and Live (PL mode); RT / Turbo are live-only.
    void set_speed_mode(bench::d3d::SpeedMode m);
    bench::d3d::SpeedMode current_speed_mode() const noexcept;
    bool slow_motion_available() const noexcept;
    bool tick_slow_motion(float dt_s);
    void cycle_ar_pin_mode();
    // Input edge markers for the analyzer ("en \xE2\x86\x91").
    void stamp_input_markers(uint64_t time_ps, uint8_t old_sw, uint8_t new_sw, uint8_t old_btn, uint8_t new_btn);
    std::string input_marker_label(bool is_switch, int bit, bool rising) const;
    void clear_input_markers() noexcept;
    // HighlightBus: the active cross-surface target (deck hover, AR label hover, 3D hover,
    // analyzer lane hover) and the board part range it drives.
    bench::d3d::HighlightTarget active_highlight() const noexcept;
    // What the Hardware Deck rings: the active target from any other surface (AR label, 3D click
    // pulse / hover, analyzer lane) -- never the Deck's own hover.
    bench::d3d::HighlightTarget deck_ring_target() const noexcept;
    void save_workspace_file(const std::string& path);
    bool apply_workspace_file(const std::filesystem::path& path, bool from_preload = false);

    static void apply_pmod_fault_overlay(ipc::PmodPinVisual& pv, uint8_t fault) noexcept;
    std::array<ipc::PmodPinVisual, 32> synthesize_demo_pmod_pins(bool apply_faults = true) const noexcept;
    const char* pmod_unavailable_label() const noexcept;
    bool has_valid_pmod_visual() const noexcept;
    ipc::PmodPinVisual current_pmod_pin_visual(uint32_t net_id) const noexcept;
    bool is_pmod_net_probed(uint32_t net_id) const noexcept;
    uint32_t compute_probed_pmod_mask() const noexcept;
    uint64_t required_probed_channel_mask() const noexcept;
    bool analyzer_is_capturing_or_armed() const noexcept;
    bool has_pending_analyzer_command() const noexcept;
    ipc::TriggerConfig build_current_trigger_config() const noexcept;
    bench::d3d::ProbeMaskSyncAction probe_mask_sync_decision() const noexcept;
    bool send_probe_mask_configure();
    void toggle_probe_net(uint32_t net_id, bool force_enable = false, bool silent = false);
    void inject_pin_fault(uint32_t net_id, ipc::FaultKind kind);
    void clear_pin_fault(uint32_t net_id);
    bool matches_board_highlight(uint32_t ch_net_id) const noexcept;

    bench::d3d::SceneInput build_scene_input() const noexcept;
    void update_debounced_fbo_size(uint32_t target_w, uint32_t target_h) noexcept;
    void update_render_rate(float frame_dt_s, uint64_t now_ns) noexcept;
    // "60 fps" while rendering continuously, "on demand" after an idle wake, and
    // "fixed step" for deterministic captures (never a stale or hardcoded number).
    const char* format_render_rate(char* buf, std::size_t len) const noexcept;

    void seed_demo_waveform();
    void trim_demo_history(std::size_t drop_count);
    void append_demo_event_at(uint64_t t_ps, uint32_t net_id, uint64_t bits, uint64_t x_m = 0ULL, uint64_t z_m = 0ULL);
    void emit_demo_pmod_pin_events_at(uint64_t t_ps, std::size_t idx_begin, std::size_t idx_end);
    void emit_demo_spi_raw_sources_at(uint64_t t_ps, bool force);
    void record_demo_baseline();
    void set_analyzer_paused(bool paused);
    void emit_demo_spi_pmod_events();

    // Project sheet: open a Vivado / HDL project, follow its build, read what went wrong.
    void open_project_sheet();
    void toggle_project_sheet();
    void close_project_sheet();
    void open_project(const std::filesystem::path& path);
    void rebuild_project();
    void start_project(const ProjectSource& source, const std::vector<std::string>& extra);
    void show_project_dialog(bool folder);
    bool tick_project();
    void draw_project_sheet(float win_w, float win_h);
    void draw_project_chooser(float w);
    void draw_project_progress(float w);
    void draw_project_problem(float w, float h);
    void draw_drop_target(float win_w, float win_h);
    std::string project_button_label() const;
    // A sheet that owns the keyboard and hides viewport hints is on screen.
    bool modal_open() const noexcept { return palette_open_ || help_open_ || project_open_; }

    void draw_top_bar(const bench::d3d::Rect& r);
    void draw_viewport(const bench::d3d::Rect& r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame, const ImGuiIO& io, float dt_s);
    void show_toast(std::string message, bool is_error = false, float duration_s = 2.5f);
    void export_viewport_screenshot();
    std::optional<CalloutDetails> describe_hover_callout(const bench::d3d::PickHit& hit) const;
    void draw_hover_leader_callout(
        const bench::d3d::Rect& vp_r,
        const bench::d3d::Rect& safe_r,
        const bench::d3d::SceneFrame& frame,
        const bench::d3d::HudRegionAllocator& hud_alloc,
        const ImVec2& cursor_px,
        std::optional<bench::d3d::ArRect>* card_bounds_out = nullptr);
    void draw_viewport_overlays(
        const bench::d3d::Rect& vp_r,
        const bench::d3d::Rect& safe_r,
        const bench::d3d::SceneFrame& frame,
        const bench::d3d::SceneInput& sin,
        const ImGuiIO& io);
    void draw_ar_pin_layer(
        const bench::d3d::Rect& vp_r,
        const bench::d3d::Rect& safe_r,
        const bench::d3d::SceneFrame& frame,
        const bench::d3d::SceneInput& sin,
        const std::vector<bench::d3d::ArRect>& hud);
    void draw_speed_menu_items();
    // Short text for the top-bar design chip: the RTL top module, else the profile label.
    std::string design_chip_text() const;
    std::string format_pick_badge(const std::optional<bench::d3d::PickHit>& hit) const;
    std::string format_net_bit(uint32_t net_id, uint32_t bit) const;
    void draw_bottom_splitter(const bench::d3d::Rect& r, float current_bottom_px, float win_h, float dpi_scale);
    void draw_right_splitter(const bench::d3d::Rect& r, float current_right_px, float win_w, float dpi_scale);

    void draw_bottom_drawer(const bench::d3d::Rect& r);
    void draw_right_drawer(const bench::d3d::Rect& r);
    void draw_tab_inspector();
    void draw_inspector_board_io(const bench::d3d::SceneInput& sin);
    void draw_tab_pmod();
    void draw_tab_decoders();
    void draw_tab_faults_ws();
    void draw_command_palette(float win_w, float win_h);
    void draw_help_overlay(
        const bench::d3d::Rect& vp_r,
        const bench::d3d::Rect& safe_r,
        const bench::d3d::SceneFrame& frame,
        float win_w,
        float win_h);
    void draw_hardware_deck(const bench::d3d::Rect& r);
    void draw_deck_pmod_rack(const bench::d3d::DeckZoneRects& z, const bench::d3d::Rect& r);
    // Attach / detach rows for Pmod bay b (shared by the bay popover and the overflow menu).
    void draw_deck_bay_menu_items(int b);
    void draw_quick_start_strip(const bench::d3d::Rect& safe_r);
    void draw_launch_rim_pulse(const bench::d3d::Rect& vp_r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame);
    // Onboarding (Quick-Start strip + first-launch rim pulse); never touches disk in
    // deterministic or capture runs.
    bool onboarding_interactive() const noexcept;
    void load_onboarding_state();
    void save_onboarding_state();
    void note_onboarding_step(int step);
    // First-run viewport hint ("Drag to orbit · Scroll to zoom · F1"): permanently dismissed after
    // the first orbit AND the first part click (persisted with the onboarding state).
    void note_hint_orbit();
    void note_hint_part_click();
    bool viewport_hint_dismissed() const noexcept;
    void draw_launch_visibility_chip(const bench::d3d::Rect& safe_r);
    // Viewport bottom strip: 72 pt scrim + borderless camera presets + Fit / Ortho ghost icons.
    // Returns the strip's top edge; `strip_right_x` = right edge of its interactive controls.
    float draw_camera_strip(const bench::d3d::Rect& safe_r, float& strip_right_x);
    // 56 x 56 live orientation puck (top-right): click toggles Top / Hero, drag orbits.
    bench::d3d::HudRect draw_orientation_puck(const bench::d3d::Rect& safe_r, const ImGuiIO& io);
    // Alt-hold Shortcut X-ray (badges over controls; never on the foreground draw list).
    bool shortcut_xray_active() const noexcept;
    bool shortcut_xray_pending() const noexcept;
    void draw_vga_monitor(const bench::d3d::WorkbenchRects& rects, float win_w, float win_h);
    void draw_vga_docked(const bench::d3d::Rect& stage);
    void draw_vga_floating(const bench::d3d::Rect& safe_r, float win_w, float win_h);
    void draw_vga_controls_row(float content_w, bool raw_raster, bool can_save);
    void draw_vga_screen(const ImVec2& bezel_p0, const ImVec2& bezel_p1, bool raw_raster);
    void save_vga_png();
    void draw_vga_save_button(const char* id, float size_logical);
    std::string vga_footer_text(bool vga_conn) const;
    void draw_vga_telemetry_card(const ImVec2& p0, float w, float max_h, bool vga_conn);
    void poll_vga(uint64_t now_ns);
    void clear_live_vga() noexcept;
    void fill_demo_vga_smpte(uint64_t demo_t_ps);
    bool step_oled_phosphor_and_mark_dirty(float dt_s) noexcept;

    Options opts_{};
    bench::d3d::GlRenderer renderer_;
    bench::d3d::BenchScene scene_{};
    bench::d3d::WorkbenchLayoutState layout_{};
    StudioFonts fonts_{};
    bench::d3d::ui::StudioUiContext ui_ctx_{};

    bench::d3d::StudioSettings settings_{};
    float text_zoom_{1.0f};
    bench::d3d::ThemeId active_theme_{bench::d3d::ThemeId::ObsidianStudio};
    bench::d3d::LightingRig active_rig_{bench::d3d::LightingRig::Studio};
    bool theme_dirty_{true};
    float last_dpi_scale_{1.0f};
    float top_bar_min_pt_{0.0f};     // narrowest top bar (logical pt) measured by draw_top_bar
    float min_window_w_units_{0.0f}; // last SDL minimum window size applied by render_frame
    float min_window_h_units_{0.0f};
    bench::d3d::Rect last_safe_viewport_{};

    std::unique_ptr<bench::d3d::VerifiedControlClient> client_{};
    std::future<std::unique_ptr<bench::d3d::VerifiedControlClient>> connecting_{};
    bench::Controls controls_{};
    ipc::Snapshot snapshot_{};
    bool has_snapshot_{false};
    bool workspace_preloaded_{false};
    bool workspace_preload_failed_{false};
    bool visibility_confirmed_{false};
    using SteadyClock = std::chrono::steady_clock;
    static constexpr auto kVisualStaleTimeout = std::chrono::milliseconds(1500);
    static constexpr auto kVisualAttachWarmupTimeout = std::chrono::milliseconds(500);

    ipc::BoardVisualState visual_state_{};
    bool has_visual_state_{false};
    bool visual_expired_{false};
    uint64_t last_visual_epoch_{0u};
    bool has_visual_v11_baseline_{false};
    uint64_t last_v11_time_ps_{0u};
    uint64_t last_v11_cycles_{0u};
    uint64_t last_v11_leds_{0u};
    std::optional<SteadyClock::time_point> v11_advance_without_visual_since_{};
    std::optional<SteadyClock::time_point> visual_attach_wait_since_{};
    uint32_t last_oled_frame_seq_{0u};
    bool oled_live_uploaded_{false};
    bool oled_dirty_{true};
    uint64_t retry_connect_ns_{0u};
    uint64_t retry_send_ns_{0u};
    uint64_t next_req_id_{1u};
    double throughput_{0.0};
    ipc::SimPacingMode pacing_mode_{opts_.pacing};
    std::string status_message_{"Disconnected"};
    bool status_is_error_{false};

    uint32_t keyboard_mask_{0u};
    uint32_t mouse_mask_{0u};
    uint32_t panel_mask_{0u};
    // Momentary D-pad keys accepted on key-down (indexed by button bit 0=C,1=D,2=L,3=R,4=U).
    std::array<bool, 5> accepted_key_buttons_{};
    std::optional<uint64_t> pending_arm_req_id_{};
    uint64_t pending_arm_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pending_arm_retrying_{false};
    bool pending_arm_deferred_{false};
    bool pending_arm_deferred_from_preload_{false};
    // Trigger edits made while a Disarm -> Configure -> Arm reconfiguration is still in flight.
    bool trigger_reconfig_rearm_{false};
    bool trigger_reconfig_dirty_{false};
    // The in-flight Configure came from a live trigger edit: the worker's Analyzer::configure
    // already arms any non-Off trigger (and disarms Off), so no follow-up Arm is sent.
    bool pending_configure_only_{false};
    bool front_retry_from_preload_{false};
    std::unordered_set<uint64_t> preload_req_ids_{};
    bool pending_probe_mask_sync_{false};
    bench::d3d::AnalyzerStatusFence analyzer_status_fence_{};

    // Standalone demo state
    bool demo_running_{false};
    bool demo_armed_{false};
    bool demo_freerun_{false};
    // Demo trigger: armed at demo_arm_time_ps_, hit (captured) at demo_trigger_ps_.
    uint64_t demo_arm_time_ps_{0u};
    std::optional<uint64_t> demo_trigger_ps_{};
    // Demo acquisition end: set when a One-shot completes or the user stops a capture. Retained
    // samples and the analytic clock stop here, independent of the running Demo simulation.
    std::optional<uint64_t> demo_capture_end_ps_{};
    uint8_t demo_switches_{0u};
    uint16_t demo_buttons_{0u};
    // Board power (SW8) + cosmetic FPGA boot (LD13 lit at once, DONE after 600 ms).
    bool board_power_on_{true};
    bool power_off_was_running_{false};
    bool power_off_was_slow_running_{false};
    // Live power-on hand-off: the cold restart drops the control session, so the run intent and
    // the physical switch positions are re-applied once the restarted generation is ready.
    bool power_on_pending_resume_{false};
    std::optional<uint8_t> power_on_pending_switches_{};
    // Live switch positions while SW8 is off (the worker is frozen and receives nothing).
    uint8_t off_switches_{0u};
    bench::d3d::BoardBootSequence boot_{};
    // Visible plunger depression for the four aux pushbuttons (bits 5..8: PB1, PB2, PROG, PS-RST)
    // in Live mode (the 5-bit PL mask in controls_.buttons never carries them).
    uint16_t aux_buttons_vis_{0u};
    uint8_t demo_press_count_{0u};
    bool demo_eth_link_{false};
    bool demo_eth_act_{false};
    bool demo_done_led_{false};
    uint64_t demo_time_ps_{0u};
    std::vector<ipc::EventSlot> demo_events_{};
    std::optional<std::array<uint8_t, 4>> demo_spi_last_levels_{};
    std::optional<std::array<uint8_t, 4>> demo_spi_last_raw_{};
    // Raw SPI source nets behind JB1..JB4 (CS_N, MOSI, MISO, SCLK); 0 = no raw net.
    static constexpr std::array<uint32_t, 4> kDemoSpiRawNets{22u, 23u, 0u, 21u};

    // Analyzer & Decoders & Faults & Workspace
    ipc::AnalyzerStatus analyzer_status_{};
    std::vector<ipc::EventSlot> analyzer_events_{};
    // Next analyzer ring ordinal to read: analyzer_events_ mirrors the worker's whole retained
    // ring (8,192 events), appended incrementally while acquisition is live.
    // The cursor also remembers the last consumed event so a Clear / worker restart that refilled
    // the ring past it is detected (see ipc::read_analyzer_events_since).
    ipc::AnalyzerReadCursor analyzer_read_cursor_{};
    // Worker generation analyzer_events_ belongs to: a new generation restarts the ring.
    uint64_t analyzer_events_generation_{0u};
    // Scope drawer auto-size: content height (pt) the lanes need, and whether the user dragged the
    // drawer taller than that (then their height wins).
    float scope_content_h_pt_{0.0f};
    bool scope_drawer_user_sized_{false};
    bool scope_continuous_{false}; // Scope mode: One-shot (false) or Continuous
    std::optional<uint64_t> frozen_trigger_ps_{};
    std::optional<std::pair<uint64_t, uint64_t>> pending_view_range_{};
    int selected_net_{16};
    int selected_kind_{1};
    uint64_t analyzer_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pause_on_trigger_{false};
    bool analyzer_paused_{false};
    bool fit_waveform_requested_{false};
    uint64_t view_start_ps_{0u};
    uint64_t view_end_ps_{64'000'000ULL};
    uint64_t base_span_ps_{64'000'000ULL};
    std::array<bool, 7> ui_btn_held_{};
    // Shift+Click latched buttons stay pressed until unlatched, board reset or disconnect.
    std::array<bool, 7> ui_btn_latched_{};
    // Momentary panel holds requested this frame (OR across Deck + Inspector).
    std::array<bool, 7> panel_hold_req_{};
    // Item whose press toggled a latch: it must not also start a momentary hold.
    ImGuiID latch_consumed_item_{0u};
    int protocol_decoder_{0};
    // Decoding walks the whole capture, so the Protocols tab redoes it only when its input changed.
    struct DecodeCache {
        const void* source{nullptr};
        std::size_t count{0u};
        uint64_t first_seq{0u};
        uint64_t last_seq{0u};
        uint64_t last_ps{0u};
        int protocol{-1};
        uint32_t uart_net{0u};
        uint64_t uart_baud{0u};
        bool operator==(const DecodeCache&) const = default;
    };
    DecodeCache decode_key_{};
    std::vector<trace::DecodeAnnotation> decoded_{};
    int fault_net_{0};
    int fault_kind_{1};
    char workspace_path_buf_[256]{"workspace.json"};
    std::string workspace_status_{};
    bench::WorkspaceConfig workspace_cfg_{};

    // Peripherals & UI State
    bench::OledCanvasModel oled_{};
    bench::AclTiltModel acl_{};
    bench::d3d::PmodCards3dState pmod_cards_{};
    bench::OledCanvasModel pmod_oled_demo_{};
    bench::AclTiltModel pmod_acl_demo_{};
    ipc::PmodAclVisualState live_pmod_acl_{};
    uint8_t live_pmod_acl_port_{ipc::kPmodPortDetached};
    uint8_t live_pmod_oled_port_{ipc::kPmodPortDetached};
    bool has_live_pmod_acl_{false};
    ipc::OledVisualFrame live_pmod_oled_{};
    bool has_live_pmod_oled_{false};
    uint32_t last_pmod_oled_frame_seq_{0u};
    bool pmod_oled_tex_dirty_{true};
    ipc::PmodSsdVisualState live_pmod_ssd_{};
    bool has_live_pmod_ssd_{false};
    uint8_t demo_ssd_value_{0x42u};
    float demo_ssd_accum_s_{0.0f};
    bool cli_requested_pmod_cards_{false};
    bool pending_pmod_cards_sync_{false};
    bool pending_pmod_cards_from_preload_{false};
    bool pending_pmod_ssd_sync_{false};
    bool pending_pmod_ssd_from_preload_{false};
    bool pending_pmod_ssd_pre_detach_{false};
    bool pending_pmod_ssd_pre_detach_from_preload_{false};
    bool ssd_explicit_detach_intent_{false};
    uint64_t ssd_explicit_detach_rev_{0u};
    bool acl_oled_explicit_detach_intent_{false};
    uint64_t acl_oled_explicit_detach_rev_{0u};
    // Sticky explicit-detach history for workspace save: survives worker ack
    // (unlike the *_intent_ sync flags) and clears only when the card attaches.
    bool ssd_explicit_detach_history_{false};
    bool acl_oled_explicit_detach_history_{false};
    bench::d3d::PmodCardCommandTracker pmod_card_tracker_{};
    bool pending_pmod_acl_shock_{false};
    int pending_pmod_acl_shock_port_{-1};
    uint16_t pending_pmod_acl_shock_mg_{4000u};
    uint16_t pending_pmod_acl_shock_dur_ms_{40u};
    bool dragging_acl_card_{false};
    uint64_t last_acl_drag_send_ns_{0u};
    bool pmod_cards_section_open_{true};
    int active_preset_{1};
    int tier_choice_{0};
    int active_right_tab_{0};
    bool show_telemetry_{false};
    bool help_open_{false};
    // Hardware Deck: last laid-out height (0 when hidden) and the bay whose popover is open.
    float last_deck_h_{0.0f};
    int deck_bay_popup_{-1};
    // Onboarding: Quick-Start strip steps (switch, button/LED, run/step), dismissal and the
    // 1.2 s launch rim pulse clock.
    std::array<bool, 3> quick_start_done_{};
    bool quick_start_dismissed_{true};
    bool onboarding_loaded_{false};
    float launch_pulse_t_{0.0f};
    bool hint_orbited_{false};
    bool hint_part_clicked_{false};
    float hint_alpha_{1.0f};
    // Alt-hold Shortcut X-ray: Alt pressed alone arms it; any other key (e.g. an Alt+1..5 camera
    // chord) disarms it for the rest of the hold and blocks re-arming for 400 ms.
    bool alt_xray_armed_{false};
    uint64_t alt_down_ns_{0u};
    uint64_t alt_chord_ns_{0u};
    // Orientation puck drag state + 250 ms hover-card dwell.
    bool puck_dragged_{false};
    std::optional<bench::d3d::PickHit> hover_card_hit_{};
    float hover_card_dwell_s_{0.0f};
    bool hover_card_pending_{false};
    uint8_t last_seen_leds_{0u};
    bool has_last_seen_leds_{false};
    // VGA screen size from the last frame (decides whether integer 1:1 can fit).
    float vga_last_screen_w_{0.0f};
    float vga_last_screen_h_{0.0f};
    // Board framing: pending explicit fit (Home / Fit / workspace switch / preset) and the
    // "camera follows layout" latch that is cleared as soon as the user orbits/pans/zooms.
    bool fit_requested_{false};
    bool fit_instant_{false};
    bool auto_frame_{false};
    bool first_frame_framed_{false};
    float last_layout_win_w_{0.0f};
    float last_layout_win_h_{0.0f};
    bench::d3d::Rect last_framed_safe_vp_{};
    int last_framed_oled_port_{-1};
    int last_framed_acl_port_{-1};
    int last_framed_ssd_port_{-1};
    uint32_t viewport_interactions_{0u};
    // ---- Project sheet ----
    struct DialogInbox { // filled by the desktop's file dialog, possibly from another thread
        std::mutex mutex{};
        std::vector<std::string> paths{};
        std::string error{};
        bool done{false};
    };
    ProjectLauncher launcher_{};
    ProjectProblem project_problem_{}; // a path that could not be opened at all
    std::shared_ptr<DialogInbox> dialog_inbox_{std::make_shared<DialogInbox>()};
    SDL_Window* window_{nullptr};
    std::array<char, 2048> project_input_{};
    std::filesystem::path last_project_try_{};
    float project_card_h_{0.0f};
    bool project_open_{false};
    bool project_focus_input_{false};
    bool drop_hover_{false};
    bool quit_requested_{false};
    bool palette_open_{false};
    bool palette_focus_input_{false};
    char palette_query_[128]{};
    int palette_sel_{0};
    std::string toast_msg_{};
    bool toast_is_error_{false};
    float toast_remaining_s_{0.0f};
    bool external_dirty_{true};
    // The viewport hover callout is visible this frame (tooltips elsewhere yield to it).
    bool hover_card_visible_{false};
    // Draw list of the single "##ViewportHUD" window (valid between its Begin/End in a frame).
    ImDrawList* hud_dl_{nullptr};
    bool last_scene_wants_redraw_{true};

    // Render-on-demand rate telemetry
    float render_fps_ema_{0.0f};
    bool render_continuous_{false};
    bool render_rate_shows_fps_{false};
    bool prev_frame_requested_redraw_{false};
    uint64_t last_render_ns_{0u};

    // Debounced FBO sizing
    uint32_t fbo_w_{0u};
    uint32_t fbo_h_{0u};
    uint32_t pending_fbo_w_{0u};
    uint32_t pending_fbo_h_{0u};
    uint64_t pending_fbo_since_ns_{0u};
    uint64_t last_fbo_apply_ns_{0u};

    // Viewport mouse interaction & M3B Pmod probe/overlay state
    std::optional<bench::d3d::PickHit> pressed_hit_{};
    std::optional<unsigned> held_3d_button_{};
    bool left_dragging_{false};
    bool orbit_drag_active_{false};
    bool pressed_interactive_part_{false};
    ImVec2 rmb_press_pos_{0.0f, 0.0f};
    std::optional<bench::d3d::PickHit> rmb_press_hit_{};
    bool rmb_tracking_{false};
    bool rmb_dragged_{false};
    std::optional<uint32_t> context_menu_pin_net_{};
    bool show_pin_overlays_{true};
    std::array<uint8_t, 32> demo_pmod_faults_{};
    std::vector<uint32_t> probed_pmod_nets_{};
    std::optional<uint32_t> hovered_analyzer_net_{};
    std::optional<uint32_t> scroll_to_probed_net_{};

    // Slice 4: live XDC pin labels, slow motion, HighlightBus, cause-and-effect markers.
    RtlBindings rtl_bindings_{};
    ArPinMode ar_pin_mode_{ArPinMode::Off};
    // Stable hover targets (last frame) + the values claimed while drawing this frame; they are
    // committed at the end of render_frame so every surface reads one consistent target.
    bench::d3d::HighlightTarget deck_hover_{};
    bench::d3d::HighlightTarget ar_hover_{};
    bench::d3d::HighlightTarget deck_hover_next_{};
    bench::d3d::HighlightTarget ar_hover_next_{};
    // 180 ms ring pulse after clicking a 3D switch / button (off in deterministic runs).
    bench::d3d::HighlightTarget click_pulse_{};
    float click_pulse_t_{0.0f};
    bench::d3d::SlowMotionClock slow_clock_{};
    bool slow_running_{false};
    bool slow_resume_after_restart_{false};
    bool user_restart_in_flight_{false};
    bool restart_had_snapshot_{false};
    uint64_t restart_origin_generation_{0ULL};
    bool prev_pause_triggered_{false};
    float slow_pulse_t_{0.0f};    // 1 -> 0 flash of the clock heartbeat on every slow cycle
    float heartbeat_phase_{0.0f}; // RT / Turbo heartbeat phase (0..1)
    std::deque<bench::d3d::InputMarker> input_markers_{};
    std::optional<uint8_t> committed_switches_{};
    std::optional<uint8_t> committed_buttons_{};

    struct VgaMonitorState {
        bool open{false};
        bool integer_scale{false}; // fill the monitor; "Exact" is one click away
        bool linear{false};
        bool aspect_4x3{true};
        uint64_t last_epoch{0u};
        ipc::VgaFrameInfo info{};
        uint32_t signal{static_cast<uint32_t>(ipc::VgaSignal::NoSignal)};
        uint32_t source{static_cast<uint32_t>(ipc::VgaSource::Unbound)};
        bool has_frame{false};
        bool tex_dirty{false};
        std::vector<uint16_t> rgb444{};
        std::vector<uint8_t> rgba{};
        double fps_ema{0.0};
        uint64_t last_frame_ns{0u};
        uint64_t demo_frame_seq{0u};
    } vga_{};
};

} // namespace vzlab::bench3d_app

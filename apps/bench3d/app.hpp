#pragma once

#include "cli.hpp"
#include "project_launcher.hpp"
#include "rtl_bindings.hpp"
#include "ui_widgets.hpp"

#include "bench/3d/board_power.hpp"
#include "bench/3d/control_client.hpp"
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
#include "bench/3d/studio_settings.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/top_bar_plan.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/3d/workspace3d.hpp"
#include "bench/controls.hpp"
#include "bench/pmod_widgets.hpp"
#include "bench/waveform.hpp"
#include "bench/workspace.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/protocol.hpp"
#include "ipc/vga_visual.hpp"
#include "trace/decoder.hpp"

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <future>
#include <iterator>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace vzlab::bench3d_app {

// ---- Studio fonts ----
struct StudioFonts {
    ImFont *sans{nullptr}, *semibold{nullptr}, *mono{nullptr}, *mono_bold{nullptr};
    const char* backend{"builtin"};
};
StudioFonts load_studio_fonts(float ui_scale, bool builtin_font);

// ---- Canonical board & Pmod metadata ----
inline constexpr std::array<const char*, 8> kSwPins{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
inline constexpr std::array<const char*, 8> kLdPins{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};
inline constexpr std::array<const char*, 4> kBayNames{"JA", "JB", "JC", "JD"};
inline constexpr std::array<const char*, 5> kDpadNames{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};

inline constexpr const char* kCanonicalNetItems[] = {
    "clk", "reset_n", "rom_data", "external_ff", "stimulus", "pull_low", "sda", "addr", "comb", "captured",
    "i2c_scl", "i2c_sda", "irq", "sync_count", "skew_clk", "loop", "SW[7:0]", "BTN[4:0]", "LD[7:0]",
    "seg_lo", "seg_hi", "spi_sclk", "spi_cs_n", "spi_mosi", "spi_miso", "spi_reset_n", "i2c_reset_n",
    "JA1", "JA2", "JA3", "JA4", "JA7", "JA8", "JA9", "JA10",
    "JB1", "JB2", "JB3", "JB4", "JB7", "JB8", "JB9", "JB10",
    "JC1", "JC2", "JC3", "JC4", "JC7", "JC8", "JC9", "JC10",
    "JD1", "JD2", "JD3", "JD4", "JD7", "JD8", "JD9", "JD10"
};
static_assert(std::size(kCanonicalNetItems) == 59, "all 59 canonical nets selectable");

constexpr unsigned canonical_net_width(int net_id) noexcept {
    switch (net_id) {
    case 2: case 7: case 8: case 9: case 13: case 16: case 18: return 8u;
    case 17: return 5u;
    case 19: case 20: return 7u;
    default: return 1u;
    }
}

struct PmodPinMeta { uint32_t net_id; const char* name; const char* header; uint8_t pin_number; const char* ball; const char* role; };

inline constexpr std::array<PmodPinMeta, 32> kPmodPinMeta{{
    {27u, "JA1", "JA", 1u, "Y11", "LD0 (PL Out)"},   {28u, "JA2", "JA", 2u, "AA11", "LD1 (PL Out)"},
    {29u, "JA3", "JA", 3u, "Y10", "LD2 (PL Out)"},   {30u, "JA4", "JA", 4u, "AA9", "LD3 (PL Out)"},
    {31u, "JA7", "JA", 7u, "AB11", "LD4 (PL Out)"},  {32u, "JA8", "JA", 8u, "AB10", "LD5 (PL Out)"},
    {33u, "JA9", "JA", 9u, "AB9", "LD6 (PL Out)"},   {34u, "JA10", "JA", 10u, "AA8", "LD7 (PL Out)"},
    {35u, "JB1", "JB", 1u, "W12", "SPI_CS_N"},       {36u, "JB2", "JB", 2u, "W11", "SPI_MOSI"},
    {37u, "JB3", "JB", 3u, "V10", "SPI_MISO"},       {38u, "JB4", "JB", 4u, "W8", "SPI_SCLK"},
    {39u, "JB7", "JB", 7u, "V12", "BTN0 (BTNC)"},    {40u, "JB8", "JB", 8u, "W10", "BTN1 (BTND)"},
    {41u, "JB9", "JB", 9u, "V9", "BTN2 (BTNL)"},     {42u, "JB10", "JB", 10u, "V8", "BTN3 (BTNR)"},
    {43u, "JC1", "JC", 1u, "AB7", "I2C_SCL (OD)"},   {44u, "JC2", "JC", 2u, "AB6", "I2C_SDA (OD)"},
    {45u, "JC3", "JC", 3u, "AA4", "GPIO / Hi-Z"},    {46u, "JC4", "JC", 4u, "Y4", "GPIO / Hi-Z"},
    {47u, "JC7", "JC", 7u, "R6", "GPIO / Hi-Z"},     {48u, "JC8", "JC", 8u, "T6", "GPIO / Hi-Z"},
    {49u, "JC9", "JC", 9u, "U4", "GPIO / Hi-Z"},     {50u, "JC10", "JC", 10u, "T4", "GPIO / Hi-Z"},
    {51u, "JD1", "JD", 1u, "V7", "GPIO / Hi-Z"},     {52u, "JD2", "JD", 2u, "W7", "GPIO / Hi-Z"},
    {53u, "JD3", "JD", 3u, "V5", "GPIO / Hi-Z"},     {54u, "JD4", "JD", 4u, "V4", "GPIO / Hi-Z"},
    {55u, "JD7", "JD", 7u, "W6", "GPIO / Hi-Z"},     {56u, "JD8", "JD", 8u, "W5", "GPIO / Hi-Z"},
    {57u, "JD9", "JD", 9u, "U6", "GPIO / Hi-Z"},     {58u, "JD10", "JD", 10u, "U5", "GPIO / Hi-Z"},
}};

constexpr const PmodPinMeta* find_pmod_pin_meta(uint32_t nid) noexcept {
    return (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) ? &kPmodPinMeta[nid - ipc::kPmodBaseNetId] : nullptr;
}
constexpr const char* pmod_level_label(uint8_t lv) noexcept { constexpr std::array<const char*, 4> k{"LOW", "HIGH", "X", "Z"}; return lv < 4u ? k[lv] : "?"; }
constexpr const char* pmod_level_short(uint8_t lv) noexcept { constexpr std::array<const char*, 4> k{"0", "1", "X", "Z"}; return lv < 4u ? k[lv] : "?"; }
constexpr const char* pmod_dir_label(uint8_t d) noexcept { constexpr std::array<const char*, 4> k{"Hi-Z", "Out", "OD", "Conflict"}; return d < 4u ? k[d] : "?"; }
constexpr const char* pmod_fault_label(uint8_t f) noexcept { constexpr std::array<const char*, 6> k{"None", "Stuck at 0", "Stuck at 1", "Not connected", "Unknown (X)", "Inverted"}; return f < 6u ? k[f] : "Fault"; }
constexpr const char* pmod_port_name(int port) noexcept { return (port >= 0 && port < 4) ? kBayNames[static_cast<std::size_t>(port)] : "Detached"; }
constexpr uint8_t pmod_pin_fault_from_kind(ipc::FaultKind kind) noexcept {
    switch (kind) {
    case ipc::FaultKind::stuck_0: return ipc::PmodPinFault::kStuck0;
    case ipc::FaultKind::stuck_1: return ipc::PmodPinFault::kStuck1;
    case ipc::FaultKind::open_z:  return ipc::PmodPinFault::kOpen;
    case ipc::FaultKind::force_x: return ipc::PmodPinFault::kStuckX;
    case ipc::FaultKind::invert:  return ipc::PmodPinFault::kInvert;
    default:                      return ipc::PmodPinFault::kNone;
    }
}

std::optional<int> fuzzy_match_score(std::string_view hay, std::string_view needle) noexcept;
std::string format_time_ps(uint64_t ps);
std::string format_clock_ps(uint64_t ps);
uint64_t compute_nice_tick_step(uint64_t span_ps, float wave_w, float target_px_per_tick) noexcept;
bool is_actionable_hover(const std::optional<bench::d3d::PickHit>& hit) noexcept;
const char* format_led_status(char* buf, std::size_t len, bool pwr, bool is_x, bool is_z, bool has_vis, float duty, bool on) noexcept;

// ---- App commands & types ----
enum class ButtonSource : uint8_t { Keyboard = 0, Pointer3d = 1, Panel = 2 };
enum class ArPinMode : int { Off = 0, Bound = 1, All = 2 };

enum class StudioCmd : uint8_t {
    OpenProject, RebuildProject, WsBench, WsScope, WsVideo,
    RunPause, Step, Reset, RestartSession, TogglePacing,
    Slow0_5Hz, Slow2Hz, Slow10Hz, Slow100Hz,
    FitBoard, CamHero, CamTop, CamIo, CamPmod, CamPorts, ToggleOrtho, ZoomIn, ZoomOut,
    RigStudio, RigBright, RigDramatic, ThemeDark, ThemeLight, TextLarger, TextSmaller, TextReset,
    ToggleScope, ToggleInspector, ToggleVga, ToggleVgaPopout, ToggleHelp, TogglePalette,
    FreezeAnalyzer, ArmTrigger, FitWaveform, ToggleTelemetry, TogglePinOverlays, CycleArLabels, ExportPng,
};

struct PaletteCmdEntry { const char *category, *label, *shortcut; StudioCmd cmd; };

class Bench3dApp {
public:
    using Options = Bench3dOptions;

    explicit Bench3dApp(Options opts);
    ~Bench3dApp();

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

    void set_fonts(const StudioFonts& f) noexcept { fonts_ = f; }
    bool visibility_confirmed() const noexcept { return visibility_confirmed_; }
    void set_visibility_confirmed(bool v) noexcept;

    bool wants_redraw() const noexcept;
    bool needs_active_poll() const noexcept { return wants_redraw() || !opts_.demo_mode; }

    bool tick(float dt_s);
    void handle_sdl_event(const SDL_Event& ev);
    void render_frame(SDL_Window* window, float dt_s, bool force_sync_bake = false);

    bool write_smoke_artifacts(const std::filesystem::path& out_dir) const;
    bool write_window_artifacts(const std::filesystem::path& out_dir, uint32_t win_w, uint32_t win_h) const;
    bool write_screenshot_png(const std::filesystem::path& png_path, uint32_t win_w, uint32_t win_h, std::string& err) const;

private:
    struct CalloutDetails {
        std::string badge, title, status_line, fault_badge, hint;
        bool probed_badge{false}, has_logic_level{false};
        uint8_t logic_level{ipc::PmodPinLevel::kLow};
        bench::d3d::Vec3 world_anchor{};
    };
    struct EventSliceKey {
        const void* src{nullptr}; std::size_t count{0u}; uint64_t first_seq{0u}, last_seq{0u}, last_ps{0u};
        bool operator==(const EventSliceKey&) const = default;
    };
    static EventSliceKey make_event_key(const std::vector<ipc::EventSlot>& evs) noexcept;

    struct CachedChannelWave {
        uint32_t net_id{0u}; uint64_t view_start{0u}, view_end{0u}, scope_now{0u}; uint32_t cols{0u};
        std::optional<uint64_t> trig_ps{};
        std::vector<bench::ChannelWaveformSummary> pyr{};
        struct BusSeg { uint64_t t0, t1; uint8_t val, x_m, z_m; bool left_edge, right_edge; };
        std::vector<BusSeg> bus{};
        std::optional<uint64_t> first_in_view{}; bool has_init{false};
    };

    static bool same_rect(const bench::d3d::Rect& a, const bench::d3d::Rect& b) noexcept;

    // Commands, settings & onboarding
    void execute_command(StudioCmd cmd);
    bool dispatch_shortcut(const bench::d3d::KeymapEntry& entry, bool nav_focused_item);
    static const std::array<PaletteCmdEntry, 40>& palette_commands() noexcept;

    void set_theme(bench::d3d::ThemeId next);
    void set_lighting_rig(bench::d3d::LightingRig next);
    void set_text_zoom(float zoom);
    void load_studio_settings();
    void save_studio_settings(std::string_view opened_project = {});
    void open_requested_panel();
    bool onboarding_interactive() const noexcept;
    void load_onboarding_state();
    void save_onboarding_state();
    void note_onboarding_step(int step);
    void note_hint_orbit();
    void note_hint_part_click();
    bool viewport_hint_dismissed() const noexcept { return hint_orbited_ && hint_part_clicked_; }
    bool shortcut_xray_active() const noexcept;
    bool shortcut_xray_pending() const noexcept { return alt_xray_armed_ && !shortcut_xray_active(); }

    // Shared Pmod & PNG helpers
    std::pair<bool, unsigned> pmod_oled_state() const noexcept;
    std::pair<uint8_t, uint8_t> pmod_ssd_masks(bool live_match) const noexcept;
    uint8_t pmod_pin_active_fault(uint32_t nid, bool pv_ok, const ipc::PmodPinVisual& pv) const noexcept;
    void save_timestamped_png(const char* prefix, uint32_t w, uint32_t h, const uint8_t* rgba, const char* label);

    // Panel buttons & latches
    void release_ui_held_buttons();
    bool ui_button_engaged(unsigned bit) const noexcept;
    void set_ui_button_flag(std::array<bool, 7>& arr, unsigned bit, bool val, bool dirty = false);
    void unlatch_all_buttons();
    void apply_panel_button_holds();
    bool handle_panel_button_input(unsigned bit, bool active);
    bool draw_panel_button(unsigned bit, const char* id, const char* label, const char* tooltip,
                           const bench::d3d::SceneInput& sin, float size_l, float width_l = 0.0f, int label_px = 12);

    // Session, Pmod cards, probes & faults
    bool has_queue_room(std::size_t n = 1u) const noexcept;
    void fail_queue_full(const char* msg);
    void clear_pending_arm() noexcept;
    void clear_live_oled() noexcept;
    void clear_live_pmod_cards() noexcept;
    bool has_pending_pmod_cards_command() const noexcept;
    bool has_pending_workspace_restore() const noexcept;
    void pop_front_control_action() noexcept;
    void mark_action_from_preload(bench::Action& act);
    void mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope scope = bench::d3d::PmodCardCmdScope::all) noexcept;
    bool is_card_hit_valid(const bench::d3d::PickHit& hit) const noexcept;
    bool has_matching_live_pmod_acl(int expected_port) const noexcept;
    void prune_stale_card_selection() noexcept;

    bench::d3d::PmodCardTrackedState current_tracked_pmod_state() const noexcept;
    void apply_tracked_pmod_state(const bench::d3d::PmodCardTrackedState& st) noexcept;
    void apply_pmod_rollback(const bench::d3d::PmodCardTrackedState& restore, bool rb_acl_oled, bool rb_ssd, bool& cancelled_shock) noexcept;
    void sync_demo_acl_from_state() noexcept;
    bool enqueue_pmod_cards_command(bool include_shock, uint16_t shock_mg = 4000u, uint16_t shock_dur_ms = 40u);
    bool enqueue_pmod_ssd_detach();
    bool send_pmod_cards_command();
    bool send_pmod_ssd_command();
    bool send_pmod_restore_transition(bool from_preload, bool& out_acl, bool& out_ssd, bool& out_det);
    void request_pmod_acl_shock(uint16_t amp_mg = 4000u, uint16_t dur_ms = 40u);
    bool set_pmod_single_port(int& slot, int other_slot, const char* other_name, int port);
    bool set_pmod_oled_port(int port) { return set_pmod_single_port(pmod_cards_.oled_port, pmod_cards_.acl_port, "ACL", port); }
    bool set_pmod_acl_port(int port) { return set_pmod_single_port(pmod_cards_.acl_port, pmod_cards_.oled_port, "OLED", port); }
    bool set_pmod_ssd_port(int port, int dual_port);
    void detach_pmod_bay(int bay);
    const char* pmod_bay_occupant(int bay) const noexcept;

    void reset_session_state() noexcept;
    bool live() const noexcept;
    void select_preset(int idx) noexcept;
    void set_workspace_mode(bench::d3d::WorkspaceMode m) noexcept;
    void sync_workspace_mode_from_layout() noexcept;
    void request_board_fit(bool instant = false) noexcept;
    void fit_board_to_view() noexcept;
    void apply_pending_board_fit(const bench::d3d::WorkbenchRects& rects, float win_w, float win_h) noexcept;
    void note_viewport_interaction() noexcept;
    void open_vga_monitor() noexcept;
    void close_vga_monitor() noexcept;
    void toggle_vga_monitor() noexcept;
    void toggle_help_overlay() noexcept;
    void open_command_palette() noexcept;
    bool pacing_available() const noexcept;
    void toggle_switch(unsigned bit);
    void press_button(unsigned bit, bool down, ButtonSource src);
    void trigger_reset();
    void set_board_power(bool on);
    void toggle_board_power() { set_board_power(!board_power_on_); }
    void trigger_prog_reconfigure();
    void open_inspector_for_part(uint32_t part_id) noexcept;
    void trigger_step();
    void demo_advance_cycles(uint32_t cycles);
    void demo_check_trigger(const ipc::EventSlot& ev);
    void demo_poll_clock_trigger();
    bool demo_qualifier_passes(const ipc::TriggerConfig& cfg, uint64_t at_ps, const ipc::EventSlot* incoming) const;
    void demo_end_acquisition(uint64_t end_ps);
    void demo_begin_acquisition();
    uint64_t demo_scope_now_ps() const noexcept { return demo_capture_end_ps_.value_or(demo_time_ps_); }
    uint8_t physical_switches() const noexcept;
    void trigger_run_pause();
    bool request_board_restart(bool preserve_slow_run);
    void trigger_arm_or_disarm();
    void reconfigure_armed_trigger();
    bool queue_trigger_reconfigure();
    void toggle_pl_pacing();
    void set_speed_mode(bench::d3d::SpeedMode m);
    bench::d3d::SpeedMode current_speed_mode() const noexcept;
    bool slow_motion_available() const noexcept;
    bool tick_slow_motion(float dt_s);
    void cycle_ar_pin_mode();
    void stamp_input_markers(uint64_t time_ps, uint8_t old_sw, uint8_t new_sw, uint8_t old_btn, uint8_t new_btn);
    std::string input_marker_label(bool is_switch, int bit, bool rising) const;
    void clear_input_markers() noexcept;
    bench::d3d::HighlightTarget active_highlight() const noexcept;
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
    void apply_pin_fault_op(uint32_t net_id, std::optional<ipc::FaultKind> kind);
    void inject_pin_fault(uint32_t net_id, ipc::FaultKind kind) { apply_pin_fault_op(net_id, kind); }
    void clear_pin_fault(uint32_t net_id) { apply_pin_fault_op(net_id, std::nullopt); }
    bool matches_board_highlight(uint32_t ch_net_id) const noexcept;

    bench::d3d::SceneInput build_scene_input() const noexcept;
    void update_debounced_fbo_size(uint32_t target_w, uint32_t target_h) noexcept;
    void update_render_rate(float frame_dt_s, uint64_t now_ns) noexcept;
    const char* format_render_rate(char* buf, std::size_t len) const noexcept;

    // Demo synthesis
    void seed_demo_waveform();
    void trim_demo_history(std::size_t drop_count);
    void append_demo_event_at(uint64_t t_ps, uint32_t net_id, uint64_t bits, uint64_t x_m = 0ULL, uint64_t z_m = 0ULL);
    void emit_demo_pmod_pin_events_at(uint64_t t_ps, std::size_t idx_begin, std::size_t idx_end);
    void emit_demo_spi_raw_sources_at(uint64_t t_ps, bool force);
    void record_demo_baseline();
    void set_analyzer_paused(bool paused);
    void emit_demo_spi_pmod_events();
    void demo_tick_spi_if_crossed(uint64_t prev_step);

    // Project sheet
    void open_project_sheet();
    void toggle_project_sheet();
    void close_project_sheet();
    void open_project(const std::filesystem::path& path);
    void rebuild_project();
    void start_project(const ProjectSource& source, const std::vector<std::string>& extra);
    void show_project_dialog(bool folder);
    bool tick_project();
    void draw_project_sheet(float win_w, float win_h);
    void draw_drop_target(float win_w, float win_h);
    std::string project_button_label() const;
    bool modal_open() const noexcept { return palette_open_ || help_open_ || project_open_; }

    // UI draw entrypoints
    void draw_top_bar(const bench::d3d::Rect& r);
    void draw_viewport(const bench::d3d::Rect& r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame, const ImGuiIO& io, float dt_s);
    void show_toast(std::string message, bool is_error = false, float duration_s = 2.5f);
    void export_viewport_screenshot();
    std::optional<CalloutDetails> describe_hover_callout(const bench::d3d::PickHit& hit) const;
    void draw_hover_leader_callout(const bench::d3d::Rect& vp_r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame,
                                   const bench::d3d::HudRegionAllocator& alloc, const ImVec2& cursor_px, std::optional<bench::d3d::ArRect>* card_bounds_out = nullptr);
    void draw_viewport_overlays(const bench::d3d::Rect& vp_r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame,
                                const bench::d3d::SceneInput& sin, const ImGuiIO& io);
    void draw_ar_pin_layer(const bench::d3d::Rect& vp_r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame,
                           const bench::d3d::SceneInput& sin, const std::vector<bench::d3d::ArRect>& hud);
    void draw_speed_menu_items();
    std::string design_chip_text() const;
    std::string format_pick_badge(const std::optional<bench::d3d::PickHit>& hit) const;
    std::string format_net_bit(uint32_t net_id, uint32_t bit) const;
    void draw_splitter(bool horizontal, const bench::d3d::Rect& r, float current_px, float win_dim, float dpi_scale);

    void draw_bottom_drawer(const bench::d3d::Rect& r, const bench::d3d::SceneInput& sin);
    void draw_right_drawer(const bench::d3d::Rect& r, const bench::d3d::SceneInput& sin);
    void draw_tab_inspector(const bench::d3d::SceneInput& sin);
    void draw_inspector_board_io(const bench::d3d::SceneInput& sin);
    void draw_tab_pmod();
    void draw_tab_decoders();
    void draw_tab_faults_ws();
    void draw_command_palette(float win_w, float win_h);
    void draw_help_overlay(const bench::d3d::Rect& vp_r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame, float win_w, float win_h);
    void draw_hardware_deck(const bench::d3d::Rect& r, const bench::d3d::SceneInput& sin);
    void draw_deck_pmod_rack(const bench::d3d::DeckZoneRects& z, const bench::d3d::Rect& r, const bench::d3d::SceneInput& sin);
    void draw_deck_bay_menu_items(int b);
    void draw_quick_start_strip(const bench::d3d::Rect& safe_r);
    void draw_launch_rim_pulse(const bench::d3d::Rect& vp_r, const bench::d3d::Rect& safe_r, const bench::d3d::SceneFrame& frame);
    void draw_launch_visibility_chip(const bench::d3d::Rect& safe_r);
    float measure_camera_strip(const bench::d3d::Rect& safe_r, float& strip_right_x) const;
    void draw_camera_strip(const bench::d3d::Rect& safe_r, float strip_w);
    bench::d3d::HudRect compute_orientation_puck_rect(const bench::d3d::Rect& safe_r) const noexcept;
    void draw_orientation_puck(const bench::d3d::HudRect& pr, const ImGuiIO& io);

    void draw_vga_monitor(const bench::d3d::WorkbenchRects& rects, float win_w, float win_h);
    void draw_vga_controls_row(float content_w, bool raw_raster);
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

    float text_zoom_{1.0f}, last_dpi_scale_{1.0f};
    bench::d3d::ThemeId active_theme_{bench::d3d::ThemeId::ObsidianStudio};
    bench::d3d::LightingRig active_rig_{bench::d3d::LightingRig::Studio};
    bool theme_dirty_{true};
    float top_bar_min_pt_{0.0f}, min_window_w_units_{0.0f}, min_window_h_units_{0.0f};
    bench::d3d::Rect last_safe_viewport_{};

    std::atomic<bool> cancel_connect_{false};
    std::unique_ptr<bench::d3d::VerifiedControlClient> client_{};
    std::future<std::unique_ptr<bench::d3d::VerifiedControlClient>> connecting_{};
    bench::Controls controls_{};
    ipc::Snapshot snapshot_{};
    bool has_snapshot_{false}, workspace_preloaded_{false}, workspace_preload_failed_{false}, visibility_confirmed_{false};

    using SteadyClock = std::chrono::steady_clock;
    static constexpr auto kVisualStaleTimeout = std::chrono::milliseconds(1500);
    static constexpr auto kVisualAttachWarmupTimeout = std::chrono::milliseconds(500);
    ipc::BoardVisualState visual_state_{};
    bool has_visual_state_{false}, visual_expired_{false}, has_visual_v11_baseline_{false};
    uint64_t last_visual_epoch_{0u}, last_v11_time_ps_{0u}, last_v11_cycles_{0u}, last_v11_leds_{0u};
    std::optional<SteadyClock::time_point> v11_advance_without_visual_since_{}, visual_attach_wait_since_{};
    uint32_t last_oled_frame_seq_{0u};
    bool oled_live_uploaded_{false}, oled_dirty_{true};
    uint64_t retry_connect_ns_{0u}, retry_send_ns_{0u}, next_req_id_{1u};
    double throughput_{0.0};
    ipc::SimPacingMode pacing_mode_{opts_.pacing};
    std::string status_message_{"Disconnected"};
    bool status_is_error_{false};

    uint32_t keyboard_mask_{0u}, mouse_mask_{0u}, panel_mask_{0u};
    std::array<bool, 5> accepted_key_buttons_{};
    std::optional<uint64_t> pending_arm_req_id_{};
    uint64_t pending_arm_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pending_arm_retrying_{false}, pending_arm_deferred_{false}, pending_arm_deferred_from_preload_{false};
    bool trigger_reconfig_rearm_{false}, trigger_reconfig_dirty_{false}, pending_configure_only_{false};
    bool front_retry_from_preload_{false}, pending_probe_mask_sync_{false};
    std::unordered_set<uint64_t> preload_req_ids_{};
    bench::d3d::AnalyzerStatusFence analyzer_status_fence_{};

    // Standalone Demo & Board Power
    bool demo_running_{false}, demo_armed_{false}, demo_freerun_{false};
    uint64_t demo_arm_time_ps_{0u}, demo_time_ps_{0u};
    std::optional<uint64_t> demo_trigger_ps_{}, demo_capture_end_ps_{};
    uint8_t demo_switches_{0u}, off_switches_{0u}, demo_press_count_{0u};
    uint16_t demo_buttons_{0u}, aux_buttons_vis_{0u};
    bool board_power_on_{true}, power_off_was_running_{false}, power_off_was_slow_running_{false};
    bool power_on_pending_resume_{false}, demo_eth_link_{false}, demo_eth_act_{false}, demo_done_led_{false};
    std::optional<uint8_t> power_on_pending_switches_{};
    bench::d3d::BoardBootSequence boot_{};
    std::vector<ipc::EventSlot> demo_events_{};
    std::optional<std::array<uint8_t, 4>> demo_spi_last_levels_{}, demo_spi_last_raw_{};
    static constexpr std::array<uint32_t, 4> kDemoSpiRawNets{22u, 23u, 0u, 21u};

    // Analyzer, Decoders, Faults, Workspace & Incremental Caches
    ipc::AnalyzerStatus analyzer_status_{};
    std::vector<ipc::EventSlot> analyzer_events_{};
    ipc::AnalyzerReadCursor analyzer_read_cursor_{};
    uint64_t analyzer_events_generation_{0u};
    float scope_content_h_pt_{0.0f};
    bool scope_drawer_user_sized_{false}, scope_continuous_{false};
    std::optional<uint64_t> frozen_trigger_ps_{};
    std::optional<std::pair<uint64_t, uint64_t>> pending_view_range_{};
    int selected_net_{16}, selected_kind_{1}, protocol_decoder_{0}, fault_net_{0}, fault_kind_{1};
    uint64_t analyzer_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pause_on_trigger_{false}, analyzer_paused_{false}, fit_waveform_requested_{false};
    uint64_t view_start_ps_{0u}, view_end_ps_{64'000'000ULL}, base_span_ps_{64'000'000ULL};
    std::array<bool, 7> ui_btn_held_{}, ui_btn_latched_{}, panel_hold_req_{};
    ImGuiID latch_consumed_item_{0u};

    struct { EventSliceKey key{}; std::array<std::vector<uint32_t>, 64> by_net{}; } wave_index_{};
    EventSliceKey wave_cache_key_{};
    std::vector<CachedChannelWave> wave_cache_{};
    struct DecodeKey { EventSliceKey evs{}; int protocol{-1}; uint32_t uart_net{0u}; uint64_t uart_baud{0u}; bool operator==(const DecodeKey&) const = default; } decode_key_{};
    std::vector<trace::DecodeAnnotation> decoded_{};
    char workspace_path_buf_[256]{"workspace.json"};
    std::string workspace_status_{};
    bench::WorkspaceConfig workspace_cfg_{};

    // Peripherals & Pmod card sync
    bench::OledCanvasModel oled_{}, pmod_oled_demo_{};
    bench::AclTiltModel acl_{}, pmod_acl_demo_{};
    bench::d3d::PmodCards3dState pmod_cards_{};
    ipc::PmodAclVisualState live_pmod_acl_{};
    ipc::OledVisualFrame live_pmod_oled_{};
    ipc::PmodSsdVisualState live_pmod_ssd_{};
    uint8_t live_pmod_acl_port_{ipc::kPmodPortDetached}, live_pmod_oled_port_{ipc::kPmodPortDetached};
    bool has_live_pmod_acl_{false}, has_live_pmod_oled_{false}, has_live_pmod_ssd_{false}, pmod_oled_tex_dirty_{true};
    uint32_t last_pmod_oled_frame_seq_{0u};
    uint8_t demo_ssd_value_{0x42u};
    float demo_ssd_accum_s_{0.0f};
    bool cli_requested_pmod_cards_{false}, dragging_acl_card_{false}, pmod_cards_section_open_{true};
    uint64_t last_acl_drag_send_ns_{0u};
    bench::d3d::PmodCardCommandTracker pmod_card_tracker_{};
    struct {
        bool acl_oled_pending{false}, acl_oled_from_preload{false}, ssd_pending{false}, ssd_from_preload{false};
        bool ssd_pre_detach{false}, ssd_pre_detach_from_preload{false}, ssd_detach_intent{false}, ssd_detach_history{false};
        uint64_t ssd_detach_rev{0u}, acl_oled_detach_rev{0u};
        bool acl_oled_detach_intent{false}, acl_oled_detach_history{false}, shock_pending{false};
        int shock_port{-1}; uint16_t shock_mg{4000u}, shock_dur_ms{40u};
    } pmod_sync_{};

    // UI chrome, onboarding & framing
    int active_preset_{1}, tier_choice_{0}, active_right_tab_{0}, deck_bay_popup_{-1}, palette_sel_{0};
    bool show_telemetry_{false}, help_open_{false}, quit_requested_{false}, palette_open_{false}, palette_focus_input_{false};
    float last_deck_h_{0.0f}, launch_pulse_t_{0.0f}, hint_alpha_{1.0f}, hover_card_dwell_s_{0.0f};
    std::array<bool, 3> quick_start_done_{};
    bool quick_start_dismissed_{true}, onboarding_loaded_{false}, hint_orbited_{false}, hint_part_clicked_{false};
    bool alt_xray_armed_{false}, puck_dragged_{false}, hover_card_pending_{false}, has_last_seen_leds_{false};
    uint64_t alt_down_ns_{0u}, alt_chord_ns_{0u};
    std::optional<bench::d3d::PickHit> hover_card_hit_{};
    uint8_t last_seen_leds_{0u};
    float vga_last_screen_w_{0.0f}, vga_last_screen_h_{0.0f};
    bool fit_requested_{false}, fit_instant_{false}, auto_frame_{false}, first_frame_framed_{false};
    float last_layout_win_w_{0.0f}, last_layout_win_h_{0.0f};
    bench::d3d::Rect last_framed_safe_vp_{};
    int last_framed_oled_port_{-1}, last_framed_acl_port_{-1}, last_framed_ssd_port_{-1};
    uint32_t viewport_interactions_{0u};

    // Project sheet
    struct DialogInbox { std::mutex mutex{}; std::vector<std::string> paths{}; std::string error{}; bool done{false}; };
    ProjectLauncher launcher_{};
    ProjectProblem project_problem_{};
    std::shared_ptr<DialogInbox> dialog_inbox_{std::make_shared<DialogInbox>()};
    SDL_Window* window_{nullptr};
    std::array<char, 2048> project_input_{};
    std::filesystem::path last_project_try_{};
    float project_card_h_{0.0f};
    bool project_open_{false}, project_focus_input_{false}, drop_hover_{false};
    char palette_query_[128]{};
    std::string toast_msg_{};
    bool toast_is_error_{false}, external_dirty_{true}, hover_card_visible_{false}, last_scene_wants_redraw_{true};
    float toast_remaining_s_{0.0f};
    ImDrawList* hud_dl_{nullptr};

    // Render-on-demand & debounced FBO
    float render_fps_ema_{0.0f};
    bool render_continuous_{false}, render_rate_shows_fps_{false}, prev_frame_requested_redraw_{false};
    uint64_t last_render_ns_{0u}, pending_fbo_since_ns_{0u}, last_fbo_apply_ns_{0u};
    uint32_t fbo_w_{0u}, fbo_h_{0u}, pending_fbo_w_{0u}, pending_fbo_h_{0u};

    // Viewport mouse interaction, probes, AR pin cache & slow motion
    std::optional<bench::d3d::PickHit> pressed_hit_{}, rmb_press_hit_{};
    std::optional<unsigned> held_3d_button_{};
    bool left_dragging_{false}, orbit_drag_active_{false}, pressed_interactive_part_{false};
    bool rmb_tracking_{false}, rmb_dragged_{false}, show_pin_overlays_{true};
    ImVec2 rmb_press_pos_{0.0f, 0.0f};
    std::optional<uint32_t> context_menu_pin_net_{}, hovered_analyzer_net_{}, scroll_to_probed_net_{};
    std::array<uint8_t, 32> demo_pmod_faults_{};
    std::vector<uint32_t> probed_pmod_nets_{};

    RtlBindings rtl_bindings_{};
    uint64_t rtl_bindings_rev_{1u};
    ArPinMode ar_pin_mode_{ArPinMode::Off};
    struct {
        ArPinMode mode{ArPinMode::Off}; uint64_t bindings_rev{0u}, layout_hash{0u};
        std::vector<bench::d3d::ArBusRun> runs{};
        std::vector<bench::d3d::ArMarginPlacement> placed{};
    } ar_cache_{};

    bench::d3d::HighlightTarget deck_hover_{}, ar_hover_{}, deck_hover_next_{}, ar_hover_next_{}, click_pulse_{};
    float click_pulse_t_{0.0f}, slow_pulse_t_{0.0f}, heartbeat_phase_{0.0f};
    bench::d3d::SlowMotionClock slow_clock_{};
    bool slow_running_{false}, slow_resume_after_restart_{false}, user_restart_in_flight_{false};
    bool restart_had_snapshot_{false}, prev_pause_triggered_{false};
    uint64_t restart_origin_generation_{0ULL};
    std::deque<bench::d3d::InputMarker> input_markers_{};
    std::optional<uint8_t> committed_switches_{}, committed_buttons_{};

    struct {
        bool open{false}, integer_scale{false}, linear{false}, aspect_4x3{true}, has_frame{false}, tex_dirty{false};
        uint64_t last_epoch{0u}, last_frame_ns{0u}, demo_frame_seq{0u};
        ipc::VgaFrameInfo info{};
        uint32_t signal{static_cast<uint32_t>(ipc::VgaSignal::NoSignal)};
        uint32_t source{static_cast<uint32_t>(ipc::VgaSource::Unbound)};
        std::vector<uint16_t> rgb444{};
        std::vector<uint8_t> rgba{};
        double fps_ema{0.0};
    } vga_{};
};

} // namespace vzlab::bench3d_app

#include "app.hpp"
#include "artifacts.hpp"

#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/board_model.hpp"
#include "bench/3d/display_metrics.hpp"
#include "bench/3d/png_writer.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/3d/vga_test_pattern.hpp"

#include "imgui.h"
#include "imgui_internal.h"
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
#include "imgui_freetype.h"
#endif

#include <algorithm>
#include <bitset>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <system_error>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

static_assert(keycode::kReturn == static_cast<int>(SDLK_RETURN) && keycode::kSpace == static_cast<int>(SDLK_SPACE));
static_assert(keycode::kSlash == static_cast<int>(SDLK_SLASH) && keycode::kHome == static_cast<int>(SDLK_HOME));
static_assert(keycode::k1 == static_cast<int>(SDLK_1) && keycode::k8 == static_cast<int>(SDLK_8));
static_assert(keycode::kA == static_cast<int>(SDLK_A) && keycode::kF == static_cast<int>(SDLK_F));
static_assert(keycode::kI == static_cast<int>(SDLK_I) && keycode::kK == static_cast<int>(SDLK_K));
static_assert(keycode::kO == static_cast<int>(SDLK_O) && keycode::kR == static_cast<int>(SDLK_R));
static_assert(keycode::kS == static_cast<int>(SDLK_S) && keycode::kP == static_cast<int>(SDLK_P));
static_assert(keycode::kEquals == static_cast<int>(SDLK_EQUALS) && keycode::kMinus == static_cast<int>(SDLK_MINUS));
static_assert(keycode::kKpPlus == static_cast<int>(SDLK_KP_PLUS) && keycode::kKpMinus == static_cast<int>(SDLK_KP_MINUS));
static_assert(keycode::kF1 == static_cast<int>(SDLK_F1) && keycode::kF2 == static_cast<int>(SDLK_F2));
static_assert(keycode::kF3 == static_cast<int>(SDLK_F3) && keycode::kF9 == static_cast<int>(SDLK_F9));
static_assert(keycode::kUp == static_cast<int>(SDLK_UP) && keycode::kDown == static_cast<int>(SDLK_DOWN));
static_assert(keycode::kLeft == static_cast<int>(SDLK_LEFT) && keycode::kRight == static_cast<int>(SDLK_RIGHT));

// ---- Fonts ----
StudioFonts load_studio_fonts(float ui_scale, bool builtin_font) {
    ImGuiIO& io = ImGui::GetIO();
    const float base_px = std::round(13.0f * std::clamp(ui_scale, 0.75f, 3.0f));
    if (!builtin_font) {
        const char* backend = "stb_truetype";
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
        const char* env = std::getenv("VZLAB_BENCH3D_FONT_HINTING");
        const std::string_view mode = env ? std::string_view{env} : std::string_view{};
        io.Fonts->SetFontLoader(ImGuiFreeType::GetFontLoader());
        if (mode == "light") { io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting; backend = "freetype-light"; }
        else if (mode == "none") { io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_NoHinting; backend = "freetype-nohint"; }
        else { io.Fonts->FontLoaderFlags = 0u; backend = "freetype"; }
#endif
        std::vector<std::filesystem::path> dirs;
        std::error_code ec;
        if (const auto exe = std::filesystem::read_symlink("/proc/self/exe", ec); !ec && exe.has_parent_path()) dirs.push_back(exe.parent_path() / "assets" / "fonts");
#ifdef VZLAB_BENCH3D_SOURCE_FONTS_DIR
        dirs.emplace_back(VZLAB_BENCH3D_SOURCE_FONTS_DIR);
#endif
        auto load_one = [&](const std::string& p) -> ImFont* {
            std::error_code fec;
            if (!std::filesystem::is_regular_file(p, fec) || !std::ifstream(p, std::ios::binary).good()) return nullptr;
            ImFontConfig cfg{}; cfg.PixelSnapH = true; cfg.Flags |= ImFontFlags_NoLoadError;
#ifndef VZLAB_BENCH3D_HAS_FREETYPE
            cfg.OversampleH = 2; cfg.OversampleV = 1; cfg.RasterizerMultiply = 1.08f;
#endif
            return io.Fonts->AddFontFromFileTTF(p.c_str(), base_px, &cfg);
        };
        auto find_font = [&](std::string_view bundled, std::initializer_list<const char*> sys) -> ImFont* {
            for (const auto& d : dirs) if (ImFont* f = load_one((d / bundled).string())) return f;
            for (const char* p : sys) if (ImFont* f = load_one(std::string("/usr/share/fonts/") + p)) return f;
            return nullptr;
        };
        StudioFonts out{};
        out.sans = find_font("Inter-Regular.ttf", {"rsms-inter-fonts/Inter-Regular.ttf", "truetype/inter/Inter-Regular.ttf", "inter/Inter-Regular.ttf",
            "open-sans/OpenSans-Regular.ttf", "liberation-sans-fonts/LiberationSans-Regular.ttf", "truetype/liberation/LiberationSans-Regular.ttf", "truetype/dejavu/DejaVuSans.ttf"});
        out.semibold = find_font("Inter-SemiBold.ttf", {"rsms-inter-fonts/Inter-SemiBold.ttf", "truetype/inter/Inter-SemiBold.ttf", "inter/Inter-SemiBold.ttf",
            "open-sans/OpenSans-Semibold.ttf", "open-sans/OpenSans-Bold.ttf", "liberation-sans-fonts/LiberationSans-Bold.ttf", "truetype/liberation/LiberationSans-Bold.ttf", "truetype/dejavu/DejaVuSans-Bold.ttf"});
        out.mono = find_font("AdwaitaMono-Regular.ttf", {"jetbrains-mono-fonts/JetBrainsMono-Regular.ttf", "truetype/jetbrains-mono/JetBrainsMono-Regular.ttf",
            "jetbrains-mono/JetBrainsMono-Regular.ttf", "adwaita-mono-fonts/AdwaitaMono-Regular.ttf", "liberation-mono-fonts/LiberationMono-Regular.ttf",
            "truetype/liberation/LiberationMono-Regular.ttf", "truetype/dejavu/DejaVuSansMono.ttf"});
        out.mono_bold = find_font("AdwaitaMono-Bold.ttf", {"jetbrains-mono-fonts/JetBrainsMono-Bold.ttf", "truetype/jetbrains-mono/JetBrainsMono-Bold.ttf",
            "jetbrains-mono/JetBrainsMono-Bold.ttf", "adwaita-mono-fonts/AdwaitaMono-Bold.ttf", "liberation-mono-fonts/LiberationMono-Bold.ttf",
            "truetype/liberation/LiberationMono-Bold.ttf", "truetype/dejavu/DejaVuSansMono-Bold.ttf"});
        if (out.sans) {
            if (!out.semibold) out.semibold = out.sans;
            if (!out.mono) out.mono = out.sans;
            if (!out.mono_bold) out.mono_bold = out.mono;
            out.backend = backend;
            return out;
        }
    }
    ImFontConfig cfg{}; cfg.SizePixels = base_px; cfg.OversampleH = 2; cfg.OversampleV = 1; cfg.PixelSnapH = true;
    ImFont* def = io.Fonts->AddFontDefault(&cfg);
    return {def, def, def, def, "builtin"};
}

// ---- Shared formatting & fuzzy matching ----
std::optional<int> fuzzy_match_score(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) return 0;
    int score = 0; std::size_t qi = 0u, last = std::string_view::npos;
    for (std::size_t i = 0u; i < hay.size() && qi < needle.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(hay[i])) != std::tolower(static_cast<unsigned char>(needle[qi]))) continue;
        int pts = 10 + (i == 0u ? 22 : (std::strchr(" :/-(_", hay[i - 1u]) ? 16 : 0));
        if (last != std::string_view::npos) pts += (i == last + 1u) ? 14 : -static_cast<int>(std::min<std::size_t>(i - last - 1u, 6u));
        score += pts; last = i; ++qi;
    }
    return qi < needle.size() ? std::nullopt : std::make_optional(score - static_cast<int>(hay.size() / 4u));
}

namespace {
struct TimeUnit { uint64_t thr; double scale; const char* name; const char* clk_fmt; };
constexpr std::array<TimeUnit, 4> kTimeUnits{{
    {1'000'000'000'000ULL, 1e-12, "s", "%.3f s"}, {1'000'000'000ULL, 1e-9, "ms", "%.3f ms"},
    {1'000'000ULL, 1e-6, "\xC2\xB5s", "%.3f \xC2\xB5s"}, {1'000ULL, 1e-3, "ns", "%.1f ns"},
}};
} // namespace

std::string format_time_ps(uint64_t ps) {
    if (!ps) return "0 \xC2\xB5s";
    char buf[40];
    for (const auto& u : kTimeUnits) if (ps >= u.thr) {
        const double v = static_cast<double>(ps) * u.scale, r = std::round(v);
        if (std::abs(v - r) < 1e-4) std::snprintf(buf, sizeof(buf), "%.0f %s", r, u.name);
        else if (std::abs(v * 10.0 - std::round(v * 10.0)) < 1e-3 || v >= 100.0) std::snprintf(buf, sizeof(buf), "%.1f %s", v, u.name);
        else std::snprintf(buf, sizeof(buf), "%.2f %s", v, u.name);
        return buf;
    }
    std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    return buf;
}

std::string format_clock_ps(uint64_t ps) {
    if (!ps) return "0.000 \xC2\xB5s";
    char buf[40];
    for (const auto& u : kTimeUnits) if (ps >= u.thr) { std::snprintf(buf, sizeof(buf), u.clk_fmt, static_cast<double>(ps) * u.scale); return buf; }
    std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    return buf;
}

uint64_t compute_nice_tick_step(uint64_t span_ps, float wave_w, float target_px_per_tick) noexcept {
    if (!span_ps || wave_w <= 1.0f) return 1000ULL;
    const double raw = static_cast<double>(span_ps) / std::max(2.0, static_cast<double>(wave_w / std::max(40.0f, target_px_per_tick)));
    if (raw <= 1.0) return 1ULL;
    const double exp10 = std::pow(10.0, std::floor(std::log10(raw))), f = raw / exp10;
    const double step = ((f <= 1.5) ? 1.0 : (f <= 3.5) ? 2.0 : (f <= 7.5) ? 5.0 : 10.0) * exp10;
    if (!std::isfinite(step) || step <= 1.0) return 1ULL;
    if (step >= static_cast<double>(std::numeric_limits<int64_t>::max() / 2LL)) return std::max<uint64_t>(1ULL, span_ps / 4ULL);
    return std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::llround(step)));
}

bool is_actionable_hover(const std::optional<PickHit>& hit) noexcept {
    if (!hit) return false;
    if (hit->kind == PickHit::Kind::PmodPin || hit->kind == PickHit::Kind::PmodCard) return true;
    const PartSpec* p = find_part_by_id(hit->id);
    return p && (p->id == kPartIdPowerSwitch || (p->kind == PartKind::SlideSwitch && p->interactive) ||
                 p->kind == PartKind::TactButton || p->kind == PartKind::OledModule || p->kind == PartKind::VgaPort);
}

const char* format_led_status(char* buf, std::size_t len, bool pwr, bool is_x, bool is_z, bool has_vis, float duty, bool on) noexcept {
    if (!pwr) std::snprintf(buf, len, "board off");
    else if (is_x) std::snprintf(buf, len, "X");
    else if (is_z) std::snprintf(buf, len, "Z");
    else if (has_vis) { const int p = static_cast<int>(std::lround(duty * 100.0f)); if (p <= 0) std::snprintf(buf, len, "OFF"); else std::snprintf(buf, len, "%d%%", p); }
    else std::snprintf(buf, len, "%s", on ? "ON" : "OFF");
    return buf;
}

namespace {

bool is_viewport_window(const ImGuiWindow* w) noexcept { return w && std::strcmp(w->Name, "##Viewport3D") == 0; }
bool ui_item_owns_nav_keys() noexcept {
    const ImGuiContext* g = ImGui::GetCurrentContext();
    if (!g) return false;
    return (g->ActiveId != 0 && !is_viewport_window(g->ActiveIdWindow)) || (g->NavId != 0 && g->NavCursorVisible && !is_viewport_window(g->NavWindow));
}
bool is_whole_board_preset(int p) noexcept { return p == static_cast<int>(CameraPreset::IsometricDesk) || p == static_cast<int>(CameraPreset::TopDown); }

struct FrameMetrics {
    std::size_t pixel_count{0u}, unique_quantized{0u};
    double mean_luma{0.0}, luma_stddev{0.0};
    uint64_t emerald_px{0u}, dark_desk_px{0u}, bright_led_px{0u};
};

// Bug #10 fix: stack std::bitset<4096> replaces std::set<uint32_t> (~100x faster, zero heap allocs).
FrameMetrics analyze_rgba_frame(const std::vector<uint8_t>& rgba, uint32_t w, uint32_t h, bool board_classes) noexcept {
    FrameMetrics m{}; m.pixel_count = static_cast<std::size_t>(w) * h;
    std::bitset<4096> pal{};
    double sum = 0.0, sum2 = 0.0;
    for (std::size_t i = 0; i < m.pixel_count; ++i) {
        const uint8_t r = rgba[i * 4u], g = rgba[i * 4u + 1u], b = rgba[i * 4u + 2u];
        const double l = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        sum += l; sum2 += l * l;
        pal.set(((static_cast<std::size_t>(r >> 4u)) << 8u) | ((static_cast<std::size_t>(g >> 4u)) << 4u) | (b >> 4u));
        if (board_classes) {
            if (g > static_cast<uint16_t>(r) + 18u && g > b && g > 40u) ++m.emerald_px;
            if (r < 60u && g < 65u && b < 75u) ++m.dark_desk_px;
            if ((g >= 180u && r < 220u) || (r >= 190u && g >= 150u) || (b >= 190u && g >= 130u)) ++m.bright_led_px;
        }
    }
    if (m.pixel_count) {
        m.mean_luma = sum / static_cast<double>(m.pixel_count);
        m.luma_stddev = std::sqrt(std::max(0.0, sum2 / static_cast<double>(m.pixel_count) - m.mean_luma * m.mean_luma));
    }
    m.unique_quantized = pal.count();
    return m;
}

void write_gl_json_common(std::ostringstream& j, const GlRenderer& r, const GlRendererStats& st) {
    j << ",\n  \"tier\": \"" << (st.tier == QualityTier::Gpu ? "gpu" : "software")
      << "\",\n  \"gl_renderer\": \"" << json_escape(r.gl_renderer_name())
      << "\",\n  \"msaa_samples\": " << st.msaa_samples << ",\n  \"msaa_fallback\": " << (st.msaa_fallback ? "true" : "false")
      << ",\n  \"id_mrt_active\": " << (st.id_mrt_active ? "true" : "false")
      << ",\n  \"shadow_map_res\": " << st.shadow_map_res << ",\n  \"shadow_renders\": " << st.shadow_renders
      << ",\n  \"max_anisotropy\": " << st.max_anisotropy << ",\n  \"triangles\": " << st.triangles
      << ",\n  \"pcb_tex_res\": " << st.pcb_tex_res << ",\n  \"pcb_baked\": " << (st.pcb_baked ? "true" : "false");
}

} // namespace

Bench3dApp::EventSliceKey Bench3dApp::make_event_key(const std::vector<EventSlot>& evs) noexcept {
    return evs.empty() ? EventSliceKey{&evs, 0u, 0u, 0u, 0u}
                       : EventSliceKey{&evs, evs.size(), evs.front().sequence, evs.back().sequence, evs.back().time_ps};
}

std::pair<bool, unsigned> Bench3dApp::pmod_oled_state() const noexcept {
    if (opts_.demo_mode) return {pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on, pmod_oled_demo_.contrast};
    return {has_live_pmod_oled_ && live_pmod_oled_.display_on, has_live_pmod_oled_ ? live_pmod_oled_.contrast : 0u};
}

std::pair<uint8_t, uint8_t> Bench3dApp::pmod_ssd_masks(bool live_match) const noexcept {
    if (opts_.demo_mode) return {ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu), ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu)};
    return live_match ? std::pair{live_pmod_ssd_.digit_seg_mask[0], live_pmod_ssd_.digit_seg_mask[1]} : std::pair<uint8_t, uint8_t>{0u, 0u};
}

uint8_t Bench3dApp::pmod_pin_active_fault(uint32_t nid, bool pv_ok, const PmodPinVisual& pv) const noexcept {
    if (pv_ok) return pv.fault;
    if (live() && nid < analyzer_max_nets && (analyzer_status_.active_fault_mask & (1ULL << nid)))
        return pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[nid]));
    return PmodPinFault::kNone;
}

void Bench3dApp::save_timestamped_png(const char* prefix, uint32_t w, uint32_t h, const uint8_t* rgba, const char* label) {
    const auto dir = ensure_private_screenshot_dir();
    if (!dir) { show_toast(std::string(label) + " export failed (private cache directory unavailable)", true); return; }
    const std::time_t nt = std::time(nullptr); std::tm tm{}; localtime_r(&nt, &tm);
    char stamp[32]; std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
    std::filesystem::path saved; std::string err;
    if (write_png_rgba_unique(*dir, std::string(prefix) + stamp, w, h, rgba, saved, err, false, 100)) show_toast("Saved " + saved.filename().string());
    else show_toast(std::string("Failed to save ") + label + ": " + err, true);
}

Bench3dApp::Bench3dApp(Options opts)
    : opts_(std::move(opts)), renderer_(opts_.force_software), active_theme_(opts_.initial_theme), active_rig_(opts_.initial_rig) {
    if (opts_.smoke_out.empty() && opts_.window_out.empty() && opts_.screenshot_out.empty() && !opts_.socket_explicit && !opts_.demo_mode) {
        std::string reason;
        if (!verify_trusted_socket_path(opts_.socket_path, reason)) opts_.demo_mode = true;
    }
    load_studio_settings();
    scene_.camera().apply_preset(opts_.initial_preset, true);
    scene_.camera().ortho_mode = opts_.initial_ortho;
    active_preset_ = static_cast<int>(opts_.initial_preset);

    oled_.load_demo_pattern(); pmod_oled_demo_.load_demo_pattern();
    vga_.rgb444.assign(kVgaMaxPixels, 0u); vga_.rgba.assign(std::size_t{kVgaMaxPixels} * 4u, 0u);
    {
        const WorkspaceMode ws = (opts_.vga_monitor && !opts_.workspace_explicit) ? WorkspaceMode::Video : opts_.initial_workspace;
        if (opts_.vga_monitor && ws != WorkspaceMode::Video) layout_.vga_popped_out = true;
        set_workspace_mode(ws);
        if (opts_.vga_monitor) vga_.open = true;
    }
    pmod_cards_.oled_port = opts_.initial_pmod_oled_port; pmod_cards_.acl_port = opts_.initial_pmod_acl_port;
    pmod_cards_.ssd_port = opts_.initial_pmod_ssd_port; pmod_cards_.ssd_dual_port = opts_.initial_pmod_ssd_dual_port;
    pmod_cards_.acl_pitch_deg = std::clamp(opts_.initial_acl_pitch_deg, -85.0f, 85.0f);
    pmod_cards_.acl_roll_deg = std::clamp(opts_.initial_acl_roll_deg, -85.0f, 85.0f);
    sync_demo_acl_from_state(); pmod_card_tracker_.reset();
    cli_requested_pmod_cards_ = pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0 || pmod_cards_.ssd_port >= 0;
    const auto plan = plan_pmod_card_reconnect_sync(current_tracked_pmod_state(), pmod_sync_.ssd_detach_intent, pmod_sync_.acl_oled_detach_intent);
    pmod_sync_.acl_oled_pending = plan.pending_acl_oled; pmod_sync_.ssd_pending = plan.pending_ssd; pmod_sync_.ssd_pre_detach = plan.pending_ssd_pre_detach;
    pmod_oled_tex_dirty_ = true;

    if (!opts_.smoke_out.empty() || !opts_.window_out.empty() || !opts_.screenshot_out.empty()) {
        demo_switches_ = 0xA5u; demo_eth_link_ = demo_eth_act_ = demo_done_led_ = true; oled_.step_phosphor(0.05f);
    } else if (opts_.demo_mode) {
        demo_switches_ = 0x05u; demo_eth_link_ = demo_done_led_ = true; oled_.step_phosphor(0.05f);
    }
    if (!opts_.rtl_bindings_path.empty()) {
        std::string err;
        if (load_rtl_bindings(opts_.rtl_bindings_path, rtl_bindings_, err)) {
            ++rtl_bindings_rev_;
            if (rtl_bindings_.skipped_rows()) std::fprintf(stderr, "vzlab-bench-3d: --rtl-bindings: skipped %zu malformed row(s)\n", rtl_bindings_.skipped_rows());
            if (!rtl_bindings_.dead_clock().empty())
                show_toast("The clock \"" + rtl_bindings_.dead_clock() + "\" has no board pin, so the design stands still. Add an .xdc file.", true, 15.0f);
        } else {
            std::fprintf(stderr, "vzlab-bench-3d: --rtl-bindings %s: %s\n", opts_.rtl_bindings_path.string().c_str(), err.c_str());
            show_toast("Pin labels unavailable: " + err, true, 4.0f);
        }
    }
    ar_pin_mode_ = rtl_bindings_.empty() ? ArPinMode::Off : ArPinMode::Bound;
    seed_demo_waveform();
    for (uint32_t nid : opts_.initial_probe_nets) toggle_probe_net(nid, true, true);
    if (opts_.hover_part_id) if (const PartSpec* p = find_part_by_id(*opts_.hover_part_id)) scene_.set_hovered(PickHit{PickHit::Kind::Part, p->id, 0.0f, p->center_mm});
    fit_requested_ = auto_frame_ = is_whole_board_preset(active_preset_); fit_instant_ = true;
    if (onboarding_interactive()) { load_onboarding_state(); launch_pulse_t_ = 1.2f; } else { quick_start_dismissed_ = true; launch_pulse_t_ = 0.0f; }
    open_requested_panel();
}

// Bug #2 fix: signal cancel_connect_ so an in-flight VerifiedControlClient aborts immediately on shutdown.
Bench3dApp::~Bench3dApp() {
    cancel_connect_.store(true, std::memory_order_relaxed);
    if (connecting_.valid()) { try { if (auto c = connecting_.get()) c->close(); } catch (...) {} }
    if (client_) client_->close();
}

void Bench3dApp::load_studio_settings() {
    if (onboarding_interactive()) {
        if (const auto txt = read_private_state_file(studio_settings_path())) settings_ = parse_studio_settings(*txt);
        if (!opts_.project_path.empty()) save_studio_settings(opts_.project_path.string());
        if (!opts_.theme_explicit) active_theme_ = settings_.theme;
        if (!opts_.rig_explicit) active_rig_ = settings_.rig;
    }
    text_zoom_ = opts_.text_zoom > 0.0f ? opts_.text_zoom : settings_.text_zoom;
}

void Bench3dApp::save_studio_settings(std::string_view opened_project) {
    if (!onboarding_interactive()) return;
    const auto path = studio_settings_path();
    if (path.empty()) return;
    if (const auto txt = read_private_state_file(path)) settings_.recent_projects = parse_studio_settings(*txt).recent_projects;
    settings_.note_project(opened_project);
    (void)write_private_state_file(path, serialize_studio_settings(settings_));
}

void Bench3dApp::set_text_zoom(float zoom) {
    const float next = std::clamp(zoom, kMinUserZoom, kMaxUserZoom);
    if (std::abs(next - text_zoom_) > 1e-3f) { text_zoom_ = settings_.text_zoom = next; save_studio_settings(); }
    show_toast("Text size " + std::to_string(static_cast<int>(std::lround(text_zoom_ * 100.0f))) + "%");
    external_dirty_ = true;
}

void Bench3dApp::open_requested_panel() {
    static constexpr std::array<std::string_view, 4> kTabs{"board", "pmod", "protocols", "faults"};
    if (const auto it = std::find(kTabs.begin(), kTabs.end(), std::string_view(opts_.open_panel)); it != kTabs.end()) {
        layout_.right_open = true; active_right_tab_ = static_cast<int>(it - kTabs.begin());
    } else if (opts_.open_panel == "palette") open_command_palette();
    else if (opts_.open_panel == "help") toggle_help_overlay();
    else if (opts_.open_panel == "project") open_project_sheet();
    if (!opts_.open_project.empty()) open_project(opts_.open_project);
}

bool Bench3dApp::onboarding_interactive() const noexcept {
    return !opts_.deterministic && !opts_.display_probe && opts_.screenshot_out.empty() && opts_.window_out.empty() && opts_.smoke_out.empty();
}

void Bench3dApp::load_onboarding_state() {
    onboarding_loaded_ = true; quick_start_dismissed_ = false; quick_start_done_.fill(false);
    if (!onboarding_interactive()) { quick_start_dismissed_ = true; return; }
    if (const auto path = onboarding_state_path(); !path.empty()) {
        if (const auto txt = read_private_state_file(path)) {
            const auto st = parse_onboarding_state(*txt);
            quick_start_dismissed_ = st.quick_start_dismissed; quick_start_done_ = st.quick_start_done;
            hint_orbited_ = st.orbited; hint_part_clicked_ = st.part_clicked;
            hint_alpha_ = st.viewport_hint_dismissed() ? 0.0f : 1.0f;
        }
    }
}

void Bench3dApp::save_onboarding_state() {
    if (!onboarding_interactive() || !onboarding_loaded_) return;
    if (const auto path = onboarding_state_path(); !path.empty())
        (void)write_private_state_file(path, serialize_onboarding_state({quick_start_dismissed_, quick_start_done_, hint_orbited_, hint_part_clicked_}));
}

void Bench3dApp::note_hint_orbit() { if (!hint_orbited_) { hint_orbited_ = external_dirty_ = true; save_onboarding_state(); } }
void Bench3dApp::note_hint_part_click() { if (!hint_part_clicked_) { hint_part_clicked_ = external_dirty_ = true; save_onboarding_state(); } }
void Bench3dApp::note_onboarding_step(int step) {
    if (quick_start_dismissed_ || step < 0 || step >= 3) return;
    if (bool& d = quick_start_done_[static_cast<std::size_t>(step)]; !d) { d = external_dirty_ = true; save_onboarding_state(); }
}

bool Bench3dApp::shortcut_xray_active() const noexcept {
    if (!alt_xray_armed_) return false;
    if (opts_.deterministic) return true;
    const uint64_t now = monotonic_ns(), since = std::max(alt_down_ns_, alt_chord_ns_);
    return now >= since && (now - since) >= 400'000'000ULL;
}

void Bench3dApp::set_workspace_mode(WorkspaceMode m) noexcept {
    const WorkspaceMode prev = layout_.mode;
    layout_.mode = m; layout_.bottom_open = (m == WorkspaceMode::Scope); layout_.deck_open = (m != WorkspaceMode::Scope);
    if (m == WorkspaceMode::Video) { layout_.vga_popped_out = false; vga_.open = true; }
    else if (!layout_.vga_popped_out) vga_.open = false;
    if (prev != m) external_dirty_ = true;
    if (auto_frame_ || is_whole_board_preset(active_preset_)) request_board_fit(false);
}

void Bench3dApp::sync_workspace_mode_from_layout() noexcept {
    if (layout_.mode == WorkspaceMode::Video && !vga_.open) { layout_.mode = layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench; layout_.vga_popped_out = false; external_dirty_ = true; }
    else if (layout_.mode == WorkspaceMode::Bench && layout_.bottom_open) { layout_.mode = WorkspaceMode::Scope; external_dirty_ = true; }
    else if (layout_.mode == WorkspaceMode::Scope && !layout_.bottom_open) { layout_.mode = WorkspaceMode::Bench; external_dirty_ = true; }
}

void Bench3dApp::fit_board_to_view() noexcept {
    if (is_whole_board_preset(active_preset_)) request_board_fit(false);
    else select_preset(static_cast<int>(CameraPreset::IsometricDesk));
}

void Bench3dApp::request_board_fit(bool instant) noexcept {
    fit_requested_ = true; fit_instant_ = fit_instant_ || instant || opts_.deterministic; external_dirty_ = true;
}

void Bench3dApp::apply_pending_board_fit(const WorkbenchRects& rects, float win_w, float win_h) noexcept {
    const bool win_ch = std::abs(win_w - last_layout_win_w_) > 0.5f || std::abs(win_h - last_layout_win_h_) > 0.5f;
    const bool safe_ch = !same_rect(rects.safe_viewport, last_framed_safe_vp_);
    const bool cards_ch = pmod_cards_.oled_port != last_framed_oled_port_ || pmod_cards_.acl_port != last_framed_acl_port_ || pmod_cards_.ssd_port != last_framed_ssd_port_;
    last_layout_win_w_ = win_w; last_layout_win_h_ = win_h;
    bool do_fit = fit_requested_, instant = fit_instant_ || !first_frame_framed_ || opts_.deterministic;
    if (!do_fit && auto_frame_ && (safe_ch || cards_ch)) { do_fit = true; instant = instant || win_ch; }
    if (!do_fit) { last_framed_safe_vp_ = rects.safe_viewport; return; }
    if (rects.safe_viewport.w < 64.0f || rects.safe_viewport.h < 64.0f) return;

    PmodCardsRenderState cards{};
    cards.oled_port = pmod_cards_.oled_port; cards.acl_port = pmod_cards_.acl_port;
    cards.acl_pitch_deg = pmod_cards_.acl_pitch_deg; cards.acl_roll_deg = pmod_cards_.acl_roll_deg;
    cards.ssd_port = pmod_cards_.ssd_port; cards.ssd_dual_port = pmod_cards_.ssd_dual_port;
    FramingInsets ins{}; ins.bottom = std::max(0.0f, ui_ctx_.px(60.0f) - 0.06f * rects.safe_viewport.h);
    if (scene_.frame_board_to_viewport(rects.safe_viewport, rects.viewport, cards, instant, ins)) first_frame_framed_ = auto_frame_ = external_dirty_ = true;
    fit_requested_ = fit_instant_ = false; last_framed_safe_vp_ = rects.safe_viewport;
    last_framed_oled_port_ = pmod_cards_.oled_port; last_framed_acl_port_ = pmod_cards_.acl_port; last_framed_ssd_port_ = pmod_cards_.ssd_port;
}

void Bench3dApp::note_viewport_interaction() noexcept { if (viewport_interactions_ < 1000u) ++viewport_interactions_; }
void Bench3dApp::open_vga_monitor() noexcept { if (!vga_.open) { if (layout_.vga_popped_out) vga_.open = external_dirty_ = true; else set_workspace_mode(WorkspaceMode::Video); } }
void Bench3dApp::close_vga_monitor() noexcept { vga_.open = layout_.vga_popped_out = false; if (layout_.mode == WorkspaceMode::Video) layout_.mode = layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench; external_dirty_ = true; }
void Bench3dApp::toggle_vga_monitor() noexcept { if (vga_.open) close_vga_monitor(); else open_vga_monitor(); }
void Bench3dApp::toggle_help_overlay() noexcept { help_open_ = !help_open_; if (help_open_) { palette_open_ = false; close_project_sheet(); } external_dirty_ = true; }
void Bench3dApp::open_command_palette() noexcept { palette_open_ = palette_focus_input_ = true; palette_query_[0] = '\0'; palette_sel_ = 0; help_open_ = false; close_project_sheet(); external_dirty_ = true; }
bool Bench3dApp::pacing_available() const noexcept { return !opts_.demo_mode && live() && has_snapshot_ && snapshot_.mode == 0u; }

const std::array<PaletteCmdEntry, 40>& Bench3dApp::palette_commands() noexcept {
    static const std::array<PaletteCmdEntry, 40> kCmds{{
        {"Project",        "Open a project",                         shortcut_keycap(ShortcutAction::OpenProject),     StudioCmd::OpenProject},
        {"Project",        "Rebuild the open project",               shortcut_keycap(ShortcutAction::RebuildProject),  StudioCmd::RebuildProject},
        {"Workspace",      "Bench \xC2\xB7 board only",              shortcut_keycap(ShortcutAction::WorkspaceBench),  StudioCmd::WsBench},
        {"Workspace",      "Scope \xC2\xB7 board + logic analyzer",  shortcut_keycap(ShortcutAction::WorkspaceScope),  StudioCmd::WsScope},
        {"Workspace",      "Video \xC2\xB7 board + VGA monitor",     shortcut_keycap(ShortcutAction::WorkspaceVideo),  StudioCmd::WsVideo},
        {"Simulation",     "Run or pause",                           shortcut_keycap(ShortcutAction::RunPause),        StudioCmd::RunPause},
        {"Simulation",     "Step",                                   shortcut_keycap(ShortcutAction::Step),            StudioCmd::Step},
        {"Simulation",     "Reset",                                  shortcut_keycap(ShortcutAction::Reset),           StudioCmd::Reset},
        {"Simulation",     "Switch between real time and Turbo",     "",                                               StudioCmd::TogglePacing},
        {"Simulation",     "Slow motion 0.5 Hz (watch a counter)",   "",                                               StudioCmd::Slow0_5Hz},
        {"Simulation",     "Slow motion 2 Hz",                       "",                                               StudioCmd::Slow2Hz},
        {"Simulation",     "Slow motion 10 Hz",                      "",                                               StudioCmd::Slow10Hz},
        {"Simulation",     "Slow motion 100 Hz",                     "",                                               StudioCmd::Slow100Hz},
        {"Camera",         "Fit board in view",                      shortcut_keycap(ShortcutAction::FitBoard),        StudioCmd::FitBoard},
        {"Camera",         "Three-quarter view",                     shortcut_keycap(ShortcutAction::CameraHero),      StudioCmd::CamHero},
        {"Camera",         "Top view",                               shortcut_keycap(ShortcutAction::CameraTop),       StudioCmd::CamTop},
        {"Camera",         "Switches and OLED",                      shortcut_keycap(ShortcutAction::CameraIo),        StudioCmd::CamIo},
        {"Camera",         "Pmod edge",                              shortcut_keycap(ShortcutAction::CameraPmod),      StudioCmd::CamPmod},
        {"Camera",         "Ports edge",                             shortcut_keycap(ShortcutAction::CameraPorts),     StudioCmd::CamPorts},
        {"Camera",         "Perspective on/off",                     shortcut_keycap(ShortcutAction::ToggleOrtho),     StudioCmd::ToggleOrtho},
        {"Lighting",       "Studio lighting",                        "",                                               StudioCmd::RigStudio},
        {"Lighting",       "Bright lighting",                        "",                                               StudioCmd::RigBright},
        {"Lighting",       "Dramatic lighting",                      "",                                               StudioCmd::RigDramatic},
        {"Appearance",     "Dark theme",                             "",                                               StudioCmd::ThemeDark},
        {"Appearance",     "Larger text",                            shortcut_keycap(ShortcutAction::TextLarger),      StudioCmd::TextLarger},
        {"Appearance",     "Smaller text",                           shortcut_keycap(ShortcutAction::TextSmaller),     StudioCmd::TextSmaller},
        {"Appearance",     "Default text size",                      shortcut_keycap(ShortcutAction::TextReset),       StudioCmd::TextReset},
        {"Appearance",     "Light theme",                            "",                                               StudioCmd::ThemeLight},
        {"Panels",         "Show or hide the logic analyzer",        "",                                               StudioCmd::ToggleScope},
        {"Panels",         "Show or hide the Inspector",             shortcut_keycap(ShortcutAction::ToggleInspector), StudioCmd::ToggleInspector},
        {"Panels",         "Show or hide the VGA monitor",           "",                                               StudioCmd::ToggleVga},
        {"Panels",         "Keyboard shortcuts",                     shortcut_keycap(ShortcutAction::Help),            StudioCmd::ToggleHelp},
        {"Logic analyzer", "Freeze or resume capture",               shortcut_keycap(ShortcutAction::FreezeAnalyzer),  StudioCmd::FreezeAnalyzer},
        {"Logic analyzer", "Arm or disarm the trigger",              shortcut_keycap(ShortcutAction::ArmTrigger),      StudioCmd::ArmTrigger},
        {"Logic analyzer", "Fit waveform",                           shortcut_keycap(ShortcutAction::FitWaveform),     StudioCmd::FitWaveform},
        {"Overlays",       "Show frame rate and render details",     shortcut_keycap(ShortcutAction::TelemetryHud),    StudioCmd::ToggleTelemetry},
        {"Overlays",       "Show or hide pin overlays",              "",                                               StudioCmd::TogglePinOverlays},
        {"Overlays",       "Pin labels: off, bound, all",            shortcut_keycap(ShortcutAction::ArPinLabels),     StudioCmd::CycleArLabels},
        {"Export",         "Save a picture of the board (.png)",     "",                                               StudioCmd::ExportPng},
        {"Panels",         "Pop out or dock the VGA monitor",        "",                                               StudioCmd::ToggleVgaPopout},
    }};
    return kCmds;
}

void Bench3dApp::execute_command(StudioCmd cmd) {
    switch (cmd) {
    case StudioCmd::OpenProject:       open_project_sheet(); break;
    case StudioCmd::RebuildProject:    rebuild_project(); break;
    case StudioCmd::WsBench:           set_workspace_mode(WorkspaceMode::Bench); break;
    case StudioCmd::WsScope:           set_workspace_mode(WorkspaceMode::Scope); break;
    case StudioCmd::WsVideo:           set_workspace_mode(WorkspaceMode::Video); break;
    case StudioCmd::RunPause:          trigger_run_pause(); break;
    case StudioCmd::Step:              trigger_step(); break;
    case StudioCmd::Reset:             trigger_reset(); break;
    case StudioCmd::RestartSession:    (void)request_board_restart(false); break;
    case StudioCmd::TogglePacing:      toggle_pl_pacing(); break;
    case StudioCmd::Slow0_5Hz:         set_speed_mode(SpeedMode::Slow0_5Hz); break;
    case StudioCmd::Slow2Hz:           set_speed_mode(SpeedMode::Slow2Hz); break;
    case StudioCmd::Slow10Hz:          set_speed_mode(SpeedMode::Slow10Hz); break;
    case StudioCmd::Slow100Hz:         set_speed_mode(SpeedMode::Slow100Hz); break;
    case StudioCmd::FitBoard:          fit_board_to_view(); break;
    case StudioCmd::CamHero:           select_preset(static_cast<int>(CameraPreset::IsometricDesk)); break;
    case StudioCmd::CamTop:            select_preset(static_cast<int>(CameraPreset::TopDown)); break;
    case StudioCmd::CamIo:             select_preset(static_cast<int>(CameraPreset::OledIoCloseUp)); break;
    case StudioCmd::CamPmod:           select_preset(static_cast<int>(CameraPreset::PmodEdge)); break;
    case StudioCmd::CamPorts:          select_preset(static_cast<int>(CameraPreset::EthernetPorts)); break;
    case StudioCmd::ToggleOrtho:       scene_.camera().ortho_mode = !scene_.camera().ortho_mode; if (auto_frame_) request_board_fit(false); break;
    case StudioCmd::ZoomIn:
    case StudioCmd::ZoomOut:           auto_frame_ = false; scene_.camera().zoom(cmd == StudioCmd::ZoomIn ? 2.0f : -2.0f, nullptr, opts_.deterministic); break;
    case StudioCmd::RigStudio:         set_lighting_rig(LightingRig::Studio); break;
    case StudioCmd::RigBright:         set_lighting_rig(LightingRig::KeyShot); break;
    case StudioCmd::RigDramatic:       set_lighting_rig(LightingRig::DarkLab); break;
    case StudioCmd::ThemeDark:         set_theme(ThemeId::ObsidianStudio); break;
    case StudioCmd::ThemeLight:        set_theme(ThemeId::PrecisionLab); break;
    case StudioCmd::TextLarger:        set_text_zoom(step_user_zoom(text_zoom_, 1)); break;
    case StudioCmd::TextSmaller:       set_text_zoom(step_user_zoom(text_zoom_, -1)); break;
    case StudioCmd::TextReset:         set_text_zoom(1.0f); break;
    case StudioCmd::ToggleScope:       set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Bench : WorkspaceMode::Scope); break;
    case StudioCmd::ToggleInspector:   layout_.right_open = !layout_.right_open; break;
    case StudioCmd::ToggleVga:         toggle_vga_monitor(); break;
    case StudioCmd::ToggleVgaPopout:
        if (layout_.vga_popped_out) { layout_.vga_popped_out = false; set_workspace_mode(WorkspaceMode::Video); }
        else { layout_.vga_popped_out = true; set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench); vga_.open = true; }
        break;
    case StudioCmd::ToggleHelp:        toggle_help_overlay(); break;
    case StudioCmd::TogglePalette:     if (palette_open_) palette_open_ = false; else open_command_palette(); break;
    case StudioCmd::FreezeAnalyzer:    set_analyzer_paused(!analyzer_paused_); break;
    case StudioCmd::ArmTrigger:        trigger_arm_or_disarm(); break;
    case StudioCmd::FitWaveform:       fit_waveform_requested_ = true; break;
    case StudioCmd::ToggleTelemetry:   show_telemetry_ = !show_telemetry_; break;
    case StudioCmd::TogglePinOverlays: show_pin_overlays_ = !show_pin_overlays_; break;
    case StudioCmd::CycleArLabels:     cycle_ar_pin_mode(); break;
    case StudioCmd::ExportPng:         export_viewport_screenshot(); break;
    }
    external_dirty_ = true;
}

bool Bench3dApp::dispatch_shortcut(const KeymapEntry& entry, bool nav_owned) {
    const ShortcutAction a = entry.action;
    if (const int sw = switch_bit_for_action(a); sw >= 0) { toggle_switch(static_cast<unsigned>(sw)); return true; }
    if (const int bit = dpad_bit_for_action(a); bit >= 0) {
        if (nav_owned) return false;
        accepted_key_buttons_[static_cast<std::size_t>(bit)] = true;
        press_button(static_cast<unsigned>(bit), true, ButtonSource::Keyboard);
        return true;
    }
    if (a == ShortcutAction::RunPause && nav_owned) return false;
    if (a == ShortcutAction::OpenProject) { toggle_project_sheet(); return true; }
    static constexpr std::array<std::pair<ShortcutAction, StudioCmd>, 28> kMap{{
        {ShortcutAction::Help, StudioCmd::ToggleHelp}, {ShortcutAction::RunPause, StudioCmd::RunPause},
        {ShortcutAction::FreezeAnalyzer, StudioCmd::FreezeAnalyzer}, {ShortcutAction::Step, StudioCmd::Step},
        {ShortcutAction::Reset, StudioCmd::Reset}, {ShortcutAction::RestartSession, StudioCmd::RestartSession},
        {ShortcutAction::WorkspaceBench, StudioCmd::WsBench}, {ShortcutAction::WorkspaceScope, StudioCmd::WsScope},
        {ShortcutAction::WorkspaceVideo, StudioCmd::WsVideo}, {ShortcutAction::CameraHero, StudioCmd::CamHero},
        {ShortcutAction::CameraTop, StudioCmd::CamTop}, {ShortcutAction::CameraIo, StudioCmd::CamIo},
        {ShortcutAction::CameraPmod, StudioCmd::CamPmod}, {ShortcutAction::CameraPorts, StudioCmd::CamPorts},
        {ShortcutAction::FitBoard, StudioCmd::FitBoard}, {ShortcutAction::ToggleOrtho, StudioCmd::ToggleOrtho},
        {ShortcutAction::ToggleInspector, StudioCmd::ToggleInspector}, {ShortcutAction::CommandPalette, StudioCmd::TogglePalette},
        {ShortcutAction::TelemetryHud, StudioCmd::ToggleTelemetry}, {ShortcutAction::ZoomIn, StudioCmd::ZoomIn},
        {ShortcutAction::ZoomOut, StudioCmd::ZoomOut}, {ShortcutAction::RebuildProject, StudioCmd::RebuildProject},
        {ShortcutAction::TextLarger, StudioCmd::TextLarger}, {ShortcutAction::TextSmaller, StudioCmd::TextSmaller},
        {ShortcutAction::TextReset, StudioCmd::TextReset}, {ShortcutAction::ArmTrigger, StudioCmd::ArmTrigger},
        {ShortcutAction::FitWaveform, StudioCmd::FitWaveform}, {ShortcutAction::ArPinLabels, StudioCmd::CycleArLabels},
    }};
    for (const auto& [s, c] : kMap) if (s == a) { execute_command(c); return true; }
    return false;
}

void Bench3dApp::init_gl() { renderer_.init(); renderer_.set_backdrop_theme(active_theme_, active_rig_); }
void Bench3dApp::shutdown_gl() { renderer_.destroy(); }

bool Bench3dApp::live_cli_cards_satisfied(std::string* missing) const {
    if (!cli_requested_pmod_cards_) return true;
    auto fail = [&](std::string msg) { if (missing) *missing = std::move(msg); return false; };
    if (!client_ || !client_->visual_attached()) return fail("board visual channel not attached");
    if (visual_expired_) return fail("board visual channel expired");
    if (!has_visual_state_) return fail("no board visual snapshot received yet");
    if (pmod_sync_.acl_oled_pending || pmod_sync_.ssd_pending || pmod_sync_.ssd_pre_detach || has_pending_pmod_cards_command())
        return fail("Pmod card sync command still pending");
    if (opts_.initial_pmod_oled_port >= 0 && (!has_live_pmod_oled_ || live_pmod_oled_port_ != static_cast<uint8_t>(opts_.initial_pmod_oled_port)))
        return fail("requested Pmod OLED on " + std::string(pmod_port_name(opts_.initial_pmod_oled_port)) + " not settled");
    if (opts_.initial_pmod_acl_port >= 0) {
        const auto w = static_cast<uint8_t>(opts_.initial_pmod_acl_port);
        if (!has_live_pmod_acl_ || live_pmod_acl_port_ != w || live_pmod_acl_.acl_port != w)
            return fail("requested Pmod ACL on " + std::string(pmod_port_name(opts_.initial_pmod_acl_port)) + " not settled");
        const float ep = std::clamp(opts_.initial_acl_tilt_explicit ? opts_.initial_acl_pitch_deg : pmod_cards_.acl_pitch_deg, -85.0f, 85.0f);
        const float er = std::clamp(opts_.initial_acl_tilt_explicit ? opts_.initial_acl_roll_deg : pmod_cards_.acl_roll_deg, -85.0f, 85.0f);
        if (std::abs(static_cast<int>(live_pmod_acl_.pitch_cdeg) - static_cast<int>(std::clamp(std::llround(ep * 100.0), -9000LL, 9000LL))) > 2 ||
            std::abs(static_cast<int>(live_pmod_acl_.roll_cdeg) - static_cast<int>(std::clamp(std::llround(er * 100.0), -9000LL, 9000LL))) > 2)
            return fail("requested Pmod ACL tilt not settled");
    }
    if (opts_.initial_pmod_ssd_port >= 0) {
        const auto ws = static_cast<uint8_t>(opts_.initial_pmod_ssd_port);
        const auto wd = opts_.initial_pmod_ssd_dual_port >= 0 ? static_cast<uint8_t>(opts_.initial_pmod_ssd_dual_port) : kPmodPortDetached;
        if (!has_live_pmod_ssd_ || live_pmod_ssd_.port != ws || live_pmod_ssd_.dual_port != wd)
            return fail("requested Pmod SSD on " + std::string(pmod_port_name(opts_.initial_pmod_ssd_port)) + " not settled");
    }
    return true;
}

bool Bench3dApp::has_pending_workspace_restore() const noexcept {
    return !opts_.workspace_preload.empty() && (!controls_.queue.empty() || pending_arm_deferred_ || pending_arm_req_id_.has_value() ||
        pending_arm_retrying_ || pmod_sync_.acl_oled_pending || pmod_sync_.ssd_pending || pmod_sync_.ssd_pre_detach || has_pending_pmod_cards_command());
}

std::string Bench3dApp::describe_live_not_ready_reason() const {
    if (!client_) return "not connected to worker (" + status_message_ + ")";
    if (!live()) return "worker session not live (" + status_message_ + ")";
    if (!opts_.workspace_preload.empty()) {
        if (workspace_preload_failed_) return "workspace preload failed (" + workspace_status_ + ")";
        if (!workspace_preloaded_) return "workspace preload pending";
        if (has_pending_workspace_restore()) return "workspace preload restore commands pending (queued=" + std::to_string(controls_.queue.size()) + ")";
    }
    if (cli_requested_pmod_cards_) { std::string m; if (!live_cli_cards_satisfied(&m)) return m; }
    if (client_->visual_attached() && !visual_expired_ && !has_visual_state_) return "board visual snapshot not received yet";
    return "worker state not settled (" + status_message_ + ")";
}

bool Bench3dApp::is_live_ready() const {
    if (!live()) return false;
    if (!opts_.workspace_preload.empty() && (!workspace_preloaded_ || workspace_preload_failed_ || has_pending_workspace_restore())) return false;
    if (cli_requested_pmod_cards_) return live_cli_cards_satisfied(nullptr);
    if (client_ && client_->visual_attached() && !visual_expired_ && !has_visual_state_)
        return visual_attach_wait_since_ && (SteadyClock::now() - *visual_attach_wait_since_) >= kVisualAttachWarmupTimeout;
    return true;
}

void Bench3dApp::set_visibility_confirmed(bool v) noexcept { if (visibility_confirmed_ != v) { visibility_confirmed_ = v; external_dirty_ = true; } }

void Bench3dApp::cycle_ar_pin_mode() {
    ar_pin_mode_ = (ar_pin_mode_ == ArPinMode::Off) ? (rtl_bindings_.empty() ? ArPinMode::All : ArPinMode::Bound)
                 : (ar_pin_mode_ == ArPinMode::Bound ? ArPinMode::All : ArPinMode::Off);
    ar_hover_ = {};
    static constexpr std::array<const char*, 3> kNames{"Pin labels: Off", "Pin labels: Bound (your RTL ports)", "Pin labels: All board pins"};
    show_toast(kNames[static_cast<std::size_t>(ar_pin_mode_)], false, 1.6f);
    external_dirty_ = true;
}

std::string Bench3dApp::design_chip_text() const { return !rtl_bindings_.top_module().empty() ? rtl_bindings_.top_module() : opts_.profile_label; }

HighlightTarget Bench3dApp::deck_ring_target() const noexcept {
    if (ar_hover_.valid()) return ar_hover_;
    if (click_pulse_t_ > 0.0f && click_pulse_.valid()) return click_pulse_;
    if (const auto& h = scene_.hovered(); h && h->kind == PickHit::Kind::Part) return highlight_from_part(h->id);
    return hovered_analyzer_net_ ? highlight_from_net(*hovered_analyzer_net_) : HighlightTarget{};
}
HighlightTarget Bench3dApp::active_highlight() const noexcept { return deck_hover_.valid() ? deck_hover_ : deck_ring_target(); }

bool Bench3dApp::wants_redraw() const noexcept {
    return last_scene_wants_redraw_ || scene_.wants_redraw() || boot_.active() || ui_ctx_.any_animating || ui_ctx_.tooltip_pending ||
           shortcut_xray_pending() || hover_card_pending_ || (viewport_hint_dismissed() && hint_alpha_ > 0.0f) || external_dirty_ ||
           (project_open_ && launcher_.phase() == ProjectLauncher::Phase::Working && !opts_.deterministic) ||
           scroll_to_probed_net_.has_value() || (!palette_open_ && toast_remaining_s_ > 0.0f) || launch_pulse_t_ > 0.0f ||
           slow_pulse_t_ > 0.0f || click_pulse_t_ > 0.0f || (slow_running_ && slow_clock_.active() && !opts_.deterministic) ||
           !renderer_.stats().pcb_bake_done || fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_ || (opts_.demo_mode && demo_running_ && !opts_.deterministic);
}

void Bench3dApp::handle_sdl_event(const SDL_Event& ev) {
    if (ev.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED || ev.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED) {
        theme_dirty_ = external_dirty_ = true;
        if (ImGui::GetCurrentContext()) ImGui::GetIO().Fonts->CompactCache();
        return;
    }
    if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        release_ui_held_buttons();
        if (alt_xray_armed_) { alt_xray_armed_ = false; external_dirty_ = true; }
        keyboard_mask_ = mouse_mask_ = 0u; accepted_key_buttons_.fill(false);
        for (unsigned n = 0u; n < 5u; ++n) if (!((panel_mask_ >> n) & 1u)) controls_.button(n, false);
        rmb_tracking_ = rmb_dragged_ = false; rmb_press_hit_.reset(); held_3d_button_.reset();
        if (dragging_acl_card_) { dragging_acl_card_ = false; send_pmod_cards_command(); }
        const uint16_t kept = static_cast<uint16_t>(panel_mask_ & 0x7Fu);
        if (opts_.demo_mode && demo_buttons_ != kept) {
            const uint16_t rel = static_cast<uint16_t>(demo_buttons_ & ~kept);
            demo_buttons_ = kept;
            if (!analyzer_paused_) {
                const uint64_t ps = demo_time_ps_ / 1'000'000ULL; demo_time_ps_ += 500'000ULL;
                append_demo_event_at(demo_time_ps_, 17u, demo_buttons_);
                for (std::size_t b = 0u; b < 4u; ++b) if (rel & (1u << b)) emit_demo_pmod_pin_events_at(demo_time_ps_, 12u + b, 13u + b);
                demo_tick_spi_if_crossed(ps);
            }
            external_dirty_ = true;
        }
        return;
    }
    if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) { release_ui_held_buttons(); return; }
    if (ev.type >= SDL_EVENT_DROP_FILE && ev.type <= SDL_EVENT_DROP_POSITION) {
        const bool hov = (ev.type == SDL_EVENT_DROP_BEGIN || ev.type == SDL_EVENT_DROP_POSITION);
        if (hov != drop_hover_) { drop_hover_ = hov; external_dirty_ = true; }
        if ((ev.type == SDL_EVENT_DROP_FILE || ev.type == SDL_EVENT_DROP_TEXT) && ev.drop.data) open_project(normalize_typed_path(ev.drop.data));
        return;
    }
    if (ev.type != SDL_EVENT_KEY_DOWN && ev.type != SDL_EVENT_KEY_UP) return;

    const SDL_Keycode key = ev.key.key; const bool down = (ev.type == SDL_EVENT_KEY_DOWN);
    if (key == SDLK_LALT || key == SDLK_RALT) {
        if (down && !ev.key.repeat && !alt_xray_armed_ && !(ev.key.mod & (SDL_KMOD_CTRL | SDL_KMOD_SHIFT | SDL_KMOD_GUI))) {
            alt_xray_armed_ = true; alt_down_ns_ = monotonic_ns(); external_dirty_ = true;
        } else if (!down) { alt_xray_armed_ = false; external_dirty_ = true; }
        return;
    }
    if (down && (alt_xray_armed_ || (ev.key.mod & SDL_KMOD_ALT))) { alt_xray_armed_ = false; alt_chord_ns_ = monotonic_ns(); external_dirty_ = true; }
    if (ev.key.repeat) return;
    if (key == SDLK_F2) {
        if (down && !opts_.launch_report.empty() && !opts_.display_probe && !visibility_confirmed_) { set_visibility_confirmed(true); show_toast("Window visibility confirmed"); }
        return;
    }
    if (!down) {
        if (const int bit = dpad_bit_for_key(static_cast<int>(key)); bit >= 0 && accepted_key_buttons_[static_cast<std::size_t>(bit)]) {
            accepted_key_buttons_[static_cast<std::size_t>(bit)] = false; press_button(static_cast<unsigned>(bit), false, ButtonSource::Keyboard);
        }
        return;
    }
    const uint8_t mods = normalize_key_mods((ev.key.mod & SDL_KMOD_CTRL) != 0, (ev.key.mod & SDL_KMOD_SHIFT) != 0, (ev.key.mod & SDL_KMOD_ALT) != 0);
    const KeymapEntry* entry = find_shortcut(static_cast<int>(key), mods);
    const bool is_help = (entry && entry->action == ShortcutAction::Help) || key == SDLK_QUESTION;
    if (help_open_) { if (is_help || key == SDLK_ESCAPE) { help_open_ = false; external_dirty_ = true; } return; }
    if (entry && (entry->action == ShortcutAction::CommandPalette || entry->action == ShortcutAction::TextLarger ||
                  entry->action == ShortcutAction::TextSmaller || entry->action == ShortcutAction::TextReset)) { dispatch_shortcut(*entry, false); return; }
    if (key == SDLK_ESCAPE && palette_open_) { palette_open_ = false; return; }
    if (project_open_) { if (key == SDLK_ESCAPE || (entry && entry->action == ShortcutAction::OpenProject)) close_project_sheet(); return; }
    if (entry && entry->action == ShortcutAction::OpenProject && !ImGui::GetIO().WantTextInput) { dispatch_shortcut(*entry, false); return; }
    if (ImGui::GetIO().WantTextInput || palette_open_ || ui::any_popup_open()) return;
    if (is_help) { toggle_help_overlay(); return; }
    if (entry) { dispatch_shortcut(*entry, ui_item_owns_nav_keys()); return; }
    if (mods != ModNone) return;
    if (key == SDLK_F10) { trigger_step(); return; }
    if (live()) {
        if ((key == SDLK_F6 || key == SDLK_F7) && !snapshot_.mode && !board_power_on_) show_toast(board_power_run_blocked_tooltip(), true, 2.0f);
        else if (key == SDLK_F6 && !snapshot_.mode) controls_.command(Op::advance, 6);
        else if (key == SDLK_F7 && !snapshot_.mode) controls_.command(Op::step);
        else if (key == SDLK_F8) controls_.command(Op::pause);
    }
}

void Bench3dApp::render_frame(SDL_Window* window, float dt_s, bool force_sync_bake) {
    window_ = window;
    int win_w_px = 0, win_h_px = 0; SDL_GetWindowSizeInPixels(window, &win_w_px, &win_h_px);
    if (win_w_px <= 0 || win_h_px <= 0) { win_w_px = 1440; win_h_px = 900; }
    const ImGuiIO& io = ImGui::GetIO();
    update_render_rate(io.DeltaTime, monotonic_ns());
    render_rate_shows_fps_ = !opts_.deterministic && render_continuous_;
    const float lw = io.DisplaySize.x > 1.0f ? io.DisplaySize.x : static_cast<float>(win_w_px);
    const float lh = io.DisplaySize.y > 1.0f ? io.DisplaySize.y : static_cast<float>(win_h_px);
    auto sane = [](float v) noexcept { return (std::isfinite(v) && v > 0.0f) ? v : 1.0f; };
    const float px_sx = sane(static_cast<float>(win_w_px) / lw), px_sy = sane(static_cast<float>(win_h_px) / lh);
    const float dpi = derive_display_metrics(SDL_GetWindowDisplayScale(window), SDL_GetWindowPixelDensity(window), text_zoom_, opts_.deterministic).ui_scale;
    if (std::abs(dpi - last_dpi_scale_) > 1e-3f) { theme_dirty_ = true; last_dpi_scale_ = dpi; }
    if ((SDL_GetWindowFlags(window) & SDL_WINDOW_RESIZABLE) && top_bar_min_pt_ > 0.0f) {
        const float ww = std::max(960.0f, std::ceil(top_bar_min_pt_ * dpi)), wh = std::max(620.0f, std::ceil(workbench_min_scope_height_pt() * dpi));
        if ((std::abs(ww - min_window_w_units_) >= 1.0f || std::abs(wh - min_window_h_units_) >= 1.0f) &&
            SDL_SetWindowMinimumSize(window, static_cast<int>(ww), static_cast<int>(wh))) { min_window_w_units_ = ww; min_window_h_units_ = wh; }
    }
    const float fb_scale = opts_.deterministic ? 1.0f : std::max(1.0f, px_sx);
    ImGui::GetDrawListSharedData()->InitialFringeScale = 1.0f / fb_scale;
    if (theme_dirty_) { ui::apply_studio_theme(theme_tokens(active_theme_), dpi); renderer_.set_backdrop_theme(active_theme_, active_rig_); theme_dirty_ = false; external_dirty_ = true; }
    ui_ctx_ = {&theme_tokens(active_theme_), dpi, fb_scale, dt_s, opts_.deterministic, false, false, hover_card_visible_ || modal_open(),
               shortcut_xray_active(), fonts_.sans, fonts_.semibold, fonts_.mono, fonts_.mono_bold, {}};

    sync_workspace_mode_from_layout();
    if (opts_.demo_mode) demo_poll_clock_trigger();
    WorkbenchLayoutState eff = layout_;
    if (!scope_drawer_user_sized_ && scope_content_h_pt_ > 0.0f) eff.bottom_px = std::min(layout_.bottom_px, std::max(160.0f, scope_content_h_pt_));
    const WorkbenchRects rects = compute_workbench_rects(eff, lw, lh, dpi);
    if (!same_rect(rects.safe_viewport, last_safe_viewport_)) { last_safe_viewport_ = rects.safe_viewport; external_dirty_ = true; }
    apply_pending_board_fit(rects, lw, lh);

    // Bug #8 fix: use ImHashStr instead of ImGui::GetID outside Begin/End.
    if (!modal_open() && !io.WantTextInput && !ui_item_owns_nav_keys()) {
        const ImGuiID bk = ImHashStr("##BoardKeys");
        for (const ImGuiKey k : {ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_KeypadEnter, ImGuiKey_UpArrow, ImGuiKey_DownArrow, ImGuiKey_LeftArrow, ImGuiKey_RightArrow})
            ImGui::SetKeyOwner(k, bk);
    }
    const bool insp_vis = layout_.right_open && rects.right_drawer.w > 0.0f && active_right_tab_ == 0;
    const bool deck_vis = layout_.deck_open && rects.deck.h > 0.0f;
    last_deck_h_ = deck_vis ? rects.deck.h : 0.0f;
    if ((!insp_vis && !deck_vis) || !ImGui::IsAnyItemActive()) release_ui_held_buttons();
    if (launch_pulse_t_ > 0.0f) { launch_pulse_t_ = std::max(0.0f, launch_pulse_t_ - std::max(0.0f, dt_s)); external_dirty_ = true; }
    boot_.step(dt_s);

    const SceneInput scene_in = build_scene_input();
    if (!quick_start_dismissed_ && !quick_start_done_[1]) {
        const auto leds = static_cast<uint8_t>(scene_in.leds_val & 0xFFu);
        if (has_last_seen_leds_ && leds != last_seen_leds_) note_onboarding_step(1);
        last_seen_leds_ = leds; has_last_seen_leds_ = true;
    }
    const bool sw_fbo = opts_.force_software || renderer_.stats().tier == QualityTier::Software;
    const uint32_t tfw = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.w * (sw_fbo ? std::min(1.0f, px_sx) : px_sx))));
    const uint32_t tfh = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.h * (sw_fbo ? std::min(1.0f, px_sy) : px_sy))));
    update_debounced_fbo_size(tfw, tfh);
    if (force_sync_bake) { renderer_.finish_pending_bake(); fbo_w_ = tfw; fbo_h_ = tfh; external_dirty_ = true; }

    const SceneFrame frame = scene_.step(scene_in, rects.viewport, dt_s, external_dirty_, rects.safe_viewport);
    last_scene_wants_redraw_ = frame.needs_redraw; external_dirty_ = false;
    if (oled_dirty_) { renderer_.upload_oled_gddram(oled_.gddram, oled_.phosphor, oled_.display_on && oled_.vdd_on && oled_.vbat_on, oled_.inverted, oled_.entire_on, static_cast<float>(oled_.contrast) / 255.0f); oled_dirty_ = false; }
    if (pmod_oled_tex_dirty_) { renderer_.upload_pmod_oled_gddram(opts_.demo_mode ? pmod_oled_demo_.gddram.data() : (has_live_pmod_oled_ ? live_pmod_oled_.gddram.data() : nullptr)); pmod_oled_tex_dirty_ = false; }
    if (vga_.open && vga_.tex_dirty && vga_.has_frame && vga_.info.width && vga_.info.height) { renderer_.upload_vga_rgba(vga_.rgba.data(), vga_.info.width, vga_.info.height, vga_.linear); vga_.tex_dirty = false; }
    renderer_.render(frame, fbo_w_, fbo_h_);

    draw_viewport(rects.viewport, rects.safe_viewport, frame, io, dt_s);
    draw_viewport_overlays(rects.viewport, rects.safe_viewport, frame, scene_in, io);
    if (rects.bottom_drawer.h > 0.0f) { draw_splitter(true, rects.bottom_splitter, rects.bottom_drawer.h / dpi, lh, dpi); draw_bottom_drawer(rects.bottom_drawer, scene_in); }
    else if (hovered_analyzer_net_) { hovered_analyzer_net_.reset(); external_dirty_ = true; }
    if (rects.right_drawer.w > 0.0f) { draw_splitter(false, rects.right_splitter, rects.right_drawer.w / dpi, lw, dpi); draw_right_drawer(rects.right_drawer, scene_in); }
    if (deck_vis) draw_hardware_deck(rects.deck, scene_in); else deck_bay_popup_ = -1;
    if (vga_.open) draw_vga_monitor(rects, lw, lh);
    draw_top_bar(rects.top_bar);
    if (palette_open_) draw_command_palette(lw, lh);
    if (help_open_) draw_help_overlay(rects.viewport, rects.safe_viewport, frame, lw, lh);
    if (project_open_) draw_project_sheet(lw, lh);
    if (drop_hover_) draw_drop_target(lw, lh);

    apply_panel_button_holds();
    if (!(deck_hover_next_ == deck_hover_)) { deck_hover_ = deck_hover_next_; external_dirty_ = true; }
    if (!(ar_hover_next_ == ar_hover_)) { ar_hover_ = ar_hover_next_; external_dirty_ = true; }
    deck_hover_next_ = ar_hover_next_ = {};
    prev_frame_requested_redraw_ = wants_redraw();
}

bool Bench3dApp::write_smoke_artifacts(const std::filesystem::path& out_dir) const {
    uint32_t w = 0u, h = 0u; std::vector<uint8_t> rgba;
    if (!renderer_.read_rgba_pixels(w, h, rgba) || !w || !h || rgba.size() != std::size_t{w} * h * 4u) return false;
    std::error_code ec; std::filesystem::create_directories(out_dir, ec);
    if (ec || !write_bytes_nofollow(out_dir / "frame.rgba", rgba.data(), rgba.size()) || !write_ppm_from_rgba(out_dir / "frame.ppm", w, h, rgba)) return false;
    const FrameMetrics m = analyze_rgba_frame(rgba, w, h, true);
    std::ostringstream j;
    j << "{\n  \"fbo_w\": " << w << ",\n  \"fbo_h\": " << h;
    write_gl_json_common(j, renderer_, renderer_.stats());
    j << ",\n  \"redraws\": " << renderer_.stats().redraws << ",\n  \"pixel_count\": " << m.pixel_count
      << ",\n  \"luma_stddev\": " << m.luma_stddev << ",\n  \"emerald_pixels\": " << m.emerald_px
      << ",\n  \"dark_desk_pixels\": " << m.dark_desk_px << ",\n  \"bright_led_pixels\": " << m.bright_led_px
      << ",\n  \"unique_quantized_colors\": " << m.unique_quantized << "\n}\n";
    const std::string s = j.str();
    return write_bytes_nofollow(out_dir / "summary.json", s.data(), s.size());
}

bool Bench3dApp::write_window_artifacts(const std::filesystem::path& out_dir, uint32_t w, uint32_t h) const {
    std::vector<uint8_t> rgba;
    if (!GlRenderer::read_default_framebuffer_rgba(w, h, rgba) || rgba.size() != std::size_t{w} * h * 4u) return false;
    std::error_code ec; std::filesystem::create_directories(out_dir, ec);
    if (ec || !write_ppm_from_rgba(out_dir / "window.ppm", w, h, rgba)) return false;
    const FrameMetrics m = analyze_rgba_frame(rgba, w, h, false);
    std::ostringstream j;
    j << "{\n  \"width\": " << w << ",\n  \"height\": " << h
      << ",\n  \"theme\": \"" << theme_tokens(active_theme_).name << "\",\n  \"lighting_rig\": \"" << lighting_rig_name(active_rig_)
      << "\",\n  \"font_backend\": \"" << json_escape(fonts_.backend ? fonts_.backend : "builtin") << "\"";
    write_gl_json_common(j, renderer_, renderer_.stats());
    j << ",\n  \"full_bleed\": " << (layout_.full_bleed ? "true" : "false")
      << ",\n  \"mean_luma\": " << m.mean_luma << ",\n  \"luma_stddev\": " << m.luma_stddev
      << ",\n  \"unique_quantized_colors\": " << m.unique_quantized << "\n}\n";
    const std::string s = j.str();
    return write_bytes_nofollow(out_dir / "window_summary.json", s.data(), s.size());
}

bool Bench3dApp::write_screenshot_png(const std::filesystem::path& png_path, uint32_t w, uint32_t h, std::string& err) const {
    err.clear(); std::vector<uint8_t> rgba;
    if (!GlRenderer::read_default_framebuffer_rgba(w, h, rgba) || rgba.size() != std::size_t{w} * h * 4u) { err = "failed to read default framebuffer RGBA pixels"; return false; }
    return write_png_rgba(png_path, w, h, rgba.data(), err, false);
}

bool Bench3dApp::same_rect(const Rect& a, const Rect& b) noexcept {
    return std::abs(a.x - b.x) < 0.5f && std::abs(a.y - b.y) < 0.5f && std::abs(a.w - b.w) < 0.5f && std::abs(a.h - b.h) < 0.5f;
}

uint8_t Bench3dApp::physical_switches() const noexcept {
    return opts_.demo_mode ? demo_switches_ : (!board_power_on_ ? off_switches_ : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[16].bits & 0xFFu) : 0u));
}

SceneInput Bench3dApp::build_scene_input() const noexcept {
    SceneInput in{};
    auto finish = [this](SceneInput& si) { apply_board_power(si, board_power_on_, boot_.done_ready()); return si; };
    in.show_pin_overlays = show_pin_overlays_; in.probed_pmod_mask = compute_probed_pmod_mask();
    in.cross_highlight_net = hovered_analyzer_net_;
    const HighlightTarget hl = deck_hover_.valid() ? deck_hover_ : (ar_hover_.valid() ? ar_hover_ : (click_pulse_t_ > 0.0f ? click_pulse_ : HighlightTarget{}));
    if (hl.has_parts()) { in.cross_highlight_part_min = hl.part_min; in.cross_highlight_part_max = hl.part_max; }
    in.pmod_cards.oled_port = pmod_cards_.oled_port; in.pmod_cards.acl_port = pmod_cards_.acl_port;
    in.pmod_cards.acl_pitch_deg = pmod_cards_.acl_pitch_deg; in.pmod_cards.acl_roll_deg = pmod_cards_.acl_roll_deg;
    in.pmod_cards.ssd_port = pmod_cards_.ssd_port; in.pmod_cards.ssd_dual_port = pmod_cards_.ssd_dual_port;
    in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
    if (opts_.demo_mode) {
        if (pmod_cards_.ssd_port >= 0) {
            const auto [m0, m1] = pmod_ssd_masks(false);
            for (std::size_t s = 0u; s < 7u; ++s) { in.pmod_cards.ssd_seg_glow[s] = ((m0 >> s) & 1u) ? 1.0f : 0.0f; in.pmod_cards.ssd_seg_glow[7u + s] = ((m1 >> s) & 1u) ? 1.0f : 0.0f; }
        }
        const auto [on, con] = pmod_oled_state();
        in.pmod_cards.oled_valid = pmod_cards_.oled_port >= 0; in.pmod_cards.oled_display_on = on;
        in.pmod_cards.oled_inverted = pmod_oled_demo_.inverted; in.pmod_cards.oled_entire_on = pmod_oled_demo_.entire_on;
        in.pmod_cards.oled_contrast = static_cast<uint8_t>(con); in.pmod_cards.oled_frame_seq = static_cast<uint32_t>(pmod_oled_demo_.frame_seq);
        in.switches_val = demo_switches_; in.buttons_val = demo_buttons_; in.leds_val = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
        in.eth_link = demo_eth_link_; in.eth_act = demo_eth_act_; in.power_good = true; in.done_led = demo_done_led_;
        in.has_pmod_visual = true; in.pmod_pins = synthesize_demo_pmod_pins();
        return finish(in);
    }
    if (has_live_pmod_ssd_ && pmod_cards_.ssd_port >= 0 && live_pmod_ssd_.port == static_cast<uint8_t>(pmod_cards_.ssd_port))
        for (std::size_t i = 0u; i < 14u; ++i) in.pmod_cards.ssd_seg_glow[i] = static_cast<float>(live_pmod_ssd_.seg_glow_q8[i]) / 255.0f;
    if (has_live_pmod_oled_) {
        in.pmod_cards.oled_valid = true; in.pmod_cards.oled_display_on = live_pmod_oled_.display_on != 0u;
        in.pmod_cards.oled_inverted = live_pmod_oled_.inverted != 0u; in.pmod_cards.oled_entire_on = live_pmod_oled_.entire_on != 0u;
        in.pmod_cards.oled_contrast = live_pmod_oled_.contrast; in.pmod_cards.oled_frame_seq = live_pmod_oled_.frame_seq;
    }
    if (!has_snapshot_) return finish(in);
    in.switches_val = physical_switches();
    in.switches_x = static_cast<uint8_t>(snapshot_.signals[16].x & 0xFFu); in.switches_z = static_cast<uint8_t>(snapshot_.signals[16].z & 0xFFu);
    in.buttons_val = static_cast<uint16_t>(((board_power_on_ ? controls_.buttons : (keyboard_mask_ | mouse_mask_ | panel_mask_)) & 0x1Fu) | (aux_buttons_vis_ & 0x1E0u));
    in.leds_val = static_cast<uint8_t>(snapshot_.signals[18].bits & 0xFFu);
    in.leds_x = static_cast<uint8_t>(snapshot_.signals[18].x & 0xFFu); in.leds_z = static_cast<uint8_t>(snapshot_.signals[18].z & 0xFFu);
    in.fault_mask_64 = analyzer_status_.active_fault_mask;
    if (has_visual_state_ && live()) {
        in.has_visual_state = true;
        const bool phy = (visual_state_.flags & kVisualFlagPhyValid) != 0u;
        for (std::size_t i = 0u; i < kBoardLedCount; ++i) in.led_duty[i] = static_cast<float>(visual_state_.led_duty_q16[i]) / 65535.0f;
        if (!phy) in.led_duty[kBoardLedEthLink] = in.led_duty[kBoardLedEthAct] = 0.0f;
        in.led_x_mask = visual_state_.led_x_mask; in.led_z_mask = visual_state_.led_z_mask; in.led_fault_mask = visual_state_.led_fault_mask;
        in.power_good = in.led_duty[kBoardLedPower] > 0.01f; in.done_led = in.led_duty[kBoardLedDone] > 0.01f;
        in.eth_link = phy && in.led_duty[kBoardLedEthLink] > 0.01f; in.eth_act = phy && in.led_duty[kBoardLedEthAct] > 0.01f;
        if (visual_state_.flags & kVisualFlagPmodValid) { in.has_pmod_visual = true; in.pmod_pins = visual_state_.pmod_pins; }
    } else {
        in.power_good = snapshot_.state != State::exited; in.done_led = snapshot_.boundary > 0u;
        in.eth_link = snapshot_.mode >= 2u; in.eth_act = snapshot_.mode >= 2u && ((snapshot_.cycles & 0x10u) != 0u);
    }
    return finish(in);
}

void Bench3dApp::update_render_rate(float dt_s, uint64_t now_ns) noexcept {
    last_render_ns_ = now_ns;
    if (!prev_frame_requested_redraw_ || !(std::isfinite(dt_s) && dt_s > 0.0f)) { render_continuous_ = false; return; }
    const float fps = 1.0f / dt_s;
    render_fps_ema_ = (!render_continuous_ || render_fps_ema_ <= 0.0f) ? fps : (render_fps_ema_ + (fps - render_fps_ema_) * 0.1f);
    render_continuous_ = true;
}

const char* Bench3dApp::format_render_rate(char* buf, std::size_t len) const noexcept {
    if (!buf || !len) return "";
    if (opts_.deterministic) std::snprintf(buf, len, "fixed step");
    else if (render_continuous_) std::snprintf(buf, len, "%.0f fps", static_cast<double>(render_fps_ema_));
    else std::snprintf(buf, len, "on demand");
    return buf;
}

void Bench3dApp::update_debounced_fbo_size(uint32_t tw, uint32_t th) noexcept {
    const uint64_t now = monotonic_ns();
    if (!fbo_w_ || !fbo_h_) { fbo_w_ = pending_fbo_w_ = tw; fbo_h_ = pending_fbo_h_ = th; last_fbo_apply_ns_ = now; return; }
    if (tw != pending_fbo_w_ || th != pending_fbo_h_) { pending_fbo_w_ = tw; pending_fbo_h_ = th; pending_fbo_since_ns_ = now; }
    if ((fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_) &&
        ((now - pending_fbo_since_ns_) >= 80'000'000ULL || (now - last_fbo_apply_ns_) >= 100'000'000ULL)) {
        fbo_w_ = pending_fbo_w_; fbo_h_ = pending_fbo_h_; last_fbo_apply_ns_ = now; external_dirty_ = true;
    }
}

bool Bench3dApp::step_oled_phosphor_and_mark_dirty(float dt_s) noexcept {
    const auto prev = oled_.phosphor; oled_.step_phosphor(dt_s);
    for (std::size_t i = 0u; i < prev.size(); ++i) if (std::abs(prev[i] - oled_.phosphor[i]) > 1e-4f) { oled_dirty_ = true; return true; }
    return false;
}

// ---- Demo waveform & VGA synthesis ----
void Bench3dApp::seed_demo_waveform() {
    demo_events_.clear(); demo_capture_end_ps_.reset(); demo_spi_last_levels_.reset(); demo_spi_last_raw_.reset();
    uint64_t t = 0ULL, seq = 1ULL;
    auto push_ev = [&](uint64_t tp, uint32_t nid, uint8_t w, uint64_t bits, uint64_t xm = 0ULL, uint64_t zm = 0ULL) {
        EventSlot ev{}; ev.time_ps = tp; ev.sequence = seq++; ev.net_id = nid;
        ev.value.width = w; ev.value.bits = bits; ev.value.x = xm; ev.value.z = zm;
        demo_events_.push_back(ev);
    };
    auto push_pmod = [&](uint64_t tp, std::size_t idx, uint8_t lv) {
        PmodPinVisual pv{}; pv.level = lv;
        if (demo_pmod_faults_[idx]) apply_pmod_fault_overlay(pv, demo_pmod_faults_[idx]);
        push_ev(tp, kPmodBaseNetId + static_cast<uint32_t>(idx), 1u, pv.level == PmodPinLevel::kHigh, pv.level == PmodPinLevel::kX, pv.level == PmodPinLevel::kZ);
    };
    const uint8_t fsw = demo_switches_, fld = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
    push_ev(0, 16, 8, 0); push_ev(0, 18, 8, 0); push_ev(0, 22, 1, 1); push_ev(0, 23, 1, 0); push_ev(0, 10, 1, 1); push_ev(0, 11, 1, 1);
    for (std::size_t i = 0; i < 32; ++i) push_pmod(0, i, (i == 8 || i == 16 || i == 17) ? PmodPinLevel::kHigh : (i >= 18 ? PmodPinLevel::kZ : PmodPinLevel::kLow));
    for (int i = 0; i < 64; ++i, t += 1'000'000ULL) {
        if (i == 12 || i == 28 || i == 44) {
            const uint8_t sw = (i == 12) ? 0x3Cu : (i == 28 ? 0x5Au : fsw), ld = (i == 44) ? fld : sw;
            push_ev(t, 16, 8, sw); push_ev(t, 18, 8, ld);
            for (std::size_t b = 0; b < 8; ++b) push_pmod(t, b, ((ld >> b) & 1u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow);
        }
        if (i % 4 == 0) { const uint64_t sc = static_cast<uint64_t>((i / 4) & 1); push_ev(t, 21, 1, sc); push_pmod(t, 11, sc ? PmodPinLevel::kHigh : PmodPinLevel::kLow); }
        if (i == 4 || i == 60) { const uint64_t cs = (i == 4) ? 0u : 1u; push_ev(t, 22, 1, cs); push_pmod(t, 8, cs ? PmodPinLevel::kHigh : PmodPinLevel::kLow); }
        if (i >= 4 && i < 60 && (i % 8 == 0)) { const uint64_t mo = (0xA5u >> ((i / 8) & 7)) & 1u; push_ev(t, 23, 1, mo); push_pmod(t, 9, mo ? PmodPinLevel::kHigh : PmodPinLevel::kLow); }
    }
    demo_time_ps_ = t;
    const auto end_p = synthesize_demo_pmod_pins(), end_r = synthesize_demo_pmod_pins(false);
    demo_spi_last_levels_.emplace(); demo_spi_last_raw_.emplace();
    for (std::size_t k = 0; k < 4; ++k) {
        const auto& pv = end_p[8u + k]; (*demo_spi_last_levels_)[k] = pv.level;
        push_ev(t, kPmodBaseNetId + static_cast<uint32_t>(8u + k), 1u, pv.level == PmodPinLevel::kHigh, pv.level == PmodPinLevel::kX, pv.level == PmodPinLevel::kZ);
        (*demo_spi_last_raw_)[k] = end_r[8u + k].level;
        if (kDemoSpiRawNets[k]) push_ev(t, kDemoSpiRawNets[k], 1u, end_r[8u + k].level == PmodPinLevel::kHigh);
    }
    view_start_ps_ = 0ULL; view_end_ps_ = std::max<uint64_t>(t, 64'000'000ULL); base_span_ps_ = view_end_ps_;
}

void Bench3dApp::trim_demo_history(std::size_t drop) {
    if (!drop || demo_events_.empty()) return;
    if (drop >= demo_events_.size()) { demo_events_.clear(); return; }
    const auto sp = demo_events_.begin() + static_cast<std::ptrdiff_t>(drop);
    const uint64_t bd = sp->time_ps;
    std::map<uint32_t, EventSlot> last;
    for (auto it = demo_events_.begin(); it != sp; ++it) last[it->net_id] = *it;
    for (auto it = sp; it != demo_events_.end() && !last.empty() && it->time_ps <= bd; ++it) last.erase(it->net_id);
    std::vector<EventSlot> base; base.reserve(last.size());
    for (auto& [nid, ev] : last) { (void)nid; ev.time_ps = bd; base.push_back(ev); }
    std::sort(base.begin(), base.end(), [](const EventSlot& a, const EventSlot& b) { return a.sequence < b.sequence; });
    demo_events_.erase(demo_events_.begin(), sp);
    demo_events_.insert(demo_events_.begin(), base.begin(), base.end());
}

void Bench3dApp::append_demo_event_at(uint64_t t_ps, uint32_t nid, uint64_t bits, uint64_t xm, uint64_t zm) {
    if (analyzer_paused_ || (demo_capture_end_ps_ && t_ps > *demo_capture_end_ps_)) return;
    EventSlot ev{}; ev.time_ps = t_ps; ev.sequence = demo_events_.empty() ? 1ULL : (demo_events_.back().sequence + 1ULL);
    ev.net_id = nid; ev.value.width = (nid == 16u || nid == 17u || nid == 18u) ? 8u : 1u;
    ev.value.bits = bits; ev.value.x = xm; ev.value.z = zm;
    demo_check_trigger(ev);
    demo_events_.push_back(ev);
    if (demo_events_.size() > 4096u) trim_demo_history(512u);
    if (t_ps > view_end_ps_) view_end_ps_ = t_ps + 2'000'000ULL;
}

void Bench3dApp::demo_end_acquisition(uint64_t end_ps) { if (!demo_capture_end_ps_) { demo_capture_end_ps_ = end_ps; external_dirty_ = true; } }
void Bench3dApp::demo_begin_acquisition() { if (demo_capture_end_ps_) { demo_capture_end_ps_.reset(); record_demo_baseline(); } }

bool Bench3dApp::demo_qualifier_passes(const TriggerConfig& cfg, uint64_t at_ps, const EventSlot* inc) const {
    if (!cfg.qual_enabled) return true;
    ScopeLevel q{}; bool valid = false;
    if (inc && inc->net_id == cfg.qual_net_id) { q = {inc->value.bits, inc->value.x, inc->value.z}; valid = true; }
    else if (cfg.qual_net_id == kLaneNetClk) { q.bits = demo_clock_level(at_ps) ? 1ULL : 0ULL; valid = true; }
    else for (auto it = demo_events_.rbegin(); it != demo_events_.rend(); ++it)
        if (it->net_id == cfg.qual_net_id && it->time_ps <= at_ps) { q = {it->value.bits, it->value.x, it->value.z}; valid = true; break; }
    return scope_qualifier_pass(true, cfg.qual_mask, cfg.qual_expected, valid, q);
}

void Bench3dApp::demo_poll_clock_trigger() {
    if (!demo_armed_) return;
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.net_id != kLaneNetClk) return;
    uint64_t after = demo_arm_time_ps_;
    for (unsigned g = 0u; g < 64u; ++g) {
        const auto hit = demo_clock_next_edge(cfg.kind, after, cfg.expected);
        if (!hit || *hit > demo_time_ps_) return;
        if (demo_qualifier_passes(cfg, *hit, nullptr)) {
            demo_armed_ = false; demo_trigger_ps_ = frozen_trigger_ps_ = *hit;
            std::erase_if(demo_events_, [h = *hit](const EventSlot& e) { return e.time_ps > h; });
            demo_end_acquisition(*hit); external_dirty_ = true; return;
        }
        if (cfg.qual_net_id == kLaneNetClk) after = std::max(*hit, (*hit / (kStudioCyclePs / 2u) + 1u) * (kStudioCyclePs / 2u) - 1u);
        else {
            const auto it = std::find_if(demo_events_.begin(), demo_events_.end(), [&](const EventSlot& e) { return e.net_id == cfg.qual_net_id && e.time_ps > *hit; });
            if (it == demo_events_.end()) return;
            after = std::max(*hit, it->time_ps - 1u);
        }
    }
}

void Bench3dApp::demo_check_trigger(const EventSlot& ev) {
    if (!demo_armed_ || ev.time_ps <= demo_arm_time_ps_) return;
    const TriggerConfig cfg = build_current_trigger_config();
    if (cfg.kind == TriggerKind::none || ev.net_id != cfg.net_id) return;
    ScopeLevel prev{}; bool had = false;
    for (auto it = demo_events_.rbegin(); it != demo_events_.rend(); ++it)
        if (it->net_id == ev.net_id) { prev = {it->value.bits, it->value.x, it->value.z}; had = true; break; }
    if (scope_trigger_hit(cfg.kind, cfg.mask, cfg.expected, prev, had, {ev.value.bits, ev.value.x, ev.value.z}) && demo_qualifier_passes(cfg, ev.time_ps, &ev)) {
        demo_armed_ = false; demo_trigger_ps_ = frozen_trigger_ps_ = ev.time_ps; demo_end_acquisition(ev.time_ps); external_dirty_ = true;
    }
}

void Bench3dApp::emit_demo_pmod_pin_events_at(uint64_t t_ps, std::size_t b, std::size_t e) {
    if (analyzer_paused_) return;
    const auto pins = synthesize_demo_pmod_pins();
    for (std::size_t i = b, end = std::min(e, pins.size()); i < end; ++i) {
        const uint8_t lv = pins[i].level;
        append_demo_event_at(t_ps, kPmodBaseNetId + static_cast<uint32_t>(i), lv == PmodPinLevel::kHigh, lv == PmodPinLevel::kX, lv == PmodPinLevel::kZ);
        if (demo_spi_last_levels_ && i >= 8u && i < 12u) (*demo_spi_last_levels_)[i - 8u] = lv;
    }
}

void Bench3dApp::emit_demo_spi_raw_sources_at(uint64_t t_ps, bool force) {
    if (analyzer_paused_) return;
    const auto raw = synthesize_demo_pmod_pins(false);
    for (std::size_t k = 0; k < 4; ++k) {
        const uint8_t lv = raw[8u + k].level;
        if (kDemoSpiRawNets[k] && (force || !demo_spi_last_raw_ || (*demo_spi_last_raw_)[k] != lv)) append_demo_event_at(t_ps, kDemoSpiRawNets[k], lv == PmodPinLevel::kHigh);
    }
    if (!demo_spi_last_raw_) demo_spi_last_raw_.emplace();
    for (std::size_t k = 0; k < 4; ++k) (*demo_spi_last_raw_)[k] = raw[8u + k].level;
}

void Bench3dApp::record_demo_baseline() {
    if (!opts_.demo_mode || analyzer_paused_) return;
    demo_time_ps_ += 500'000ULL;
    append_demo_event_at(demo_time_ps_, 16u, demo_switches_); append_demo_event_at(demo_time_ps_, 17u, demo_buttons_);
    append_demo_event_at(demo_time_ps_, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
    emit_demo_pmod_pin_events_at(demo_time_ps_, 0u, kPmodPinCount); emit_demo_spi_raw_sources_at(demo_time_ps_, true);
    external_dirty_ = true;
}

void Bench3dApp::set_analyzer_paused(bool paused) { if (analyzer_paused_ != paused) { analyzer_paused_ = paused; external_dirty_ = true; if (!paused) record_demo_baseline(); } }

void Bench3dApp::emit_demo_spi_pmod_events() {
    if (analyzer_paused_) return;
    emit_demo_spi_raw_sources_at(demo_time_ps_, false);
    const auto pins = synthesize_demo_pmod_pins();
    for (std::size_t k = 0; k < 4; ++k) {
        const uint8_t lv = pins[8u + k].level;
        if (demo_spi_last_levels_ && (*demo_spi_last_levels_)[k] == lv) continue;
        append_demo_event_at(demo_time_ps_, kPmodBaseNetId + static_cast<uint32_t>(8u + k), lv == PmodPinLevel::kHigh, lv == PmodPinLevel::kX, lv == PmodPinLevel::kZ);
    }
    if (!demo_spi_last_levels_) demo_spi_last_levels_.emplace();
    for (std::size_t k = 0; k < 4; ++k) (*demo_spi_last_levels_)[k] = pins[8u + k].level;
}

void Bench3dApp::demo_tick_spi_if_crossed(uint64_t prev_step) { if (demo_time_ps_ / 1'000'000ULL != prev_step) emit_demo_spi_pmod_events(); }

void Bench3dApp::fill_demo_vga_smpte(uint64_t demo_t_ps) {
    constexpr uint32_t kW = 640u, kH = 480u, kBox = 32u;
    const std::size_t npx = std::size_t{kW} * kH;
    if (vga_.rgb444.size() < npx) vga_.rgb444.assign(kVgaMaxPixels, 0u);
    if (vga_.rgba.size() < npx * 4u) vga_.rgba.assign(std::size_t{kVgaMaxPixels} * 4u, 0u);
    vzlab::bench::vga::fill_smpte(kW, kH, vga_.rgb444.data());
    uint32_t bx = 304u, by = 224u;
    if (!opts_.deterministic) {
        auto tri = [](uint64_t pos, uint32_t sp) { const uint64_t p = pos % (2ULL * sp); return static_cast<uint32_t>(p <= sp ? p : 2ULL * sp - p); };
        bx = tri(304ULL + demo_t_ps / 5'000'000ULL, kW - kBox); by = tri(224ULL + demo_t_ps / 7'000'000ULL, kH - kBox);
    }
    for (uint32_t dy = 0; dy < kBox; ++dy) for (uint32_t dx = 0; dx < kBox; ++dx) vga_.rgb444[static_cast<std::size_t>(by + dy) * kW + (bx + dx)] = 0xFFFu;
    vga_rgb444_to_rgba8(vga_.rgb444.data(), npx, vga_.rgba.data());
    VgaFrameInfo info{}; info.epoch = info.frame_seq = ++vga_.demo_frame_seq; info.sim_time_ps = demo_t_ps;
    info.width = kW; info.height = info.rows_valid = kH; info.flags = kVgaFrameComplete | kVgaFrameStandardTiming;
    if (const VgaModeSpec* m = find_vga_mode(1u)) {
        info.width = m->h_act; info.height = info.rows_valid = m->v_act; info.h_total_px = m->h_total(); info.v_total_lines = m->v_total();
        info.h_sync_px = m->h_sync; info.v_sync_lines = m->v_sync; info.h_back_px = m->h_bp; info.v_back_lines = m->v_bp;
        info.line_clocks = m->h_total() * 4u; info.cpp_q8 = 4u << 8u; info.timing_id = m->id;
    }
    info.signal = vga_.signal = static_cast<uint32_t>(VgaSignal::Locked);
    vga_.info = info; vga_.source = static_cast<uint32_t>(VgaSource::Live); vga_.has_frame = vga_.tex_dirty = true;
}

} // namespace vzlab::bench3d_app

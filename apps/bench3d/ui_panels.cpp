#include "app.hpp"
#include "artifacts.hpp"

#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/board_model.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/waveform.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;
using ui::FontRole;

namespace {

constexpr const char* kDot = " \xC2\xB7 ";

void draw_unavailable_band(ImDrawList* dl, const ui::StudioUiContext& ctx, const ThemeTokens& t, ImVec2 a, ImVec2 b) {
    if (b.x - a.x < 1.0f || b.y - a.y < 1.0f) return;
    dl->AddRectFilled(a, b, ui::to_imu32(t.text_tertiary, t.is_dark ? 0.06f : 0.07f));
    dl->PushClipRect(a, b, true);
    const float h = b.y - a.y, step = std::max(4.0f, ctx.px(6.0f));
    const ImU32 hc = ui::to_imu32(t.text_tertiary, t.is_dark ? 0.24f : 0.28f);
    for (float x = a.x - h; x < b.x; x += step) dl->AddLine(ImVec2(x, b.y), ImVec2(x + h, a.y), hc, std::max(1.0f, ctx.hairline()));
    dl->PopClipRect();
}

const char* lane_name_for(uint32_t nid) noexcept {
    switch (nid) {
    case kLaneNetClk: return "clk"; case kLaneNetSwitches: return "SW[7:0]"; case kLaneNetLeds: return "LD[7:0]";
    case kLaneNetButtons: return "BTN[4:0]"; case kLaneNetSpiSclk: return "spi_sclk"; case kLaneNetSpiCsN: return "spi_cs_n";
    case kLaneNetSpiMosi: return "spi_mosi"; case kLaneNetI2cScl: return "i2c_scl"; case kLaneNetI2cSda: return "i2c_sda";
    default: return "net";
    }
}

bool is_decode_error(trace::DecodeEventKind k) noexcept {
    using K = trace::DecodeEventKind;
    return k == K::spi_error || k == K::i2c_error || k == K::uart_framing_error || k == K::uart_unknown_error;
}

std::string decode_event_text(const trace::DecodeAnnotation& a) {
    using K = trace::DecodeEventKind;
    switch (a.kind) {
    case K::spi_frame_start: return "Transfer starts (chip select low)"; case K::spi_frame_end: return "Transfer ends (chip select high)";
    case K::i2c_start: return "Start"; case K::i2c_repeated_start: return "Repeated start";
    case K::i2c_ack: return "Acknowledged (ACK)"; case K::i2c_nack: return "Not acknowledged (NACK)";
    case K::i2c_stop: return "Stop"; case K::uart_start_bit: return "Start bit"; case K::uart_stop_bit: return "Stop bit";
    default: return a.label;
    }
}

struct VgaHeadline { std::string text; ColorRgba dot; };

std::string vga_mode_text(const VgaFrameInfo& info, bool has_f) {
    if (!has_f || !info.width || !info.height) return {};
    char buf[64]; unsigned hz = 0u;
    if (const auto* m = find_vga_mode(info.timing_id); m && info.cpp_q8)
        hz = static_cast<unsigned>(std::lround((100.0e6 * 256.0 / static_cast<double>(info.cpp_q8)) / (static_cast<double>(m->h_total()) * m->v_total())));
    if (hz) std::snprintf(buf, sizeof(buf), "%u\xC3\x97%u @ %u Hz", info.width, info.height, hz);
    else std::snprintf(buf, sizeof(buf), "%u\xC3\x97%u", info.width, info.height);
    return buf;
}

VgaHeadline describe_vga_headline(bool demo, bool conn, uint32_t src_u, uint32_t sig_u, const VgaFrameInfo& info, bool has_f, const ThemeTokens& t, bool pwr) {
    if (!pwr) return {"No signal", t.fault};
    if (demo) { const auto m = vga_mode_text(info, has_f); return {"Demo signal \xC2\xB7 " + (m.empty() ? std::string("640\xC3\x97" "480 @ 60 Hz") : m), t.live}; }
    if (!conn) return {"No VGA channel", t.text_tertiary};
    const auto src = static_cast<VgaSource>(src_u);
    if (src == VgaSource::NoVgaPorts) return {"No VGA ports", t.text_tertiary};
    if (src == VgaSource::Retired || src == VgaSource::Unbound) return {"No signal", t.text_tertiary};
    const auto sig = static_cast<VgaSignal>(sig_u);
    if (sig == VgaSignal::OutOfRange) return {"Out of range", t.fault};
    if (has_f && (info.flags & kVgaFramePartial) && info.height) { char b[32]; std::snprintf(b, sizeof(b), "Scanning %u%%", std::min<uint32_t>(99u, (info.rows_valid * 100u) / info.height)); return {b, t.warn}; }
    if (sig == VgaSignal::Locked && has_f && (info.flags & kVgaFrameComplete)) { const auto m = vga_mode_text(info, has_f); return {m.empty() ? std::string("Live") : ("Live \xC2\xB7 " + m), t.live}; }
    if (sig == VgaSignal::HsyncOnly || sig == VgaSignal::Locking) return {"Syncing", t.warn};
    return {"No signal", t.text_tertiary};
}

const char* vga_pclk_label(char* buf, std::size_t n, uint32_t cpp_q8) {
    std::snprintf(buf, n, "%.1f MHz", cpp_q8 ? (100.0 * 256.0 / static_cast<double>(cpp_q8)) : 0.0); return buf;
}

} // namespace

// ============================================================================
// Bottom Logic Analyzer Drawer
// ============================================================================
void Bench3dApp::draw_bottom_drawer(const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float pad = ui_ctx_.px(12.0f), tb_h = ui_ctx_.px(44.0f), ctrl_h = ui_ctx_.px(28.0f), row_step = ui_ctx_.px(36.0f);
    const float ruler_h = ui_ctx_.px(28.0f), lane_min_h = ui_ctx_.px(34.0f), lane_max_h = ui_ctx_.px(56.0f), min_wave_h = ruler_h + ui_ctx_.px(96.0f);

    const bool is_live = live(), offline = !opts_.demo_mode && !is_live;
    const bool is_armed = opts_.demo_mode ? demo_armed_ : (is_live && (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered));
    const bool is_trig = !opts_.demo_mode && is_live && analyzer_status_.state == AnalyzerState::triggered;
    const bool is_free = opts_.demo_mode ? demo_freerun_ : (is_live && analyzer_status_.state == AnalyzerState::freerun);
    const bool is_cap = opts_.demo_mode ? (!demo_armed_ && demo_trigger_ps_.has_value()) : (is_live && analyzer_status_.state == AnalyzerState::captured);
    if (is_free) scope_continuous_ = true;
    const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;
    if (opts_.demo_mode) demo_poll_clock_trigger();

    // Incremental per-net event index + dirty-keyed waveform cache.
    const EventSliceKey ev_key = make_event_key(events);
    if (ev_key != wave_index_.key) {
        wave_index_.key = ev_key; for (auto& v : wave_index_.by_net) v.clear();
        for (std::size_t i = 0; i < events.size(); ++i) if (events[i].net_id < wave_index_.by_net.size()) wave_index_.by_net[events[i].net_id].push_back(static_cast<uint32_t>(i));
    }
    if (ev_key != wave_cache_key_) { wave_cache_key_ = ev_key; wave_cache_.clear(); }

    const uint64_t last_ev_ps = events.empty() ? 0ULL : events.back().time_ps;
    const uint64_t scope_now_ps = opts_.demo_mode ? demo_scope_now_ps() : ((has_snapshot_ && !is_cap && !analyzer_paused_) ? std::max(snapshot_.time_ps, last_ev_ps) : last_ev_ps);
    const std::optional<uint64_t> trig_now = analyzer_paused_ ? frozen_trigger_ps_ : (opts_.demo_mode ? demo_trigger_ps_ : (analyzer_status_.trigger_hit ? std::make_optional(analyzer_status_.trigger_time_ps) : std::nullopt));
    const bool trig_over = trig_now && !events.empty() && !trigger_retained(*trig_now, events.front().time_ps);

    const float dot_r = ui_ctx_.px(3.0f), dot_slot = ui_ctx_.px(12.0f), icon_btn = ui_ctx_.px(28.0f);
    const char* st_ghost = is_trig ? "Triggered \xC2\xB7 acquiring" : is_armed ? "\xE2\x97\x8C Armed \xC2\xB7 waiting for trigger" : is_free ? "Capturing" : nullptr;
    const ColorRgba st_dot = (is_trig || is_armed) ? t.warn : (is_free ? t.live : t.text_tertiary);
    const char* st_tip = is_trig ? "Trigger hit \xC2\xB7 collecting post-trigger events \xC2\xB7 click to stop (A)" : is_armed ? "Waiting for the trigger condition \xC2\xB7 click to stop waiting (A)" : "Capturing continuously \xC2\xB7 click to stop";

    std::string st_txt_s; const char* st_txt = nullptr; ColorRgba st_txt_dot = t.text_tertiary;
    if (offline) { st_txt = "Offline"; st_txt_dot = t.fault; }
    else if (is_cap) {
        st_txt_s = "Captured"; if (trig_now) st_txt_s += trig_over ? " \xC2\xB7 trigger overwritten" : (" \xC2\xB7 trigger @ " + format_time_ps(*trig_now));
        st_txt = st_txt_s.c_str(); st_txt_dot = trig_over ? t.warn : t.live;
    }

    const TriggerKind cur_kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
    const bool need_trig = !scope_continuous_ && cur_kind == TriggerKind::none, cap_dis = offline || need_trig;
    const char* cap_tip = offline ? "Capture needs Demo or a live worker" : need_trig ? "Choose a trigger condition first (Trigger on \xE2\x80\xA6)" : (scope_continuous_ ? "Capture continuously" : "Capture once, when the trigger condition happens (A)");

    static constexpr std::array<const char*, 2> kModes{"One-shot", "Continuous"};
    static constexpr const char* kKinds[] = {"Off", "\xE2\x86\x91 rising", "\xE2\x86\x93 falling", "\xE2\x86\x95 any edge", "= value", "has X", "has Z"};
    const unsigned net_bits = canonical_net_width(selected_net_);
    const bool show_bit = trigger_needs_bit_selector(cur_kind, net_bits), show_val = (cur_kind == TriggerKind::value_eq);
    std::vector<std::string> bit_names;
    if (show_bit) for (unsigned b = 0; b < net_bits; ++b) {
        char nb[16];
        if (selected_net_ == static_cast<int>(kLaneNetSwitches)) std::snprintf(nb, sizeof(nb), "SW%u", b);
        else if (selected_net_ == static_cast<int>(kLaneNetLeds)) std::snprintf(nb, sizeof(nb), "LD%u", b);
        else if (selected_net_ == 17 && b < 5u) std::snprintf(nb, sizeof(nb), "%s", kDpadNames[b]);
        else std::snprintf(nb, sizeof(nb), "bit %u", b);
        bit_names.emplace_back(nb);
    }
    int sel_bit = std::clamp(trigger_selected_bit(workspace_cfg_.trigger.mask & net_bus_mask(net_bits)), 0, static_cast<int>(std::max(1u, net_bits)) - 1);
    const uint64_t val_mask = net_bus_mask(net_bits); char val_txt[40]{};
    if (show_val) {
        const uint64_t m = workspace_cfg_.trigger.mask; const auto ev_v = static_cast<unsigned long long>(workspace_cfg_.trigger.expected & val_mask);
        if (net_bits == 1u) std::snprintf(val_txt, sizeof(val_txt), "= %llu", ev_v & 1ULL);
        else if (m && !(m & ~val_mask) && m != val_mask) std::snprintf(val_txt, sizeof(val_txt), "= 0x%02llX & 0x%02llX", ev_v, static_cast<unsigned long long>(m));
        else std::snprintf(val_txt, sizeof(val_txt), "= 0x%02llX", ev_v);
    }

    const ui::BtnSpec cap_btn{.label = "Capture", .icon = ui::IconId::Record, .tooltip = cap_tip, .shortcut = "A", .tone = ui::BtnTone::Run, .height = 28.0f, .icon_px = 12.0f, .disabled = cap_dis};
    const float st_ghost_w = st_ghost ? std::round(ui_ctx_.px(20.0f) + dot_slot + ui::text_size(ui_ctx_, FontRole::Semi, 13, st_ghost).x) : 0.0f;
    const float st_txt_w = st_txt ? std::round(dot_slot + ui::text_size(ui_ctx_, FontRole::Sans, 13, st_txt).x) : 0.0f;
    const float mode_w = std::round(ui::text_size(ui_ctx_, FontRole::Sans, 13, kModes[scope_continuous_ ? 1 : 0]).x + ui_ctx_.px(28.0f));
    const ImVec2 on_sz = ui::text_size(ui_ctx_, FontRole::Sans, 13, "Trigger on");
    const float net_w = std::round(ui::text_size(ui_ctx_, FontRole::Sans, 13, kCanonicalNetItems[std::clamp(selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1)]).x + ui_ctx_.px(28.0f));
    const float kind_w = std::round(ui::text_size(ui_ctx_, FontRole::Sans, 13, kKinds[static_cast<int>(cur_kind)]).x + ui_ctx_.px(28.0f));
    const float bit_w = show_bit ? std::round(ui::text_size(ui_ctx_, FontRole::Sans, 13, bit_names[static_cast<std::size_t>(sel_bit)].c_str()).x + ui_ctx_.px(28.0f)) : 0.0f;
    const float bit_lbl_w = show_bit ? std::round(ui::text_size(ui_ctx_, FontRole::Sans, 13, "bit").x + ui_ctx_.px(2.0f)) : 0.0f;
    const float val_tw = show_val ? ui::text_size(ui_ctx_, FontRole::MonoBold, 13, val_txt).x : 0.0f;
    const float primary_w = st_ghost ? st_ghost_w : ui::studio_button_width(ui_ctx_, cap_btn);
    const float val_w = !show_val ? 0.0f : (net_bits == 1u ? std::round(val_tw + ui_ctx_.px(20.0f)) : std::round(icon_btn * 2.0f + val_tw + ui_ctx_.px(12.0f)));
    const float pct_w = ui_ctx_.px(46.0f), r_gap = ui_ctx_.px(4.0f), l_gap = ui_ctx_.px(8.0f), on_gap = ui_ctx_.px(4.0f), right_w = icon_btn * 5.0f + pct_w + r_gap * 4.0f;

    std::vector<float> left_items{primary_w};
    if (st_txt) left_items.push_back(st_txt_w);
    left_items.push_back(mode_w);
    left_items.push_back(on_sz.x + on_gap + net_w + on_gap + kind_w + (show_bit ? on_gap + bit_lbl_w + bit_w : 0.0f));
    if (show_val) left_items.push_back(val_w);

    auto sim_rows = [&](float aw, bool& single) {
        float tot = 0.0f; for (float w : left_items) tot += w + l_gap;
        if ((single = (tot + ui_ctx_.px(16.0f) + right_w <= aw + 0.5f))) return 1;
        int rows = 1; float x = 0.0f;
        for (float w : left_items) { if (x > 0.5f && x + w > aw + 0.5f) { x = 0.0f; ++rows; } x += w + l_gap; }
        return rows + ((x > 0.5f && x + right_w > aw + 0.5f) ? 1 : 0);
    };
    const float inner_h = r.h - 2.0f * pad; bool est_s = false;
    const bool cramped = (inner_h - (tb_h + static_cast<float>(sim_rows(std::max(ui_ctx_.px(160.0f), r.w - 2.0f * pad), est_s) - 1) * row_step)) < min_wave_h;

    ImGuiWindowFlags dflags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse | (cramped ? 0 : ImGuiWindowFlags_NoScrollbar);
    ui::ScopedWindow win("##BottomAnalyzer", ImVec2(r.x, r.y), ImVec2(r.w, r.h), dflags, ImVec2(pad, 0.0f), 0.0f, -1.0f, t.chrome);
    if (!cramped && ImGui::GetScrollY() != 0.0f) ImGui::SetScrollY(0.0f);
    ImDrawList* win_dl = ImGui::GetWindowDrawList(); ui::hairline(win_dl, ui_ctx_, ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y));

    constexpr uint64_t kMaxSpan = 100'000'000'000'000ULL, kMaxU64 = std::numeric_limits<uint64_t>::max();
    auto set_range = [&](uint64_t st, uint64_t sp) { const uint64_t cs = std::clamp<uint64_t>(sp, 1000ULL, kMaxSpan); view_start_ps_ = std::min(st, kMaxU64 - cs); view_end_ps_ = view_start_ps_ + cs; };
    auto fit_wave = [&]() {
        if (events.empty() && opts_.demo_mode && demo_time_ps_) set_range(0u, std::max<uint64_t>(100'000ULL, demo_time_ps_));
        else if (!events.empty()) {
            uint64_t mn = events.front().time_ps, mx = events.back().time_ps;
            if (trig_now && trigger_retained(*trig_now, mn)) mx = std::max(mx, *trig_now);
            if (opts_.demo_mode) mx = std::max(mx, demo_scope_now_ps());
            set_range(mn, std::clamp<uint64_t>(mx > mn ? mx - mn : 100'000ULL, 100'000ULL, kMaxSpan));
        } else return;
        base_span_ps_ = std::max<uint64_t>(1000ULL, view_end_ps_ - view_start_ps_);
    };
    if (pending_view_range_) { set_range(pending_view_range_->first, pending_view_range_->second); pending_view_range_.reset(); }
    if (fit_waveform_requested_) { fit_wave(); fit_waveform_requested_ = false; }

    auto stop_cap = [&]() {
        if (opts_.demo_mode) { demo_armed_ = demo_freerun_ = false; demo_end_acquisition(demo_time_ps_); external_dirty_ = true; }
        else if (is_live) { if (controls_.command(pack_analyzer_control(AnalyzerSubop::disarm))) clear_pending_arm(); else show_toast("Command queue full: stop dropped; retry", true); }
    };
    auto start_cap = [&]() {
        if (scope_continuous_) {
            if (opts_.demo_mode) { demo_begin_acquisition(); demo_freerun_ = true; demo_armed_ = false; external_dirty_ = true; }
            else if (is_live) { if (controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, analyzer_channel_mask_))) clear_pending_arm(); else show_toast("Command queue full: capture start dropped; retry", true); }
        } else trigger_arm_or_disarm();
    };

    const ImVec2 tb_org = ImGui::GetCursorScreenPos(); const float tb_w = std::max(ui_ctx_.px(160.0f), ImGui::GetContentRegionAvail().x);
    bool single = false; (void)sim_rows(tb_w, single);
    float fx = tb_org.x, fy = std::round(tb_org.y + (tb_h - ctrl_h) * 0.5f); int rows_used = 1;
    auto flow = [&](float w, float g) { if (!single && fx > tb_org.x + 0.5f && fx + w > tb_org.x + tb_w + 0.5f) { fx = tb_org.x; fy += row_step; ++rows_used; } const ImVec2 p(fx, fy); fx += w + g; return p; };
    auto dot_text = [&](ImVec2 p, ColorRgba dot, const char* txt, ColorRgba fg, FontRole fr) {
        win_dl->AddCircleFilled(ui_ctx_.snap(ImVec2(p.x + dot_r, p.y + ctrl_h * 0.5f)), dot_r, ui::to_imu32(dot), 12);
        ui::draw_text_mid(win_dl, ui_ctx_, fr, 13, p.x + dot_slot, p.y + ctrl_h * 0.5f, fg, txt);
    };

    {
        const ImVec2 p = flow(primary_w, l_gap); ImGui::SetCursorScreenPos(p);
        if (st_ghost) {
            const bool clk = ImGui::InvisibleButton("##AnStatus", ImVec2(st_ghost_w, ctrl_h), ImGuiButtonFlags_EnableNav), hov = ImGui::IsItemHovered();
            if (hov || ImGui::IsItemActive()) { ui::crisp_frame(win_dl, ui_ctx_, p, ImVec2(p.x + st_ghost_w, p.y + ctrl_h), ui::to_imu32(ImGui::IsItemActive() ? t.pressed : t.hover), 0u, ui_ctx_.px(6.0f)); ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ui::studio_tooltip(ui_ctx_, st_tip, "A"); }
            if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, win_dl, p, ImVec2(p.x + st_ghost_w, p.y + ctrl_h), ui_ctx_.px(6.0f));
            dot_text(ImVec2(p.x + ui_ctx_.px(10.0f), p.y), st_dot, st_ghost, hov ? t.text_primary : t.text_secondary, FontRole::Semi);
            if (clk) stop_cap();
        } else if (ui::studio_button(ui_ctx_, "##AnCapture", cap_btn)) { if (opts_.demo_mode) demo_trigger_ps_.reset(); start_cap(); }
    }
    if (st_txt) {
        const ImVec2 p = flow(st_txt_w, l_gap); dot_text(p, st_txt_dot, st_txt, t.text_secondary, FontRole::Sans);
        ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(st_txt_w, ctrl_h));
        if (trig_over && ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, "The triggering event fell out of the retained 8,192-event history");
    }
    {
        ImGui::SetCursorScreenPos(flow(mode_w, l_gap)); int mi = scope_continuous_ ? 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##AnMode", mi, kModes.data(), 2, mode_w, "One-shot: capture once at the trigger \xC2\xB7 Continuous: keep capturing", offline, 28.0f, true) && (mi == 1) != scope_continuous_) {
            if (is_free || is_armed) stop_cap();
            scope_continuous_ = (mi == 1);
        }
    }
    {
        const ImVec2 p = flow(on_sz.x + on_gap + net_w + on_gap + kind_w + (show_bit ? on_gap + bit_lbl_w + bit_w : 0.0f), l_gap);
        float cx = p.x; ui::draw_text_mid(win_dl, ui_ctx_, FontRole::Sans, 13, cx, p.y + ctrl_h * 0.5f, t.text_tertiary, "Trigger on"); cx += on_sz.x + on_gap;
        const int pnet = selected_net_, pkind = selected_kind_;
        ImGui::SetCursorScreenPos(ImVec2(cx, p.y)); (void)ui::studio_combo(ui_ctx_, "##TrigNet", selected_net_, kCanonicalNetItems, static_cast<int>(std::size(kCanonicalNetItems)), net_w, "Trigger source net", false, 28.0f, true); cx += net_w + on_gap;
        ImGui::SetCursorScreenPos(ImVec2(cx, p.y)); (void)ui::studio_combo(ui_ctx_, "##TrigKind", selected_kind_, kKinds, 7, kind_w, "Trigger edge or bus condition", false, 28.0f, true); cx += kind_w + on_gap;
        const bool net_ed = selected_net_ != pnet, kind_ed = selected_kind_ != pkind; bool cfg_ch = net_ed || kind_ed;
        if (show_bit && !net_ed && !kind_ed) {
            ui::draw_text_mid(win_dl, ui_ctx_, FontRole::Sans, 13, cx, p.y + ctrl_h * 0.5f, t.text_tertiary, "bit"); cx += bit_lbl_w; ImGui::SetCursorScreenPos(ImVec2(cx, p.y));
            std::vector<const char*> items; items.reserve(bit_names.size()); for (const auto& n : bit_names) items.push_back(n.c_str());
            int b = sel_bit;
            if (ui::studio_combo(ui_ctx_, "##TrigBit", b, items.data(), static_cast<int>(items.size()), bit_w, "Select single bit for edge trigger (a bus edge watches exactly one bit)", false, 28.0f, true) && b != sel_bit) {
                sel_bit = b; workspace_cfg_.trigger.mask = workspace_cfg_.trigger.expected = 1ULL << static_cast<unsigned>(b); cfg_ch = true;
            }
        }
        if (net_ed || kind_ed) {
            const auto nk = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6)); const unsigned nb = canonical_net_width(selected_net_);
            if (nk == TriggerKind::value_eq) {
                const uint64_t bus = net_bus_mask(nb), cur = workspace_cfg_.trigger.mask;
                // Bug #4 fix: preserve valid custom mask when switching kind without changing net.
                if (net_ed || !cur || (cur & ~bus)) { workspace_cfg_.trigger.mask = bus; workspace_cfg_.trigger.expected &= bus; }
            } else { workspace_cfg_.trigger.mask = trigger_mask_for(nk, nb, net_ed ? 0 : sel_bit, 0ULL); workspace_cfg_.trigger.expected = workspace_cfg_.trigger.mask; }
        }
        if (cfg_ch && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) reconfigure_armed_trigger();
        if (cfg_ch && opts_.demo_mode && demo_armed_) demo_arm_time_ps_ = demo_time_ps_;
    }
    if (show_val) {
        const ImVec2 p = flow(val_w, l_gap); bool vc = false;
        if (net_bits == 1u) {
            ImGui::SetCursorScreenPos(p); const bool clk = ImGui::InvisibleButton("##TrigVal", ImVec2(val_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            if (ImGui::IsItemHovered()) { ui::crisp_frame(win_dl, ui_ctx_, p, ImVec2(p.x + val_w, p.y + ctrl_h), ui::to_imu32(t.hover), 0u, ui_ctx_.px(6.0f)); ui::studio_tooltip(ui_ctx_, "Trigger when the net equals this value (click to flip)"); }
            ui::draw_text_center(win_dl, ui_ctx_, FontRole::MonoBold, 13, ImVec2(p.x + val_w * 0.5f, p.y + ctrl_h * 0.5f), t.text_primary, val_txt);
            if (clk) { workspace_cfg_.trigger.mask = 1ULL; workspace_cfg_.trigger.expected = (workspace_cfg_.trigger.expected & 1ULL) ? 0ULL : 1ULL; vc = true; }
        } else {
            const uint64_t cur = workspace_cfg_.trigger.expected & val_mask;
            ImGui::SetCursorScreenPos(p); if (ui::ghost_icon_button(ui_ctx_, "##TrigValDn", ui::IconId::Minus, "Expected value \xE2\x88\x92 1", nullptr, 28.0f)) { workspace_cfg_.trigger.mask = val_mask; workspace_cfg_.trigger.expected = (cur - 1ULL) & val_mask; vc = true; }
            ui::draw_text_mid(win_dl, ui_ctx_, FontRole::MonoBold, 13, p.x + icon_btn + ui_ctx_.px(6.0f), p.y + ctrl_h * 0.5f, t.text_primary, val_txt);
            ImGui::SetCursorScreenPos(ImVec2(p.x + icon_btn + val_tw + ui_ctx_.px(12.0f), p.y));
            if (ui::ghost_icon_button(ui_ctx_, "##TrigValUp", ui::IconId::Plus, "Expected value + 1", nullptr, 28.0f)) { workspace_cfg_.trigger.mask = val_mask; workspace_cfg_.trigger.expected = (cur + 1ULL) & val_mask; vc = true; }
        }
        if (vc && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) reconfigure_armed_trigger();
    }

    uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
    const uint64_t mid = view_start_ps_ + span / 2ULL;
    char zbuf[16]; std::snprintf(zbuf, sizeof(zbuf), "%d%%", static_cast<int>(std::clamp(std::llround(std::clamp(static_cast<double>(std::max<uint64_t>(base_span_ps_, 1000ULL)) / static_cast<double>(span) * 100.0, 1.0, 99999.0)), 1LL, 99999LL)));
    if (single) fx = tb_org.x + tb_w - right_w;
    const ImVec2 rp = flow(right_w, 0.0f); float rx = rp.x;
    ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnZoomOut", ui::IconId::Minus, "Zoom out the time axis", nullptr, 28.0f)) { const uint64_t ns = (span >= kMaxSpan / 2ULL) ? kMaxSpan : span * 2ULL; set_range(mid > ns / 2ULL ? mid - ns / 2ULL : 0ULL, ns); }
    rx += icon_btn; ui::draw_text_center(win_dl, ui_ctx_, FontRole::Mono, 12, ImVec2(rx + pct_w * 0.5f, rp.y + ctrl_h * 0.5f), t.text_secondary, zbuf); rx += pct_w;
    ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnZoomIn", ui::IconId::Plus, "Zoom in the time axis", nullptr, 28.0f)) { const uint64_t ns = std::max<uint64_t>(1000ULL, span / 2ULL); set_range(mid > ns / 2ULL ? mid - ns / 2ULL : 0ULL, ns); }
    rx += icon_btn + r_gap * 2.0f; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnFit", ui::IconId::Fit, "Fit the waveform (includes the trigger)", "F", 28.0f)) fit_wave();
    rx += icon_btn + r_gap; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnPauseCap", ui::IconId::Pause, analyzer_paused_ ? "Resume the live waveform" : "Hold the current waveform view still", "Shift+Space", 28.0f, analyzer_paused_)) set_analyzer_paused(!analyzer_paused_);
    rx += icon_btn + r_gap; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnClear", ui::IconId::Clear, "Clear captured events", nullptr, 28.0f, false, offline)) {
        if (opts_.demo_mode) { frozen_trigger_ps_.reset(); demo_trigger_ps_.reset(); demo_capture_end_ps_.reset(); demo_events_.clear(); demo_spi_last_levels_.reset(); demo_spi_last_raw_.reset(); demo_armed_ = false; clear_input_markers(); external_dirty_ = true; }
        else if (is_live) {
            if (controls_.command(pack_analyzer_control(AnalyzerSubop::clear))) { if (client_) skip_analyzer_history(client_->region(), analyzer_read_cursor_, analyzer_events_); else { analyzer_events_.clear(); analyzer_read_cursor_.reset(); } clear_input_markers(); frozen_trigger_ps_.reset(); clear_pending_arm(); }
            else fail_queue_full("Command queue full: analyzer clear dropped; retry");
        }
    }

    const float toolbar_h = tb_h + static_cast<float>(rows_used - 1) * row_step;
    ImGui::SetCursorScreenPos(ImVec2(tb_org.x, tb_org.y + toolbar_h));

    struct ChInfo { uint32_t net_id; std::string name; bool is_bus, is_probe; };
    std::vector<ChInfo> channels;
    for (uint32_t nid : select_default_analyzer_lanes(opts_.demo_mode, pmod_cards_.oled_port >= 0, pmod_cards_.acl_port >= 0, has_snapshot_ ? snapshot_.mode : 0u))
        channels.push_back({nid, lane_name_for(nid), nid == kLaneNetSwitches || nid == kLaneNetLeds || nid == kLaneNetButtons, false});
    for (uint32_t nid : probed_pmod_nets_) { const auto* m = find_pmod_pin_meta(nid); channels.push_back({nid, m ? std::string(m->name) : ("Pmod" + std::to_string(nid)), false, true}); }
    const bool live_empty = !opts_.demo_mode && is_live && std::none_of(channels.begin(), channels.end(), [&](const ChInfo& c) { return c.net_id < wave_index_.by_net.size() && !wave_index_.by_net[c.net_id].empty(); });

    const float canvas_w = std::max(ui_ctx_.px(260.0f), ImGui::GetContentRegionAvail().x);
    const float canvas_h = cramped ? std::max(inner_h - toolbar_h, min_wave_h) : std::max(ui_ctx_.px(84.0f), inner_h - toolbar_h);
    const float label_w = ui_ctx_.px(164.0f), wave_w = std::max(ui_ctx_.px(64.0f), canvas_w - label_w), lanes_vp_h = std::max(ui_ctx_.px(48.0f), canvas_h - ruler_h);
    const ImVec2 p0 = ImGui::GetCursorScreenPos(); const float x_start = p0.x + label_w, y_lanes = p0.y + ruler_h;
    const ImGuiIO& io = ImGui::GetIO();

    win_dl->AddRectFilled(ImVec2(x_start, p0.y), ImVec2(p0.x + canvas_w, p0.y + canvas_h), ui::to_imu32(t.well));
    ui::crisp_vline(win_dl, ui_ctx_, x_start, p0.y, p0.y + canvas_h, ui::to_imu32(t.hairline));

    span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
    const uint64_t tick_step = std::max<uint64_t>(1ULL, std::max<uint64_t>(compute_nice_tick_step(span, wave_w, ui_ctx_.px(108.0f)), span / 256ULL));
    std::vector<std::pair<float, uint64_t>> ticks;
    const uint64_t rem = view_start_ps_ % tick_step, add = rem ? (tick_step - rem) : 0ULL;
    if (view_end_ps_ >= view_start_ps_ && add <= kMaxU64 - view_start_ps_) {
        for (uint64_t tk = view_start_ps_ + add; tk <= view_end_ps_;) {
            const float tx = x_start + static_cast<float>(static_cast<double>(tk - view_start_ps_) / static_cast<double>(span)) * wave_w;
            if (tx >= x_start && tx <= x_start + wave_w - ui_ctx_.px(2.0f)) ticks.emplace_back(tx, tk);
            if (view_end_ps_ - tk < tick_step) break;
            tk += tick_step;
        }
    }
    {
        ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12);
        const std::string wl = format_time_ps(span) + " window";
        win_dl->AddText(ui_ctx_.snap(ImVec2(p0.x + ui_ctx_.px(4.0f), p0.y + (ruler_h - ImGui::CalcTextSize(wl.c_str()).y) * 0.5f)), ui::to_imu32(t.text_tertiary), wl.c_str());
        for (const auto& [tx, tk] : ticks) {
            win_dl->AddLine(ImVec2(std::round(tx), y_lanes - ui_ctx_.px(4.0f)), ImVec2(std::round(tx), y_lanes), ui::to_imu32(t.text_tertiary, 0.60f), 1.0f);
            const std::string tl = format_time_ps(tk); const ImVec2 ts = ImGui::CalcTextSize(tl.c_str());
            if (tx + ts.x + ui_ctx_.px(5.0f) <= p0.x + canvas_w - ui_ctx_.px(4.0f)) win_dl->AddText(ui_ctx_.snap(ImVec2(tx + ui_ctx_.px(3.0f), p0.y + (ruler_h - ts.y) * 0.5f)), ui::to_imu32(t.text_tertiary), tl.c_str());
        }
    }
    ui::crisp_hline(win_dl, ui_ctx_, x_start, p0.x + canvas_w, y_lanes, ui::to_imu32(t.hairline));

    const float lane_h = std::clamp(std::floor((lanes_vp_h - ui_ctx_.px(10.0f)) / static_cast<float>(std::max<std::size_t>(1u, channels.size()))), lane_min_h, lane_max_h);
    const float total_lanes_h = lane_h * static_cast<float>(channels.size());
    scope_content_h_pt_ = (toolbar_h + ruler_h + lane_max_h * static_cast<float>(channels.size()) + ui_ctx_.px(48.0f)) / std::max(0.01f, ui_ctx_.px(1.0f));

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 1.0f, y_lanes + 1.0f)); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool wheel_handled = false; std::optional<uint32_t> unprobe_req;
    if (ImGui::BeginChild("##WaveLanesScroll", ImVec2(canvas_w - 2.0f, std::max(ui_ctx_.px(32.0f), lanes_vp_h - 2.0f)), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList(); const ImVec2 l0 = ImGui::GetCursorScreenPos();
        const float lx0 = l0.x + label_w - 1.0f, lw = std::max(ui_ctx_.px(48.0f), (canvas_w - 2.0f) - (label_w - 1.0f));
        ImGui::SetCursorScreenPos(ImVec2(lx0, l0.y)); ImGui::InvisibleButton("##WaveTrackInteract", ImVec2(lw, total_lanes_h), ImGuiButtonFlags_MouseButtonLeft);
        const bool whov = ImGui::IsItemHovered(), wact = ImGui::IsItemActive();

        std::optional<uint32_t> next_hov;
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && io.MousePos.x >= l0.x && io.MousePos.x <= l0.x + canvas_w - 2.0f) {
            if (const float rel_y = io.MousePos.y - l0.y; rel_y >= 0.0f && lane_h > 0.0f)
                if (const auto idx = static_cast<std::size_t>(rel_y / lane_h); idx < channels.size()) next_hov = channels[idx].net_id;
        }
        if (next_hov != hovered_analyzer_net_) { hovered_analyzer_net_ = next_hov; external_dirty_ = true; }
        if (whov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) fit_waveform_requested_ = external_dirty_ = true;
        if (std::abs(io.MouseWheel) > 1e-4f) {
            if (whov) {
                const double u = std::clamp(static_cast<double>(io.MousePos.x - lx0) / static_cast<double>(lw), 0.0, 1.0);
                const uint64_t anc = view_start_ps_ + static_cast<uint64_t>(u * static_cast<double>(span));
                const uint64_t nsp = std::clamp<uint64_t>(static_cast<uint64_t>(std::llround(static_cast<double>(span) * (io.MouseWheel > 0.0f ? 0.72 : 1.38))), 1000ULL, kMaxSpan);
                const uint64_t lp = static_cast<uint64_t>(u * static_cast<double>(nsp));
                pending_view_range_ = {anc > lp ? anc - lp : 0ULL, nsp}; external_dirty_ = wheel_handled = true;
            } else if (ImGui::IsWindowHovered() && ImGui::GetScrollMaxY() > 0.0f) { ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - io.MouseWheel * ui_ctx_.px(36.0f), 0.0f, ImGui::GetScrollMaxY())); external_dirty_ = wheel_handled = true; }
        }
        if (wact && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            const double raw = -static_cast<double>(io.MouseDelta.x) * (static_cast<double>(span) / static_cast<double>(lw));
            const double d = std::isfinite(raw) ? std::clamp(raw, -static_cast<double>(kMaxSpan), static_cast<double>(kMaxSpan)) : 0.0;
            const uint64_t sh = static_cast<uint64_t>(std::llround(std::abs(d)));
            const uint64_t ns = (d < 0.0) ? (view_start_ps_ > sh ? view_start_ps_ - sh : 0ULL) : (sh >= (kMaxU64 - span) - std::min(view_start_ps_, kMaxU64 - span) ? (kMaxU64 - span) : view_start_ps_ + sh);
            pending_view_range_ = {ns, span}; external_dirty_ = true;
        }

        const bool xhair = whov && io.MousePos.x >= lx0 && io.MousePos.x <= lx0 + lw;
        const float xhx = xhair ? std::clamp(io.MousePos.x, lx0, lx0 + lw) : 0.0f;
        uint64_t probe_ps = view_start_ps_ + static_cast<uint64_t>((xhair ? std::clamp(static_cast<double>(xhx - lx0) / static_cast<double>(lw), 0.0, 1.0) : 1.0) * static_cast<double>(span));
        if (!xhair) probe_ps = std::min(probe_ps, scope_now_ps);

        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const float ly0 = l0.y + static_cast<float>(ch) * lane_h, ly1 = ly0 + lane_h;
            const bool bm = matches_board_highlight(channels[ch].net_id), sh = hovered_analyzer_net_ && *hovered_analyzer_net_ == channels[ch].net_id;
            if (bm || sh) {
                dl->AddRectFilled(ImVec2(l0.x, ly0), ImVec2(l0.x + canvas_w - 2.0f, ly1), ui::to_imu32(t.signal, bm ? (t.is_dark ? 0.12f : 0.10f) : (t.is_dark ? 0.06f : 0.05f)));
                dl->AddRectFilled(ImVec2(l0.x, ly0), ImVec2(l0.x + ui_ctx_.px(2.0f), ly1), ui::to_imu32(t.signal, bm ? 0.96f : 0.72f));
            }
        }
        const ImU32 grid_c = ui::to_imu32(t.text_primary, 0.06f);
        for (const auto& [tx, tk] : ticks) { (void)tk; ui::crisp_vline(dl, ui_ctx_, tx, l0.y, l0.y + total_lanes_h, grid_c); }

        const uint32_t cols = static_cast<uint32_t>(std::clamp(lw, 16.0f, 1024.0f)); const float stroke = ui_ctx_.px(2.0f);
        struct ProbeRes { uint64_t bits{0}, xm{0}, zm{0}; bool found{false}; };
        auto probe_net = [&](uint32_t nid, uint64_t at_ps) -> ProbeRes {
            if (at_ps > scope_now_ps) return {};
            if (opts_.demo_mode && nid == kLaneNetClk) return {demo_clock_level(at_ps) ? 1ULL : 0ULL, 0, 0, true};
            if (nid >= wave_index_.by_net.size()) return {};
            const auto& idxs = wave_index_.by_net[nid];
            const auto it = std::upper_bound(idxs.begin(), idxs.end(), at_ps, [&](uint64_t tp, uint32_t ei) { return tp < events[ei].time_ps; });
            if (it == idxs.begin()) return {};
            const auto& e = events[*std::prev(it)]; return {e.value.bits, e.value.x, e.value.z, true};
        };
        auto x_of = [&](uint64_t tp) { return lx0 + static_cast<float>(std::clamp(tp <= view_start_ps_ ? 0.0 : static_cast<double>(tp - view_start_ps_) / static_cast<double>(span), 0.0, 1.0)) * lw; };

        std::optional<std::pair<float, float>> scroll_tgt; const float name_r = lx0 - ui_ctx_.px(8.0f);
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const auto& info = channels[ch]; const float ry0 = l0.y + static_cast<float>(ch) * lane_h, ry1 = ry0 + lane_h, y_mid = (ry0 + ry1) * 0.5f;
            const float lpad = std::max(ui_ctx_.px(6.0f), lane_h * 0.17f), y_hi = ry0 + lpad, y_lo = ry1 - lpad;
            const bool is_clk = info.net_id == kLaneNetClk;
            if (info.is_probe && scroll_to_probed_net_ && info.net_id == *scroll_to_probed_net_) scroll_tgt = {static_cast<float>(ch) * lane_h, static_cast<float>(ch + 1u) * lane_h};

            const bool pir = info.is_probe && info.net_id >= kPmodBaseNetId && info.net_id < kPmodBaseNetId + kPmodPinCount;
            const bool has_flt = info.is_probe && (sin.has_pmod_visual && pir ? (sin.pmod_pins[info.net_id - kPmodBaseNetId].fault != PmodPinFault::kNone) : (is_live && ((analyzer_status_.active_fault_mask & (1ULL << info.net_id)) != 0ULL)));
            const ColorRgba lcol = has_flt ? t.fault : (is_clk ? t.text_secondary : (info.is_bus ? t.signal : t.live)); const ImU32 wcol = ui::to_imu32(lcol);

            float lx_txt = l0.x + ui_ctx_.px(4.0f);
            if (info.is_probe) { dl->AddCircleFilled(ui_ctx_.snap(ImVec2(l0.x + ui_ctx_.px(7.0f), y_mid)), ui_ctx_.px(3.0f), ui::to_imu32(has_flt ? t.fault : t.signal), 12); lx_txt = l0.x + ui_ctx_.px(14.0f); }
            const float lbl_w_px = ui::draw_text_mid(dl, ui_ctx_, FontRole::Mono, 14, lx_txt, y_mid, info.is_probe ? t.text_primary : t.text_secondary, info.name.c_str()).x;
            if (has_flt) ui::draw_text_mid(dl, ui_ctx_, FontRole::MonoBold, 12, lx_txt + lbl_w_px + ui_ctx_.px(6.0f), y_mid, t.fault, "FLT");

            float val_r = name_r;
            if (info.is_probe) {
                const float bsz = ui_ctx_.px(20.0f); const ImVec2 bx0 = ui_ctx_.snap(ImVec2(name_r - bsz + ui_ctx_.px(4.0f), y_mid - bsz * 0.5f)), bx1(bx0.x + bsz, bx0.y + bsz);
                ImGui::SetCursorScreenPos(bx0); ImGui::PushID(static_cast<int>(1000u + info.net_id));
                const bool clk = ImGui::InvisibleButton("##UnprobePin", ImVec2(bsz, bsz), ImGuiButtonFlags_EnableNav), rh = ImGui::IsItemHovered(), rf = ui::show_keyboard_focus_ring(); ImGui::PopID();
                if (rh) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); dl->AddRectFilled(bx0, bx1, ui::to_imu32(t.hover), ui_ctx_.px(4.0f)); ui::studio_tooltip(ui_ctx_, "Remove pin probe"); }
                if (rf) ui::draw_focus_ring(ui_ctx_, dl, bx0, bx1, ui_ctx_.px(4.0f));
                ui::draw_text_center(dl, ui_ctx_, FontRole::Mono, 14, ImVec2(bx0.x + bsz * 0.5f, bx0.y + bsz * 0.5f), rh ? t.text_primary : t.text_tertiary, "\xC3\x97");
                if (clk) unprobe_req = info.net_id;
                val_r = bx0.x - ui_ctx_.px(4.0f);
            }

            const ProbeRes pr = probe_net(info.net_id, probe_ps); char vt[12]{}; ColorRgba vfg = t.text_secondary; const uint64_t lmask = info.is_bus ? 0xFFULL : 1ULL;
            if (!pr.found) { std::snprintf(vt, sizeof(vt), "\xE2\x80\x94"); vfg = t.text_tertiary; }
            else if (pr.xm & lmask) { std::snprintf(vt, sizeof(vt), info.is_bus ? "0xXX" : "X"); vfg = t.warn; }
            else if (pr.zm & lmask) { std::snprintf(vt, sizeof(vt), info.is_bus ? "0xZZ" : "Z"); vfg = t.text_tertiary; }
            else if (info.is_bus) { std::snprintf(vt, sizeof(vt), "0x%02X", static_cast<unsigned>(pr.bits & 0xFFu)); vfg = t.text_primary; }
            else { const bool one = (pr.bits & 1ULL) != 0ULL; std::snprintf(vt, sizeof(vt), "%c", one ? '1' : '0'); vfg = is_clk ? t.text_secondary : (one ? t.live : t.text_secondary); }
            if (has_flt && pr.found) vfg = t.fault;
            ui::draw_text_mid(dl, ui_ctx_, FontRole::Mono, 14, val_r - ui::text_size(ui_ctx_, FontRole::Mono, 14, vt).x, y_mid, vfg, vt);

            if (opts_.demo_mode && is_clk) {
                const uint64_t a_ps = view_start_ps_, b_ps = std::min(view_end_ps_, scope_now_ps);
                if (b_ps < view_end_ps_) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(x_of(std::max(b_ps, a_ps)), y_hi), ImVec2(lx0 + lw, y_lo));
                if (b_ps > a_ps) {
                    const float xa = x_of(a_ps), xb = x_of(b_ps);
                    if (demo_clock_edges_between(a_ps, b_ps) > 2u * static_cast<uint64_t>(cols)) {
                        dl->AddRectFilled(ImVec2(xa, y_hi), ImVec2(xb, y_lo), ui::to_imu32(lcol, 0.22f)); dl->AddLine(ImVec2(xa, y_hi), ImVec2(xb, y_hi), wcol, 1.0f); dl->AddLine(ImVec2(xa, y_lo), ImVec2(xb, y_lo), wcol, 1.0f);
                    } else {
                        constexpr uint64_t half = kStudioCyclePs / 2u; uint64_t tc = a_ps; bool lv = demo_clock_level(a_ps); float xp = xa;
                        while (tc < b_ps) {
                            const uint64_t ne = (tc / half + 1u) * half, se = std::min(ne, b_ps); const float xe = x_of(se), yv = lv ? y_hi : y_lo;
                            dl->AddLine(ImVec2(xp, yv), ImVec2(xe, yv), wcol, stroke);
                            if (se == ne && se < b_ps) { dl->AddLine(ImVec2(xe, y_hi), ImVec2(xe, y_lo), wcol, stroke); lv = !lv; }
                            xp = xe; tc = se;
                        }
                    }
                }
            } else {
                auto cit = std::find_if(wave_cache_.begin(), wave_cache_.end(), [&](const CachedChannelWave& c) { return c.net_id == info.net_id; });
                if (cit == wave_cache_.end()) { wave_cache_.push_back({info.net_id, 0, 0, 0, 0, std::nullopt, {}, {}, std::nullopt, false}); cit = std::prev(wave_cache_.end()); }
                if (cit->view_start != view_start_ps_ || cit->view_end != view_end_ps_ || cit->cols != cols || cit->trig_ps != trig_now || (info.is_bus && cit->scope_now != scope_now_ps)) {
                    cit->view_start = view_start_ps_; cit->view_end = view_end_ps_; cit->scope_now = scope_now_ps; cit->cols = cols; cit->trig_ps = trig_now;
                    if (info.is_bus) {
                        cit->bus.clear(); cit->first_in_view.reset(); cit->has_init = false;
                        if (info.net_id < wave_index_.by_net.size()) {
                            const auto& idxs = wave_index_.by_net[info.net_id];
                            auto it = std::upper_bound(idxs.begin(), idxs.end(), view_start_ps_, [&](uint64_t tp, uint32_t ei) { return tp < events[ei].time_ps; });
                            uint8_t cv = 0, cx = 0, cz = 0; uint64_t ss = view_start_ps_; bool le = false;
                            if (it != idxs.begin()) { const auto& e = events[*std::prev(it)]; cv = static_cast<uint8_t>(e.value.bits & 0xFFu); cx = static_cast<uint8_t>(e.value.x & 0xFFu); cz = static_cast<uint8_t>(e.value.z & 0xFFu); cit->has_init = true; }
                            for (; it != idxs.end() && events[*it].time_ps < view_end_ps_; ++it) {
                                const auto& e = events[*it]; const auto ev_v = static_cast<uint8_t>(e.value.bits & 0xFFu), ev_x = static_cast<uint8_t>(e.value.x & 0xFFu), ev_z = static_cast<uint8_t>(e.value.z & 0xFFu);
                                if (!cit->has_init) cit->first_in_view = e.time_ps;
                                if (ev_v != cv || ev_x != cx || ev_z != cz || !cit->has_init) { if (cit->has_init && e.time_ps > ss) cit->bus.push_back({ss, e.time_ps, cv, cx, cz, le, true}); cv = ev_v; cx = ev_x; cz = ev_z; le = cit->has_init; cit->has_init = true; ss = e.time_ps; }
                            }
                            if (const uint64_t bend = std::min(view_end_ps_, scope_now_ps); cit->has_init && bend > ss) cit->bus.push_back({ss, bend, cv, cx, cz, le, false});
                        }
                    } else cit->pyr = vzlab::bench::build_waveform_pyramid(vzlab::bench::build_channel_waveform(events, info.net_id, 0u, view_start_ps_, view_end_ps_, cols, trig_now), 3);
                }
                if (info.is_bus) {
                    const uint64_t bend = std::min(view_end_ps_, scope_now_ps);
                    if (!cit->has_init) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx0, y_hi), ImVec2(lx0 + lw, y_lo));
                    else {
                        if (cit->first_in_view) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx0, y_hi), ImVec2(x_of(*cit->first_in_view), y_lo));
                        if (bend < view_end_ps_) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(x_of(std::max(bend, view_start_ps_)), y_hi), ImVec2(lx0 + lw, y_lo));
                    }
                    const float msl = ui_ctx_.px(6.0f); ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 14);
                    for (const auto& sg : cit->bus) {
                        const float sx0 = x_of(sg.t0), sx1 = x_of(sg.t1), sw = sx1 - sx0; const ColorRgba sc = sg.x_m ? t.warn : (sg.z_m ? t.text_tertiary : lcol); const ImU32 ec = ui::to_imu32(sc, 0.85f);
                        if (sw < 1.0f) { dl->AddLine(ImVec2(sx0, y_hi), ImVec2(sx0, y_lo), ec, 1.0f); continue; }
                        const float sl = sg.left_edge ? std::min(msl, sw * 0.35f) : 0.0f, sr = sg.right_edge ? std::min(msl, sw * 0.35f) : 0.0f;
                        const ImVec2 hex[6]{{sx0, y_mid}, {sx0 + sl, y_hi}, {sx1 - sr, y_hi}, {sx1, y_mid}, {sx1 - sr, y_lo}, {sx0 + sl, y_lo}};
                        dl->AddConvexPolyFilled(hex, 6, ui::to_imu32(sc, t.is_dark ? 0.16f : 0.12f)); dl->AddPolyline(hex, 6, ec, ImDrawFlags_Closed, ui_ctx_.px(1.5f));
                        char fh[8], sh[6];
                        if (sg.x_m) { std::snprintf(fh, sizeof(fh), "0xXX"); std::snprintf(sh, sizeof(sh), "XX"); }
                        else if (sg.z_m) { std::snprintf(fh, sizeof(fh), "0xZZ"); std::snprintf(sh, sizeof(sh), "ZZ"); }
                        else { std::snprintf(fh, sizeof(fh), "0x%02X", sg.val); std::snprintf(sh, sizeof(sh), "%02X", sg.val); }
                        const float iw = sw - sl - sr - ui_ctx_.px(8.0f); const ImVec2 fs = ImGui::CalcTextSize(fh), ss = ImGui::CalcTextSize(sh);
                        if (const char* lbl = iw >= fs.x ? fh : (iw >= ss.x ? sh : nullptr)) { const ImVec2 ds = (lbl == fh) ? fs : ss; dl->AddText(ui_ctx_.snap(ImVec2(sx0 + sl + (sw - sl - sr - ds.x) * 0.5f, y_mid - ds.y * 0.5f)), ui::to_imu32(t.text_primary), lbl); }
                    }
                } else {
                    const auto& wave = cit->pyr[(span > 1'000'000ULL && cit->pyr.size() > 2u) ? 2u : ((span > 100'000ULL && cit->pyr.size() > 1u) ? 1u : 0u)];
                    const std::size_t nc = wave.columns.size(); const float cw = nc ? (lw / static_cast<float>(nc)) : lw;
                    const std::optional<uint64_t> first_ps = (info.net_id < wave_index_.by_net.size() && !wave_index_.by_net[info.net_id].empty()) ? std::make_optional(events[wave_index_.by_net[info.net_id].front()].time_ps) : std::nullopt;
                    const double uf = first_ps ? view_fraction_at(*first_ps, view_start_ps_, view_end_ps_) : 1.0, un = std::max(uf, view_fraction_at(scope_now_ps, view_start_ps_, view_end_ps_));
                    const float wx0 = lx0 + static_cast<float>(uf) * lw, wx1 = lx0 + static_cast<float>(un) * lw;
                    if (wx0 > lx0) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx0, y_hi), ImVec2(wx0, y_lo));
                    if (wx1 < lx0 + lw) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(wx1, y_hi), ImVec2(lx0 + lw, y_lo));
                    if (wx1 > wx0) {
                        const ImU32 df = ui::to_imu32(lcol, 0.22f), xc = ui::to_imu32(t.warn, 0.72f), zc = ui::to_imu32(t.text_tertiary);
                        dl->PushClipRect(ImVec2(wx0, ry0), ImVec2(wx1, ry1), true);
                        for (std::size_t k = 0; k < nc; ++k) {
                            const float x0 = lx0 + static_cast<float>(k) * cw, x1 = x0 + cw; if (x1 <= wx0 || x0 >= wx1) continue;
                            const auto& c = wave.columns[k];
                            if (c.transition_count > 1u) { dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), df); dl->AddLine(ImVec2(x0, y_hi), ImVec2(x1, y_hi), wcol); dl->AddLine(ImVec2(x0, y_lo), ImVec2(x1, y_lo), wcol); }
                            else if (c.state_mask & 0x04u) dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), xc);
                            else if ((c.state_mask & 0x08u) || c.first_state == trace::BitState::z) dl->AddLine(ImVec2(x0, y_mid), ImVec2(x1, y_mid), zc, stroke);
                            else if (c.transition_count == 0u) { const float yv = c.first_state == trace::BitState::one ? y_hi : y_lo; dl->AddLine(ImVec2(x0, yv), ImVec2(x1, yv), wcol, stroke); }
                            else { const float y0 = c.first_state == trace::BitState::one ? y_hi : y_lo, y1 = c.last_state == trace::BitState::one ? y_hi : y_lo, xm = (x0 + x1) * 0.5f; dl->AddLine(ImVec2(x0, y0), ImVec2(xm, y0), wcol, stroke); dl->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), wcol, stroke); dl->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), wcol, stroke); }
                        }
                        dl->PopClipRect();
                    }
                }
            }
        }

        if (trig_now && !trig_over && *trig_now >= view_start_ps_ && *trig_now <= view_end_ps_) {
            const float tx = ui_ctx_.snap(x_of(*trig_now)); dl->AddLine(ImVec2(tx, l0.y), ImVec2(tx, l0.y + total_lanes_h), ui::to_imu32(t.warn, 0.90f), stroke);
        }
        if (!input_markers_.empty() && span > 0u) {
            const float lh = ui_ctx_.px(17.0f); std::array<float, 2> row_end{-1e9f, -1e9f}; const auto& led_idxs = wave_index_.by_net[18u];
            ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 12);
            for (std::size_t mi = 0; mi < input_markers_.size(); ++mi) {
                const auto& mk = input_markers_[mi]; if (mk.time_ps < view_start_ps_ || mk.time_ps > view_start_ps_ + span) continue;
                const float mx = std::round(x_of(mk.time_ps)); dl->AddLine(ImVec2(mx, l0.y), ImVec2(mx, l0.y + total_lanes_h), ui::to_imu32(t.signal, 0.70f), ui_ctx_.px(1.0f));
                const uint64_t lim = (mi + 1u < input_markers_.size()) ? input_markers_[mi + 1u].time_ps : kMaxU64; std::string txt = mk.label;
                auto lit = std::lower_bound(led_idxs.begin(), led_idxs.end(), mk.time_ps, [&](uint32_t ei, uint64_t tp) { return events[ei].time_ps < tp; });
                if (lit != led_idxs.end()) {
                    const bool had_p = (lit != led_idxs.begin()); const uint64_t prev_b = had_p ? events[*std::prev(lit)].value.bits : 0ULL;
                    for (; lit != led_idxs.end() && events[*lit].time_ps < lim; ++lit) if (!had_p || events[*lit].value.bits != prev_b) { txt += " \xC2\xB7 LD " + format_effect_delta(events[*lit].time_ps - mk.time_ps); break; }
                }
                const ImVec2 tsz = ImGui::CalcTextSize(txt.c_str()); const float blw = tsz.x + ui_ctx_.px(10.0f), bx0 = std::min(mx + ui_ctx_.px(3.0f), lx0 + lw - blw - ui_ctx_.px(2.0f));
                const int row = (bx0 > row_end[0] + ui_ctx_.px(4.0f)) ? 0 : (bx0 > row_end[1] + ui_ctx_.px(4.0f) ? 1 : -1);
                if (row < 0 || bx0 < lx0) continue;
                row_end[static_cast<std::size_t>(row)] = bx0 + blw;
                const float by0 = l0.y + ui_ctx_.px(3.0f) + static_cast<float>(row) * (lh + ui_ctx_.px(2.0f));
                dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + blw, by0 + lh), ui::to_imu32(t.raised, 0.94f), ui_ctx_.px(4.0f));
                dl->AddText(ui_ctx_.snap(ImVec2(bx0 + ui_ctx_.px(5.0f), by0 + (lh - tsz.y) * 0.5f)), ui::to_imu32(t.text_primary), txt.c_str());
            }
        }
        if (xhair) {
            ui::crisp_vline(dl, ui_ctx_, xhx, l0.y, l0.y + total_lanes_h, ui::to_imu32(t.text_primary, 0.45f));
            const std::string pt = format_time_ps(probe_ps); const ImVec2 ps = ui::text_size(ui_ctx_, FontRole::Mono, 12, pt.c_str());
            const float pw = ps.x + ui_ctx_.px(12.0f), ph = ruler_h - ui_ctx_.px(6.0f), px0 = std::clamp(xhx - pw * 0.5f, x_start + ui_ctx_.px(2.0f), std::max(x_start + ui_ctx_.px(2.0f), x_start + wave_w - pw - ui_ctx_.px(2.0f))), py0 = p0.y + ui_ctx_.px(3.0f);
            win_dl->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), ui::to_imu32(t.raised), ui_ctx_.px(4.0f));
            ui::draw_text_center(win_dl, ui_ctx_, FontRole::Mono, 12, ImVec2(px0 + pw * 0.5f, py0 + ph * 0.5f), t.text_primary, pt.c_str());
        }
        if (live_empty && !offline) {
            const std::string head = is_armed ? "Waiting for the trigger" : (is_free ? "Recording" : "Nothing recorded yet");
            const std::string next = is_armed ? ("Recording starts when " + (show_bit ? bit_names[static_cast<std::size_t>(sel_bit)] : std::string(kCanonicalNetItems[std::clamp(selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1)])) + (cur_kind == TriggerKind::rising_edge ? " switches on." : cur_kind == TriggerKind::falling_edge ? " switches off." : " meets the condition above."))
                : (is_free ? "Signals appear here as soon as one of them changes." : (need_trig ? "Choose what to trigger on, or switch One-shot to Continuous." : "Press Capture to start recording."));
            const ImVec2 hsz = ui::text_size(ui_ctx_, FontRole::Semi, 15, head.c_str()), nsz = ui::text_size(ui_ctx_, FontRole::Sans, 13, next.c_str());
            const float px = ui_ctx_.px(20.0f), py = ui_ctx_.px(14.0f), gap = ui_ctx_.px(4.0f), bw = std::max(hsz.x, nsz.x) + px * 2.0f, bh = hsz.y + gap + nsz.y + py * 2.0f;
            if (bw <= lw && bh <= total_lanes_h) {
                const float mid_x = lx0 + lw * 0.5f; const ImVec2 a = ui_ctx_.snap(ImVec2(mid_x - bw * 0.5f, l0.y + (total_lanes_h - bh) * 0.5f));
                dl->AddRectFilled(a, ImVec2(a.x + bw, a.y + bh), ui::to_imu32(t.raised), ui_ctx_.px(8.0f));
                ui::draw_text(dl, ui_ctx_, FontRole::Semi, 15, ImVec2(mid_x - hsz.x * 0.5f, a.y + py), t.text_primary, head.c_str());
                ui::draw_text(dl, ui_ctx_, FontRole::Sans, 13, ImVec2(mid_x - nsz.x * 0.5f, a.y + py + hsz.y + gap), t.text_secondary, next.c_str());
            }
        }
        const float dy0 = std::max(l0.y + total_lanes_h, ImGui::GetWindowPos().y), dy1 = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
        if (dy1 - dy0 > ui_ctx_.px(60.0f)) {
            const char* cue = "Right-click any pin on the board to probe it";
            if (ui::text_size(ui_ctx_, FontRole::Sans, 13, cue).x <= lw - ui_ctx_.px(16.0f)) ui::draw_text_center(dl, ui_ctx_, FontRole::Sans, 13, ImVec2(lx0 + lw * 0.5f, (dy0 + dy1) * 0.5f), t.text_tertiary, cue);
        }
        ImGui::SetCursorScreenPos(l0); ImGui::Dummy(ImVec2(canvas_w - 2.0f, total_lanes_h));
        if (scroll_to_probed_net_) {
            if (!scroll_tgt) scroll_to_probed_net_.reset();
            else {
                const float vh = ImGui::GetWindowHeight(), sy = ImGui::GetScrollY(), sm = ImGui::GetScrollMaxY(), need = std::max(0.0f, total_lanes_h - vh), tgt = std::max(0.0f, scroll_tgt->second - vh);
                if (scroll_tgt->second <= vh) { if (sy > scroll_tgt->first) ImGui::SetScrollY(scroll_tgt->first); scroll_to_probed_net_.reset(); }
                else if (sm + 0.5f < std::min(tgt, need)) { ImGui::SetScrollY(sm); external_dirty_ = true; }
                else { if (scroll_tgt->first < sy) ImGui::SetScrollY(std::clamp(scroll_tgt->first, 0.0f, sm)); else if (scroll_tgt->second > sy + vh) ImGui::SetScrollY(std::clamp(tgt, 0.0f, sm)); scroll_to_probed_net_.reset(); }
            }
        }
    }
    ImGui::EndChild(); ImGui::PopStyleVar(1);
    if (unprobe_req) toggle_probe_net(*unprobe_req);
    if (cramped) {
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + canvas_h)); ImGui::Dummy(ImVec2(canvas_w, 0.0f));
        if (!wheel_handled && std::abs(io.MouseWheel) > 1e-4f && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetScrollMaxY() > 0.0f) {
            ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - io.MouseWheel * ui_ctx_.px(36.0f), 0.0f, ImGui::GetScrollMaxY())); external_dirty_ = true;
        }
    }
}

// ============================================================================
// Right Inspector Drawer (Board, Pmod, Protocols, Faults & Workspace)
// ============================================================================
void Bench3dApp::draw_right_drawer(const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ui::ScopedWindow win("##RightInspector", ImVec2(r.x, r.y), ImVec2(r.w, r.h), ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(12.0f)), 0.0f, -1.0f, t.chrome);
    ImDrawList* rdl = ImGui::GetWindowDrawList(); ui::crisp_vline(rdl, ui_ctx_, r.x, r.y, r.y + r.h, ui::to_imu32(t.hairline));
    static constexpr std::array<const char*, 4> kTabs{"Board", "Pmod", "Protocols", "Faults"};
    static constexpr std::array<const char*, 4> kTips{"Board I/O, Push Buttons & Telemetry", "Pmod OLED Display & ADXL345 Tilt Sensor", "Live SPI, I2C & UART Protocol Decoders", "Pin Fault Injection & Workspace Presets"};
    static constexpr std::array<const char*, 4> kIds{"##InspTabOverview", "##InspTabPmod", "##InspTabProtocols", "##InspTabFaults"};
    const float aw = ImGui::GetContentRegionAvail().x; float tpad = 12.0f;
    while (tpad > 4.0f && ui::studio_segments_width(ui_ctx_, kTabs.data(), 4, tpad) > aw) tpad -= 1.0f;
    const ImVec2 tp = ImGui::GetCursorScreenPos(); const float th = ui_ctx_.px(36.0f);
    ImGui::SetCursorScreenPos(ImVec2(tp.x - ui_ctx_.px(tpad), tp.y));
    if (const int c = ui::studio_segments(ui_ctx_, "##RightTabs", kTabs.data(), 4, active_right_tab_, ui::SegStyle::Underline, tp.y - ui_ctx_.px(4.0f), tp.y + th, ui_ctx_.px(2.0f), tpad, kTips.data()); c >= 0) active_right_tab_ = c;
    ui::crisp_hline(rdl, ui_ctx_, r.x, r.x + r.w, tp.y + th, ui::to_imu32(t.hairline));
    ImGui::SetCursorScreenPos(ImVec2(tp.x, tp.y + th + ui_ctx_.px(8.0f)));
    const int tab = std::clamp(active_right_tab_, 0, 3);
    if (ImGui::BeginChild(kIds[static_cast<std::size_t>(tab)], ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
        if (tab == 0) draw_tab_inspector(sin); else if (tab == 1) draw_tab_pmod(); else if (tab == 2) draw_tab_decoders(); else draw_tab_faults_ws();
    }
    ImGui::EndChild();
}

void Bench3dApp::draw_inspector_board_io(const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme; ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::section_label(ui_ctx_, "Switches and LEDs");
    {
        ui::ScopedCard card(ui_ctx_, "##CardBoardIo");
        const bool led_flt = (sin.fault_mask_64 & (1ULL << 18u)) != 0u;
        const float gw = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width); const bool two = gw < 8.0f * ui_ctx_.px(31.0f);
        const int cpr = two ? 4 : 8; const float cw = gw / static_cast<float>(cpr), rh = ui_ctx_.px(116.0f), rg = ui_ctx_.px(10.0f);
        const ImVec2 org = ImGui::GetCursorScreenPos();
        if (two) ui::crisp_hline(dl, ui_ctx_, org.x, org.x + gw, std::round(org.y + rh + rg * 0.5f), ui::to_imu32(t.hairline));
        for (int idx = 0; idx < 8; ++idx) {
            const int b = 7 - idx; const auto bi = static_cast<std::size_t>(b);
            const float cx = org.x + static_cast<float>(idx % cpr) * cw, yl = org.y + static_cast<float>(idx / cpr) * (rh + rg);
            const bool ix = ((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & (1u << b)) != 0u, iz = ((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & (1u << b)) != 0u;
            const bool iflt = sin.has_visual_state ? ((sin.led_fault_mask & (1u << b)) != 0u) : led_flt, son = ((sin.switches_val >> b) & 1u) != 0u;
            const float pwm = sin.has_visual_state ? std::clamp(sin.led_duty[bi], 0.0f, 1.0f) : -1.0f;
            const bool lon = sin.has_visual_state ? (pwm > 0.01f) : (((sin.leds_val >> b) & 1u) != 0u);
            char ll[8], sl[8], sid[16], lsb[16], tip[112];
            std::snprintf(ll, sizeof(ll), "LD%d", b); std::snprintf(sl, sizeof(sl), "SW%d", b); std::snprintf(sid, sizeof(sid), "##VSw%d", b);
            format_led_status(lsb, sizeof(lsb), true, ix, iz, sin.has_visual_state, pwm, lon);
            std::snprintf(tip, sizeof(tip), "SW%d \xC2\xB7 pin %s \xC2\xB7 click to toggle\nLD%d \xC2\xB7 pin %s (%s)", b, kSwPins[bi], b, kLdPins[bi], lsb);
            ImGui::SetCursorScreenPos(ImVec2(cx, yl)); ui::led_lamp(ui_ctx_, ll, lon, ix, iz, iflt, cw, tip, pwm);
            ImGui::SetCursorScreenPos(ImVec2(cx, yl + ui_ctx_.px(42.0f))); if (ui::vertical_slide_switch(ui_ctx_, sid, son, cw, tip)) toggle_switch(static_cast<unsigned>(b));
            ui::draw_text(dl, ui_ctx_, FontRole::Mono, 12, ImVec2(cx + (cw - ui::text_size(ui_ctx_, FontRole::Mono, 12, sl).x) * 0.5f, yl + ui_ctx_.px(80.0f)), son ? t.text_primary : t.text_secondary, sl);
            const float bw = std::min(cw - ui_ctx_.px(3.0f), ui_ctx_.px(34.0f));
            ImGui::SetCursorScreenPos(ImVec2(std::round(cx + (cw - bw) * 0.5f), std::round(yl + ui_ctx_.px(97.0f)))); ui::pin_badge(ui_ctx_, kSwPins[bi], bw);
        }
        ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + (two ? rh * 2.0f + rg : rh))); ImGui::Dummy(ImVec2(gw, 0.0f));
    }
    ui::section_label(ui_ctx_, "Push buttons");
    {
        ui::ScopedCard card(ui_ctx_, "##CardButtons");
        const float pw = ui_ctx_.card.width, ds = ui_ctx_.px(36.0f), dg = ui_ctx_.px(6.0f), st = ds + dg, dtot = ds * 3.0f + dg * 2.0f;
        const ImVec2 org = ImGui::GetCursorScreenPos();
        struct DBtn { unsigned b; const char *id, *lbl, *tip; float ox, oy; };
        static constexpr std::array<DBtn, 5> kBtns{{
            {4u, "##DpU", "\xE2\x86\x91", "BTNU \xC2\xB7 pin T18 \xC2\xB7 Hold to press (\xE2\x86\x91) \xC2\xB7 Shift+Click latches", 1, 0},
            {2u, "##DpL", "\xE2\x86\x90", "BTNL \xC2\xB7 pin N15 \xC2\xB7 Hold to press (\xE2\x86\x90) \xC2\xB7 Shift+Click latches", 0, 1},
            {0u, "##DpC", "\xE2\x86\xB5", "BTNC \xC2\xB7 pin P16 \xC2\xB7 Hold to press (Enter) \xC2\xB7 Shift+Click latches", 1, 1},
            {3u, "##DpR", "\xE2\x86\x92", "BTNR \xC2\xB7 pin R18 \xC2\xB7 Hold to press (\xE2\x86\x92) \xC2\xB7 Shift+Click latches", 2, 1},
            {1u, "##DpD", "\xE2\x86\x93", "BTND \xC2\xB7 pin R16 \xC2\xB7 Hold to press (\xE2\x86\x93) \xC2\xB7 Shift+Click latches", 1, 2},
        }};
        for (const auto& k : kBtns) { ImGui::SetCursorScreenPos(ImVec2(org.x + k.ox * st, org.y + k.oy * st)); draw_panel_button(k.b, k.id, k.lbl, k.tip, sin, 36.0f, 36.0f, 16); }
        float bh = dtot;
        {
            ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 12); const float lh = ImGui::GetTextLineHeight() + ui_ctx_.px(4.0f);
            static constexpr std::array<const char*, 3> kLns{"Click & hold = press", "Shift+Click = latch", "Click again = release"};
            float tw = 0.0f; for (const char* l : kLns) tw = std::max(tw, ImGui::CalcTextSize(l).x);
            const bool side = dtot + ui_ctx_.px(16.0f) + tw <= pw + 0.5f;
            const float lx = side ? org.x + dtot + ui_ctx_.px(16.0f) : org.x; float ly = side ? org.y + std::max(0.0f, (dtot - lh * 3.0f) * 0.5f) : org.y + dtot + ui_ctx_.px(10.0f);
            for (const char* l : kLns) { dl->AddText(ImVec2(std::round(lx), std::round(ly)), ui::to_imu32(t.text_secondary), l); ly += lh; }
            if (!side) bh = ly - org.y;
        }
        ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + bh)); ImGui::Dummy(ImVec2(pw, 0.0f));
    }
}

void Bench3dApp::draw_tab_inspector(const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme; ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!rtl_bindings_.unbound_inputs().empty()) {
        ui::section_label(ui_ctx_, "Inputs without a pin", false);
        const auto& ub = rtl_bindings_.unbound_inputs(); std::string names;
        for (std::size_t i = 0; i < std::min<std::size_t>(ub.size(), 8u); ++i) names += (i ? ", " : "") + ub[i];
        if (ub.size() > 8u) names += " and " + std::to_string(ub.size() - 8u) + " more";
        ui::text_colored(ui_ctx_, FontRole::Mono, 13, t.warn, names.c_str(), true);
        ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, rtl_bindings_.dead_clock().empty()
            ? "These stay at 0. Give them a PACKAGE_PIN in your .xdc file."
            : "These stay at 0, and one is your clock, so nothing moves. Put the clock on pin Y9 in an .xdc file next to your code, or name it clk.", true);
    }

    ui::section_label(ui_ctx_, "Selected part", !rtl_bindings_.unbound_inputs().empty());
    {
        ui::ScopedCard card(ui_ctx_, "##CardSelection");
        const auto& sel = scene_.selected();
        if (!sel) ui::text_colored(ui_ctx_, FontRole::Sans, 14, t.text_secondary, "Click any component or Pmod pin on the 3D board to inspect.", true);
        else if (sel->kind == PickHit::Kind::PmodCard) {
            const char* pn = pmod_port_name(sel->card_port); char sb[96];
            if (sel->card_part_id == kPmodCardPartIdOled) {
                const auto [on, con] = pmod_oled_state();
                ui::pin_badge(ui_ctx_, pn); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); ui::text_colored(ui_ctx_, FontRole::Semi, 14, t.text_primary, "Pmod OLED (SSD1306)");
                std::snprintf(sb, sizeof(sb), "128x32 SPI \xC2\xB7 %s \xC2\xB7 Contrast %u", on ? "ON" : "OFF", con); ui::text_colored(ui_ctx_, FontRole::Mono, 12, t.text_secondary, sb);
            } else if (sel->card_part_id == kPmodCardPartIdAcl) {
                ui::pin_badge(ui_ctx_, pn); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); ui::text_colored(ui_ctx_, FontRole::Semi, 14, t.text_primary, "Pmod ACL (accelerometer)");
                std::snprintf(sb, sizeof(sb), "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0 \xC2\xB7 Drag LMB to tilt", static_cast<double>(pmod_cards_.acl_pitch_deg), static_cast<double>(pmod_cards_.acl_roll_deg));
                ui::text_colored(ui_ctx_, FontRole::Mono, 12, t.text_secondary, sb);
            } else if (sel->card_part_id == kPmodCardPartIdSsd) {
                if (pmod_cards_.ssd_dual_port >= 0) std::snprintf(sb, sizeof(sb), "%s+%s", pn, pmod_port_name(pmod_cards_.ssd_dual_port)); else std::snprintf(sb, sizeof(sb), "%s", pn);
                ui::pin_badge(ui_ctx_, sb); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); ui::text_colored(ui_ctx_, FontRole::Semi, 14, t.text_primary, "Pmod SSD (two digits)");
                const auto [m0, m1] = pmod_ssd_masks(has_live_pmod_ssd_ && pmod_ssd_live_ports_match(pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port, live_pmod_ssd_));
                std::snprintf(sb, sizeof(sb), "Digits [%c%c] \xC2\xB7 Mask 0x%02X / 0x%02X", ssd_decode_seg_char(m1), ssd_decode_seg_char(m0), m1, m0);
                ui::text_colored(ui_ctx_, FontRole::Mono, 12, t.text_secondary, sb);
            }
        } else if (sel->kind == PickHit::Kind::PmodPin) {
            const uint32_t nid = sel->id; const auto* meta = find_pmod_pin_meta(nid);
            const bool pv_ok = sin.has_pmod_visual && nid >= kPmodBaseNetId && nid < kPmodBaseNetId + kPmodPinCount;
            const PmodPinVisual pv = pv_ok ? sin.pmod_pins[nid - kPmodBaseNetId] : PmodPinVisual{};
            const uint8_t aflt = pmod_pin_active_fault(nid, pv_ok, pv); const bool can = opts_.demo_mode || live();
            char badge[24], info[128];
            if (meta) std::snprintf(badge, sizeof(badge), "%s \xC2\xB7 %s", meta->name, meta->ball); else std::snprintf(badge, sizeof(badge), "Net %u", nid);
            ui::pin_badge(ui_ctx_, badge); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); ui::text_colored(ui_ctx_, FontRole::Semi, 14, t.text_primary, meta ? meta->role : "Pmod Signal Pin");
            if (pv_ok) std::snprintf(info, sizeof(info), "Net %u \xC2\xB7 %s \xC2\xB7 %s%s%s", nid, pmod_level_label(pv.level), pmod_dir_label(pv.direction), aflt ? " \xC2\xB7 Fault: " : "", aflt ? pmod_fault_label(aflt) : "");
            else std::snprintf(info, sizeof(info), "Net %u \xC2\xB7 %s%s%s", nid, pmod_unavailable_label(), aflt ? " \xC2\xB7 Fault: " : "", aflt ? pmod_fault_label(aflt) : "");
            ui::text_colored(ui_ctx_, FontRole::Mono, 12, t.text_secondary, info); ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            if (ui::studio_button(ui_ctx_, "##SelPinProbe", {.label = is_pmod_net_probed(nid) ? "Unprobe" : "Probe", .tooltip = "Show or hide the logic analyzer probe for this pin", .tone = ui::BtnTone::Selected, .height = 26.0f})) toggle_probe_net(nid);
            ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
            if (ui::studio_button(ui_ctx_, "##SelPinTrig", {.label = "Trigger", .tooltip = "Set as Logic Analyzer trigger net", .tone = ui::BtnTone::Tonal, .height = 26.0f, .active = selected_net_ == static_cast<int>(nid)})) { selected_net_ = static_cast<int>(nid); if (!layout_.bottom_open) set_workspace_mode(WorkspaceMode::Scope); external_dirty_ = true; }
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
            static constexpr std::array<std::tuple<const char*, const char*, const char*, uint8_t, FaultKind>, 3> kFb{{
                {"##SelPinS0", "S0", "Inject Stuck-0 fault", PmodPinFault::kStuck0, FaultKind::stuck_0},
                {"##SelPinS1", "S1", "Inject Stuck-1 fault", PmodPinFault::kStuck1, FaultKind::stuck_1},
                {"##SelPinOz", "Open", "Inject Open-Z fault", PmodPinFault::kOpen, FaultKind::open_z},
            }};
            for (const auto& [id, lbl, tip, pf, fk] : kFb) { if (ui::studio_button(ui_ctx_, id, {.label = lbl, .tooltip = tip, .tone = ui::BtnTone::Tonal, .height = 24.0f, .disabled = !can, .active = aflt == pf})) inject_pin_fault(nid, fk); ImGui::SameLine(0.0f, ui_ctx_.px(4.0f)); }
            if (ui::studio_button(ui_ctx_, "##SelPinClr", {.label = "Clear", .tooltip = "Clear pin fault", .tone = ui::BtnTone::Tonal, .height = 24.0f, .disabled = !can || !aflt})) clear_pin_fault(nid);
        } else if (const PartSpec* part = find_part_by_id(sel->id)) {
            const std::string pnm(part->name); const ImVec2 ds = ui::text_size(ui_ctx_, FontRole::Semi, 14, pnm.c_str()), dp0 = ImGui::GetCursorScreenPos();
            const float dw = ds.x + ui_ctx_.px(12.0f), dh = ui_ctx_.px(22.0f); ImGui::Dummy(ImVec2(dw, dh));
            dl->AddRectFilled(dp0, ImVec2(dp0.x + dw, dp0.y + dh), ui::to_imu32(t.amber_tint), ui_ctx_.px(5.0f));
            ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 14, dp0.x + ui_ctx_.px(6.0f), dp0.y + dh * 0.5f, t.amber_tint_text, pnm.c_str());
            if (!part->pin_label.empty()) { ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_ctx_.px(2.0f)); ui::pin_badge(ui_ctx_, std::string(part->pin_label).c_str()); }
            if (!part->silkscreen.empty() && part->silkscreen != part->name) ui::text_colored(ui_ctx_, FontRole::Sans, 14, t.text_primary, std::string(part->silkscreen).c_str());
            if (part->signal_net_id >= 0) {
                char nb[64]; std::snprintf(nb, sizeof(nb), "Net %d  \xC2\xB7  Bit %d  \xC2\xB7  Val %s", part->signal_net_id, static_cast<int>(part->bit_index),
                    part->bit_index >= 0 ? format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index)).c_str() : "-");
                ui::text_colored(ui_ctx_, FontRole::Mono, 13, t.text_secondary, nb);
            }
        }
    }

    if (last_deck_h_ <= 0.0f) draw_inspector_board_io(sin);
    if (!(!opts_.demo_mode && has_snapshot_ && snapshot_.mode == 0u)) {
        ui::section_label(ui_ctx_, "PS buttons (not wired to the PL)"); ui::ScopedCard card(ui_ctx_, "##CardPsMio");
        const ImVec2 org = ImGui::GetCursorScreenPos(); const float mw = ui_ctx_.card.width, bw = std::clamp((mw * 0.5f - ui_ctx_.px(60.0f)) / ui_ctx_.dpi_scale, 48.0f, 96.0f);
        for (int k = 0; k < 2; ++k) {
            const float bx = org.x + static_cast<float>(k) * mw * 0.5f; ImGui::SetCursorScreenPos(ImVec2(bx, org.y));
            draw_panel_button(k ? 6u : 5u, k ? "##AuxPb2" : "##AuxPb1", k ? "PB2" : "PB1", k ? "PB2 \xC2\xB7 pin MIO51 \xC2\xB7 PS software button (not routed to PL)" : "PB1 \xC2\xB7 pin MIO50 \xC2\xB7 PS software button (not routed to PL)", sin, 30.0f, bw);
            ImGui::SetCursorScreenPos(ImVec2(bx + ui_ctx_.px(bw + 6.0f), org.y + ui_ctx_.px(6.0f))); ui::pin_badge(ui_ctx_, k ? "MIO51" : "MIO50");
        }
        ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + ui_ctx_.px(30.0f))); ImGui::Dummy(ImVec2(mw, 0.0f));
    } else {
        ui::section_label(ui_ctx_, "7-segment display"); ui::ScopedCard card(ui_ctx_, "##CardSevenSeg");
        const ImVec2 pos = ImGui::GetCursorScreenPos(); ImGui::InvisibleButton("##SevenSegMini", ImVec2(ui_ctx_.px(166.0f), ui_ctx_.px(78.0f)));
        dl->AddRectFilled(pos, ImVec2(pos.x + ui_ctx_.px(166.0f), pos.y + ui_ctx_.px(78.0f)), ui::to_imu32(t.surface0), ui_ctx_.px(6.0f));
        static constexpr ImVec2 kS[7][2]{{{9, 2}, {40, 7}}, {{41, 8}, {46, 31}}, {{41, 37}, {46, 60}}, {{9, 61}, {40, 66}}, {{3, 37}, {8, 60}}, {{3, 8}, {8, 31}}, {{9, 31}, {40, 36}}};
        auto digit = [&](ImVec2 p, const Value& v) {
            for (unsigned n = 0; n < 7u; ++n) {
                const ImU32 c = (v.width && ((v.x >> n) & 1u)) ? ui::to_imu32(t.warn) : (v.width && ((v.z >> n) & 1u)) ? IM_COL32(83, 164, 240, 255) : (v.width && ((v.bits >> n) & 1u)) ? ui::to_imu32(t.accent_live) : ui::to_imu32(t.surface3);
                dl->AddRectFilled(ImVec2(p.x + ui_ctx_.px(kS[n][0].x), p.y + ui_ctx_.px(kS[n][0].y)), ImVec2(p.x + ui_ctx_.px(kS[n][1].x), p.y + ui_ctx_.px(kS[n][1].y)), c, ui_ctx_.px(2.0f));
            }
        };
        digit(ImVec2(pos.x + ui_ctx_.px(18.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[20]);
        digit(ImVec2(pos.x + ui_ctx_.px(92.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[19]);
    }

    // Status + Telemetry
    {
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f))); const ImVec2 hp = ImGui::GetCursorScreenPos(); const float aw = std::max(ui_ctx_.px(60.0f), ImGui::GetContentRegionAvail().x);
        const char* ilbl = opts_.demo_mode ? "Demo" : (client_ && client_->visual_attached() ? "Live" : (client_ ? "IPC v11" : "Offline"));
        const ColorRgba idot = opts_.demo_mode ? t.text_tertiary : (client_ && client_->visual_attached() ? t.accent_live : (client_ ? t.warn : t.accent_danger));
        const ImVec2 tsz = ui::text_size(ui_ctx_, FontRole::Semi, 14, "Status"), bsz = ui::text_size(ui_ctx_, FontRole::Semi, 12, ilbl);
        const float bh = ui_ctx_.px(18.0f), rh = std::max(tsz.y, bh), dr = ui_ctx_.px(2.8f), bg = ui_ctx_.px(5.0f), bw = ui_ctx_.px(14.0f) + dr * 2.0f + bg + bsz.x;
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 14, hp.x, hp.y + rh * 0.5f, t.text_primary, "Status");
        const ImVec2 dc(hp.x + aw - bw + ui_ctx_.px(7.0f) + dr, hp.y + rh * 0.5f); dl->AddCircleFilled(dc, dr, ui::to_imu32(idot), 12);
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 12, dc.x + dr + bg, hp.y + rh * 0.5f, (!opts_.demo_mode && !client_) ? t.text_secondary : t.text_primary, ilbl);
        ImGui::Dummy(ImVec2(aw, rh));
    }
    {
        ui::ScopedCard card(ui_ctx_, "##CardTelemetry"); const float tw = ui_ctx_.card.width;
        auto mrow = [&](const char* k, const char* v, const ColorRgba* vc = nullptr) {
            const ImVec2 rp = ImGui::GetCursorScreenPos(); const float rh = ui_ctx_.px(22.0f);
            ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, rp.x, rp.y + rh * 0.5f, t.text_secondary, k);
            ui::draw_text_mid(dl, ui_ctx_, FontRole::Mono, 13, rp.x + tw - ui::text_size(ui_ctx_, FontRole::Mono, 13, v).x, rp.y + rh * 0.5f, vc ? *vc : t.text_primary, v);
            ImGui::Dummy(ImVec2(tw, rh));
        };
        char buf[64], rb[24];
        std::snprintf(buf, sizeof(buf), "0x%02X", sin.switches_val); mrow("SW", buf);
        std::snprintf(buf, sizeof(buf), "0x%02X", sin.leds_val); const ColorRgba lc = sin.leds_val ? t.accent_live : t.text_primary; mrow("LD", buf, &lc);
        if (opts_.demo_mode) std::snprintf(buf, sizeof(buf), "Interactive Demo");
        else if (has_snapshot_) {
            const double rt = (snapshot_.state == State::running && std::isfinite(throughput_) && throughput_ > 0.0) ? throughput_ : 0.0;
            if (rt <= 0.0) std::snprintf(buf, sizeof(buf), "0 cyc/s"); else if (rt < 1e3) std::snprintf(buf, sizeof(buf), "%.0f Hz", rt);
            else if (rt < 1e6) std::snprintf(buf, sizeof(buf), "%.1f kHz", rt * 1e-3); else if (rt < 1e9) std::snprintf(buf, sizeof(buf), "%.1f MHz", rt * 1e-6);
            else std::snprintf(buf, sizeof(buf), "%.2f GHz", rt * 1e-9);
        } else std::snprintf(buf, sizeof(buf), "Disconnected");
        mrow("Speed", buf);
        std::snprintf(buf, sizeof(buf), "%s cyc", group_thousands(studio_cycles(opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL))).c_str()); mrow("Clock cycles", buf);
        if (opts_.demo_mode) std::snprintf(buf, sizeof(buf), "%s", demo_eth_link_ ? "1000M FD (Demo)" : "No Link (Demo)");
        else if (has_visual_state_ && live()) {
            if (!(visual_state_.flags & kVisualFlagPhyValid)) std::snprintf(buf, sizeof(buf), "PL Only");
            else if (!visual_state_.phy_link_up) std::snprintf(buf, sizeof(buf), "No Link");
            else std::snprintf(buf, sizeof(buf), "%s %s \xC2\xB7 TX %llu / RX %llu", visual_state_.phy_speed_code >= 2u ? "1000M" : (visual_state_.phy_speed_code == 1u ? "100M" : "10M"),
                visual_state_.phy_full_duplex ? "FD" : "HD", static_cast<unsigned long long>(visual_state_.phy_tx_frames), static_cast<unsigned long long>(visual_state_.phy_rx_frames));
        } else if (has_snapshot_) std::snprintf(buf, sizeof(buf), snapshot_.mode >= 2u ? "Mode %u (v11)" : "PL Only", snapshot_.mode); else std::snprintf(buf, sizeof(buf), "Disconnected");
        mrow("Ethernet PHY", buf);
        const auto& rst = renderer_.stats(); const char* rate = format_render_rate(rb, sizeof(rb));
        if (rst.msaa_samples > 1u) std::snprintf(buf, sizeof(buf), "GPU %ux MSAA \xC2\xB7 %s", rst.msaa_samples, rate); else std::snprintf(buf, sizeof(buf), "%s FXAA \xC2\xB7 %s", rst.tier == QualityTier::Gpu ? "GPU" : "SW", rate);
        mrow("Graphics", buf);
        if ((!opts_.demo_mode || status_is_error_) && !status_message_.empty()) {
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f))); ui::crisp_hline(dl, ui_ctx_, ImGui::GetCursorScreenPos().x, ImGui::GetCursorScreenPos().x + tw, ImGui::GetCursorScreenPos().y, ui::to_imu32(t.hairline)); ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
            ui::text_colored(ui_ctx_, FontRole::Semi, 12, status_is_error_ ? t.accent_danger : t.text_secondary, status_is_error_ ? "Simulator problem" : "Simulator");
            if (status_is_error_) { ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); if (ui::studio_button(ui_ctx_, "##ClrWorkerDiag", {.label = "Dismiss", .tooltip = "Clear diagnostic message", .tone = ui::BtnTone::Ghost, .height = 22.0f})) { status_message_.clear(); status_is_error_ = false; } }
            if (!status_message_.empty()) ui::text_colored(ui_ctx_, FontRole::Mono, 12, status_is_error_ ? t.text_primary : t.text_secondary, status_message_.c_str(), true);
        }
    }

    // Collapsible Pmod cards section
    {
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f))); const ImVec2 hp = ImGui::GetCursorScreenPos(); const float hw = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x), hh = ui_ctx_.px(22.0f);
        if (ImGui::InvisibleButton("##TogglePmodCardsSec", ImVec2(hw, hh), ImGuiButtonFlags_EnableNav)) { pmod_cards_section_open_ = !pmod_cards_section_open_; external_dirty_ = true; }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float cr = ui_ctx_.px(3.2f); const ImVec2 cc(std::round(hp.x + ui_ctx_.px(5.0f)), std::round(hp.y + hh * 0.5f));
        const ImVec2 cp[3] = {pmod_cards_section_open_ ? ImVec2(cc.x - cr, cc.y - cr * 0.45f) : ImVec2(cc.x - cr * 0.45f, cc.y - cr),
                              pmod_cards_section_open_ ? ImVec2(cc.x, cc.y + cr * 0.55f) : ImVec2(cc.x + cr * 0.55f, cc.y),
                              pmod_cards_section_open_ ? ImVec2(cc.x + cr, cc.y - cr * 0.45f) : ImVec2(cc.x - cr * 0.45f, cc.y + cr)};
        dl->AddPolyline(cp, 3, ui::to_imu32(t.text_secondary), ImDrawFlags_None, ui_ctx_.px(1.5f));
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 14, hp.x + ui_ctx_.px(16.0f), hp.y + hh * 0.5f, t.text_primary, "Pmod cards");
        const int cnt = (pmod_cards_.oled_port >= 0) + (pmod_cards_.acl_port >= 0) + (pmod_cards_.ssd_port >= 0); char cb[20]; std::snprintf(cb, sizeof(cb), "%d attached", cnt);
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 12, hp.x + hw - ui::text_size(ui_ctx_, FontRole::Sans, 12, cb).x, hp.y + hh * 0.5f, cnt ? t.accent_live : t.text_muted, cb);
    }
    if (!pmod_cards_section_open_) return;

    ui::ScopedCard card(ui_ctx_, "##CardPmodCards3d"); const float cw = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width);
    static constexpr const char* kPorts[] = {"Not attached", "JA", "JB", "JC", "JD"};
    auto div = [&]() { ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f))); const ImVec2 sp = ImGui::GetCursorScreenPos(); ui::crisp_hline(dl, ui_ctx_, sp.x, sp.x + cw, sp.y, ui::to_imu32(t.hairline)); ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f))); };

    // Pmod OLED
    {
        const bool att = pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3; const auto [on, con] = pmod_oled_state();
        ui::text_colored(ui_ctx_, FontRole::Semi, 13, t.text_primary, "Pmod OLED");
        if (att) { ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); char ob[36]; std::snprintf(ob, sizeof(ob), "%s \xC2\xB7 contrast %u", (att && on) ? "On" : "Off", con); ui::status_chip(ui_ctx_, ob, (att && on) ? t.accent_live : t.warn); }
        int idx = att ? pmod_cards_.oled_port + 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##Card3dOledPort", idx, kPorts, 5, cw, "Snap-on 3D Pmod OLED header port", false, 28.0f)) set_pmod_oled_port(idx - 1);
        if (opts_.demo_mode && att) {
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
            if (ui::studio_button(ui_ctx_, "##CardOledDemoPat", {.label = "Test pattern", .tooltip = "Toggle 3D Pmod OLED demo pattern", .tone = ui::BtnTone::Tonal, .height = 26.0f, .active = on && !pmod_oled_demo_.inverted})) { if (on) pmod_oled_demo_.display_on = false; else pmod_oled_demo_.load_demo_pattern(); pmod_oled_tex_dirty_ = external_dirty_ = true; }
            ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
            if (ui::studio_button(ui_ctx_, "##CardOledDemoInv", {.label = "Invert", .tooltip = "Invert 3D Pmod OLED pixels", .tone = ui::BtnTone::Tonal, .height = 26.0f, .active = pmod_oled_demo_.inverted})) { pmod_oled_demo_.inverted = !pmod_oled_demo_.inverted; external_dirty_ = true; }
        }
    }
    div();
    // Pmod ACL
    {
        const bool att = pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3;
        ui::text_colored(ui_ctx_, FontRole::Semi, 13, t.text_primary, "Pmod ACL (accelerometer)");
        int idx = att ? pmod_cards_.acl_port + 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##Card3dAclPort", idx, kPorts, 5, cw, "Snap-on 3D Pmod ACL header port", false, 28.0f)) set_pmod_acl_port(idx - 1);
        if (att) {
            bool ch = false, shock = false;
            { ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 12); ch |= ui::studio_slider(ui_ctx_, "##CardAclPitch", "Pitch", pmod_cards_.acl_pitch_deg, -85, 85, "%.0f\xC2\xB0", cw); ch |= ui::studio_slider(ui_ctx_, "##CardAclRoll", "Roll", pmod_cards_.acl_roll_deg, -85, 85, "%.0f\xC2\xB0", cw); ch |= ui::studio_slider(ui_ctx_, "##CardAclYaw", "Yaw", pmod_cards_.acl_yaw_deg, -180, 180, "%.0f\xC2\xB0", cw); }
            if (ui::studio_button(ui_ctx_, "##CardAclFlat", {.label = "Lay flat", .tooltip = "Reset ACL card pitch/roll/yaw to 0 deg", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { pmod_cards_.acl_pitch_deg = pmod_cards_.acl_roll_deg = pmod_cards_.acl_yaw_deg = 0.0f; pmod_cards_.acl_free_fall = pmod_cards_.acl_vibration = false; ch = true; }
            ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
            if (ui::studio_button(ui_ctx_, "##CardAclShock", {.label = "Shock", .tooltip = "Inject +4g 40 ms shock impulse into ADXL345", .tone = ui::BtnTone::Tonal, .height = 26.0f})) shock = true;
            ch |= ui::studio_toggle(ui_ctx_, "##CardAclFF", "Free fall", pmod_cards_.acl_free_fall, "Simulate 0 g free-fall condition", false);
            ImGui::SameLine(0.0f, ui_ctx_.px(10.0f)); ch |= ui::studio_toggle(ui_ctx_, "##CardAclVib", "Vibration", pmod_cards_.acl_vibration, "Inject sinusoidal vibration", true);
            if (pmod_cards_.acl_vibration) { ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 12); ch |= ui::studio_slider(ui_ctx_, "##CardAclVibAmp", "Strength", pmod_cards_.acl_vib_amp_g, 0, 4, "%.2f g", cw); ch |= ui::studio_slider(ui_ctx_, "##CardAclVibFreq", "Rate", pmod_cards_.acl_vib_freq_hz, 1, 100, "%.0f Hz", cw); }
            if (ch) { mark_pmod_cards_edited(PmodCardCmdScope::acl_oled); send_pmod_cards_command(); }
            if (shock) request_pmod_acl_shock();

            const bool la = has_matching_live_pmod_acl(pmod_cards_.acl_port); ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            const ImVec2 tb0 = ImGui::GetCursorScreenPos(); const float tbh = ui_ctx_.px(72.0f), lx = tb0.x + ui_ctx_.px(8.0f), ly = tb0.y + ui_ctx_.px(6.0f), ls = ui_ctx_.px(16.0f);
            ui::readout_well(dl, ui_ctx_, tb0, ImVec2(tb0.x + cw, tb0.y + tbh), ui_ctx_.px(6.0f)); char lb[64];
            if (!opts_.demo_mode && !la) {
                ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly}, t.text_primary, "Waiting for worker");
                std::snprintf(lb, sizeof(lb), "Target port: %s (sync pending)", pmod_port_name(pmod_cards_.acl_port)); ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls}, t.text_secondary, lb);
                ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls * 2}, t.text_secondary, "Live ADXL345 telemetry unavailable");
            } else {
                const auto g = la ? bench::Vec3{live_pmod_acl_.raw_x / 256.0f, live_pmod_acl_.raw_y / 256.0f, live_pmod_acl_.raw_z / 256.0f} : pmod_acl_demo_.gravity_vector();
                const auto lsb = la ? std::array<int16_t, 3>{live_pmod_acl_.raw_x, live_pmod_acl_.raw_y, live_pmod_acl_.raw_z} : pmod_acl_demo_.quantized_full_res_lsb();
                std::snprintf(lb, sizeof(lb), "X %+.2fg (%+4d)   Y %+.2fg (%+4d)", static_cast<double>(g.x), lsb[0], static_cast<double>(g.y), lsb[1]); ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly}, t.text_primary, lb);
                std::snprintf(lb, sizeof(lb), "Z %+.2fg (%+4d)", static_cast<double>(g.z), lsb[2]); ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls}, t.accent_live, lb);
                std::snprintf(lb, sizeof(lb), "INT1:%d  INT2:%d  Samples:%u%s", la && (live_pmod_acl_.flags & kPmodAclVisualInt1), la && (live_pmod_acl_.flags & kPmodAclVisualInt2), la ? live_pmod_acl_.sample_count : 0u, la ? "" : " (Demo)");
                ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls * 2}, t.text_secondary, lb);
            }
            ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls * 3}, t.text_muted, "Tip: Drag LMB on 3D ACL card to tilt");
            ImGui::Dummy(ImVec2(cw, tbh));
        }
    }
    div();
    // Pmod SSD
    {
        const bool att = pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_port <= 3, dual = att && pmod_cards_.ssd_dual_port >= 0;
        const bool lssd = !opts_.demo_mode && live() && has_live_pmod_ssd_ && pmod_ssd_live_ports_match(pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port, live_pmod_ssd_);
        const bool mux = lssd && (live_pmod_ssd_.flags & kPmodSsdVisualMuxActive);
        ui::text_colored(ui_ctx_, FontRole::Semi, 13, t.text_primary, "Pmod SSD (two digits)");
        if (att) { ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); char sb[36]; if (opts_.demo_mode) std::snprintf(sb, sizeof(sb), "Demo %02X", demo_ssd_value_); else std::snprintf(sb, sizeof(sb), "%s", !lssd ? "Syncing" : (mux ? "Multiplexed" : "Static")); ui::status_chip(ui_ctx_, sb, (opts_.demo_mode || mux) ? t.accent_live : t.warn); }
        static constexpr const char* kSsdP[] = {"Not attached", "JA", "JB", "JC", "JD", "JA+JB", "JC+JD"};
        int si = !att ? 0 : (pmod_cards_.ssd_port == 0 && pmod_cards_.ssd_dual_port == 1 ? 5 : (pmod_cards_.ssd_port == 2 && pmod_cards_.ssd_dual_port == 3 ? 6 : pmod_cards_.ssd_port + 1));
        if (ui::studio_combo(ui_ctx_, "##Card3dSsdPort", si, kSsdP, 7, cw, "Snap-on 3D Pmod SSD port\nSingle (JA..JD): 1-4=AA..AD, 7-10=AE..AG,CAT\nDual (JA+JB/JC+JD): Primary 1-4=AA..AD, Secondary 1-4=AE..AG,CAT", false, 28.0f))
            set_pmod_ssd_port(si == 5 ? 0 : (si == 6 ? 2 : (si >= 1 ? si - 1 : -1)), si == 5 ? 1 : (si == 6 ? 3 : -1));
        if (att) {
            if (opts_.demo_mode) {
                ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
                if (ui::studio_button(ui_ctx_, "##CardSsdDec", {.label = "-1", .tooltip = "Decrement demo 2-digit hex value", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { --demo_ssd_value_; external_dirty_ = true; }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::studio_button(ui_ctx_, "##CardSsdInc", {.label = "+1", .tooltip = "Increment demo 2-digit hex value", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { ++demo_ssd_value_; external_dirty_ = true; }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::studio_button(ui_ctx_, "##CardSsdZero", {.label = "00", .tooltip = "Reset demo 2-digit hex value to 00", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { demo_ssd_value_ = 0u; external_dirty_ = true; }
            }
            const auto [m0, m1] = pmod_ssd_masks(lssd); ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            const ImVec2 tb0 = ImGui::GetCursorScreenPos(); const float tbh = ui_ctx_.px(56.0f), lx = tb0.x + ui_ctx_.px(8.0f), ly = tb0.y + ui_ctx_.px(6.0f), ls = ui_ctx_.px(16.0f);
            ui::readout_well(dl, ui_ctx_, tb0, ImVec2(tb0.x + cw, tb0.y + tbh), ui_ctx_.px(6.0f)); char lb[72];
            if (!opts_.demo_mode && !lssd) {
                ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly}, t.text_primary, "Waiting for worker");
                std::snprintf(lb, sizeof(lb), "Target: %s%s%s", pmod_port_name(pmod_cards_.ssd_port), dual ? "+" : "", dual ? pmod_port_name(pmod_cards_.ssd_dual_port) : ""); ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls}, t.text_secondary, lb);
            } else {
                std::snprintf(lb, sizeof(lb), "Digits [%c%c]  D1:0x%02X D0:0x%02X", ssd_decode_seg_char(m1), ssd_decode_seg_char(m0), m1, m0); ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly}, t.text_primary, lb);
                std::snprintf(lb, sizeof(lb), "CAT:%d  Mode:%s", lssd && (live_pmod_ssd_.flags & kPmodSsdVisualCatHigh), opts_.demo_mode ? "Demo" : (mux ? "POV Mux" : "Static")); ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls}, t.accent_live, lb);
            }
            ui::draw_text(dl, ui_ctx_, FontRole::Mono, 11, {lx, ly + ls * 2}, t.text_muted, dual ? "Dual: 1-4 AA..AD | Sec 1-4 AE..AG,CAT" : "Single: 1-4 AA..AD | 7-10 AE..AG,CAT");
            ImGui::Dummy(ImVec2(cw, tbh));
        }
    }
}

void Bench3dApp::draw_tab_pmod() {
    const ThemeTokens& t = *ui_ctx_.theme; ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::section_label(ui_ctx_, "Display on the board", false);
    {
        ui::ScopedCard card(ui_ctx_, "##CardOled");
        const bool live_ol = !opts_.demo_mode && live() && has_visual_state_ && (visual_state_.flags & kVisualFlagOled0Valid), on = oled_.vdd_on && oled_.vbat_on && oled_.display_on;
        const char* kHint = "DISP1 is driven live by the worker (Demo mode enables manual OLED edits)"; const float iw = ui_ctx_.card.width;
        ImGui::BeginGroup();
        if (ui::studio_button(ui_ctx_, "##OledPwr", {.label = "Power", .tooltip = "Toggle OLED VDD/VBAT power", .tone = ui::BtnTone::Tonal, .disabled = live_ol, .active = on})) { oled_.vdd_on = oled_.vbat_on = oled_.display_on = !on; oled_dirty_ = external_dirty_ = true; }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::studio_button(ui_ctx_, "##OledInv", {.label = "Invert", .tooltip = "Invert OLED display polarity", .tone = ui::BtnTone::Tonal, .disabled = live_ol, .active = oled_.inverted})) { oled_.inverted = !oled_.inverted; oled_dirty_ = external_dirty_ = true; }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::studio_button(ui_ctx_, "##OledDemo", {.label = "Demo", .tooltip = "Load demo banner & spectrum pattern", .tone = ui::BtnTone::Tonal, .disabled = live_ol})) { oled_.load_demo_pattern(); oled_.step_phosphor(0.05f); oled_dirty_ = external_dirty_ = true; }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::studio_button(ui_ctx_, "##OledClr", {.label = "Clear", .tooltip = "Clear OLED GDDRAM framebuffer", .tone = ui::BtnTone::Tonal, .disabled = live_ol})) { oled_.clear(); oled_dirty_ = external_dirty_ = true; }
        float con = static_cast<float>(oled_.contrast); ImGui::BeginDisabled(live_ol);
        { ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13); if (ui::studio_slider(ui_ctx_, "##OledContrast", "Contrast", con, 0, 255, "%.0f", iw)) { oled_.contrast = static_cast<uint8_t>(std::clamp(std::lround(con), 0L, 255L)); oled_dirty_ = external_dirty_ = true; } }
        ImGui::EndDisabled(); ImGui::EndGroup();
        if (live_ol) ui::studio_tooltip(ui_ctx_, kHint);

        const float sc = std::max(1.0f, iw / 128.0f), cw = 128.0f * sc, ch = 32.0f * sc; const ImVec2 org = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##OledMini", ImVec2(cw, ch));
        if (live_ol) ui::studio_tooltip(ui_ctx_, kHint);
        else if (ImGui::IsItemHovered() && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
            const ImVec2 mp = ImGui::GetIO().MousePos; const int px = static_cast<int>((mp.x - org.x) / sc), py = static_cast<int>((mp.y - org.y) / sc);
            if (px >= 0 && px < 128 && py >= 0 && py < 32) { oled_.set_pixel(static_cast<unsigned>(px), static_cast<unsigned>(py), ImGui::IsMouseDown(ImGuiMouseButton_Left)); oled_.step_phosphor(0.05f); oled_dirty_ = external_dirty_ = true; }
        }
        dl->AddRectFilled(org, ImVec2(org.x + cw, org.y + ch), IM_COL32(8, 12, 16, 255), ui_ctx_.px(4.0f));
        for (unsigned y = 0; y < 32u; ++y) for (unsigned x = 0; x < 128u; ++x) if (const float p = oled_.phosphor[y * 128u + x]; p > 0.01f)
            dl->AddRectFilled(ImVec2(org.x + x * sc, org.y + y * sc), ImVec2(org.x + (x + 1u) * sc, org.y + (y + 1u) * sc),
                              IM_COL32(static_cast<int>(std::clamp(12 + p * 82, 0.f, 255.f)), static_cast<int>(std::clamp(24 + p * 220, 0.f, 255.f)), static_cast<int>(std::clamp(36 + p * 219, 0.f, 255.f)), 255));
        ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, live_ol ? kHint : "Draw on the display: left button paints, right erases");
    }

    ui::section_label(ui_ctx_, "Accelerometer (Pmod ACL)");
    {
        ui::ScopedCard card(ui_ctx_, "##CardAcl");
        const float sbox = ui_ctx_.px(116.0f), rad = ui_ctx_.px(48.0f), aw = ui_ctx_.card.width; const ImVec2 sc = ImGui::GetCursorScreenPos();
        const bool att = pmod_cards_.acl_port >= 0, lv = !opts_.demo_mode && att && has_matching_live_pmod_acl(pmod_cards_.acl_port);
        bool ch = false, shock = false; ImGui::BeginDisabled(!att);
        ImGui::InvisibleButton("##AclSphere3D", ImVec2(sbox, sbox)); if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) { const ImVec2 d = ImGui::GetIO().MouseDelta; acl_.manual_xyz = false; acl_.roll_deg = std::clamp(acl_.roll_deg + d.x * 0.6f, -85.f, 85.f); acl_.pitch_deg = std::clamp(acl_.pitch_deg - d.y * 0.6f, -85.f, 85.f); ch = true; }
        const ImVec2 c(sc.x + sbox * 0.5f, sc.y + sbox * 0.5f);
        dl->AddCircleFilled(c, rad + ui_ctx_.px(2.0f), ui::to_imu32(t.surface1), 40); dl->AddCircle(c, rad, ui::to_imu32(t.border), 40, ui_ctx_.px(1.5f));
        {
            ui::ScopedFont sf(ui_ctx_, FontRole::MonoBold, 12);
            auto ax = [&](bench::Vec3 v, ImU32 col, const char* l) { const auto p = acl_.project_sphere(acl_.rotate_point(v), rad * 0.85f); const ImVec2 tip(c.x + p.x, c.y + p.y); dl->AddLine(c, tip, col, ui_ctx_.px(2.0f)); dl->AddText(ImVec2(std::round(tip.x + ui_ctx_.px(3.0f)), std::round(tip.y - ui_ctx_.px(6.0f))), col, l); };
            ax({1, 0, 0}, IM_COL32(235, 85, 85, 255), "X"); ax({0, 1, 0}, ui::to_imu32(t.accent_live), "Y"); ax({0, 0, 1}, IM_COL32(85, 165, 245, 255), "Z");
        }
        const bench::Vec3 g = lv ? bench::Vec3{live_pmod_acl_.raw_x / 256.0f, live_pmod_acl_.raw_y / 256.0f, live_pmod_acl_.raw_z / 256.0f} : acl_.gravity_vector();
        const ImVec2 rb0(sc.x + sbox + ui_ctx_.px(12.0f), sc.y + ui_ctx_.px(4.0f));
        ui::readout_well(dl, ui_ctx_, rb0, ImVec2(rb0.x + std::max(ui_ctx_.px(80.0f), aw - sbox - ui_ctx_.px(12.0f)), sc.y + sbox - ui_ctx_.px(4.0f)), ui_ctx_.px(7.0f));
        {
            ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12); char gb[32]; const float rs = ui_ctx_.px(28.0f);
            const std::array<std::tuple<char, float, ImU32>, 3> axv{{{'X', g.x, IM_COL32(235, 95, 95, 255)}, {'Y', g.y, ui::to_imu32(t.accent_live)}, {'Z', g.z, IM_COL32(85, 165, 245, 255)}}};
            for (std::size_t i = 0; i < 3u; ++i) { std::snprintf(gb, sizeof(gb), "%c  %+.2f g", std::get<0>(axv[i]), static_cast<double>(std::get<1>(axv[i]))); dl->AddText(ImVec2(std::round(rb0.x + ui_ctx_.px(10.0f)), std::round(rb0.y + ui_ctx_.px(12.0f) + rs * static_cast<float>(i))), std::get<2>(axv[i]), gb); }
        }
        ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, "Drag the sphere to tilt the sensor");
        { ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13); ch |= ui::studio_slider(ui_ctx_, "##AclPitch", "Pitch", acl_.pitch_deg, -85, 85, "%.0f\xC2\xB0", aw); ch |= ui::studio_slider(ui_ctx_, "##AclRoll", "Roll", acl_.roll_deg, -85, 85, "%.0f\xC2\xB0", aw); }
        ch |= ui::studio_toggle(ui_ctx_, "##AclFF", "Free fall", acl_.free_fall, "Simulate 0 g free-fall condition", false); ImGui::SameLine(0.0f, ui_ctx_.px(12.0f));
        ch |= ui::studio_toggle(ui_ctx_, "##AclVib", "Vibration", acl_.vibration_enabled, "Inject sinusoidal vibration noise", true);
        if (ui::studio_button(ui_ctx_, "##AclShock", {.label = "Shock", .tooltip = "Inject 4 g shock impulse", .tone = ui::BtnTone::Tonal})) shock = true;
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::studio_button(ui_ctx_, "##AclReset", {.label = "Level", .tooltip = "Reset accelerometer to flat 1 g Z", .tone = ui::BtnTone::Tonal})) { acl_.reset_level(); ch = true; }
        ImGui::EndDisabled();
        if (!att) ui::text_colored(ui_ctx_, FontRole::Sans, 12, t.text_muted, "Not attached. Choose Add on a Pmod port below the board.");
        else {
            if (ch) { pmod_cards_.acl_pitch_deg = std::clamp(acl_.pitch_deg, -85.f, 85.f); pmod_cards_.acl_roll_deg = std::clamp(acl_.roll_deg, -85.f, 85.f); pmod_cards_.acl_yaw_deg = std::clamp(acl_.yaw_deg, -180.f, 180.f); pmod_cards_.acl_free_fall = acl_.free_fall; pmod_cards_.acl_vibration = acl_.vibration_enabled; mark_pmod_cards_edited(PmodCardCmdScope::acl_oled); send_pmod_cards_command(); }
            if (shock) request_pmod_acl_shock();
        }
    }

    ui::section_label(ui_ctx_, "Pin states on the board");
    {
        ui::ScopedCard card(ui_ctx_, "##CardPinOverlays");
        if (ui::studio_toggle(ui_ctx_, "##ShowPinOverlays", "Show on the Pmod pins", show_pin_overlays_, "Coloured dots on the JA to JD pins of the 3D board", false)) external_dirty_ = true;
        static constexpr std::array<std::tuple<ImU32, bool, const char*>, 6> kKeys{{
            {IM_COL32(0x22, 0xD4, 0x7E, 255), false, "High (1)"}, {IM_COL32(0x52, 0x60, 0x71, 255), false, "Low (0)"},
            {IM_COL32(0xF5, 0xA5, 0x24, 255), false, "Unknown (X)"}, {IM_COL32(0x8B, 0x94, 0x9E, 255), true, "Not driven (Z)"},
            {IM_COL32(0x38, 0xBD, 0xF8, 255), true, "Probed"}, {IM_COL32(0xEF, 0x44, 0x44, 255), true, "Fault"},
        }};
        const ImVec2 p0 = ImGui::GetCursorScreenPos(); const float rh = ui_ctx_.px(24.0f), cw = ui_ctx_.card.width * 0.5f, r = ui_ctx_.px(5.0f);
        for (std::size_t i = 0; i < 6u; ++i) {
            const float x = p0.x + (i % 2u ? cw : 0.0f), y = p0.y + static_cast<float>(i / 2u) * rh; const ImVec2 c(x + r + ui_ctx_.px(1.0f), y + rh * 0.5f);
            if (std::get<1>(kKeys[i])) dl->AddCircle(c, r, std::get<0>(kKeys[i]), 24, ui_ctx_.px(2.0f)); else dl->AddCircleFilled(c, r, std::get<0>(kKeys[i]), 24);
            ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, x + ui_ctx_.px(20.0f), y + rh * 0.5f, t.text_secondary, std::get<2>(kKeys[i]));
        }
        ImGui::Dummy(ImVec2(ui_ctx_.card.width, rh * 3.0f));
    }
}

void Bench3dApp::draw_tab_decoders() {
    const ThemeTokens& t = *ui_ctx_.theme; const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;
    ui::section_label(ui_ctx_, "Protocol decoder", false);
    static constexpr std::array<const char*, 3> kNames{"SPI", "I2C", "UART"};
    static constexpr std::array<const char*, 3> kTips{"Decode SPI SCLK / CS_N / MOSI frames", "Decode I2C SCL / SDA transactions", "Decode UART serial bytes"};
    if (const int p = ui::studio_segments(ui_ctx_, "##ProtoSel", kNames.data(), 3, protocol_decoder_, ui::SegStyle::Pills, 32.0f, 0, 0, 12.0f, kTips.data(), nullptr, true); p >= 0) protocol_decoder_ = p;
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));

    const DecodeKey key{make_event_key(events), protocol_decoder_, workspace_cfg_.uart_rx_net, workspace_cfg_.uart_baud};
    if (key != decode_key_) {
        decode_key_ = key;
        if (protocol_decoder_ == 0) decoded_ = trace::decode_spi(events); else if (protocol_decoder_ == 1) decoded_ = trace::decode_i2c(events);
        else decoded_ = trace::decode_uart(events, {workspace_cfg_.uart_rx_net, 1'000'000'000'000ULL / std::max<uint64_t>(1u, workspace_cfg_.uart_baud), 0u});
    }
    ui::ScopedFont sf(ui_ctx_, FontRole::Sans, 13);
    if (decoded_.empty()) { ImGui::PushTextWrapPos(0.0f); ImGui::TextColored(ui::to_imvec4(t.text_secondary), "No %s traffic in this recording yet. Run the design while its pins are active.", kNames[static_cast<std::size_t>(std::clamp(protocol_decoder_, 0, 2))]); ImGui::PopTextWrapPos(); return; }
    constexpr std::size_t kMax = 64u;
    if (decoded_.size() > kMax) ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Newest %zu of %zu events", kMax, decoded_.size());
    else ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%zu event%s, newest first", decoded_.size(), decoded_.size() == 1u ? "" : "s");
    if (ImGui::BeginTable("##DecTable", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH, ImVec2(0, std::max(ui_ctx_.px(240.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(8.0f))))) {
        ImGui::TableSetupScrollFreeze(0, 1); ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, ui_ctx_.px(104.0f)); ImGui::TableSetupColumn("What happened", ImGuiTableColumnFlags_WidthStretch); ImGui::TableHeadersRow();
        for (std::size_t i = 0, n = std::min(decoded_.size(), kMax); i < n; ++i) {
            const auto& a = decoded_[decoded_.size() - 1u - i];
            ImGui::TableNextRow(); ImGui::TableNextColumn(); ImGui::TextUnformatted(format_time_ps(a.start_time_ps).c_str());
            ImGui::TableNextColumn(); ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(is_decode_error(a.kind) ? t.fault : t.text_primary)); ImGui::TextWrapped("%s", decode_event_text(a).c_str()); ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
}

void Bench3dApp::draw_tab_faults_ws() {
    const ThemeTokens& t = *ui_ctx_.theme;
    ui::section_label(ui_ctx_, "Break a signal on purpose", false);
    {
        ui::ScopedCard card(ui_ctx_, "##CardFaults"); const float fw = ui_ctx_.card.width; const bool is_live = live(), can = is_live || opts_.demo_mode;
        ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, "Signal");
        ui::studio_combo(ui_ctx_, "##FaultNet", fault_net_, kCanonicalNetItems, static_cast<int>(std::size(kCanonicalNetItems)), fw, "The signal to break", !can, 30.0f);
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
        static constexpr const char* kFk[] = {"None", "Stuck at 0", "Stuck at 1", "Unknown (X)", "Not connected (Z)", "Inverted"};
        ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, "Fault");
        ui::studio_combo(ui_ctx_, "##FaultKind", fault_kind_, kFk, 6, fw, "How it is broken", !can, 30.0f);
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
        if (ui::studio_button(ui_ctx_, "##FaultInj", {.label = "Break it", .tooltip = opts_.demo_mode ? "Apply this fault to a demo Pmod pin" : "Apply this fault to the running design", .tone = can ? ui::BtnTone::Selected : ui::BtnTone::Tonal, .disabled = !can})) {
            if (opts_.demo_mode) { const auto k = static_cast<FaultKind>(fault_kind_); if (k == FaultKind::none) clear_pin_fault(static_cast<uint32_t>(fault_net_)); else inject_pin_fault(static_cast<uint32_t>(fault_net_), k); }
            else if (!controls_.command(pack_fault_inject({static_cast<uint32_t>(fault_net_), static_cast<FaultKind>(fault_kind_), 0xFFFFFFFFFFFFFFFFULL}))) fail_queue_full("Command queue full: fault inject dropped; retry");
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::studio_button(ui_ctx_, "##FaultClr", {.label = "Repair all", .icon = ui::IconId::Clear, .tooltip = "Remove every fault", .tone = ui::BtnTone::Tonal, .disabled = !can})) {
            if (opts_.demo_mode) { for (std::size_t i = 0; i < demo_pmod_faults_.size(); ++i) if (demo_pmod_faults_[i]) clear_pin_fault(kPmodBaseNetId + static_cast<uint32_t>(i)); }
            else if (!controls_.command(pack_fault_clear(0xFFFFFFFFu))) fail_queue_full("Command queue full: fault clear dropped; retry");
        }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
        if (opts_.demo_mode) {
            bool any = false;
            { ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 13); for (std::size_t i = 0; i < demo_pmod_faults_.size(); ++i) if (demo_pmod_faults_[i]) { const uint32_t nid = kPmodBaseNetId + static_cast<uint32_t>(i); const auto* pm = find_pmod_pin_meta(nid); ImGui::BulletText("Net %u (%s): %s", nid, pm ? pm->name : "Pmod", pmod_fault_label(demo_pmod_faults_[i])); any = true; } }
            if (!any) ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, "Nothing is broken. In the demo, only Pmod pins react.");
        } else if (analyzer_status_.active_fault_mask) {
            ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 13);
            for (uint32_t i = 0; i < analyzer_max_nets; ++i) if (analyzer_status_.active_fault_mask & (1ULL << i)) { const auto nm = trace::analyzer_net_name(i); ImGui::BulletText("Net %u (%.*s): %s", i, static_cast<int>(nm.size()), nm.data(), fault_kind_name(static_cast<FaultKind>(analyzer_status_.net_fault_kind[i])).data()); }
        } else ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, is_live ? "Nothing is broken." : "Open a project to try faults on your design.");
    }
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f))); ui::section_label(ui_ctx_, "Saved setup", false);
    {
        ui::ScopedCard card(ui_ctx_, "##CardWs");
        { ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 13); ImGui::SetNextItemWidth(ui_ctx_.card.width); ImGui::InputText("##WsPath", workspace_path_buf_, sizeof(workspace_path_buf_)); }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
        if (ui::studio_button(ui_ctx_, "##WsSave", {.label = "Save", .tooltip = "Save switches, trigger, camera, layout, probes and Pmod cards to this file", .tone = ui::BtnTone::Tonal})) save_workspace_file(workspace_path_buf_);
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::studio_button(ui_ctx_, "##WsLoad", {.label = "Load", .tooltip = "Restore the setup from this file", .tone = ui::BtnTone::Tonal})) (void)apply_workspace_file(workspace_path_buf_, false);
        if (!workspace_status_.empty()) ui::text_colored(ui_ctx_, FontRole::Sans, 13, t.text_secondary, workspace_status_.c_str());
    }
}

// ============================================================================
// VGA Monitor (Docked & Floating)
// ============================================================================
std::string Bench3dApp::vga_footer_text(bool vga_conn) const {
    if (vga_.has_frame && vga_.info.width && vga_.info.height) {
        const auto* m = find_vga_mode(vga_.info.timing_id); char pclk[24], ln[40] = "", fps[32] = "", buf[224];
        if (vga_.info.rows_valid < vga_.info.height) std::snprintf(ln, sizeof(ln), " (%u/%u ln)", vga_.info.rows_valid, vga_.info.height);
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) std::snprintf(fps, sizeof(fps), " \xC2\xB7 %.1f fps", vga_.fps_ema);
        std::snprintf(buf, sizeof(buf), "%s \xC2\xB7 %ux%u%s \xC2\xB7 HS%c VS%c \xC2\xB7 %s \xC2\xB7 f#%llu%s", m ? m->name : "Custom Raw", vga_.info.width, vga_.info.height, ln,
                      (vga_.info.flags & kVgaFrameHsyncPositive) ? '+' : '-', (vga_.info.flags & kVgaFrameVsyncPositive) ? '+' : '-',
                      vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8), static_cast<unsigned long long>(vga_.info.frame_seq), fps);
        return buf;
    }
    const auto src = static_cast<VgaSource>(vga_.source);
    return (!opts_.demo_mode && !client_) ? "12-bit RGB444 \xC2\xB7 Disconnected" : (!opts_.demo_mode && !vga_conn) ? "12-bit RGB444 \xC2\xB7 Channel unavailable"
         : src == VgaSource::NoVgaPorts ? "12-bit RGB444 \xC2\xB7 No vga_* ports in model" : src == VgaSource::Retired ? "12-bit RGB444 \xC2\xB7 Session retired" : "12-bit RGB444 \xC2\xB7 Waiting for frame";
}

void Bench3dApp::draw_vga_save_button(const char* id, float sz) {
    const bool can = vga_.has_frame && vga_.info.width && vga_.info.height; const auto sig = static_cast<VgaSignal>(vga_.signal);
    const bool live_sig = board_power_on_ && (opts_.demo_mode || (client_ && client_->vga_attached() && static_cast<VgaSource>(vga_.source) == VgaSource::Live && (sig == VgaSignal::Locked || sig == VgaSignal::Locking)));
    char tip[96];
    if (!can) std::snprintf(tip, sizeof(tip), "Save PNG \xC2\xB7 no frame yet");
    else std::snprintf(tip, sizeof(tip), live_sig ? "Save PNG \xC2\xB7 frame #%llu at native resolution" : "Save last frame #%llu", static_cast<unsigned long long>(vga_.info.frame_seq));
    if (ui::ghost_icon_button(ui_ctx_, id, ui::IconId::Save, tip, nullptr, sz, false, !can)) save_vga_png();
}

void Bench3dApp::save_vga_png() {
    if (vga_.has_frame && vga_.info.width && vga_.info.height) save_timestamped_png("vga_", vga_.info.width, vga_.info.height, vga_.rgba.data(), "VGA PNG");
}

void Bench3dApp::draw_vga_controls_row(float content_w, bool raw) {
    const ThemeTokens& t = *ui_ctx_.theme; const float h = ui_ctx_.px(28.0f), gap = ui_ctx_.px(2.0f), ggap = ui_ctx_.px(6.0f);
    const bool have = vga_.has_frame && vga_.info.width && vga_.info.height, known = vga_last_screen_w_ > 0.0f && vga_last_screen_h_ > 0.0f;
    const int k = (have && known) ? std::max(0, std::min(static_cast<int>(std::floor(vga_last_screen_w_ / static_cast<float>(vga_.info.width))), static_cast<int>(std::floor(vga_last_screen_h_ / static_cast<float>(vga_.info.height))))) : 0;
    const bool int_fits = !have || !known || k >= 1, sc_int = vga_.integer_scale && int_fits;
    char int_lbl[32]; if (have && known && k >= 1) std::snprintf(int_lbl, sizeof(int_lbl), "Exact %d\xC3\x97", k); else std::snprintf(int_lbl, sizeof(int_lbl), "Exact");
    struct Choice { const char *id, *lbl, *tip; bool active, dis; int act; };
    const std::array<std::array<Choice, 2>, 3> groups{{
        {{{"##VgaFit", "Fit", "Scale the frame to fit the screen", !sc_int, false, 0}, {"##VgaInt", int_lbl, int_fits ? "Every signal pixel becomes a whole number of screen pixels" : "Needs more room: this area is smaller than the picture", sc_int, !int_fits, 1}}},
        {{{"##VgaCrisp", "Crisp", "Hard pixel edges", !vga_.linear, false, 2}, {"##VgaSmooth", "Smooth", "Blend neighbouring pixels", vga_.linear, false, 3}}},
        {{{"##VgaAsp43", "4:3", raw ? "4:3 CRT aspect for custom raw raster" : "Aspect applies to custom raw raster modes", vga_.aspect_4x3, !raw, 4}, {"##VgaAspSq", "Square", raw ? "Square pixels for custom raw raster" : "Aspect applies to custom raw raster modes", !vga_.aspect_4x3, !raw, 5}}},
    }};
    const ImVec2 start = ImGui::GetCursorScreenPos(); float x = start.x, y = start.y; ImDrawList* dl = ImGui::GetWindowDrawList();
    const float sep_w = ui::text_size(ui_ctx_, FontRole::Sans, 13, "\xC2\xB7").x + ggap * 2.0f;
    for (std::size_t g = 0, ng = raw ? 3u : 2u; g < ng; ++g) {
        float gw = 0.0f; for (const auto& c : groups[g]) gw += ui::studio_button_width(ui_ctx_, {.label = c.lbl}) + gap;
        if (g > 0u && x + sep_w + gw > start.x + content_w + 0.5f) { x = start.x; y += h + ui_ctx_.px(4.0f); }
        else if (g > 0u) { ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, x + ggap, y + h * 0.5f, t.text_tertiary, "\xC2\xB7"); x += sep_w; }
        for (const auto& c : groups[g]) {
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            const ui::BtnSpec bs{.label = c.lbl, .tooltip = c.tip, .tone = c.active ? ui::BtnTone::Selected : ui::BtnTone::Ghost, .height = 28.0f, .disabled = c.dis};
            if (ui::studio_button(ui_ctx_, c.id, bs) && !c.active) {
                if (c.act <= 1) vga_.integer_scale = (c.act == 1); else if (c.act <= 3) { vga_.linear = (c.act == 3); vga_.tex_dirty = true; } else vga_.aspect_4x3 = (c.act == 4);
                external_dirty_ = true;
            }
            x += ui::studio_button_width(ui_ctx_, bs) + gap;
        }
    }
    ImGui::SetCursorScreenPos(start); ImGui::Dummy(ImVec2(content_w, (y + h) - start.y));
}

void Bench3dApp::draw_vga_screen(const ImVec2& b0, const ImVec2& b1, bool raw) {
    const ThemeTokens& t = *ui_ctx_.theme; ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::crisp_frame(dl, ui_ctx_, b0, b1, ui::to_imu32(t.well), 0u, ui_ctx_.px(8.0f));
    const float bpad = ui_ctx_.px(12.0f), lip = ui_ctx_.px(20.0f);
    const ImVec2 s0(b0.x + bpad, b0.y + bpad), s1(std::max(s0.x + 1.0f, b1.x - bpad), std::max(s0.y + 1.0f, b1.y - lip));
    dl->AddRectFilled(s0, s1, IM_COL32(0, 0, 0, 255), ui_ctx_.px(3.0f));
    ui::draw_text_center(dl, ui_ctx_, FontRole::Mono, 11, ImVec2((b0.x + b1.x) * 0.5f, s1.y + lip * 0.5f), t.text_tertiary, "J10 \xC2\xB7 DE-15");

    const bool conn = client_ && client_->vga_attached(); const auto src = static_cast<VgaSource>(vga_.source); const auto sig = static_cast<VgaSignal>(vga_.signal);
    vga_last_screen_w_ = s1.x - s0.x; vga_last_screen_h_ = s1.y - s0.y;
    if (board_power_on_ && vga_.has_frame && vga_.info.width && vga_.info.height && renderer_.vga_texture_id() &&
        (opts_.demo_mode || (conn && src == VgaSource::Live && (sig == VgaSignal::Locked || sig == VgaSignal::Locking)))) {
        const float sw = vga_last_screen_w_, sh = vga_last_screen_h_, asp = (raw && !vga_.aspect_4x3) ? (static_cast<float>(vga_.info.width) / static_cast<float>(vga_.info.height)) : (4.0f / 3.0f);
        const uint32_t k = vga_.integer_scale ? std::min(static_cast<uint32_t>(std::max(0.0f, std::floor(sw / static_cast<float>(vga_.info.width)))), static_cast<uint32_t>(std::max(0.0f, std::floor(sh / static_cast<float>(vga_.info.height))))) : 0u;
        const float dw = k >= 1u ? static_cast<float>(vga_.info.width * k) : (sw / sh > asp ? sh * asp : sw);
        const float dh = k >= 1u ? static_cast<float>(vga_.info.height * k) : (sw / sh > asp ? sh : sw / asp);
        const float iw = std::clamp(ui_ctx_.snap(dw), 1.0f, sw), ih = std::clamp(ui_ctx_.snap(dh), 1.0f, sh);
        ImGui::SetCursorScreenPos(ImVec2(ui_ctx_.snap(s0.x + (sw - iw) * 0.5f), ui_ctx_.snap(s0.y + (sh - ih) * 0.5f)));
        ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.vga_texture_id())), ImVec2(iw, ih));
        return;
    }
    const char *head = "No Signal", *sub = "Drive vga_hs / vga_vs / vga_r / vga_g / vga_b on J10";
    if (!opts_.demo_mode && !client_) { head = "Disconnected"; sub = "Waiting for live simulation session"; }
    else if (!opts_.demo_mode && !conn) { head = "VGA Channel Unavailable"; sub = "Supervisor did not expose VGA monitor SHM"; }
    else if (src == VgaSource::NoVgaPorts) { head = "No VGA Ports"; sub = "Active bitstream has no vga_* ports on J10"; }
    else if (src == VgaSource::Retired) { head = "Session Retired"; sub = "Worker exited or restarted"; }
    else if (src == VgaSource::Unbound) { head = "Binding VGA..."; sub = "Waiting for worker VGA source"; }
    else if (sig == VgaSignal::OutOfRange) { head = "Out of Range"; sub = "Timing exceeds 1024x768 monitor envelope"; }
    else if (sig == VgaSignal::HsyncOnly) { head = "Syncing..."; sub = "HSYNC detected; waiting for VSYNC lock"; }
    else if (sig == VgaSignal::Locking) { head = "Locking..."; sub = "Capturing initial frame"; }
    const ImVec2 hs = ui::text_size(ui_ctx_, FontRole::Semi, 15, head), ss = ui::text_size(ui_ctx_, FontRole::Sans, 13, sub);
    const float cx = (s0.x + s1.x) * 0.5f, gap = ui_ctx_.px(6.0f), ty = (s0.y + s1.y - hs.y - gap - ss.y) * 0.5f;
    dl->PushClipRect(s0, s1, true);
    ui::draw_text(dl, ui_ctx_, FontRole::Semi, 15, ImVec2(cx - hs.x * 0.5f, ty), ColorRgba(0.902f, 0.914f, 0.929f, 1.0f), head);
    ui::draw_text(dl, ui_ctx_, FontRole::Sans, 13, ImVec2(cx - ss.x * 0.5f, ty + hs.y + gap), ColorRgba(0.714f, 0.737f, 0.773f, 1.0f), sub);
    dl->PopClipRect();
}

void Bench3dApp::draw_vga_telemetry_card(const ImVec2& p0, float w, float max_h, bool vga_conn) {
    const ThemeTokens& t = *ui_ctx_.theme; std::array<std::pair<const char*, std::string>, 7> rows{}; std::size_t n = 0; char buf[96], pclk[24];
    rows[n++] = {"Source", opts_.demo_mode ? "Demo \xC2\xB7 SMPTE test pattern" : (!client_ ? "Disconnected" : (!vga_conn ? "Channel unavailable" : "Live RTL"))};
    if (vga_.has_frame && vga_.info.width && vga_.info.height) {
        const auto* m = find_vga_mode(vga_.info.timing_id); rows[n++] = {"Mode", m ? m->name : "Custom raw raster"};
        if (vga_.info.rows_valid < vga_.info.height) std::snprintf(buf, sizeof(buf), "%u \xC3\x97 %u (%u/%u lines)", vga_.info.width, vga_.info.height, vga_.info.rows_valid, vga_.info.height);
        else std::snprintf(buf, sizeof(buf), "%u \xC3\x97 %u", vga_.info.width, vga_.info.height);
        rows[n++] = {"Raster", buf}; rows[n++] = {"Pixel clock", vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8)};
        std::snprintf(buf, sizeof(buf), "HS%c  VS%c", (vga_.info.flags & kVgaFrameHsyncPositive) ? '+' : '-', (vga_.info.flags & kVgaFrameVsyncPositive) ? '+' : '-'); rows[n++] = {"Sync", buf};
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) std::snprintf(buf, sizeof(buf), "#%llu \xC2\xB7 %.1f fps", static_cast<unsigned long long>(vga_.info.frame_seq), vga_.fps_ema);
        else std::snprintf(buf, sizeof(buf), "#%llu", static_cast<unsigned long long>(vga_.info.frame_seq));
        rows[n++] = {"Frame", buf};
    } else rows[n++] = {"Signal", vga_footer_text(vga_conn)};
    rows[n++] = {"Colour", vga_.linear ? "12-bit RGB444 \xC2\xB7 smooth" : "12-bit RGB444 \xC2\xB7 crisp"};

    const float th = ui_ctx_.px(24.0f), rh = ui_ctx_.px(22.0f), rfit = std::floor((max_h - th) / rh);
    if (rfit >= 3.0f) n = std::min(n, static_cast<std::size_t>(rfit));
    const float bh = th + rh * static_cast<float>(n);
    if (rfit < 3.0f || bh > max_h) {
        ImGui::SetCursorScreenPos(p0); ui::ScopedFont sf(ui_ctx_, FontRole::Mono, 12); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", vga_footer_text(vga_conn).c_str()); ImGui::PopTextWrapPos(); return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList(); ui::draw_text(dl, ui_ctx_, FontRole::Semi, 13, p0, t.text_primary, "Signal");
    const float kw = ui_ctx_.px(92.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const float y = p0.y + th + rh * static_cast<float>(i);
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, p0.x, y + rh * 0.5f, t.text_secondary, rows[i].first);
        dl->PushClipRect(ImVec2(p0.x + kw, y), ImVec2(p0.x + w, y + rh), true);
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Mono, 12, p0.x + kw, y + rh * 0.5f, t.text_primary, rows[i].second.c_str());
        dl->PopClipRect();
    }
    ImGui::SetCursorScreenPos(p0); ImGui::Dummy(ImVec2(w, bh));
}

void Bench3dApp::draw_vga_monitor(const WorkbenchRects& rects, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const bool docked = !layout_.vga_popped_out && rects.side_stage.w > 0.0f && rects.side_stage.h > 0.0f, conn = client_ && client_->vga_attached();
    const VgaHeadline head = describe_vga_headline(opts_.demo_mode, conn, vga_.source, vga_.signal, vga_.info, vga_.has_frame, t, board_power_on_);
    const bool raw = vga_.has_frame && (vga_.info.flags & kVgaFrameRawRaster);
    auto draw_status = [&](ImDrawList* dl, float x0, float y0, float h, float max_w) {
        const float ds = ui_ctx_.px(12.0f); if (max_w <= ds + ui_ctx_.px(24.0f)) return;
        dl->AddCircleFilled(ui_ctx_.snap(ImVec2(x0 + ui_ctx_.px(3.0f), y0 + h * 0.5f)), ui_ctx_.px(3.0f), ui::to_imu32(head.dot), 12);
        dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + max_w, y0 + h), true);
        ui::draw_text_mid(dl, ui_ctx_, FontRole::Sans, 13, x0 + ds, y0 + h * 0.5f, t.text_secondary, head.text.c_str());
        dl->PopClipRect();
    };

    if (docked) {
        const Rect& st = rects.side_stage;
        ui::ScopedWindow win("##VgaMonitorDocked", ImVec2(st.x, st.y), ImVec2(st.w, st.h), ui::kChromeFlags | ImGuiWindowFlags_NoFocusOnAppearing, ImVec2(0, 0), 0.0f, 0.0f, t.chrome);
        if (!win) return;
        ImDrawList* dl = ImGui::GetWindowDrawList(); ui::crisp_vline(dl, ui_ctx_, ui_ctx_.snap(st.x), st.y, st.y + st.h, ui::to_imu32(t.hairline));
        const float ins = ui_ctx_.px(14.0f), hdr_h = ui_ctx_.px(44.0f), my = st.y + hdr_h * 0.5f, isz = 28.0f, igap = ui_ctx_.px(4.0f);
        const float tw = ui::draw_text_mid(dl, ui_ctx_, FontRole::Semi, 14, st.x + ins, my, t.text_primary, "VGA \xC2\xB7 J10").x;
        const float iw = ui_ctx_.px(isz) * 3.0f + igap * 2.0f, ix0 = st.x + st.w - ins + ui_ctx_.px(4.0f) - iw, sx = st.x + ins + tw + ui_ctx_.px(16.0f);
        draw_status(dl, sx, st.y, hdr_h, ix0 - ui_ctx_.px(8.0f) - sx);
        const float iy = std::round(my - ui_ctx_.px(isz) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(ix0, iy)); draw_vga_save_button("##VgaSavePng", isz);
        ImGui::SetCursorScreenPos(ImVec2(ix0 + ui_ctx_.px(isz) + igap, iy));
        if (ui::ghost_icon_button(ui_ctx_, "##VgaPopOut", ui::IconId::PopOut, "Pop out \xC2\xB7 float the monitor over the board", nullptr, isz)) { layout_.vga_popped_out = true; set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench); vga_.open = external_dirty_ = true; }
        ImGui::SetCursorScreenPos(ImVec2(ix0 + (ui_ctx_.px(isz) + igap) * 2.0f, iy));
        if (ui::ghost_icon_button(ui_ctx_, "##VgaDockClose", ui::IconId::Close, "Close the VGA monitor (back to Bench)", nullptr, isz)) close_vga_monitor();

        const float cw = std::max(ui_ctx_.px(120.0f), st.w - ins * 2.0f); ImGui::SetCursorScreenPos(ImVec2(st.x + ins, st.y + hdr_h)); draw_vga_controls_row(cw, raw);
        const float by0 = ImGui::GetItemRectMax().y + ui_ctx_.px(8.0f), sb = st.y + st.h - ui_ctx_.px(6.0f), bpad = ui_ctx_.px(12.0f), lip = ui_ctx_.px(20.0f), bw = std::max(ui_ctx_.px(80.0f), st.w - ins * 2.0f);
        const float sh = std::min(std::round((bw - bpad * 2.0f) * 0.75f), std::max(ui_ctx_.px(60.0f), sb - by0 - bpad - lip - ui_ctx_.px(40.0f)));
        const ImVec2 b0(st.x + ins, by0), b1(st.x + ins + bw, by0 + bpad + sh + lip);
        draw_vga_screen(b0, b1, raw); draw_vga_telemetry_card(ImVec2(st.x + ins, b1.y + ui_ctx_.px(16.0f)), cw, sb - b1.y - ui_ctx_.px(16.0f), conn);
        return;
    }

    const Rect& sr = rects.safe_viewport; const float pad = ui_ctx_.px(10.0f);
    const Rect bnd = (sr.w > ui_ctx_.px(64.0f) && sr.h > ui_ctx_.px(64.0f)) ? sr : Rect{0, 0, std::max(1.0f, win_w), std::max(1.0f, win_h)};
    const float av_w = std::max(ui_ctx_.px(160.0f), bnd.w - pad * 2.0f), av_h = std::max(ui_ctx_.px(140.0f), bnd.h - pad * 2.0f);
    const float min_w = std::min(ui_ctx_.px(320.0f), av_w), min_h = std::min(ui_ctx_.px(260.0f), av_h);
    const float def_w = std::clamp(ui_ctx_.px(536.0f), min_w, av_w), def_h = std::clamp(ui_ctx_.px(488.0f), min_h, std::max(min_h, std::min(av_h, bnd.h - pad - ui_ctx_.px(64.0f))));
    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, min_h), ImVec2(av_w, av_h)); ImGui::SetNextWindowSize(ImVec2(def_w, def_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(std::round(bnd.x + bnd.w - def_w - pad), std::round(bnd.y + pad)), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f); ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(10.0f)); ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, ui_ctx_.px(8.0f)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.raised, 0.99f)); ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.hairline_float));
    bool keep_open = true, vis = false;
    { ui::ScopedFont sf(ui_ctx_, FontRole::Semi, 13); vis = ImGui::Begin("VGA \xC2\xB7 J10##VgaMonitorFloat", &keep_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse); }
    if (vis) {
        ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize(); const ImVec2 cs(std::clamp(ws.x, min_w, av_w), std::clamp(ws.y, min_h, av_h));
        if (std::abs(cs.x - ws.x) > 0.5f || std::abs(cs.y - ws.y) > 0.5f) { ImGui::SetWindowSize(cs); ws = cs; }
        const ImVec2 cp(std::round(std::clamp(wp.x, bnd.x + pad, std::max(bnd.x + pad, bnd.x + bnd.w - ws.x - pad))), std::round(std::clamp(wp.y, bnd.y + pad, std::max(bnd.y + pad, bnd.y + bnd.h - ws.y - pad))));
        if (std::abs(cp.x - wp.x) > 0.5f || std::abs(cp.y - wp.y) > 0.5f) ImGui::SetWindowPos(cp);

        const float cw = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x), rh = ui_ctx_.px(28.0f); const ImVec2 r0 = ImGui::GetCursorScreenPos();
        const ui::BtnSpec bdock{.label = "Dock", .tooltip = "Dock the monitor beside the board (Video workspace, Ctrl+3)", .height = 28.0f};
        const float dw = ui::studio_button_width(ui_ctx_, bdock), sx = r0.x + cw - dw - ui_ctx_.px(32.0f);
        draw_status(ImGui::GetWindowDrawList(), r0.x, r0.y, rh, sx - ui_ctx_.px(6.0f) - r0.x);
        ImGui::SetCursorScreenPos(ImVec2(sx, r0.y)); draw_vga_save_button("##VgaSavePngFloat", 28.0f);
        ImGui::SetCursorScreenPos(ImVec2(r0.x + cw - dw, r0.y)); if (ui::studio_button(ui_ctx_, "##VgaDock", bdock)) { layout_.vga_popped_out = false; set_workspace_mode(WorkspaceMode::Video); }
        ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + rh + ui_ctx_.px(4.0f))); draw_vga_controls_row(cw, raw);

        const std::string ftxt = vga_footer_text(conn);
        const float fres = ui_ctx_.px(3.0f) + ImGui::GetStyle().ItemSpacing.y + std::max(ui::text_size(ui_ctx_, FontRole::Mono, 12, "M").y, ui::text_size(ui_ctx_, FontRole::Mono, 12, ftxt.c_str(), cw).y);
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
        const ImVec2 b0 = ImGui::GetCursorScreenPos(), b1(b0.x + cw, b0.y + std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - fres));
        draw_vga_screen(b0, b1, raw); ImGui::SetCursorScreenPos(ImVec2(b0.x, b1.y)); ImGui::Dummy(ImVec2(cw, ui_ctx_.px(3.0f)));
        ui::text_colored(ui_ctx_, FontRole::Mono, 12, t.text_secondary, ftxt.c_str(), true);
    }
    ImGui::End(); ImGui::PopStyleColor(2); ImGui::PopStyleVar(3);
    if (!keep_open) close_vga_monitor();
}

} // namespace vzlab::bench3d_app

#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/waveform.hpp"
#include "trace/analyzer.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

namespace {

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
    case kLaneNetClk:      return "clk";
    case kLaneNetSwitches: return "SW[7:0]";
    case kLaneNetLeds:     return "LD[7:0]";
    case kLaneNetButtons:  return "BTN[4:0]";
    case kLaneNetSpiSclk:  return "spi_sclk";
    case kLaneNetSpiCsN:   return "spi_cs_n";
    case kLaneNetSpiMosi:  return "spi_mosi";
    case kLaneNetI2cScl:   return "i2c_scl";
    case kLaneNetI2cSda:   return "i2c_sda";
    default:               return "net";
    }
}

} // namespace

void Bench3dApp::draw_bottom_drawer(const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float pad = ui_ctx_.px(12.0f), tb_h = ui_ctx_.px(44.0f), ctrl_h = ui_ctx_.px(28.0f);
    const float row_step = ui_ctx_.px(36.0f), ruler_h = ui_ctx_.px(28.0f);
    const float lane_min_h = ui_ctx_.px(34.0f), lane_max_h = ui_ctx_.px(56.0f), min_wave_h = ruler_h + ui_ctx_.px(96.0f);

    const bool is_live = live(), offline = !opts_.demo_mode && !is_live;
    const bool is_armed = opts_.demo_mode ? demo_armed_ : (is_live && (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered));
    const bool is_trig = !opts_.demo_mode && is_live && analyzer_status_.state == AnalyzerState::triggered;
    const bool is_free = opts_.demo_mode ? demo_freerun_ : (is_live && analyzer_status_.state == AnalyzerState::freerun);
    const bool is_cap = opts_.demo_mode ? (!demo_armed_ && demo_trigger_ps_.has_value()) : (is_live && analyzer_status_.state == AnalyzerState::captured);
    if (is_free) scope_continuous_ = true;
    const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;
    if (opts_.demo_mode) demo_poll_clock_trigger();

    // Rebuild incremental per-net event index ONLY when the event vector changed.
    const EventSliceKey ev_key = make_event_key(events);
    if (ev_key != wave_index_.key) {
        wave_index_.key = ev_key;
        for (auto& v : wave_index_.by_net) v.clear();
        for (std::size_t i = 0; i < events.size(); ++i) {
            if (events[i].net_id < wave_index_.by_net.size()) wave_index_.by_net[events[i].net_id].push_back(static_cast<uint32_t>(i));
        }
    }
    if (ev_key != wave_cache_key_) {
        wave_cache_key_ = ev_key;
        wave_cache_.clear();
    }

    const uint64_t last_ev_ps = events.empty() ? 0ULL : events.back().time_ps;
    const uint64_t scope_now_ps = opts_.demo_mode ? demo_scope_now_ps()
        : ((has_snapshot_ && !is_cap && !analyzer_paused_) ? std::max(snapshot_.time_ps, last_ev_ps) : last_ev_ps);
    const std::optional<uint64_t> trig_now = analyzer_paused_ ? frozen_trigger_ps_
        : (opts_.demo_mode ? demo_trigger_ps_ : (analyzer_status_.trigger_hit ? std::make_optional(analyzer_status_.trigger_time_ps) : std::nullopt));
    const bool trig_over = trig_now && !events.empty() && !trigger_retained(*trig_now, events.front().time_ps);

    const float dot_r = ui_ctx_.px(3.0f), dot_slot = ui_ctx_.px(12.0f), icon_btn = ui_ctx_.px(28.0f);
    const char* st_ghost = is_trig ? "Triggered \xC2\xB7 acquiring"
                         : is_armed ? "\xE2\x97\x8C Armed \xC2\xB7 waiting for trigger"
                         : is_free  ? "Capturing" : nullptr;
    const ColorRgba st_dot = (is_trig || is_armed) ? t.warn : (is_free ? t.live : t.text_tertiary);
    const char* st_tip = is_trig ? "Trigger hit \xC2\xB7 collecting post-trigger events \xC2\xB7 click to stop (A)"
                       : is_armed ? "Waiting for the trigger condition \xC2\xB7 click to stop waiting (A)"
                       : "Capturing continuously \xC2\xB7 click to stop";

    std::string st_txt_s;
    const char* st_txt = nullptr;
    ColorRgba st_txt_dot = t.text_tertiary;
    if (offline) { st_txt = "Offline"; st_txt_dot = t.fault; }
    else if (is_cap) {
        st_txt_s = "Captured";
        if (trig_now) st_txt_s += trig_over ? " \xC2\xB7 trigger overwritten" : (" \xC2\xB7 trigger @ " + format_time_ps(*trig_now));
        st_txt = st_txt_s.c_str(); st_txt_dot = trig_over ? t.warn : t.live;
    }

    const TriggerKind cur_kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
    const bool need_trig = !scope_continuous_ && cur_kind == TriggerKind::none;
    const bool cap_dis = offline || need_trig;
    const char* cap_tip = offline ? "Capture needs Demo or a live worker"
                        : need_trig ? "Choose a trigger condition first (Trigger on \xE2\x80\xA6)"
                        : (scope_continuous_ ? "Capture continuously" : "Capture once, when the trigger condition happens (A)");

    static constexpr std::array<const char*, 2> kModes{"One-shot", "Continuous"};
    static constexpr const char* kKinds[] = {"Off", "\xE2\x86\x91 rising", "\xE2\x86\x93 falling", "\xE2\x86\x95 any edge", "= value", "has X", "has Z"};
    const unsigned net_bits = canonical_net_width(selected_net_);
    const bool show_bit = trigger_needs_bit_selector(cur_kind, net_bits);
    std::vector<std::string> bit_names;
    if (show_bit) {
        static constexpr std::array<const char*, 5> kBtn{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
        for (unsigned b = 0; b < net_bits; ++b) {
            char nb[16];
            if (selected_net_ == static_cast<int>(kLaneNetSwitches)) std::snprintf(nb, sizeof(nb), "SW%u", b);
            else if (selected_net_ == static_cast<int>(kLaneNetLeds)) std::snprintf(nb, sizeof(nb), "LD%u", b);
            else if (selected_net_ == 17 && b < 5u) std::snprintf(nb, sizeof(nb), "%s", kBtn[b]);
            else std::snprintf(nb, sizeof(nb), "bit %u", b);
            bit_names.emplace_back(nb);
        }
    }
    int sel_bit = std::clamp(trigger_selected_bit(workspace_cfg_.trigger.mask & net_bus_mask(net_bits)), 0, static_cast<int>(std::max(1u, net_bits)) - 1);
    const bool show_val = (cur_kind == TriggerKind::value_eq);
    const uint64_t val_mask = net_bus_mask(net_bits);
    char val_txt[40]{};
    if (show_val) {
        const uint64_t m = workspace_cfg_.trigger.mask;
        const auto ev_v = static_cast<unsigned long long>(workspace_cfg_.trigger.expected & val_mask);
        if (net_bits == 1u) std::snprintf(val_txt, sizeof(val_txt), "= %llu", ev_v & 1ULL);
        else if (m && !(m & ~val_mask) && m != val_mask) std::snprintf(val_txt, sizeof(val_txt), "= 0x%02llX & 0x%02llX", ev_v, static_cast<unsigned long long>(m));
        else std::snprintf(val_txt, sizeof(val_txt), "= 0x%02llX", ev_v);
    }

    const ui::BtnSpec cap_btn{.label = "Capture", .icon = ui::IconId::Record, .tooltip = cap_tip, .shortcut = "A", .tone = ui::BtnTone::Run, .height = 28.0f, .icon_px = 12.0f, .disabled = cap_dis};
    float st_ghost_w = 0.0f, st_txt_w = 0.0f, mode_w = 0.0f, net_w = 0.0f, kind_w = 0.0f, bit_w = 0.0f, bit_lbl_w = 0.0f, val_tw = 0.0f;
    ImVec2 on_sz{};
    if (st_ghost) { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); st_ghost_w = std::round(ui_ctx_.px(20.0f) + dot_slot + ImGui::CalcTextSize(st_ghost).x); }
    {
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
        if (st_txt) st_txt_w = std::round(dot_slot + ImGui::CalcTextSize(st_txt).x);
        mode_w = std::round(ImGui::CalcTextSize(kModes[scope_continuous_ ? 1 : 0]).x + ui_ctx_.px(28.0f));
        on_sz = ImGui::CalcTextSize("Trigger on");
        net_w = std::round(ImGui::CalcTextSize(kCanonicalNetItems[std::clamp(selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1)]).x + ui_ctx_.px(28.0f));
        kind_w = std::round(ImGui::CalcTextSize(kKinds[static_cast<int>(cur_kind)]).x + ui_ctx_.px(28.0f));
        if (show_bit) {
            bit_w = std::round(ImGui::CalcTextSize(bit_names[static_cast<std::size_t>(sel_bit)].c_str()).x + ui_ctx_.px(28.0f));
            bit_lbl_w = std::round(ImGui::CalcTextSize("bit").x + ui_ctx_.px(2.0f));
        }
    }
    if (show_val) { ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_px(13)); val_tw = ImGui::CalcTextSize(val_txt).x; }
    const float primary_w = st_ghost ? st_ghost_w : ui::studio_button_width(ui_ctx_, cap_btn);
    const float val_w = !show_val ? 0.0f : (net_bits == 1u ? std::round(val_tw + ui_ctx_.px(20.0f)) : std::round(icon_btn * 2.0f + val_tw + ui_ctx_.px(12.0f)));
    const float pct_w = ui_ctx_.px(46.0f), r_gap = ui_ctx_.px(4.0f), l_gap = ui_ctx_.px(8.0f), on_gap = ui_ctx_.px(4.0f);
    const float right_w = icon_btn * 5.0f + pct_w + r_gap * 4.0f;

    std::vector<float> left_items{primary_w};
    if (st_txt) left_items.push_back(st_txt_w);
    left_items.push_back(mode_w);
    left_items.push_back(on_sz.x + on_gap + net_w + on_gap + kind_w + (show_bit ? on_gap + bit_lbl_w + bit_w : 0.0f));
    if (show_val) left_items.push_back(val_w);

    auto sim_rows = [&](float aw, bool& single) {
        float tot = 0.0f;
        for (float w : left_items) tot += w + l_gap;
        single = (tot + ui_ctx_.px(16.0f) + right_w <= aw + 0.5f);
        if (single) return 1;
        int rows = 1; float x = 0.0f;
        for (float w : left_items) { if (x > 0.5f && x + w > aw + 0.5f) { x = 0.0f; ++rows; } x += w + l_gap; }
        if (x > 0.5f && x + right_w > aw + 0.5f) ++rows;
        return rows;
    };
    const float inner_h = r.h - 2.0f * pad;
    bool est_s = false;
    const bool cramped = (inner_h - (tb_h + static_cast<float>(sim_rows(std::max(ui_ctx_.px(160.0f), r.w - 2.0f * pad), est_s) - 1) * row_step)) < min_wave_h;

    ImGuiWindowFlags dflags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollWithMouse;
    if (!cramped) dflags |= ImGuiWindowFlags_NoScrollbar;
    ui::ScopedWindow win("##BottomAnalyzer", ImVec2(r.x, r.y), ImVec2(r.w, r.h), dflags, ImVec2(pad, 0.0f), 0.0f, -1.0f, t.chrome);
    if (!cramped && ImGui::GetScrollY() != 0.0f) ImGui::SetScrollY(0.0f);
    ImDrawList* win_dl = ImGui::GetWindowDrawList();
    ui::hairline(win_dl, ui_ctx_, ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y));

    constexpr uint64_t kMaxSpan = 100'000'000'000'000ULL, kMaxU64 = std::numeric_limits<uint64_t>::max();
    auto set_range = [&](uint64_t st, uint64_t sp) {
        const uint64_t cs = std::clamp<uint64_t>(sp, 1000ULL, kMaxSpan);
        view_start_ps_ = std::min(st, kMaxU64 - cs); view_end_ps_ = view_start_ps_ + cs;
    };
    auto fit_wave = [&]() {
        if (events.empty() && opts_.demo_mode && demo_time_ps_ > 0u) {
            set_range(0u, std::max<uint64_t>(100'000ULL, demo_time_ps_));
        } else if (!events.empty()) {
            uint64_t mn = events.front().time_ps, mx = events.back().time_ps;
            if (trig_now && trigger_retained(*trig_now, mn)) mx = std::max(mx, *trig_now);
            if (opts_.demo_mode) mx = std::max(mx, demo_scope_now_ps());
            set_range(mn, std::clamp<uint64_t>(mx > mn ? mx - mn : 100'000ULL, 100'000ULL, kMaxSpan));
        } else return;
        base_span_ps_ = std::max<uint64_t>(1000ULL, view_end_ps_ - view_start_ps_);
    };
    if (pending_view_range_) { set_range(pending_view_range_->first, pending_view_range_->second); pending_view_range_.reset(); }
    if (fit_waveform_requested_) { fit_wave(); fit_waveform_requested_ = false; }

    auto clear_arm = [&]() {
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = pending_arm_deferred_ = pending_configure_only_ = trigger_reconfig_rearm_ = trigger_reconfig_dirty_ = false;
    };
    auto stop_cap = [&]() {
        if (opts_.demo_mode) { demo_armed_ = demo_freerun_ = false; demo_end_acquisition(demo_time_ps_); external_dirty_ = true; }
        else if (is_live) {
            if (controls_.command(pack_analyzer_control(AnalyzerSubop::disarm))) clear_arm();
            else show_toast("Command queue full: stop dropped; retry", true);
        }
    };
    auto start_cap = [&]() {
        if (scope_continuous_) {
            if (opts_.demo_mode) { demo_begin_acquisition(); demo_freerun_ = true; demo_armed_ = false; external_dirty_ = true; }
            else if (is_live) {
                if (controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, analyzer_channel_mask_))) clear_arm();
                else show_toast("Command queue full: capture start dropped; retry", true);
            }
        } else trigger_arm_or_disarm();
    };

    // Toolbar flow
    const ImVec2 tb_org = ImGui::GetCursorScreenPos();
    const float tb_w = std::max(ui_ctx_.px(160.0f), ImGui::GetContentRegionAvail().x);
    bool single = false;
    (void)sim_rows(tb_w, single);
    float fx = tb_org.x, fy = std::round(tb_org.y + (tb_h - ctrl_h) * 0.5f);
    int rows_used = 1;
    auto flow = [&](float w, float g) {
        if (!single && fx > tb_org.x + 0.5f && fx + w > tb_org.x + tb_w + 0.5f) { fx = tb_org.x; fy += row_step; ++rows_used; }
        const ImVec2 p(fx, fy); fx += w + g; return p;
    };
    auto dot_text = [&](ImVec2 p, ColorRgba dot, const char* txt, ColorRgba fg) {
        win_dl->AddCircleFilled(ui_ctx_.snap(ImVec2(p.x + dot_r, p.y + ctrl_h * 0.5f)), dot_r, ui::to_imu32(dot), 12);
        win_dl->AddText(ui_ctx_.snap(ImVec2(p.x + dot_slot, p.y + (ctrl_h - ImGui::CalcTextSize(txt).y) * 0.5f)), ui::to_imu32(fg), txt);
    };

    // 1. Capture / clickable status
    {
        const ImVec2 p = flow(primary_w, l_gap);
        ImGui::SetCursorScreenPos(p);
        if (st_ghost) {
            const bool clk = ImGui::InvisibleButton("##AnStatus", ImVec2(st_ghost_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            const bool hov = ImGui::IsItemHovered();
            if (hov || ImGui::IsItemActive()) {
                ui::crisp_frame(win_dl, ui_ctx_, p, ImVec2(p.x + st_ghost_w, p.y + ctrl_h), ui::to_imu32(ImGui::IsItemActive() ? t.pressed : t.hover), 0u, ui_ctx_.px(6.0f));
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); ui::studio_tooltip(ui_ctx_, st_tip, "A");
            }
            if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, win_dl, p, ImVec2(p.x + st_ghost_w, p.y + ctrl_h), ui_ctx_.px(6.0f));
            { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); dot_text(ImVec2(p.x + ui_ctx_.px(10.0f), p.y), st_dot, st_ghost, hov ? t.text_primary : t.text_secondary); }
            if (clk) stop_cap();
        } else if (ui::studio_button(ui_ctx_, "##AnCapture", cap_btn)) {
            if (opts_.demo_mode) demo_trigger_ps_.reset();
            start_cap();
        }
    }
    if (st_txt) {
        const ImVec2 p = flow(st_txt_w, l_gap);
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dot_text(p, st_txt_dot, st_txt, t.text_secondary); }
        ImGui::SetCursorScreenPos(p); ImGui::Dummy(ImVec2(st_txt_w, ctrl_h));
        if (trig_over && ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, "The triggering event fell out of the retained 8,192-event history");
    }
    {
        ImGui::SetCursorScreenPos(flow(mode_w, l_gap));
        int mi = scope_continuous_ ? 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##AnMode", mi, kModes.data(), 2, mode_w, "One-shot: capture once at the trigger \xC2\xB7 Continuous: keep capturing", offline, 28.0f, true) && (mi == 1) != scope_continuous_) {
            if (is_free || is_armed) stop_cap();
            scope_continuous_ = (mi == 1);
        }
    }
    {
        const ImVec2 p = flow(on_sz.x + on_gap + net_w + on_gap + kind_w + (show_bit ? on_gap + bit_lbl_w + bit_w : 0.0f), l_gap);
        float cx = p.x;
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); win_dl->AddText(ui_ctx_.snap(ImVec2(cx, p.y + (ctrl_h - on_sz.y) * 0.5f)), ui::to_imu32(t.text_tertiary), "Trigger on"); }
        cx += on_sz.x + on_gap;
        const int pnet = selected_net_, pkind = selected_kind_;
        ImGui::SetCursorScreenPos(ImVec2(cx, p.y));
        (void)ui::studio_combo(ui_ctx_, "##TrigNet", selected_net_, kCanonicalNetItems, static_cast<int>(std::size(kCanonicalNetItems)), net_w, "Trigger source net", false, 28.0f, true);
        cx += net_w + on_gap;
        ImGui::SetCursorScreenPos(ImVec2(cx, p.y));
        (void)ui::studio_combo(ui_ctx_, "##TrigKind", selected_kind_, kKinds, 7, kind_w, "Trigger edge or bus condition", false, 28.0f, true);
        cx += kind_w + on_gap;
        const bool net_ed = selected_net_ != pnet, kind_ed = selected_kind_ != pkind;
        bool cfg_ch = net_ed || kind_ed;
        if (show_bit && !net_ed && !kind_ed) {
            { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); win_dl->AddText(ui_ctx_.snap(ImVec2(cx, p.y + (ctrl_h - on_sz.y) * 0.5f)), ui::to_imu32(t.text_tertiary), "bit"); }
            cx += bit_lbl_w; ImGui::SetCursorScreenPos(ImVec2(cx, p.y));
            std::vector<const char*> items; items.reserve(bit_names.size());
            for (const auto& n : bit_names) items.push_back(n.c_str());
            int b = sel_bit;
            if (ui::studio_combo(ui_ctx_, "##TrigBit", b, items.data(), static_cast<int>(items.size()), bit_w,
                                 "Select single bit for edge trigger (a bus edge watches exactly one bit)", false, 28.0f, true) && b != sel_bit) {
                sel_bit = b;
                workspace_cfg_.trigger.mask = workspace_cfg_.trigger.expected = 1ULL << static_cast<unsigned>(b);
                cfg_ch = true;
            }
        }
        if (net_ed || kind_ed) {
            const auto nk = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
            const unsigned nb = canonical_net_width(selected_net_);
            if (nk == TriggerKind::value_eq) {
                const uint64_t bus = net_bus_mask(nb), cur = workspace_cfg_.trigger.mask;
                // Bug #4 fix: preserve valid custom mask when switching kind without changing net.
                if (net_ed || cur == 0ULL || (cur & ~bus) != 0ULL) {
                    workspace_cfg_.trigger.mask = bus;
                    workspace_cfg_.trigger.expected &= bus;
                }
            } else {
                workspace_cfg_.trigger.mask = trigger_mask_for(nk, nb, net_ed ? 0 : sel_bit, 0ULL);
                workspace_cfg_.trigger.expected = workspace_cfg_.trigger.mask;
            }
        }
        if (cfg_ch && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) reconfigure_armed_trigger();
        if (cfg_ch && opts_.demo_mode && demo_armed_) demo_arm_time_ps_ = demo_time_ps_;
    }
    if (show_val) {
        const ImVec2 p = flow(val_w, l_gap);
        bool vc = false;
        if (net_bits == 1u) {
            ImGui::SetCursorScreenPos(p);
            ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_px(13));
            const bool clk = ImGui::InvisibleButton("##TrigVal", ImVec2(val_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            if (ImGui::IsItemHovered()) {
                ui::crisp_frame(win_dl, ui_ctx_, p, ImVec2(p.x + val_w, p.y + ctrl_h), ui::to_imu32(t.hover), 0u, ui_ctx_.px(6.0f));
                ui::studio_tooltip(ui_ctx_, "Trigger when the net equals this value (click to flip)");
            }
            const ImVec2 vs = ImGui::CalcTextSize(val_txt);
            win_dl->AddText(ui_ctx_.snap(ImVec2(p.x + (val_w - vs.x) * 0.5f, p.y + (ctrl_h - vs.y) * 0.5f)), ui::to_imu32(t.text_primary), val_txt);
            if (clk) { workspace_cfg_.trigger.mask = 1ULL; workspace_cfg_.trigger.expected = (workspace_cfg_.trigger.expected & 1ULL) ? 0ULL : 1ULL; vc = true; }
        } else {
            const uint64_t cur = workspace_cfg_.trigger.expected & val_mask;
            ImGui::SetCursorScreenPos(p);
            if (ui::ghost_icon_button(ui_ctx_, "##TrigValDn", ui::IconId::Minus, "Expected value \xE2\x88\x92 1", nullptr, 28.0f)) {
                workspace_cfg_.trigger.mask = val_mask; workspace_cfg_.trigger.expected = (cur - 1ULL) & val_mask; vc = true;
            }
            {
                ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_px(13));
                win_dl->AddText(ui_ctx_.snap(ImVec2(p.x + icon_btn + ui_ctx_.px(6.0f), p.y + (ctrl_h - ImGui::CalcTextSize(val_txt).y) * 0.5f)), ui::to_imu32(t.text_primary), val_txt);
            }
            ImGui::SetCursorScreenPos(ImVec2(p.x + icon_btn + val_tw + ui_ctx_.px(12.0f), p.y));
            if (ui::ghost_icon_button(ui_ctx_, "##TrigValUp", ui::IconId::Plus, "Expected value + 1", nullptr, 28.0f)) {
                workspace_cfg_.trigger.mask = val_mask; workspace_cfg_.trigger.expected = (cur + 1ULL) & val_mask; vc = true;
            }
        }
        if (vc && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) reconfigure_armed_trigger();
    }

    // Right cluster
    uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
    const uint64_t mid = view_start_ps_ + span / 2ULL;
    const int zoom_pct = static_cast<int>(std::clamp(std::llround(std::clamp(static_cast<double>(std::max<uint64_t>(base_span_ps_, 1000ULL)) / static_cast<double>(span) * 100.0, 1.0, 99999.0)), 1LL, 99999LL));
    char zbuf[16]; std::snprintf(zbuf, sizeof(zbuf), "%d%%", zoom_pct);
    if (single) fx = tb_org.x + tb_w - right_w;
    const ImVec2 rp = flow(right_w, 0.0f);
    float rx = rp.x;
    ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnZoomOut", ui::IconId::Minus, "Zoom out the time axis", nullptr, 28.0f)) {
        const uint64_t ns = (span >= kMaxSpan / 2ULL) ? kMaxSpan : span * 2ULL;
        set_range(mid > ns / 2ULL ? mid - ns / 2ULL : 0ULL, ns);
    }
    rx += icon_btn;
    {
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        const ImVec2 zs = ImGui::CalcTextSize(zbuf);
        win_dl->AddText(ui_ctx_.snap(ImVec2(rx + (pct_w - zs.x) * 0.5f, rp.y + (ctrl_h - zs.y) * 0.5f)), ui::to_imu32(t.text_secondary), zbuf);
    }
    rx += pct_w; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnZoomIn", ui::IconId::Plus, "Zoom in the time axis", nullptr, 28.0f)) {
        const uint64_t ns = std::max<uint64_t>(1000ULL, span / 2ULL);
        set_range(mid > ns / 2ULL ? mid - ns / 2ULL : 0ULL, ns);
    }
    rx += icon_btn + r_gap * 2.0f; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnFit", ui::IconId::Fit, "Fit the waveform (includes the trigger)", "F", 28.0f)) fit_wave();
    rx += icon_btn + r_gap; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnPauseCap", ui::IconId::Pause, analyzer_paused_ ? "Resume the live waveform" : "Hold the current waveform view still", "Shift+Space", 28.0f, analyzer_paused_)) {
        set_analyzer_paused(!analyzer_paused_);
    }
    rx += icon_btn + r_gap; ImGui::SetCursorScreenPos(ImVec2(rx, rp.y));
    if (ui::ghost_icon_button(ui_ctx_, "##AnClear", ui::IconId::Clear, "Clear captured events", nullptr, 28.0f, false, offline)) {
        if (opts_.demo_mode) {
            frozen_trigger_ps_.reset(); demo_trigger_ps_.reset(); demo_capture_end_ps_.reset(); demo_events_.clear();
            demo_spi_last_levels_.reset(); demo_spi_last_raw_.reset(); demo_armed_ = false; clear_input_markers(); external_dirty_ = true;
        } else if (is_live) {
            if (controls_.command(pack_analyzer_control(AnalyzerSubop::clear))) {
                if (client_) skip_analyzer_history(client_->region(), analyzer_read_cursor_, analyzer_events_);
                else { analyzer_events_.clear(); analyzer_read_cursor_.reset(); }
                clear_input_markers(); frozen_trigger_ps_.reset(); clear_arm();
            } else { status_message_ = "Command queue full: analyzer clear dropped; retry"; status_is_error_ = true; show_toast(status_message_, true); }
        }
    }

    const float toolbar_h = tb_h + static_cast<float>(rows_used - 1) * row_step;
    ImGui::SetCursorScreenPos(ImVec2(tb_org.x, tb_org.y + toolbar_h));

    // Channels
    struct ChInfo { uint32_t net_id; std::string name; bool is_bus, is_probe; };
    const auto def_lanes = select_default_analyzer_lanes(opts_.demo_mode, pmod_cards_.oled_port >= 0, pmod_cards_.acl_port >= 0, has_snapshot_ ? snapshot_.mode : 0u);
    std::vector<ChInfo> channels;
    channels.reserve(def_lanes.size() + probed_pmod_nets_.size());
    for (uint32_t nid : def_lanes) channels.push_back({nid, lane_name_for(nid), nid == kLaneNetSwitches || nid == kLaneNetLeds || nid == kLaneNetButtons, false});
    for (uint32_t nid : probed_pmod_nets_) {
        const auto* m = find_pmod_pin_meta(nid);
        channels.push_back({nid, m ? std::string(m->name) : ("Pmod" + std::to_string(nid)), false, true});
    }
    bool live_empty = !opts_.demo_mode && is_live && std::none_of(channels.begin(), channels.end(), [&](const ChInfo& c) {
        return c.net_id < wave_index_.by_net.size() && !wave_index_.by_net[c.net_id].empty();
    });

    const float canvas_w = std::max(ui_ctx_.px(260.0f), ImGui::GetContentRegionAvail().x);
    const float canvas_h = cramped ? std::max(inner_h - toolbar_h, min_wave_h) : std::max(ui_ctx_.px(84.0f), inner_h - toolbar_h);
    const float label_w = ui_ctx_.px(164.0f), wave_w = std::max(ui_ctx_.px(64.0f), canvas_w - label_w);
    const float lanes_vp_h = std::max(ui_ctx_.px(48.0f), canvas_h - ruler_h);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float x_start = p0.x + label_w, y_lanes = p0.y + ruler_h;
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
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        const std::string wl = format_time_ps(span) + " window";
        win_dl->AddText(ui_ctx_.snap(ImVec2(p0.x + ui_ctx_.px(4.0f), p0.y + (ruler_h - ImGui::CalcTextSize(wl.c_str()).y) * 0.5f)), ui::to_imu32(t.text_tertiary), wl.c_str());
        for (const auto& [tx, tk] : ticks) {
            win_dl->AddLine(ImVec2(std::round(tx), y_lanes - ui_ctx_.px(4.0f)), ImVec2(std::round(tx), y_lanes), ui::to_imu32(t.text_tertiary, 0.60f), 1.0f);
            const std::string tl = format_time_ps(tk);
            const ImVec2 ts = ImGui::CalcTextSize(tl.c_str());
            if (tx + ts.x + ui_ctx_.px(5.0f) <= p0.x + canvas_w - ui_ctx_.px(4.0f))
                win_dl->AddText(ui_ctx_.snap(ImVec2(tx + ui_ctx_.px(3.0f), p0.y + (ruler_h - ts.y) * 0.5f)), ui::to_imu32(t.text_tertiary), tl.c_str());
        }
    }
    ui::crisp_hline(win_dl, ui_ctx_, x_start, p0.x + canvas_w, y_lanes, ui::to_imu32(t.hairline));

    const float lane_h = std::clamp(std::floor((lanes_vp_h - ui_ctx_.px(10.0f)) / static_cast<float>(std::max<std::size_t>(1u, channels.size()))), lane_min_h, lane_max_h);
    const float total_lanes_h = lane_h * static_cast<float>(channels.size());
    scope_content_h_pt_ = (toolbar_h + ruler_h + lane_max_h * static_cast<float>(channels.size()) + ui_ctx_.px(48.0f)) / std::max(0.01f, ui_ctx_.px(1.0f));

    ImGui::SetCursorScreenPos(ImVec2(p0.x + 1.0f, y_lanes + 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
    bool wheel_handled = false;
    std::optional<uint32_t> unprobe_req;
    if (ImGui::BeginChild("##WaveLanesScroll", ImVec2(canvas_w - 2.0f, std::max(ui_ctx_.px(32.0f), lanes_vp_h - 2.0f)), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 l0 = ImGui::GetCursorScreenPos();
        const float lx0 = l0.x + label_w - 1.0f, lw = std::max(ui_ctx_.px(48.0f), (canvas_w - 2.0f) - (label_w - 1.0f));
        ImGui::SetCursorScreenPos(ImVec2(lx0, l0.y));
        ImGui::InvisibleButton("##WaveTrackInteract", ImVec2(lw, total_lanes_h), ImGuiButtonFlags_MouseButtonLeft);
        const bool whov = ImGui::IsItemHovered(), wact = ImGui::IsItemActive();

        std::optional<uint32_t> next_hov;
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) && io.MousePos.x >= l0.x && io.MousePos.x <= l0.x + canvas_w - 2.0f) {
            const float rel_y = io.MousePos.y - l0.y;
            if (rel_y >= 0.0f && lane_h > 0.0f) {
                const auto idx = static_cast<std::size_t>(rel_y / lane_h);
                if (idx < channels.size()) next_hov = channels[idx].net_id;
            }
        }
        if (next_hov != hovered_analyzer_net_) { hovered_analyzer_net_ = next_hov; external_dirty_ = true; }
        if (whov && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) { fit_waveform_requested_ = external_dirty_ = true; }
        if (std::abs(io.MouseWheel) > 1e-4f) {
            if (whov) {
                const double u = std::clamp(static_cast<double>(io.MousePos.x - lx0) / static_cast<double>(lw), 0.0, 1.0);
                const uint64_t anc = view_start_ps_ + static_cast<uint64_t>(u * static_cast<double>(span));
                const uint64_t nsp = std::clamp<uint64_t>(static_cast<uint64_t>(std::llround(static_cast<double>(span) * (io.MouseWheel > 0.0f ? 0.72 : 1.38))), 1000ULL, kMaxSpan);
                const uint64_t lp = static_cast<uint64_t>(u * static_cast<double>(nsp));
                pending_view_range_ = {anc > lp ? anc - lp : 0ULL, nsp}; external_dirty_ = wheel_handled = true;
            } else if (ImGui::IsWindowHovered() && ImGui::GetScrollMaxY() > 0.0f) {
                ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - io.MouseWheel * ui_ctx_.px(36.0f), 0.0f, ImGui::GetScrollMaxY()));
                external_dirty_ = wheel_handled = true;
            }
        }
        if (wact && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            const double raw = -static_cast<double>(io.MouseDelta.x) * (static_cast<double>(span) / static_cast<double>(lw));
            const double d = std::isfinite(raw) ? std::clamp(raw, -static_cast<double>(kMaxSpan), static_cast<double>(kMaxSpan)) : 0.0;
            const uint64_t sh = static_cast<uint64_t>(std::llround(std::abs(d)));
            const uint64_t ns = (d < 0.0) ? (view_start_ps_ > sh ? view_start_ps_ - sh : 0ULL)
                                          : (sh >= (kMaxU64 - span) - std::min(view_start_ps_, kMaxU64 - span) ? (kMaxU64 - span) : view_start_ps_ + sh);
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

        const uint32_t cols = static_cast<uint32_t>(std::clamp(lw, 16.0f, 1024.0f));
        const float stroke = ui_ctx_.px(2.0f);
        // O(log E_net) binary search probe via incremental wave_index_.
        struct ProbeRes { uint64_t bits{0}, xm{0}, zm{0}; bool found{false}; };
        auto probe_net = [&](uint32_t nid, uint64_t at_ps) -> ProbeRes {
            if (at_ps > scope_now_ps) return {};
            if (opts_.demo_mode && nid == kLaneNetClk) return {demo_clock_level(at_ps) ? 1ULL : 0ULL, 0, 0, true};
            if (nid >= wave_index_.by_net.size()) return {};
            const auto& idxs = wave_index_.by_net[nid];
            const auto it = std::upper_bound(idxs.begin(), idxs.end(), at_ps, [&](uint64_t tp, uint32_t ei) { return tp < events[ei].time_ps; });
            if (it == idxs.begin()) return {};
            const auto& e = events[*std::prev(it)];
            return {e.value.bits, e.value.x, e.value.z, true};
        };
        auto x_of = [&](uint64_t tp) {
            return lx0 + static_cast<float>(std::clamp(tp <= view_start_ps_ ? 0.0 : static_cast<double>(tp - view_start_ps_) / static_cast<double>(span), 0.0, 1.0)) * lw;
        };

        std::optional<std::pair<float, float>> scroll_tgt;
        const float name_r = lx0 - ui_ctx_.px(8.0f);
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const auto& info = channels[ch];
            const float ry0 = l0.y + static_cast<float>(ch) * lane_h, ry1 = ry0 + lane_h, y_mid = (ry0 + ry1) * 0.5f;
            const float lpad = std::max(ui_ctx_.px(6.0f), lane_h * 0.17f), y_hi = ry0 + lpad, y_lo = ry1 - lpad;
            const bool is_clk = info.net_id == kLaneNetClk;
            if (info.is_probe && scroll_to_probed_net_ && info.net_id == *scroll_to_probed_net_) scroll_tgt = {static_cast<float>(ch) * lane_h, static_cast<float>(ch + 1u) * lane_h};

            // Read Pmod pin state straight from frame SceneInput (zero synthesize_demo_pmod_pins calls).
            const bool pmod_in_range = info.is_probe && info.net_id >= kPmodBaseNetId && info.net_id < kPmodBaseNetId + kPmodPinCount;
            const bool has_flt = info.is_probe && (sin.has_pmod_visual && pmod_in_range
                ? (sin.pmod_pins[info.net_id - kPmodBaseNetId].fault != PmodPinFault::kNone)
                : (is_live && ((analyzer_status_.active_fault_mask & (1ULL << info.net_id)) != 0ULL)));
            const ColorRgba lcol = has_flt ? t.fault : (is_clk ? t.text_secondary : (info.is_bus ? t.signal : t.live));
            const ImU32 wcol = ui::to_imu32(lcol);

            float lx_txt = l0.x + ui_ctx_.px(4.0f);
            if (info.is_probe) {
                dl->AddCircleFilled(ui_ctx_.snap(ImVec2(l0.x + ui_ctx_.px(7.0f), y_mid)), ui_ctx_.px(3.0f), ui::to_imu32(has_flt ? t.fault : t.signal), 12);
                lx_txt = l0.x + ui_ctx_.px(14.0f);
            }
            float lbl_w_px = 0.0f;
            {
                ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(14));
                const ImVec2 ls = ImGui::CalcTextSize(info.name.c_str()); lbl_w_px = ls.x;
                dl->AddText(ui_ctx_.snap(ImVec2(lx_txt, y_mid - ls.y * 0.5f)), ui::to_imu32(info.is_probe ? t.text_primary : t.text_secondary), info.name.c_str());
            }
            if (has_flt) {
                ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_mono_px(12));
                dl->AddText(ui_ctx_.snap(ImVec2(lx_txt + lbl_w_px + ui_ctx_.px(6.0f), y_mid - ImGui::CalcTextSize("FLT").y * 0.5f)), ui::to_imu32(t.fault), "FLT");
            }

            float val_r = name_r;
            if (info.is_probe) {
                const float bsz = ui_ctx_.px(20.0f);
                const ImVec2 bx0 = ui_ctx_.snap(ImVec2(name_r - bsz + ui_ctx_.px(4.0f), y_mid - bsz * 0.5f)), bx1(bx0.x + bsz, bx0.y + bsz);
                ImGui::SetCursorScreenPos(bx0); ImGui::PushID(static_cast<int>(1000u + info.net_id));
                const bool clk = ImGui::InvisibleButton("##UnprobePin", ImVec2(bsz, bsz), ImGuiButtonFlags_EnableNav);
                const bool rh = ImGui::IsItemHovered(), rf = ui::show_keyboard_focus_ring();
                ImGui::PopID();
                if (rh) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); dl->AddRectFilled(bx0, bx1, ui::to_imu32(t.hover), ui_ctx_.px(4.0f)); ui::studio_tooltip(ui_ctx_, "Remove pin probe"); }
                if (rf) ui::draw_focus_ring(ui_ctx_, dl, bx0, bx1, ui_ctx_.px(4.0f));
                { ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(14)); const ImVec2 xs = ImGui::CalcTextSize("\xC3\x97"); dl->AddText(ui_ctx_.snap(ImVec2(bx0.x + (bsz - xs.x) * 0.5f, bx0.y + (bsz - xs.y) * 0.5f)), ui::to_imu32(rh ? t.text_primary : t.text_tertiary), "\xC3\x97"); }
                if (clk) unprobe_req = info.net_id;
                val_r = bx0.x - ui_ctx_.px(4.0f);
            }

            const ProbeRes pr = probe_net(info.net_id, probe_ps);
            char vt[12]{}; ColorRgba vfg = t.text_secondary;
            const uint64_t lmask = info.is_bus ? 0xFFULL : 1ULL;
            if (!pr.found) { std::snprintf(vt, sizeof(vt), "\xE2\x80\x94"); vfg = t.text_tertiary; }
            else if (pr.xm & lmask) { std::snprintf(vt, sizeof(vt), info.is_bus ? "0xXX" : "X"); vfg = t.warn; }
            else if (pr.zm & lmask) { std::snprintf(vt, sizeof(vt), info.is_bus ? "0xZZ" : "Z"); vfg = t.text_tertiary; }
            else if (info.is_bus) { std::snprintf(vt, sizeof(vt), "0x%02X", static_cast<unsigned>(pr.bits & 0xFFu)); vfg = t.text_primary; }
            else { const bool one = (pr.bits & 1ULL) != 0ULL; std::snprintf(vt, sizeof(vt), "%c", one ? '1' : '0'); vfg = is_clk ? t.text_secondary : (one ? t.live : t.text_secondary); }
            if (has_flt && pr.found) vfg = t.fault;
            { ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(14)); const ImVec2 vs = ImGui::CalcTextSize(vt); dl->AddText(ui_ctx_.snap(ImVec2(val_r - vs.x, y_mid - vs.y * 0.5f)), ui::to_imu32(vfg), vt); }

            if (opts_.demo_mode && is_clk) {
                const uint64_t a_ps = view_start_ps_, b_ps = std::min(view_end_ps_, scope_now_ps);
                if (b_ps < view_end_ps_) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(x_of(std::max(b_ps, a_ps)), y_hi), ImVec2(lx0 + lw, y_lo));
                if (b_ps > a_ps) {
                    const float xa = x_of(a_ps), xb = x_of(b_ps);
                    if (demo_clock_edges_between(a_ps, b_ps) > 2u * static_cast<uint64_t>(cols)) {
                        dl->AddRectFilled(ImVec2(xa, y_hi), ImVec2(xb, y_lo), ui::to_imu32(lcol, 0.22f));
                        dl->AddLine(ImVec2(xa, y_hi), ImVec2(xb, y_hi), wcol, 1.0f);
                        dl->AddLine(ImVec2(xa, y_lo), ImVec2(xb, y_lo), wcol, 1.0f);
                    } else {
                        constexpr uint64_t half = kStudioCyclePs / 2u;
                        uint64_t tc = a_ps; bool lv = demo_clock_level(a_ps); float xp = xa;
                        while (tc < b_ps) {
                            const uint64_t ne = (tc / half + 1u) * half, se = std::min(ne, b_ps);
                            const float xe = x_of(se), yv = lv ? y_hi : y_lo;
                            dl->AddLine(ImVec2(xp, yv), ImVec2(xe, yv), wcol, stroke);
                            if (se == ne && se < b_ps) { dl->AddLine(ImVec2(xe, y_hi), ImVec2(xe, y_lo), wcol, stroke); lv = !lv; }
                            xp = xe; tc = se;
                        }
                    }
                }
            } else {
                // Dirty-keyed per-channel cache (O(1) steady-state, zero heap allocations per frame).
                auto cit = std::find_if(wave_cache_.begin(), wave_cache_.end(), [&](const CachedChannelWave& c) { return c.net_id == info.net_id; });
                if (cit == wave_cache_.end()) { wave_cache_.push_back({info.net_id, 0, 0, 0, 0, std::nullopt, {}, {}, std::nullopt, false}); cit = std::prev(wave_cache_.end()); }
                const bool stale = cit->view_start != view_start_ps_ || cit->view_end != view_end_ps_ ||
                                   cit->cols != cols || cit->trig_ps != trig_now || (info.is_bus && cit->scope_now != scope_now_ps);
                if (stale) {
                    cit->view_start = view_start_ps_; cit->view_end = view_end_ps_; cit->scope_now = scope_now_ps; cit->cols = cols; cit->trig_ps = trig_now;
                    if (info.is_bus) {
                        cit->bus.clear(); cit->first_in_view.reset(); cit->has_init = false;
                        if (info.net_id < wave_index_.by_net.size()) {
                            const auto& idxs = wave_index_.by_net[info.net_id];
                            auto it = std::upper_bound(idxs.begin(), idxs.end(), view_start_ps_, [&](uint64_t tp, uint32_t ei) { return tp < events[ei].time_ps; });
                            uint8_t cv = 0, cx = 0, cz = 0; uint64_t ss = view_start_ps_; bool le = false;
                            if (it != idxs.begin()) {
                                const auto& e = events[*std::prev(it)];
                                cv = static_cast<uint8_t>(e.value.bits & 0xFFu); cx = static_cast<uint8_t>(e.value.x & 0xFFu); cz = static_cast<uint8_t>(e.value.z & 0xFFu);
                                cit->has_init = true;
                            }
                            for (; it != idxs.end(); ++it) {
                                const auto& e = events[*it];
                                if (e.time_ps >= view_end_ps_) break;
                                const auto ev_v = static_cast<uint8_t>(e.value.bits & 0xFFu), ev_x = static_cast<uint8_t>(e.value.x & 0xFFu), ev_z = static_cast<uint8_t>(e.value.z & 0xFFu);
                                if (!cit->has_init) cit->first_in_view = e.time_ps;
                                if (ev_v != cv || ev_x != cx || ev_z != cz || !cit->has_init) {
                                    if (cit->has_init && e.time_ps > ss) cit->bus.push_back({ss, e.time_ps, cv, cx, cz, le, true});
                                    cv = ev_v; cx = ev_x; cz = ev_z; le = cit->has_init; cit->has_init = true; ss = e.time_ps;
                                }
                            }
                            const uint64_t bend = std::min(view_end_ps_, scope_now_ps);
                            if (cit->has_init && bend > ss) cit->bus.push_back({ss, bend, cv, cx, cz, le, false});
                        }
                    } else {
                        auto base = vzlab::bench::build_channel_waveform(events, info.net_id, 0u, view_start_ps_, view_end_ps_, cols, trig_now);
                        cit->pyr = vzlab::bench::build_waveform_pyramid(base, 3);
                    }
                }
                if (info.is_bus) {
                    const uint64_t bend = std::min(view_end_ps_, scope_now_ps);
                    if (!cit->has_init) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx0, y_hi), ImVec2(lx0 + lw, y_lo));
                    else {
                        if (cit->first_in_view) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx0, y_hi), ImVec2(x_of(*cit->first_in_view), y_lo));
                        if (bend < view_end_ps_) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(x_of(std::max(bend, view_start_ps_)), y_hi), ImVec2(lx0 + lw, y_lo));
                    }
                    const float msl = ui_ctx_.px(6.0f);
                    ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(14));
                    for (const auto& sg : cit->bus) {
                        const float sx0 = x_of(sg.t0), sx1 = x_of(sg.t1), sw = sx1 - sx0;
                        const ColorRgba sc = sg.x_m ? t.warn : (sg.z_m ? t.text_tertiary : lcol);
                        const ImU32 ec = ui::to_imu32(sc, 0.85f);
                        if (sw < 1.0f) { dl->AddLine(ImVec2(sx0, y_hi), ImVec2(sx0, y_lo), ec, 1.0f); continue; }
                        const float sl = sg.left_edge ? std::min(msl, sw * 0.35f) : 0.0f, sr = sg.right_edge ? std::min(msl, sw * 0.35f) : 0.0f;
                        const ImVec2 hex[6]{{sx0, y_mid}, {sx0 + sl, y_hi}, {sx1 - sr, y_hi}, {sx1, y_mid}, {sx1 - sr, y_lo}, {sx0 + sl, y_lo}};
                        dl->AddConvexPolyFilled(hex, 6, ui::to_imu32(sc, t.is_dark ? 0.16f : 0.12f));
                        dl->AddPolyline(hex, 6, ec, ImDrawFlags_Closed, ui_ctx_.px(1.5f));
                        char fh[8], sh[6];
                        if (sg.x_m) { std::snprintf(fh, sizeof(fh), "0xXX"); std::snprintf(sh, sizeof(sh), "XX"); }
                        else if (sg.z_m) { std::snprintf(fh, sizeof(fh), "0xZZ"); std::snprintf(sh, sizeof(sh), "ZZ"); }
                        else { std::snprintf(fh, sizeof(fh), "0x%02X", sg.val); std::snprintf(sh, sizeof(sh), "%02X", sg.val); }
                        const float iw = sw - sl - sr - ui_ctx_.px(8.0f);
                        const ImVec2 fs = ImGui::CalcTextSize(fh), ss = ImGui::CalcTextSize(sh);
                        const char* lbl = iw >= fs.x ? fh : (iw >= ss.x ? sh : nullptr);
                        if (lbl) {
                            const ImVec2 ds = (lbl == fh) ? fs : ss;
                            dl->AddText(ui_ctx_.snap(ImVec2(sx0 + sl + (sw - sl - sr - ds.x) * 0.5f, y_mid - ds.y * 0.5f)), ui::to_imu32(t.text_primary), lbl);
                        }
                    }
                } else {
                    const std::size_t lvl = (span > 1'000'000ULL && cit->pyr.size() > 2u) ? 2u : ((span > 100'000ULL && cit->pyr.size() > 1u) ? 1u : 0u);
                    const auto& wave = cit->pyr[lvl];
                    const std::size_t nc = wave.columns.size();
                    const float cw = nc ? (lw / static_cast<float>(nc)) : lw;
                    const std::optional<uint64_t> first_ps = (info.net_id < wave_index_.by_net.size() && !wave_index_.by_net[info.net_id].empty())
                        ? std::make_optional(events[wave_index_.by_net[info.net_id].front()].time_ps) : std::nullopt;
                    const double uf = first_ps ? view_fraction_at(*first_ps, view_start_ps_, view_end_ps_) : 1.0;
                    const double un = std::max(uf, view_fraction_at(scope_now_ps, view_start_ps_, view_end_ps_));
                    const float wx0 = lx0 + static_cast<float>(uf) * lw, wx1 = lx0 + static_cast<float>(un) * lw;
                    if (wx0 > lx0) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx0, y_hi), ImVec2(wx0, y_lo));
                    if (wx1 < lx0 + lw) draw_unavailable_band(dl, ui_ctx_, t, ImVec2(wx1, y_hi), ImVec2(lx0 + lw, y_lo));
                    if (wx1 > wx0) {
                        const ImU32 df = ui::to_imu32(lcol, 0.22f), xc = ui::to_imu32(t.warn, 0.72f), zc = ui::to_imu32(t.text_tertiary);
                        dl->PushClipRect(ImVec2(wx0, ry0), ImVec2(wx1, ry1), true);
                        for (std::size_t k = 0; k < nc; ++k) {
                            const float x0 = lx0 + static_cast<float>(k) * cw, x1 = x0 + cw;
                            if (x1 <= wx0 || x0 >= wx1) continue;
                            const auto& c = wave.columns[k];
                            if (c.transition_count > 1u) { dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), df); dl->AddLine(ImVec2(x0, y_hi), ImVec2(x1, y_hi), wcol); dl->AddLine(ImVec2(x0, y_lo), ImVec2(x1, y_lo), wcol); }
                            else if (c.state_mask & 0x04u) dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), xc);
                            else if ((c.state_mask & 0x08u) || c.first_state == trace::BitState::z) dl->AddLine(ImVec2(x0, y_mid), ImVec2(x1, y_mid), zc, stroke);
                            else if (c.transition_count == 0u) { const float yv = c.first_state == trace::BitState::one ? y_hi : y_lo; dl->AddLine(ImVec2(x0, yv), ImVec2(x1, yv), wcol, stroke); }
                            else {
                                const float y0 = c.first_state == trace::BitState::one ? y_hi : y_lo, y1 = c.last_state == trace::BitState::one ? y_hi : y_lo, xm = (x0 + x1) * 0.5f;
                                dl->AddLine(ImVec2(x0, y0), ImVec2(xm, y0), wcol, stroke); dl->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), wcol, stroke); dl->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), wcol, stroke);
                            }
                        }
                        dl->PopClipRect();
                    }
                }
            }
        }

        if (trig_now && !trig_over && *trig_now >= view_start_ps_ && *trig_now <= view_end_ps_) {
            const float tx = ui_ctx_.snap(x_of(*trig_now));
            dl->AddLine(ImVec2(tx, l0.y), ImVec2(tx, l0.y + total_lanes_h), ui::to_imu32(t.warn, 0.90f), stroke);
        }

        if (!input_markers_.empty() && span > 0u) {
            const float lh = ui_ctx_.px(17.0f);
            std::array<float, 2> row_end{-1e9f, -1e9f};
            const auto& led_idxs = wave_index_.by_net[18u];
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
            for (std::size_t mi = 0; mi < input_markers_.size(); ++mi) {
                const auto& mk = input_markers_[mi];
                if (mk.time_ps < view_start_ps_ || mk.time_ps > view_start_ps_ + span) continue;
                const float mx = std::round(x_of(mk.time_ps));
                dl->AddLine(ImVec2(mx, l0.y), ImVec2(mx, l0.y + total_lanes_h), ui::to_imu32(t.signal, 0.70f), ui_ctx_.px(1.0f));
                const uint64_t lim = (mi + 1u < input_markers_.size()) ? input_markers_[mi + 1u].time_ps : kMaxU64;
                std::string txt = mk.label;
                // O(log E_18) LED change lookup via wave_index_.
                auto lit = std::lower_bound(led_idxs.begin(), led_idxs.end(), mk.time_ps, [&](uint32_t ei, uint64_t tp) { return events[ei].time_ps < tp; });
                if (lit != led_idxs.end()) {
                    const uint64_t prev_b = (lit != led_idxs.begin()) ? events[*std::prev(lit)].value.bits : 0ULL;
                    const bool had_p = (lit != led_idxs.begin());
                    for (; lit != led_idxs.end() && events[*lit].time_ps < lim; ++lit) {
                        if (!had_p || events[*lit].value.bits != prev_b) { txt += " \xC2\xB7 LD " + format_effect_delta(events[*lit].time_ps - mk.time_ps); break; }
                    }
                }
                const ImVec2 tsz = ImGui::CalcTextSize(txt.c_str());
                const float blw = tsz.x + ui_ctx_.px(10.0f), bx0 = std::min(mx + ui_ctx_.px(3.0f), lx0 + lw - blw - ui_ctx_.px(2.0f));
                int row = (bx0 > row_end[0] + ui_ctx_.px(4.0f)) ? 0 : (bx0 > row_end[1] + ui_ctx_.px(4.0f) ? 1 : -1);
                if (row < 0 || bx0 < lx0) continue;
                row_end[static_cast<std::size_t>(row)] = bx0 + blw;
                const float by0 = l0.y + ui_ctx_.px(3.0f) + static_cast<float>(row) * (lh + ui_ctx_.px(2.0f));
                dl->AddRectFilled(ImVec2(bx0, by0), ImVec2(bx0 + blw, by0 + lh), ui::to_imu32(t.raised, 0.94f), ui_ctx_.px(4.0f));
                dl->AddText(ui_ctx_.snap(ImVec2(bx0 + ui_ctx_.px(5.0f), by0 + (lh - tsz.y) * 0.5f)), ui::to_imu32(t.text_primary), txt.c_str());
            }
        }

        if (xhair) {
            ui::crisp_vline(dl, ui_ctx_, xhx, l0.y, l0.y + total_lanes_h, ui::to_imu32(t.text_primary, 0.45f));
            ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
            const std::string pt = format_time_ps(probe_ps);
            const ImVec2 ps = ImGui::CalcTextSize(pt.c_str());
            const float pw = ps.x + ui_ctx_.px(12.0f), ph = ruler_h - ui_ctx_.px(6.0f);
            const float px0 = std::clamp(xhx - pw * 0.5f, x_start + ui_ctx_.px(2.0f), std::max(x_start + ui_ctx_.px(2.0f), x_start + wave_w - pw - ui_ctx_.px(2.0f)));
            const float py0 = p0.y + ui_ctx_.px(3.0f);
            win_dl->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + pw, py0 + ph), ui::to_imu32(t.raised), ui_ctx_.px(4.0f));
            win_dl->AddText(ui_ctx_.snap(ImVec2(px0 + (pw - ps.x) * 0.5f, py0 + (ph - ps.y) * 0.5f)), ui::to_imu32(t.text_primary), pt.c_str());
        }

        if (live_empty && !offline) {
            std::string head = is_armed ? "Waiting for the trigger" : (is_free ? "Recording" : "Nothing recorded yet");
            std::string next = is_armed
                ? ("Recording starts when " + (show_bit ? bit_names[static_cast<std::size_t>(sel_bit)]
                                                        : std::string(kCanonicalNetItems[std::clamp(selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1)])) +
                   (cur_kind == TriggerKind::rising_edge ? " switches on." : cur_kind == TriggerKind::falling_edge ? " switches off." : " meets the condition above."))
                : (is_free ? "Signals appear here as soon as one of them changes."
                           : (need_trig ? "Choose what to trigger on, or switch One-shot to Continuous." : "Press Capture to start recording."));
            ImVec2 hsz, nsz;
            { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); hsz = ImGui::CalcTextSize(head.c_str()); }
            { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); nsz = ImGui::CalcTextSize(next.c_str()); }
            const float px = ui_ctx_.px(20.0f), py = ui_ctx_.px(14.0f), gap = ui_ctx_.px(4.0f);
            const float bw = std::max(hsz.x, nsz.x) + px * 2.0f, bh = hsz.y + gap + nsz.y + py * 2.0f;
            if (bw <= lw && bh <= total_lanes_h) {
                const float mid_x = lx0 + lw * 0.5f;
                const ImVec2 a = ui_ctx_.snap(ImVec2(mid_x - bw * 0.5f, l0.y + (total_lanes_h - bh) * 0.5f));
                dl->AddRectFilled(a, ImVec2(a.x + bw, a.y + bh), ui::to_imu32(t.raised), ui_ctx_.px(8.0f));
                { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); dl->AddText(ui_ctx_.snap(ImVec2(mid_x - hsz.x * 0.5f, a.y + py)), ui::to_imu32(t.text_primary), head.c_str()); }
                { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ui_ctx_.snap(ImVec2(mid_x - nsz.x * 0.5f, a.y + py + hsz.y + gap)), ui::to_imu32(t.text_secondary), next.c_str()); }
            }
        }

        const float dy0 = std::max(l0.y + total_lanes_h, ImGui::GetWindowPos().y), dy1 = ImGui::GetWindowPos().y + ImGui::GetWindowSize().y;
        if (dy1 - dy0 > ui_ctx_.px(60.0f)) {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            const char* cue = "Right-click any pin on the board to probe it";
            const ImVec2 csz = ImGui::CalcTextSize(cue);
            if (csz.x <= lw - ui_ctx_.px(16.0f)) dl->AddText(ui_ctx_.snap(ImVec2(lx0 + (lw - csz.x) * 0.5f, dy0 + (dy1 - dy0 - csz.y) * 0.5f)), ui::to_imu32(t.text_tertiary), cue);
        }

        ImGui::SetCursorScreenPos(l0); ImGui::Dummy(ImVec2(canvas_w - 2.0f, total_lanes_h));
        if (scroll_to_probed_net_) {
            if (!scroll_tgt) scroll_to_probed_net_.reset();
            else {
                const float vh = ImGui::GetWindowHeight(), sy = ImGui::GetScrollY(), sm = ImGui::GetScrollMaxY();
                const float need = std::max(0.0f, total_lanes_h - vh), tgt = std::max(0.0f, scroll_tgt->second - vh);
                if (scroll_tgt->second <= vh) { if (sy > scroll_tgt->first) ImGui::SetScrollY(scroll_tgt->first); scroll_to_probed_net_.reset(); }
                else if (sm + 0.5f < std::min(tgt, need)) { ImGui::SetScrollY(sm); external_dirty_ = true; }
                else {
                    if (scroll_tgt->first < sy) ImGui::SetScrollY(std::clamp(scroll_tgt->first, 0.0f, sm));
                    else if (scroll_tgt->second > sy + vh) ImGui::SetScrollY(std::clamp(tgt, 0.0f, sm));
                    scroll_to_probed_net_.reset();
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(1);
    if (unprobe_req) toggle_probe_net(*unprobe_req);

    if (cramped) {
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + canvas_h)); ImGui::Dummy(ImVec2(canvas_w, 0.0f));
        if (!wheel_handled && std::abs(io.MouseWheel) > 1e-4f && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) && ImGui::GetScrollMaxY() > 0.0f) {
            ImGui::SetScrollY(std::clamp(ImGui::GetScrollY() - io.MouseWheel * ui_ctx_.px(36.0f), 0.0f, ImGui::GetScrollMaxY()));
            external_dirty_ = true;
        }
    }
}

} // namespace vzlab::bench3d_app

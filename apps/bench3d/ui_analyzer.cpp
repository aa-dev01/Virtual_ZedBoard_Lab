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
#include <utility>
#include <vector>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

namespace {

// Subtle hatched band: this net has no retained sample here, so its level is unknown (never an
// invented 0 or a back-filled future value).
void draw_unavailable_band(ImDrawList* dl, const ui::StudioUiContext& ctx, const ThemeTokens& t, ImVec2 a, ImVec2 b) {
    if (b.x - a.x < 1.0f || b.y - a.y < 1.0f) {
        return;
    }
    dl->AddRectFilled(a, b, ui::to_imu32(t.text_tertiary, t.is_dark ? 0.06f : 0.07f));
    dl->PushClipRect(a, b, true);
    const float h = b.y - a.y;
    const float step = std::max(4.0f, ctx.px(6.0f));
    const ImU32 hc = ui::to_imu32(t.text_tertiary, t.is_dark ? 0.24f : 0.28f);
    for (float x = a.x - h; x < b.x; x += step) {
        dl->AddLine(ImVec2(x, b.y), ImVec2(x + h, a.y), hc, std::max(1.0f, ctx.hairline()));
    }
    dl->PopClipRect();
}

// Plain status line: a 6 pt semantic dot + text (no chip).
float status_line_width(const char* text) {
    return ImGui::CalcTextSize(text).x;
}

} // namespace

void Bench3dApp::draw_bottom_drawer(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float pad = ui_ctx_.px(12.0f);
    const float tb_h = ui_ctx_.px(44.0f);
    const float ctrl_h = ui_ctx_.px(28.0f);
    const float row_step = ui_ctx_.px(36.0f);
    const float ruler_h = ui_ctx_.px(28.0f);
    // Lanes share the height they are given: 34 pt when many are shown, up to 56 pt when few are.
    const float lane_min_h = ui_ctx_.px(34.0f);
    const float lane_max_h = ui_ctx_.px(56.0f);
    const float min_wave_h = ruler_h + ui_ctx_.px(96.0f);
    const ImU32 none = IM_COL32(0, 0, 0, 0);

    const bool is_live = live();
    const bool offline = !opts_.demo_mode && !is_live;
    const bool is_armed = opts_.demo_mode
        ? demo_armed_
        : (is_live && (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered));
    const bool is_triggered = !opts_.demo_mode && is_live && analyzer_status_.state == AnalyzerState::triggered;
    const bool is_freerun = opts_.demo_mode
        ? demo_freerun_
        : (is_live && analyzer_status_.state == AnalyzerState::freerun);
    const bool is_captured = opts_.demo_mode
        ? (!demo_armed_ && demo_trigger_ps_.has_value())
        : (is_live && analyzer_status_.state == AnalyzerState::captured);
    if (is_freerun) {
        scope_continuous_ = true;
    }
    const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;

    if (opts_.demo_mode) {
        demo_poll_clock_trigger();
    }
    // The Scope's "now": nothing is drawn (or probed) past it, so every lane ends at the same
    // instant as the clock. Demo: the running Demo time, or the frozen acquisition end. Live: the
    // worker's simulation time, or the last retained event once the capture has completed.
    const uint64_t last_event_ps = events.empty() ? 0ULL : events.back().time_ps;
    const uint64_t scope_now_ps = opts_.demo_mode
        ? demo_scope_now_ps()
        : ((has_snapshot_ && !is_captured && !analyzer_paused_) ? std::max(snapshot_.time_ps, last_event_ps)
                                                                : last_event_ps);

    // Retained trigger (P0.5): the trigger is "overwritten" when it fell out of the retained ring.
    const std::optional<uint64_t> trig_now = analyzer_paused_
        ? frozen_trigger_ps_
        : (opts_.demo_mode ? demo_trigger_ps_
                           : (analyzer_status_.trigger_hit ? std::make_optional(analyzer_status_.trigger_time_ps)
                                                           : std::nullopt));
    const bool trigger_overwritten = trig_now.has_value() && !events.empty() &&
                                     !trigger_retained(*trig_now, events.front().time_ps);

    // ---- Toolbar items (measured once; drawn in the same order) ----
    ImFont* f_sans = fonts_.sans;
    ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImFont* f_mono = fonts_.mono ? fonts_.mono : fonts_.sans;
    const float dot_r = ui_ctx_.px(3.0f);
    const float dot_slot = ui_ctx_.px(12.0f);

    // Primary slot: the one filled control (Capture), or the calm acquisition status.
    const char* status_ghost = nullptr; // clickable status (stop / cancel)
    ColorRgba status_dot = t.text_tertiary;
    const char* status_tip = nullptr;
    if (is_triggered) {
        status_ghost = "Triggered \xC2\xB7 acquiring";
        status_dot = t.warn;
        status_tip = "Trigger hit \xC2\xB7 collecting post-trigger events \xC2\xB7 click to stop (A)";
    } else if (is_armed) {
        status_ghost = "\xE2\x97\x8C Armed \xC2\xB7 waiting for trigger";
        status_dot = t.warn;
        status_tip = "Waiting for the trigger condition \xC2\xB7 click to stop waiting (A)";
    } else if (is_freerun) {
        status_ghost = "Capturing";
        status_dot = t.live;
        status_tip = "Capturing continuously \xC2\xB7 click to stop";
    }
    const char* status_text = nullptr; // passive status after Capture
    ColorRgba status_text_dot = t.text_tertiary;
    std::string status_text_s;
    if (offline) {
        status_text = "Offline";
        status_text_dot = t.fault;
    } else if (is_captured) {
        status_text_s = "Captured";
        if (trig_now.has_value()) {
            status_text_s += trigger_overwritten ? " \xC2\xB7 trigger overwritten" : " \xC2\xB7 trigger @ " + format_time_ps(*trig_now);
        }
        status_text = status_text_s.c_str();
        status_text_dot = trigger_overwritten ? t.warn : t.live;
    }
    const TriggerKind cur_kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
    const bool one_shot_needs_trigger = !scope_continuous_ && cur_kind == TriggerKind::none;
    const bool capture_disabled = offline || one_shot_needs_trigger;
    const char* capture_tip = offline ? "Capture needs Demo or a live worker"
        : (one_shot_needs_trigger ? "Choose a trigger condition first (Trigger on \xE2\x80\xA6)"
                                  : (scope_continuous_ ? "Capture continuously" : "Capture once, when the trigger condition happens (A)"));

    ImGui::PushFont(f_semi, ui_ctx_.font_px(13));
    const float capture_w = ui::ghost_button_width(ui_ctx_, ui::IconId::Record, "Capture", 0.0f, 12.0f);
    const float status_ghost_w = status_ghost != nullptr
        ? std::round(ui_ctx_.px(10.0f) + dot_slot + status_line_width(status_ghost) + ui_ctx_.px(10.0f))
        : 0.0f;
    ImGui::PopFont();
    const float primary_w = status_ghost != nullptr ? status_ghost_w : capture_w;
    ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
    const float status_text_w = status_text != nullptr ? std::round(dot_slot + status_line_width(status_text)) : 0.0f;
    static constexpr std::array<const char*, 2> kModeItems{"One-shot", "Continuous"};
    const float mode_w = std::round(ImGui::CalcTextSize(kModeItems[scope_continuous_ ? 1 : 0]).x + ui_ctx_.px(8.0f + 20.0f));
    const ImVec2 on_sz = ImGui::CalcTextSize("Trigger on");
    const float net_w = std::round(
        ImGui::CalcTextSize(kCanonicalNetItems[std::clamp(selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1)]).x +
        ui_ctx_.px(28.0f));
    static constexpr const char* kKindItems[] = {
        "Off",
        "\xE2\x86\x91 rising",
        "\xE2\x86\x93 falling",
        "\xE2\x86\x95 any edge",
        "= value",
        "has X",
        "has Z",
    };
    static_assert(std::size(kKindItems) == 7u, "trigger kinds must match ipc::TriggerKind");
    const float kind_w = std::round(ImGui::CalcTextSize(kKindItems[static_cast<int>(cur_kind)]).x + ui_ctx_.px(28.0f));
    ImGui::PopFont();

    // Bit selector for Rising / Falling on a bus (SW[7:0] rising watches ONE bit, shown here).
    const unsigned net_bits = canonical_net_width(selected_net_);
    const bool show_bit_sel = trigger_needs_bit_selector(cur_kind, net_bits);
    std::vector<std::string> bit_names;
    if (show_bit_sel) {
        static constexpr std::array<const char*, 5> kBtn{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
        for (unsigned b = 0; b < net_bits; ++b) {
            char nb[16];
            if (selected_net_ == static_cast<int>(kLaneNetSwitches)) {
                std::snprintf(nb, sizeof(nb), "SW%u", b);
            } else if (selected_net_ == static_cast<int>(kLaneNetLeds)) {
                std::snprintf(nb, sizeof(nb), "LD%u", b);
            } else if (selected_net_ == 17 && b < kBtn.size()) {
                std::snprintf(nb, sizeof(nb), "%s", kBtn[b]);
            } else {
                std::snprintf(nb, sizeof(nb), "bit %u", b);
            }
            bit_names.emplace_back(nb);
        }
    }
    int sel_bit = std::clamp(trigger_selected_bit(workspace_cfg_.trigger.mask & net_bus_mask(net_bits)), 0,
                             static_cast<int>(std::max(1u, net_bits)) - 1);
    float bit_w = 0.0f;
    float bit_lbl_w = 0.0f; // the quiet "bit" prefix that names the third dropdown
    if (show_bit_sel) {
        ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
        bit_w = std::round(ImGui::CalcTextSize(bit_names[static_cast<std::size_t>(sel_bit)].c_str()).x + ui_ctx_.px(28.0f));
        bit_lbl_w = std::round(ImGui::CalcTextSize("bit").x + ui_ctx_.px(2.0f));
        ImGui::PopFont();
    }

    // "= Value" editor: unframed "= 0x3C" between ghost - / +, or a ghost "= 1" flip for 1-bit.
    const bool show_value_editor = cur_kind == TriggerKind::value_eq;
    const uint64_t value_bus_mask = net_bus_mask(net_bits);
    char value_text[40]{};
    if (show_value_editor) {
        const uint64_t m = workspace_cfg_.trigger.mask;
        const unsigned long long exp_v = static_cast<unsigned long long>(workspace_cfg_.trigger.expected & value_bus_mask);
        if (net_bits == 1u) {
            std::snprintf(value_text, sizeof(value_text), "= %llu", exp_v & 1ULL);
        } else if (m != 0ULL && (m & ~value_bus_mask) == 0ULL && m != value_bus_mask) {
            std::snprintf(value_text, sizeof(value_text), "= 0x%02llX & 0x%02llX", exp_v, static_cast<unsigned long long>(m));
        } else {
            std::snprintf(value_text, sizeof(value_text), "= 0x%02llX", exp_v);
        }
    }
    float value_text_w = 0.0f;
    if (show_value_editor) {
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : f_mono, ui_ctx_.font_px(13));
        value_text_w = ImGui::CalcTextSize(value_text).x;
        ImGui::PopFont();
    }
    const float icon_btn = ui_ctx_.px(28.0f);
    const float value_w = !show_value_editor ? 0.0f
        : (net_bits == 1u ? std::round(value_text_w + ui_ctx_.px(20.0f))
                          : std::round(icon_btn * 2.0f + value_text_w + ui_ctx_.px(12.0f)));

    // Right cluster: - 100% +  Fit  Hold  Clear (borderless ghost icons).
    const float pct_w = ui_ctx_.px(46.0f);
    const float r_gap = ui_ctx_.px(4.0f);
    const float right_w = icon_btn + pct_w + icon_btn + r_gap * 2.0f + icon_btn + r_gap + icon_btn + r_gap + icon_btn;
    const float l_gap = ui_ctx_.px(8.0f);
    const float on_gap = ui_ctx_.px(4.0f);

    std::vector<float> left_items;
    left_items.push_back(primary_w);
    if (status_text != nullptr) {
        left_items.push_back(status_text_w);
    }
    left_items.push_back(mode_w);
    left_items.push_back(on_sz.x + on_gap + net_w + on_gap + kind_w + (show_bit_sel ? on_gap + bit_lbl_w + bit_w : 0.0f));
    if (show_value_editor) {
        left_items.push_back(value_w);
    }
    auto simulate_rows = [&](float avail_w, bool& single_row_out) {
        float left_total = 0.0f;
        for (float w : left_items) {
            left_total += w + l_gap;
        }
        single_row_out = left_total + ui_ctx_.px(16.0f) + right_w <= avail_w + 0.5f;
        if (single_row_out) {
            return 1;
        }
        int rows = 1;
        float x = 0.0f;
        for (float w : left_items) {
            if (x > 0.5f && x + w > avail_w + 0.5f) {
                x = 0.0f;
                ++rows;
            }
            x += w + l_gap;
        }
        if (x > 0.5f && x + right_w > avail_w + 0.5f) {
            ++rows;
        }
        return rows;
    };

    const float inner_h = r.h - 2.0f * pad;
    bool est_single = false;
    const int est_rows = simulate_rows(std::max(ui_ctx_.px(160.0f), r.w - 2.0f * pad), est_single);
    const float est_toolbar_h = tb_h + static_cast<float>(est_rows - 1) * row_step;
    const bool drawer_cramped = (inner_h - est_toolbar_h) < min_wave_h;

    ImGuiWindowFlags drawer_flags =
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollWithMouse;
    if (!drawer_cramped) {
        drawer_flags |= ImGuiWindowFlags_NoScrollbar;
    }

    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, 0.0f));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.chrome));
    ImGui::Begin("##BottomAnalyzer", nullptr, drawer_flags);
    if (!drawer_cramped && ImGui::GetScrollY() != 0.0f) {
        ImGui::SetScrollY(0.0f);
    }

    ImDrawList* win_dl = ImGui::GetWindowDrawList();
    // Docked chrome: one flat tone and a single top hairline (no shadow, no frame).
    ui::hairline(win_dl, ui_ctx_, ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y));

    constexpr uint64_t kMaxViewSpanPs = 100'000'000'000'000ULL;
    constexpr uint64_t kMaxU64 = std::numeric_limits<uint64_t>::max();
    auto apply_view_range = [&](uint64_t start_ps, uint64_t new_span) {
        const uint64_t clamped_span = std::clamp<uint64_t>(new_span, 1000ULL, kMaxViewSpanPs);
        view_start_ps_ = std::min(start_ps, kMaxU64 - clamped_span);
        view_end_ps_ = view_start_ps_ + clamped_span;
    };

    auto fit_waveform = [&]() {
        if (events.empty() && opts_.demo_mode && demo_time_ps_ > 0u) {
            apply_view_range(0u, std::max<uint64_t>(100'000ULL, demo_time_ps_));
            base_span_ps_ = std::max<uint64_t>(1000ULL, view_end_ps_ - view_start_ps_);
        } else if (!events.empty()) {
            uint64_t mn = events.front().time_ps;
            uint64_t mx = events.back().time_ps;
            for (const auto& ev : events) {
                mn = std::min(mn, ev.time_ps);
                mx = std::max(mx, ev.time_ps);
            }
            // Fit always includes the triggering event whenever it is still retained.
            if (trig_now.has_value() && trigger_retained(*trig_now, mn)) {
                mx = std::max(mx, *trig_now);
            }
            if (opts_.demo_mode) {
                mx = std::max(mx, demo_scope_now_ps()); // the analytic clock runs up to "now"
            }
            const uint64_t raw_span = (mx > mn) ? (mx - mn) : 100'000ULL;
            const uint64_t fitted_span = std::clamp<uint64_t>(raw_span, 100'000ULL, kMaxViewSpanPs);
            apply_view_range(mn, fitted_span);
            base_span_ps_ = std::max<uint64_t>(1000ULL, view_end_ps_ - view_start_ps_);
        }
    };
    if (pending_view_range_.has_value()) {
        apply_view_range(pending_view_range_->first, pending_view_range_->second);
        pending_view_range_.reset();
    }
    if (fit_waveform_requested_) {
        fit_waveform();
        fit_waveform_requested_ = false;
    }

    auto clear_pending_arm = [&]() {
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = false;
        pending_arm_deferred_ = false;
        pending_configure_only_ = false;
        trigger_reconfig_rearm_ = false;
        trigger_reconfig_dirty_ = false;
    };
    auto stop_capture = [&]() {
        if (opts_.demo_mode) {
            // Stop ends acquisition: the retained samples and the analytic clock freeze here
            // while the Demo board itself keeps running.
            demo_armed_ = false;
            demo_freerun_ = false;
            demo_end_acquisition(demo_time_ps_);
            external_dirty_ = true;
        } else if (is_live) {
            if (controls_.command(pack_analyzer_control(AnalyzerSubop::disarm))) {
                clear_pending_arm();
            } else {
                show_toast("Command queue full: stop dropped; retry", true);
            }
        }
    };
    auto start_capture = [&]() {
        if (scope_continuous_) {
            if (opts_.demo_mode) {
                demo_begin_acquisition();
                demo_freerun_ = true;
                demo_armed_ = false;
                external_dirty_ = true;
            } else if (is_live) {
                if (controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, analyzer_channel_mask_))) {
                    clear_pending_arm();
                } else {
                    show_toast("Command queue full: capture start dropped; retry", true);
                }
            }
        } else {
            trigger_arm_or_disarm(); // Configure = the one arming transaction
        }
    };

    // ---- Toolbar (44 pt row, flow-wraps when narrow) ----
    const ImVec2 tb_org = ImGui::GetCursorScreenPos();
    const float tb_w = std::max(ui_ctx_.px(160.0f), ImGui::GetContentRegionAvail().x);
    bool single_row = false;
    int row_count = simulate_rows(tb_w, single_row);
    (void)row_count;
    const float ctrl_y0 = std::round(tb_org.y + (tb_h - ctrl_h) * 0.5f);
    float fx = tb_org.x;
    float fy = ctrl_y0;
    int rows_used = 1;
    auto flow_next = [&](float item_w, float item_gap) -> ImVec2 {
        if (!single_row && fx > tb_org.x + 0.5f && (fx + item_w) > (tb_org.x + tb_w + 0.5f)) {
            fx = tb_org.x;
            fy += row_step;
            ++rows_used;
        }
        const ImVec2 pos(fx, fy);
        fx += item_w + item_gap;
        return pos;
    };
    auto draw_dot_text = [&](ImVec2 pos, ColorRgba dot, const char* text, ColorRgba fg) {
        win_dl->AddCircleFilled(ui_ctx_.snap(ImVec2(pos.x + dot_r, pos.y + ctrl_h * 0.5f)), dot_r, ui::to_imu32(dot), 12);
        const ImVec2 ts = ImGui::CalcTextSize(text);
        win_dl->AddText(ImVec2(ui_ctx_.snap(pos.x + dot_slot), ui_ctx_.snap(pos.y + (ctrl_h - ts.y) * 0.5f)), ui::to_imu32(fg), text);
    };

    // 1. Capture (the only filled control) or the clickable acquisition status.
    {
        const ImVec2 pos = flow_next(primary_w, l_gap);
        ImGui::SetCursorScreenPos(pos);
        if (status_ghost != nullptr) {
            const bool clicked = ImGui::InvisibleButton("##AnStatus", ImVec2(status_ghost_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            const bool hov = ImGui::IsItemHovered();
            if (hov || ImGui::IsItemActive()) {
                ui::crisp_frame(win_dl, ui_ctx_, pos, ImVec2(pos.x + status_ghost_w, pos.y + ctrl_h),
                                ui::to_imu32(ImGui::IsItemActive() ? t.pressed : t.hover), none, ui_ctx_.px(6.0f));
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                ui::studio_tooltip(ui_ctx_, status_tip, "A");
            }
            if (ui::show_keyboard_focus_ring()) {
                ui::draw_focus_ring(ui_ctx_, win_dl, pos, ImVec2(pos.x + status_ghost_w, pos.y + ctrl_h), ui_ctx_.px(6.0f));
            }
            ImGui::PushFont(f_semi, ui_ctx_.font_px(13));
            draw_dot_text(ImVec2(pos.x + ui_ctx_.px(10.0f), pos.y), status_dot, status_ghost, hov ? t.text_primary : t.text_secondary);
            ImGui::PopFont();
            if (clicked) {
                stop_capture();
            }
        } else if (ui::ghost_button(ui_ctx_, "##AnCapture", ui::IconId::Record, "Capture", capture_tip, "A", 28.0f, 0.0f,
                                    ui::GhostTone::Run, capture_disabled, 12.0f)) {
            if (opts_.demo_mode) {
                demo_trigger_ps_.reset();
            }
            start_capture();
        }
    }
    // 2. Passive status (Captured / Offline).
    if (status_text != nullptr) {
        const ImVec2 pos = flow_next(status_text_w, l_gap);
        ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
        draw_dot_text(pos, status_text_dot, status_text, t.text_secondary);
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(pos);
        ImGui::Dummy(ImVec2(status_text_w, ctrl_h));
        if (trigger_overwritten && ImGui::IsItemHovered()) {
            ui::studio_tooltip(ui_ctx_, "The triggering event fell out of the retained 8,192-event history");
        }
    }
    // 3. Mode: borderless text dropdown.
    {
        const ImVec2 pos = flow_next(mode_w, l_gap);
        ImGui::SetCursorScreenPos(pos);
        int mode_idx = scope_continuous_ ? 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##AnMode", mode_idx, kModeItems.data(), 2, mode_w,
                             "One-shot: capture once at the trigger \xC2\xB7 Continuous: keep capturing", offline, 28.0f, true)) {
            const bool want_cont = mode_idx == 1;
            if (want_cont != scope_continuous_) {
                if (is_freerun || is_armed) {
                    stop_capture();
                }
                scope_continuous_ = want_cont;
            }
        }
    }
    // 4. "Trigger on  SW[7:0] v  ↑ rising v  [SW0 v]" -- one borderless condition group.
    {
        const float grp_w = on_sz.x + on_gap + net_w + on_gap + kind_w + (show_bit_sel ? on_gap + bit_lbl_w + bit_w : 0.0f);
        const ImVec2 pos = flow_next(grp_w, l_gap);
        float cx = pos.x;
        ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
        win_dl->AddText(ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(pos.y + (ctrl_h - on_sz.y) * 0.5f)), ui::to_imu32(t.text_tertiary),
                        "Trigger on");
        ImGui::PopFont();
        cx += on_sz.x + on_gap;
        bool trigger_cfg_changed = false;
        const int prev_net = selected_net_;
        ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
        (void)ui::studio_combo(ui_ctx_, "##TrigNet", selected_net_, kCanonicalNetItems,
                               static_cast<int>(std::size(kCanonicalNetItems)), net_w, "Trigger source net", false, 28.0f, true);
        const bool net_edited = selected_net_ != prev_net;
        trigger_cfg_changed |= net_edited;
        cx += net_w + on_gap;
        const int prev_kind = selected_kind_;
        ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
        (void)ui::studio_combo(ui_ctx_, "##TrigKind", selected_kind_, kKindItems, static_cast<int>(std::size(kKindItems)),
                               kind_w, "Trigger edge or bus condition", false, 28.0f, true);
        const bool kind_edited = selected_kind_ != prev_kind;
        trigger_cfg_changed |= kind_edited;
        cx += kind_w + on_gap;
        const auto new_kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
        const unsigned new_bits = canonical_net_width(selected_net_);
        if (show_bit_sel && !net_edited && !kind_edited) {
            ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
            win_dl->AddText(ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(pos.y + (ctrl_h - on_sz.y) * 0.5f)),
                            ui::to_imu32(t.text_tertiary), "bit");
            ImGui::PopFont();
            cx += bit_lbl_w;
            ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
            std::vector<const char*> items;
            items.reserve(bit_names.size());
            for (const auto& n : bit_names) {
                items.push_back(n.c_str());
            }
            int b = sel_bit;
            if (ui::studio_combo(ui_ctx_, "##TrigBit", b, items.data(), static_cast<int>(items.size()), bit_w,
                                 "Select single bit for edge trigger (a bus edge watches exactly one bit)", false, 28.0f, true) &&
                b != sel_bit) {
                sel_bit = b;
                workspace_cfg_.trigger.mask = 1ULL << static_cast<unsigned>(b);
                workspace_cfg_.trigger.expected = workspace_cfg_.trigger.mask;
                trigger_cfg_changed = true;
            }
        }
        // Mask policy (scope_truth.hpp): one bit for bus edges, the whole bus for Any / X / Z;
        // = Value keeps a usable explicit mask.
        if (net_edited || kind_edited) {
            if (new_kind == TriggerKind::value_eq) {
                const uint64_t bus = net_bus_mask(new_bits);
                const uint64_t cur = workspace_cfg_.trigger.mask;
                if (net_edited || kind_edited || cur == 0ULL || (cur & ~bus) != 0ULL) {
                    workspace_cfg_.trigger.mask = bus;
                    workspace_cfg_.trigger.expected &= bus;
                }
            } else {
                const int keep_bit = net_edited ? 0 : sel_bit;
                workspace_cfg_.trigger.mask = trigger_mask_for(new_kind, new_bits, keep_bit, 0ULL);
                workspace_cfg_.trigger.expected = workspace_cfg_.trigger.mask;
            }
        }
        // A trigger edit while armed must reach the live worker now, not at the next manual re-arm.
        if (trigger_cfg_changed && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) {
            reconfigure_armed_trigger();
        }
        if (trigger_cfg_changed && opts_.demo_mode && demo_armed_) {
            demo_arm_time_ps_ = demo_time_ps_; // re-arm the Demo condition from now
        }
    }
    // 5. "= Value" editor (unframed).
    if (show_value_editor) {
        const ImVec2 pos = flow_next(value_w, l_gap);
        bool val_changed = false;
        if (net_bits == 1u) {
            ImGui::SetCursorScreenPos(pos);
            const bool one = (workspace_cfg_.trigger.expected & 1ULL) != 0ULL;
            ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : f_mono, ui_ctx_.font_px(13));
            const bool clk = ImGui::InvisibleButton("##TrigVal", ImVec2(value_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            const bool hov = ImGui::IsItemHovered();
            if (hov) {
                ui::crisp_frame(win_dl, ui_ctx_, pos, ImVec2(pos.x + value_w, pos.y + ctrl_h), ui::to_imu32(t.hover), none,
                                ui_ctx_.px(6.0f));
                ui::studio_tooltip(ui_ctx_, "Trigger when the net equals this value (click to flip)");
            }
            const ImVec2 vs = ImGui::CalcTextSize(value_text);
            win_dl->AddText(ImVec2(ui_ctx_.snap(pos.x + (value_w - vs.x) * 0.5f), ui_ctx_.snap(pos.y + (ctrl_h - vs.y) * 0.5f)),
                            ui::to_imu32(t.text_primary), value_text);
            ImGui::PopFont();
            if (clk) {
                workspace_cfg_.trigger.mask = 1ULL;
                workspace_cfg_.trigger.expected = one ? 0ULL : 1ULL;
                val_changed = true;
            }
        } else {
            const uint64_t cur = workspace_cfg_.trigger.expected & value_bus_mask;
            ImGui::SetCursorScreenPos(pos);
            if (ui::ghost_icon_button(ui_ctx_, "##TrigValDn", ui::IconId::Minus, "Expected value \xE2\x88\x92 1", nullptr, 28.0f)) {
                workspace_cfg_.trigger.mask = value_bus_mask;
                workspace_cfg_.trigger.expected = (cur - 1ULL) & value_bus_mask;
                val_changed = true;
            }
            ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : f_mono, ui_ctx_.font_px(13));
            const ImVec2 vs = ImGui::CalcTextSize(value_text);
            win_dl->AddText(ImVec2(ui_ctx_.snap(pos.x + icon_btn + ui_ctx_.px(6.0f)), ui_ctx_.snap(pos.y + (ctrl_h - vs.y) * 0.5f)),
                            ui::to_imu32(t.text_primary), value_text);
            ImGui::PopFont();
            ImGui::SetCursorScreenPos(ImVec2(pos.x + icon_btn + value_text_w + ui_ctx_.px(12.0f), pos.y));
            if (ui::ghost_icon_button(ui_ctx_, "##TrigValUp", ui::IconId::Plus, "Expected value + 1", nullptr, 28.0f)) {
                workspace_cfg_.trigger.mask = value_bus_mask;
                workspace_cfg_.trigger.expected = (cur + 1ULL) & value_bus_mask;
                val_changed = true;
            }
        }
        if (val_changed && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) {
            reconfigure_armed_trigger();
        }
    }

    // ---- Right cluster: - 100% +  Fit  Hold  Clear ----
    uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
    const uint64_t mid = view_start_ps_ + span / 2ULL;
    const double base_span = static_cast<double>(std::max<uint64_t>(base_span_ps_, 1000ULL));
    const double raw_zoom = (base_span / static_cast<double>(span)) * 100.0;
    const int zoom_pct = static_cast<int>(std::clamp(std::llround(std::clamp(raw_zoom, 1.0, 99999.0)), 1LL, 99999LL));
    char zoom_buf[16];
    std::snprintf(zoom_buf, sizeof(zoom_buf), "%d%%", zoom_pct);
    if (single_row) {
        fx = tb_org.x + tb_w - right_w;
    } else if (fx > tb_org.x + 0.5f && (fx + right_w) > (tb_org.x + tb_w + 0.5f)) {
        fx = tb_org.x;
        fy += row_step;
        ++rows_used;
    }
    {
        const ImVec2 pos = flow_next(right_w, 0.0f);
        float rx = pos.x;
        ImGui::SetCursorScreenPos(ImVec2(rx, pos.y));
        if (ui::ghost_icon_button(ui_ctx_, "##AnZoomOut", ui::IconId::Minus, "Zoom out the time axis", nullptr, 28.0f)) {
            const uint64_t next_span = (span >= kMaxViewSpanPs / 2ULL) ? kMaxViewSpanPs : (span * 2ULL);
            const uint64_t next_start = (mid > next_span / 2ULL) ? (mid - next_span / 2ULL) : 0ULL;
            apply_view_range(next_start, next_span);
        }
        rx += icon_btn;
        ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(12));
        const ImVec2 pct_sz = ImGui::CalcTextSize(zoom_buf);
        win_dl->AddText(ImVec2(ui_ctx_.snap(rx + (pct_w - pct_sz.x) * 0.5f), ui_ctx_.snap(pos.y + (ctrl_h - pct_sz.y) * 0.5f)),
                        ui::to_imu32(t.text_secondary), zoom_buf);
        ImGui::PopFont();
        rx += pct_w;
        ImGui::SetCursorScreenPos(ImVec2(rx, pos.y));
        if (ui::ghost_icon_button(ui_ctx_, "##AnZoomIn", ui::IconId::Plus, "Zoom in the time axis", nullptr, 28.0f)) {
            const uint64_t next_span = std::max<uint64_t>(1000ULL, span / 2ULL);
            const uint64_t next_start = (mid > next_span / 2ULL) ? (mid - next_span / 2ULL) : 0ULL;
            apply_view_range(next_start, next_span);
        }
        rx += icon_btn + r_gap * 2.0f;
        ImGui::SetCursorScreenPos(ImVec2(rx, pos.y));
        if (ui::ghost_icon_button(ui_ctx_, "##AnFit", ui::IconId::Fit, "Fit the waveform (includes the trigger)", "F", 28.0f)) {
            fit_waveform();
        }
        rx += icon_btn + r_gap;
        ImGui::SetCursorScreenPos(ImVec2(rx, pos.y));
        if (ui::ghost_icon_button(ui_ctx_, "##AnPauseCap", ui::IconId::Pause,
                                  analyzer_paused_ ? "Resume the live waveform" : "Hold the current waveform view still",
                                  "Shift+Space", 28.0f, analyzer_paused_)) {
            set_analyzer_paused(!analyzer_paused_);
        }
        rx += icon_btn + r_gap;
        ImGui::SetCursorScreenPos(ImVec2(rx, pos.y));
        if (ui::ghost_icon_button(ui_ctx_, "##AnClear", ui::IconId::Clear, "Clear captured events", nullptr, 28.0f, false, offline)) {
            if (opts_.demo_mode) {
                frozen_trigger_ps_.reset();
                demo_trigger_ps_.reset();
                demo_capture_end_ps_.reset();
                demo_events_.clear();
                demo_spi_last_levels_.reset();
                demo_spi_last_raw_.reset();
                demo_armed_ = false;
                clear_input_markers();
                external_dirty_ = true;
            } else if (is_live) {
                if (controls_.command(pack_analyzer_control(AnalyzerSubop::clear))) {
                    // Pre-Clear events must never reappear (or hide new ones behind the old
                    // ordinal): drop them now and park the reader at the present ring position.
                    if (client_) {
                        skip_analyzer_history(client_->region(), analyzer_read_cursor_, analyzer_events_);
                    } else {
                        analyzer_events_.clear();
                        analyzer_read_cursor_.reset();
                    }
                    clear_input_markers();
                    frozen_trigger_ps_.reset();
                    clear_pending_arm();
                } else {
                    status_message_ = "Command queue full: analyzer clear dropped; retry";
                    status_is_error_ = true;
                    show_toast(status_message_, true);
                }
            }
        }
    }

    const float toolbar_h = tb_h + static_cast<float>(rows_used - 1) * row_step;
    ImGui::SetCursorScreenPos(ImVec2(tb_org.x, tb_org.y + toolbar_h));

    // ---- Waveform Canvas (Sticky Time Ruler + Default Lanes + Dynamic Probed Pmod Tracks) ----
    struct ChannelInfo {
        uint32_t net_id;
        std::string name;
        bool is_bus;
        bool is_pmod_probe;
    };
    // Smart default lanes: clk/switches/leds always; SPI with a Pmod OLED, I2C with a Pmod ACL
    // (or a live PS session). User-probed Pmod pins are appended below and never clobbered.
    auto lane_name = [](uint32_t nid) -> const char* {
        switch (nid) {
        case kLaneNetClk: return "clk";
        case kLaneNetSwitches: return "SW[7:0]";
        case kLaneNetLeds: return "LD[7:0]";
        case kLaneNetButtons: return "BTN[4:0]";
        case kLaneNetSpiSclk: return "spi_sclk";
        case kLaneNetSpiCsN: return "spi_cs_n";
        case kLaneNetSpiMosi: return "spi_mosi";
        case kLaneNetI2cScl: return "i2c_scl";
        case kLaneNetI2cSda: return "i2c_sda";
        default: return "net";
        }
    };
    const std::vector<uint32_t> default_lanes = select_default_analyzer_lanes(
        opts_.demo_mode,
        pmod_cards_.oled_port >= 0,
        pmod_cards_.acl_port >= 0,
        has_snapshot_ ? snapshot_.mode : 0u);
    std::vector<ChannelInfo> channels;
    channels.reserve(default_lanes.size() + probed_pmod_nets_.size());
    for (const uint32_t nid : default_lanes) {
        channels.push_back({nid, lane_name(nid), nid == kLaneNetSwitches || nid == kLaneNetLeds || nid == kLaneNetButtons, false});
    }
    for (const uint32_t nid : probed_pmod_nets_) {
        const PmodPinMeta* meta = find_pmod_pin_meta(nid);
        channels.push_back({
            nid,
            meta != nullptr ? std::string(meta->name) : ("Pmod" + std::to_string(nid)),
            false,
            true,
        });
    }

    // Connected live session with nothing captured on any shown lane -> inviting empty state
    // instead of dead flat-0 lines (offline keeps the plain lanes: Run cannot work there).
    bool live_empty = !opts_.demo_mode && is_live;
    if (live_empty) {
        for (const auto& ev : events) {
            const bool shown = std::any_of(channels.begin(), channels.end(), [&](const ChannelInfo& c) {
                return c.net_id == ev.net_id;
            });
            if (shown) {
                live_empty = false;
                break;
            }
        }
    }

    const ImVec2 canvas_avail = ImGui::GetContentRegionAvail();
    const float canvas_w = std::max(ui_ctx_.px(260.0f), canvas_avail.x);
    const float unscrolled_avail_h = inner_h - toolbar_h;
    const float canvas_h = drawer_cramped
        ? std::max(unscrolled_avail_h, min_wave_h)
        : std::max(ui_ctx_.px(84.0f), unscrolled_avail_h);
    const float label_w = ui_ctx_.px(164.0f);
    const float wave_w = std::max(ui_ctx_.px(64.0f), canvas_w - label_w);
    const float lanes_viewport_h = std::max(ui_ctx_.px(48.0f), canvas_h - ruler_h);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float x_start = p0.x + label_w;
    const float y_lanes = p0.y + ruler_h;
    const ImGuiIO& io = ImGui::GetIO();

    // Name column stays on the chrome; only the waveform area is a recessed well. One hairline
    // separates them (no frame, no ruler slab).
    win_dl->AddRectFilled(ImVec2(x_start, p0.y), ImVec2(p0.x + canvas_w, p0.y + canvas_h), ui::to_imu32(t.well));
    ui::crisp_vline(win_dl, ui_ctx_, x_start, p0.y, p0.y + canvas_h, ui::to_imu32(t.hairline));

    span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;

    // Gather nice ruler ticks once for both the sticky ruler and lane vertical gridlines
    const uint64_t tick_step = std::max<uint64_t>(
        1ULL,
        std::max<uint64_t>(compute_nice_tick_step(span, wave_w, ui_ctx_.px(108.0f)), span / 256ULL));
    std::vector<std::pair<float, uint64_t>> ticks;
    const uint64_t start_rem = view_start_ps_ % tick_step;
    const uint64_t align_add = (start_rem == 0ULL) ? 0ULL : (tick_step - start_rem);
    if (view_end_ps_ >= view_start_ps_ && align_add <= kMaxU64 - view_start_ps_) {
        uint64_t tk = view_start_ps_ + align_add;
        while (tk <= view_end_ps_) {
            const float u = static_cast<float>(static_cast<double>(tk - view_start_ps_) / static_cast<double>(span));
            const float tick_x = x_start + u * wave_w;
            if (tick_x >= x_start && tick_x <= x_start + wave_w - ui_ctx_.px(2.0f)) {
                ticks.emplace_back(tick_x, tk);
            }
            if (view_end_ps_ - tk < tick_step) {
                break;
            }
            tk += tick_step;
        }
    }

    // Sticky ruler: mono tertiary labels, 6% gridlines, no slab.
    const ImU32 grid_col = ui::to_imu32(t.text_primary, 0.06f);
    const ImU32 tick_col = ui::to_imu32(t.text_tertiary, 0.60f);
    ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(12));
    {
        const std::string win_lbl = format_time_ps(span) + " window";
        const ImVec2 win_sz = ImGui::CalcTextSize(win_lbl.c_str());
        win_dl->AddText(
            ImVec2(ui_ctx_.snap(p0.x + ui_ctx_.px(4.0f)), ui_ctx_.snap(p0.y + (ruler_h - win_sz.y) * 0.5f)),
            ui::to_imu32(t.text_tertiary),
            win_lbl.c_str());
    }
    for (const auto& [tick_x, tk] : ticks) {
        win_dl->AddLine(ImVec2(std::round(tick_x), y_lanes - ui_ctx_.px(4.0f)), ImVec2(std::round(tick_x), y_lanes), tick_col, 1.0f);
        const std::string t_lbl = format_time_ps(tk);
        const ImVec2 ts = ImGui::CalcTextSize(t_lbl.c_str());
        if (tick_x + ts.x + ui_ctx_.px(5.0f) <= p0.x + canvas_w - ui_ctx_.px(4.0f)) {
            win_dl->AddText(
                ImVec2(ui_ctx_.snap(tick_x + ui_ctx_.px(3.0f)), ui_ctx_.snap(p0.y + (ruler_h - ts.y) * 0.5f)),
                ui::to_imu32(t.text_tertiary),
                t_lbl.c_str());
        }
    }
    ImGui::PopFont();
    ui::crisp_hline(win_dl, ui_ctx_, x_start, p0.x + canvas_w, y_lanes, ui::to_imu32(t.hairline));

    const float lane_h = std::clamp(
        std::floor((lanes_viewport_h - ui_ctx_.px(10.0f)) / static_cast<float>(std::max<std::size_t>(1u, channels.size()))),
        lane_min_h, lane_max_h);
    float total_lanes_h = 0.0f;
    std::vector<float> lane_ys(channels.size(), 0.0f);
    std::vector<float> lane_hs(channels.size(), 0.0f);
    for (std::size_t ch = 0; ch < channels.size(); ++ch) {
        lane_ys[ch] = total_lanes_h;
        lane_hs[ch] = lane_h;
        total_lanes_h += lane_hs[ch];
    }
    // Content height the drawer would need to show every lane without dead canvas; the drawer
    // auto-sizes to min(user height, this) unless the user dragged it taller.
    scope_content_h_pt_ = (toolbar_h + ruler_h + lane_max_h * static_cast<float>(channels.size()) + ui_ctx_.px(48.0f)) / std::max(0.01f, ui_ctx_.px(1.0f));

    // Scrollable Waveform Lanes Child
    ImGui::SetCursorScreenPos(ImVec2(p0.x + 1.0f, y_lanes + 1.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    const ImGuiWindowFlags scroll_flags =
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
    bool wheel_handled = false;
    std::optional<uint32_t> unprobe_requested;
    if (ImGui::BeginChild("##WaveLanesScroll", ImVec2(canvas_w - 2.0f, std::max(ui_ctx_.px(32.0f), lanes_viewport_h - 2.0f)), ImGuiChildFlags_None, scroll_flags)) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 l0 = ImGui::GetCursorScreenPos();
        const float lx_start = l0.x + label_w - 1.0f;
        const float l_wave_w = std::max(ui_ctx_.px(48.0f), (canvas_w - 2.0f) - (label_w - 1.0f));

        // Interactive hitbox over the waveform tracks (wheel zoom, drag pan, double-click Fit)
        ImGui::SetCursorScreenPos(ImVec2(lx_start, l0.y));
        ImGui::InvisibleButton("##WaveTrackInteract", ImVec2(l_wave_w, total_lanes_h), ImGuiButtonFlags_MouseButtonLeft);
        const bool wave_hovered = ImGui::IsItemHovered();
        const bool wave_active = ImGui::IsItemActive();

        // Bidirectional cross-highlighting: detect hovered Analyzer track row (label OR waveform)
        std::optional<uint32_t> next_hovered_analyzer_net;
        if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
            io.MousePos.x >= l0.x && io.MousePos.x <= l0.x + canvas_w - 2.0f) {
            for (std::size_t ch = 0; ch < channels.size(); ++ch) {
                const float ry0 = l0.y + lane_ys[ch];
                const float ry1 = ry0 + lane_hs[ch];
                if (io.MousePos.y >= ry0 && io.MousePos.y < ry1) {
                    next_hovered_analyzer_net = channels[ch].net_id;
                    break;
                }
            }
        }
        if (next_hovered_analyzer_net != hovered_analyzer_net_) {
            hovered_analyzer_net_ = next_hovered_analyzer_net;
            external_dirty_ = true;
        }

        if (wave_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
            fit_waveform_requested_ = true;
            external_dirty_ = true;
        }
        if (std::abs(io.MouseWheel) > 1e-4f) {
            if (wave_hovered) {
                const double u = std::clamp(static_cast<double>(io.MousePos.x - lx_start) / static_cast<double>(l_wave_w), 0.0, 1.0);
                const uint64_t anchor_ps = view_start_ps_ + static_cast<uint64_t>(u * static_cast<double>(span));
                const double zoom_mul = (io.MouseWheel > 0.0f) ? 0.72 : 1.38;
                const uint64_t new_span = std::clamp<uint64_t>(
                    static_cast<uint64_t>(std::llround(static_cast<double>(span) * zoom_mul)),
                    1000ULL,
                    kMaxViewSpanPs);
                const uint64_t left_part = static_cast<uint64_t>(u * static_cast<double>(new_span));
                const uint64_t next_start = (anchor_ps > left_part) ? (anchor_ps - left_part) : 0ULL;
                pending_view_range_ = std::make_pair(next_start, new_span);
                external_dirty_ = true;
                wheel_handled = true;
            } else if (ImGui::IsWindowHovered() && ImGui::GetScrollMaxY() > 0.0f) {
                const float scroll_step = ui_ctx_.px(36.0f);
                const float next_scroll = std::clamp(
                    ImGui::GetScrollY() - io.MouseWheel * scroll_step,
                    0.0f,
                    ImGui::GetScrollMaxY());
                ImGui::SetScrollY(next_scroll);
                external_dirty_ = true;
                wheel_handled = true;
            }
        }
        if (wave_active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
            const double raw_delta_ps = -static_cast<double>(io.MouseDelta.x) * (static_cast<double>(span) / static_cast<double>(l_wave_w));
            const double clamped_delta_ps = std::isfinite(raw_delta_ps)
                ? std::clamp(raw_delta_ps, -static_cast<double>(kMaxViewSpanPs), static_cast<double>(kMaxViewSpanPs))
                : 0.0;
            if (clamped_delta_ps < 0.0) {
                const uint64_t shift = static_cast<uint64_t>(std::llround(-clamped_delta_ps));
                const uint64_t next_start = (view_start_ps_ > shift) ? (view_start_ps_ - shift) : 0ULL;
                pending_view_range_ = std::make_pair(next_start, span);
            } else {
                const uint64_t shift = static_cast<uint64_t>(std::llround(clamped_delta_ps));
                const uint64_t max_start = kMaxU64 - span;
                const uint64_t next_start = (shift >= max_start - std::min(view_start_ps_, max_start))
                    ? max_start
                    : (view_start_ps_ + shift);
                pending_view_range_ = std::make_pair(next_start, span);
            }
            external_dirty_ = true;
        }

        const bool crosshair_active =
            wave_hovered &&
            io.MousePos.x >= lx_start &&
            io.MousePos.x <= lx_start + l_wave_w;
        const float crosshair_x = crosshair_active ? std::clamp(io.MousePos.x, lx_start, lx_start + l_wave_w) : 0.0f;
        const double crosshair_u = crosshair_active
            ? std::clamp(static_cast<double>(crosshair_x - lx_start) / static_cast<double>(l_wave_w), 0.0, 1.0)
            : 1.0;
        uint64_t probe_ps = view_start_ps_ + static_cast<uint64_t>(crosshair_u * static_cast<double>(span));
        if (!crosshair_active) {
            probe_ps = std::min(probe_ps, scope_now_ps); // idle readout = latest value, not "—"
        }

        // Cross-highlight wash (HighlightBus signal cyan, shared with the Deck and AR labels).
        const ColorRgba hl_col = t.signal;
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const float ly0 = l0.y + lane_ys[ch];
            const float ly1 = ly0 + lane_hs[ch];
            const bool board_match = matches_board_highlight(channels[ch].net_id);
            const bool self_hover = hovered_analyzer_net_.has_value() && (*hovered_analyzer_net_ == channels[ch].net_id);
            if (board_match || self_hover) {
                dl->AddRectFilled(
                    ImVec2(l0.x, ly0),
                    ImVec2(l0.x + canvas_w - 2.0f, ly1),
                    ui::to_imu32(hl_col, board_match ? (t.is_dark ? 0.12f : 0.10f) : (t.is_dark ? 0.06f : 0.05f)));
                dl->AddRectFilled(
                    ImVec2(l0.x, ly0),
                    ImVec2(l0.x + ui_ctx_.px(2.0f), ly1),
                    ui::to_imu32(hl_col, board_match ? 0.96f : 0.72f));
            }
        }

        // Solid 6% gridlines across the lanes (no dashes, no lane rules).
        for (const auto& [tick_x, tk] : ticks) {
            (void)tk;
            ui::crisp_vline(dl, ui_ctx_, tick_x, l0.y, l0.y + total_lanes_h, grid_col);
        }

        const uint32_t cols = static_cast<uint32_t>(std::clamp(l_wave_w, 16.0f, 1024.0f));
        const std::optional<uint64_t> trig_ps = trig_now;
        const float stroke = ui_ctx_.px(2.0f);

        struct ProbeResult {
            uint64_t bits{0ULL};
            uint64_t x_mask{0ULL};
            uint64_t z_mask{0ULL};
            bool found{false};
        };
        auto probe_channel = [&](uint32_t net_id, uint64_t at_ps) -> ProbeResult {
            ProbeResult res{};
            if (at_ps > scope_now_ps) {
                return res; // beyond "now" nothing exists yet
            }
            if (opts_.demo_mode && net_id == kLaneNetClk) {
                res.found = true;
                res.bits = demo_clock_level(at_ps) ? 1ULL : 0ULL;
                return res;
            }
            for (const auto& ev : events) {
                if (ev.net_id != net_id) continue;
                if (ev.time_ps > at_ps) break;
                res.found = true;
                res.bits = ev.value.bits;
                res.x_mask = ev.value.x;
                res.z_mask = ev.value.z;
            }
            return res;
        };
        auto x_of = [&](uint64_t tp) {
            const double u = tp <= view_start_ps_ ? 0.0
                : static_cast<double>(tp - view_start_ps_) / static_cast<double>(span);
            return lx_start + static_cast<float>(std::clamp(u, 0.0, 1.0)) * l_wave_w;
        };

        std::optional<std::pair<float, float>> target_scroll_row_y;
        const bool pmod_valid_now = has_valid_pmod_visual();
        const float name_right = lx_start - ui_ctx_.px(8.0f);
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const auto& info = channels[ch];
            const float rh = lane_hs[ch];
            const float y_row0 = l0.y + lane_ys[ch];
            const float y_row1 = y_row0 + rh;
            const float y_mid = (y_row0 + y_row1) * 0.5f;
            const float lane_pad = std::max(ui_ctx_.px(6.0f), rh * 0.17f);
            const float y_hi = y_row0 + lane_pad;
            const float y_lo = y_row1 - lane_pad;
            const bool is_clk = info.net_id == kLaneNetClk;
            const bool analytic_clk = opts_.demo_mode && is_clk;
            if (info.is_pmod_probe && scroll_to_probed_net_.has_value() && info.net_id == *scroll_to_probed_net_) {
                target_scroll_row_y = std::make_pair(lane_ys[ch], lane_ys[ch] + rh);
            }

            const ipc::PmodPinVisual pv = (info.is_pmod_probe && pmod_valid_now)
                ? current_pmod_pin_visual(info.net_id)
                : ipc::PmodPinVisual{};
            const bool has_pin_fault = info.is_pmod_probe &&
                (pmod_valid_now
                    ? (pv.fault != ipc::PmodPinFault::kNone)
                    : (live() && ((analyzer_status_.active_fault_mask & (1ULL << info.net_id)) != 0ULL)));

            // Lane colour: clk is calm secondary, 1-bit levels are live green, buses signal cyan.
            const ColorRgba lane_col = has_pin_fault ? t.fault : (is_clk ? t.text_secondary : (info.is_bus ? t.signal : t.live));
            const ImU32 wave_col = ui::to_imu32(lane_col);

            // ---- Name column (on chrome): optional probe dot, mono 12 name, FLT tag ----
            float lbl_x = l0.x + ui_ctx_.px(4.0f);
            if (info.is_pmod_probe) {
                dl->AddCircleFilled(
                    ui_ctx_.snap(ImVec2(l0.x + ui_ctx_.px(7.0f), y_mid)),
                    ui_ctx_.px(3.0f),
                    ui::to_imu32(has_pin_fault ? t.fault : t.signal),
                    12);
                lbl_x = l0.x + ui_ctx_.px(14.0f);
            }
            ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(14));
            const ImVec2 lbl_sz = ImGui::CalcTextSize(info.name.c_str());
            dl->AddText(
                ImVec2(ui_ctx_.snap(lbl_x), ui_ctx_.snap(y_mid - lbl_sz.y * 0.5f)),
                ui::to_imu32(info.is_pmod_probe ? t.text_primary : t.text_secondary),
                info.name.c_str());
            ImGui::PopFont();
            if (has_pin_fault) {
                ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : f_mono, ui_ctx_.font_mono_px(12));
                const ImVec2 flt_sz = ImGui::CalcTextSize("FLT");
                dl->AddText(
                    ImVec2(ui_ctx_.snap(lbl_x + lbl_sz.x + ui_ctx_.px(6.0f)), ui_ctx_.snap(y_mid - flt_sz.y * 0.5f)),
                    ui::to_imu32(t.fault), "FLT");
                ImGui::PopFont();
            }

            // Ghost '×' unprobe (keyboard navigable) for probed Pmod tracks.
            float value_right = name_right;
            if (info.is_pmod_probe) {
                const float btn_sz = ui_ctx_.px(20.0f);
                const ImVec2 bx0(ui_ctx_.snap(name_right - btn_sz + ui_ctx_.px(4.0f)), ui_ctx_.snap(y_mid - btn_sz * 0.5f));
                const ImVec2 bx1(bx0.x + btn_sz, bx0.y + btn_sz);
                ImGui::SetCursorScreenPos(bx0);
                ImGui::PushID(static_cast<int>(1000u + info.net_id));
                const bool rm_clk = ImGui::InvisibleButton("##UnprobePin", ImVec2(btn_sz, btn_sz), ImGuiButtonFlags_EnableNav);
                const bool rm_hov = ImGui::IsItemHovered();
                const bool rm_focus = ui::show_keyboard_focus_ring();
                ImGui::PopID();
                if (rm_hov) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    dl->AddRectFilled(bx0, bx1, ui::to_imu32(t.hover), ui_ctx_.px(4.0f));
                    ui::studio_tooltip(ui_ctx_, "Remove pin probe");
                }
                if (rm_focus) {
                    ui::draw_focus_ring(ui_ctx_, dl, bx0, bx1, ui_ctx_.px(4.0f));
                }
                ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(14));
                const char* x_glyph = "\xC3\x97";
                const ImVec2 xsz = ImGui::CalcTextSize(x_glyph);
                dl->AddText(
                    ImVec2(ui_ctx_.snap(bx0.x + (btn_sz - xsz.x) * 0.5f), ui_ctx_.snap(bx0.y + (btn_sz - xsz.y) * 0.5f)),
                    ui::to_imu32(rm_hov ? t.text_primary : t.text_tertiary),
                    x_glyph);
                ImGui::PopFont();
                if (rm_clk) {
                    unprobe_requested = info.net_id;
                }
                value_right = bx0.x - ui_ctx_.px(4.0f);
            }

            // ---- Right-aligned bare mono value at the cursor (no chip) ----
            const ProbeResult pr = probe_channel(info.net_id, probe_ps);
            char val_txt[12]{};
            ColorRgba val_fg = t.text_secondary;
            const uint64_t lane_mask = info.is_bus ? 0xFFULL : 1ULL;
            if (!pr.found) {
                std::snprintf(val_txt, sizeof(val_txt), "\xE2\x80\x94");
                val_fg = t.text_tertiary;
            } else if ((pr.x_mask & lane_mask) != 0ULL) {
                std::snprintf(val_txt, sizeof(val_txt), info.is_bus ? "0xXX" : "X");
                val_fg = t.warn;
            } else if ((pr.z_mask & lane_mask) != 0ULL) {
                std::snprintf(val_txt, sizeof(val_txt), info.is_bus ? "0xZZ" : "Z");
                val_fg = t.text_tertiary;
            } else if (info.is_bus) {
                std::snprintf(val_txt, sizeof(val_txt), "0x%02X", static_cast<unsigned>(pr.bits & 0xFFu));
                val_fg = t.text_primary;
            } else {
                const bool one = (pr.bits & 1ULL) != 0ULL;
                std::snprintf(val_txt, sizeof(val_txt), "%c", one ? '1' : '0');
                val_fg = is_clk ? t.text_secondary : (one ? t.live : t.text_secondary);
            }
            if (has_pin_fault && pr.found) {
                val_fg = t.fault;
            }
            ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(14));
            const ImVec2 vsz = ImGui::CalcTextSize(val_txt);
            dl->AddText(ImVec2(ui_ctx_.snap(value_right - vsz.x), ui_ctx_.snap(y_mid - vsz.y * 0.5f)), ui::to_imu32(val_fg), val_txt);
            ImGui::PopFont();

            if (analytic_clk) {
                // ---- Demo clk: the analytic 100 MHz square wave, drawn only up to "now" ----
                const uint64_t a_ps = view_start_ps_;
                const uint64_t b_ps = std::min(view_end_ps_, scope_now_ps);
                if (b_ps < view_end_ps_) {
                    // Future of the acquisition: hatched, exactly like every other lane.
                    draw_unavailable_band(dl, ui_ctx_, t, ImVec2(x_of(std::max(b_ps, view_start_ps_)), y_hi),
                                          ImVec2(lx_start + l_wave_w, y_lo));
                }
                if (b_ps > a_ps) {
                    const float xa = x_of(a_ps);
                    const float xb = x_of(b_ps);
                    const uint64_t edges = demo_clock_edges_between(a_ps, b_ps);
                    if (edges > 2u * static_cast<uint64_t>(cols)) {
                        // Too dense to resolve: honest envelope (the clock toggles throughout).
                        dl->AddRectFilled(ImVec2(xa, y_hi), ImVec2(xb, y_lo), ui::to_imu32(lane_col, 0.22f));
                        dl->AddLine(ImVec2(xa, y_hi), ImVec2(xb, y_hi), wave_col, 1.0f);
                        dl->AddLine(ImVec2(xa, y_lo), ImVec2(xb, y_lo), wave_col, 1.0f);
                    } else {
                        constexpr uint64_t half = kStudioCyclePs / 2u;
                        uint64_t tcur = a_ps;
                        bool level = demo_clock_level(a_ps);
                        float xprev = xa;
                        while (tcur < b_ps) {
                            const uint64_t next_edge = (tcur / half + 1u) * half;
                            const uint64_t seg_end = std::min(next_edge, b_ps);
                            const float xe = x_of(seg_end);
                            const float yv = level ? y_hi : y_lo;
                            dl->AddLine(ImVec2(xprev, yv), ImVec2(xe, yv), wave_col, stroke);
                            if (seg_end == next_edge && seg_end < b_ps) {
                                dl->AddLine(ImVec2(xe, y_hi), ImVec2(xe, y_lo), wave_col, stroke);
                                level = !level;
                            }
                            xprev = xe;
                            tcur = seg_end;
                        }
                    }
                }
            } else if (info.is_bus) {
                // ---- Bus: signal-tinted elongated hexagons ----
                struct BusSeg {
                    uint64_t t0;
                    uint64_t t1;
                    uint8_t val;
                    uint8_t x_m;
                    uint8_t z_m;
                    bool has_left_edge;
                    bool has_right_edge;
                };
                std::vector<BusSeg> segs;
                uint8_t cur_v = 0u;
                uint8_t cur_x = 0u;
                uint8_t cur_z = 0u;
                bool have_init = false;
                uint64_t seg_start = view_start_ps_;
                bool left_edge = false;
                std::optional<uint64_t> first_in_view;

                for (const auto& ev : events) {
                    if (ev.net_id != info.net_id) continue;
                    const uint8_t ev_v = static_cast<uint8_t>(ev.value.bits & 0xFFu);
                    const uint8_t ev_x = static_cast<uint8_t>(ev.value.x & 0xFFu);
                    const uint8_t ev_z = static_cast<uint8_t>(ev.value.z & 0xFFu);
                    if (ev.time_ps <= view_start_ps_) {
                        cur_v = ev_v;
                        cur_x = ev_x;
                        cur_z = ev_z;
                        have_init = true;
                        continue;
                    }
                    if (ev.time_ps >= view_end_ps_) {
                        break;
                    }
                    if (ev.time_ps < seg_start) {
                        continue;
                    }
                    if (!have_init) {
                        first_in_view = ev.time_ps;
                    }
                    if (ev_v != cur_v || ev_x != cur_x || ev_z != cur_z || !have_init) {
                        if (have_init && ev.time_ps > seg_start) {
                            segs.push_back({seg_start, ev.time_ps, cur_v, cur_x, cur_z, left_edge, true});
                        }
                        cur_v = ev_v;
                        cur_x = ev_x;
                        cur_z = ev_z;
                        left_edge = have_init;
                        have_init = true;
                        seg_start = ev.time_ps;
                    }
                }
                // The last segment stops at "now" (like the clock), never at the far view edge.
                const uint64_t bus_end_ps = std::min(view_end_ps_, scope_now_ps);
                if (have_init && bus_end_ps > seg_start) {
                    segs.push_back({seg_start, bus_end_ps, cur_v, cur_x, cur_z, left_edge, false});
                }
                // No retained sample before the first event: unknown history, not an invented 0.
                if (!have_init) {
                    draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx_start, y_hi), ImVec2(lx_start + l_wave_w, y_lo));
                } else {
                    if (first_in_view.has_value()) {
                        draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx_start, y_hi), ImVec2(x_of(*first_in_view), y_lo));
                    }
                    if (bus_end_ps < view_end_ps_) {
                        draw_unavailable_band(dl, ui_ctx_, t, ImVec2(x_of(std::max(bus_end_ps, view_start_ps_)), y_hi),
                                              ImVec2(lx_start + l_wave_w, y_lo));
                    }
                }

                const float by_hi = y_hi;
                const float by_lo = y_lo;
                const float max_slope = ui_ctx_.px(6.0f);

                ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(14));
                for (const auto& sg : segs) {
                    const float sx0 = x_of(sg.t0);
                    const float sx1 = x_of(sg.t1);
                    const float sw = sx1 - sx0;
                    ColorRgba seg_col = lane_col;
                    if (sg.x_m != 0u) {
                        seg_col = t.warn;
                    } else if (sg.z_m != 0u) {
                        seg_col = t.text_tertiary;
                    }
                    const ImU32 edge_c = ui::to_imu32(seg_col, 0.85f);
                    if (sw < 1.0f) {
                        dl->AddLine(ImVec2(sx0, by_hi), ImVec2(sx0, by_lo), edge_c, 1.0f);
                        continue;
                    }
                    const float sl = sg.has_left_edge ? std::min(max_slope, sw * 0.35f) : 0.0f;
                    const float sr = sg.has_right_edge ? std::min(max_slope, sw * 0.35f) : 0.0f;
                    const ImVec2 hex[6]{
                        {sx0,      y_mid},
                        {sx0 + sl, by_hi},
                        {sx1 - sr, by_hi},
                        {sx1,      y_mid},
                        {sx1 - sr, by_lo},
                        {sx0 + sl, by_lo},
                    };
                    dl->AddConvexPolyFilled(hex, 6, ui::to_imu32(seg_col, t.is_dark ? 0.16f : 0.12f));
                    dl->AddPolyline(hex, 6, edge_c, ImDrawFlags_Closed, ui_ctx_.px(1.5f));

                    char full_hex[8];
                    char short_hex[6];
                    if (sg.x_m != 0u) {
                        std::snprintf(full_hex, sizeof(full_hex), "0xXX");
                        std::snprintf(short_hex, sizeof(short_hex), "XX");
                    } else if (sg.z_m != 0u) {
                        std::snprintf(full_hex, sizeof(full_hex), "0xZZ");
                        std::snprintf(short_hex, sizeof(short_hex), "ZZ");
                    } else {
                        std::snprintf(full_hex, sizeof(full_hex), "0x%02X", static_cast<unsigned>(sg.val));
                        std::snprintf(short_hex, sizeof(short_hex), "%02X", static_cast<unsigned>(sg.val));
                    }
                    const float inner_w = sw - sl - sr - ui_ctx_.px(8.0f);
                    const ImVec2 fsz = ImGui::CalcTextSize(full_hex);
                    const ImVec2 ssz = ImGui::CalcTextSize(short_hex);
                    const char* draw_lbl = nullptr;
                    ImVec2 dsz{};
                    if (inner_w >= fsz.x) {
                        draw_lbl = full_hex;
                        dsz = fsz;
                    } else if (inner_w >= ssz.x) {
                        draw_lbl = short_hex;
                        dsz = ssz;
                    }
                    if (draw_lbl != nullptr) {
                        dl->AddText(
                            ImVec2(ui_ctx_.snap(sx0 + sl + (sw - sl - sr - dsz.x) * 0.5f), ui_ctx_.snap(y_mid - dsz.y * 0.5f)),
                            ui::to_imu32(t.text_primary),
                            draw_lbl);
                    }
                }
                ImGui::PopFont();
            } else {
                // ---- 1-bit lane (pyramid summary; unknown history is hatched, never invented) ----
                auto base = vzlab::bench::build_channel_waveform(
                    events, info.net_id, 0u, view_start_ps_, view_end_ps_, cols, trig_ps);
                auto pyr = vzlab::bench::build_waveform_pyramid(base, 3);
                const std::size_t lvl = (span > 1'000'000ULL && pyr.size() > 2) ? 2 :
                                        ((span > 100'000ULL && pyr.size() > 1) ? 1 : 0);
                const auto& wave = pyr[lvl];
                const std::size_t n_cols = wave.columns.size();
                const float col_w = (n_cols > 0u) ? (l_wave_w / static_cast<float>(n_cols)) : l_wave_w;
                const ImU32 dense_fill = ui::to_imu32(lane_col, 0.22f);
                const ImU32 x_col = ui::to_imu32(t.warn, 0.72f);
                const ImU32 z_col = ui::to_imu32(t.text_tertiary);
                // Exact clip: the level is drawn only between the net's first retained sample and
                // "now". Pyramid columns are coarser than that, so a column straddling either
                // instant must not back-fill the past or extend into the future.
                const std::optional<uint64_t> first_ps = first_sample_ps(events, info.net_id);
                const double u_first = first_ps.has_value() ? view_fraction_at(*first_ps, view_start_ps_, view_end_ps_) : 1.0;
                const double u_now = std::max(u_first, view_fraction_at(scope_now_ps, view_start_ps_, view_end_ps_));
                const float wave_x0 = lx_start + static_cast<float>(u_first) * l_wave_w;
                const float wave_x1 = lx_start + static_cast<float>(u_now) * l_wave_w;
                const float lane_x1 = lx_start + l_wave_w;
                if (wave_x0 > lx_start) {
                    draw_unavailable_band(dl, ui_ctx_, t, ImVec2(lx_start, y_hi), ImVec2(wave_x0, y_lo));
                }
                if (wave_x1 < lane_x1) {
                    draw_unavailable_band(dl, ui_ctx_, t, ImVec2(wave_x1, y_hi), ImVec2(lane_x1, y_lo));
                }
                if (wave_x1 > wave_x0) {
                    dl->PushClipRect(ImVec2(wave_x0, y_row0), ImVec2(wave_x1, y_row1), true);
                    for (std::size_t k = 0; k < n_cols; ++k) {
                        const auto& c = wave.columns[k];
                        const float x0 = lx_start + static_cast<float>(k) * col_w;
                        const float x1 = lx_start + static_cast<float>(k + 1u) * col_w;
                        if (x1 <= wave_x0 || x0 >= wave_x1) {
                            continue;
                        }
                        if (c.transition_count > 1u) {
                            dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), dense_fill);
                            dl->AddLine(ImVec2(x0, y_hi), ImVec2(x1, y_hi), wave_col);
                            dl->AddLine(ImVec2(x0, y_lo), ImVec2(x1, y_lo), wave_col);
                        } else if (c.state_mask & 0x04u) {
                            dl->AddRectFilled(ImVec2(x0, y_hi), ImVec2(x1, y_lo), x_col);
                        } else if ((c.state_mask & 0x08u) || c.first_state == trace::BitState::z) {
                            dl->AddLine(ImVec2(x0, y_mid), ImVec2(x1, y_mid), z_col, stroke);
                        } else if (c.transition_count == 0u) {
                            const float yv = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                            dl->AddLine(ImVec2(x0, yv), ImVec2(x1, yv), wave_col, stroke);
                        } else {
                            const float y0 = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                            const float y1 = (c.last_state == trace::BitState::one) ? y_hi : y_lo;
                            const float xm = (x0 + x1) * 0.5f;
                            dl->AddLine(ImVec2(x0, y0), ImVec2(xm, y0), wave_col, stroke);
                            dl->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), wave_col, stroke);
                            dl->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), wave_col, stroke);
                        }
                    }
                    dl->PopClipRect();
                }
            }
        }

        // Trigger instant: one amber line across every lane (only while it is still retained).
        if (trig_ps.has_value() && !trigger_overwritten && *trig_ps >= view_start_ps_ && *trig_ps <= view_end_ps_) {
            const float tx = ui_ctx_.snap(x_of(*trig_ps));
            dl->AddLine(ImVec2(tx, l0.y), ImVec2(tx, l0.y + total_lanes_h), ui::to_imu32(t.warn, 0.90f), stroke);
        }

        // Cause-and-effect markers: every switch / button edge the student made, with the delay to
        // the first LED change that followed it ("en \xE2\x86\x91 \xC2\xB7 LD +3 cyc (30 ns)").
        if (!input_markers_.empty() && span > 0u) {
            const float lbl_h = ui_ctx_.px(17.0f);
            std::array<float, 2> row_end{-1e9f, -1e9f};
            ImGui::PushFont(f_sans, ui_ctx_.font_px(12));
            for (std::size_t mi = 0; mi < input_markers_.size(); ++mi) {
                const InputMarker& mk = input_markers_[mi];
                if (mk.time_ps < view_start_ps_ || mk.time_ps > view_start_ps_ + span) {
                    continue;
                }
                const double u = static_cast<double>(mk.time_ps - view_start_ps_) / static_cast<double>(span);
                const float mx = std::round(lx_start + static_cast<float>(u) * l_wave_w);
                dl->AddLine(ImVec2(mx, l0.y), ImVec2(mx, l0.y + total_lanes_h), ui::to_imu32(t.signal, 0.70f),
                            ui_ctx_.px(1.0f));
                const uint64_t limit = (mi + 1u < input_markers_.size()) ? input_markers_[mi + 1u].time_ps
                                                                          : std::numeric_limits<uint64_t>::max();
                std::string text = mk.label;
                if (const auto led_t = first_net_change_at_or_after(events, 18u, mk.time_ps, limit)) {
                    text += " \xC2\xB7 LD " + format_effect_delta(*led_t - mk.time_ps);
                }
                const ImVec2 tsz = ImGui::CalcTextSize(text.c_str());
                const float lw = tsz.x + ui_ctx_.px(10.0f);
                const float lx0 = std::min(mx + ui_ctx_.px(3.0f), lx_start + l_wave_w - lw - ui_ctx_.px(2.0f));
                int row = -1;
                for (int r_i = 0; r_i < 2; ++r_i) {
                    if (lx0 > row_end[static_cast<std::size_t>(r_i)] + ui_ctx_.px(4.0f)) {
                        row = r_i;
                        break;
                    }
                }
                if (row < 0 || lx0 < lx_start) {
                    continue; // line only: no room for another label here
                }
                row_end[static_cast<std::size_t>(row)] = lx0 + lw;
                const float ly0 = l0.y + ui_ctx_.px(3.0f) + static_cast<float>(row) * (lbl_h + ui_ctx_.px(2.0f));
                const ImVec2 a(lx0, ly0);
                const ImVec2 b(lx0 + lw, ly0 + lbl_h);
                dl->AddRectFilled(a, b, ui::to_imu32(t.raised, 0.94f), ui_ctx_.px(4.0f));
                dl->AddText(ImVec2(ui_ctx_.snap(a.x + ui_ctx_.px(5.0f)), ui_ctx_.snap(a.y + (lbl_h - tsz.y) * 0.5f)),
                            ui::to_imu32(t.text_primary), text.c_str());
            }
            ImGui::PopFont();
        }

        // Hover crosshair + time readout on the ruler (filled raised tag, no stroke).
        if (crosshair_active) {
            ui::crisp_vline(dl, ui_ctx_, crosshair_x, l0.y, l0.y + total_lanes_h, ui::to_imu32(t.text_primary, 0.45f));
            ImGui::PushFont(f_mono, ui_ctx_.font_mono_px(12));
            const std::string probe_txt = format_time_ps(probe_ps);
            const ImVec2 psz = ImGui::CalcTextSize(probe_txt.c_str());
            const float pill_w = psz.x + ui_ctx_.px(12.0f);
            const float pill_h = ruler_h - ui_ctx_.px(6.0f);
            const float px0 = std::clamp(
                crosshair_x - pill_w * 0.5f,
                x_start + ui_ctx_.px(2.0f),
                std::max(x_start + ui_ctx_.px(2.0f), x_start + wave_w - pill_w - ui_ctx_.px(2.0f)));
            const float py0 = p0.y + ui_ctx_.px(3.0f);
            win_dl->AddRectFilled(ImVec2(px0, py0), ImVec2(px0 + pill_w, py0 + pill_h), ui::to_imu32(t.raised),
                                  ui_ctx_.px(4.0f));
            win_dl->AddText(
                ImVec2(ui_ctx_.snap(px0 + (pill_w - psz.x) * 0.5f), ui_ctx_.snap(py0 + (pill_h - psz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                probe_txt.c_str());
            ImGui::PopFont();
        }

        // Nothing recorded yet: say so on the lanes themselves, with the one thing to do next.
        if (live_empty && !offline) {
            std::string head = "Nothing recorded yet";
            std::string next = one_shot_needs_trigger ? "Choose what to trigger on, or switch One-shot to Continuous."
                                                      : "Press Capture to start recording.";
            if (is_armed) {
                head = "Waiting for the trigger";
                next = std::string("Recording starts when ") +
                       (show_bit_sel ? bit_names[static_cast<std::size_t>(sel_bit)]
                                     : std::string(kCanonicalNetItems[std::clamp(
                                           selected_net_, 0, static_cast<int>(std::size(kCanonicalNetItems)) - 1)])) +
                       (cur_kind == TriggerKind::rising_edge    ? " switches on."
                        : cur_kind == TriggerKind::falling_edge ? " switches off."
                                                           : " meets the condition above.");
            } else if (is_freerun) {
                head = "Recording";
                next = "Signals appear here as soon as one of them changes.";
            }
            ImGui::PushFont(f_semi, ui_ctx_.font_px(15));
            const ImVec2 hsz = ImGui::CalcTextSize(head.c_str());
            ImGui::PopFont();
            ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
            const ImVec2 nsz = ImGui::CalcTextSize(next.c_str());
            ImGui::PopFont();
            const ImVec2 pad_px(ui_ctx_.px(20.0f), ui_ctx_.px(14.0f));
            const float gap = ui_ctx_.px(4.0f);
            const float bw = std::max(hsz.x, nsz.x) + pad_px.x * 2.0f;
            const float bh = hsz.y + gap + nsz.y + pad_px.y * 2.0f;
            if (bw <= l_wave_w && bh <= total_lanes_h) {
                const float mid = lx_start + l_wave_w * 0.5f;
                const ImVec2 a = ui_ctx_.snap(ImVec2(mid - bw * 0.5f, l0.y + (total_lanes_h - bh) * 0.5f));
                dl->AddRectFilled(a, ImVec2(a.x + bw, a.y + bh), ui::to_imu32(t.raised), ui_ctx_.px(8.0f));
                ImGui::PushFont(f_semi, ui_ctx_.font_px(15));
                dl->AddText(ui_ctx_.snap(ImVec2(mid - hsz.x * 0.5f, a.y + pad_px.y)), ui::to_imu32(t.text_primary), head.c_str());
                ImGui::PopFont();
                ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
                dl->AddText(ui_ctx_.snap(ImVec2(mid - nsz.x * 0.5f, a.y + pad_px.y + hsz.y + gap)),
                            ui::to_imu32(t.text_secondary), next.c_str());
                ImGui::PopFont();
            }
        }

        // Dead canvas below the lanes (> 60 pt): one calm centred cue instead of a card.
        {
            const ImVec2 win_pos = ImGui::GetWindowPos();
            const ImVec2 win_sz = ImGui::GetWindowSize();
            const float dead_y0 = std::max(l0.y + total_lanes_h, win_pos.y);
            const float dead_y1 = win_pos.y + win_sz.y;
            if (dead_y1 - dead_y0 > ui_ctx_.px(60.0f)) {
                const char* cue = "Right-click any pin on the board to probe it";
                ImGui::PushFont(f_sans, ui_ctx_.font_px(13));
                const ImVec2 csz = ImGui::CalcTextSize(cue);
                const float cy = dead_y0 + (dead_y1 - dead_y0 - csz.y) * 0.5f;
                const float cx_mid = lx_start + l_wave_w * 0.5f;
                if (csz.x <= l_wave_w - ui_ctx_.px(16.0f)) {
                    dl->AddText(ImVec2(ui_ctx_.snap(cx_mid - csz.x * 0.5f), ui_ctx_.snap(cy)), ui::to_imu32(t.text_tertiary), cue);
                }
                ImGui::PopFont();
            }
        }

        ImGui::SetCursorScreenPos(l0);
        ImGui::Dummy(ImVec2(canvas_w - 2.0f, total_lanes_h));
        if (scroll_to_probed_net_.has_value()) {
            if (!target_scroll_row_y.has_value()) {
                scroll_to_probed_net_.reset();
            } else {
                const float row_top = target_scroll_row_y->first;
                const float row_bottom = target_scroll_row_y->second;
                const float view_h = ImGui::GetWindowHeight();
                const float scroll_y = ImGui::GetScrollY();
                const float scroll_max_y = ImGui::GetScrollMaxY();
                const float needed_max_y = std::max(0.0f, total_lanes_h - view_h);

                if (row_bottom <= view_h) {
                    if (scroll_y > row_top) {
                        ImGui::SetScrollY(row_top);
                    }
                    scroll_to_probed_net_.reset();
                } else {
                    const float target_scroll = std::max(0.0f, row_bottom - view_h);
                    if (scroll_max_y + 0.5f < std::min(target_scroll, needed_max_y)) {
                        ImGui::SetScrollY(scroll_max_y);
                        external_dirty_ = true;
                    } else {
                        if (row_top < scroll_y) {
                            ImGui::SetScrollY(std::clamp(row_top, 0.0f, scroll_max_y));
                        } else if (row_bottom > scroll_y + view_h) {
                            ImGui::SetScrollY(std::clamp(target_scroll, 0.0f, scroll_max_y));
                        }
                        scroll_to_probed_net_.reset();
                    }
                }
            }
        }
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(1);
    if (unprobe_requested.has_value()) {
        toggle_probe_net(*unprobe_requested);
    }

    if (drawer_cramped) {
        ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + canvas_h));
        ImGui::Dummy(ImVec2(canvas_w, 0.0f));
        if (!wheel_handled && std::abs(io.MouseWheel) > 1e-4f &&
            ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
            ImGui::GetScrollMaxY() > 0.0f) {
            const float scroll_step = ui_ctx_.px(36.0f);
            const float next_scroll = std::clamp(
                ImGui::GetScrollY() - io.MouseWheel * scroll_step,
                0.0f,
                ImGui::GetScrollMaxY());
            ImGui::SetScrollY(next_scroll);
            external_dirty_ = true;
        }
    }

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

} // namespace vzlab::bench3d_app

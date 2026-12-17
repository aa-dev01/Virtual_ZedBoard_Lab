#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/analyzer_lanes.hpp"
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

void Bench3dApp::draw_bottom_drawer(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (ImDrawList* bg_dl = ImGui::GetBackgroundDrawList()) {
        ui::draw_soft_shadow(
            bg_dl,
            ImVec2(r.x, r.y),
            ImVec2(r.x + r.w, r.y + r.h),
            0.0f,
            t.shadow_color,
            ui_ctx_.px(12.0f),
            -ui_ctx_.px(2.0f));
    }

    const float pad = ui_ctx_.px(12.0f);
    const float tb_h = ui_ctx_.px(36.0f);
    const float ctrl_h = ui_ctx_.px(30.0f);
    const float row_step = ui_ctx_.px(36.0f);
    const float tb_mid_offset = tb_h * 0.5f;
    const float ruler_h = ui_ctx_.px(24.0f);
    const float min_wave_h = ruler_h + ui_ctx_.px(96.0f);

    const bool is_live = live();
    const bool is_armed = opts_.demo_mode
        ? demo_armed_
        : (is_live && (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered));
    const bool is_freerun = opts_.demo_mode
        ? demo_freerun_
        : (is_live && analyzer_status_.state == AnalyzerState::freerun);

    // Plain-language status (protocol states unchanged underneath).
    const char* st_badge = opts_.demo_mode ? (demo_armed_ ? "Waiting" : "Capture") : "Offline";
    ColorRgba st_dot = t.text_muted;
    if (opts_.demo_mode) {
        st_dot = demo_armed_ ? t.accent_primary : t.accent_live;
    } else if (!has_snapshot_) {
        st_badge = "Offline";
        st_dot = t.accent_danger;
    } else {
        switch (analyzer_status_.state) {
        case AnalyzerState::disarmed:  st_badge = "Idle"; st_dot = t.text_muted; break;
        case AnalyzerState::freerun:   st_badge = "Capturing"; st_dot = t.accent_live; break;
        case AnalyzerState::armed:     st_badge = "Waiting"; st_dot = t.accent_primary; break;
        case AnalyzerState::triggered: st_badge = "Triggered"; st_dot = t.accent_primary; break;
        case AnalyzerState::captured:  st_badge = "Captured"; st_dot = t.accent_live; break;
        }
    }

    static constexpr std::array<const char*, 2> kCapModeLabels{"One-shot", "Continuous"};
    static constexpr std::array<const char*, 2> kCapModeTips{
        "Capture once, when the trigger condition happens",
        "Keep capturing the waveform continuously",
    };
    const char* arm_lbl = is_armed ? "Waiting \xC2\xB7 Cancel" : "Wait for trigger";
    const char* arm_tip = is_armed ? "Stop waiting for the trigger (A)" : "Capture when the trigger condition happens (A)";

    // Measure trigger-group and view-group controls accurately so narrow drawers never clip
    ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
    const float chip_w = ui_ctx_.px(18.0f + 6.4f + 6.0f) + ImGui::CalcTextSize(st_badge).x;
    ImGui::PopFont();

    ImGui::PushFont(f_semi, ui_ctx_.font_px(13));
    const float mode_w = ui_ctx_.px(6.0f) +
                         (ImGui::CalcTextSize(kCapModeLabels[0]).x + ui_ctx_.px(24.0f)) +
                         (ImGui::CalcTextSize(kCapModeLabels[1]).x + ui_ctx_.px(24.0f));
    const float arm_w = ui_ctx_.px(24.0f) + ImGui::CalcTextSize(arm_lbl).x;
    ImGui::PopFont();

    const char* freeze_lbl = analyzer_paused_ ? "Holding" : "Hold view";
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    const ImVec2 on_sz = ImGui::CalcTextSize("on");
    const float freeze_w = ui_ctx_.px(24.0f + 14.0f + 6.0f) + ImGui::CalcTextSize(freeze_lbl).x;
    const float fit_w = ui_ctx_.px(24.0f) + ImGui::CalcTextSize("Fit").x;
    const float clear_w = ui_ctx_.px(24.0f + 14.0f + 6.0f) + ImGui::CalcTextSize("Clear").x;
    ImGui::PopFont();

    const float combo_gap = ui_ctx_.px(7.0f);
    const float on_block_w = combo_gap + on_sz.x + combo_gap;
    const float l_gap = ui_ctx_.px(8.0f);
    const float r_gap = ui_ctx_.px(6.0f);
    const float zoom_btn_w = ui_ctx_.px(32.0f);

    // "= Value" editor (shown only for the value_eq trigger): 1-bit flip pill or hex stepper.
    // Visibility, width and content are decided ONCE from the trigger state at the top of the
    // frame and used for both measuring and drawing, so a kind change made by the combo below
    // can never overlap the right-aligned controls: the editor appears on the next frame.
    const bool show_value_editor = selected_kind_ == static_cast<int>(TriggerKind::value_eq);
    const unsigned value_bits = canonical_net_width(selected_net_);
    const uint64_t value_bus_mask = (1ULL << value_bits) - 1ULL;
    char value_text[40]{};
    float value_text_extra_w = 0.0f;
    if (show_value_editor && value_bits > 1u) {
        const uint64_t m = workspace_cfg_.trigger.mask;
        const unsigned long long exp_v =
            static_cast<unsigned long long>(workspace_cfg_.trigger.expected & value_bus_mask);
        if (m != 0ULL && (m & ~value_bus_mask) == 0ULL && m != value_bus_mask) {
            // Partial equality (restored workspace): show the mask that is actually compared.
            std::snprintf(value_text, sizeof(value_text), "0x%02llX & 0x%02llX", exp_v,
                          static_cast<unsigned long long>(m));
        } else {
            std::snprintf(value_text, sizeof(value_text), "0x%02llX", exp_v);
        }
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(13));
        value_text_extra_w =
            std::max(0.0f, ImGui::CalcTextSize(value_text).x - ImGui::CalcTextSize("0x00").x);
        ImGui::PopFont();
    }
    const float value_editor_w = !show_value_editor
        ? 0.0f
        : (value_bits == 1u ? ui_ctx_.px(64.0f) : ui_ctx_.px(150.0f) + value_text_extra_w);

    struct ToolbarLayoutMetrics {
        float sig_combo_w{0.0f};
        float edge_combo_w{0.0f};
        float trig_pair_w{0.0f};
        float zoom_mid_w{0.0f};
        float zoom_grp_w{0.0f};
        float right_single_w{0.0f};
        bool single_row{false};
        int row_count{1};
    };
    auto measure_toolbar_layout = [&](float avail_w) -> ToolbarLayoutMetrics {
        ToolbarLayoutMetrics m{};
        const bool compact_combos = (avail_w < ui_ctx_.px(980.0f));
        m.sig_combo_w = ui_ctx_.px(compact_combos ? 132.0f : 180.0f);
        m.edge_combo_w = ui_ctx_.px(compact_combos ? 100.0f : 130.0f);
        if (m.sig_combo_w + on_block_w + m.edge_combo_w > avail_w) {
            const float budget = std::max(ui_ctx_.px(128.0f), avail_w - on_block_w);
            const float min_combo = ui_ctx_.px(64.0f);
            m.sig_combo_w = std::max(min_combo, std::min(std::floor(budget * 0.56f), budget - min_combo));
            m.edge_combo_w = budget - m.sig_combo_w;
        }
        m.trig_pair_w = m.sig_combo_w + on_block_w + m.edge_combo_w;
        m.zoom_mid_w = ui_ctx_.px(compact_combos ? 46.0f : 52.0f);
        m.zoom_grp_w = zoom_btn_w * 2.0f + m.zoom_mid_w;

        const float value_slot_w = value_editor_w > 0.0f ? (l_gap + value_editor_w) : 0.0f;
        const float left_single_w = chip_w + l_gap + mode_w + l_gap + arm_w + l_gap + m.trig_pair_w + value_slot_w;
        m.right_single_w = freeze_w + r_gap + m.zoom_grp_w + r_gap + fit_w + r_gap + clear_w;
        m.single_row = (left_single_w + ui_ctx_.px(10.0f) + m.right_single_w <= avail_w + 0.5f);
        if (m.single_row) {
            m.row_count = 1;
            return m;
        }

        float sim_x = 0.0f;
        int rows = 1;
        auto sim_next = [&](float item_w, float item_gap) {
            if (sim_x > 0.5f && (sim_x + item_w) > (avail_w + 0.5f)) {
                sim_x = 0.0f;
                ++rows;
            }
            sim_x += item_w + item_gap;
        };
        sim_next(chip_w, l_gap);
        sim_next(mode_w, l_gap);
        sim_next(arm_w, l_gap);
        sim_next(m.trig_pair_w, l_gap);
        if (value_editor_w > 0.0f) {
            sim_next(value_editor_w, l_gap);
        }
        if (sim_x > 0.5f && (sim_x + m.right_single_w) > (avail_w + 0.5f)) {
            sim_x = 0.0f;
            ++rows;
        }
        sim_next(freeze_w, r_gap);
        sim_next(m.zoom_grp_w, r_gap);
        sim_next(fit_w, r_gap);
        sim_next(clear_w, 0.0f);
        m.row_count = rows;
        return m;
    };

    const float inner_h = r.h - 2.0f * pad;
    const float no_sb_tb_w = std::max(ui_ctx_.px(160.0f), r.w - 2.0f * pad);
    const ToolbarLayoutMetrics est_tb = measure_toolbar_layout(no_sb_tb_w);
    const float est_toolbar_h = ui_ctx_.px(44.0f) + static_cast<float>(est_tb.row_count - 1) * row_step;
    const bool drawer_cramped = (inner_h - est_toolbar_h) < min_wave_h;

    ImGuiWindowFlags drawer_flags =
        ImGuiWindowFlags_NoDecoration |
        ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollWithMouse;
    if (!drawer_cramped) {
        drawer_flags |= ImGuiWindowFlags_NoScrollbar;
    }

    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.98f));
    ImGui::Begin("##BottomAnalyzer", nullptr, drawer_flags);
    if (!drawer_cramped && ImGui::GetScrollY() != 0.0f) {
        ImGui::SetScrollY(0.0f);
    }

    ImDrawList* win_dl = ImGui::GetWindowDrawList();
    // Crisp structural top & right hairlines flush to viewport and right sidebar
    ui::crisp_hline(win_dl, ui_ctx_, r.x, r.x + r.w, r.y, ui::to_imu32(t.border));
    if (layout_.right_open) {
        ui::crisp_vline(win_dl, ui_ctx_, r.x + r.w - ui_ctx_.stroke(1.0f), r.y, r.y + r.h, ui::to_imu32(t.border));
    }

    const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;

    constexpr uint64_t kMaxViewSpanPs = 100'000'000'000'000ULL;
    constexpr uint64_t kMaxU64 = std::numeric_limits<uint64_t>::max();
    auto apply_view_range = [&](uint64_t start_ps, uint64_t new_span) {
        const uint64_t clamped_span = std::clamp<uint64_t>(new_span, 1000ULL, kMaxViewSpanPs);
        view_start_ps_ = std::min(start_ps, kMaxU64 - clamped_span);
        view_end_ps_ = view_start_ps_ + clamped_span;
    };

    auto fit_waveform = [&]() {
        if (!events.empty()) {
            uint64_t mn = events.front().time_ps;
            uint64_t mx = events.back().time_ps;
            for (const auto& ev : events) {
                mn = std::min(mn, ev.time_ps);
                mx = std::max(mx, ev.time_ps);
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

    // ---- 44 px Logic Analyzer Toolbar (Left: Trigger Group | Right: View Group, responsive flow-wrap) ----
    const ImVec2 tb_org = ImGui::GetCursorScreenPos();
    const float tb_w = std::max(ui_ctx_.px(160.0f), ImGui::GetContentRegionAvail().x);
    const float ctrl_y0 = std::round(tb_org.y + tb_mid_offset - ctrl_h * 0.5f);
    const ToolbarLayoutMetrics tb_m = measure_toolbar_layout(tb_w);
    const float sig_combo_w = tb_m.sig_combo_w;
    const float edge_combo_w = tb_m.edge_combo_w;
    const float trig_pair_w = tb_m.trig_pair_w;
    const float zoom_mid_w = tb_m.zoom_mid_w;
    const float zoom_grp_w = tb_m.zoom_grp_w;
    const float right_single_w = tb_m.right_single_w;
    const bool single_row = tb_m.single_row;

    float fx = tb_org.x;
    float fy = ctrl_y0;
    int row_count = 1;
    auto flow_next = [&](float item_w, float item_gap) -> ImVec2 {
        if (!single_row && fx > tb_org.x + 0.5f && (fx + item_w) > (tb_org.x + tb_w + 0.5f)) {
            fx = tb_org.x;
            fy += row_step;
            ++row_count;
        }
        const ImVec2 pos(fx, fy);
        fx += item_w + item_gap;
        return pos;
    };

    // 1. Status chip
    {
        const ImVec2 pos = flow_next(chip_w, l_gap);
        ImGui::SetCursorScreenPos(ImVec2(pos.x, std::round(pos.y + (ctrl_h - ui_ctx_.px(22.0f)) * 0.5f)));
        ui::status_chip(ui_ctx_, st_badge, st_dot);
    }

    // 2. Single | Free-run segmented toggle
    {
        const ImVec2 pos = flow_next(mode_w, l_gap);
        ImGui::SetCursorScreenPos(pos);
        if (const int mclk = ui::segmented_pills(
                ui_ctx_, "##AnMode", kCapModeLabels.data(), 2, is_freerun ? 1 : 0,
                30.0f, false, false, kCapModeTips.data(), true, !opts_.demo_mode && !is_live,
                "Capture mode needs Demo or a live worker");
            mclk >= 0) {
            if (opts_.demo_mode) {
                demo_freerun_ = (mclk == 1);
                if (demo_freerun_) {
                    demo_armed_ = false;
                }
                external_dirty_ = true;
            } else if (is_live) {
                const bool ok = (mclk == 1)
                    ? controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, analyzer_channel_mask_))
                    : controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
                if (ok) {
                    pending_arm_req_id_.reset();
                    pending_arm_retrying_ = false;
                    pending_arm_deferred_ = false;
                    pending_configure_only_ = false;
                    trigger_reconfig_rearm_ = false;
                    trigger_reconfig_dirty_ = false;
                } else {
                    status_message_ = "Command queue full: analyzer mode change dropped; retry";
                    status_is_error_ = true;
                    show_toast(status_message_, true);
                }
            }
        }
    }

    // 3. Arm / Armed · Disarm primary button
    {
        const ImVec2 pos = flow_next(arm_w, l_gap);
        ImGui::SetCursorScreenPos(pos);
        if (ui::pill_button(
                ui_ctx_,
                "##AnArm",
                arm_lbl,
                is_armed,
                std::nullopt,
                !is_armed,
                !opts_.demo_mode && !is_live,
                arm_tip,
                30.0f)) {
            trigger_arm_or_disarm();
        }
    }

    // 4. Signal combo + "on" + Edge combo (cohesive condition group, reflows cleanly when narrow)
    {
        const ImVec2 pos = flow_next(trig_pair_w, l_gap);
        float cx = pos.x;
        ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
        bool trigger_cfg_changed = false;
        // Only an actual net/kind change (not re-picking the same entry, nor the mere presence
        // of value_eq) re-seeds a full-bus mask.
        const int prev_net = selected_net_;
        (void)ui::studio_combo(
            ui_ctx_, "##TrigNet", selected_net_, kCanonicalNetItems, static_cast<int>(std::size(kCanonicalNetItems)),
            sig_combo_w, "Trigger source signal net");
        const bool net_edited = selected_net_ != prev_net;
        trigger_cfg_changed |= net_edited;
        cx += sig_combo_w + combo_gap;

        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        win_dl->AddText(
            ImVec2(std::round(cx), std::round(pos.y + (ctrl_h - on_sz.y) * 0.5f)),
            ui::to_imu32(t.text_secondary),
            "on");
        ImGui::PopFont();
        cx += on_sz.x + combo_gap;

        // Plain-language trigger conditions; indices stay 1:1 with ipc::TriggerKind.
        static constexpr const char* kKindItems[] = {
            "Off",
            "\xE2\x86\x91 Rising",
            "\xE2\x86\x93 Falling",
            "\xE2\x86\x95 Any edge",
            "= Value",
            "Has X (unknown)",
            "Has Z (floating)",
        };
        static_assert(std::size(kKindItems) == 7u, "trigger kinds must match ipc::TriggerKind");
        ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
        const int prev_kind = selected_kind_;
        (void)ui::studio_combo(
            ui_ctx_, "##TrigKind", selected_kind_, kKindItems, static_cast<int>(std::size(kKindItems)),
            edge_combo_w, "Trigger edge or bus condition");
        const bool kind_edited = selected_kind_ != prev_kind;
        trigger_cfg_changed |= kind_edited;

        // "= Value" needs a value: a 0/1 toggle for a 1-bit net, a hex stepper for a bus.
        if (selected_kind_ == static_cast<int>(TriggerKind::value_eq)) {
            const unsigned bits = canonical_net_width(selected_net_);
            const uint64_t bus_mask = (1ULL << bits) - 1ULL;
            bool val_changed = false;
            // A restored partial mask (e.g. 0x80/0x80 on switches[7:0]) survives until the user edits
            // the net, the kind or the value; only an unusable mask is seeded with the full bus.
            const uint64_t cur_mask = workspace_cfg_.trigger.mask;
            const bool mask_unusable = cur_mask == 0ULL || (cur_mask & ~bus_mask) != 0ULL;
            if (net_edited || kind_edited || mask_unusable) {
                if (cur_mask != bus_mask) {
                    workspace_cfg_.trigger.mask = bus_mask;
                    workspace_cfg_.trigger.expected &= bus_mask;
                    val_changed = true;
                }
            }
            // Drawn only with the state the toolbar was measured for (see show_value_editor);
            // after a net/kind edit the editor appears on the next frame.
            if (show_value_editor && !net_edited && !kind_edited) {
                const float val_w = value_editor_w;
                const ImVec2 vpos = flow_next(val_w, l_gap);
                ImGui::SetCursorScreenPos(vpos);
                if (bits == 1u) {
                    const bool one = (workspace_cfg_.trigger.expected & 1ULL) != 0ULL;
                    if (ui::pill_button(ui_ctx_, "##TrigVal", one ? "= 1" : "= 0", one, std::nullopt, false, false,
                                        "Trigger when the net equals this value (click to flip)", 30.0f)) {
                        workspace_cfg_.trigger.mask = bus_mask;
                        workspace_cfg_.trigger.expected = one ? 0ULL : 1ULL;
                        val_changed = true;
                    }
                } else {
                    const uint64_t cur = workspace_cfg_.trigger.expected & bus_mask;
                    if (ui::pill_button(ui_ctx_, "##TrigValDn", "\xE2\x88\x92", false, std::nullopt, false, false,
                                        "Expected value \xE2\x88\x92 1", 30.0f)) {
                        workspace_cfg_.trigger.mask = bus_mask;
                        workspace_cfg_.trigger.expected = (cur - 1ULL) & bus_mask;
                        val_changed = true;
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                    ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(13));
                    const ImVec2 vsz = ImGui::CalcTextSize(value_text);
                    const ImVec2 tp = ImGui::GetCursorScreenPos();
                    win_dl->AddText(ImVec2(std::round(tp.x + ui_ctx_.px(4.0f)), std::round(tp.y + (ctrl_h - vsz.y) * 0.5f)),
                                    ui::to_imu32(t.text_primary), value_text);
                    ImGui::PopFont();
                    ImGui::SetCursorScreenPos(ImVec2(tp.x + vsz.x + ui_ctx_.px(14.0f), tp.y));
                    if (ui::pill_button(ui_ctx_, "##TrigValUp", "+", false, std::nullopt, false, false,
                                        "Expected value + 1", 30.0f)) {
                        workspace_cfg_.trigger.mask = bus_mask;
                        workspace_cfg_.trigger.expected = (cur + 1ULL) & bus_mask;
                        val_changed = true;
                    }
                }
            }
            trigger_cfg_changed |= val_changed;
        }
        // Leaving "= Value": drop a bus mask/expected pair so edge triggers watch the net itself.
        if (trigger_cfg_changed && selected_kind_ != static_cast<int>(TriggerKind::value_eq) &&
            workspace_cfg_.trigger.mask > 1ULL) {
            workspace_cfg_.trigger.mask = 1ULL;
            workspace_cfg_.trigger.expected = 1ULL;
        }
        // A trigger edit while armed must reach the live worker now, not at the next manual re-arm.
        if (trigger_cfg_changed && !opts_.demo_mode && is_live && (is_armed || trigger_reconfig_rearm_)) {
            reconfigure_armed_trigger();
        }
    }

    // ---- Right View Group: Pause | - 100% + | Fit | Clear ----
    uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
    const uint64_t mid = view_start_ps_ + span / 2ULL;
    const double base_span = static_cast<double>(std::max<uint64_t>(base_span_ps_, 1000ULL));
    const double raw_zoom = (base_span / static_cast<double>(span)) * 100.0;
    const int zoom_pct = static_cast<int>(std::clamp(std::llround(std::clamp(raw_zoom, 1.0, 99999.0)), 1LL, 99999LL));
    char zoom_buf[16];
    std::snprintf(zoom_buf, sizeof(zoom_buf), "%d%%", zoom_pct);

    if (single_row) {
        fx = tb_org.x + tb_w - right_single_w;
    } else if (fx > tb_org.x + 0.5f && (fx + right_single_w) > (tb_org.x + tb_w + 0.5f)) {
        fx = tb_org.x;
        fy += row_step;
        ++row_count;
    }

    {
        const ImVec2 pos = flow_next(freeze_w, r_gap);
        ImGui::SetCursorScreenPos(pos);
        if (ui::pill_button(
                ui_ctx_,
                "##AnPauseCap",
                freeze_lbl,
                analyzer_paused_,
                ui::IconId::Pause,
                false,
                false,
                analyzer_paused_ ? "Resume the live waveform (Shift+Space)" : "Hold the current waveform view still (Shift+Space)",
                30.0f)) {
            set_analyzer_paused(!analyzer_paused_);
        }
    }

    // Unified Zoom Segmented Group: −  100%  +
    {
        const ImVec2 zp0 = flow_next(zoom_grp_w, r_gap);
        const ImVec2 zp1(zp0.x + zoom_grp_w, zp0.y + ctrl_h);
        const float zr = ui_ctx_.px(7.0f);
        // Raised button group: same grammar as pill_button (surface3 + control boundary + bevel).
        ui::crisp_frame(win_dl, ui_ctx_, zp0, zp1, ui::to_imu32(t.surface3), ui::to_imu32(t.border_control), zr);
        ui::top_bevel(win_dl, ui_ctx_, zp0, zp1, ui::raised_bevel_col(t), zr);
        const float zbs = ui_ctx_.stroke(1.0f);
        const ImVec2 zi0(ui_ctx_.snap(zp0.x) + zbs, ui_ctx_.snap(zp0.y) + zbs);
        const ImVec2 zi1(ui_ctx_.snap(zp1.x) - zbs, ui_ctx_.snap(zp1.y) - zbs);

        // Minus button (min width 32 px)
        ImGui::SetCursorScreenPos(zp0);
        const bool zout_clk = ImGui::InvisibleButton("##AnZoomOut", ImVec2(zoom_btn_w, ctrl_h), ImGuiButtonFlags_EnableNav);
        const bool zout_hov = ImGui::IsItemHovered();
        const bool zout_focus = ui::show_keyboard_focus_ring();
        if (zout_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            win_dl->AddRectFilled(
                zi0, ImVec2(ui_ctx_.snap(zp0.x + zoom_btn_w), zi1.y),
                ui::to_imu32(t.surface_hover), std::max(0.0f, zr - zbs), ImDrawFlags_RoundCornersLeft);
            ui::studio_tooltip(ui_ctx_, "Zoom out the time axis");
        }
        if (zout_focus) {
            ui::draw_focus_ring(ui_ctx_, win_dl, zp0, ImVec2(zp0.x + zoom_btn_w, zp1.y), zr);
        }
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(13));
        const char* minus_glyph = "\xE2\x88\x92";
        const ImVec2 msz = ImGui::CalcTextSize(minus_glyph);
        win_dl->AddText(
            ImVec2(std::round(zp0.x + (zoom_btn_w - msz.x) * 0.5f), std::round(zp0.y + (ctrl_h - msz.y) * 0.5f)),
            ui::to_imu32(t.text_primary),
            minus_glyph);
        ImGui::PopFont();
        if (zout_clk) {
            const uint64_t next_span = (span >= kMaxViewSpanPs / 2ULL) ? kMaxViewSpanPs : (span * 2ULL);
            const uint64_t next_start = (mid > next_span / 2ULL) ? (mid - next_span / 2ULL) : 0ULL;
            apply_view_range(next_start, next_span);
        }

        // Dividers + Live Zoom % readout
        ui::crisp_vline(win_dl, ui_ctx_, zp0.x + zoom_btn_w, zp0.y + ui_ctx_.px(5.0f), zp1.y - ui_ctx_.px(5.0f), ui::to_imu32(t.border_control, 0.55f));
        ui::crisp_vline(win_dl, ui_ctx_, zp1.x - zoom_btn_w, zp0.y + ui_ctx_.px(5.0f), zp1.y - ui_ctx_.px(5.0f), ui::to_imu32(t.border_control, 0.55f));

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const ImVec2 pct_sz = ImGui::CalcTextSize(zoom_buf);
        win_dl->AddText(
            ImVec2(std::round(zp0.x + zoom_btn_w + (zoom_mid_w - pct_sz.x) * 0.5f), std::round(zp0.y + (ctrl_h - pct_sz.y) * 0.5f)),
            ui::to_imu32(t.text_secondary),
            zoom_buf);
        ImGui::PopFont();

        // Plus button (min width 32 px)
        const ImVec2 pp0(zp1.x - zoom_btn_w, zp0.y);
        ImGui::SetCursorScreenPos(pp0);
        const bool zin_clk = ImGui::InvisibleButton("##AnZoomIn", ImVec2(zoom_btn_w, ctrl_h), ImGuiButtonFlags_EnableNav);
        const bool zin_hov = ImGui::IsItemHovered();
        const bool zin_focus = ui::show_keyboard_focus_ring();
        if (zin_hov) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            win_dl->AddRectFilled(
                ImVec2(ui_ctx_.snap(pp0.x) + zbs, zi0.y), zi1,
                ui::to_imu32(t.surface_hover), std::max(0.0f, zr - zbs), ImDrawFlags_RoundCornersRight);
            ui::studio_tooltip(ui_ctx_, "Zoom in the time axis");
        }
        if (zin_focus) {
            ui::draw_focus_ring(ui_ctx_, win_dl, pp0, zp1, zr);
        }
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(13));
        const ImVec2 psz = ImGui::CalcTextSize("+");
        win_dl->AddText(
            ImVec2(std::round(pp0.x + (zoom_btn_w - psz.x) * 0.5f), std::round(pp0.y + (ctrl_h - psz.y) * 0.5f)),
            ui::to_imu32(t.text_primary),
            "+");
        ImGui::PopFont();
        if (zin_clk) {
            const uint64_t next_span = std::max<uint64_t>(1000ULL, span / 2ULL);
            const uint64_t next_start = (mid > next_span / 2ULL) ? (mid - next_span / 2ULL) : 0ULL;
            apply_view_range(next_start, next_span);
        }
    }

    {
        const ImVec2 pos = flow_next(fit_w, r_gap);
        ImGui::SetCursorScreenPos(pos);
        if (ui::pill_button(ui_ctx_, "##AnFit", "Fit", false, std::nullopt, false, false, "Fit waveform to window (F)", 30.0f)) {
            fit_waveform();
        }
    }

    {
        const ImVec2 pos = flow_next(clear_w, 0.0f);
        ImGui::SetCursorScreenPos(pos);
        if (ui::pill_button(
                ui_ctx_,
                "##AnClear",
                "Clear",
                false,
                ui::IconId::Clear,
                false,
                !opts_.demo_mode && !is_live,
                "Clear captured events",
                30.0f,
                0.0f,
                false,
                true)) {
            if (opts_.demo_mode) {
                frozen_trigger_ps_.reset();
                demo_events_.clear();
                demo_spi_last_levels_.reset();
                demo_spi_last_raw_.reset();
                demo_armed_ = false;
                clear_input_markers();
                external_dirty_ = true;
            } else if (is_live) {
                if (controls_.command(pack_analyzer_control(AnalyzerSubop::clear))) {
                    clear_input_markers();
                    frozen_trigger_ps_.reset();
                    pending_arm_req_id_.reset();
                    pending_arm_retrying_ = false;
                    pending_arm_deferred_ = false;
                    pending_configure_only_ = false;
                    trigger_reconfig_rearm_ = false;
                    trigger_reconfig_dirty_ = false;
                } else {
                    status_message_ = "Command queue full: analyzer clear dropped; retry";
                    status_is_error_ = true;
                    show_toast(status_message_, true);
                }
            }
        }
    }

    // Advance cursor below the toolbar rows (44 px single row, +36 px per wrapped row)
    const float toolbar_h = ui_ctx_.px(44.0f) + static_cast<float>(row_count - 1) * row_step;
    ImGui::SetCursorScreenPos(ImVec2(tb_org.x, tb_org.y + toolbar_h));

    // ---- Waveform Canvas (Sticky 24 px Time Ruler + Base 8 Lanes + Dynamic Probed Pmod Tracks) ----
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
        case kLaneNetSwitches: return "switches";
        case kLaneNetLeds: return "leds";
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
        channels.push_back({nid, lane_name(nid), nid == kLaneNetSwitches || nid == kLaneNetLeds, false});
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
    const float label_w = ui_ctx_.px(150.0f);
    const float wave_w = std::max(ui_ctx_.px(64.0f), canvas_w - label_w);
    const float lanes_viewport_h = std::max(ui_ctx_.px(48.0f), canvas_h - ruler_h);

    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float x_start = p0.x + label_w;
    const float y_lanes = p0.y + ruler_h;
    const ImGuiIO& io = ImGui::GetIO();

    const ColorRgba well_bg = t.is_dark ? t.surface0 : t.surface2;
    const ColorRgba ruler_bg = t.is_dark ? t.surface2 : t.surface3;
    win_dl->AddRectFilled(p0, ImVec2(p0.x + canvas_w, p0.y + canvas_h), ui::to_imu32(well_bg), ui_ctx_.px(7.0f));
    win_dl->AddRectFilled(
        p0,
        ImVec2(p0.x + canvas_w, y_lanes),
        ui::to_imu32(ruler_bg),
        ui_ctx_.px(7.0f),
        ImDrawFlags_RoundCornersTop);
    ui::crisp_frame(
        win_dl, ui_ctx_, p0, ImVec2(p0.x + canvas_w, p0.y + canvas_h),
        IM_COL32(0, 0, 0, 0), ui::to_imu32(t.border), ui_ctx_.px(7.0f));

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

    // Sticky 24 px Time Ruler
    const ImU32 grid_col = ui::to_imu32(t.wave_grid);
    const ImU32 tick_col = ui::to_imu32(t.text_muted, 0.75f);
    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
    {
        const std::string win_lbl = "Window " + format_time_ps(span);
        const ImVec2 win_sz = ImGui::CalcTextSize(win_lbl.c_str());
        win_dl->AddText(
            ImVec2(std::round(p0.x + ui_ctx_.px(10.0f)), std::round(p0.y + (ruler_h - win_sz.y) * 0.5f)),
            ui::to_imu32(t.text_secondary),
            win_lbl.c_str());
    }
    for (const auto& [tick_x, tk] : ticks) {
        win_dl->AddLine(ImVec2(std::round(tick_x), y_lanes - ui_ctx_.px(5.0f)), ImVec2(std::round(tick_x), y_lanes), tick_col, 1.0f);
        const std::string t_lbl = format_time_ps(tk);
        const ImVec2 ts = ImGui::CalcTextSize(t_lbl.c_str());
        if (tick_x + ts.x + ui_ctx_.px(5.0f) <= p0.x + canvas_w - ui_ctx_.px(4.0f)) {
            win_dl->AddText(
                ImVec2(std::round(tick_x + ui_ctx_.px(3.0f)), std::round(p0.y + (ruler_h - ts.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                t_lbl.c_str());
        }
    }
    ImGui::PopFont();
    ui::crisp_vline(win_dl, ui_ctx_, x_start, p0.y, y_lanes, ui::to_imu32(t.border));
    ui::crisp_hline(win_dl, ui_ctx_, p0.x, p0.x + canvas_w, y_lanes, ui::to_imu32(t.border));

    // Compute total lanes height (exact 23 px for 1-bit, 26 px for 8-bit buses)
    float total_lanes_h = 0.0f;
    std::vector<float> lane_ys(channels.size(), 0.0f);
    std::vector<float> lane_hs(channels.size(), 0.0f);
    for (std::size_t ch = 0; ch < channels.size(); ++ch) {
        lane_ys[ch] = total_lanes_h;
        lane_hs[ch] = ui_ctx_.px(channels[ch].is_bus ? 26.0f : 23.0f);
        total_lanes_h += lane_hs[ch];
    }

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
        if (live_empty) {
            ImGui::SetNextItemAllowOverlap(); // empty-state buttons sit on top of the track
        }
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
        const uint64_t probe_ps = view_start_ps_ + static_cast<uint64_t>(crosshair_u * static_cast<double>(span));

        // Alternating wave_stripe lane backgrounds + bidirectional cross-highlight wash (HighlightBus
        // signal cyan, shared with the Hardware Deck rings and the AR pin labels).
        const ColorRgba hl_col = t.accent_signal;
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const float ly0 = l0.y + lane_ys[ch];
            const float ly1 = ly0 + lane_hs[ch];
            if ((ch & 1u) == 1u) {
                dl->AddRectFilled(ImVec2(l0.x, ly0), ImVec2(l0.x + canvas_w - 2.0f, ly1), ui::to_imu32(t.wave_stripe));
            }
            const bool board_match = matches_board_highlight(channels[ch].net_id);
            const bool self_hover = hovered_analyzer_net_.has_value() && (*hovered_analyzer_net_ == channels[ch].net_id);
            if (board_match || self_hover) {
                dl->AddRectFilled(
                    ImVec2(l0.x, ly0),
                    ImVec2(l0.x + canvas_w - 2.0f, ly1),
                    ui::to_imu32(hl_col, board_match ? (t.is_dark ? 0.14f : 0.12f) : (t.is_dark ? 0.08f : 0.07f)));
                dl->AddRectFilled(
                    ImVec2(l0.x, ly0),
                    ImVec2(l0.x + ui_ctx_.px(3.0f), ly1),
                    ui::to_imu32(hl_col, board_match ? 0.96f : 0.72f));
            }
        }

        // Vertical dashed gridlines across all lanes
        for (const auto& [tick_x, tk] : ticks) {
            (void)tk;
            const float dash_len = ui_ctx_.px(3.5f);
            const float dash_gap = ui_ctx_.px(3.5f);
            for (float dy = l0.y + ui_ctx_.px(2.0f); dy < l0.y + total_lanes_h - ui_ctx_.px(2.0f); dy += dash_len + dash_gap) {
                dl->AddLine(ImVec2(std::round(tick_x), dy), ImVec2(std::round(tick_x), std::min(dy + dash_len, l0.y + total_lanes_h)), grid_col, 1.0f);
            }
        }

        // Gutter divider line
        ui::crisp_vline(dl, ui_ctx_, lx_start, l0.y, l0.y + total_lanes_h, ui::to_imu32(t.border));

        const uint32_t cols = static_cast<uint32_t>(std::clamp(l_wave_w, 16.0f, 1024.0f));
        const std::optional<uint64_t> trig_ps = analyzer_paused_
            ? frozen_trigger_ps_
            : (analyzer_status_.trigger_hit
                ? std::make_optional(analyzer_status_.trigger_time_ps)
                : std::nullopt);

        const ImU32 wave_col = ui::to_imu32(t.wave_accent);
        const ImU32 bus_fill = ui::to_imu32(t.wave_accent, t.is_dark ? 0.14f : 0.10f);
        const ImU32 busy_fill = ui::to_imu32(t.accent_primary, 0.24f);
        const ImU32 busy_edge = ui::to_imu32(t.accent_primary);
        const ImU32 x_col = ui::to_imu32(t.accent_primary, 0.72f);
        const ImU32 z_col = t.is_dark ? IM_COL32(90, 165, 245, 255) : IM_COL32(37, 99, 235, 255);
        const ImU32 trig_col = ui::to_imu32(t.accent_danger, 0.88f);

        struct ProbeResult {
            uint64_t bits{0ULL};
            uint64_t x_mask{0ULL};
            uint64_t z_mask{0ULL};
            bool found{false};
        };
        auto probe_channel = [&](uint32_t net_id, uint64_t at_ps) -> ProbeResult {
            ProbeResult res{};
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

        std::optional<std::pair<float, float>> target_scroll_row_y;
        const bool pmod_valid_now = has_valid_pmod_visual();
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            const auto& info = channels[ch];
            const float rh = lane_hs[ch];
            const float y_row0 = l0.y + lane_ys[ch];
            const float y_row1 = y_row0 + rh;
            const float y_mid = (y_row0 + y_row1) * 0.5f;
            const float y_hi = y_row0 + ui_ctx_.px(4.0f);
            const float y_lo = y_row1 - ui_ctx_.px(4.0f);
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

            // Channel Name (Mono 13, cyan probe dot for probed Pmod tracks)
            float lbl_x = l0.x + ui_ctx_.px(10.0f);
            if (info.is_pmod_probe) {
                const ColorRgba probe_dot_col = has_pin_fault
                    ? ColorRgba::from_hex_string("#EF4444")
                    : ColorRgba::from_hex_string("#38BDF8");
                dl->AddCircleFilled(
                    ImVec2(std::round(l0.x + ui_ctx_.px(10.5f)), std::round(y_mid)),
                    ui_ctx_.px(3.0f),
                    ui::to_imu32(probe_dot_col),
                    12);
                lbl_x = l0.x + ui_ctx_.px(18.0f);
            }
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
            const ImVec2 lbl_sz = ImGui::CalcTextSize(info.name.c_str());
            dl->AddText(
                ImVec2(std::round(lbl_x), std::round(y_mid - lbl_sz.y * 0.5f)),
                ui::to_imu32(info.is_pmod_probe ? t.text_primary : t.text_secondary),
                info.name.c_str());
            ImGui::PopFont();

            if (has_pin_fault) {
                ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(10));
                const ImVec2 flt_sz = ImGui::CalcTextSize("FLT");
                const float flt_w = flt_sz.x + ui_ctx_.px(6.0f);
                const float flt_h = ui_ctx_.px(14.0f);
                const ImVec2 fp0(std::round(lbl_x + lbl_sz.x + ui_ctx_.px(5.0f)), std::round(y_mid - flt_h * 0.5f));
                const ColorRgba crim = ColorRgba::from_hex_string("#EF4444");
                dl->AddRectFilled(fp0, ImVec2(fp0.x + flt_w, fp0.y + flt_h), ui::to_imu32(crim, 0.24f), ui_ctx_.px(3.0f));
                dl->AddText(
                    ImVec2(std::round(fp0.x + ui_ctx_.px(3.0f)), std::round(fp0.y + (flt_h - flt_sz.y) * 0.5f)),
                    ui::to_imu32(t.is_dark ? ColorRgba::from_hex_string("#FCA5A5") : ColorRgba::from_hex_string("#B91C1C")),
                    "FLT");
                ImGui::PopFont();
            }

            // Inline '×' unprobe button for Pmod probe tracks (keyboard navigable)
            float chip_right_anchor = lx_start - ui_ctx_.px(8.0f);
            if (info.is_pmod_probe) {
                const float btn_sz = ui_ctx_.px(17.0f);
                const ImVec2 bx0(std::round(lx_start - btn_sz - ui_ctx_.px(5.0f)), std::round(y_mid - btn_sz * 0.5f));
                const ImVec2 bx1(bx0.x + btn_sz, bx0.y + btn_sz);
                ImGui::SetCursorScreenPos(bx0);
                ImGui::PushID(static_cast<int>(1000u + info.net_id));
                const bool rm_clk = ImGui::InvisibleButton("##UnprobePin", ImVec2(btn_sz, btn_sz), ImGuiButtonFlags_EnableNav);
                const bool rm_hov = ImGui::IsItemHovered();
                const bool rm_focus = ui::show_keyboard_focus_ring();
                ImGui::PopID();
                if (rm_hov) {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    dl->AddRectFilled(bx0, bx1, ui::to_imu32(t.surface_hover), ui_ctx_.px(3.5f));
                    ui::studio_tooltip(ui_ctx_, "Remove pin probe");
                }
                if (rm_focus) {
                    ui::draw_focus_ring(ui_ctx_, dl, bx0, bx1, ui_ctx_.px(3.5f));
                }
                ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
                const char* x_glyph = "\xC3\x97";
                const ImVec2 xsz = ImGui::CalcTextSize(x_glyph);
                dl->AddText(
                    ImVec2(std::round(bx0.x + (btn_sz - xsz.x) * 0.5f), std::round(bx0.y + (btn_sz - xsz.y) * 0.5f)),
                    ui::to_imu32(rm_hov ? t.text_primary : t.text_muted),
                    x_glyph);
                ImGui::PopFont();
                if (rm_clk) {
                    unprobe_requested = info.net_id;
                }
                chip_right_anchor = bx0.x - ui_ctx_.px(4.0f);
            }

            // Right-aligned Value Chip (Mono 12, 42 px for 8-bit hex buses, 22 px for 1-bit)
            const ProbeResult pr = probe_channel(info.net_id, probe_ps);
            char chip_txt[12]{};
            ColorRgba chip_bg = t.surface3;
            ColorRgba chip_fg = t.text_secondary;
            if (!pr.found) {
                std::snprintf(chip_txt, sizeof(chip_txt), "\xE2\x80\x94");
                chip_fg = t.text_muted;
            } else if (info.is_bus) {
                if (pr.x_mask & 0xFFu) {
                    std::snprintf(chip_txt, sizeof(chip_txt), "0xXX");
                    chip_bg = t.amber_tint;
                    chip_fg = t.amber_tint_text;
                } else if (pr.z_mask & 0xFFu) {
                    std::snprintf(chip_txt, sizeof(chip_txt), "0xZZ");
                    chip_bg = t.is_dark ? ColorRgba::from_rgba(90, 165, 245, 0.24f) : ColorRgba::from_rgba(37, 99, 235, 0.16f);
                    chip_fg = t.is_dark ? ColorRgba::from_rgba(120, 188, 255, 1.0f) : ColorRgba::from_rgba(37, 99, 235, 1.0f);
                } else {
                    const unsigned byte_val = static_cast<unsigned>(pr.bits & 0xFFu);
                    std::snprintf(chip_txt, sizeof(chip_txt), "0x%02X", byte_val);
                    if (byte_val != 0u) {
                        chip_bg = t.wave_accent.with_alpha(t.is_dark ? 0.20f : 0.14f);
                        chip_fg = t.wave_accent;
                    }
                }
            } else {
                char bit_ch = '0';
                if (pr.x_mask & 1ULL) {
                    bit_ch = 'X';
                    chip_bg = t.amber_tint;
                    chip_fg = t.amber_tint_text;
                } else if (pr.z_mask & 1ULL) {
                    bit_ch = 'Z';
                    chip_bg = t.is_dark ? ColorRgba::from_rgba(90, 165, 245, 0.24f) : ColorRgba::from_rgba(37, 99, 235, 0.16f);
                    chip_fg = t.is_dark ? ColorRgba::from_rgba(120, 188, 255, 1.0f) : ColorRgba::from_rgba(37, 99, 235, 1.0f);
                } else if (pr.bits & 1ULL) {
                    bit_ch = '1';
                    chip_bg = t.wave_accent.with_alpha(t.is_dark ? 0.20f : 0.14f);
                    chip_fg = t.wave_accent;
                }
                if (has_pin_fault) {
                    const ColorRgba crim = ColorRgba::from_hex_string("#EF4444");
                    chip_bg = crim.with_alpha(t.is_dark ? 0.28f : 0.18f);
                    chip_fg = t.is_dark ? ColorRgba::from_hex_string("#FCA5A5") : ColorRgba::from_hex_string("#B91C1C");
                }
                chip_txt[0] = bit_ch;
                chip_txt[1] = '\0';
            }

            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            const ImVec2 csz = ImGui::CalcTextSize(chip_txt);
            const float chip_w_px = info.is_bus ? std::max(ui_ctx_.px(42.0f), csz.x + ui_ctx_.px(10.0f)) : ui_ctx_.px(22.0f);
            const float chip_h_px = ui_ctx_.px(18.0f);
            const ImVec2 cp0(std::round(chip_right_anchor - chip_w_px), std::round(y_mid - chip_h_px * 0.5f));
            const ImVec2 cp1(cp0.x + chip_w_px, cp0.y + chip_h_px);
            dl->AddRectFilled(cp0, cp1, ui::to_imu32(chip_bg), ui_ctx_.px(4.0f));
            dl->AddText(
                ImVec2(std::round(cp0.x + (chip_w_px - csz.x) * 0.5f), std::round(cp0.y + (chip_h_px - csz.y) * 0.5f)),
                ui::to_imu32(chip_fg),
                chip_txt);
            ImGui::PopFont();

            // Horizontal lane hairline
            if (ch + 1u < channels.size()) {
                dl->AddLine(ImVec2(lx_start, y_row1), ImVec2(l0.x + canvas_w - 2.0f, y_row1), grid_col, 1.0f);
            }

            if (info.is_bus) {
                // Authentic 8-bit hex bus elongated-hexagon polygon waveform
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
                    if (ev_v != cur_v || ev_x != cur_x || ev_z != cur_z || !have_init) {
                        if (have_init && ev.time_ps > seg_start) {
                            segs.push_back({seg_start, ev.time_ps, cur_v, cur_x, cur_z, left_edge, true});
                        }
                        cur_v = ev_v;
                        cur_x = ev_x;
                        cur_z = ev_z;
                        have_init = true;
                        seg_start = ev.time_ps;
                        left_edge = true;
                    }
                }
                if (have_init && view_end_ps_ > seg_start) {
                    segs.push_back({seg_start, view_end_ps_, cur_v, cur_x, cur_z, left_edge, false});
                }

                const float by_hi = y_row0 + ui_ctx_.px(3.5f);
                const float by_lo = y_row1 - ui_ctx_.px(3.5f);
                const float max_slope = ui_ctx_.px(5.0f);

                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                for (const auto& s : segs) {
                    const float u0 = static_cast<float>(static_cast<double>(s.t0 - view_start_ps_) / static_cast<double>(span));
                    const float u1 = static_cast<float>(static_cast<double>(s.t1 - view_start_ps_) / static_cast<double>(span));
                    const float sx0 = lx_start + u0 * l_wave_w;
                    const float sx1 = lx_start + u1 * l_wave_w;
                    const float sw = sx1 - sx0;
                    if (sw < 1.0f) {
                        dl->AddLine(ImVec2(sx0, by_hi), ImVec2(sx0, by_lo), wave_col, 1.5f);
                        continue;
                    }
                    const float sl = s.has_left_edge ? std::min(max_slope, sw * 0.35f) : 0.0f;
                    const float sr = s.has_right_edge ? std::min(max_slope, sw * 0.35f) : 0.0f;

                    ImU32 edge_c = wave_col;
                    ImU32 fill_c = bus_fill;
                    if (s.x_m != 0u) {
                        edge_c = busy_edge;
                        fill_c = busy_fill;
                    } else if (s.z_m != 0u) {
                        edge_c = z_col;
                        fill_c = t.is_dark ? IM_COL32(90, 165, 245, 36) : IM_COL32(37, 99, 235, 28);
                    }

                    const ImVec2 hex[6]{
                        {sx0,      y_mid},
                        {sx0 + sl, by_hi},
                        {sx1 - sr, by_hi},
                        {sx1,      y_mid},
                        {sx1 - sr, by_lo},
                        {sx0 + sl, by_lo},
                    };
                    dl->AddConvexPolyFilled(hex, 6, fill_c);
                    dl->AddPolyline(hex, 6, edge_c, ImDrawFlags_Closed, ui_ctx_.px(1.5f));

                    char full_hex[8];
                    char short_hex[6];
                    if (s.x_m != 0u) {
                        std::snprintf(full_hex, sizeof(full_hex), "0xXX");
                        std::snprintf(short_hex, sizeof(short_hex), "XX");
                    } else if (s.z_m != 0u) {
                        std::snprintf(full_hex, sizeof(full_hex), "0xZZ");
                        std::snprintf(short_hex, sizeof(short_hex), "ZZ");
                    } else {
                        std::snprintf(full_hex, sizeof(full_hex), "0x%02X", static_cast<unsigned>(s.val));
                        std::snprintf(short_hex, sizeof(short_hex), "%02X", static_cast<unsigned>(s.val));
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
                            ImVec2(std::round(sx0 + sl + (sw - sl - sr - dsz.x) * 0.5f), std::round(y_mid - dsz.y * 0.5f)),
                            ui::to_imu32(t.text_primary),
                            draw_lbl);
                    }
                }
                ImGui::PopFont();
            } else {
                // 1-bit digital signal lane
                std::optional<uint64_t> first_ev_ps;
                if (info.is_pmod_probe) {
                    for (const auto& ev : events) {
                        if (ev.net_id == info.net_id) {
                            first_ev_ps = ev.time_ps;
                            break;
                        }
                    }
                }
                if (!info.is_pmod_probe || first_ev_ps.has_value()) {
                    auto base = vzlab::bench::build_channel_waveform(
                        events, info.net_id, 0u, view_start_ps_, view_end_ps_, cols, trig_ps);
                    auto pyr = vzlab::bench::build_waveform_pyramid(base, 3);
                    const std::size_t lvl = (span > 1'000'000ULL && pyr.size() > 2) ? 2 :
                                            ((span > 100'000ULL && pyr.size() > 1) ? 1 : 0);
                    const auto& wave = pyr[lvl];
                    const std::size_t n_cols = wave.columns.size();
                    const float col_w = (n_cols > 0u) ? (l_wave_w / static_cast<float>(n_cols)) : l_wave_w;
                    const ImU32 lane_wave_col = has_pin_fault
                        ? ui::to_imu32(ColorRgba::from_hex_string("#EF4444"))
                        : wave_col;
                    const bool clip_before_first =
                        info.is_pmod_probe && first_ev_ps.has_value() && (*first_ev_ps > view_start_ps_);
                    const float first_x = clip_before_first
                        ? (lx_start + std::clamp(
                              static_cast<float>(static_cast<double>(*first_ev_ps - view_start_ps_) / static_cast<double>(span)),
                              0.0f, 1.0f) * l_wave_w)
                        : lx_start;

                    for (std::size_t k = 0; k < n_cols; ++k) {
                        const auto& c = wave.columns[k];
                        const float x0 = lx_start + static_cast<float>(k) * col_w;
                        const float x1 = lx_start + static_cast<float>(k + 1u) * col_w;
                        if (c.contains_trigger) {
                            dl->AddLine(ImVec2(x0, l0.y), ImVec2(x0, l0.y + total_lanes_h), trig_col, ui_ctx_.px(1.5f));
                        }
                        if (clip_before_first && x1 <= first_x) {
                            continue;
                        }
                        const float dx0 = clip_before_first ? std::max(x0, first_x) : x0;
                        if (c.transition_count > 1u) {
                            dl->AddRectFilled(ImVec2(dx0, y_hi), ImVec2(x1, y_lo), busy_fill);
                            dl->AddLine(ImVec2(dx0, y_hi), ImVec2(x1, y_hi), busy_edge);
                            dl->AddLine(ImVec2(dx0, y_lo), ImVec2(x1, y_lo), busy_edge);
                        } else if (c.state_mask & 0x04u) {
                            dl->AddRectFilled(ImVec2(dx0, y_hi), ImVec2(x1, y_lo), x_col);
                        } else if ((c.state_mask & 0x08u) || c.first_state == trace::BitState::z) {
                            dl->AddLine(ImVec2(dx0, y_mid), ImVec2(x1, y_mid), z_col, ui_ctx_.px(1.5f));
                        } else if (c.transition_count == 0u) {
                            const float yv = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                            dl->AddLine(ImVec2(dx0, yv), ImVec2(x1, yv), lane_wave_col, ui_ctx_.px(1.5f));
                        } else {
                            const float y0 = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                            const float y1 = (c.last_state == trace::BitState::one) ? y_hi : y_lo;
                            const float xm = (dx0 + x1) * 0.5f;
                            dl->AddLine(ImVec2(dx0, y0), ImVec2(xm, y0), lane_wave_col, ui_ctx_.px(1.5f));
                            dl->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), lane_wave_col, ui_ctx_.px(1.5f));
                            dl->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), lane_wave_col, ui_ctx_.px(1.5f));
                        }
                    }
                }
            }
        }

        // Cause-and-effect markers: every switch / button edge the student made, with the delay to
        // the first LED change that followed it ("en \xE2\x86\x91 \xC2\xB7 LD +3 cyc (30 ns)").
        if (!input_markers_.empty() && span > 0u) {
            const float lbl_h = ui_ctx_.px(17.0f);
            std::array<float, 2> row_end{-1e9f, -1e9f};
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(11));
            for (std::size_t mi = 0; mi < input_markers_.size(); ++mi) {
                const InputMarker& mk = input_markers_[mi];
                if (mk.time_ps < view_start_ps_ || mk.time_ps > view_start_ps_ + span) {
                    continue;
                }
                const double u = static_cast<double>(mk.time_ps - view_start_ps_) / static_cast<double>(span);
                const float mx = std::round(lx_start + static_cast<float>(u) * l_wave_w);
                dl->AddLine(ImVec2(mx, l0.y), ImVec2(mx, l0.y + total_lanes_h), ui::to_imu32(t.accent_signal, 0.85f),
                            ui_ctx_.px(1.25f));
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
                ui::crisp_frame(dl, ui_ctx_, a, b, ui::to_imu32(t.hud_glass, 0.94f), ui::to_imu32(t.accent_signal, 0.9f),
                                ui_ctx_.px(4.0f));
                dl->AddText(ImVec2(ui_ctx_.snap(a.x + ui_ctx_.px(5.0f)), ui_ctx_.snap(a.y + (lbl_h - tsz.y) * 0.5f)),
                            ui::to_imu32(t.text_primary), text.c_str());
            }
            ImGui::PopFont();
        }

        // Interactive Vertical Hover Crosshair + Floating Ruler Timestamp Pill
        if (crosshair_active) {
            dl->AddLine(
                ImVec2(std::round(crosshair_x), l0.y),
                ImVec2(std::round(crosshair_x), l0.y + total_lanes_h),
                ui::to_imu32(t.accent_primary, 0.90f),
                ui_ctx_.px(1.25f));
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            const std::string probe_txt = format_time_ps(probe_ps);
            const ImVec2 psz = ImGui::CalcTextSize(probe_txt.c_str());
            const float pill_w = psz.x + ui_ctx_.px(12.0f);
            const float pill_h = ruler_h - ui_ctx_.px(4.0f);
            const float px0 = std::clamp(
                crosshair_x - pill_w * 0.5f,
                x_start + ui_ctx_.px(2.0f),
                std::max(x_start + ui_ctx_.px(2.0f), x_start + wave_w - pill_w - ui_ctx_.px(2.0f)));
            const float py0 = p0.y + ui_ctx_.px(2.0f);
            win_dl->AddRectFilled(
                ImVec2(px0, py0),
                ImVec2(px0 + pill_w, py0 + pill_h),
                ui::to_imu32(t.accent_primary),
                ui_ctx_.px(4.5f));
            win_dl->AddText(
                ImVec2(std::round(px0 + (pill_w - psz.x) * 0.5f), std::round(py0 + (pill_h - psz.y) * 0.5f)),
                ui::to_imu32(t.text_on_accent),
                probe_txt.c_str());
            ImGui::PopFont();
        }

        if (live_empty) {
            // ---- Inviting live empty state, centred over the visible waveform area ----
            const ImVec2 win_pos = ImGui::GetWindowPos();
            const ImVec2 win_sz = ImGui::GetWindowSize();
            const float area_x0 = lx_start + ui_ctx_.px(8.0f);
            const float area_x1 = l0.x + canvas_w - 2.0f - ui_ctx_.px(8.0f);
            float area_y0 = win_pos.y + ui_ctx_.px(6.0f);
            const float area_y1 = win_pos.y + win_sz.y - ui_ctx_.px(6.0f);
            const float lanes_bottom = l0.y + total_lanes_h + ui_ctx_.px(10.0f);
            const char* headline = "No signals captured yet";
            const char* body = "Press Space to run, or click any pin on the 3D board to probe it.";
            const bool slow_run = slow_running_ && slow_clock_.active() && !opts_.deterministic;
            const bool sim_running = is_live && (snapshot_.state == State::running || (slow_run && slow_motion_available()));
            const char* run_lbl = sim_running ? "Capture" : "Run";
            const char* wait_lbl = is_armed ? "Waiting for trigger\xE2\x80\xA6" : "Wait for trigger";
            const float btn_h = 30.0f;
            const float run_w = ui::action_pill_width(ui_ctx_, ui::IconId::Play, run_lbl, nullptr, 0.0f);
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            const float wait_w = ImGui::CalcTextSize(wait_lbl).x + ui_ctx_.px(24.0f);
            const ImVec2 body_sz = ImGui::CalcTextSize(body);
            ImGui::PopFont();
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            const ImVec2 head_sz = ImGui::CalcTextSize(headline);
            ImGui::PopFont();
            const float pad_x = ui_ctx_.px(18.0f);
            const float pad_y = ui_ctx_.px(12.0f);
            const float avail_w = std::max(0.0f, area_x1 - area_x0);
            const float panel_w = std::min(avail_w, std::max(body_sz.x, std::max(head_sz.x, run_w + wait_w + ui_ctx_.px(8.0f))) + pad_x * 2.0f);
            const float body_wrap = std::max(ui_ctx_.px(80.0f), panel_w - pad_x * 2.0f);
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 body_wrapped = ImGui::CalcTextSize(body, nullptr, false, body_wrap);
            ImGui::PopFont();
            const float panel_h = pad_y * 2.0f + head_sz.y + ui_ctx_.px(4.0f) + body_wrapped.y + ui_ctx_.px(10.0f) + ui_ctx_.px(btn_h);
            // Prefer the free space under the (empty) lanes so the panel never hides a lane name.
            if (area_y1 - lanes_bottom >= panel_h) {
                area_y0 = std::max(area_y0, lanes_bottom);
            }
            if (panel_w >= ui_ctx_.px(200.0f) && (area_y1 - area_y0) >= panel_h) {
                const ImVec2 pp0(
                    std::round(area_x0 + (avail_w - panel_w) * 0.5f),
                    std::round(area_y0 + ((area_y1 - area_y0) - panel_h) * 0.5f));
                const ImVec2 pp1(pp0.x + panel_w, pp0.y + panel_h);
                ui::draw_soft_shadow(dl, pp0, pp1, ui_ctx_.px(10.0f), t.shadow_color, ui_ctx_.px(10.0f), ui_ctx_.px(2.0f));
                ui::crisp_frame(dl, ui_ctx_, pp0, pp1, ui::to_imu32(t.surface2), ui::to_imu32(t.border_control, 0.55f), ui_ctx_.px(10.0f));
                float cy = pp0.y + pad_y;
                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
                dl->AddText(ImVec2(ui_ctx_.snap(pp0.x + pad_x), ui_ctx_.snap(cy)), ui::to_imu32(t.text_primary), headline);
                ImGui::PopFont();
                cy += head_sz.y + ui_ctx_.px(4.0f);
                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
                dl->AddText(
                    ImGui::GetFont(), ImGui::GetFontSize(), ImVec2(ui_ctx_.snap(pp0.x + pad_x), ui_ctx_.snap(cy)),
                    ui::to_imu32(t.text_secondary), body, nullptr, body_wrap);
                ImGui::PopFont();
                cy += body_wrapped.y + ui_ctx_.px(10.0f);
                ImGui::SetCursorScreenPos(ImVec2(pp0.x + pad_x, cy));
                if (ui::action_pill(
                        ui_ctx_, "##EmptyRun", ui::IconId::Play, run_lbl, nullptr,
                        sim_running ? "Start capturing the running design" : "Run the simulation and start capturing (Space)",
                        btn_h, 0.0f, ui::ActionFill::Live, !is_live)) {
                    const bool capturing = analyzer_status_.state == AnalyzerState::freerun || is_armed;
                    if (!capturing) {
                        if (controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, analyzer_channel_mask_))) {
                            pending_arm_req_id_.reset();
                            pending_arm_retrying_ = false;
                            pending_arm_deferred_ = false;
                            pending_configure_only_ = false;
                            trigger_reconfig_rearm_ = false;
                            trigger_reconfig_dirty_ = false;
                        } else {
                            show_toast("Command queue full: capture start dropped; retry", true);
                        }
                    }
                    if (!sim_running) {
                        trigger_run_pause();
                    }
                }
                ImGui::SetCursorScreenPos(ImVec2(pp0.x + pad_x + run_w + ui_ctx_.px(8.0f), cy));
                if (ui::pill_button(
                        ui_ctx_, "##EmptyWait", wait_lbl, is_armed, std::nullopt, false, !is_live,
                        is_armed ? "Stop waiting for the trigger (A)" : "Capture when the trigger condition happens (A)",
                        btn_h)) {
                    trigger_arm_or_disarm();
                }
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

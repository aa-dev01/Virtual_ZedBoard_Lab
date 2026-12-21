#include "app.hpp"
#include "bench/3d/scope_truth.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

void Bench3dApp::draw_right_drawer(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    // Docked chrome: one flat tone and a single 1 px left hairline (no shadow, no frame).
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(12.0f)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.chrome, 1.0f));
    ImGui::Begin(
        "##RightInspector", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    ImDrawList* rdl = ImGui::GetWindowDrawList();
    ui::crisp_vline(rdl, ui_ctx_, r.x, r.y, r.y + r.h, ui::to_imu32(t.hairline));

    static constexpr std::array<const char*, 4> kTabLabels{"Board", "Pmod", "Protocols", "Faults"};
    static constexpr std::array<const char*, 4> kTabTips{
        "Board I/O, Push Buttons & Telemetry",
        "Pmod OLED Display & ADXL345 Tilt Sensor",
        "Live SPI, I2C & UART Protocol Decoders",
        "Pin Fault Injection & Workspace Presets",
    };
    {
        // Borderless nav tabs (active = 2 pt underline) over one hairline; padding shrinks to fit
        // the narrow 260 pt drawer.
        const float avail_w = ImGui::GetContentRegionAvail().x;
        float tab_pad = 12.0f;
        while (tab_pad > 4.0f && ui::nav_tabs_width(ui_ctx_, kTabLabels.data(), 4, tab_pad) > avail_w) {
            tab_pad -= 1.0f;
        }
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        const float tab_h = ui_ctx_.px(36.0f);
        ImGui::SetCursorScreenPos(ImVec2(tp.x - ui_ctx_.px(tab_pad), tp.y)); // label text aligns with the body
        const int clk = ui::nav_tabs(ui_ctx_, "##RightTabs", kTabLabels.data(), 4, active_right_tab_, tp.y - ui_ctx_.px(4.0f),
                                     tp.y + tab_h, ui_ctx_.px(2.0f), tab_pad, kTabTips.data());
        if (clk >= 0) {
            active_right_tab_ = clk;
        }
        ui::crisp_hline(rdl, ui_ctx_, r.x, r.x + r.w, tp.y + tab_h, ui::to_imu32(t.hairline));
        ImGui::SetCursorScreenPos(ImVec2(tp.x, tp.y + tab_h + ui_ctx_.px(8.0f)));
    }

    // One child per tab so every tab keeps its own scroll position and widget state.
    static constexpr std::array<const char*, 4> kTabChildIds{
        "##InspTabOverview", "##InspTabPmod", "##InspTabProtocols", "##InspTabFaults"};
    const int tab = std::clamp(active_right_tab_, 0, 3);
    if (ImGui::BeginChild(kTabChildIds[static_cast<std::size_t>(tab)], ImVec2(0.0f, 0.0f), ImGuiChildFlags_None,
                          ImGuiWindowFlags_NoBackground)) {
        if (tab == 0) {
            draw_tab_inspector();
        } else if (tab == 1) {
            draw_tab_pmod();
        } else if (tab == 2) {
            draw_tab_decoders();
        } else {
            draw_tab_faults_ws();
        }
    }
    ImGui::EndChild();

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::draw_inspector_board_io(const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    // ---- 2. BOARD I/O Card (Responsive 8x1 or 4x2 Grid: LD7..LD0 directly above SW7..SW0 + Pin Badges) ----
    ui::section_label(ui_ctx_, "Switches and LEDs");
    ui::begin_studio_card(ui_ctx_, "##CardBoardIo", 10.0f);
    static constexpr std::array<const char*, 8> kSwPins{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
    static constexpr std::array<const char*, 8> kLdPins{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};
    const bool led_fault = (sin.fault_mask_64 & (1ULL << 18u)) != 0u;
    const float grid_w = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f);
    const float col_min_w = ui_ctx_.px(31.0f);
    const bool two_rows = (grid_w < 8.0f * col_min_w);
    const int cols_per_row = two_rows ? 4 : 8;
    const float col_w = grid_w / static_cast<float>(cols_per_row);
    const ImVec2 io_org = ImGui::GetCursorScreenPos();
    const float row_h = ui_ctx_.px(116.0f);
    const float row_gap = ui_ctx_.px(10.0f);
    const float total_io_h = two_rows ? (row_h * 2.0f + row_gap) : row_h;

    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (two_rows) {
        const float div_y = std::round(io_org.y + row_h + row_gap * 0.5f);
        ui::crisp_hline(dl, ui_ctx_, io_org.x, io_org.x + grid_w, div_y, ui::to_imu32(t.hairline));
    }
    for (int idx = 0; idx < 8; ++idx) {
        const int b = 7 - idx; // Left-to-right 7..0 matching physical ZedBoard (row 1: 7..4, row 2: 3..0)
        const int row = idx / cols_per_row;
        const int col = idx % cols_per_row;
        const float cx = io_org.x + static_cast<float>(col) * col_w;
        const float y_led = io_org.y + static_cast<float>(row) * (row_h + row_gap);
        const float y_sw = y_led + ui_ctx_.px(42.0f);
        const float y_sw_lbl = y_sw + ui_ctx_.px(38.0f);
        const float y_pin = y_sw_lbl + ui_ctx_.px(17.0f);
        const bool is_x = sin.has_visual_state
            ? (((sin.led_x_mask >> b) & 1u) != 0u)
            : (((sin.leds_x >> b) & 1u) != 0u);
        const bool is_z = sin.has_visual_state
            ? (((sin.led_z_mask >> b) & 1u) != 0u)
            : (((sin.leds_z >> b) & 1u) != 0u);
        const bool is_fault = sin.has_visual_state
            ? (((sin.led_fault_mask >> b) & 1u) != 0u)
            : led_fault;
        const float pwm_duty = sin.has_visual_state
            ? std::clamp(sin.led_duty[static_cast<std::size_t>(b)], 0.0f, 1.0f)
            : -1.0f;
        const bool ld_on = sin.has_visual_state ? (pwm_duty > 0.01f) : (((sin.leds_val >> b) & 1u) != 0u);
        const bool sw_on = ((sin.switches_val >> b) & 1u) != 0u;

        char ld_lbl[8];
        char sw_lbl[8];
        char sw_id[20];
        char ld_state_buf[16];
        char tip[112];
        std::snprintf(ld_lbl, sizeof(ld_lbl), "LD%d", b);
        std::snprintf(sw_lbl, sizeof(sw_lbl), "SW%d", b);
        std::snprintf(sw_id, sizeof(sw_id), "##VSw%d", b);
        if (is_x) {
            std::snprintf(ld_state_buf, sizeof(ld_state_buf), "X");
        } else if (is_z) {
            std::snprintf(ld_state_buf, sizeof(ld_state_buf), "Z");
        } else if (sin.has_visual_state) {
            const int pct = static_cast<int>(std::lround(pwm_duty * 100.0f));
            if (pct <= 0) {
                std::snprintf(ld_state_buf, sizeof(ld_state_buf), "OFF");
            } else {
                std::snprintf(ld_state_buf, sizeof(ld_state_buf), "%d%%", pct);
            }
        } else {
            std::snprintf(ld_state_buf, sizeof(ld_state_buf), "%s", ld_on ? "ON" : "OFF");
        }
        std::snprintf(
            tip, sizeof(tip),
            "SW%d \xC2\xB7 pin %s \xC2\xB7 click to toggle\nLD%d \xC2\xB7 pin %s (%s)",
            b, kSwPins[static_cast<std::size_t>(b)],
            b, kLdPins[static_cast<std::size_t>(b)],
            ld_state_buf);

        // Top: 16 px LED dot + LD7..LD0
        ImGui::SetCursorScreenPos(ImVec2(cx, y_led));
        ui::led_lamp(ui_ctx_, ld_lbl, ld_on, is_x, is_z, is_fault, col_w, tip, pwm_duty);

        // Middle: 18x32 vertical tactile slide switch
        ImGui::SetCursorScreenPos(ImVec2(cx, y_sw));
        if (ui::vertical_slide_switch(ui_ctx_, sw_id, sw_on, col_w, tip)) {
            toggle_switch(static_cast<unsigned>(b));
        }

        // SW7..SW0 label (Mono 12)
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const ImVec2 sw_ts = ImGui::CalcTextSize(sw_lbl);
        dl->AddText(
            ImVec2(std::round(cx + (col_w - sw_ts.x) * 0.5f), std::round(y_sw_lbl)),
            ui::to_imu32(sw_on ? t.text_primary : t.text_secondary),
            sw_lbl);
        ImGui::PopFont();

        // Bottom: M15..F22 pin badge (18 px tall, Mono 12)
        const float badge_w = std::min(col_w - ui_ctx_.px(3.0f), ui_ctx_.px(34.0f));
        ImGui::SetCursorScreenPos(ImVec2(std::round(cx + (col_w - badge_w) * 0.5f), std::round(y_pin)));
        ui::pin_badge(ui_ctx_, kSwPins[static_cast<std::size_t>(b)], badge_w);
    }
    ImGui::SetCursorScreenPos(ImVec2(io_org.x, io_org.y + total_io_h));
    ImGui::Dummy(ImVec2(grid_w, 0.0f));
    ui::end_studio_card(ui_ctx_);

    // ---- 3. PUSH BUTTONS Card (5-Way D-Pad Cross; Shift+Click latches) ----
    ui::section_label(ui_ctx_, "Push buttons");
    ui::begin_studio_card(ui_ctx_, "##CardButtons", 11.0f);
    const float pb_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
    const ImVec2 pb_org = ImGui::GetCursorScreenPos();
    const float d_sz = ui_ctx_.px(36.0f);
    const float d_gap = ui_ctx_.px(6.0f);
    const float d_step = d_sz + d_gap;

    auto draw_hold_btn = [&](unsigned bit, const char* id, const char* lbl, const char* tip, ImVec2 pos, float w_logical = 36.0f) {
        ImGui::SetCursorScreenPos(pos);
        draw_panel_button(bit, id, lbl, tip, sin, 36.0f, w_logical, 16);
    };

    // 5-Way D-Pad cross (bits: 0=BTNC, 1=BTND, 2=BTNL, 3=BTNR, 4=BTNU)
    draw_hold_btn(4u, "##DpU", "\xE2\x86\x91", "BTNU \xC2\xB7 pin T18 \xC2\xB7 Hold to press (\xE2\x86\x91) \xC2\xB7 Shift+Click latches", ImVec2(pb_org.x + d_step, pb_org.y));
    draw_hold_btn(2u, "##DpL", "\xE2\x86\x90", "BTNL \xC2\xB7 pin N15 \xC2\xB7 Hold to press (\xE2\x86\x90) \xC2\xB7 Shift+Click latches", ImVec2(pb_org.x, pb_org.y + d_step));
    draw_hold_btn(0u, "##DpC", "\xE2\x86\xB5", "BTNC \xC2\xB7 pin P16 \xC2\xB7 Hold to press (Enter) \xC2\xB7 Shift+Click latches", ImVec2(pb_org.x + d_step, pb_org.y + d_step));
    draw_hold_btn(3u, "##DpR", "\xE2\x86\x92", "BTNR \xC2\xB7 pin R18 \xC2\xB7 Hold to press (\xE2\x86\x92) \xC2\xB7 Shift+Click latches", ImVec2(pb_org.x + d_step * 2.0f, pb_org.y + d_step));
    draw_hold_btn(1u, "##DpD", "\xE2\x86\x93", "BTND \xC2\xB7 pin R16 \xC2\xB7 Hold to press (\xE2\x86\x93) \xC2\xB7 Shift+Click latches", ImVec2(pb_org.x + d_step, pb_org.y + d_step * 2.0f));

    const float dpad_total_w = d_sz * 3.0f + d_gap * 2.0f;
    const float dpad_total_h = d_sz * 3.0f + d_gap * 2.0f;
    float pb_block_h = dpad_total_h;
    {
        // Plain-language legend: right of the cross when it fits, otherwise stacked below it
        // (the 260 pt drawer is narrower than the text), never clipped.
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const float line_h = ImGui::GetTextLineHeight() + ui_ctx_.px(4.0f);
        const char* lines[] = {"Click & hold = press", "Shift+Click = latch", "Click again = release"};
        float text_w = 0.0f;
        for (const char* ln : lines) {
            text_w = std::max(text_w, ImGui::CalcTextSize(ln).x);
        }
        const float side_gap = ui_ctx_.px(16.0f);
        const bool beside = dpad_total_w + side_gap + text_w <= pb_w + 0.5f;
        const float lx = beside ? pb_org.x + dpad_total_w + side_gap : pb_org.x;
        float ly = beside ? pb_org.y + std::max(0.0f, (dpad_total_h - line_h * 3.0f) * 0.5f)
                          : pb_org.y + dpad_total_h + ui_ctx_.px(10.0f);
        for (const char* ln : lines) {
            dl->AddText(ImVec2(std::round(lx), std::round(ly)), ui::to_imu32(t.text_secondary), ln);
            ly += line_h;
        }
        if (!beside) {
            pb_block_h = ly - pb_org.y;
        }
        ImGui::PopFont();
    }

    ImGui::SetCursorScreenPos(ImVec2(pb_org.x, pb_org.y + pb_block_h));
    ImGui::Dummy(ImVec2(pb_w, 0.0f));
    ui::end_studio_card(ui_ctx_);
}

void Bench3dApp::draw_tab_inspector() {
    const ThemeTokens& t = *ui_ctx_.theme;
    const SceneInput sin = build_scene_input();

    // ---- 0. Inputs of the open design that no board pin drives ----
    if (!rtl_bindings_.unbound_inputs().empty()) {
        ui::section_label(ui_ctx_, "Inputs without a pin", false);
        std::string names;
        constexpr std::size_t kMaxNames = 8u;
        const auto& unbound = rtl_bindings_.unbound_inputs();
        for (std::size_t i = 0u; i < std::min(unbound.size(), kMaxNames); ++i) {
            names += (i > 0u ? ", " : "") + unbound[i];
        }
        if (unbound.size() > kMaxNames) {
            names += " and " + std::to_string(unbound.size() - kMaxNames) + " more";
        }
        ImGui::PushTextWrapPos(0.0f);
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(13));
        ImGui::TextColored(ui::to_imvec4(t.warn), "%s", names.c_str());
        ImGui::PopFont();
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s",
                           rtl_bindings_.dead_clock().empty()
                               ? "These stay at 0. Give them a PACKAGE_PIN in your .xdc file."
                               : "These stay at 0, and one is your clock, so nothing moves. Put the clock on pin Y9 "
                                 "in an .xdc file next to your code, or name it clk.");
        ImGui::PopFont();
        ImGui::PopTextWrapPos();
    }

    // ---- 1. SELECTION Card ----
    ui::section_label(ui_ctx_, "Selected part", !rtl_bindings_.unbound_inputs().empty());
    ui::begin_studio_card(ui_ctx_, "##CardSelection", 10.0f);
    const auto& sel = scene_.selected();
    if (!sel) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::TextWrapped("Click any component or Pmod pin on the 3D board to inspect.");
        ImGui::PopStyleColor();
        ImGui::PopFont();
    } else if (sel->kind == PickHit::Kind::PmodCard) {
        const char* pname = pmod_port_name(sel->card_port);
        if (sel->card_part_id == kPmodCardPartIdOled) {
            ui::pin_badge(ui_ctx_, pname);
            ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            ImGui::TextUnformatted("Pmod OLED (SSD1306)");
            ImGui::PopFont();
            const bool on = opts_.demo_mode
                ? (pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on)
                : (has_live_pmod_oled_ && live_pmod_oled_.display_on != 0u);
            const unsigned contrast = opts_.demo_mode
                ? static_cast<unsigned>(pmod_oled_demo_.contrast)
                : (has_live_pmod_oled_ ? static_cast<unsigned>(live_pmod_oled_.contrast) : 0u);
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            ImGui::TextColored(
                ui::to_imvec4(t.text_secondary),
                "128x32 SPI \xC2\xB7 %s \xC2\xB7 Contrast %u",
                on ? "ON" : "OFF",
                contrast);
            ImGui::PopFont();
        } else if (sel->card_part_id == kPmodCardPartIdAcl) {
            ui::pin_badge(ui_ctx_, pname);
            ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            ImGui::TextUnformatted("Pmod ACL (accelerometer)");
            ImGui::PopFont();
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            ImGui::TextColored(
                ui::to_imvec4(t.text_secondary),
                "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0 \xC2\xB7 Drag LMB to tilt",
                static_cast<double>(pmod_cards_.acl_pitch_deg),
                static_cast<double>(pmod_cards_.acl_roll_deg));
            ImGui::PopFont();
        } else if (sel->card_part_id == kPmodCardPartIdSsd) {
            char ssd_badge[24];
            if (pmod_cards_.ssd_dual_port >= 0) {
                std::snprintf(ssd_badge, sizeof(ssd_badge), "%s+%s", pname, pmod_port_name(pmod_cards_.ssd_dual_port));
            } else {
                std::snprintf(ssd_badge, sizeof(ssd_badge), "%s", pname);
            }
            ui::pin_badge(ui_ctx_, ssd_badge);
            ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            ImGui::TextUnformatted("Pmod SSD (two digits)");
            ImGui::PopFont();
            const bool ssd_live_match = has_live_pmod_ssd_ &&
                pmod_ssd_live_ports_match(pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port, live_pmod_ssd_);
            const uint8_t m0 = opts_.demo_mode
                ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu)
                : (ssd_live_match
                    ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
            const uint8_t m1 = opts_.demo_mode
                ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu)
                : (ssd_live_match
                    ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            ImGui::TextColored(
                ui::to_imvec4(t.text_secondary),
                "Digits [%c%c] \xC2\xB7 Mask 0x%02X / 0x%02X",
                ssd_decode_seg_char(m1),
                ssd_decode_seg_char(m0),
                static_cast<unsigned>(m1),
                static_cast<unsigned>(m0));
            ImGui::PopFont();
        }
    } else if (sel->kind == PickHit::Kind::PmodPin) {
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (pin.net_id == sel->id) {
                const PmodPinMeta* meta = find_pmod_pin_meta(pin.net_id);
                const bool pmod_valid = has_valid_pmod_visual();
                const ipc::PmodPinVisual pv = pmod_valid ? current_pmod_pin_visual(pin.net_id) : ipc::PmodPinVisual{};
                const uint8_t active_fault = pmod_valid
                    ? pv.fault
                    : (live() && ((analyzer_status_.active_fault_mask & (1ULL << pin.net_id)) != 0ULL)
                        ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[pin.net_id]))
                        : static_cast<uint8_t>(ipc::PmodPinFault::kNone));
                const bool probed = is_pmod_net_probed(pin.net_id);
                const bool can_fault = opts_.demo_mode || live();

                char badge[24];
                if (meta != nullptr) {
                    std::snprintf(badge, sizeof(badge), "%s \xC2\xB7 %s", meta->name, meta->ball);
                } else {
                    std::snprintf(badge, sizeof(badge), "%.*s P%u",
                                  static_cast<int>(pin.port_name.size()), pin.port_name.data(),
                                  static_cast<unsigned>(pin.pin_number));
                }
                ui::pin_badge(ui_ctx_, badge);
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
                ImGui::Text("%s", meta != nullptr ? meta->role : "Pmod Signal Pin");
                ImGui::PopFont();
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                if (pmod_valid) {
                    ImGui::TextColored(
                        ui::to_imvec4(t.text_secondary),
                        "Net %u \xC2\xB7 %s \xC2\xB7 %s%s%s",
                        pin.net_id,
                        pmod_level_label(pv.level),
                        pmod_dir_label(pv.direction),
                        active_fault != ipc::PmodPinFault::kNone ? " \xC2\xB7 Fault: " : "",
                        active_fault != ipc::PmodPinFault::kNone ? pmod_fault_label(active_fault) : "");
                } else {
                    ImGui::TextColored(
                        ui::to_imvec4(t.text_secondary),
                        "Net %u \xC2\xB7 %s%s%s",
                        pin.net_id,
                        pmod_unavailable_label(),
                        active_fault != ipc::PmodPinFault::kNone ? " \xC2\xB7 Fault: " : "",
                        active_fault != ipc::PmodPinFault::kNone ? pmod_fault_label(active_fault) : "");
                }
                ImGui::PopFont();

                ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
                if (ui::pill_button(ui_ctx_, "##SelPinProbe", probed ? "Unprobe" : "Probe", probed, std::nullopt, !probed, false, "Show or hide the logic analyzer probe for this pin", 26.0f)) {
                    toggle_probe_net(pin.net_id);
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::pill_button(ui_ctx_, "##SelPinTrig", "Trigger", selected_net_ == static_cast<int>(pin.net_id), std::nullopt, false, false, "Set as Logic Analyzer trigger net", 26.0f)) {
                    selected_net_ = static_cast<int>(pin.net_id);
                    if (!layout_.bottom_open) {
                        set_workspace_mode(WorkspaceMode::Scope);
                    }
                    external_dirty_ = true;
                }
                ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
                if (ui::pill_button(ui_ctx_, "##SelPinS0", "S0", active_fault == ipc::PmodPinFault::kStuck0, std::nullopt, false, !can_fault, "Inject Stuck-0 fault", 24.0f)) {
                    inject_pin_fault(pin.net_id, FaultKind::stuck_0);
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
                if (ui::pill_button(ui_ctx_, "##SelPinS1", "S1", active_fault == ipc::PmodPinFault::kStuck1, std::nullopt, false, !can_fault, "Inject Stuck-1 fault", 24.0f)) {
                    inject_pin_fault(pin.net_id, FaultKind::stuck_1);
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
                if (ui::pill_button(ui_ctx_, "##SelPinOz", "Open", active_fault == ipc::PmodPinFault::kOpen, std::nullopt, false, !can_fault, "Inject Open-Z fault", 24.0f)) {
                    inject_pin_fault(pin.net_id, FaultKind::open_z);
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
                if (ui::pill_button(ui_ctx_, "##SelPinClr", "Clear", false, std::nullopt, false, !can_fault || active_fault == ipc::PmodPinFault::kNone, "Clear pin fault", 24.0f)) {
                    clear_pin_fault(pin.net_id);
                }
                break;
            }
        }
    } else if (const PartSpec* part = find_part_by_id(sel->id)) {
        const std::string part_name(part->name);
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
        const ImVec2 dsz = ImGui::CalcTextSize(part_name.c_str());
        const ImVec2 dp0 = ImGui::GetCursorScreenPos();
        const float dw = dsz.x + ui_ctx_.px(12.0f);
        const float dh = ui_ctx_.px(22.0f);
        ImGui::Dummy(ImVec2(dw, dh));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(dp0, ImVec2(dp0.x + dw, dp0.y + dh), ui::to_imu32(t.amber_tint), ui_ctx_.px(5.0f));
        dl->AddText(
            ImVec2(std::round(dp0.x + ui_ctx_.px(6.0f)), std::round(dp0.y + (dh - dsz.y) * 0.5f)),
            ui::to_imu32(t.amber_tint_text),
            part_name.c_str());
        ImGui::PopFont();

        if (!part->pin_label.empty()) {
            ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            const std::string pin_str(part->pin_label);
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_ctx_.px(2.0f));
            ui::pin_badge(ui_ctx_, pin_str.c_str());
        }
        if (!part->silkscreen.empty() && part->silkscreen != part->name) {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
            ImGui::TextColored(ui::to_imvec4(t.text_primary), "%.*s", static_cast<int>(part->silkscreen.size()), part->silkscreen.data());
            ImGui::PopFont();
        }
        if (part->signal_net_id >= 0) {
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
            ImGui::TextColored(
                ui::to_imvec4(t.text_secondary),
                "Net %d  \xC2\xB7  Bit %d  \xC2\xB7  Val %s",
                part->signal_net_id, static_cast<int>(part->bit_index),
                (part->bit_index >= 0) ? format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index)).c_str() : "-");
            ImGui::PopFont();
        }
    }
    ui::end_studio_card(ui_ctx_);

    // The Hardware Deck already shows these controls; repeat them only while it is hidden.
    if (last_deck_h_ <= 0.0f) {
        draw_inspector_board_io(sin);
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    // ---- 3b. PS MIO buttons (PB1/PB2): PS-side only, hidden while a live PL design runs ----
    const bool live_pl = !opts_.demo_mode && has_snapshot_ && snapshot_.mode == 0u;
    if (!live_pl) {
        ui::section_label(ui_ctx_, "PS buttons (not wired to the PL)");
        ui::begin_studio_card(ui_ctx_, "##CardPsMio", 10.0f);
        const ImVec2 mio_org = ImGui::GetCursorScreenPos();
        const float mio_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        const float btn_w_logical = std::clamp((mio_w * 0.5f - ui_ctx_.px(60.0f)) / ui_ctx_.dpi_scale, 48.0f, 96.0f);
        const float half = mio_w * 0.5f;
        for (int k = 0; k < 2; ++k) {
            const unsigned bit = (k == 0) ? 5u : 6u;
            const float bx = mio_org.x + static_cast<float>(k) * half;
            ImGui::SetCursorScreenPos(ImVec2(bx, mio_org.y));
            draw_panel_button(
                bit, k == 0 ? "##AuxPb1" : "##AuxPb2", k == 0 ? "PB1" : "PB2",
                k == 0 ? "PB1 \xC2\xB7 pin MIO50 \xC2\xB7 PS software button (not routed to PL)"
                       : "PB2 \xC2\xB7 pin MIO51 \xC2\xB7 PS software button (not routed to PL)",
                sin, 30.0f, btn_w_logical);
            ImGui::SetCursorScreenPos(ImVec2(bx + ui_ctx_.px(btn_w_logical) + ui_ctx_.px(6.0f), mio_org.y + ui_ctx_.px(6.0f)));
            ui::pin_badge(ui_ctx_, k == 0 ? "MIO50" : "MIO51");
        }
        ImGui::SetCursorScreenPos(ImVec2(mio_org.x, mio_org.y + ui_ctx_.px(30.0f)));
        ImGui::Dummy(ImVec2(mio_w, 0.0f));
        ui::end_studio_card(ui_ctx_);
    }

    if (!opts_.demo_mode && has_snapshot_ && snapshot_.mode == 0u) {
        ui::section_label(ui_ctx_, "7-segment display");
        ui::begin_studio_card(ui_ctx_, "##CardSevenSeg");
        const auto pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##SevenSegMini", ImVec2(ui_ctx_.px(166.0f), ui_ctx_.px(78.0f)));
        dl->AddRectFilled(pos, ImVec2(pos.x + ui_ctx_.px(166.0f), pos.y + ui_ctx_.px(78.0f)), ui::to_imu32(t.surface0), ui_ctx_.px(6.0f));
        auto draw_digit = [&](ImVec2 p, const Value& v) {
            const ImVec2 segs[7][2]{
                {{9, 2}, {40, 7}}, {{41, 8}, {46, 31}}, {{41, 37}, {46, 60}},
                {{9, 61}, {40, 66}}, {{3, 37}, {8, 60}}, {{3, 8}, {8, 31}}, {{9, 31}, {40, 36}}
            };
            for (unsigned n = 0u; n < 7u; ++n) {
                const bool is_x = v.width && ((v.x >> n) & 1u);
                const bool is_z = v.width && ((v.z >> n) & 1u);
                const bool is_1 = v.width && ((v.bits >> n) & 1u);
                const ImU32 c = is_x ? ui::to_imu32(t.warn) :
                                is_z ? IM_COL32(83, 164, 240, 255) :
                                is_1 ? ui::to_imu32(t.accent_live) : ui::to_imu32(t.surface3);
                dl->AddRectFilled(
                    ImVec2(p.x + ui_ctx_.px(segs[n][0].x), p.y + ui_ctx_.px(segs[n][0].y)),
                    ImVec2(p.x + ui_ctx_.px(segs[n][1].x), p.y + ui_ctx_.px(segs[n][1].y)),
                    c, ui_ctx_.px(2.0f));
            }
        };
        draw_digit(ImVec2(pos.x + ui_ctx_.px(18.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[20]);
        draw_digit(ImVec2(pos.x + ui_ctx_.px(92.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[19]);
        ui::end_studio_card(ui_ctx_);
    }

    // ---- 4. TELEMETRY Card (Header + IPC Transport Badge, SW/LD KPIs & Metric Rows) ----
    {
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));
        const ImVec2 hdr_p = ImGui::GetCursorScreenPos();
        const float hdr_avail_w = std::max(ui_ctx_.px(60.0f), ImGui::GetContentRegionAvail().x);
        ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
        ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
        const char* ipc_lbl = "Demo";
        ColorRgba ipc_dot = t.text_tertiary; // Demo is neutral (same encoding as the Top Bar's Demo dot)
        ColorRgba ipc_bg = t.surface3;
        ColorRgba ipc_fg = t.text_primary;
        if (!opts_.demo_mode) {
            if (client_ && client_->visual_attached()) {
                ipc_lbl = "Live";
                ipc_dot = t.accent_live;
                ipc_bg = t.accent_live.with_alpha(t.is_dark ? 0.16f : 0.12f);
                ipc_fg = t.text_primary;
            } else if (client_) {
                ipc_lbl = "IPC v11";
                ipc_dot = t.warn;
                ipc_bg = t.surface3;
                ipc_fg = t.text_primary;
            } else {
                ipc_lbl = "Offline";
                ipc_dot = t.accent_danger;
                ipc_bg = t.surface3;
                ipc_fg = t.text_secondary;
            }
        }
        constexpr const char* kTelemetryTitle = "Status";
        ImGui::PushFont(ui_ctx_.font_semibold ? ui_ctx_.font_semibold : ui_ctx_.font_sans, ui_ctx_.font_px(14));
        const ImVec2 title_sz = ImGui::CalcTextSize(kTelemetryTitle);
        ImGui::PopFont();
        const ImVec2 bdg_sz = ImGui::CalcTextSize(ipc_lbl);
        const float bdg_h = ui_ctx_.px(18.0f);
        const float bdg_pad_x = ui_ctx_.px(7.0f);
        const float bdg_dot_r = ui_ctx_.px(2.8f);
        const float bdg_gap = ui_ctx_.px(5.0f);
        const float bdg_w = bdg_pad_x * 2.0f + bdg_dot_r * 2.0f + bdg_gap + bdg_sz.x;
        const float row_h_hdr = std::max(title_sz.y, bdg_h);

        ImGui::PopFont(); // the 12 px badge face; the title uses its own label face
        ImGui::PushFont(ui_ctx_.font_semibold ? ui_ctx_.font_semibold : ui_ctx_.font_sans, ui_ctx_.font_px(14));
        dl->AddText(ui_ctx_.snap(ImVec2(hdr_p.x, hdr_p.y + (row_h_hdr - title_sz.y) * 0.5f)), ui::to_imu32(t.text_primary),
                    kTelemetryTitle);
        ImGui::PopFont();
        ImGui::PushFont(f_semi, ui_ctx_.font_px(12));

        const ImVec2 bp0(std::round(hdr_p.x + hdr_avail_w - bdg_w), std::round(hdr_p.y + (row_h_hdr - bdg_h) * 0.5f));
        const ImVec2 bp1(bp0.x + bdg_w, bp0.y + bdg_h);
        (void)bp1;
        (void)ipc_bg; // plain status (dot + text), no chip
        const ImVec2 dc(bp0.x + bdg_pad_x + bdg_dot_r, bp0.y + bdg_h * 0.5f);
        dl->AddCircleFilled(dc, bdg_dot_r, ui::to_imu32(ipc_dot), 12);
        dl->AddText(
            ImVec2(std::round(dc.x + bdg_dot_r + bdg_gap), std::round(bp0.y + (bdg_h - bdg_sz.y) * 0.5f)),
            ui::to_imu32(ipc_fg),
            ipc_lbl);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(hdr_avail_w, row_h_hdr));
    }
    ui::begin_studio_card(ui_ctx_, "##CardTelemetry", 10.0f);
    const float tel_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
    auto draw_metric_row = [&](const char* key, const char* val, const ColorRgba* val_col = nullptr) {
        const ImVec2 rp = ImGui::GetCursorScreenPos();
        const float rh = ui_ctx_.px(22.0f);
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 ksz = ImGui::CalcTextSize(key);
        dl->AddText(ImVec2(std::round(rp.x), std::round(rp.y + (rh - ksz.y) * 0.5f)), ui::to_imu32(t.text_secondary), key);
        ImGui::PopFont();

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
        const ImVec2 vsz = ImGui::CalcTextSize(val);
        dl->AddText(
            ImVec2(std::round(rp.x + tel_w - vsz.x), std::round(rp.y + (rh - vsz.y) * 0.5f)),
            ui::to_imu32(val_col != nullptr ? *val_col : t.text_primary),
            val);
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(tel_w, rh));
    };

    // SW / LD: unframed definition rows like the rest of Telemetry (no KPI boxes).
    char sw_hex[12];
    char ld_hex[12];
    std::snprintf(sw_hex, sizeof(sw_hex), "0x%02X", static_cast<unsigned>(sin.switches_val));
    std::snprintf(ld_hex, sizeof(ld_hex), "0x%02X", static_cast<unsigned>(sin.leds_val));
    draw_metric_row("SW", sw_hex);
    const ColorRgba ld_col = (sin.leds_val != 0u) ? t.accent_live : t.text_primary;
    draw_metric_row("LD", ld_hex, &ld_col);

    char rate_buf[48];
    if (opts_.demo_mode) {
        std::snprintf(rate_buf, sizeof(rate_buf), "Interactive Demo");
    } else if (has_snapshot_) {
        const double rate = (snapshot_.state == State::running && std::isfinite(throughput_) && throughput_ > 0.0)
            ? throughput_
            : 0.0;
        if (rate <= 0.0) {
            std::snprintf(rate_buf, sizeof(rate_buf), "%.0f cyc/s", 0.0);
        } else if (rate < 1e3) {
            std::snprintf(rate_buf, sizeof(rate_buf), "%.0f Hz", rate);
        } else if (rate < 1e6) {
            std::snprintf(rate_buf, sizeof(rate_buf), "%.1f kHz", rate * 1e-3);
        } else if (rate < 1e9) {
            std::snprintf(rate_buf, sizeof(rate_buf), "%.1f MHz", rate * 1e-6);
        } else {
            std::snprintf(rate_buf, sizeof(rate_buf), "%.2f GHz", rate * 1e-9);
        }
    } else {
        std::snprintf(rate_buf, sizeof(rate_buf), "Disconnected");
    }
    draw_metric_row("Speed", rate_buf);

    char cyc_buf[48];
    {
        // Completed 100 MHz periods, the same definition as the top bar (time_ps / 10,000).
        const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
        std::snprintf(cyc_buf, sizeof(cyc_buf), "%s cyc", bench::d3d::group_thousands(bench::d3d::studio_cycles(clk_ps)).c_str());
    }
    draw_metric_row("Clock cycles", cyc_buf);

    char phy_buf[64];
    if (opts_.demo_mode) {
        std::snprintf(phy_buf, sizeof(phy_buf), "%s", demo_eth_link_ ? "1000M FD (Demo)" : "No Link (Demo)");
    } else if (has_visual_state_ && live()) {
        if ((visual_state_.flags & ipc::kVisualFlagPhyValid) != 0u) {
            if (visual_state_.phy_link_up != 0u) {
                const char* spd = (visual_state_.phy_speed_code >= 2u)
                    ? "1000M"
                    : ((visual_state_.phy_speed_code == 1u) ? "100M" : "10M");
                const char* dup = (visual_state_.phy_full_duplex != 0u) ? "FD" : "HD";
                std::snprintf(
                    phy_buf, sizeof(phy_buf),
                    "%s %s \xC2\xB7 TX %llu / RX %llu",
                    spd, dup,
                    static_cast<unsigned long long>(visual_state_.phy_tx_frames),
                    static_cast<unsigned long long>(visual_state_.phy_rx_frames));
            } else {
                std::snprintf(phy_buf, sizeof(phy_buf), "No Link");
            }
        } else {
            std::snprintf(phy_buf, sizeof(phy_buf), "PL Only");
        }
    } else if (has_snapshot_) {
        if (snapshot_.mode >= 2u) {
            std::snprintf(phy_buf, sizeof(phy_buf), "Mode %u (v11)", static_cast<unsigned>(snapshot_.mode));
        } else {
            std::snprintf(phy_buf, sizeof(phy_buf), "PL Only");
        }
    } else {
        std::snprintf(phy_buf, sizeof(phy_buf), "Disconnected");
    }
    draw_metric_row("Ethernet PHY", phy_buf);

    const auto& rst = renderer_.stats();
    char tier_buf[64];
    char rate_lbl[24];
    const char* rate = format_render_rate(rate_lbl, sizeof(rate_lbl));
    if (rst.msaa_samples > 1u) {
        std::snprintf(tier_buf, sizeof(tier_buf), "GPU %ux MSAA \xC2\xB7 %s", rst.msaa_samples, rate);
    } else if (rst.tier == QualityTier::Gpu) {
        std::snprintf(tier_buf, sizeof(tier_buf), "GPU FXAA \xC2\xB7 %s", rate);
    } else {
        std::snprintf(tier_buf, sizeof(tier_buf), "SW FXAA \xC2\xB7 %s", rate);
    }
    draw_metric_row("Graphics", tier_buf);

    if ((!opts_.demo_mode || status_is_error_) && !status_message_.empty()) {
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        ui::crisp_hline(dl, ui_ctx_, sp.x, sp.x + tel_w, sp.y, ui::to_imu32(t.hairline));
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

        ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
        ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
        ImGui::TextColored(
            ui::to_imvec4(status_is_error_ ? t.accent_danger : t.text_secondary),
            "%s",
            status_is_error_ ? "Simulator problem" : "Simulator");
        ImGui::PopFont();
        if (status_is_error_) {
            ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            if (ui::pill_button(ui_ctx_, "##ClrWorkerDiag", "Dismiss", false, std::nullopt, false, false, "Clear diagnostic message", 22.0f, 0.0f, false, true)) {
                status_message_.clear();
                status_is_error_ = false;
            }
        }
        if (!status_message_.empty()) {
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(status_is_error_ ? t.text_primary : t.text_secondary));
            ImGui::TextWrapped("%s", status_message_.c_str());
            ImGui::PopStyleColor();
            ImGui::PopFont();
        }
    }

    ui::end_studio_card(ui_ctx_);

    // ---- 5. Pmod cards Collapsible Studio Section ----
    {
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));
        const ImVec2 hdr_p = ImGui::GetCursorScreenPos();
        const float hdr_w = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x);
        const float hdr_h = ui_ctx_.px(22.0f);
        if (ImGui::InvisibleButton("##TogglePmodCardsSec", ImVec2(hdr_w, hdr_h), ImGuiButtonFlags_EnableNav)) {
            pmod_cards_section_open_ = !pmod_cards_section_open_;
            external_dirty_ = true;
        }
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
        ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
        const float chev_r = ui_ctx_.px(3.2f);
        const ImVec2 chev_c(std::round(hdr_p.x + ui_ctx_.px(5.0f)), std::round(hdr_p.y + hdr_h * 0.5f));
        const ImU32 chev_col = ui::to_imu32(t.text_secondary);
        if (pmod_cards_section_open_) {
            const ImVec2 pts[3]{
                {chev_c.x - chev_r, chev_c.y - chev_r * 0.45f},
                {chev_c.x, chev_c.y + chev_r * 0.55f},
                {chev_c.x + chev_r, chev_c.y - chev_r * 0.45f},
            };
            dl->AddPolyline(pts, 3, chev_col, ImDrawFlags_None, ui_ctx_.px(1.5f));
        } else {
            const ImVec2 pts[3]{
                {chev_c.x - chev_r * 0.45f, chev_c.y - chev_r},
                {chev_c.x + chev_r * 0.55f, chev_c.y},
                {chev_c.x - chev_r * 0.45f, chev_c.y + chev_r},
            };
            dl->AddPolyline(pts, 3, chev_col, ImDrawFlags_None, ui_ctx_.px(1.5f));
        }
        const char* sec_title = "Pmod cards";
        ImGui::PopFont();
        ImGui::PushFont(f_semi, ui_ctx_.font_px(14));
        dl->AddText(
            ui_ctx_.snap(ImVec2(hdr_p.x + ui_ctx_.px(16.0f), hdr_p.y + (hdr_h - ImGui::GetTextLineHeight()) * 0.5f)),
            ui::to_imu32(t.text_primary), sec_title);
        ImGui::PopFont();
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const int attached_cnt = (pmod_cards_.oled_port >= 0 ? 1 : 0) +
                                 (pmod_cards_.acl_port >= 0 ? 1 : 0) +
                                 (pmod_cards_.ssd_port >= 0 ? 1 : 0);
        char cnt_buf[20];
        std::snprintf(cnt_buf, sizeof(cnt_buf), "%d attached", attached_cnt);
        const ImVec2 csz = ImGui::CalcTextSize(cnt_buf);
        dl->AddText(
            ImVec2(std::round(hdr_p.x + hdr_w - csz.x), std::round(hdr_p.y + (hdr_h - csz.y) * 0.5f)),
            ui::to_imu32(attached_cnt > 0 ? t.accent_live : t.text_muted),
            cnt_buf);
        ImGui::PopFont();
    }
    if (pmod_cards_section_open_) {
        ui::begin_studio_card(ui_ctx_, "##CardPmodCards3d", 10.0f);
        const float cw = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f);
        static constexpr const char* kPortItems[] = {"Not attached", "JA", "JB", "JC", "JD"};

        // --- Pmod OLED Card Controls ---
        {
            const bool oled_attached = (pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3);
            const bool oled_on = opts_.demo_mode
                ? (oled_attached && pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on)
                : (has_live_pmod_oled_ && live_pmod_oled_.display_on != 0u);
            const unsigned contrast = opts_.demo_mode
                ? static_cast<unsigned>(pmod_oled_demo_.contrast)
                : (has_live_pmod_oled_ ? static_cast<unsigned>(live_pmod_oled_.contrast) : 0u);

            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod OLED");
            ImGui::PopFont();
            if (oled_attached) {
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                char oled_badge[36];
                std::snprintf(
                    oled_badge, sizeof(oled_badge), "%s \xC2\xB7 contrast %u", oled_on ? "On" : "Off", contrast);
                ui::status_chip(ui_ctx_, oled_badge, oled_on ? t.accent_live : t.warn);
            }

            int oled_idx = oled_attached ? (pmod_cards_.oled_port + 1) : 0;
            if (ui::studio_combo(
                    ui_ctx_, "##Card3dOledPort", oled_idx, kPortItems, static_cast<int>(std::size(kPortItems)),
                    cw, "Snap-on 3D Pmod OLED header port", false, 28.0f)) {
                set_pmod_oled_port(oled_idx - 1);
            }
            if (opts_.demo_mode && oled_attached) {
                ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
                const bool demo_on = pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on;
                if (ui::pill_button(ui_ctx_, "##CardOledDemoPat", "Test pattern", demo_on && !pmod_oled_demo_.inverted, std::nullopt, false, false, "Toggle 3D Pmod OLED demo pattern", 26.0f)) {
                    if (demo_on) {
                        pmod_oled_demo_.display_on = false;
                    } else {
                        pmod_oled_demo_.load_demo_pattern();
                    }
                    pmod_oled_tex_dirty_ = true;
                    external_dirty_ = true;
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::pill_button(ui_ctx_, "##CardOledDemoInv", "Invert", pmod_oled_demo_.inverted, std::nullopt, false, false, "Invert 3D Pmod OLED pixels", 26.0f)) {
                    pmod_oled_demo_.inverted = !pmod_oled_demo_.inverted;
                    external_dirty_ = true;
                }
            }
        }

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            ui::crisp_hline(dl, ui_ctx_, sp.x, sp.x + cw, sp.y, ui::to_imu32(t.hairline));
        }
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

        // --- Pmod ACL (ADXL345) Card Controls ---
        {
            const bool acl_attached = (pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3);
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod ACL (accelerometer)");
            ImGui::PopFont();

            int acl_idx = acl_attached ? (pmod_cards_.acl_port + 1) : 0;
            if (ui::studio_combo(
                    ui_ctx_, "##Card3dAclPort", acl_idx, kPortItems, static_cast<int>(std::size(kPortItems)),
                    cw, "Snap-on 3D Pmod ACL header port", false, 28.0f)) {
                set_pmod_acl_port(acl_idx - 1);
            }

            if (acl_attached) {
                bool acl_changed = false;
                bool card_acl_shock = false;
                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
                if (ui::studio_slider(ui_ctx_, "##CardAclPitch", "Pitch", pmod_cards_.acl_pitch_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", cw)) {
                    acl_changed = true;
                }
                if (ui::studio_slider(ui_ctx_, "##CardAclRoll", "Roll", pmod_cards_.acl_roll_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", cw)) {
                    acl_changed = true;
                }
                if (ui::studio_slider(ui_ctx_, "##CardAclYaw", "Yaw", pmod_cards_.acl_yaw_deg, -180.0f, 180.0f, "%.0f\xC2\xB0", cw)) {
                    acl_changed = true;
                }
                ImGui::PopFont();

                if (ui::pill_button(ui_ctx_, "##CardAclFlat", "Lay flat", false, std::nullopt, false, false, "Reset ACL card pitch/roll/yaw to 0 deg", 26.0f)) {
                    pmod_cards_.acl_pitch_deg = 0.0f;
                    pmod_cards_.acl_roll_deg = 0.0f;
                    pmod_cards_.acl_yaw_deg = 0.0f;
                    pmod_cards_.acl_free_fall = false;
                    pmod_cards_.acl_vibration = false;
                    acl_changed = true;
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::pill_button(ui_ctx_, "##CardAclShock", "Shock", false, std::nullopt, false, false, "Inject +4g 40 ms shock impulse into ADXL345", 26.0f)) {
                    card_acl_shock = true;
                }

                if (ui::studio_toggle(ui_ctx_, "##CardAclFF", "Free fall", pmod_cards_.acl_free_fall, "Simulate 0 g free-fall condition", false)) {
                    acl_changed = true;
                }
                ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
                if (ui::studio_toggle(ui_ctx_, "##CardAclVib", "Vibration", pmod_cards_.acl_vibration, "Inject sinusoidal vibration", true)) {
                    acl_changed = true;
                }
                if (pmod_cards_.acl_vibration) {
                    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
                    if (ui::studio_slider(ui_ctx_, "##CardAclVibAmp", "Strength", pmod_cards_.acl_vib_amp_g, 0.0f, 4.0f, "%.2f g", cw)) {
                        acl_changed = true;
                    }
                    if (ui::studio_slider(ui_ctx_, "##CardAclVibFreq", "Rate", pmod_cards_.acl_vib_freq_hz, 1.0f, 100.0f, "%.0f Hz", cw)) {
                        acl_changed = true;
                    }
                    ImGui::PopFont();
                }

                if (acl_changed) {
                    mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::acl_oled);
                    send_pmod_cards_command();
                }
                if (card_acl_shock) {
                    request_pmod_acl_shock();
                }

                // Live ADXL345 X / Y / Z (g + LSB + INT1/INT2 + samples) telemetry readout
                const bool live_acl = has_matching_live_pmod_acl(pmod_cards_.acl_port);
                const bool waiting_for_worker = (!opts_.demo_mode && !live_acl);

                ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
                const ImVec2 tb0 = ImGui::GetCursorScreenPos();
                const float tb_h = ui_ctx_.px(72.0f);
                const ImVec2 tb1(tb0.x + cw, tb0.y + tb_h);
                ui::readout_well(dl, ui_ctx_, tb0, tb1, ui_ctx_.px(6.0f));

                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(11));
                const float lx = std::round(tb0.x + ui_ctx_.px(8.0f));
                const float ly = std::round(tb0.y + ui_ctx_.px(6.0f));
                const float lstep = ui_ctx_.px(16.0f);
                if (waiting_for_worker) {
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), "Waiting for worker");
                    char pbuf[64];
                    std::snprintf(pbuf, sizeof(pbuf), "Target port: %s (sync pending)", pmod_port_name(pmod_cards_.acl_port));
                    dl->AddText(ImVec2(lx, ly + lstep), ui::to_imu32(t.text_secondary), pbuf);
                    dl->AddText(ImVec2(lx, ly + lstep * 2.0f), ui::to_imu32(t.text_secondary), "Live ADXL345 telemetry unavailable");
                    dl->AddText(ImVec2(lx, ly + lstep * 3.0f), ui::to_imu32(t.text_muted), "Tip: Drag LMB on 3D ACL card to tilt");
                } else {
                    int16_t rx = 0;
                    int16_t ry = 0;
                    int16_t rz = 256;
                    float gx = 0.0f;
                    float gy = 0.0f;
                    float gz = 1.0f;
                    bool int1 = false;
                    bool int2 = false;
                    uint32_t samples = 0u;
                    if (live_acl) {
                        rx = live_pmod_acl_.raw_x;
                        ry = live_pmod_acl_.raw_y;
                        rz = live_pmod_acl_.raw_z;
                        gx = static_cast<float>(rx) / 256.0f;
                        gy = static_cast<float>(ry) / 256.0f;
                        gz = static_cast<float>(rz) / 256.0f;
                        int1 = (live_pmod_acl_.flags & ipc::kPmodAclVisualInt1) != 0u;
                        int2 = (live_pmod_acl_.flags & ipc::kPmodAclVisualInt2) != 0u;
                        samples = live_pmod_acl_.sample_count;
                    } else {
                        const bench::Vec3 g = pmod_acl_demo_.gravity_vector();
                        const auto lsb = pmod_acl_demo_.quantized_full_res_lsb();
                        gx = g.x;
                        gy = g.y;
                        gz = g.z;
                        rx = lsb[0];
                        ry = lsb[1];
                        rz = lsb[2];
                    }
                    char lbuf[64];
                    std::snprintf(lbuf, sizeof(lbuf), "X %+.2fg (%+4d)   Y %+.2fg (%+4d)",
                                  static_cast<double>(gx), static_cast<int>(rx),
                                  static_cast<double>(gy), static_cast<int>(ry));
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), lbuf);
                    std::snprintf(lbuf, sizeof(lbuf), "Z %+.2fg (%+4d)",
                                  static_cast<double>(gz), static_cast<int>(rz));
                    dl->AddText(ImVec2(lx, ly + lstep), ui::to_imu32(t.accent_live), lbuf);
                    std::snprintf(lbuf, sizeof(lbuf), "INT1:%d  INT2:%d  Samples:%u%s",
                                  int1 ? 1 : 0, int2 ? 1 : 0, samples, live_acl ? "" : " (Demo)");
                    dl->AddText(ImVec2(lx, ly + lstep * 2.0f), ui::to_imu32(t.text_secondary), lbuf);
                    dl->AddText(ImVec2(lx, ly + lstep * 3.0f), ui::to_imu32(t.text_muted), "Tip: Drag LMB on 3D ACL card to tilt");
                }
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(cw, tb_h));
            }
        }

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
        {
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            ui::crisp_hline(dl, ui_ctx_, sp.x, sp.x + cw, sp.y, ui::to_imu32(t.hairline));
        }
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

        // --- Pmod SSD (Dual 7-Segment Display) Card Controls ---
        {
            const bool ssd_attached = (pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_port <= 3);
            const bool ssd_dual = ssd_attached && (pmod_cards_.ssd_dual_port >= 0);
            const bool live_ssd = !opts_.demo_mode && live() && has_live_pmod_ssd_ &&
                                  pmod_ssd_live_ports_match(
                                      pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port, live_pmod_ssd_);
            const bool mux_active = live_ssd && ((live_pmod_ssd_.flags & ipc::kPmodSsdVisualMuxActive) != 0u);

            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod SSD (two digits)");
            ImGui::PopFont();
            if (ssd_attached) {
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                char ssd_badge[36];
                if (opts_.demo_mode) {
                    std::snprintf(ssd_badge, sizeof(ssd_badge), "Demo %02X", static_cast<unsigned>(demo_ssd_value_));
                } else {
                    std::snprintf(
                        ssd_badge, sizeof(ssd_badge), "%s",
                        !live_ssd ? "Syncing" : (mux_active ? "Multiplexed" : "Static"));
                }
                ui::status_chip(ui_ctx_, ssd_badge, (opts_.demo_mode || mux_active) ? t.accent_live : t.warn);
            }

            static constexpr const char* kSsdPortItems[] = {
                "Not attached", "JA", "JB", "JC", "JD", "JA+JB", "JC+JD"
            };
            int ssd_idx = 0;
            if (ssd_attached) {
                if (pmod_cards_.ssd_port == 0 && pmod_cards_.ssd_dual_port == 1) {
                    ssd_idx = 5;
                } else if (pmod_cards_.ssd_port == 2 && pmod_cards_.ssd_dual_port == 3) {
                    ssd_idx = 6;
                } else {
                    ssd_idx = pmod_cards_.ssd_port + 1;
                }
            }
            if (ui::studio_combo(
                    ui_ctx_, "##Card3dSsdPort", ssd_idx, kSsdPortItems, static_cast<int>(std::size(kSsdPortItems)),
                    cw,
                    "Snap-on 3D Pmod SSD port\nSingle (JA..JD): 1-4=AA..AD, 7-10=AE..AG,CAT\nDual (JA+JB/JC+JD): Primary 1-4=AA..AD, Secondary 1-4=AE..AG,CAT",
                    false, 28.0f)) {
                int desired_port = -1;
                int desired_dual = -1;
                if (ssd_idx >= 1 && ssd_idx <= 4) {
                    desired_port = ssd_idx - 1;
                } else if (ssd_idx == 5) {
                    desired_port = 0;
                    desired_dual = 1;
                } else if (ssd_idx == 6) {
                    desired_port = 2;
                    desired_dual = 3;
                }
                set_pmod_ssd_port(desired_port, desired_dual);
            }

            if (ssd_attached) {
                if (opts_.demo_mode) {
                    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
                    if (ui::pill_button(ui_ctx_, "##CardSsdDec", "-1", false, std::nullopt, false, false, "Decrement demo 2-digit hex value", 26.0f)) {
                        --demo_ssd_value_;
                        external_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                    if (ui::pill_button(ui_ctx_, "##CardSsdInc", "+1", false, std::nullopt, false, false, "Increment demo 2-digit hex value", 26.0f)) {
                        ++demo_ssd_value_;
                        external_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                    if (ui::pill_button(ui_ctx_, "##CardSsdZero", "00", false, std::nullopt, false, false, "Reset demo 2-digit hex value to 00", 26.0f)) {
                        demo_ssd_value_ = 0u;
                        external_dirty_ = true;
                    }
                }

                const uint8_t m0 = opts_.demo_mode
                    ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu)
                    : (live_ssd ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
                const uint8_t m1 = opts_.demo_mode
                    ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu)
                    : (live_ssd ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
                const bool cat_hi = live_ssd && ((live_pmod_ssd_.flags & ipc::kPmodSsdVisualCatHigh) != 0u);

                ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
                const ImVec2 tb0 = ImGui::GetCursorScreenPos();
                const float tb_h = ui_ctx_.px(56.0f);
                const ImVec2 tb1(tb0.x + cw, tb0.y + tb_h);
                ui::readout_well(dl, ui_ctx_, tb0, tb1, ui_ctx_.px(6.0f));

                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(11));
                const float lx = std::round(tb0.x + ui_ctx_.px(8.0f));
                const float ly = std::round(tb0.y + ui_ctx_.px(6.0f));
                const float lstep = ui_ctx_.px(16.0f);
                char lbuf[72];
                if (!opts_.demo_mode && !live_ssd) {
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), "Waiting for worker");
                    std::snprintf(lbuf, sizeof(lbuf), "Target: %s%s%s",
                                  pmod_port_name(pmod_cards_.ssd_port),
                                  ssd_dual ? "+" : "",
                                  ssd_dual ? pmod_port_name(pmod_cards_.ssd_dual_port) : "");
                    dl->AddText(ImVec2(lx, ly + lstep), ui::to_imu32(t.text_secondary), lbuf);
                } else {
                    std::snprintf(lbuf, sizeof(lbuf), "Digits [%c%c]  D1:0x%02X D0:0x%02X",
                                  ssd_decode_seg_char(m1),
                                  ssd_decode_seg_char(m0),
                                  static_cast<unsigned>(m1),
                                  static_cast<unsigned>(m0));
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), lbuf);
                    std::snprintf(lbuf, sizeof(lbuf), "CAT:%d  Mode:%s",
                                  cat_hi ? 1 : 0,
                                  opts_.demo_mode ? "Demo" : (mux_active ? "POV Mux" : "Static"));
                    dl->AddText(ImVec2(lx, ly + lstep), ui::to_imu32(t.accent_live), lbuf);
                }
                std::snprintf(lbuf, sizeof(lbuf), "%s",
                              ssd_dual
                                  ? "Dual: 1-4 AA..AD | Sec 1-4 AE..AG,CAT"
                                  : "Single: 1-4 AA..AD | 7-10 AE..AG,CAT");
                dl->AddText(ImVec2(lx, ly + lstep * 2.0f), ui::to_imu32(t.text_muted), lbuf);
                ImGui::PopFont();
                ImGui::Dummy(ImVec2(cw, tb_h));
            }
        }
        ui::end_studio_card(ui_ctx_);
    }
}

void Bench3dApp::draw_tab_pmod() {
    const ThemeTokens& t = *ui_ctx_.theme;

    ui::section_label(ui_ctx_, "Display on the board", false);
    ui::begin_studio_card(ui_ctx_, "##CardOled");
    const bool live_oled_active =
        !opts_.demo_mode && live() && has_visual_state_ &&
        ((visual_state_.flags & ipc::kVisualFlagOled0Valid) != 0u);
    const char* const kLiveOledHint =
        "DISP1 is driven live by the worker (Demo mode enables manual OLED edits)";

    const bool oled_on = oled_.vdd_on && oled_.vbat_on && oled_.display_on;
    const float inner_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
    ImGui::BeginGroup();
    // pill_button(disabled=true) renders its own single-dim state; only the native
    // ImGui slider below needs BeginDisabled (no double-dimming of the pills).
    if (ui::pill_button(ui_ctx_, "##OledPwr", "Power", oled_on, std::nullopt, false, live_oled_active, "Toggle OLED VDD/VBAT power", 30.0f)) {
        oled_.vdd_on = !oled_on;
        oled_.vbat_on = !oled_on;
        oled_.display_on = !oled_on;
        oled_dirty_ = true;
        external_dirty_ = true;
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
    if (ui::pill_button(ui_ctx_, "##OledInv", "Invert", oled_.inverted, std::nullopt, false, live_oled_active, "Invert OLED display polarity", 30.0f)) {
        oled_.inverted = !oled_.inverted;
        oled_dirty_ = true;
        external_dirty_ = true;
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
    if (ui::pill_button(ui_ctx_, "##OledDemo", "Demo", false, std::nullopt, false, live_oled_active, "Load demo banner & spectrum pattern", 30.0f)) {
        oled_.load_demo_pattern();
        oled_.step_phosphor(0.05f);
        oled_dirty_ = true;
        external_dirty_ = true;
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
    if (ui::pill_button(ui_ctx_, "##OledClr", "Clear", false, std::nullopt, false, live_oled_active, "Clear OLED GDDRAM framebuffer", 30.0f)) {
        oled_.clear();
        oled_dirty_ = true;
        external_dirty_ = true;
    }

    float contrast = static_cast<float>(oled_.contrast);
    ImGui::BeginDisabled(live_oled_active);
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    if (ui::studio_slider(ui_ctx_, "##OledContrast", "Contrast", contrast, 0.0f, 255.0f, "%.0f", inner_w)) {
        oled_.contrast = static_cast<uint8_t>(std::clamp(std::lround(contrast), 0L, 255L));
        oled_dirty_ = true;
        external_dirty_ = true;
    }
    ImGui::PopFont();
    ImGui::EndDisabled();
    ImGui::EndGroup();
    if (live_oled_active) {
        ui::studio_tooltip(ui_ctx_, kLiveOledHint);
    }

    const float scale = std::max(1.0f, inner_w / static_cast<float>(bench::OledCanvasModel::kWidth));
    const float cw = static_cast<float>(bench::OledCanvasModel::kWidth) * scale;
    const float ch = static_cast<float>(bench::OledCanvasModel::kHeight) * scale;
    const ImVec2 org = ImGui::GetCursorScreenPos();
    ImGui::InvisibleButton("##OledMini", ImVec2(cw, ch));
    if (live_oled_active) {
        ui::studio_tooltip(ui_ctx_, kLiveOledHint);
    } else if (ImGui::IsItemHovered() && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
        const ImVec2 mp = ImGui::GetIO().MousePos;
        const int px = static_cast<int>((mp.x - org.x) / scale);
        const int py = static_cast<int>((mp.y - org.y) / scale);
        if (px >= 0 && px < 128 && py >= 0 && py < 32) {
            oled_.set_pixel(static_cast<unsigned>(px), static_cast<unsigned>(py), ImGui::IsMouseDown(ImGuiMouseButton_Left));
            oled_.step_phosphor(0.05f);
            oled_dirty_ = true;
            external_dirty_ = true;
        }
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(org, ImVec2(org.x + cw, org.y + ch), IM_COL32(8, 12, 16, 255), ui_ctx_.px(4.0f));
    for (unsigned y = 0u; y < bench::OledCanvasModel::kHeight; ++y) {
        for (unsigned x = 0u; x < bench::OledCanvasModel::kWidth; ++x) {
            const float p = oled_.phosphor[y * bench::OledCanvasModel::kWidth + x];
            if (p <= 0.01f) continue;
            const int r = static_cast<int>(std::clamp(12.0f + p * 82.0f, 0.0f, 255.0f));
            const int g = static_cast<int>(std::clamp(24.0f + p * 220.0f, 0.0f, 255.0f));
            const int b = static_cast<int>(std::clamp(36.0f + p * 219.0f, 0.0f, 255.0f));
            dl->AddRectFilled(
                ImVec2(org.x + static_cast<float>(x) * scale, org.y + static_cast<float>(y) * scale),
                ImVec2(org.x + static_cast<float>(x + 1u) * scale, org.y + static_cast<float>(y + 1u) * scale),
                IM_COL32(r, g, b, 255));
        }
    }
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    ImGui::TextColored(
        ui::to_imvec4(t.text_secondary),
        "%s",
        live_oled_active ? kLiveOledHint : "Draw on the display: left button paints, right erases");
    ImGui::PopFont();
    ui::end_studio_card(ui_ctx_);

    ui::section_label(ui_ctx_, "Accelerometer (Pmod ACL)");
    ui::begin_studio_card(ui_ctx_, "##CardAcl");
    const float sbox = ui_ctx_.px(116.0f);
    const float rad = ui_ctx_.px(48.0f);
    const ImVec2 sc = ImGui::GetCursorScreenPos();
    const bool acl_attached = pmod_cards_.acl_port >= 0;
    const bool acl_live_view = !opts_.demo_mode && acl_attached && has_matching_live_pmod_acl(pmod_cards_.acl_port);
    ImGui::BeginDisabled(!acl_attached);
    ImGui::InvisibleButton("##AclSphere3D", ImVec2(sbox, sbox));
    if (ImGui::IsItemHovered()) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }
    bool pmod_tab_acl_changed = false;
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const ImVec2 d = ImGui::GetIO().MouseDelta;
        acl_.manual_xyz = false;
        acl_.roll_deg = std::clamp(acl_.roll_deg + d.x * 0.6f, -85.0f, 85.0f);
        acl_.pitch_deg = std::clamp(acl_.pitch_deg - d.y * 0.6f, -85.0f, 85.0f);
        pmod_tab_acl_changed = true;
    }
    const ImVec2 center(sc.x + sbox * 0.5f, sc.y + sbox * 0.5f);
    dl->AddCircleFilled(center, rad + ui_ctx_.px(2.0f), ui::to_imu32(t.surface1), 40);
    dl->AddCircle(center, rad, ui::to_imu32(t.border), 40, ui_ctx_.px(1.5f));
    ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
    const auto draw_axis = [&](bench::Vec3 ax, ImU32 col, const char* lbl) {
        const auto proj = acl_.project_sphere(acl_.rotate_point(ax), rad * 0.85f);
        const ImVec2 tip(center.x + proj.x, center.y + proj.y);
        dl->AddLine(center, tip, col, ui_ctx_.px(2.0f));
        dl->AddText(ImVec2(std::round(tip.x + ui_ctx_.px(3.0f)), std::round(tip.y - ui_ctx_.px(6.0f))), col, lbl);
    };
    draw_axis({1, 0, 0}, IM_COL32(235, 85, 85, 255), "X");
    draw_axis({0, 1, 0}, ui::to_imu32(t.accent_live), "Y");
    draw_axis({0, 0, 1}, IM_COL32(85, 165, 245, 255), "Z");
    ImGui::PopFont();

    // Live numeric X / Y / Z (g) readout beside the tilt sphere
    bench::Vec3 gvec = acl_.gravity_vector();
    if (acl_live_view) {
        // Live: show what the worker's ADXL345 model actually reports (LSB = 1/256 g).
        gvec = bench::Vec3{
            static_cast<float>(live_pmod_acl_.raw_x) / 256.0f,
            static_cast<float>(live_pmod_acl_.raw_y) / 256.0f,
            static_cast<float>(live_pmod_acl_.raw_z) / 256.0f};
    }
    const float rx = sc.x + sbox + ui_ctx_.px(12.0f);
    const float acl_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
    const float read_w = std::max(ui_ctx_.px(80.0f), acl_w - sbox - ui_ctx_.px(12.0f));
    const ImVec2 r_box0(rx, sc.y + ui_ctx_.px(4.0f));
    const ImVec2 r_box1(rx + read_w, sc.y + sbox - ui_ctx_.px(4.0f));
    ui::readout_well(dl, ui_ctx_, r_box0, r_box1, ui_ctx_.px(7.0f));

    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
    char gbuf[32];
    const float row_step = ui_ctx_.px(28.0f);
    std::snprintf(gbuf, sizeof(gbuf), "X  %+.2f g", static_cast<double>(gvec.x));
    dl->AddText(ImVec2(std::round(r_box0.x + ui_ctx_.px(10.0f)), std::round(r_box0.y + ui_ctx_.px(12.0f))), IM_COL32(235, 95, 95, 255), gbuf);
    std::snprintf(gbuf, sizeof(gbuf), "Y  %+.2f g", static_cast<double>(gvec.y));
    dl->AddText(ImVec2(std::round(r_box0.x + ui_ctx_.px(10.0f)), std::round(r_box0.y + ui_ctx_.px(12.0f) + row_step)), ui::to_imu32(t.accent_live), gbuf);
    std::snprintf(gbuf, sizeof(gbuf), "Z  %+.2f g", static_cast<double>(gvec.z));
    dl->AddText(ImVec2(std::round(r_box0.x + ui_ctx_.px(10.0f)), std::round(r_box0.y + ui_ctx_.px(12.0f) + row_step * 2.0f)), IM_COL32(85, 165, 245, 255), gbuf);
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Drag the sphere to tilt the sensor");
    if (ui::studio_slider(ui_ctx_, "##AclPitch", "Pitch", acl_.pitch_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", acl_w)) {
        pmod_tab_acl_changed = true;
    }
    if (ui::studio_slider(ui_ctx_, "##AclRoll", "Roll", acl_.roll_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", acl_w)) {
        pmod_tab_acl_changed = true;
    }
    ImGui::PopFont();

    if (ui::studio_toggle(ui_ctx_, "##AclFF", "Free fall", acl_.free_fall, "Simulate 0 g free-fall condition", false)) {
        pmod_tab_acl_changed = true;
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(12.0f));
    if (ui::studio_toggle(ui_ctx_, "##AclVib", "Vibration", acl_.vibration_enabled, "Inject sinusoidal vibration noise", true)) {
        pmod_tab_acl_changed = true;
    }
    bool pmod_tab_shock = false;
    if (ui::pill_button(ui_ctx_, "##AclShock", "Shock", false, std::nullopt, false, false, "Inject 4 g shock impulse", 30.0f)) {
        pmod_tab_shock = true;
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
    if (ui::pill_button(ui_ctx_, "##AclReset", "Level", false, std::nullopt, false, false, "Reset accelerometer to flat 1 g Z", 30.0f)) {
        acl_.reset_level();
        pmod_tab_acl_changed = true;
    }
    ImGui::EndDisabled();
    if (!acl_attached) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        ImGui::TextColored(ui::to_imvec4(t.text_muted), "Not attached. Choose Add on a Pmod port below the board.");
        ImGui::PopFont();
        pmod_tab_acl_changed = false;
        pmod_tab_shock = false;
    }
    if (pmod_tab_acl_changed) {
        pmod_cards_.acl_pitch_deg = std::clamp(acl_.pitch_deg, -85.0f, 85.0f);
        pmod_cards_.acl_roll_deg = std::clamp(acl_.roll_deg, -85.0f, 85.0f);
        pmod_cards_.acl_yaw_deg = std::clamp(acl_.yaw_deg, -180.0f, 180.0f);
        pmod_cards_.acl_free_fall = acl_.free_fall;
        pmod_cards_.acl_vibration = acl_.vibration_enabled;
        mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::acl_oled);
        send_pmod_cards_command();
    }
    if (pmod_tab_shock) {
        request_pmod_acl_shock();
    }
    ui::end_studio_card(ui_ctx_);

    ui::section_label(ui_ctx_, "Pin states on the board");
    ui::begin_studio_card(ui_ctx_, "##CardPinOverlays");
    if (ui::studio_toggle(
            ui_ctx_,
            "##ShowPinOverlays",
            "Show on the Pmod pins",
            show_pin_overlays_,
            "Coloured dots on the JA to JD pins of the 3D board",
            false)) {
        external_dirty_ = true;
    }
    {
        // Legend in the renderer's own bead colours (gl_renderer.cpp, Pmod pin beads).
        struct Key {
            ImU32 col;
            bool ring;
            const char* label;
        };
        static constexpr std::array<Key, 6> kKeys{{
            {IM_COL32(0x22, 0xD4, 0x7E, 255), false, "High (1)"},
            {IM_COL32(0x52, 0x60, 0x71, 255), false, "Low (0)"},
            {IM_COL32(0xF5, 0xA5, 0x24, 255), false, "Unknown (X)"},
            {IM_COL32(0x8B, 0x94, 0x9E, 255), true, "Not driven (Z)"},
            {IM_COL32(0x38, 0xBD, 0xF8, 255), true, "Probed"},
            {IM_COL32(0xEF, 0x44, 0x44, 255), true, "Fault"},
        }};
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float row_h = ui_ctx_.px(24.0f);
        const float col_w = inner_w * 0.5f;
        const float rad = ui_ctx_.px(5.0f);
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        for (std::size_t i = 0u; i < kKeys.size(); ++i) {
            const float x = p0.x + (i % 2u == 1u ? col_w : 0.0f);
            const float y = p0.y + static_cast<float>(i / 2u) * row_h;
            const ImVec2 c(x + rad + ui_ctx_.px(1.0f), y + row_h * 0.5f);
            if (kKeys[i].ring) {
                dl->AddCircle(c, rad, kKeys[i].col, 24, ui_ctx_.px(2.0f));
            } else {
                dl->AddCircleFilled(c, rad, kKeys[i].col, 24);
            }
            dl->AddText(ui_ctx_.snap(ImVec2(x + ui_ctx_.px(20.0f), y + (row_h - ImGui::GetTextLineHeight()) * 0.5f)),
                        ui::to_imu32(t.text_secondary), kKeys[i].label);
        }
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(inner_w, row_h * 3.0f));
    }
    ui::end_studio_card(ui_ctx_);
}

namespace {

bool is_decode_error(trace::DecodeEventKind k) noexcept {
    using K = trace::DecodeEventKind;
    return k == K::spi_error || k == K::i2c_error || k == K::uart_framing_error || k == K::uart_unknown_error;
}

// One decoded event as a phrase ("Byte 0x3C 'x'"). Kinds whose decoder label already carries the
// value or the reason keep that label.
std::string decode_event_text(const trace::DecodeAnnotation& a) {
    using K = trace::DecodeEventKind;
    switch (a.kind) {
    case K::spi_frame_start: return "Transfer starts (chip select low)";
    case K::spi_frame_end: return "Transfer ends (chip select high)";
    case K::i2c_start: return "Start";
    case K::i2c_repeated_start: return "Repeated start";
    case K::i2c_ack: return "Acknowledged (ACK)";
    case K::i2c_nack: return "Not acknowledged (NACK)";
    case K::i2c_stop: return "Stop";
    case K::uart_start_bit: return "Start bit";
    case K::uart_stop_bit: return "Stop bit";
    default: return a.label;
    }
}

} // namespace

void Bench3dApp::draw_tab_decoders() {
    const ThemeTokens& t = *ui_ctx_.theme;
    const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;

    ui::section_label(ui_ctx_, "Protocol decoder", false);
    static constexpr std::array<const char*, 3> kProtoNames{"SPI", "I2C", "UART"};
    static constexpr std::array<const char*, 3> kProtoTips{
        "Decode SPI SCLK / CS_N / MOSI frames",
        "Decode I2C SCL / SDA transactions",
        "Decode UART serial bytes",
    };
    if (const int p = ui::segmented_pills(
            ui_ctx_, "##ProtoSel", kProtoNames.data(), 3, protocol_decoder_,
            32.0f, true, false, kProtoTips.data());
        p >= 0) {
        protocol_decoder_ = p;
    }
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

    DecodeCache key{};
    key.source = &events;
    key.count = events.size();
    if (!events.empty()) {
        key.first_seq = events.front().sequence;
        key.last_seq = events.back().sequence;
        key.last_ps = events.back().time_ps;
    }
    key.protocol = protocol_decoder_;
    key.uart_net = workspace_cfg_.uart_rx_net;
    key.uart_baud = workspace_cfg_.uart_baud;
    if (key != decode_key_) {
        decode_key_ = key;
        if (protocol_decoder_ == 0) {
            decoded_ = trace::decode_spi(events);
        } else if (protocol_decoder_ == 1) {
            decoded_ = trace::decode_i2c(events);
        } else {
            const uint64_t bit_ps = 1'000'000'000'000ULL / std::max<uint64_t>(1u, workspace_cfg_.uart_baud);
            decoded_ = trace::decode_uart(events, trace::UartDecodeConfig{workspace_cfg_.uart_rx_net, bit_ps, 0u});
        }
    }

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    if (decoded_.empty()) {
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::PushTextWrapPos(0.0f);
        ImGui::Text("No %s traffic in this recording yet. Run the design while its pins are active.",
                    kProtoNames[static_cast<std::size_t>(std::clamp(protocol_decoder_, 0, 2))]);
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
        return;
    }
    constexpr std::size_t kMaxRows = 64u;
    if (decoded_.size() > kMaxRows) {
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Newest %zu of %zu events", kMaxRows, decoded_.size());
    } else {
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%zu event%s, newest first", decoded_.size(),
                           decoded_.size() == 1u ? "" : "s");
    }
    const float tbl_h = std::max(ui_ctx_.px(240.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(8.0f));
    if (ImGui::BeginTable("##DecTable", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH, ImVec2(0.0f, tbl_h))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, ui_ctx_.px(104.0f));
        ImGui::TableSetupColumn("What happened", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        const std::size_t n = std::min(decoded_.size(), kMaxRows);
        for (std::size_t i = 0; i < n; ++i) {
            const auto& a = decoded_[decoded_.size() - 1u - i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn();
            const std::string t_str = format_time_ps(a.start_time_ps);
            ImGui::TextUnformatted(t_str.c_str());
            ImGui::TableNextColumn();
            const bool error = is_decode_error(a.kind);
            ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(error ? t.fault : t.text_primary));
            ImGui::TextWrapped("%s", decode_event_text(a).c_str());
            ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
    ImGui::PopFont();
}

void Bench3dApp::draw_tab_faults_ws() {
    const ThemeTokens& t = *ui_ctx_.theme;

    ui::section_label(ui_ctx_, "Break a signal on purpose", false);
    ui::begin_studio_card(ui_ctx_, "##CardFaults", 12.0f);
    const float fw = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
    const bool is_live = live();
    // Demo injects into the synthesized Pmod pins (the same model the 3D beads / pin menu use).
    const bool can_inject = is_live || opts_.demo_mode;
    const auto field_name = [&](const char* name) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", name);
        ImGui::PopFont();
    };
    field_name("Signal");
    ui::studio_combo(
        ui_ctx_, "##FaultNet", fault_net_, kCanonicalNetItems, static_cast<int>(std::size(kCanonicalNetItems)),
        fw, "The signal to break", !can_inject, 30.0f);
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
    static constexpr const char* kFaultKinds[] = {
        "None", "Stuck at 0", "Stuck at 1", "Unknown (X)", "Not connected (Z)", "Inverted"
    };
    field_name("Fault");
    ui::studio_combo(
        ui_ctx_, "##FaultKind", fault_kind_, kFaultKinds, static_cast<int>(std::size(kFaultKinds)),
        fw, "How it is broken", !can_inject, 30.0f);
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));

    if (ui::pill_button(ui_ctx_, "##FaultInj", "Break it", false, std::nullopt, can_inject, !can_inject,
                        opts_.demo_mode ? "Apply this fault to a demo Pmod pin"
                                        : "Apply this fault to the running design", 30.0f)) {
        if (opts_.demo_mode) {
            const auto kind = static_cast<FaultKind>(fault_kind_);
            if (kind == FaultKind::none) {
                clear_pin_fault(static_cast<uint32_t>(fault_net_));
            } else {
                inject_pin_fault(static_cast<uint32_t>(fault_net_), kind);
            }
        } else if (!controls_.command(pack_fault_inject({
                static_cast<uint32_t>(fault_net_),
                static_cast<FaultKind>(fault_kind_),
                0xFFFFFFFFFFFFFFFFULL}))) {
            status_message_ = "Command queue full: fault inject dropped; retry";
            status_is_error_ = true;
            show_toast(status_message_, true);
        }
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
    if (ui::pill_button(ui_ctx_, "##FaultClr", "Repair all", false, ui::IconId::Clear, false, !can_inject, "Remove every fault", 30.0f)) {
        if (opts_.demo_mode) {
            for (std::size_t i = 0u; i < demo_pmod_faults_.size(); ++i) {
                if (demo_pmod_faults_[i] != ipc::PmodPinFault::kNone) {
                    clear_pin_fault(ipc::kPmodBaseNetId + static_cast<uint32_t>(i));
                }
            }
        } else if (!controls_.command(pack_fault_clear(0xFFFFFFFFu))) {
            status_message_ = "Command queue full: fault clear dropped; retry";
            status_is_error_ = true;
            show_toast(status_message_, true);
        }
    }

    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
    bool demo_fault_listed = false;
    if (opts_.demo_mode) {
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
        for (std::size_t i = 0u; i < demo_pmod_faults_.size(); ++i) {
            if (demo_pmod_faults_[i] != ipc::PmodPinFault::kNone) {
                const uint32_t nid = ipc::kPmodBaseNetId + static_cast<uint32_t>(i);
                const PmodPinMeta* pm = find_pmod_pin_meta(nid);
                ImGui::BulletText("Net %u (%s): %s", nid, pm != nullptr ? pm->name : "Pmod",
                                  pmod_fault_label(static_cast<uint8_t>(demo_pmod_faults_[i])));
                demo_fault_listed = true;
            }
        }
        ImGui::PopFont();
    }
    if (opts_.demo_mode) {
        if (!demo_fault_listed) {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Nothing is broken. In the demo, only Pmod pins react.");
            ImGui::PopFont();
        }
    } else if (analyzer_status_.active_fault_mask != 0u) {
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
        for (uint32_t i = 0u; i < ipc::analyzer_max_nets; ++i) {
            if (analyzer_status_.active_fault_mask & (1ULL << i)) {
                const auto k = static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]);
                const auto nm = trace::analyzer_net_name(i);
                ImGui::BulletText("Net %u (%.*s): %s", i, static_cast<int>(nm.size()), nm.data(), fault_kind_name(k).data());
            }
        }
        ImGui::PopFont();
    } else {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), is_live ? "Nothing is broken." : "Open a project to try faults on your design.");
        ImGui::PopFont();
    }
    ui::end_studio_card(ui_ctx_);

    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
    ui::section_label(ui_ctx_, "Saved setup", false);
    ui::begin_studio_card(ui_ctx_, "##CardWs", 12.0f);
    const float wsw = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
    ImGui::SetNextItemWidth(wsw);
    ImGui::InputText("##WsPath", workspace_path_buf_, sizeof(workspace_path_buf_));
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
    if (ui::pill_button(ui_ctx_, "##WsSave", "Save", false, std::nullopt, false, false, "Save switches, trigger, camera, layout, probes and Pmod cards to this file", 30.0f)) {
        save_workspace_file(workspace_path_buf_);
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
    if (ui::pill_button(ui_ctx_, "##WsLoad", "Load", false, std::nullopt, false, false, "Restore the setup from this file", 30.0f)) {
        (void)apply_workspace_file(workspace_path_buf_, false);
    }
    if (!workspace_status_.empty()) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", workspace_status_.c_str());
        ImGui::PopFont();
    }
    ui::end_studio_card(ui_ctx_);
}

void Bench3dApp::draw_command_palette(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float mw = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(490.0f), win_w - ui_ctx_.px(40.0f)));
    const float mh = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(410.0f), win_h - ui_ctx_.px(80.0f)));
    const ImVec2 mpos(std::max(0.0f, (win_w - mw) * 0.5f), std::max(ui_ctx_.px(56.0f), (win_h - mh) * 0.24f));

    // Subtle dimmed scrim + soft modal shadow behind the centered command palette
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, t.is_dark ? 0.44f : 0.24f));
    ImGui::Begin(
        "##PaletteScrim", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing);
    if (ImDrawList* sdl = ImGui::GetWindowDrawList()) {
        ui::draw_soft_shadow(
            sdl,
            mpos,
            ImVec2(mpos.x + mw, mpos.y + mh),
            ui_ctx_.px(12.0f),
            t.shadow_color,
            ui_ctx_.px(22.0f),
            ui_ctx_.px(6.0f));
    }
    if (ImGui::InvisibleButton("##ScrimDismiss", ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)))) {
        palette_open_ = false;
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);

    if (!palette_open_) {
        return;
    }

    ImGui::SetNextWindowPos(mpos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(mw, mh), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(12.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
    ImGui::Begin(
        "##CommandPalette", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

    if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
        palette_open_ = false;
    }

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 sp = ImGui::GetCursorScreenPos();
    ui::draw_vector_icon(
        dl,
        ui::IconId::Search,
        ImVec2(sp.x + ui_ctx_.px(10.0f), sp.y + ui_ctx_.px(15.0f)),
        ui_ctx_.px(15.0f),
        ui::to_imu32(t.accent_primary));
    ImGui::SetCursorScreenPos(ImVec2(sp.x + ui_ctx_.px(28.0f), sp.y));
    if (palette_focus_input_) {
        ImGui::SetKeyboardFocusHere();
        palette_focus_input_ = false;
    }
    ImGui::SetNextItemWidth(mw - ui_ctx_.px(56.0f));
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
    const bool query_edited = ImGui::InputTextWithHint(
        "##PalQuery",
        "What do you want to do?",
        palette_query_,
        sizeof(palette_query_));
    ImGui::PopFont();
    if (query_edited) {
        palette_sel_ = 0;
    }

    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
    const ImVec2 div_p = ImGui::GetCursorScreenPos();
    ui::crisp_hline(dl, ui_ctx_, mpos.x + ui_ctx_.px(12.0f), mpos.x + mw - ui_ctx_.px(12.0f), div_p.y, ui::to_imu32(t.hairline));
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

    struct CmdItem {
        const char* category;
        const char* label;
        const char* shortcut;
        int action_id;
    };
    // Keycaps come straight from the canonical keymap so the palette can never drift from it.
    static const std::array<CmdItem, 40> kCommands{{
        {"Project", "Open a project", shortcut_keycap(ShortcutAction::OpenProject), 38},
        {"Project", "Rebuild the open project", shortcut_keycap(ShortcutAction::RebuildProject), 39},
        {"Workspace", "Bench \xC2\xB7 board only",                   shortcut_keycap(ShortcutAction::WorkspaceBench), 21},
        {"Workspace", "Scope \xC2\xB7 board + logic analyzer",       shortcut_keycap(ShortcutAction::WorkspaceScope), 22},
        {"Workspace", "Video \xC2\xB7 board + VGA monitor",          shortcut_keycap(ShortcutAction::WorkspaceVideo), 23},
        {"Simulation", "Run or pause",                                  shortcut_keycap(ShortcutAction::RunPause),       14},
        {"Simulation", "Step",                                         shortcut_keycap(ShortcutAction::Step),           15},
        {"Simulation", "Reset",                                        shortcut_keycap(ShortcutAction::Reset),          16},
        {"Simulation", "Switch between real time and Turbo",        "",                                              20},
        {"Simulation", "Slow motion 0.5 Hz (watch a counter)",   "",                                              31},
        {"Simulation", "Slow motion 2 Hz",                             "",                                              32},
        {"Simulation", "Slow motion 10 Hz",                            "",                                              33},
        {"Simulation", "Slow motion 100 Hz",                           "",                                              34},
        {"Camera", "Fit board in view",                            shortcut_keycap(ShortcutAction::FitBoard),       24},
        {"Camera", "Three-quarter view",                                     shortcut_keycap(ShortcutAction::CameraHero),     0},
        {"Camera", "Top view",                                     shortcut_keycap(ShortcutAction::CameraTop),      1},
        {"Camera", "Switches and OLED",                                   shortcut_keycap(ShortcutAction::CameraIo),       2},
        {"Camera", "Pmod edge",                                    shortcut_keycap(ShortcutAction::CameraPmod),     3},
        {"Camera", "Ports edge",                                    shortcut_keycap(ShortcutAction::CameraPorts),    4},
        {"Camera", "Perspective on/off",                          shortcut_keycap(ShortcutAction::ToggleOrtho),    5},
        {"Lighting", "Studio lighting",                              "",                                              6},
        {"Lighting", "Bright lighting",                              "",                                              7},
        {"Lighting", "Dramatic lighting",                            "",                                              8},
        {"Appearance", "Dark theme",                       "",                                              9},
        {"Appearance", "Larger text", shortcut_keycap(ShortcutAction::TextLarger), 35},
        {"Appearance", "Smaller text", shortcut_keycap(ShortcutAction::TextSmaller), 36},
        {"Appearance", "Default text size", shortcut_keycap(ShortcutAction::TextReset), 37},
        {"Appearance", "Light theme",                        "",                                              10},
        {"Panels",      "Show or hide the logic analyzer",                        "",                                              11},
        {"Panels",      "Show or hide the Inspector",                             shortcut_keycap(ShortcutAction::ToggleInspector), 12},
        {"Panels",      "Show or hide the VGA monitor",                           "",                                              19},
        {"Panels",      "Keyboard shortcuts",                    shortcut_keycap(ShortcutAction::Help),           25},
        {"Logic analyzer", "Freeze or resume capture",                      shortcut_keycap(ShortcutAction::FreezeAnalyzer), 26},
        {"Logic analyzer", "Arm or disarm the trigger",                         shortcut_keycap(ShortcutAction::ArmTrigger),     27},
        {"Logic analyzer", "Fit waveform",                                 shortcut_keycap(ShortcutAction::FitWaveform),    28},
        {"Overlays", "Show frame rate and render details",                         shortcut_keycap(ShortcutAction::TelemetryHud),   13},
        {"Overlays", "Show or hide pin overlays",                          "",                                              18},
        {"Overlays", "Pin labels: off, bound, all",  shortcut_keycap(ShortcutAction::ArPinLabels),    30},
        {"Export", "Save a picture of the board (.png)",            "",                                              17},
        {"Panels",      "Pop out or dock the VGA monitor",                   "",                                              29},
    }};

    struct MatchedCmd {
        const CmdItem* item;
        int score;
        std::size_t order;
    };
    std::vector<MatchedCmd> matches;
    matches.reserve(kCommands.size());
    const std::string_view q(palette_query_);
    for (std::size_t i = 0; i < kCommands.size(); ++i) {
        std::string combined = std::string(kCommands[i].category) + " " + kCommands[i].label;
        if (const auto sc = fuzzy_match_score(combined, q)) {
            matches.push_back({&kCommands[i], *sc, i});
        }
    }
    if (!q.empty()) {
        std::stable_sort(matches.begin(), matches.end(), [](const MatchedCmd& a, const MatchedCmd& b) {
            if (a.score != b.score) {
                return a.score > b.score;
            }
            return a.order < b.order;
        });
    }

    bool palette_key_nav = false;
    if (!matches.empty()) {
        const int n_matches = static_cast<int>(matches.size());
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
            palette_sel_ = (palette_sel_ + 1) % n_matches;
            palette_key_nav = true;
        } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
            palette_sel_ = (palette_sel_ + n_matches - 1) % n_matches;
            palette_key_nav = true;
        }
        palette_sel_ = std::clamp(palette_sel_, 0, n_matches - 1);
    } else {
        palette_sel_ = 0;
    }

    auto run_cmd = [&](int id) {
        switch (id) {
        case 0: select_preset(static_cast<int>(CameraPreset::IsometricDesk)); break;
        case 1: select_preset(static_cast<int>(CameraPreset::TopDown)); break;
        case 2: select_preset(static_cast<int>(CameraPreset::OledIoCloseUp)); break;
        case 3: select_preset(static_cast<int>(CameraPreset::PmodEdge)); break;
        case 4: select_preset(static_cast<int>(CameraPreset::EthernetPorts)); break;
        case 5:
            scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
            if (auto_frame_) {
                request_board_fit(false);
            }
            external_dirty_ = true;
            break;
        case 6: set_lighting_rig(LightingRig::Studio); break;
        case 7: set_lighting_rig(LightingRig::KeyShot); break;
        case 8: set_lighting_rig(LightingRig::DarkLab); break;
        case 9: set_theme(ThemeId::ObsidianStudio); break;
        case 10: set_theme(ThemeId::PrecisionLab); break;
        case 11:
            // Same path as the top-bar menu: the workspace mode owns the bottom pane / VGA split.
            set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Bench : WorkspaceMode::Scope);
            break;
        case 12: layout_.right_open = !layout_.right_open; external_dirty_ = true; break;
        case 13: show_telemetry_ = !show_telemetry_; external_dirty_ = true; break;
        case 14: trigger_run_pause(); break;
        case 15: trigger_step(); break;
        case 16: trigger_reset(); break;
        case 17: export_viewport_screenshot(); break;
        case 18: show_pin_overlays_ = !show_pin_overlays_; external_dirty_ = true; break;
        case 19: toggle_vga_monitor(); break;
        case 20: toggle_pl_pacing(); break;
        case 21: set_workspace_mode(WorkspaceMode::Bench); break;
        case 22: set_workspace_mode(WorkspaceMode::Scope); break;
        case 23: set_workspace_mode(WorkspaceMode::Video); break;
        case 24: fit_board_to_view(); break;
        case 25: palette_open_ = false; toggle_help_overlay(); return;
        case 26: set_analyzer_paused(!analyzer_paused_); external_dirty_ = true; break;
        case 27: trigger_arm_or_disarm(); break;
        case 28: fit_waveform_requested_ = true; external_dirty_ = true; break;
        case 30: cycle_ar_pin_mode(); break;
        case 31: set_speed_mode(SpeedMode::Slow0_5Hz); break;
        case 32: set_speed_mode(SpeedMode::Slow2Hz); break;
        case 33: set_speed_mode(SpeedMode::Slow10Hz); break;
        case 34: set_speed_mode(SpeedMode::Slow100Hz); break;
        case 35: set_text_zoom(step_user_zoom(text_zoom_, 1)); break;
        case 36: set_text_zoom(step_user_zoom(text_zoom_, -1)); break;
        case 37: set_text_zoom(1.0f); break;
        case 38: open_project_sheet(); return;
        case 39: palette_open_ = false; rebuild_project(); return;
        case 29:
            if (layout_.vga_popped_out) {
                layout_.vga_popped_out = false;
                set_workspace_mode(WorkspaceMode::Video);
            } else {
                // Float the monitor and leave the Video split (same as the docked "Pop out").
                layout_.vga_popped_out = true;
                set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench);
                vga_.open = true;
                external_dirty_ = true;
            }
            break;
        default: break;
        }
        palette_open_ = false;
    };

    int trigger_action = -1;
    if (!matches.empty() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
        trigger_action = matches[static_cast<std::size_t>(palette_sel_)].item->action_id;
    }

    const float list_h = std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(24.0f));
    if (ImGui::BeginChild("##PalList", ImVec2(0.0f, list_h), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
        ImDrawList* ldl = ImGui::GetWindowDrawList();
        const float row_w = std::max(ui_ctx_.px(120.0f), ImGui::GetContentRegionAvail().x);
        const float row_h = ui_ctx_.px(34.0f);
        std::string_view last_cat;

        if (matches.empty()) {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
            ImGui::TextColored(ui::to_imvec4(t.text_muted), "No command matches. Try a shorter word.");
            ImGui::PopFont();
        }

        for (std::size_t idx = 0; idx < matches.size(); ++idx) {
            const CmdItem& cmd = *matches[idx].item;
            if (q.empty() && last_cat != cmd.category) {
                last_cat = cmd.category;
                ui::section_label(ui_ctx_, cmd.category, idx > 0u);
            }

            const ImVec2 rp0 = ImGui::GetCursorScreenPos();
            const ImVec2 rp1(rp0.x + row_w, rp0.y + row_h);
            ImGui::PushID(cmd.action_id);
            const bool clicked = ImGui::InvisibleButton("##PalRow", ImVec2(row_w, row_h));
            const bool row_hovered = ImGui::IsItemHovered();
            ImGui::PopID();

            const ImVec2 md = ImGui::GetIO().MouseDelta;
            const bool pointer_moved = (std::abs(md.x) > 0.5f || std::abs(md.y) > 0.5f);
            if (row_hovered) {
                if (pointer_moved || clicked) {
                    palette_sel_ = static_cast<int>(idx);
                }
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            const bool is_selected = (static_cast<int>(idx) == palette_sel_);
            if (is_selected && palette_key_nav) {
                ImGui::SetScrollHereY(0.5f);
            }
            if (is_selected) {
                ldl->AddRectFilled(rp0, rp1, ui::to_imu32(t.surface3), ui_ctx_.px(6.5f));
                ldl->AddRectFilled(
                    ImVec2(rp0.x + ui_ctx_.px(2.0f), rp0.y + ui_ctx_.px(7.0f)),
                    ImVec2(rp0.x + ui_ctx_.px(4.5f), rp1.y - ui_ctx_.px(7.0f)),
                    ui::to_imu32(t.accent_primary),
                    ui_ctx_.px(2.0f));
            }

            float tx = rp0.x + ui_ctx_.px(12.0f);
            if (!q.empty()) {
                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(12));
                const ImVec2 csz = ImGui::CalcTextSize(cmd.category);
                const float cw = csz.x + ui_ctx_.px(10.0f);
                const float ch = csz.y + ui_ctx_.px(4.0f);
                const ImVec2 cp0(tx, rp0.y + (row_h - ch) * 0.5f);
                ldl->AddRectFilled(cp0, ImVec2(cp0.x + cw, cp0.y + ch), ui::to_imu32(t.surface2), ui_ctx_.px(4.0f));
                ldl->AddText(
                    ImVec2(std::round(cp0.x + ui_ctx_.px(5.0f)), std::round(cp0.y + (ch - csz.y) * 0.5f)),
                    ui::to_imu32(t.text_secondary),
                    cmd.category);
                ImGui::PopFont();
                tx += cw + ui_ctx_.px(8.0f);
            }

            ImGui::PushFont(is_selected && fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            const ImVec2 lsz = ImGui::CalcTextSize(cmd.label);
            ldl->AddText(
                ImVec2(std::round(tx), std::round(rp0.y + (row_h - lsz.y) * 0.5f)),
                ui::to_imu32(is_selected ? t.text_primary : t.text_secondary),
                cmd.label);
            ImGui::PopFont();

            if (cmd.shortcut[0] != '\0') {
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                const ImVec2 ksz = ImGui::CalcTextSize(cmd.shortcut);
                const float kw = ksz.x + ui_ctx_.px(10.0f);
                const float kh = ksz.y + ui_ctx_.px(4.0f);
                const ImVec2 kp0(rp1.x - kw - ui_ctx_.px(8.0f), rp0.y + (row_h - kh) * 0.5f);
                ui::crisp_frame(
                    ldl, ui_ctx_, kp0, ImVec2(kp0.x + kw, kp0.y + kh),
                    ui::to_imu32(t.surface2), ui::to_imu32(t.border), ui_ctx_.px(4.0f));
                ldl->AddText(
                    ImVec2(std::round(kp0.x + ui_ctx_.px(5.0f)), std::round(kp0.y + (kh - ksz.y) * 0.5f)),
                    ui::to_imu32(t.text_secondary),
                    cmd.shortcut);
                ImGui::PopFont();
            }

            if (clicked) {
                trigger_action = cmd.action_id;
            }
        }
    }
    ImGui::EndChild();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    ImGui::TextColored(ui::to_imvec4(t.text_secondary), "\xE2\x86\x91 \xE2\x86\x93 to move  \xC2\xB7  Enter to run  \xC2\xB7  Esc to close");
    ImGui::PopFont();

    if (trigger_action >= 0) {
        run_cmd(trigger_action);
    }

    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

} // namespace vzlab::bench3d_app

#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/scope_truth.hpp"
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

namespace {

bool is_decode_error(trace::DecodeEventKind k) noexcept {
    using K = trace::DecodeEventKind;
    return k == K::spi_error || k == K::i2c_error || k == K::uart_framing_error || k == K::uart_unknown_error;
}

std::string decode_event_text(const trace::DecodeAnnotation& a) {
    using K = trace::DecodeEventKind;
    switch (a.kind) {
    case K::spi_frame_start:    return "Transfer starts (chip select low)";
    case K::spi_frame_end:      return "Transfer ends (chip select high)";
    case K::i2c_start:          return "Start";
    case K::i2c_repeated_start: return "Repeated start";
    case K::i2c_ack:            return "Acknowledged (ACK)";
    case K::i2c_nack:           return "Not acknowledged (NACK)";
    case K::i2c_stop:           return "Stop";
    case K::uart_start_bit:     return "Start bit";
    case K::uart_stop_bit:      return "Stop bit";
    default:                    return a.label;
    }
}

} // namespace

void Bench3dApp::draw_right_drawer(const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ui::ScopedWindow win("##RightInspector", ImVec2(r.x, r.y), ImVec2(r.w, r.h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings,
        ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(12.0f)), 0.0f, -1.0f, t.chrome);
    ImDrawList* rdl = ImGui::GetWindowDrawList();
    ui::crisp_vline(rdl, ui_ctx_, r.x, r.y, r.y + r.h, ui::to_imu32(t.hairline));

    static constexpr std::array<const char*, 4> kTabs{"Board", "Pmod", "Protocols", "Faults"};
    static constexpr std::array<const char*, 4> kTips{
        "Board I/O, Push Buttons & Telemetry", "Pmod OLED Display & ADXL345 Tilt Sensor",
        "Live SPI, I2C & UART Protocol Decoders", "Pin Fault Injection & Workspace Presets"};
    const float aw = ImGui::GetContentRegionAvail().x;
    float tpad = 12.0f;
    while (tpad > 4.0f && ui::studio_segments_width(ui_ctx_, kTabs.data(), 4, tpad) > aw) tpad -= 1.0f;
    const ImVec2 tp = ImGui::GetCursorScreenPos();
    const float th = ui_ctx_.px(36.0f);
    ImGui::SetCursorScreenPos(ImVec2(tp.x - ui_ctx_.px(tpad), tp.y));
    if (const int c = ui::studio_segments(ui_ctx_, "##RightTabs", kTabs.data(), 4, active_right_tab_,
                                          ui::SegStyle::Underline, tp.y - ui_ctx_.px(4.0f), tp.y + th, ui_ctx_.px(2.0f), tpad, kTips.data()); c >= 0) {
        active_right_tab_ = c;
    }
    ui::crisp_hline(rdl, ui_ctx_, r.x, r.x + r.w, tp.y + th, ui::to_imu32(t.hairline));
    ImGui::SetCursorScreenPos(ImVec2(tp.x, tp.y + th + ui_ctx_.px(8.0f)));

    static constexpr std::array<const char*, 4> kIds{"##InspTabOverview", "##InspTabPmod", "##InspTabProtocols", "##InspTabFaults"};
    const int tab = std::clamp(active_right_tab_, 0, 3);
    if (ImGui::BeginChild(kIds[static_cast<std::size_t>(tab)], ImVec2(0, 0), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
        if (tab == 0) draw_tab_inspector(sin);
        else if (tab == 1) draw_tab_pmod();
        else if (tab == 2) draw_tab_decoders();
        else draw_tab_faults_ws();
    }
    ImGui::EndChild();
}

void Bench3dApp::draw_inspector_board_io(const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::section_label(ui_ctx_, "Switches and LEDs");
    {
        ui::ScopedCard card(ui_ctx_, "##CardBoardIo");
        static constexpr std::array<const char*, 8> kSwP{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
        static constexpr std::array<const char*, 8> kLdP{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};
        const bool led_flt = (sin.fault_mask_64 & (1ULL << 18u)) != 0u;
        const float gw = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width);
        const bool two = gw < 8.0f * ui_ctx_.px(31.0f);
        const int cpr = two ? 4 : 8;
        const float cw = gw / static_cast<float>(cpr), rh = ui_ctx_.px(116.0f), rg = ui_ctx_.px(10.0f);
        const ImVec2 org = ImGui::GetCursorScreenPos();
        if (two) ui::crisp_hline(dl, ui_ctx_, org.x, org.x + gw, std::round(org.y + rh + rg * 0.5f), ui::to_imu32(t.hairline));
        for (int idx = 0; idx < 8; ++idx) {
            const int b = 7 - idx;
            const auto bi = static_cast<std::size_t>(b);
            const float cx = org.x + static_cast<float>(idx % cpr) * cw, yl = org.y + static_cast<float>(idx / cpr) * (rh + rg);
            const bool ix = ((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & (1u << b)) != 0u;
            const bool iz = ((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & (1u << b)) != 0u;
            const bool iflt = sin.has_visual_state ? ((sin.led_fault_mask & (1u << b)) != 0u) : led_flt;
            const float pwm = sin.has_visual_state ? std::clamp(sin.led_duty[bi], 0.0f, 1.0f) : -1.0f;
            const bool lon = sin.has_visual_state ? (pwm > 0.01f) : (((sin.leds_val >> b) & 1u) != 0u);
            const bool son = ((sin.switches_val >> b) & 1u) != 0u;

            char ll[8], sl[8], sid[16], lsb[16], tip[112];
            std::snprintf(ll, sizeof(ll), "LD%d", b); std::snprintf(sl, sizeof(sl), "SW%d", b); std::snprintf(sid, sizeof(sid), "##VSw%d", b);
            if (ix) std::snprintf(lsb, sizeof(lsb), "X");
            else if (iz) std::snprintf(lsb, sizeof(lsb), "Z");
            else if (sin.has_visual_state) { const int p = static_cast<int>(std::lround(pwm * 100.0f)); if (p <= 0) std::snprintf(lsb, sizeof(lsb), "OFF"); else std::snprintf(lsb, sizeof(lsb), "%d%%", p); }
            else std::snprintf(lsb, sizeof(lsb), "%s", lon ? "ON" : "OFF");
            std::snprintf(tip, sizeof(tip), "SW%d \xC2\xB7 pin %s \xC2\xB7 click to toggle\nLD%d \xC2\xB7 pin %s (%s)", b, kSwP[bi], b, kLdP[bi], lsb);

            ImGui::SetCursorScreenPos(ImVec2(cx, yl)); ui::led_lamp(ui_ctx_, ll, lon, ix, iz, iflt, cw, tip, pwm);
            ImGui::SetCursorScreenPos(ImVec2(cx, yl + ui_ctx_.px(42.0f)));
            if (ui::vertical_slide_switch(ui_ctx_, sid, son, cw, tip)) toggle_switch(static_cast<unsigned>(b));
            { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12)); dl->AddText(ImVec2(std::round(cx + (cw - ImGui::CalcTextSize(sl).x) * 0.5f), std::round(yl + ui_ctx_.px(80.0f))), ui::to_imu32(son ? t.text_primary : t.text_secondary), sl); }
            const float bw = std::min(cw - ui_ctx_.px(3.0f), ui_ctx_.px(34.0f));
            ImGui::SetCursorScreenPos(ImVec2(std::round(cx + (cw - bw) * 0.5f), std::round(yl + ui_ctx_.px(97.0f))));
            ui::pin_badge(ui_ctx_, kSwP[bi], bw);
        }
        ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + (two ? rh * 2.0f + rg : rh))); ImGui::Dummy(ImVec2(gw, 0.0f));
    }

    ui::section_label(ui_ctx_, "Push buttons");
    {
        ui::ScopedCard card(ui_ctx_, "##CardButtons");
        const float pw = ui_ctx_.card.width, ds = ui_ctx_.px(36.0f), dg = ui_ctx_.px(6.0f), st = ds + dg;
        const ImVec2 org = ImGui::GetCursorScreenPos();
        struct DBtn { unsigned b; const char* id; const char* lbl; const char* tip; float ox, oy; };
        static constexpr std::array<DBtn, 5> kBtns{{
            {4u, "##DpU", "\xE2\x86\x91", "BTNU \xC2\xB7 pin T18 \xC2\xB7 Hold to press (\xE2\x86\x91) \xC2\xB7 Shift+Click latches", 1, 0},
            {2u, "##DpL", "\xE2\x86\x90", "BTNL \xC2\xB7 pin N15 \xC2\xB7 Hold to press (\xE2\x86\x90) \xC2\xB7 Shift+Click latches", 0, 1},
            {0u, "##DpC", "\xE2\x86\xB5", "BTNC \xC2\xB7 pin P16 \xC2\xB7 Hold to press (Enter) \xC2\xB7 Shift+Click latches", 1, 1},
            {3u, "##DpR", "\xE2\x86\x92", "BTNR \xC2\xB7 pin R18 \xC2\xB7 Hold to press (\xE2\x86\x92) \xC2\xB7 Shift+Click latches", 2, 1},
            {1u, "##DpD", "\xE2\x86\x93", "BTND \xC2\xB7 pin R16 \xC2\xB7 Hold to press (\xE2\x86\x93) \xC2\xB7 Shift+Click latches", 1, 2},
        }};
        for (const auto& k : kBtns) { ImGui::SetCursorScreenPos(ImVec2(org.x + k.ox * st, org.y + k.oy * st)); draw_panel_button(k.b, k.id, k.lbl, k.tip, sin, 36.0f, 36.0f, 16); }
        const float dtot = ds * 3.0f + dg * 2.0f;
        float bh = dtot;
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
            const float lh = ImGui::GetTextLineHeight() + ui_ctx_.px(4.0f);
            static constexpr std::array<const char*, 3> kLns{"Click & hold = press", "Shift+Click = latch", "Click again = release"};
            float tw = 0.0f; for (const char* l : kLns) tw = std::max(tw, ImGui::CalcTextSize(l).x);
            const bool side = dtot + ui_ctx_.px(16.0f) + tw <= pw + 0.5f;
            const float lx = side ? org.x + dtot + ui_ctx_.px(16.0f) : org.x;
            float ly = side ? org.y + std::max(0.0f, (dtot - lh * 3.0f) * 0.5f) : org.y + dtot + ui_ctx_.px(10.0f);
            for (const char* l : kLns) { dl->AddText(ImVec2(std::round(lx), std::round(ly)), ui::to_imu32(t.text_secondary), l); ly += lh; }
            if (!side) bh = ly - org.y;
        }
        ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + bh)); ImGui::Dummy(ImVec2(pw, 0.0f));
    }
}

void Bench3dApp::draw_tab_inspector(const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    if (!rtl_bindings_.unbound_inputs().empty()) {
        ui::section_label(ui_ctx_, "Inputs without a pin", false);
        const auto& ub = rtl_bindings_.unbound_inputs();
        std::string names;
        for (std::size_t i = 0; i < std::min<std::size_t>(ub.size(), 8u); ++i) names += (i ? ", " : "") + ub[i];
        if (ub.size() > 8u) names += " and " + std::to_string(ub.size() - 8u) + " more";
        ImGui::PushTextWrapPos(0.0f);
        { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(13)); ImGui::TextColored(ui::to_imvec4(t.warn), "%s", names.c_str()); }
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s",
                               rtl_bindings_.dead_clock().empty()
                                   ? "These stay at 0. Give them a PACKAGE_PIN in your .xdc file."
                                   : "These stay at 0, and one is your clock, so nothing moves. Put the clock on pin Y9 in an .xdc file next to your code, or name it clk.");
        }
        ImGui::PopTextWrapPos();
    }

    ui::section_label(ui_ctx_, "Selected part", !rtl_bindings_.unbound_inputs().empty());
    {
        ui::ScopedCard card(ui_ctx_, "##CardSelection");
        const auto& sel = scene_.selected();
        if (!sel) {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(14));
            ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
            ImGui::TextWrapped("Click any component or Pmod pin on the 3D board to inspect.");
            ImGui::PopStyleColor();
        } else if (sel->kind == PickHit::Kind::PmodCard) {
            const char* pn = pmod_port_name(sel->card_port);
            if (sel->card_part_id == kPmodCardPartIdOled) {
                ui::pin_badge(ui_ctx_, pn); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); ImGui::TextUnformatted("Pmod OLED (SSD1306)"); }
                const bool on = opts_.demo_mode ? (pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on) : (has_live_pmod_oled_ && live_pmod_oled_.display_on);
                const unsigned con = opts_.demo_mode ? pmod_oled_demo_.contrast : (has_live_pmod_oled_ ? live_pmod_oled_.contrast : 0u);
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::TextColored(ui::to_imvec4(t.text_secondary), "128x32 SPI \xC2\xB7 %s \xC2\xB7 Contrast %u", on ? "ON" : "OFF", con);
            } else if (sel->card_part_id == kPmodCardPartIdAcl) {
                ui::pin_badge(ui_ctx_, pn); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); ImGui::TextUnformatted("Pmod ACL (accelerometer)"); }
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0 \xC2\xB7 Drag LMB to tilt",
                                   static_cast<double>(pmod_cards_.acl_pitch_deg), static_cast<double>(pmod_cards_.acl_roll_deg));
            } else if (sel->card_part_id == kPmodCardPartIdSsd) {
                char sb[24];
                if (pmod_cards_.ssd_dual_port >= 0) std::snprintf(sb, sizeof(sb), "%s+%s", pn, pmod_port_name(pmod_cards_.ssd_dual_port));
                else std::snprintf(sb, sizeof(sb), "%s", pn);
                ui::pin_badge(ui_ctx_, sb); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); ImGui::TextUnformatted("Pmod SSD (two digits)"); }
                const bool lm = has_live_pmod_ssd_ && pmod_ssd_live_ports_match(pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port, live_pmod_ssd_);
                const uint8_t m0 = opts_.demo_mode ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu) : (lm ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
                const uint8_t m1 = opts_.demo_mode ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu) : (lm ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Digits [%c%c] \xC2\xB7 Mask 0x%02X / 0x%02X", ssd_decode_seg_char(m1), ssd_decode_seg_char(m0), m1, m0);
            }
        } else if (sel->kind == PickHit::Kind::PmodPin) {
            const uint32_t nid = sel->id;
            const auto* meta = find_pmod_pin_meta(nid);
            const bool pv_ok = sin.has_pmod_visual && nid >= kPmodBaseNetId && nid < kPmodBaseNetId + kPmodPinCount;
            const PmodPinVisual pv = pv_ok ? sin.pmod_pins[nid - kPmodBaseNetId] : PmodPinVisual{};
            const uint8_t aflt = pv_ok ? pv.fault : (live() && (analyzer_status_.active_fault_mask & (1ULL << nid)) ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[nid])) : static_cast<uint8_t>(PmodPinFault::kNone));
            const bool probed = is_pmod_net_probed(nid), can_flt = opts_.demo_mode || live();
            char badge[24];
            if (meta) std::snprintf(badge, sizeof(badge), "%s \xC2\xB7 %s", meta->name, meta->ball);
            else std::snprintf(badge, sizeof(badge), "Net %u", nid);
            ui::pin_badge(ui_ctx_, badge); ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); ImGui::Text("%s", meta ? meta->role : "Pmod Signal Pin"); }
            {
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                if (pv_ok) ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Net %u \xC2\xB7 %s \xC2\xB7 %s%s%s", nid, pmod_level_label(pv.level), pmod_dir_label(pv.direction), aflt ? " \xC2\xB7 Fault: " : "", aflt ? pmod_fault_label(aflt) : "");
                else ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Net %u \xC2\xB7 %s%s%s", nid, pmod_unavailable_label(), aflt ? " \xC2\xB7 Fault: " : "", aflt ? pmod_fault_label(aflt) : "");
            }
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            if (ui::studio_button(ui_ctx_, "##SelPinProbe", {.label = probed ? "Unprobe" : "Probe", .tooltip = "Show or hide the logic analyzer probe for this pin", .tone = ui::BtnTone::Selected, .height = 26.0f})) toggle_probe_net(nid);
            ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
            if (ui::studio_button(ui_ctx_, "##SelPinTrig", {.label = "Trigger", .tooltip = "Set as Logic Analyzer trigger net", .tone = ui::BtnTone::Tonal, .height = 26.0f, .active = selected_net_ == static_cast<int>(nid)})) {
                selected_net_ = static_cast<int>(nid); if (!layout_.bottom_open) set_workspace_mode(WorkspaceMode::Scope); external_dirty_ = true;
            }
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
            struct FBtn { const char* id; const char* lbl; const char* tip; uint8_t pf; FaultKind fk; };
            static constexpr std::array<FBtn, 3> kFb{{
                {"##SelPinS0", "S0", "Inject Stuck-0 fault", PmodPinFault::kStuck0, FaultKind::stuck_0},
                {"##SelPinS1", "S1", "Inject Stuck-1 fault", PmodPinFault::kStuck1, FaultKind::stuck_1},
                {"##SelPinOz", "Open", "Inject Open-Z fault", PmodPinFault::kOpen, FaultKind::open_z},
            }};
            for (const auto& f : kFb) {
                if (ui::studio_button(ui_ctx_, f.id, {.label = f.lbl, .tooltip = f.tip, .tone = ui::BtnTone::Tonal, .height = 24.0f, .disabled = !can_flt, .active = aflt == f.pf})) inject_pin_fault(nid, f.fk);
                ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
            }
            if (ui::studio_button(ui_ctx_, "##SelPinClr", {.label = "Clear", .tooltip = "Clear pin fault", .tone = ui::BtnTone::Tonal, .height = 24.0f, .disabled = !can_flt || !aflt})) clear_pin_fault(nid);
        } else if (const PartSpec* part = find_part_by_id(sel->id)) {
            const std::string pnm(part->name);
            {
                ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14));
                const ImVec2 ds = ImGui::CalcTextSize(pnm.c_str()), dp0 = ImGui::GetCursorScreenPos();
                const float dw = ds.x + ui_ctx_.px(12.0f), dh = ui_ctx_.px(22.0f);
                ImGui::Dummy(ImVec2(dw, dh));
                dl->AddRectFilled(dp0, ImVec2(dp0.x + dw, dp0.y + dh), ui::to_imu32(t.amber_tint), ui_ctx_.px(5.0f));
                dl->AddText(ImVec2(std::round(dp0.x + ui_ctx_.px(6.0f)), std::round(dp0.y + (dh - ds.y) * 0.5f)), ui::to_imu32(t.amber_tint_text), pnm.c_str());
            }
            if (!part->pin_label.empty()) { ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_ctx_.px(2.0f)); ui::pin_badge(ui_ctx_, std::string(part->pin_label).c_str()); }
            if (!part->silkscreen.empty() && part->silkscreen != part->name) { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(14)); ImGui::TextColored(ui::to_imvec4(t.text_primary), "%.*s", static_cast<int>(part->silkscreen.size()), part->silkscreen.data()); }
            if (part->signal_net_id >= 0) {
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(13));
                ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Net %d  \xC2\xB7  Bit %d  \xC2\xB7  Val %s",
                                   part->signal_net_id, static_cast<int>(part->bit_index),
                                   part->bit_index >= 0 ? format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index)).c_str() : "-");
            }
        }
    }

    if (last_deck_h_ <= 0.0f) draw_inspector_board_io(sin);

    if (!(!opts_.demo_mode && has_snapshot_ && snapshot_.mode == 0u)) {
        ui::section_label(ui_ctx_, "PS buttons (not wired to the PL)");
        ui::ScopedCard card(ui_ctx_, "##CardPsMio");
        const ImVec2 org = ImGui::GetCursorScreenPos();
        const float mw = ui_ctx_.card.width, bw = std::clamp((mw * 0.5f - ui_ctx_.px(60.0f)) / ui_ctx_.dpi_scale, 48.0f, 96.0f);
        for (int k = 0; k < 2; ++k) {
            const float bx = org.x + static_cast<float>(k) * mw * 0.5f;
            ImGui::SetCursorScreenPos(ImVec2(bx, org.y));
            draw_panel_button(k ? 6u : 5u, k ? "##AuxPb2" : "##AuxPb1", k ? "PB2" : "PB1",
                              k ? "PB2 \xC2\xB7 pin MIO51 \xC2\xB7 PS software button (not routed to PL)" : "PB1 \xC2\xB7 pin MIO50 \xC2\xB7 PS software button (not routed to PL)", sin, 30.0f, bw);
            ImGui::SetCursorScreenPos(ImVec2(bx + ui_ctx_.px(bw + 6.0f), org.y + ui_ctx_.px(6.0f)));
            ui::pin_badge(ui_ctx_, k ? "MIO51" : "MIO50");
        }
        ImGui::SetCursorScreenPos(ImVec2(org.x, org.y + ui_ctx_.px(30.0f))); ImGui::Dummy(ImVec2(mw, 0.0f));
    } else {
        ui::section_label(ui_ctx_, "7-segment display");
        ui::ScopedCard card(ui_ctx_, "##CardSevenSeg");
        const ImVec2 pos = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##SevenSegMini", ImVec2(ui_ctx_.px(166.0f), ui_ctx_.px(78.0f)));
        dl->AddRectFilled(pos, ImVec2(pos.x + ui_ctx_.px(166.0f), pos.y + ui_ctx_.px(78.0f)), ui::to_imu32(t.surface0), ui_ctx_.px(6.0f));
        static constexpr ImVec2 kS[7][2]{{{9, 2}, {40, 7}}, {{41, 8}, {46, 31}}, {{41, 37}, {46, 60}}, {{9, 61}, {40, 66}}, {{3, 37}, {8, 60}}, {{3, 8}, {8, 31}}, {{9, 31}, {40, 36}}};
        auto digit = [&](ImVec2 p, const Value& v) {
            for (unsigned n = 0; n < 7u; ++n) {
                const ImU32 c = (v.width && ((v.x >> n) & 1u)) ? ui::to_imu32(t.warn)
                              : (v.width && ((v.z >> n) & 1u)) ? IM_COL32(83, 164, 240, 255)
                              : (v.width && ((v.bits >> n) & 1u)) ? ui::to_imu32(t.accent_live) : ui::to_imu32(t.surface3);
                dl->AddRectFilled(ImVec2(p.x + ui_ctx_.px(kS[n][0].x), p.y + ui_ctx_.px(kS[n][0].y)),
                                  ImVec2(p.x + ui_ctx_.px(kS[n][1].x), p.y + ui_ctx_.px(kS[n][1].y)), c, ui_ctx_.px(2.0f));
            }
        };
        digit(ImVec2(pos.x + ui_ctx_.px(18.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[20]);
        digit(ImVec2(pos.x + ui_ctx_.px(92.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[19]);
    }

    // Status + Telemetry
    {
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        const float aw = std::max(ui_ctx_.px(60.0f), ImGui::GetContentRegionAvail().x);
        const char* ilbl = opts_.demo_mode ? "Demo" : (client_ && client_->visual_attached() ? "Live" : (client_ ? "IPC v11" : "Offline"));
        const ColorRgba idot = opts_.demo_mode ? t.text_tertiary : (client_ && client_->visual_attached() ? t.accent_live : (client_ ? t.warn : t.accent_danger));
        const ColorRgba ifg = (!opts_.demo_mode && !client_) ? t.text_secondary : t.text_primary;
        ImVec2 tsz, bsz;
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); tsz = ImGui::CalcTextSize("Status"); }
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(12)); bsz = ImGui::CalcTextSize(ilbl); }
        const float bh = ui_ctx_.px(18.0f), rh = std::max(tsz.y, bh), dr = ui_ctx_.px(2.8f), bg = ui_ctx_.px(5.0f), bw = ui_ctx_.px(14.0f) + dr * 2.0f + bg + bsz.x;
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); dl->AddText(ui_ctx_.snap(ImVec2(hp.x, hp.y + (rh - tsz.y) * 0.5f)), ui::to_imu32(t.text_primary), "Status"); }
        {
            ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(12));
            const ImVec2 bp(std::round(hp.x + aw - bw), std::round(hp.y + (rh - bh) * 0.5f));
            const ImVec2 dc(bp.x + ui_ctx_.px(7.0f) + dr, bp.y + bh * 0.5f);
            dl->AddCircleFilled(dc, dr, ui::to_imu32(idot), 12);
            dl->AddText(ImVec2(std::round(dc.x + dr + bg), std::round(bp.y + (bh - bsz.y) * 0.5f)), ui::to_imu32(ifg), ilbl);
        }
        ImGui::Dummy(ImVec2(aw, rh));
    }
    {
        ui::ScopedCard card(ui_ctx_, "##CardTelemetry");
        const float tw = ui_ctx_.card.width;
        auto mrow = [&](const char* k, const char* v, const ColorRgba* vc = nullptr) {
            const ImVec2 rp = ImGui::GetCursorScreenPos(); const float rh = ui_ctx_.px(22.0f);
            { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ImVec2(std::round(rp.x), std::round(rp.y + (rh - ImGui::CalcTextSize(k).y) * 0.5f)), ui::to_imu32(t.text_secondary), k); }
            { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(13)); const ImVec2 vs = ImGui::CalcTextSize(v); dl->AddText(ImVec2(std::round(rp.x + tw - vs.x), std::round(rp.y + (rh - vs.y) * 0.5f)), ui::to_imu32(vc ? *vc : t.text_primary), v); }
            ImGui::Dummy(ImVec2(tw, rh));
        };
        char buf[64], rb[24];
        std::snprintf(buf, sizeof(buf), "0x%02X", sin.switches_val); mrow("SW", buf);
        std::snprintf(buf, sizeof(buf), "0x%02X", sin.leds_val);
        const ColorRgba lc = sin.leds_val ? t.accent_live : t.text_primary; mrow("LD", buf, &lc);

        if (opts_.demo_mode) std::snprintf(buf, sizeof(buf), "Interactive Demo");
        else if (has_snapshot_) {
            const double rt = (snapshot_.state == State::running && std::isfinite(throughput_) && throughput_ > 0.0) ? throughput_ : 0.0;
            if (rt <= 0.0) std::snprintf(buf, sizeof(buf), "0 cyc/s");
            else if (rt < 1e3) std::snprintf(buf, sizeof(buf), "%.0f Hz", rt);
            else if (rt < 1e6) std::snprintf(buf, sizeof(buf), "%.1f kHz", rt * 1e-3);
            else if (rt < 1e9) std::snprintf(buf, sizeof(buf), "%.1f MHz", rt * 1e-6);
            else std::snprintf(buf, sizeof(buf), "%.2f GHz", rt * 1e-9);
        } else std::snprintf(buf, sizeof(buf), "Disconnected");
        mrow("Speed", buf);

        std::snprintf(buf, sizeof(buf), "%s cyc", group_thousands(studio_cycles(opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL))).c_str());
        mrow("Clock cycles", buf);

        if (opts_.demo_mode) std::snprintf(buf, sizeof(buf), "%s", demo_eth_link_ ? "1000M FD (Demo)" : "No Link (Demo)");
        else if (has_visual_state_ && live()) {
            if (!(visual_state_.flags & kVisualFlagPhyValid)) std::snprintf(buf, sizeof(buf), "PL Only");
            else if (!visual_state_.phy_link_up) std::snprintf(buf, sizeof(buf), "No Link");
            else std::snprintf(buf, sizeof(buf), "%s %s \xC2\xB7 TX %llu / RX %llu",
                               visual_state_.phy_speed_code >= 2u ? "1000M" : (visual_state_.phy_speed_code == 1u ? "100M" : "10M"),
                               visual_state_.phy_full_duplex ? "FD" : "HD",
                               static_cast<unsigned long long>(visual_state_.phy_tx_frames), static_cast<unsigned long long>(visual_state_.phy_rx_frames));
        } else if (has_snapshot_) std::snprintf(buf, sizeof(buf), snapshot_.mode >= 2u ? "Mode %u (v11)" : "PL Only", snapshot_.mode);
        else std::snprintf(buf, sizeof(buf), "Disconnected");
        mrow("Ethernet PHY", buf);

        const auto& rst = renderer_.stats();
        const char* rate = format_render_rate(rb, sizeof(rb));
        if (rst.msaa_samples > 1u) std::snprintf(buf, sizeof(buf), "GPU %ux MSAA \xC2\xB7 %s", rst.msaa_samples, rate);
        else std::snprintf(buf, sizeof(buf), "%s FXAA \xC2\xB7 %s", rst.tier == QualityTier::Gpu ? "GPU" : "SW", rate);
        mrow("Graphics", buf);

        if ((!opts_.demo_mode || status_is_error_) && !status_message_.empty()) {
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            const ImVec2 sp = ImGui::GetCursorScreenPos(); ui::crisp_hline(dl, ui_ctx_, sp.x, sp.x + tw, sp.y, ui::to_imu32(t.hairline));
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
            { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(12)); ImGui::TextColored(ui::to_imvec4(status_is_error_ ? t.accent_danger : t.text_secondary), "%s", status_is_error_ ? "Simulator problem" : "Simulator"); }
            if (status_is_error_) {
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                if (ui::studio_button(ui_ctx_, "##ClrWorkerDiag", {.label = "Dismiss", .tooltip = "Clear diagnostic message", .tone = ui::BtnTone::Ghost, .height = 22.0f})) { status_message_.clear(); status_is_error_ = false; }
            }
            if (!status_message_.empty()) {
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(status_is_error_ ? t.text_primary : t.text_secondary));
                ImGui::TextWrapped("%s", status_message_.c_str());
                ImGui::PopStyleColor();
            }
        }
    }

    // Pmod cards collapsible section
    {
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
        const ImVec2 hp = ImGui::GetCursorScreenPos();
        const float hw = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x), hh = ui_ctx_.px(22.0f);
        if (ImGui::InvisibleButton("##TogglePmodCardsSec", ImVec2(hw, hh), ImGuiButtonFlags_EnableNav)) { pmod_cards_section_open_ = !pmod_cards_section_open_; external_dirty_ = true; }
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float cr = ui_ctx_.px(3.2f);
        const ImVec2 cc(std::round(hp.x + ui_ctx_.px(5.0f)), std::round(hp.y + hh * 0.5f));
        const ImVec2 cp[3] = {
            pmod_cards_section_open_ ? ImVec2(cc.x - cr, cc.y - cr * 0.45f) : ImVec2(cc.x - cr * 0.45f, cc.y - cr),
            pmod_cards_section_open_ ? ImVec2(cc.x, cc.y + cr * 0.55f)      : ImVec2(cc.x + cr * 0.55f, cc.y),
            pmod_cards_section_open_ ? ImVec2(cc.x + cr, cc.y - cr * 0.45f) : ImVec2(cc.x - cr * 0.45f, cc.y + cr),
        };
        dl->AddPolyline(cp, 3, ui::to_imu32(t.text_secondary), ImDrawFlags_None, ui_ctx_.px(1.5f));
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14)); dl->AddText(ui_ctx_.snap(ImVec2(hp.x + ui_ctx_.px(16.0f), hp.y + (hh - ImGui::GetTextLineHeight()) * 0.5f)), ui::to_imu32(t.text_primary), "Pmod cards"); }
        const int cnt = (pmod_cards_.oled_port >= 0) + (pmod_cards_.acl_port >= 0) + (pmod_cards_.ssd_port >= 0);
        char cb[20]; std::snprintf(cb, sizeof(cb), "%d attached", cnt);
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12)); const ImVec2 cs = ImGui::CalcTextSize(cb); dl->AddText(ImVec2(std::round(hp.x + hw - cs.x), std::round(hp.y + (hh - cs.y) * 0.5f)), ui::to_imu32(cnt ? t.accent_live : t.text_muted), cb); }
    }
    if (!pmod_cards_section_open_) return;

    ui::ScopedCard card(ui_ctx_, "##CardPmodCards3d");
    const float cw = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width);
    static constexpr const char* kPorts[] = {"Not attached", "JA", "JB", "JC", "JD"};
    auto div = [&]() { ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f))); const ImVec2 sp = ImGui::GetCursorScreenPos(); ui::crisp_hline(dl, ui_ctx_, sp.x, sp.x + cw, sp.y, ui::to_imu32(t.hairline)); ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f))); };

    // Pmod OLED
    {
        const bool att = pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3;
        const bool on = opts_.demo_mode ? (att && pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on) : (has_live_pmod_oled_ && live_pmod_oled_.display_on);
        const unsigned con = opts_.demo_mode ? pmod_oled_demo_.contrast : (has_live_pmod_oled_ ? live_pmod_oled_.contrast : 0u);
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod OLED"); }
        if (att) { ImGui::SameLine(0.0f, ui_ctx_.px(8.0f)); char ob[36]; std::snprintf(ob, sizeof(ob), "%s \xC2\xB7 contrast %u", on ? "On" : "Off", con); ui::status_chip(ui_ctx_, ob, on ? t.accent_live : t.warn); }
        int idx = att ? pmod_cards_.oled_port + 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##Card3dOledPort", idx, kPorts, 5, cw, "Snap-on 3D Pmod OLED header port", false, 28.0f)) set_pmod_oled_port(idx - 1);
        if (opts_.demo_mode && att) {
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
            const bool don = pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on;
            if (ui::studio_button(ui_ctx_, "##CardOledDemoPat", {.label = "Test pattern", .tooltip = "Toggle 3D Pmod OLED demo pattern", .tone = ui::BtnTone::Tonal, .height = 26.0f, .active = don && !pmod_oled_demo_.inverted})) {
                if (don) pmod_oled_demo_.display_on = false; else pmod_oled_demo_.load_demo_pattern();
                pmod_oled_tex_dirty_ = external_dirty_ = true;
            }
            ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
            if (ui::studio_button(ui_ctx_, "##CardOledDemoInv", {.label = "Invert", .tooltip = "Invert 3D Pmod OLED pixels", .tone = ui::BtnTone::Tonal, .height = 26.0f, .active = pmod_oled_demo_.inverted})) {
                pmod_oled_demo_.inverted = !pmod_oled_demo_.inverted; external_dirty_ = true;
            }
        }
    }
    div();

    // Pmod ACL
    {
        const bool att = pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3;
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod ACL (accelerometer)"); }
        int idx = att ? pmod_cards_.acl_port + 1 : 0;
        if (ui::studio_combo(ui_ctx_, "##Card3dAclPort", idx, kPorts, 5, cw, "Snap-on 3D Pmod ACL header port", false, 28.0f)) set_pmod_acl_port(idx - 1);
        if (att) {
            bool ch = false, shock = false;
            {
                ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
                ch |= ui::studio_slider(ui_ctx_, "##CardAclPitch", "Pitch", pmod_cards_.acl_pitch_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", cw);
                ch |= ui::studio_slider(ui_ctx_, "##CardAclRoll", "Roll", pmod_cards_.acl_roll_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", cw);
                ch |= ui::studio_slider(ui_ctx_, "##CardAclYaw", "Yaw", pmod_cards_.acl_yaw_deg, -180.0f, 180.0f, "%.0f\xC2\xB0", cw);
            }
            if (ui::studio_button(ui_ctx_, "##CardAclFlat", {.label = "Lay flat", .tooltip = "Reset ACL card pitch/roll/yaw to 0 deg", .tone = ui::BtnTone::Tonal, .height = 26.0f})) {
                pmod_cards_.acl_pitch_deg = pmod_cards_.acl_roll_deg = pmod_cards_.acl_yaw_deg = 0.0f; pmod_cards_.acl_free_fall = pmod_cards_.acl_vibration = false; ch = true;
            }
            ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
            if (ui::studio_button(ui_ctx_, "##CardAclShock", {.label = "Shock", .tooltip = "Inject +4g 40 ms shock impulse into ADXL345", .tone = ui::BtnTone::Tonal, .height = 26.0f})) shock = true;
            ch |= ui::studio_toggle(ui_ctx_, "##CardAclFF", "Free fall", pmod_cards_.acl_free_fall, "Simulate 0 g free-fall condition", false);
            ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
            ch |= ui::studio_toggle(ui_ctx_, "##CardAclVib", "Vibration", pmod_cards_.acl_vibration, "Inject sinusoidal vibration", true);
            if (pmod_cards_.acl_vibration) {
                ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
                ch |= ui::studio_slider(ui_ctx_, "##CardAclVibAmp", "Strength", pmod_cards_.acl_vib_amp_g, 0.0f, 4.0f, "%.2f g", cw);
                ch |= ui::studio_slider(ui_ctx_, "##CardAclVibFreq", "Rate", pmod_cards_.acl_vib_freq_hz, 1.0f, 100.0f, "%.0f Hz", cw);
            }
            if (ch) { mark_pmod_cards_edited(PmodCardCmdScope::acl_oled); send_pmod_cards_command(); }
            if (shock) request_pmod_acl_shock();

            const bool live_acl = has_matching_live_pmod_acl(pmod_cards_.acl_port);
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            const ImVec2 tb0 = ImGui::GetCursorScreenPos(); const float tbh = ui_ctx_.px(72.0f);
            ui::readout_well(dl, ui_ctx_, tb0, ImVec2(tb0.x + cw, tb0.y + tbh), ui_ctx_.px(6.0f));
            {
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(11));
                const float lx = std::round(tb0.x + ui_ctx_.px(8.0f)), ly = std::round(tb0.y + ui_ctx_.px(6.0f)), ls = ui_ctx_.px(16.0f);
                char lb[64];
                if (!opts_.demo_mode && !live_acl) {
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), "Waiting for worker");
                    std::snprintf(lb, sizeof(lb), "Target port: %s (sync pending)", pmod_port_name(pmod_cards_.acl_port));
                    dl->AddText(ImVec2(lx, ly + ls), ui::to_imu32(t.text_secondary), lb);
                    dl->AddText(ImVec2(lx, ly + ls * 2.0f), ui::to_imu32(t.text_secondary), "Live ADXL345 telemetry unavailable");
                } else {
                    const auto g = live_acl ? bench::Vec3{live_pmod_acl_.raw_x / 256.0f, live_pmod_acl_.raw_y / 256.0f, live_pmod_acl_.raw_z / 256.0f} : pmod_acl_demo_.gravity_vector();
                    const auto lsb = live_acl ? std::array<int16_t, 3>{live_pmod_acl_.raw_x, live_pmod_acl_.raw_y, live_pmod_acl_.raw_z} : pmod_acl_demo_.quantized_full_res_lsb();
                    std::snprintf(lb, sizeof(lb), "X %+.2fg (%+4d)   Y %+.2fg (%+4d)", static_cast<double>(g.x), lsb[0], static_cast<double>(g.y), lsb[1]);
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), lb);
                    std::snprintf(lb, sizeof(lb), "Z %+.2fg (%+4d)", static_cast<double>(g.z), lsb[2]);
                    dl->AddText(ImVec2(lx, ly + ls), ui::to_imu32(t.accent_live), lb);
                    std::snprintf(lb, sizeof(lb), "INT1:%d  INT2:%d  Samples:%u%s",
                                  live_acl && (live_pmod_acl_.flags & kPmodAclVisualInt1) ? 1 : 0,
                                  live_acl && (live_pmod_acl_.flags & kPmodAclVisualInt2) ? 1 : 0,
                                  live_acl ? live_pmod_acl_.sample_count : 0u, live_acl ? "" : " (Demo)");
                    dl->AddText(ImVec2(lx, ly + ls * 2.0f), ui::to_imu32(t.text_secondary), lb);
                }
                dl->AddText(ImVec2(lx, ly + ls * 3.0f), ui::to_imu32(t.text_muted), "Tip: Drag LMB on 3D ACL card to tilt");
            }
            ImGui::Dummy(ImVec2(cw, tbh));
        }
    }
    div();

    // Pmod SSD
    {
        const bool att = pmod_cards_.ssd_port >= 0 && pmod_cards_.ssd_port <= 3, dual = att && pmod_cards_.ssd_dual_port >= 0;
        const bool lssd = !opts_.demo_mode && live() && has_live_pmod_ssd_ && pmod_ssd_live_ports_match(pmod_cards_.ssd_port, pmod_cards_.ssd_dual_port, live_pmod_ssd_);
        const bool mux = lssd && (live_pmod_ssd_.flags & kPmodSsdVisualMuxActive);
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod SSD (two digits)"); }
        if (att) {
            ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
            char sb[36];
            if (opts_.demo_mode) std::snprintf(sb, sizeof(sb), "Demo %02X", demo_ssd_value_);
            else std::snprintf(sb, sizeof(sb), "%s", !lssd ? "Syncing" : (mux ? "Multiplexed" : "Static"));
            ui::status_chip(ui_ctx_, sb, (opts_.demo_mode || mux) ? t.accent_live : t.warn);
        }
        static constexpr const char* kSsdP[] = {"Not attached", "JA", "JB", "JC", "JD", "JA+JB", "JC+JD"};
        int si = !att ? 0 : (pmod_cards_.ssd_port == 0 && pmod_cards_.ssd_dual_port == 1 ? 5 : (pmod_cards_.ssd_port == 2 && pmod_cards_.ssd_dual_port == 3 ? 6 : pmod_cards_.ssd_port + 1));
        if (ui::studio_combo(ui_ctx_, "##Card3dSsdPort", si, kSsdP, 7, cw,
                             "Snap-on 3D Pmod SSD port\nSingle (JA..JD): 1-4=AA..AD, 7-10=AE..AG,CAT\nDual (JA+JB/JC+JD): Primary 1-4=AA..AD, Secondary 1-4=AE..AG,CAT", false, 28.0f)) {
            set_pmod_ssd_port(si == 5 ? 0 : (si == 6 ? 2 : (si >= 1 ? si - 1 : -1)), si == 5 ? 1 : (si == 6 ? 3 : -1));
        }
        if (att) {
            if (opts_.demo_mode) {
                ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
                if (ui::studio_button(ui_ctx_, "##CardSsdDec", {.label = "-1", .tooltip = "Decrement demo 2-digit hex value", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { --demo_ssd_value_; external_dirty_ = true; }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::studio_button(ui_ctx_, "##CardSsdInc", {.label = "+1", .tooltip = "Increment demo 2-digit hex value", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { ++demo_ssd_value_; external_dirty_ = true; }
                ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                if (ui::studio_button(ui_ctx_, "##CardSsdZero", {.label = "00", .tooltip = "Reset demo 2-digit hex value to 00", .tone = ui::BtnTone::Tonal, .height = 26.0f})) { demo_ssd_value_ = 0u; external_dirty_ = true; }
            }
            const uint8_t m0 = opts_.demo_mode ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu) : (lssd ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
            const uint8_t m1 = opts_.demo_mode ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu) : (lssd ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
            ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
            const ImVec2 tb0 = ImGui::GetCursorScreenPos(); const float tbh = ui_ctx_.px(56.0f);
            ui::readout_well(dl, ui_ctx_, tb0, ImVec2(tb0.x + cw, tb0.y + tbh), ui_ctx_.px(6.0f));
            {
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(11));
                const float lx = std::round(tb0.x + ui_ctx_.px(8.0f)), ly = std::round(tb0.y + ui_ctx_.px(6.0f)), ls = ui_ctx_.px(16.0f);
                char lb[72];
                if (!opts_.demo_mode && !lssd) {
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), "Waiting for worker");
                    std::snprintf(lb, sizeof(lb), "Target: %s%s%s", pmod_port_name(pmod_cards_.ssd_port), dual ? "+" : "", dual ? pmod_port_name(pmod_cards_.ssd_dual_port) : "");
                    dl->AddText(ImVec2(lx, ly + ls), ui::to_imu32(t.text_secondary), lb);
                } else {
                    std::snprintf(lb, sizeof(lb), "Digits [%c%c]  D1:0x%02X D0:0x%02X", ssd_decode_seg_char(m1), ssd_decode_seg_char(m0), m1, m0);
                    dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), lb);
                    std::snprintf(lb, sizeof(lb), "CAT:%d  Mode:%s", lssd && (live_pmod_ssd_.flags & kPmodSsdVisualCatHigh) ? 1 : 0, opts_.demo_mode ? "Demo" : (mux ? "POV Mux" : "Static"));
                    dl->AddText(ImVec2(lx, ly + ls), ui::to_imu32(t.accent_live), lb);
                }
                dl->AddText(ImVec2(lx, ly + ls * 2.0f), ui::to_imu32(t.text_muted), dual ? "Dual: 1-4 AA..AD | Sec 1-4 AE..AG,CAT" : "Single: 1-4 AA..AD | 7-10 AE..AG,CAT");
            }
            ImGui::Dummy(ImVec2(cw, tbh));
        }
    }
}

void Bench3dApp::draw_tab_pmod() {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();

    ui::section_label(ui_ctx_, "Display on the board", false);
    {
        ui::ScopedCard card(ui_ctx_, "##CardOled");
        const bool live_ol = !opts_.demo_mode && live() && has_visual_state_ && (visual_state_.flags & kVisualFlagOled0Valid);
        const char* kHint = "DISP1 is driven live by the worker (Demo mode enables manual OLED edits)";
        const bool on = oled_.vdd_on && oled_.vbat_on && oled_.display_on;
        const float iw = ui_ctx_.card.width;

        ImGui::BeginGroup();
        if (ui::studio_button(ui_ctx_, "##OledPwr", {.label = "Power", .tooltip = "Toggle OLED VDD/VBAT power", .tone = ui::BtnTone::Tonal, .disabled = live_ol, .active = on})) {
            oled_.vdd_on = oled_.vbat_on = oled_.display_on = !on; oled_dirty_ = external_dirty_ = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::studio_button(ui_ctx_, "##OledInv", {.label = "Invert", .tooltip = "Invert OLED display polarity", .tone = ui::BtnTone::Tonal, .disabled = live_ol, .active = oled_.inverted})) {
            oled_.inverted = !oled_.inverted; oled_dirty_ = external_dirty_ = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::studio_button(ui_ctx_, "##OledDemo", {.label = "Demo", .tooltip = "Load demo banner & spectrum pattern", .tone = ui::BtnTone::Tonal, .disabled = live_ol})) {
            oled_.load_demo_pattern(); oled_.step_phosphor(0.05f); oled_dirty_ = external_dirty_ = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::studio_button(ui_ctx_, "##OledClr", {.label = "Clear", .tooltip = "Clear OLED GDDRAM framebuffer", .tone = ui::BtnTone::Tonal, .disabled = live_ol})) {
            oled_.clear(); oled_dirty_ = external_dirty_ = true;
        }
        float con = static_cast<float>(oled_.contrast);
        ImGui::BeginDisabled(live_ol);
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); if (ui::studio_slider(ui_ctx_, "##OledContrast", "Contrast", con, 0.0f, 255.0f, "%.0f", iw)) { oled_.contrast = static_cast<uint8_t>(std::clamp(std::lround(con), 0L, 255L)); oled_dirty_ = external_dirty_ = true; } }
        ImGui::EndDisabled();
        ImGui::EndGroup();
        if (live_ol) ui::studio_tooltip(ui_ctx_, kHint);

        const float sc = std::max(1.0f, iw / 128.0f), cw = 128.0f * sc, ch = 32.0f * sc;
        const ImVec2 org = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##OledMini", ImVec2(cw, ch));
        if (live_ol) ui::studio_tooltip(ui_ctx_, kHint);
        else if (ImGui::IsItemHovered() && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            const int px = static_cast<int>((mp.x - org.x) / sc), py = static_cast<int>((mp.y - org.y) / sc);
            if (px >= 0 && px < 128 && py >= 0 && py < 32) {
                oled_.set_pixel(static_cast<unsigned>(px), static_cast<unsigned>(py), ImGui::IsMouseDown(ImGuiMouseButton_Left));
                oled_.step_phosphor(0.05f); oled_dirty_ = external_dirty_ = true;
            }
        }
        dl->AddRectFilled(org, ImVec2(org.x + cw, org.y + ch), IM_COL32(8, 12, 16, 255), ui_ctx_.px(4.0f));
        for (unsigned y = 0; y < 32u; ++y) for (unsigned x = 0; x < 128u; ++x) {
            const float p = oled_.phosphor[y * 128u + x];
            if (p <= 0.01f) continue;
            dl->AddRectFilled(ImVec2(org.x + x * sc, org.y + y * sc), ImVec2(org.x + (x + 1u) * sc, org.y + (y + 1u) * sc),
                              IM_COL32(static_cast<int>(std::clamp(12.0f + p * 82.0f, 0.0f, 255.0f)),
                                       static_cast<int>(std::clamp(24.0f + p * 220.0f, 0.0f, 255.0f)),
                                       static_cast<int>(std::clamp(36.0f + p * 219.0f, 0.0f, 255.0f)), 255));
        }
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", live_ol ? kHint : "Draw on the display: left button paints, right erases");
    }

    ui::section_label(ui_ctx_, "Accelerometer (Pmod ACL)");
    {
        ui::ScopedCard card(ui_ctx_, "##CardAcl");
        const float sbox = ui_ctx_.px(116.0f), rad = ui_ctx_.px(48.0f), aw = ui_ctx_.card.width;
        const ImVec2 sc = ImGui::GetCursorScreenPos();
        const bool att = pmod_cards_.acl_port >= 0, lv = !opts_.demo_mode && att && has_matching_live_pmod_acl(pmod_cards_.acl_port);
        bool ch = false, shock = false;
        ImGui::BeginDisabled(!att);
        ImGui::InvisibleButton("##AclSphere3D", ImVec2(sbox, sbox));
        if (ImGui::IsItemHovered()) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            const ImVec2 d = ImGui::GetIO().MouseDelta;
            acl_.manual_xyz = false;
            acl_.roll_deg = std::clamp(acl_.roll_deg + d.x * 0.6f, -85.0f, 85.0f);
            acl_.pitch_deg = std::clamp(acl_.pitch_deg - d.y * 0.6f, -85.0f, 85.0f);
            ch = true;
        }
        const ImVec2 c(sc.x + sbox * 0.5f, sc.y + sbox * 0.5f);
        dl->AddCircleFilled(c, rad + ui_ctx_.px(2.0f), ui::to_imu32(t.surface1), 40);
        dl->AddCircle(c, rad, ui::to_imu32(t.border), 40, ui_ctx_.px(1.5f));
        {
            ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_px(12));
            auto ax = [&](bench::Vec3 v, ImU32 col, const char* l) {
                const auto p = acl_.project_sphere(acl_.rotate_point(v), rad * 0.85f);
                const ImVec2 tip(c.x + p.x, c.y + p.y);
                dl->AddLine(c, tip, col, ui_ctx_.px(2.0f));
                dl->AddText(ImVec2(std::round(tip.x + ui_ctx_.px(3.0f)), std::round(tip.y - ui_ctx_.px(6.0f))), col, l);
            };
            ax({1, 0, 0}, IM_COL32(235, 85, 85, 255), "X"); ax({0, 1, 0}, ui::to_imu32(t.accent_live), "Y"); ax({0, 0, 1}, IM_COL32(85, 165, 245, 255), "Z");
        }
        const bench::Vec3 g = lv ? bench::Vec3{live_pmod_acl_.raw_x / 256.0f, live_pmod_acl_.raw_y / 256.0f, live_pmod_acl_.raw_z / 256.0f} : acl_.gravity_vector();
        const ImVec2 rb0(sc.x + sbox + ui_ctx_.px(12.0f), sc.y + ui_ctx_.px(4.0f));
        ui::readout_well(dl, ui_ctx_, rb0, ImVec2(rb0.x + std::max(ui_ctx_.px(80.0f), aw - sbox - ui_ctx_.px(12.0f)), sc.y + sbox - ui_ctx_.px(4.0f)), ui_ctx_.px(7.0f));
        {
            ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
            char gb[32]; const float rs = ui_ctx_.px(28.0f);
            const std::array<std::tuple<char, float, ImU32>, 3> axv{{{'X', g.x, IM_COL32(235, 95, 95, 255)}, {'Y', g.y, ui::to_imu32(t.accent_live)}, {'Z', g.z, IM_COL32(85, 165, 245, 255)}}};
            for (std::size_t i = 0; i < 3u; ++i) {
                std::snprintf(gb, sizeof(gb), "%c  %+.2f g", std::get<0>(axv[i]), static_cast<double>(std::get<1>(axv[i])));
                dl->AddText(ImVec2(std::round(rb0.x + ui_ctx_.px(10.0f)), std::round(rb0.y + ui_ctx_.px(12.0f) + rs * static_cast<float>(i))), std::get<2>(axv[i]), gb);
            }
        }
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Drag the sphere to tilt the sensor");
            ch |= ui::studio_slider(ui_ctx_, "##AclPitch", "Pitch", acl_.pitch_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", aw);
            ch |= ui::studio_slider(ui_ctx_, "##AclRoll", "Roll", acl_.roll_deg, -85.0f, 85.0f, "%.0f\xC2\xB0", aw);
        }
        ch |= ui::studio_toggle(ui_ctx_, "##AclFF", "Free fall", acl_.free_fall, "Simulate 0 g free-fall condition", false);
        ImGui::SameLine(0.0f, ui_ctx_.px(12.0f));
        ch |= ui::studio_toggle(ui_ctx_, "##AclVib", "Vibration", acl_.vibration_enabled, "Inject sinusoidal vibration noise", true);
        if (ui::studio_button(ui_ctx_, "##AclShock", {.label = "Shock", .tooltip = "Inject 4 g shock impulse", .tone = ui::BtnTone::Tonal})) shock = true;
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::studio_button(ui_ctx_, "##AclReset", {.label = "Level", .tooltip = "Reset accelerometer to flat 1 g Z", .tone = ui::BtnTone::Tonal})) { acl_.reset_level(); ch = true; }
        ImGui::EndDisabled();
        if (!att) { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12)); ImGui::TextColored(ui::to_imvec4(t.text_muted), "Not attached. Choose Add on a Pmod port below the board."); }
        else {
            if (ch) {
                pmod_cards_.acl_pitch_deg = std::clamp(acl_.pitch_deg, -85.0f, 85.0f);
                pmod_cards_.acl_roll_deg = std::clamp(acl_.roll_deg, -85.0f, 85.0f);
                pmod_cards_.acl_yaw_deg = std::clamp(acl_.yaw_deg, -180.0f, 180.0f);
                pmod_cards_.acl_free_fall = acl_.free_fall; pmod_cards_.acl_vibration = acl_.vibration_enabled;
                mark_pmod_cards_edited(PmodCardCmdScope::acl_oled); send_pmod_cards_command();
            }
            if (shock) request_pmod_acl_shock();
        }
    }

    ui::section_label(ui_ctx_, "Pin states on the board");
    {
        ui::ScopedCard card(ui_ctx_, "##CardPinOverlays");
        if (ui::studio_toggle(ui_ctx_, "##ShowPinOverlays", "Show on the Pmod pins", show_pin_overlays_, "Coloured dots on the JA to JD pins of the 3D board", false)) external_dirty_ = true;
        struct Key { ImU32 col; bool ring; const char* lbl; };
        static constexpr std::array<Key, 6> kKeys{{
            {IM_COL32(0x22, 0xD4, 0x7E, 255), false, "High (1)"}, {IM_COL32(0x52, 0x60, 0x71, 255), false, "Low (0)"},
            {IM_COL32(0xF5, 0xA5, 0x24, 255), false, "Unknown (X)"}, {IM_COL32(0x8B, 0x94, 0x9E, 255), true, "Not driven (Z)"},
            {IM_COL32(0x38, 0xBD, 0xF8, 255), true, "Probed"}, {IM_COL32(0xEF, 0x44, 0x44, 255), true, "Fault"},
        }};
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float rh = ui_ctx_.px(24.0f), cw = ui_ctx_.card.width * 0.5f, r = ui_ctx_.px(5.0f);
        {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            for (std::size_t i = 0; i < kKeys.size(); ++i) {
                const float x = p0.x + (i % 2u ? cw : 0.0f), y = p0.y + static_cast<float>(i / 2u) * rh;
                const ImVec2 c(x + r + ui_ctx_.px(1.0f), y + rh * 0.5f);
                if (kKeys[i].ring) dl->AddCircle(c, r, kKeys[i].col, 24, ui_ctx_.px(2.0f));
                else dl->AddCircleFilled(c, r, kKeys[i].col, 24);
                dl->AddText(ui_ctx_.snap(ImVec2(x + ui_ctx_.px(20.0f), y + (rh - ImGui::GetTextLineHeight()) * 0.5f)), ui::to_imu32(t.text_secondary), kKeys[i].lbl);
            }
        }
        ImGui::Dummy(ImVec2(ui_ctx_.card.width, rh * 3.0f));
    }
}

void Bench3dApp::draw_tab_decoders() {
    const ThemeTokens& t = *ui_ctx_.theme;
    const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;
    ui::section_label(ui_ctx_, "Protocol decoder", false);
    static constexpr std::array<const char*, 3> kNames{"SPI", "I2C", "UART"};
    static constexpr std::array<const char*, 3> kTips{"Decode SPI SCLK / CS_N / MOSI frames", "Decode I2C SCL / SDA transactions", "Decode UART serial bytes"};
    if (const int p = ui::studio_segments(ui_ctx_, "##ProtoSel", kNames.data(), 3, protocol_decoder_, ui::SegStyle::Pills, 32.0f, 0.0f, 0.0f, 12.0f, kTips.data(), nullptr, true); p >= 0) {
        protocol_decoder_ = p;
    }
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));

    const DecodeKey key{make_event_key(events), protocol_decoder_, workspace_cfg_.uart_rx_net, workspace_cfg_.uart_baud};
    if (key != decode_key_) {
        decode_key_ = key;
        if (protocol_decoder_ == 0) decoded_ = trace::decode_spi(events);
        else if (protocol_decoder_ == 1) decoded_ = trace::decode_i2c(events);
        else decoded_ = trace::decode_uart(events, {workspace_cfg_.uart_rx_net, 1'000'000'000'000ULL / std::max<uint64_t>(1u, workspace_cfg_.uart_baud), 0u});
    }

    ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
    if (decoded_.empty()) {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "No %s traffic in this recording yet. Run the design while its pins are active.",
                           kNames[static_cast<std::size_t>(std::clamp(protocol_decoder_, 0, 2))]);
        ImGui::PopTextWrapPos();
        return;
    }
    constexpr std::size_t kMax = 64u;
    if (decoded_.size() > kMax) ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Newest %zu of %zu events", kMax, decoded_.size());
    else ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%zu event%s, newest first", decoded_.size(), decoded_.size() == 1u ? "" : "s");
    if (ImGui::BeginTable("##DecTable", 2, ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersInnerH, ImVec2(0.0f, std::max(ui_ctx_.px(240.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(8.0f))))) {
        ImGui::TableSetupScrollFreeze(0, 1);
        ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, ui_ctx_.px(104.0f));
        ImGui::TableSetupColumn("What happened", ImGuiTableColumnFlags_WidthStretch);
        ImGui::TableHeadersRow();
        for (std::size_t i = 0, n = std::min(decoded_.size(), kMax); i < n; ++i) {
            const auto& a = decoded_[decoded_.size() - 1u - i];
            ImGui::TableNextRow();
            ImGui::TableNextColumn(); ImGui::TextUnformatted(format_time_ps(a.start_time_ps).c_str());
            ImGui::TableNextColumn();
            ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(is_decode_error(a.kind) ? t.fault : t.text_primary));
            ImGui::TextWrapped("%s", decode_event_text(a).c_str());
            ImGui::PopStyleColor();
        }
        ImGui::EndTable();
    }
}

void Bench3dApp::draw_tab_faults_ws() {
    const ThemeTokens& t = *ui_ctx_.theme;
    ui::section_label(ui_ctx_, "Break a signal on purpose", false);
    {
        ui::ScopedCard card(ui_ctx_, "##CardFaults");
        const float fw = ui_ctx_.card.width;
        const bool is_live = live(), can = is_live || opts_.demo_mode;
        auto lbl = [&](const char* s) { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", s); };
        lbl("Signal");
        ui::studio_combo(ui_ctx_, "##FaultNet", fault_net_, kCanonicalNetItems, static_cast<int>(std::size(kCanonicalNetItems)), fw, "The signal to break", !can, 30.0f);
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
        static constexpr const char* kFk[] = {"None", "Stuck at 0", "Stuck at 1", "Unknown (X)", "Not connected (Z)", "Inverted"};
        lbl("Fault");
        ui::studio_combo(ui_ctx_, "##FaultKind", fault_kind_, kFk, 6, fw, "How it is broken", !can, 30.0f);
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));

        if (ui::studio_button(ui_ctx_, "##FaultInj", {.label = "Break it", .tooltip = opts_.demo_mode ? "Apply this fault to a demo Pmod pin" : "Apply this fault to the running design", .tone = can ? ui::BtnTone::Selected : ui::BtnTone::Tonal, .disabled = !can})) {
            if (opts_.demo_mode) {
                const auto k = static_cast<FaultKind>(fault_kind_);
                if (k == FaultKind::none) clear_pin_fault(static_cast<uint32_t>(fault_net_));
                else inject_pin_fault(static_cast<uint32_t>(fault_net_), k);
            } else if (!controls_.command(pack_fault_inject({static_cast<uint32_t>(fault_net_), static_cast<FaultKind>(fault_kind_), 0xFFFFFFFFFFFFFFFFULL}))) {
                status_message_ = "Command queue full: fault inject dropped; retry"; status_is_error_ = true; show_toast(status_message_, true);
            }
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::studio_button(ui_ctx_, "##FaultClr", {.label = "Repair all", .icon = ui::IconId::Clear, .tooltip = "Remove every fault", .tone = ui::BtnTone::Tonal, .disabled = !can})) {
            if (opts_.demo_mode) {
                for (std::size_t i = 0; i < demo_pmod_faults_.size(); ++i) if (demo_pmod_faults_[i]) clear_pin_fault(kPmodBaseNetId + static_cast<uint32_t>(i));
            } else if (!controls_.command(pack_fault_clear(0xFFFFFFFFu))) {
                status_message_ = "Command queue full: fault clear dropped; retry"; status_is_error_ = true; show_toast(status_message_, true);
            }
        }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
        if (opts_.demo_mode) {
            bool any = false;
            {
                ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(13));
                for (std::size_t i = 0; i < demo_pmod_faults_.size(); ++i) {
                    if (!demo_pmod_faults_[i]) continue;
                    const uint32_t nid = kPmodBaseNetId + static_cast<uint32_t>(i);
                    const auto* pm = find_pmod_pin_meta(nid);
                    ImGui::BulletText("Net %u (%s): %s", nid, pm ? pm->name : "Pmod", pmod_fault_label(demo_pmod_faults_[i]));
                    any = true;
                }
            }
            if (!any) { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Nothing is broken. In the demo, only Pmod pins react."); }
        } else if (analyzer_status_.active_fault_mask) {
            ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(13));
            for (uint32_t i = 0; i < analyzer_max_nets; ++i) if (analyzer_status_.active_fault_mask & (1ULL << i)) {
                const auto nm = trace::analyzer_net_name(i);
                ImGui::BulletText("Net %u (%.*s): %s", i, static_cast<int>(nm.size()), nm.data(), fault_kind_name(static_cast<FaultKind>(analyzer_status_.net_fault_kind[i])).data());
            }
        } else {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), is_live ? "Nothing is broken." : "Open a project to try faults on your design.");
        }
    }

    ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
    ui::section_label(ui_ctx_, "Saved setup", false);
    {
        ui::ScopedCard card(ui_ctx_, "##CardWs");
        { ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(13)); ImGui::SetNextItemWidth(ui_ctx_.card.width); ImGui::InputText("##WsPath", workspace_path_buf_, sizeof(workspace_path_buf_)); }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(4.0f)));
        if (ui::studio_button(ui_ctx_, "##WsSave", {.label = "Save", .tooltip = "Save switches, trigger, camera, layout, probes and Pmod cards to this file", .tone = ui::BtnTone::Tonal})) save_workspace_file(workspace_path_buf_);
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::studio_button(ui_ctx_, "##WsLoad", {.label = "Load", .tooltip = "Restore the setup from this file", .tone = ui::BtnTone::Tonal})) (void)apply_workspace_file(workspace_path_buf_, false);
        if (!workspace_status_.empty()) { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", workspace_status_.c_str()); }
    }
}

void Bench3dApp::draw_command_palette(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float mw = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(490.0f), win_w - ui_ctx_.px(40.0f)));
    const float mh = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(410.0f), win_h - ui_ctx_.px(80.0f)));
    const ImVec2 mpos(std::max(0.0f, (win_w - mw) * 0.5f), std::max(ui_ctx_.px(56.0f), (win_h - mh) * 0.24f));
    {
        ui::ScopedWindow scrim("##PaletteScrim", ImVec2(0, 0), ImVec2(win_w, win_h),
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing,
            ImVec2(0, 0), 0.0f, -1.0f, ColorRgba(0, 0, 0, t.is_dark ? 0.44f : 0.24f));
        ui::draw_soft_shadow(ImGui::GetWindowDrawList(), mpos, ImVec2(mpos.x + mw, mpos.y + mh), ui_ctx_.px(12.0f), t.shadow_color, ui_ctx_.px(22.0f), ui_ctx_.px(6.0f));
        if (ImGui::InvisibleButton("##ScrimDismiss", ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)))) palette_open_ = false;
    }
    if (!palette_open_) return;

    std::optional<StudioCmd> run_cmd;
    {
        ui::ScopedWindow pal("##CommandPalette", mpos, ImVec2(mw, mh),
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings,
            ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)), ui_ctx_.px(12.0f), 1.0f, t.surface1.with_alpha(0.99f), t.border);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) palette_open_ = false;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        ui::draw_vector_icon(dl, ui::IconId::Search, ImVec2(sp.x + ui_ctx_.px(10.0f), sp.y + ui_ctx_.px(15.0f)), ui_ctx_.px(15.0f), ui::to_imu32(t.accent_primary));
        ImGui::SetCursorScreenPos(ImVec2(sp.x + ui_ctx_.px(28.0f), sp.y));
        if (palette_focus_input_) { ImGui::SetKeyboardFocusHere(); palette_focus_input_ = false; }
        ImGui::SetNextItemWidth(mw - ui_ctx_.px(56.0f));
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(14)); if (ImGui::InputTextWithHint("##PalQuery", "What do you want to do?", palette_query_, sizeof(palette_query_))) palette_sel_ = 0; }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
        ui::crisp_hline(dl, ui_ctx_, mpos.x + ui_ctx_.px(12.0f), mpos.x + mw - ui_ctx_.px(12.0f), ImGui::GetCursorScreenPos().y, ui::to_imu32(t.hairline));
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));

        const auto& cmds = palette_commands();
        struct Match { const PaletteCmdEntry* item; int score; std::size_t order; };
        std::vector<Match> matches; matches.reserve(cmds.size());
        const std::string_view q(palette_query_);
        for (std::size_t i = 0; i < cmds.size(); ++i) {
            if (const auto sc = fuzzy_match_score(std::string(cmds[i].category) + " " + cmds[i].label, q)) matches.push_back({&cmds[i], *sc, i});
        }
        if (!q.empty()) std::stable_sort(matches.begin(), matches.end(), [](const Match& a, const Match& b) { return a.score != b.score ? a.score > b.score : a.order < b.order; });

        bool knav = false;
        if (!matches.empty()) {
            const int n = static_cast<int>(matches.size());
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) { palette_sel_ = (palette_sel_ + 1) % n; knav = true; }
            else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) { palette_sel_ = (palette_sel_ + n - 1) % n; knav = true; }
            palette_sel_ = std::clamp(palette_sel_, 0, n - 1);
            if (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter)) run_cmd = matches[static_cast<std::size_t>(palette_sel_)].item->cmd;
        } else palette_sel_ = 0;

        if (ImGui::BeginChild("##PalList", ImVec2(0, std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(24.0f))), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
            ImDrawList* ldl = ImGui::GetWindowDrawList();
            const float rw = std::max(ui_ctx_.px(120.0f), ImGui::GetContentRegionAvail().x), rh = ui_ctx_.px(34.0f);
            std::string_view last_cat;
            if (matches.empty()) { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(14)); ImGui::TextColored(ui::to_imvec4(t.text_muted), "No command matches. Try a shorter word."); }
            for (std::size_t idx = 0; idx < matches.size(); ++idx) {
                const auto& c = *matches[idx].item;
                if (q.empty() && last_cat != c.category) { last_cat = c.category; ui::section_label(ui_ctx_, c.category, idx > 0u); }
                const ImVec2 rp0 = ImGui::GetCursorScreenPos(), rp1(rp0.x + rw, rp0.y + rh);
                ImGui::PushID(static_cast<int>(c.cmd));
                const bool clk = ImGui::InvisibleButton("##PalRow", ImVec2(rw, rh));
                const bool hov = ImGui::IsItemHovered();
                ImGui::PopID();
                if (hov) {
                    const ImVec2 md = ImGui::GetIO().MouseDelta;
                    if (std::abs(md.x) > 0.5f || std::abs(md.y) > 0.5f || clk) palette_sel_ = static_cast<int>(idx);
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                }
                const bool sel = static_cast<int>(idx) == palette_sel_;
                if (sel && knav) ImGui::SetScrollHereY(0.5f);
                if (sel) {
                    ldl->AddRectFilled(rp0, rp1, ui::to_imu32(t.surface3), ui_ctx_.px(6.5f));
                    ldl->AddRectFilled(ImVec2(rp0.x + ui_ctx_.px(2.0f), rp0.y + ui_ctx_.px(7.0f)), ImVec2(rp0.x + ui_ctx_.px(4.5f), rp1.y - ui_ctx_.px(7.0f)), ui::to_imu32(t.accent_primary), ui_ctx_.px(2.0f));
                }
                float tx = rp0.x + ui_ctx_.px(12.0f);
                if (!q.empty()) {
                    ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(12));
                    const ImVec2 cs = ImGui::CalcTextSize(c.category);
                    const float cw = cs.x + ui_ctx_.px(10.0f), ch = cs.y + ui_ctx_.px(4.0f);
                    const ImVec2 cp(tx, rp0.y + (rh - ch) * 0.5f);
                    ldl->AddRectFilled(cp, ImVec2(cp.x + cw, cp.y + ch), ui::to_imu32(t.surface2), ui_ctx_.px(4.0f));
                    ldl->AddText(ImVec2(std::round(cp.x + ui_ctx_.px(5.0f)), std::round(cp.y + (ch - cs.y) * 0.5f)), ui::to_imu32(t.text_secondary), c.category);
                    tx += cw + ui_ctx_.px(8.0f);
                }
                {
                    ui::ScopedFont sf(sel ? ui_ctx_.semi() : fonts_.sans, ui_ctx_.font_px(14));
                    ldl->AddText(ImVec2(std::round(tx), std::round(rp0.y + (rh - ImGui::CalcTextSize(c.label).y) * 0.5f)), ui::to_imu32(sel ? t.text_primary : t.text_secondary), c.label);
                }
                if (c.shortcut[0]) {
                    ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_px(12));
                    const ImVec2 ks = ImGui::CalcTextSize(c.shortcut);
                    const float kw = ks.x + ui_ctx_.px(10.0f), kh = ks.y + ui_ctx_.px(4.0f);
                    const ImVec2 kp(rp1.x - kw - ui_ctx_.px(8.0f), rp0.y + (rh - kh) * 0.5f);
                    ui::crisp_frame(ldl, ui_ctx_, kp, ImVec2(kp.x + kw, kp.y + kh), ui::to_imu32(t.surface2), ui::to_imu32(t.border), ui_ctx_.px(4.0f));
                    ldl->AddText(ImVec2(std::round(kp.x + ui_ctx_.px(5.0f)), std::round(kp.y + (kh - ks.y) * 0.5f)), ui::to_imu32(t.text_secondary), c.shortcut);
                }
                if (clk) run_cmd = c.cmd;
            }
        }
        ImGui::EndChild();
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12)); ImGui::TextColored(ui::to_imvec4(t.text_secondary), "\xE2\x86\x91 \xE2\x86\x93 to move  \xC2\xB7  Enter to run  \xC2\xB7  Esc to close"); }
    }
    if (run_cmd) {
        palette_open_ = false;
        execute_command(*run_cmd);
    }
}

} // namespace vzlab::bench3d_app

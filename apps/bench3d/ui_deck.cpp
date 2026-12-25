#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/deck_layout.hpp"
#include "imgui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <string>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

namespace {

constexpr std::array<const char*, 8> kSwPins{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
constexpr std::array<const char*, 8> kLdPins{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};
constexpr std::array<const char*, 4> kBayNames{"JA", "JB", "JC", "JD"};
constexpr const char* kDeckBayMenu = "##DeckBayMenu";
constexpr const char* kDot = " \xC2\xB7 ";

void draw_hl_ring(ImDrawList* dl, const ui::StudioUiContext& ctx, ImVec2 a, ImVec2 b, float r, ColorRgba col) {
    const float w = std::max(2.0f, ctx.stroke(2.0f)), o = w * 0.5f + ctx.px(1.0f);
    dl->AddRect(ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), ui::to_imu32(col), r + o, 0, w);
}

void draw_faceplate_lamp(ImDrawList* dl, const ui::StudioUiContext& ctx, ImVec2 c, float r, bool is_x, bool is_z, bool fault, float duty) {
    const ThemeTokens& t = *ctx.theme;
    const ColorRgba col = is_x ? t.warn : (is_z ? t.signal : t.live);
    const float glow = (is_x || is_z) ? 1.0f : std::clamp(duty, 0.0f, 1.0f);
    if (glow > 0.01f) {
        dl->AddCircleFilled(c, r * 1.75f, ui::to_imu32(col, 0.09f * glow), 32);
        dl->AddCircleFilled(c, r * 1.35f, ui::to_imu32(col, 0.22f * glow), 32);
        dl->AddCircleFilled(c, r, ui::to_imu32(ui::lerp_rgba(t.led_off_fill, col, std::pow(glow, 0.65f))), 28);
        dl->AddCircleFilled(ImVec2(c.x - r * 0.30f, c.y - r * 0.32f), r * 0.28f, ui::to_imu32(ColorRgba(1, 1, 1, 0.60f * glow)), 12);
    } else {
        dl->AddCircleFilled(c, r, ui::to_imu32(t.led_off_fill), 28);
        dl->AddCircle(c, r - ctx.stroke() * 0.5f, ui::to_imu32(t.led_off_ring, 0.55f), 28, ctx.stroke());
    }
    if (fault) dl->AddCircle(c, r + ctx.px(3.0f), ui::to_imu32(t.fault), 28, ctx.stroke(1.5f));
}

std::string fit_text(std::string s, float max_w) {
    if (ImGui::CalcTextSize(s.c_str()).x <= max_w) return s;
    while (s.size() > 1u) {
        s.pop_back();
        if (const std::string p = s + "\xE2\x80\xA6"; ImGui::CalcTextSize(p.c_str()).x <= max_w) return p;
    }
    return s;
}

} // namespace

bool Bench3dApp::handle_panel_button_input(unsigned bit, bool active) {
    const bool ok = bit < ui_btn_latched_.size(), lat = ok && ui_btn_latched_[bit];
    const ImGuiID id = ImGui::GetItemID();
    if (ok && ImGui::IsItemActivated()) {
        if (const bool sh = ImGui::GetIO().KeyShift; sh || lat) { set_ui_button_latch(bit, sh ? !lat : false); latch_consumed_item_ = id; }
    }
    const bool mom = ok && active && id != latch_consumed_item_;
    if (mom) panel_hold_req_[bit] = true;
    return mom;
}

bool Bench3dApp::draw_panel_button(unsigned bit, const char* id, const char* label, const char* tip, const SceneInput& sin, float sz, float w_l, int lbl_px) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const bool ok = bit < ui_btn_latched_.size(), lat = ok && ui_btn_latched_[bit];
    const bool down = bit < 16u && ((sin.buttons_val >> bit) & 1u);
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ui_ctx_.px(w_l > 0.0f ? w_l : sz);
    const bool active = ui::studio_button(ui_ctx_, id, {
        .label = label, .tooltip = tip, .tone = ui::BtnTone::Hold,
        .height = sz, .min_w = w_l, .label_px = lbl_px, .active = down || lat, .active_col = t.live});
    const bool mom = handle_panel_button_input(bit, active);
    if (ok && ui_btn_latched_[bit]) {
        const float br = ui_ctx_.px(2.5f);
        ImGui::GetWindowDrawList()->AddCircleFilled(ui_ctx_.snap(ImVec2(p0.x + w - br - ui_ctx_.px(4.0f), p0.y + br + ui_ctx_.px(4.0f))), br, ui::to_imu32(t.signal), 12);
    }
    return mom;
}

void Bench3dApp::draw_hardware_deck(const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float s = ui_ctx_.dpi_scale;
    ui::ScopedWindow win("##HardwareDeck", ImVec2(r.x, r.y), ImVec2(r.w, r.h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse, ImVec2(0, 0), 0.0f, 0.0f, t.chrome);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::hairline(dl, ui_ctx_, ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y));

    const DeckZoneRects z = compute_deck_zones(r.w, r.h, s);
    if (!z.valid) {
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
        const char* msg = "Enlarge the window to show the Hardware Deck";
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(ui_ctx_.snap(ImVec2(r.x + (r.w - ts.x) * 0.5f, r.y + (r.h - ts.y) * 0.5f)), ui::to_imu32(t.text_tertiary), msg);
        deck_bay_popup_ = -1;
        return;
    }

    const bool pwr = board_power_on_;
    auto abs_r = [&](const Rect& lr) noexcept { return Rect{r.x + lr.x, r.y + lr.y, lr.w, lr.h}; };
    const Rect zb = abs_r(z.bits), row_ld = abs_r(z.row_ld), row_ruler = abs_r(z.row_ruler), row_sw = abs_r(z.row_sw), row_pin = abs_r(z.row_pin);
    bool any_sw_bound = false;
    for (int b = 0; b < 8; ++b) any_sw_bound |= (rtl_bindings_.switch_bit(b) != nullptr);

    if (z.legend_visible()) {
        const float hx = ui_ctx_.snap(zb.x);
        if (z.readout_visible()) {
            const auto ldx = static_cast<uint8_t>((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & 0xFFu);
            const auto ldz = static_cast<uint8_t>((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & 0xFFu);
            struct Hdr { const char* name; const char* bus; Rect area; DeckBusReadout val; };
            const std::array<Hdr, 2> hdrs{{
                {"LEDs", "LD[7:0]", {zb.x, row_ld.y, z.bit_legend_w, row_ruler.y + row_ruler.h - row_ld.y},
                 format_deck_bus_readout(pwr ? sin.leds_val : uint8_t{0}, pwr ? ldx : uint8_t{0}, pwr ? ldz : uint8_t{0})},
                {"Switches", "SW[7:0]", {zb.x, row_sw.y, z.bit_legend_w, row_sw.h},
                 format_deck_bus_readout(sin.switches_val, sin.switches_x, sin.switches_z)},
            }};
            for (const auto& h : hdrs) {
                float nh = 0.0f; ImVec2 hs;
                { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); nh = ImGui::GetTextLineHeight(); }
                { ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_mono_px(20)); hs = ImGui::CalcTextSize(h.val.hex); }
                const float top = h.area.y + (h.area.h - nh - hs.y) * 0.5f, hy = ui_ctx_.snap(top + nh);
                { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ImVec2(hx, ui_ctx_.snap(top)), ui::to_imu32(t.text_secondary), h.name); }
                { ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_mono_px(20)); dl->AddText(ImVec2(hx, hy), ui::to_imu32(t.text_primary), h.val.hex); }
                if (z.readout_decimal()) {
                    ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(13));
                    dl->AddText(ui_ctx_.snap(ImVec2(hx + hs.x + ui_ctx_.px(8.0f), hy + (hs.y - ImGui::GetTextLineHeight()) * 0.72f)), ui::to_imu32(t.text_tertiary), h.val.dec);
                }
                ImGui::SetCursorScreenPos(ImVec2(h.area.x, h.area.y)); ImGui::Dummy(ImVec2(h.area.w, h.area.h));
                if (ImGui::IsItemHovered()) ui::studio_tooltip(ui_ctx_, (std::string(h.bus) + " = " + h.val.hex + kDot + h.val.bin + kDot + h.val.dec).c_str());
            }
        }
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(12));
        auto leg = [&](const char* txt, const Rect& row) {
            dl->AddText(ImVec2(hx, ui_ctx_.snap(row.y + (row.h - ImGui::CalcTextSize(txt).y) * 0.5f)), ui::to_imu32(t.text_tertiary), txt);
        };
        if (!z.readout_visible()) { leg("LEDs", row_ld); leg("SW", row_sw); }
        leg(any_sw_bound ? "Port" : "Pin", row_pin);
    }

    const bool led_fault = (sin.fault_mask_64 & (1ULL << 18u)) != 0u;
    const HighlightTarget ring = deck_ring_target();
    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool win_hov = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
    for (int i = 0; i < 8; ++i) {
        const int b = 7 - i;
        const auto bi = static_cast<std::size_t>(b);
        const Rect col = abs_r(z.bit_column(i));
        const float cx = col.x + col.w * 0.5f;
        const bool is_x = pwr && ((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & (1u << b));
        const bool is_z = pwr && ((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & (1u << b));
        const bool is_f = sin.has_visual_state ? ((sin.led_fault_mask & (1u << b)) != 0u) : led_fault;
        const float duty = !pwr ? 0.0f : (sin.has_visual_state ? std::clamp(sin.led_duty[bi], 0.0f, 1.0f) : (((sin.leds_val >> b) & 1u) ? 1.0f : 0.0f));
        const bool sw_on = ((sin.switches_val >> b) & 1u) != 0u;

        // LED lamp
        char lst[16], ltip[128];
        if (!pwr) std::snprintf(lst, sizeof(lst), "board off");
        else if (is_x) std::snprintf(lst, sizeof(lst), "X");
        else if (is_z) std::snprintf(lst, sizeof(lst), "Z");
        else if (sin.has_visual_state) { const int p = static_cast<int>(std::lround(duty * 100.0f)); if (p <= 0) std::snprintf(lst, sizeof(lst), "OFF"); else std::snprintf(lst, sizeof(lst), "%d%%", p); }
        else std::snprintf(lst, sizeof(lst), "%s", duty > 0.5f ? "ON" : "OFF");
        if (const auto* rb = rtl_bindings_.led_bit(b)) std::snprintf(ltip, sizeof(ltip), "LD%d%s%s%s%s%s%s", b, kDot, kLdPins[bi], kDot, rtl_bindings_.bit_label(*rb).c_str(), kDot, lst);
        else std::snprintf(ltip, sizeof(ltip), "LD%d%s%s%s%s", b, kDot, kLdPins[bi], kDot, lst);
        const ImVec2 lc = ui_ctx_.snap(ImVec2(cx, row_ld.y + row_ld.h * 0.5f));
        draw_faceplate_lamp(dl, ui_ctx_, lc, z.lamp_r, is_x, is_z, is_f, duty);
        if (ring.lights_led(b)) dl->AddCircle(lc, z.lamp_r + ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 20, std::max(2.0f, ui_ctx_.stroke(2.0f)));
        ImGui::SetCursorScreenPos(ImVec2(col.x, row_ld.y)); ImGui::Dummy(ImVec2(col.w, row_ld.h));
        if (ImGui::IsItemHovered()) { ui::studio_tooltip(ui_ctx_, ltip); deck_hover_next_ = highlight_from_deck_led(b); }

        // Bit ruler
        {
            char idx[4]; std::snprintf(idx, sizeof(idx), "%d", b);
            ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_mono_px(14));
            const ImVec2 ts = ImGui::CalcTextSize(idx);
            dl->AddText(ui_ctx_.snap(ImVec2(cx - ts.x * 0.5f, row_ruler.y + (row_ruler.h - ts.y) * 0.5f)), ui::to_imu32(t.text_secondary, 0.90f), idx);
        }

        // Slide switch
        char sid[16], stip[160], key[4];
        std::snprintf(sid, sizeof(sid), "##DeckSw%d", b); std::snprintf(key, sizeof(key), "%d", i + 1);
        if (const auto* rb = rtl_bindings_.switch_bit(b))
            std::snprintf(stip, sizeof(stip), "SW%d%s%s%s%s%s%s%sclick or press %s", b, kDot, kSwPins[bi], kDot, rtl_bindings_.bit_label(*rb).c_str(), kDot, sw_on ? "ON (1)" : "OFF (0)", kDot, key);
        else std::snprintf(stip, sizeof(stip), "SW%d%s%s%s%s%sclick or press %s", b, kDot, kSwPins[bi], kDot, sw_on ? "ON (1)" : "OFF (0)", kDot, key);
        ImGui::SetCursorScreenPos(ImVec2(col.x, row_sw.y));
        if (ui::vertical_slide_switch(ui_ctx_, sid, sw_on, col.w, stip, z.switch_w / s, row_sw.h / s)) toggle_switch(static_cast<unsigned>(b));
        const float sw_w = ui_ctx_.snap(z.switch_w);
        const ImVec2 sa(ui_ctx_.snap(cx - sw_w * 0.5f), row_sw.y);
        if (ring.lights_sw(b)) draw_hl_ring(dl, ui_ctx_, sa, ImVec2(sa.x + sw_w, row_sw.y + row_sw.h), ui_ctx_.px(3.0f), t.signal);
        if (win_hov && mouse.x >= col.x && mouse.x <= col.x + col.w && mouse.y >= row_sw.y && mouse.y <= row_sw.y + row_sw.h) deck_hover_next_ = highlight_from_deck_sw(b);
        if (ui_ctx_.shortcut_xray) ui::draw_xray_badge(dl, ui_ctx_, ImVec2(cx, row_sw.y + row_sw.h * 0.5f), key);
    }

    // PIN / PORT row
    {
        std::array<ArPinBit, 8> cols{}; std::array<int, 8> totals{};
        for (int i = 0; i < 8; ++i) {
            if (const auto* rb = rtl_bindings_.switch_bit(7 - i)) {
                auto& c = cols[static_cast<std::size_t>(i)];
                c = {ArPinGroup::Switch, 7 - i, rb->port, rb->port_bit, false, false, rb->range};
                for (const auto& o : rtl_bindings_.rows()) totals[static_cast<std::size_t>(i)] += (o.on_board && o.port == rb->port) ? 1 : 0;
            }
        }
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        auto measure = [](const std::string& txt) { return ImGui::CalcTextSize(txt.c_str()).x; };
        for (const auto& sp : deck_port_spans(cols, totals)) {
            const Rect c0 = abs_r(z.bit_column(sp.first_col)), c1 = abs_r(z.bit_column(sp.last_col));
            const float x0 = c0.x, x1 = c1.x + c1.w;
            if (!sp.bound) {
                const std::string pin = any_sw_bound ? "\xE2\x80\x94" : fit_label_keep_suffix(kSwPins[static_cast<std::size_t>(7 - sp.first_col)], {}, x1 - x0, measure);
                const ImVec2 ts = ImGui::CalcTextSize(pin.c_str());
                dl->AddText(ui_ctx_.snap(ImVec2((x0 + x1 - ts.x) * 0.5f, row_pin.y + (row_pin.h - ts.y) * 0.5f)),
                            ui::to_imu32(t.text_tertiary, any_sw_bound ? 0.70f : 1.0f), pin.c_str());
                continue;
            }
            const std::string lbl = fit_label_keep_suffix(sp.text, sp.suffix, x1 - x0, measure);
            const ImVec2 ts = ImGui::CalcTextSize(lbl.c_str());
            dl->AddText(ui_ctx_.snap(ImVec2((x0 + x1 - ts.x) * 0.5f, row_pin.y + (row_pin.h - ts.y) * 0.5f)), ui::to_imu32(t.signal), lbl.c_str());
            const float by = ui_ctx_.snap(row_pin.y - std::max(ui_ctx_.hairline(), ui_ctx_.px(1.0f)));
            const float bx0 = ui_ctx_.snap(x0 + ui_ctx_.px(3.0f)), bx1 = ui_ctx_.snap(x1 - ui_ctx_.px(3.0f));
            const ImU32 bc = ui::to_imu32(t.signal, 0.55f);
            ui::crisp_hline(dl, ui_ctx_, bx0, bx1, by, bc);
            ui::crisp_vline(dl, ui_ctx_, bx0, by, by + ui_ctx_.px(3.0f), bc);
            ui::crisp_vline(dl, ui_ctx_, bx1 - ui_ctx_.hairline(), by, by + ui_ctx_.px(3.0f), bc);
        }
    }

    // D-pad plate
    {
        const Rect pl = abs_r(z.dpad);
        const float lb = z.dpad_lobe, rad = ui_ctx_.px(9.0f);
        const ColorRgba pc = composite_over(t.hover.with_alpha(std::min(1.0f, t.hover.a * 1.5f)), t.chrome);
        ui::crisp_frame(dl, ui_ctx_, ImVec2(pl.x, pl.y + lb), ImVec2(pl.x + pl.w, pl.y + lb * 2.0f), ui::to_imu32(pc), 0u, rad);
        ui::crisp_frame(dl, ui_ctx_, ImVec2(pl.x + lb, pl.y), ImVec2(pl.x + lb * 2.0f, pl.y + pl.h), ui::to_imu32(pc), 0u, rad);
        struct Key { unsigned bit; const char* id; const char* g; const char* nm; const char* pin; const char* key; };
        static constexpr std::array<Key, 5> kKeys{{
            {4u, "##DeckBtnU", "\xE2\x86\x91", "BTNU", "T18", "\xE2\x86\x91"}, {2u, "##DeckBtnL", "\xE2\x86\x90", "BTNL", "N15", "\xE2\x86\x90"},
            {3u, "##DeckBtnR", "\xE2\x86\x92", "BTNR", "R18", "\xE2\x86\x92"}, {1u, "##DeckBtnD", "\xE2\x86\x93", "BTND", "R16", "\xE2\x86\x93"},
            {0u, "##DeckBtnC", "", "BTNC", "P16", "\xE2\x86\xB5"},
        }};
        for (const auto& k : kKeys) {
            const Rect kr = abs_r(z.dpad_hit(static_cast<int>(k.bit)));
            const ImVec2 k0 = ui_ctx_.snap(ImVec2(kr.x, kr.y)), k1 = ui_ctx_.snap(ImVec2(kr.x + kr.w, kr.y + kr.h)), kc((k0.x + k1.x) * 0.5f, (k0.y + k1.y) * 0.5f);
            ImGui::SetCursorScreenPos(k0);
            ImGui::InvisibleButton(k.id, ImVec2(k1.x - k0.x, k1.y - k0.y), ImGuiButtonFlags_EnableNav);
            const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive(), foc = ui::show_keyboard_focus_ring();
            if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); deck_hover_next_ = highlight_from_deck_btn(static_cast<int>(k.bit)); }
            const bool lat = ui_btn_latched_[k.bit], bdn = ((sin.buttons_val >> k.bit) & 1u) != 0u, dn = bdn || held || lat;
            if (hov) {
                std::string tip = std::string(k.nm) + kDot + k.pin + kDot + k.key;
                if (const auto* rb = rtl_bindings_.button_bit(static_cast<int>(k.bit))) tip += kDot + rtl_bindings_.bit_label(*rb);
                tip += "\nHold to press \xC2\xB7 Shift+Click latches";
                ui::studio_tooltip(ui_ctx_, tip.c_str());
            }
            (void)handle_panel_button_input(k.bit, held);

            if (k.bit == 0u) {
                const float cr = z.dpad_center_d * 0.5f;
                ColorRgba disc = dn ? composite_over(t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 2.0f)), pc)
                                    : (t.is_dark ? composite_over(ColorRgba(1, 1, 1, 0.15f), t.raised) : t.raised);
                if (!dn && hov) disc = ui::lerp_rgba(disc, t.text_secondary, 0.10f);
                if (!dn) dl->AddCircleFilled(ImVec2(kc.x, kc.y + ui_ctx_.hairline()), cr, IM_COL32(0, 0, 0, t.is_dark ? 140 : 50), 28);
                dl->AddCircleFilled(kc, cr, ui::to_imu32(disc), 28);
                if (bdn || held) dl->AddCircleFilled(kc, ui_ctx_.px(5.0f), ui::to_imu32(t.live), 20);
                if (lat) dl->AddCircle(kc, cr - ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 24, ui_ctx_.stroke(1.5f));
                if (foc) dl->AddCircle(kc, cr + ui_ctx_.px(3.0f), ui::to_imu32(t.focus), 28, std::max(2.0f, ui_ctx_.px(2.0f)));
                if (ring.lights_btn(0)) dl->AddCircle(kc, cr + ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 28, std::max(2.0f, ui_ctx_.stroke(2.0f)));
            } else {
                if (dn || hov) ui::crisp_frame(dl, ui_ctx_, k0, k1, ui::to_imu32(dn ? t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 1.6f)) : t.hover), 0u, ui_ctx_.px(6.0f));
                {
                    ui::ScopedFont sf(ui_ctx_.mono_bold(), ui_ctx_.font_mono_px(18));
                    const ImVec2 gs = ImGui::CalcTextSize(k.g);
                    dl->AddText(ui_ctx_.snap(ImVec2(kc.x - gs.x * 0.5f, kc.y - gs.y * 0.5f)), ui::to_imu32((bdn || held) ? t.live : (hov ? t.text_primary : t.text_secondary)), k.g);
                }
                if (lat) {
                    const float o = ui_ctx_.px(5.0f);
                    const ImVec2 dc(k.bit == 2u ? k0.x + o : (k.bit == 3u ? k1.x - o : kc.x), k.bit == 4u ? k0.y + o : (k.bit == 1u ? k1.y - o : kc.y));
                    dl->AddCircleFilled(dc, ui_ctx_.px(2.25f), ui::to_imu32(t.signal), 10);
                }
                if (foc) ui::draw_focus_ring(ui_ctx_, dl, k0, k1, ui_ctx_.px(6.0f));
                if (ring.lights_btn(static_cast<int>(k.bit))) draw_hl_ring(dl, ui_ctx_, k0, k1, ui_ctx_.px(6.0f), t.signal);
            }
            if (ui_ctx_.shortcut_xray) ui::draw_xray_badge(dl, ui_ctx_, kc, k.key);
        }
    }

    draw_deck_pmod_rack(z, r, sin);
}

void Bench3dApp::draw_deck_bay_menu_items(int b) {
    const ThemeTokens& t = *ui_ctx_.theme;
    b = std::clamp(b, 0, 3);
    const auto& pc = pmod_cards_;
    auto blk = [&](int bay, bool ao, bool aa, bool as) -> const char* {
        if (!ao && pc.oled_port == bay) return "OLED";
        if (!aa && pc.acl_port == bay) return "ACL";
        if (!as && (pc.ssd_port == bay || pc.ssd_dual_port == bay)) return "SSD";
        return nullptr;
    };
    ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
    char wh[80]{}, wf[80]{};
    auto item = [&](const char* lbl, bool sel, const char* bby) {
        const bool en = !bby, hit = ImGui::MenuItem(lbl, nullptr, sel, en);
        if (!en) {
            if (!wf[0]) std::snprintf(wf, sizeof(wf), "Occupied by Pmod %s \xE2\x80\x94 detach it first", bby);
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) std::snprintf(wh, sizeof(wh), "Occupied by Pmod %s \xE2\x80\x94 detach it first", bby);
        }
        return hit && en;
    };
    if (item("Pmod OLED  \xC2\xB7  128\xC3\x97" "32 display", pc.oled_port == b, blk(b, true, false, false))) set_pmod_oled_port(b);
    if (item("Pmod ACL  \xC2\xB7  accelerometer", pc.acl_port == b, blk(b, false, true, false))) set_pmod_acl_port(b);
    if (item("Pmod SSD  \xC2\xB7  single header", pc.ssd_port == b && pc.ssd_dual_port < 0, blk(b, false, false, true))) set_pmod_ssd_port(b, -1);
    const int lo = (b < 2) ? 0 : 2, hi = lo + 1;
    char dlbl[48]; std::snprintf(dlbl, sizeof(dlbl), "Pmod SSD  \xC2\xB7  dual %s+%s", kBayNames[static_cast<std::size_t>(lo)], kBayNames[static_cast<std::size_t>(hi)]);
    const char* db = blk(lo, false, false, true); if (!db) db = blk(hi, false, false, true);
    if (item(dlbl, pc.ssd_port == lo && pc.ssd_dual_port == hi, db)) set_pmod_ssd_port(lo, hi);
    ImGui::Separator();
    if (ImGui::MenuItem("Detach", nullptr, false, pmod_bay_occupant(b) != nullptr)) detach_pmod_bay(b);
    if (wf[0]) {
        ui::ScopedFont sf2(fonts_.sans, ui_ctx_.font_px(12));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_ctx_.px(212.0f));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", wh[0] ? wh : wf);
        ImGui::PopTextWrapPos();
    }
}

void Bench3dApp::draw_deck_pmod_rack(const DeckZoneRects& z, const Rect& r, const SceneInput& sin) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float menu_w = ui_ctx_.px(236.0f), disp_w = ImGui::GetIO().DisplaySize.x;
    auto anchor = [&](float x, float top) { return ImVec2(std::clamp(x, ui_ctx_.px(8.0f), std::max(ui_ctx_.px(8.0f), disp_w - menu_w - ui_ctx_.px(8.0f))), top - ui_ctx_.px(6.0f)); };
    auto begin_menu = [&](const char* id, float min_w) {
        ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, 0.0f), ImVec2(ui_ctx_.px(300.0f), FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.raised));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(composite_over(t.hairline_float, t.raised)));
        return ImGui::BeginPopup(id);
    };

    if (z.rack == DeckRack::Overflow) {
        const Rect& lr = z.pmod_rack;
        const ImVec2 p0 = ui_ctx_.snap(ImVec2(r.x + lr.x, r.y + lr.y)), p1 = ui_ctx_.snap(ImVec2(r.x + lr.x + lr.w, r.y + lr.y + lr.h));
        ImGui::SetCursorScreenPos(p0);
        const bool clk = ImGui::InvisibleButton("##DeckPmodOverflow", ImVec2(p1.x - p0.x, p1.y - p0.y), ImGuiButtonFlags_EnableNav);
        const bool hov = ImGui::IsItemHovered(), open = ImGui::IsPopupOpen("##DeckBayOverflow");
        if (ImGui::IsItemActive() || open || hov) ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32((ImGui::IsItemActive() || open) ? t.pressed : t.hover), 0u, ui_ctx_.px(6.0f));
        if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, p0, p1, ui_ctx_.px(6.0f));
        if (hov) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        const float cx = (p0.x + p1.x) * 0.5f;
        { ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12)); dl->AddText(ui_ctx_.snap(ImVec2(cx - ImGui::CalcTextSize("PMOD").x * 0.5f, p0.y + ui_ctx_.px(8.0f))), ui::to_imu32(t.text_tertiary), "PMOD"); }
        const float pw = ui_ctx_.px(10.0f), ph = ui_ctx_.px(7.0f), pg = ui_ctx_.px(3.0f), gy0 = (p0.y + p1.y) * 0.5f - ph - pg * 0.5f;
        std::string occs;
        for (int b = 0; b < 4; ++b) {
            const ImVec2 a = ui_ctx_.snap(ImVec2(cx + (b % 2 == 0 ? -pw - pg * 0.5f : pg * 0.5f), gy0 + static_cast<float>(b / 2) * (ph + pg)));
            const ImVec2 c(a.x + ui_ctx_.px_snap(10.0f), a.y + ui_ctx_.px_snap(7.0f));
            const char* occ = pmod_bay_occupant(b);
            ui::crisp_frame(dl, ui_ctx_, a, c, ui::to_imu32(occ ? t.signal : t.well), 0u, ui_ctx_.px(2.0f));
            if (!occ) dl->AddRect(a, c, ui::to_imu32(t.text_tertiary, 0.6f), ui_ctx_.px(2.0f), 0, ui_ctx_.hairline());
            else { if (!occs.empty()) occs += ", "; occs += std::string(occ) + " on " + kBayNames[static_cast<std::size_t>(b)]; }
            if (deck_ring_target().lights_pmod_bay(b)) draw_hl_ring(dl, ui_ctx_, a, c, ui_ctx_.px(2.0f), t.signal);
        }
        ui::draw_chevron_down(dl, ImVec2(cx, p1.y - ui_ctx_.px(14.0f)), ui_ctx_.px(8.0f), ui::to_imu32(hov ? t.text_primary : t.text_secondary));
        if (hov && !open) {
            ui::studio_tooltip(ui_ctx_, ("Pmod headers JA\xE2\x80\x93JD" + std::string(kDot) + (occs.empty() ? "none attached" : occs) + kDot + "click to attach or detach").c_str());
            deck_hover_next_ = highlight_from_deck_pmod(0);
        }
        if (clk) { ImGui::OpenPopup("##DeckBayOverflow"); ImGui::SetNextWindowPos(anchor(p0.x, p0.y), ImGuiCond_Always, ImVec2(0, 1)); }
        if (begin_menu("##DeckBayOverflow", ui_ctx_.px(180.0f))) {
            ui::section_label(ui_ctx_, "Pmod headers", false);
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            for (int b = 0; b < 4; ++b) {
                char lbl[48]; std::snprintf(lbl, sizeof(lbl), "%s%s%s###DeckOvBay%d", kBayNames[static_cast<std::size_t>(b)], kDot, pmod_bay_occupant(b) ? pmod_bay_occupant(b) : "empty", b);
                if (ImGui::BeginMenu(lbl)) { draw_deck_bay_menu_items(b); ImGui::EndMenu(); }
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(2); ImGui::PopStyleVar(2);
        deck_bay_popup_ = -1;
        return;
    }

    const bool grid = z.rack == DeckRack::Grid;
    bool open_now = false; ImVec2 menu_pos{};
    for (int b = 0; b < 4; ++b) {
        const Rect lb = z.rack_bay(b);
        const ImVec2 p0 = ui_ctx_.snap(ImVec2(r.x + lb.x, r.y + lb.y)), p1 = ui_ctx_.snap(ImVec2(r.x + lb.x + lb.w, r.y + lb.y + lb.h));
        const char* occ = pmod_bay_occupant(b), *bn = kBayNames[static_cast<std::size_t>(b)];
        const float hp = grid ? ui_ctx_.px(2.0f) : 0.0f, rad = ui_ctx_.px(grid ? 6.0f : 8.0f);
        const ImVec2 h0(p0.x - hp, p0.y - hp), h1(p1.x + hp, p1.y + hp);
        char id[20]; std::snprintf(id, sizeof(id), "##DeckBay%d", b);
        ImGui::SetCursorScreenPos(h0);
        const bool clk = ImGui::InvisibleButton(id, ImVec2(h1.x - h0.x, h1.y - h0.y), ImGuiButtonFlags_EnableNav);
        const bool hov = ImGui::IsItemHovered(), held = ImGui::IsItemActive(), mhere = (deck_bay_popup_ == b && ImGui::IsPopupOpen(kDeckBayMenu));
        if (hov) { ImGui::SetMouseCursor(ImGuiMouseCursor_Hand); deck_hover_next_ = highlight_from_deck_pmod(b); }
        if (!grid) ui::crisp_frame(dl, ui_ctx_, h0, h1, ui::to_imu32(occ ? t.raised : t.chrome), ui::to_imu32(composite_over(mhere ? t.accent.with_alpha(0.9f) : t.hairline_float, t.chrome)), rad);
        if (held || mhere || hov) ui::crisp_frame(dl, ui_ctx_, h0, h1, ui::to_imu32((held || mhere) ? t.pressed : t.hover), 0u, rad);
        if (ui::show_keyboard_focus_ring()) ui::draw_focus_ring(ui_ctx_, dl, h0, h1, rad);

        const float pad = grid ? 0.0f : z.bay_pad, ly = p0.y + pad;
        float nw = 0.0f;
        {
            ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(grid ? 12 : 14));
            const ImVec2 ns = ImGui::CalcTextSize(bn); nw = ns.x;
            dl->AddText(ui_ctx_.snap(ImVec2(p0.x + pad, ly + (z.bay_label_h - ns.y) * 0.5f)), ui::to_imu32(t.text_primary), bn);
        }
        {
            ui::ScopedFont sf(occ ? ui_ctx_.semi() : fonts_.sans, ui_ctx_.font_px(12));
            const bool lit = hov || mhere;
            const std::string ex = fit_text(occ ? occ : (grid && !lit ? "" : "Add"), (p1.x - p0.x) - pad * 2.0f - nw - ui_ctx_.px(6.0f));
            const ImVec2 es = ImGui::CalcTextSize(ex.c_str());
            dl->AddText(ui_ctx_.snap(ImVec2(p1.x - pad - es.x, ly + (z.bay_label_h - es.y) * 0.5f)), ui::to_imu32(occ ? t.signal : (lit ? t.text_primary : t.text_tertiary)), ex.c_str());
        }

        const Rect hr = z.bay_header(b);
        const ImVec2 hh0 = ui_ctx_.snap(ImVec2(r.x + hr.x, r.y + hr.y)), hh1 = ui_ctx_.snap(ImVec2(r.x + hr.x + hr.w, r.y + hr.y + hr.h));
        ui::crisp_frame(dl, ui_ctx_, hh0, hh1, ui::to_imu32(t.well), 0u, ui_ctx_.px(3.0f));
        const float half = std::max(ui_ctx_.px(1.5f), std::round(z.pin_pitch * 0.32f * ui_ctx_.safe_fb_scale()) / ui_ctx_.safe_fb_scale()), hl = ui_ctx_.hairline();
        for (int row = 0; row < 2; ++row) {
            for (int c = 0; c < 6; ++c) {
                const ImVec2 pc = ui_ctx_.snap(ImVec2(hh0.x + z.housing_pad + z.pin_pitch * (static_cast<float>(c) + 0.5f),
                                                      hh0.y + z.housing_pad + z.pin_pitch * (static_cast<float>(row) + 0.5f)));
                const ImVec2 q0(pc.x - half, pc.y - half), q1(pc.x + half, pc.y + half);
                if (c >= 4) {
                    dl->AddRectFilled(q0, q1, ui::to_imu32(t.text_tertiary.with_alpha(!board_power_on_ ? 0.18f : (c == 4 ? 0.22f : 0.34f))));
                    continue;
                }
                const DeckPinStyle st = deck_pmod_pin_style(sin.pmod_pins[static_cast<std::size_t>(b * 8 + row * 4 + c)], sin.has_pmod_visual);
                if (st.body == DeckPinBody::High) dl->AddRectFilled(q0, q1, ui::to_imu32(t.signal));
                else if (st.body == DeckPinBody::Low) dl->AddRectFilled(q0, q1, ui::to_imu32(t.text_tertiary.with_alpha(0.55f)));
                else if (st.body == DeckPinBody::X) {
                    dl->AddRectFilled(q0, q1, ui::to_imu32(t.warn));
                    dl->AddRectFilled(ImVec2(pc.x - half * 0.4f, pc.y - half * 0.4f), ImVec2(pc.x + half * 0.4f, pc.y + half * 0.4f), ui::to_imu32(t.well));
                } else if (st.body == DeckPinBody::Z) dl->AddRect(q0, q1, ui::to_imu32(t.text_secondary), 0.0f, 0, std::max(hl, ui_ctx_.px(1.0f)));
                else dl->AddRectFilled(q0, q1, ui::to_imu32(occ ? t.signal.with_alpha(0.42f) : t.text_tertiary.with_alpha(0.55f)));
                if (st.rim > 0.0f) {
                    const float o = std::max(hl, ui_ctx_.px(1.0f)) + hl;
                    dl->AddRect(ImVec2(q0.x - o, q0.y - o), ImVec2(q1.x + o, q1.y + o), ui::to_imu32(t.text_primary, 0.30f + 0.70f * std::clamp(st.rim, 0.0f, 1.0f)), 0.0f, 0, hl);
                }
                if (st.fault) dl->AddLine(ImVec2(q0.x - hl, q1.y + hl), ImVec2(q1.x + hl, q0.y - hl), ui::to_imu32(t.fault), std::max(1.5f * hl, ui_ctx_.px(1.25f)));
            }
        }
        if (deck_ring_target().lights_pmod_bay(b)) draw_hl_ring(dl, ui_ctx_, hh0, hh1, ui_ctx_.px(3.0f), t.signal);
        if (hov && !mhere && !clk) {
            char tip[160];
            std::snprintf(tip, sizeof(tip), occ ? "%s \xC2\xB7 Pmod %s attached \xC2\xB7 click to change or detach\nPin: bright = high \xC2\xB7 dim = low \xC2\xB7 hollow = Z \xC2\xB7 rim = activity"
                                                : "%s \xC2\xB7 empty Pmod header \xC2\xB7 click to attach a module\nPin: bright = high \xC2\xB7 dim = low \xC2\xB7 hollow = Z \xC2\xB7 rim = activity",
                          bn, occ ? occ : "");
            ui::studio_tooltip(ui_ctx_, tip);
        }
        if (clk) { deck_bay_popup_ = b; ImGui::OpenPopup(kDeckBayMenu); menu_pos = anchor(p0.x, h0.y); open_now = true; }
    }
    if (open_now) ImGui::SetNextWindowPos(menu_pos, ImGuiCond_Always, ImVec2(0, 1));
    if (begin_menu(kDeckBayMenu, menu_w)) {
        const int b = std::clamp(deck_bay_popup_, 0, 3);
        char title[48]; std::snprintf(title, sizeof(title), "Pmod header %s", kBayNames[static_cast<std::size_t>(b)]);
        ui::section_label(ui_ctx_, title, false);
        draw_deck_bay_menu_items(b);
        ImGui::EndPopup();
    } else if (deck_bay_popup_ >= 0) deck_bay_popup_ = -1;
    ImGui::PopStyleColor(2); ImGui::PopStyleVar(2);
}

} // namespace vzlab::bench3d_app

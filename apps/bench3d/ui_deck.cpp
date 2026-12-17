// Tactile Hardware Deck: the always-visible strip under the 3D board (Bench / Video).
//
// Zone geometry comes from bench/3d/deck_layout.hpp (headless-tested); this file only draws.
// Zones, left to right:
//   1. LD7..LD0 lamps, live switch digits, SW7..SW0 slide switches, [1]..[8] keycaps, pins
//   2. Recessed SW / LD bus readouts
//   3. 5-way D-pad (click-hold = momentary, Shift+Click = latch)
//   4. JA | JB | JC | JD Pmod rack with attach / detach popover

#include "app.hpp"
#include "net_meta.hpp"

#include "bench/3d/deck_layout.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

namespace {

// Indexed by bit (0..7).
constexpr std::array<const char*, 8> kDeckSwPins{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
constexpr std::array<const char*, 8> kDeckLdPins{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};

// HighlightBus ring: 2 pt signal-cyan outline around a Deck control lit from another surface.
void draw_deck_hl_ring(ImDrawList* dl, const ui::StudioUiContext& ctx, ImVec2 a, ImVec2 b, float rounding, ColorRgba col) {
    const float w = std::max(2.0f, ctx.stroke(2.0f));
    const float o = w * 0.5f + ctx.px(1.0f);
    dl->AddRect(ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), ui::to_imu32(col), rounding + o, 0, w);
}
constexpr std::array<const char*, 4> kDeckBayNames{"JA", "JB", "JC", "JD"};
constexpr const char* kDeckBayMenu = "##DeckBayMenu";
constexpr float kPi = 3.14159265358979f;

// Small padlock glyph centred on c; size = overall glyph height.
void draw_padlock(ImDrawList* dl, ImVec2 c, float size, ImU32 col) {
    const float bw = size * 0.72f;
    const float bh = size * 0.50f;
    const ImVec2 b0(c.x - bw * 0.5f, c.y - bh * 0.5f + size * 0.18f);
    const ImVec2 b1(b0.x + bw, b0.y + bh);
    const float shackle_r = bw * 0.30f;
    const float th = std::max(1.0f, size * 0.13f);
    dl->PathArcTo(ImVec2(c.x, b0.y), shackle_r, kPi, 2.0f * kPi, 10);
    dl->PathStroke(col, ImDrawFlags_None, th);
    dl->AddRectFilled(b0, b1, col, size * 0.08f);
}

// Compact board LED: off = well fill + control-contrast ring, lit = emerald body + halo.
void draw_deck_lamp(
    ImDrawList* dl,
    const ui::StudioUiContext& ctx,
    ImVec2 c,
    float r,
    bool is_x,
    bool is_z,
    bool fault,
    float duty) {
    const ThemeTokens& t = *ctx.theme;
    const float ring_w = ctx.stroke(ctx.px(1.25f));
    ColorRgba col = t.led_off_fill;
    float glow = 0.0f;
    if (is_x) {
        col = t.accent_primary;
        glow = 1.0f;
    } else if (is_z) {
        col = ColorRgba::from_hex_string("#4EA8FF");
        glow = 1.0f;
    } else if (duty > 0.01f) {
        col = ui::lerp_rgba(t.led_off_fill, t.accent_live, std::pow(std::clamp(duty, 0.0f, 1.0f), 0.65f));
        glow = std::clamp(duty, 0.0f, 1.0f);
    }
    if (glow > 0.0f) {
        dl->AddCircleFilled(c, r + ctx.px(4.0f), ui::to_imu32(col, (t.is_dark ? 0.22f : 0.18f) * glow), 24);
        dl->AddCircleFilled(c, r + ctx.px(2.0f), ui::to_imu32(col, (t.is_dark ? 0.30f : 0.24f) * glow), 24);
        dl->AddCircleFilled(c, r, ui::to_imu32(col), 24);
        if (glow < 0.35f) {
            dl->AddCircle(c, r - ring_w * 0.5f, ui::to_imu32(t.border_control, 1.0f - glow * 2.0f), 24, ring_w);
        }
        dl->AddCircleFilled(
            ImVec2(c.x - r * 0.30f, c.y - r * 0.30f), r * 0.28f,
            ui::to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, 0.62f * glow)), 12);
    } else {
        dl->AddCircleFilled(c, r, ui::to_imu32(t.led_off_fill), 24);
        // border_control guarantees >= 3:1 against the deck surface (WCAG 1.4.11).
        dl->AddCircle(c, r - ring_w * 0.5f, ui::to_imu32(t.border_control), 24, ring_w);
    }
    if (fault) {
        dl->AddCircle(c, r + ctx.px(2.5f), ui::to_imu32(t.accent_danger), 24, ctx.stroke(ctx.px(1.5f)));
    }
}

// "1010_0101" with X / Z placeholders, "A5" hex (X / Z per nibble) and decimal.
void format_bus_readout(char* out, std::size_t n, uint8_t val, uint8_t x, uint8_t z, bool full) {
    char bin[10]{};
    int k = 0;
    for (int bit = 7; bit >= 0; --bit) {
        if (bit == 3) {
            bin[k++] = '_';
        }
        const unsigned m = 1u << static_cast<unsigned>(bit);
        bin[k++] = (x & m) != 0u ? 'X' : ((z & m) != 0u ? 'Z' : ((val & m) != 0u ? '1' : '0'));
    }
    bin[k] = '\0';
    static constexpr char kHex[] = "0123456789ABCDEF";
    char hex[3]{};
    for (int nib = 1; nib >= 0; --nib) {
        const unsigned shift = static_cast<unsigned>(nib) * 4u;
        const unsigned mask = 0xFu << shift;
        char c = kHex[(static_cast<unsigned>(val) >> shift) & 0xFu];
        if ((x & mask) != 0u) {
            c = 'X';
        } else if ((z & mask) != 0u) {
            c = 'Z';
        }
        hex[1 - nib] = c;
    }
    const bool unknown = (x | z) != 0u;
    if (full) {
        if (unknown) {
            std::snprintf(out, n, "0b%s \xC2\xB7 0x%s \xC2\xB7   ?", bin, hex);
        } else {
            std::snprintf(out, n, "0b%s \xC2\xB7 0x%s \xC2\xB7 %3u", bin, hex, static_cast<unsigned>(val));
        }
    } else {
        std::snprintf(out, n, "0x%s \xC2\xB7 %s", hex, bin);
    }
}

} // namespace

bool Bench3dApp::draw_panel_button(
    unsigned bit,
    const char* id,
    const char* label,
    const char* tooltip,
    const SceneInput& sin,
    float size_logical,
    float width_logical,
    int label_px) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const bool in_range = bit < ui_btn_latched_.size();
    const bool latched = in_range && ui_btn_latched_[bit];
    const bool board_down = bit < 16u && ((sin.buttons_val >> bit) & 1u) != 0u;
    const ImVec2 p0 = ImGui::GetCursorScreenPos();
    const float w = ui_ctx_.px(width_logical > 0.0f ? width_logical : size_logical);

    const bool active = ui::dpad_button(
        ui_ctx_, id, label, board_down || latched,
        latched ? t.accent_primary : t.accent_live, tooltip, size_logical, width_logical, label_px);
    // dpad_button may open a tooltip; ImGui restores LastItemData on End(), so these
    // queries still refer to the button.
    const ImGuiID item_id = ImGui::GetItemID();
    if (in_range && ImGui::IsItemActivated()) {
        const bool shift = ImGui::GetIO().KeyShift;
        if (shift || latched) {
            // Shift+Click toggles the latch; a plain click on a latched key just unlatches.
            // Either way this press is consumed and never becomes a momentary hold.
            set_ui_button_latch(bit, shift ? !latched : false);
            latch_consumed_item_ = item_id;
        }
    }
    const bool momentary = in_range && active && item_id != latch_consumed_item_;
    if (momentary) {
        panel_hold_req_[bit] = true;
    }

    if (in_range && ui_btn_latched_[bit]) {
        // Amber lock badge in the top-right corner of a latched key.
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float br = ui_ctx_.px(5.5f);
        const ImVec2 c(ui_ctx_.snap(p0.x + w - br - ui_ctx_.px(1.5f)), ui_ctx_.snap(p0.y + br + ui_ctx_.px(1.5f)));
        dl->AddCircleFilled(c, br, ui::to_imu32(t.surface1), 16);
        dl->AddCircle(c, br - ui_ctx_.stroke(1.0f) * 0.5f, ui::to_imu32(t.accent_primary), 16, ui_ctx_.stroke(1.0f));
        draw_padlock(dl, c, br * 1.20f, ui::to_imu32(t.accent_primary));
    }
    return momentary;
}

void Bench3dApp::draw_hardware_deck(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float s = ui_ctx_.dpi_scale;

    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.98f));
    ImGui::Begin(
        "##HardwareDeck", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::crisp_hline(dl, ui_ctx_, r.x, r.x + r.w, r.y, ui::to_imu32(t.border));

    const DeckZoneRects z = compute_deck_zones(r.w, r.h, s);
    if (!z.valid) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const char* msg = "Enlarge the window to show the Hardware Deck";
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(
            ImVec2(ui_ctx_.snap(r.x + (r.w - ts.x) * 0.5f), ui_ctx_.snap(r.y + (r.h - ts.y) * 0.5f)),
            ui::to_imu32(t.text_muted), msg);
        ImGui::PopFont();
        deck_bay_popup_ = -1;
        ImGui::End();
        return;
    }

    const SceneInput sin = build_scene_input();
    auto abs_rect = [&](const Rect& lr) noexcept { return Rect{r.x + lr.x, r.y + lr.y, lr.w, lr.h}; };
    auto zone_divider = [&](const Rect& a, const Rect& b) {
        const float x = r.x + (a.x + a.w + b.x) * 0.5f;
        ui::crisp_vline(
            dl, ui_ctx_, x, r.y + z.pad_y + ui_ctx_.px(8.0f), r.y + r.h - z.pad_y - ui_ctx_.px(8.0f),
            ui::to_imu32(t.border));
    };
    if (z.readout_visible) {
        zone_divider(z.bits, z.readouts);
        zone_divider(z.readouts, z.dpad);
    } else {
        zone_divider(z.bits, z.dpad);
    }
    zone_divider(z.dpad, z.pmod_rack);

    // ---- Zone 1: bit columns ----
    {
        const Rect zb = abs_rect(z.bits);
        float hdr = ui_ctx_.px(12.0f);
        const float lamp = ui_ctx_.px(15.0f);
        const float digit = ui_ctx_.px(14.0f);
        float track_h_l = 26.0f;
        float sw_row = ui_ctx_.px(track_h_l + 4.0f);
        const float key = ui_ctx_.px(17.0f);
        float pin = ui_ctx_.px(12.0f);
        float need = hdr + lamp + digit + sw_row + key + pin;
        int rows = 6;
        // Short decks drop the silkscreen row, then the bit-index row, then shorten the switch.
        if (need > zb.h) {
            need -= pin;
            pin = 0.0f;
            --rows;
        }
        if (need > zb.h) {
            need -= hdr;
            hdr = 0.0f;
            --rows;
        }
        if (need > zb.h) {
            const float cut = std::min(need - zb.h, ui_ctx_.px(8.0f));
            track_h_l -= cut / s;
            sw_row -= cut;
            need -= cut;
        }
        const float gap = std::min(ui_ctx_.px(6.0f), std::max(0.0f, (zb.h - need) / static_cast<float>(rows - 1)));
        const float used = need + gap * static_cast<float>(rows - 1);
        float y = zb.y + std::max(0.0f, (zb.h - used) * 0.5f);
        const float y_hdr = y;
        if (hdr > 0.0f) {
            y += hdr + gap;
        }
        const float y_lamp = y;
        y += lamp + gap;
        const float y_digit = y;
        y += digit + gap;
        const float y_sw = y;
        y += sw_row + gap;
        const float y_key = y;
        y += key + gap;
        const float y_pin = y;

        ImFont* mono = fonts_.mono != nullptr ? fonts_.mono : fonts_.sans;
        ImFont* mono_bold = ui_ctx_.font_mono_bold != nullptr ? ui_ctx_.font_mono_bold : mono;

        // Row legend.
        {
            ImGui::PushFont(mono, ui_ctx_.font_mono_px(10));
            const ImU32 lc = ui::to_imu32(t.text_muted);
            auto legend = [&](const char* txt, float row_y, float row_h) {
                const ImVec2 ts = ImGui::CalcTextSize(txt);
                dl->AddText(ImVec2(ui_ctx_.snap(zb.x), ui_ctx_.snap(row_y + (row_h - ts.y) * 0.5f)), lc, txt);
            };
            if (hdr > 0.0f) {
                legend("BIT", y_hdr, hdr);
            }
            legend("LD", y_lamp, lamp);
            legend("SW", y_digit, digit + gap + sw_row);
            legend("KEY", y_key, key);
            if (pin > 0.0f) {
                legend("PIN", y_pin, pin);
            }
            ImGui::PopFont();
        }

        // Nibble separator between bit 4 and bit 3.
        {
            const Rect c3 = abs_rect(z.bit_column(3));
            const float gx = c3.x + c3.w + z.nibble_gap * 0.5f;
            if (hdr > 0.0f) {
                ImGui::PushFont(mono, ui_ctx_.font_mono_px(11));
                const ImVec2 ts = ImGui::CalcTextSize("\xC2\xB7");
                dl->AddText(
                    ImVec2(ui_ctx_.snap(gx - ts.x * 0.5f), ui_ctx_.snap(y_hdr + (hdr - ts.y) * 0.5f)),
                    ui::to_imu32(t.text_muted), "\xC2\xB7");
                ImGui::PopFont();
            }
            ui::crisp_vline(dl, ui_ctx_, gx, y_lamp, y_key + key, ui::to_imu32(t.border, 0.85f));
        }

        const bool led_fault = (sin.fault_mask_64 & (1ULL << 18u)) != 0u;
        const HighlightTarget ring = deck_ring_target();
        const ImVec2 mouse = ImGui::GetIO().MousePos;
        const bool deck_win_hovered = ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem);
        for (int i = 0; i < 8; ++i) {
            const int b = 7 - i;
            const auto bi = static_cast<std::size_t>(b);
            const Rect col = abs_rect(z.bit_column(i));
            const float cx = col.x + col.w * 0.5f;

            const bool is_x = sin.has_visual_state ? (((sin.led_x_mask >> b) & 1u) != 0u) : (((sin.leds_x >> b) & 1u) != 0u);
            const bool is_z = sin.has_visual_state ? (((sin.led_z_mask >> b) & 1u) != 0u) : (((sin.leds_z >> b) & 1u) != 0u);
            const bool is_fault = sin.has_visual_state ? (((sin.led_fault_mask >> b) & 1u) != 0u) : led_fault;
            const float duty = sin.has_visual_state ? std::clamp(sin.led_duty[bi], 0.0f, 1.0f)
                                                    : ((((sin.leds_val >> b) & 1u) != 0u) ? 1.0f : 0.0f);
            const bool sw_on = ((sin.switches_val >> b) & 1u) != 0u;

            // Bit index header.
            if (hdr > 0.0f) {
                char idx[4];
                std::snprintf(idx, sizeof(idx), "%d", b);
                ImGui::PushFont(mono, ui_ctx_.font_mono_px(11));
                const ImVec2 ts = ImGui::CalcTextSize(idx);
                dl->AddText(
                    ImVec2(ui_ctx_.snap(cx - ts.x * 0.5f), ui_ctx_.snap(y_hdr + (hdr - ts.y) * 0.5f)),
                    ui::to_imu32(t.text_muted), idx);
                ImGui::PopFont();
            }

            // LD lamp.
            {
                char ld_state[16];
                if (is_x) {
                    std::snprintf(ld_state, sizeof(ld_state), "X");
                } else if (is_z) {
                    std::snprintf(ld_state, sizeof(ld_state), "Z");
                } else if (sin.has_visual_state) {
                    const int pct = static_cast<int>(std::lround(duty * 100.0f));
                    if (pct <= 0) {
                        std::snprintf(ld_state, sizeof(ld_state), "OFF");
                    } else {
                        std::snprintf(ld_state, sizeof(ld_state), "%d%%", pct);
                    }
                } else {
                    std::snprintf(ld_state, sizeof(ld_state), "%s", duty > 0.5f ? "ON" : "OFF");
                }
                char ld_tip[128];
                if (const RtlPinBinding* rb = rtl_bindings_.led_bit(b)) {
                    std::snprintf(ld_tip, sizeof(ld_tip), "LD%d \xC2\xB7 pin %s \xC2\xB7 %s \xC2\xB7 %s", b, kDeckLdPins[bi],
                                  rtl_bindings_.bit_label(*rb).c_str(), ld_state);
                } else {
                    std::snprintf(ld_tip, sizeof(ld_tip), "LD%d \xC2\xB7 pin %s \xC2\xB7 %s", b, kDeckLdPins[bi], ld_state);
                }
                const float lamp_r = std::min(ui_ctx_.px(5.75f), col.w * 0.22f);
                const ImVec2 lamp_c = ui_ctx_.snap(ImVec2(cx, y_lamp + lamp * 0.5f));
                draw_deck_lamp(dl, ui_ctx_, lamp_c, lamp_r, is_x, is_z, is_fault, duty);
                if (ring.lights_led(b)) {
                    dl->AddCircle(lamp_c, lamp_r + ui_ctx_.px(3.0f), ui::to_imu32(t.accent_signal), 20,
                                  std::max(2.0f, ui_ctx_.stroke(2.0f)));
                }
                ImGui::SetCursorScreenPos(ImVec2(col.x, y_lamp));
                ImGui::Dummy(ImVec2(col.w, lamp));
                if (ImGui::IsItemHovered()) {
                    ui::studio_tooltip(ui_ctx_, ld_tip);
                    deck_hover_next_ = highlight_from_deck_led(b);
                }
            }

            // Live switch digit.
            {
                const char* dg = sw_on ? "1" : "0";
                ImGui::PushFont(mono_bold, ui_ctx_.font_mono_px(13));
                const ImVec2 ts = ImGui::CalcTextSize(dg);
                const ColorRgba on_col = t.is_dark ? t.accent_live
                                                   : ui::lerp_rgba(t.accent_live, ColorRgba(0.0f, 0.0f, 0.0f, 1.0f), 0.38f);
                dl->AddText(
                    ImVec2(ui_ctx_.snap(cx - ts.x * 0.5f), ui_ctx_.snap(y_digit + (digit - ts.y) * 0.5f)),
                    ui::to_imu32(sw_on ? on_col : t.text_muted), dg);
                ImGui::PopFont();
            }

            // Slide switch.
            {
                char sw_id[16];
                char sw_tip[160];
                std::snprintf(sw_id, sizeof(sw_id), "##DeckSw%d", b);
                if (const RtlPinBinding* rb = rtl_bindings_.switch_bit(b)) {
                    std::snprintf(
                        sw_tip, sizeof(sw_tip),
                        "SW%d \xC2\xB7 pin %s \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 click or press %d to toggle",
                        b, kDeckSwPins[bi], rtl_bindings_.bit_label(*rb).c_str(), sw_on ? "ON (1)" : "OFF (0)", i + 1);
                } else {
                    std::snprintf(
                        sw_tip, sizeof(sw_tip), "SW%d \xC2\xB7 pin %s \xC2\xB7 %s \xC2\xB7 click or press %d to toggle",
                        b, kDeckSwPins[bi], sw_on ? "ON (1)" : "OFF (0)", i + 1);
                }
                ImGui::SetCursorScreenPos(ImVec2(col.x, y_sw));
                if (ui::vertical_slide_switch(ui_ctx_, sw_id, sw_on, col.w, sw_tip, 15.0f, track_h_l)) {
                    toggle_switch(static_cast<unsigned>(b));
                }
                const ImVec2 sa(col.x + ui_ctx_.px(3.0f), y_digit);
                const ImVec2 sb(col.x + col.w - ui_ctx_.px(3.0f), y_key - ui_ctx_.px(2.0f));
                if (ring.lights_sw(b)) {
                    draw_deck_hl_ring(dl, ui_ctx_, sa, sb, ui_ctx_.px(5.0f), t.accent_signal);
                }
                if (deck_win_hovered && mouse.x >= sa.x && mouse.x <= sb.x && mouse.y >= sa.y && mouse.y <= sb.y) {
                    deck_hover_next_ = highlight_from_deck_sw(b);
                }
            }

            // [1]..[8] keycap legend (1 = SW7 .. 8 = SW0).
            {
                char kc[4];
                std::snprintf(kc, sizeof(kc), "%d", i + 1);
                const float kh = std::min(key, ui_ctx_.px(16.0f));
                const float kw = ui::keycap_width(ui_ctx_, kc);
                ui::draw_keycap(
                    dl, ui_ctx_, ImVec2(cx - kw * 0.5f, y_key + (key - kh) * 0.5f), kc, kh,
                    ui::to_imu32(t.surface_well), ui::to_imu32(t.border_control), ui::to_imu32(t.text_secondary));
            }

            // Unboxed FPGA pin silkscreen, or the student's bound RTL port name (signal cyan).
            if (pin > 0.0f) {
                ImGui::PushFont(mono, ui_ctx_.font_mono_px(10));
                std::string pin_txt = kDeckSwPins[bi];
                bool bound = false;
                if (const RtlPinBinding* rb = rtl_bindings_.switch_bit(b)) {
                    pin_txt = rtl_bindings_.bit_label(*rb);
                    bound = true;
                    // Ellipsize to the column width.
                    while (pin_txt.size() > 2u && ImGui::CalcTextSize(pin_txt.c_str()).x > col.w - ui_ctx_.px(2.0f)) {
                        pin_txt.pop_back();
                    }
                }
                const ImVec2 ts = ImGui::CalcTextSize(pin_txt.c_str());
                dl->AddText(
                    ImVec2(ui_ctx_.snap(cx - ts.x * 0.5f), ui_ctx_.snap(y_pin + (pin - ts.y) * 0.5f)),
                    ui::to_imu32(bound ? t.accent_signal : t.text_muted), pin_txt.c_str());
                ImGui::PopFont();
            }
        }
    }

    // ---- Zone 2: recessed SW / LD bus readouts ----
    if (z.readout_visible) {
        const Rect zr = abs_rect(z.readouts);
        const float well_gap = ui_ctx_.px(8.0f);
        const float well_h = std::clamp((zr.h - well_gap) * 0.5f, ui_ctx_.px(24.0f), ui_ctx_.px(36.0f));
        const float total = well_h * 2.0f + well_gap;
        float wy = zr.y + std::max(0.0f, (zr.h - total) * 0.5f);

        const uint8_t sw_val = sin.switches_val;
        const uint8_t ld_val = sin.leds_val;
        const auto ld_x = static_cast<uint8_t>((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & 0xFFu);
        const auto ld_z = static_cast<uint8_t>((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & 0xFFu);

        struct Row {
            const char* tag;
            const char* id;
            const char* tip;
            uint8_t val;
            uint8_t x;
            uint8_t z;
        };
        const std::array<Row, 2> rows_def{{
            {"SW", "##DeckSwBus", "Switch bus SW[7:0] \xC2\xB7 binary \xC2\xB7 hex \xC2\xB7 decimal", sw_val,
             sin.switches_x, sin.switches_z},
            {"LD", "##DeckLdBus", "LED bus LD[7:0] \xC2\xB7 binary \xC2\xB7 hex \xC2\xB7 decimal", ld_val, ld_x, ld_z},
        }};
        for (const Row& row : rows_def) {
            const ImVec2 a(zr.x, wy);
            const ImVec2 b(zr.x + zr.w, wy + well_h);
            ui::readout_well(dl, ui_ctx_, a, b, ui_ctx_.px(6.0f));
            const float pad = ui_ctx_.px(10.0f);
            ImGui::PushFont(ui_ctx_.font_semibold != nullptr ? ui_ctx_.font_semibold : fonts_.sans, ui_ctx_.font_px(11));
            const ImVec2 tag_ts = ImGui::CalcTextSize(row.tag);
            dl->AddText(
                ImVec2(ui_ctx_.snap(a.x + pad), ui_ctx_.snap(a.y + (well_h - tag_ts.y) * 0.5f)),
                ui::to_imu32(t.text_muted), row.tag);
            ImGui::PopFont();

            char value[48];
            format_bus_readout(value, sizeof(value), row.val, row.x, row.z, z.readout_full);
            ImGui::PushFont(fonts_.mono != nullptr ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(13));
            const ImVec2 vts = ImGui::CalcTextSize(value);
            const float vx = a.x + pad + std::max(tag_ts.x, ui_ctx_.px(16.0f)) + ui_ctx_.px(8.0f);
            dl->PushClipRect(a, b, true);
            dl->AddText(
                ImVec2(ui_ctx_.snap(vx), ui_ctx_.snap(a.y + (well_h - vts.y) * 0.5f)),
                ui::to_imu32(t.text_primary), value);
            dl->PopClipRect();
            ImGui::PopFont();

            ImGui::SetCursorScreenPos(a);
            ImGui::Dummy(ImVec2(b.x - a.x, b.y - a.y));
            if (ImGui::IsItemHovered()) {
                ui::studio_tooltip(ui_ctx_, row.tip);
            }
            wy += well_h + well_gap;
        }
    }

    // ---- Zone 3: 5-way D-pad (bits: 0=BTNC, 1=BTND, 2=BTNL, 3=BTNR, 4=BTNU) ----
    {
        const Rect zd = abs_rect(z.dpad);
        const float key = z.dpad_key;
        const float step = key + z.dpad_gap;
        const float cross = key * 3.0f + z.dpad_gap * 2.0f;
        const ImVec2 o(ui_ctx_.snap(zd.x + (zd.w - cross) * 0.5f), ui_ctx_.snap(zd.y + (zd.h - cross) * 0.5f));
        const float key_l = key / s;
        const HighlightTarget dring = deck_ring_target();
        auto place = [&](unsigned bit, const char* id, const char* lbl, const char* tip, float gx, float gy) {
            const ImVec2 kp0(o.x + gx * step, o.y + gy * step);
            ImGui::SetCursorScreenPos(kp0);
            // Bound buttons name the student's RTL port first ("reset \xC2\xB7 BTNC \xC2\xB7 pin P16 ...").
            std::string full_tip = tip;
            const RtlPinBinding* rb = rtl_bindings_.button_bit(static_cast<int>(bit));
            if (rb != nullptr) {
                full_tip = rtl_bindings_.bit_label(*rb) + " \xC2\xB7 " + full_tip;
            }
            draw_panel_button(bit, id, lbl, full_tip.c_str(), sin, key_l, 0.0f, key_l >= 26.0f ? 16 : 14);
            if (ImGui::IsItemHovered()) {
                deck_hover_next_ = highlight_from_deck_btn(static_cast<int>(bit));
            }
            const ImVec2 kp1(kp0.x + key, kp0.y + key);
            if (rb != nullptr) {
                // Bound-key pip in the bottom-left corner (top-right holds the latch badge).
                dl->AddCircleFilled(ImVec2(kp0.x + ui_ctx_.px(4.5f), kp1.y - ui_ctx_.px(4.5f)), ui_ctx_.px(2.2f),
                                    ui::to_imu32(t.accent_signal), 10);
            }
            if (dring.lights_btn(static_cast<int>(bit))) {
                draw_deck_hl_ring(dl, ui_ctx_, kp0, kp1, ui_ctx_.px(7.0f), t.accent_signal);
            }
        };
        place(4u, "##DeckBtnU", "\xE2\x86\x91",
              "BTNU \xC2\xB7 pin T18 \xC2\xB7 hold to press (\xE2\x86\x91 key) \xC2\xB7 Shift+Click latches", 1.0f, 0.0f);
        place(2u, "##DeckBtnL", "\xE2\x86\x90",
              "BTNL \xC2\xB7 pin N15 \xC2\xB7 hold to press (\xE2\x86\x90 key) \xC2\xB7 Shift+Click latches", 0.0f, 1.0f);
        place(0u, "##DeckBtnC", "\xE2\x86\xB5",
              "BTNC \xC2\xB7 pin P16 \xC2\xB7 hold to press (Enter) \xC2\xB7 Shift+Click latches", 1.0f, 1.0f);
        place(3u, "##DeckBtnR", "\xE2\x86\x92",
              "BTNR \xC2\xB7 pin R18 \xC2\xB7 hold to press (\xE2\x86\x92 key) \xC2\xB7 Shift+Click latches", 2.0f, 1.0f);
        place(1u, "##DeckBtnD", "\xE2\x86\x93",
              "BTND \xC2\xB7 pin R16 \xC2\xB7 hold to press (\xE2\x86\x93 key) \xC2\xB7 Shift+Click latches", 1.0f, 2.0f);

        // "BTN" caption in the empty top-left cell of the cross; with RTL bindings the bound
        // centre key (usually reset) is captioned in the empty bottom-right cell.
        ImGui::PushFont(fonts_.mono != nullptr ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(10));
        const ImVec2 ts = ImGui::CalcTextSize("BTN");
        dl->AddText(
            ImVec2(ui_ctx_.snap(o.x + (key - ts.x) * 0.5f), ui_ctx_.snap(o.y + (key - ts.y) * 0.5f)),
            ui::to_imu32(t.text_muted), "BTN");
        if (const RtlPinBinding* rbc = rtl_bindings_.button_bit(0)) {
            std::string cap = rtl_bindings_.bit_label(*rbc);
            while (cap.size() > 2u && ImGui::CalcTextSize(cap.c_str()).x > key + z.dpad_gap) {
                cap.pop_back();
            }
            const ImVec2 cs = ImGui::CalcTextSize(cap.c_str());
            const ImVec2 cell(o.x + 2.0f * step, o.y + 2.0f * step);
            dl->AddText(
                ImVec2(ui_ctx_.snap(cell.x + (key - cs.x) * 0.5f), ui_ctx_.snap(cell.y + (key - cs.y) * 0.5f)),
                ui::to_imu32(t.accent_signal), cap.c_str());
        }
        ImGui::PopFont();
    }

    // ---- Zone 4: Pmod rack ----
    draw_deck_pmod_rack(z, r);

    ImGui::End();
}

void Bench3dApp::draw_deck_pmod_rack(const DeckZoneRects& z, const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const SceneInput sin = build_scene_input();
    ImFont* semibold = ui_ctx_.font_semibold != nullptr ? ui_ctx_.font_semibold : fonts_.sans;
    bool open_menu_now = false;
    ImVec2 menu_anchor{};

    for (int b = 0; b < 4; ++b) {
        const Rect lb = z.rack_bay(b);
        const Rect bay{r.x + lb.x, r.y + lb.y, lb.w, lb.h};
        const ImVec2 p0 = ui_ctx_.snap(ImVec2(bay.x, bay.y));
        const ImVec2 p1 = ui_ctx_.snap(ImVec2(bay.x + bay.w, bay.y + bay.h));
        const char* occ = pmod_bay_occupant(b);
        const auto bay_name = kDeckBayNames[static_cast<std::size_t>(b)];

        char id[20];
        std::snprintf(id, sizeof(id), "##DeckBay%d", b);
        ImGui::SetCursorScreenPos(p0);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(p1.x - p0.x, p1.y - p0.y), ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        const bool focus_ring = ui::show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const bool menu_here = deck_bay_popup_ == b && ImGui::IsPopupOpen(kDeckBayMenu);
        const float rad = ui_ctx_.px(7.0f);
        const ColorRgba bg = held ? t.surface2 : ((hovered || menu_here) ? t.surface_hover : t.surface3);
        const ColorRgba bdr = occ != nullptr ? ui::lerp_rgba(t.border_control, t.accent_signal, 0.75f)
                                             : (hovered ? t.text_muted : t.border_control);
        ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(bg), ui::to_imu32(bdr), rad);
        if (!held) {
            ui::top_bevel(dl, ui_ctx_, p0, p1, ui::raised_bevel_col(t), rad);
        }
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, p0, p1, rad);
        }
        if (hovered) {
            deck_hover_next_ = highlight_from_deck_pmod(b);
        }
        if (deck_ring_target().lights_pmod_bay(b)) {
            draw_deck_hl_ring(dl, ui_ctx_, p0, p1, rad, t.accent_signal);
        }

        const float w = p1.x - p0.x;
        const float h = p1.y - p0.y;
        const float pad = ui_ctx_.px(7.0f);
        const bool stacked = h >= ui_ctx_.px(70.0f);

        // Header label (JA..JD).
        ImGui::PushFont(semibold, ui_ctx_.font_px(12));
        const ImVec2 name_ts = ImGui::CalcTextSize(bay_name);
        const float name_y = p0.y + pad - ui_ctx_.px(1.0f);
        dl->AddText(ImVec2(ui_ctx_.snap(p0.x + pad), ui_ctx_.snap(name_y)), ui::to_imu32(t.text_primary), bay_name);
        ImGui::PopFont();

        // Module badge ("OLED", "SSD 2×") or the "+ Attach" affordance.
        // Short (2x2) bays put the badge on the label row, so it must stop short of "JA".
        const float badge_room = stacked ? (w - pad * 2.0f) : (w - pad * 2.0f - name_ts.x - ui_ctx_.px(6.0f));
        const char* badge = occ != nullptr ? occ : "+ Attach";
        ImGui::PushFont(semibold, ui_ctx_.font_px(11));
        ImVec2 bts = ImGui::CalcTextSize(badge);
        if (occ == nullptr && bts.x + ui_ctx_.px(12.0f) > badge_room) {
            badge = "+";
            bts = ImGui::CalcTextSize(badge);
        }
        const float bh = ui_ctx_.px(17.0f);
        const float bw = std::max(bh, std::min(badge_room, bts.x + ui_ctx_.px(12.0f)));
        ImVec2 b0;
        if (stacked) {
            b0 = ImVec2(p0.x + (w - bw) * 0.5f, p1.y - pad - bh);
        } else {
            b0 = ImVec2(p1.x - pad - bw, name_y + (name_ts.y - bh) * 0.5f);
        }
        b0 = ui_ctx_.snap(b0);
        const ImVec2 b1 = ui_ctx_.snap(ImVec2(b0.x + bw, b0.y + bh));
        if (occ != nullptr) {
            ui::crisp_frame(
                dl, ui_ctx_, b0, b1, ui::to_imu32(t.accent_signal, t.is_dark ? 0.20f : 0.14f),
                ui::to_imu32(t.accent_signal, 0.80f), bh * 0.5f);
        } else {
            ui::crisp_frame(
                dl, ui_ctx_, b0, b1, IM_COL32(0, 0, 0, 0),
                ui::to_imu32(hovered ? t.text_muted : t.border_control, 0.85f), bh * 0.5f);
        }
        dl->PushClipRect(b0, b1, true);
        dl->AddText(
            ImVec2(ui_ctx_.snap(b0.x + (bw - bts.x) * 0.5f), ui_ctx_.snap(b0.y + (bh - bts.y) * 0.5f)),
            ui::to_imu32(occ != nullptr ? t.text_primary : (hovered ? t.text_primary : t.text_secondary)), badge);
        dl->PopClipRect();
        ImGui::PopFont();

        // 2x6 header pin field: pins 1-4 / 7-10 are signals, then GND, VCC per row.
        {
            const float field_top = stacked ? (name_y + name_ts.y + ui_ctx_.px(5.0f)) : (b1.y + ui_ctx_.px(5.0f));
            const float field_bot = stacked ? (b0.y - ui_ctx_.px(5.0f)) : (p1.y - pad);
            const float avail_h = std::max(0.0f, field_bot - field_top);
            const float pitch = std::max(
                ui_ctx_.px(5.0f), std::min({ui_ctx_.px(12.0f), (w - pad * 2.0f) / 6.0f, avail_h / 2.0f}));
            const float dot_r = pitch * 0.32f;
            const float fx = p0.x + (w - pitch * 6.0f) * 0.5f;
            const float fy = field_top + std::max(0.0f, (avail_h - pitch * 2.0f) * 0.5f);
            for (int row = 0; row < 2; ++row) {
                for (int c = 0; c < 6; ++c) {
                    const ImVec2 dc = ui_ctx_.snap(ImVec2(fx + pitch * (static_cast<float>(c) + 0.5f),
                                                          fy + pitch * (static_cast<float>(row) + 0.5f)));
                    if (c >= 4) {
                        // GND (pin 5/11) and VCC (pin 6/12): small passive squares.
                        const float hs = dot_r * 0.85f;
                        dl->AddRectFilled(
                            ImVec2(dc.x - hs, dc.y - hs), ImVec2(dc.x + hs, dc.y + hs),
                            ui::to_imu32(c == 4 ? t.text_disabled : t.text_muted));
                        continue;
                    }
                    const auto slot = static_cast<std::size_t>(b * 8 + row * 4 + c);
                    const PmodPinVisual& pv = sin.pmod_pins[slot];
                    const bool active = sin.has_pmod_visual && (pv.level == PmodPinLevel::kHigh || pv.activity_q8 > 0u);
                    if (active) {
                        dl->AddCircleFilled(dc, dot_r, ui::to_imu32(t.accent_signal), 12);
                    } else if (occ != nullptr) {
                        dl->AddCircleFilled(dc, dot_r, ui::to_imu32(t.accent_signal, 0.40f), 12);
                    } else {
                        dl->AddCircleFilled(dc, dot_r, ui::to_imu32(t.surface_well), 12);
                        dl->AddCircle(dc, dot_r, ui::to_imu32(t.border_control), 12, ui_ctx_.stroke(1.0f));
                    }
                }
            }
        }

        if (hovered && !menu_here && !clicked) {
            char tip[96];
            if (occ != nullptr) {
                std::snprintf(tip, sizeof(tip), "%s \xC2\xB7 Pmod %s attached \xC2\xB7 click to change or detach", bay_name, occ);
            } else {
                std::snprintf(tip, sizeof(tip), "%s \xC2\xB7 empty Pmod header \xC2\xB7 click to attach a module", bay_name);
            }
            ui::studio_tooltip(ui_ctx_, tip);
        }

        if (clicked) {
            deck_bay_popup_ = b;
            ImGui::OpenPopup(kDeckBayMenu);
            // Open upwards from the bay; keep the menu inside the display.
            const float menu_w = ui_ctx_.px(236.0f);
            const float disp_w = ImGui::GetIO().DisplaySize.x;
            const float mx = std::clamp(p0.x, ui_ctx_.px(8.0f), std::max(ui_ctx_.px(8.0f), disp_w - menu_w - ui_ctx_.px(8.0f)));
            menu_anchor = ImVec2(mx, p0.y - ui_ctx_.px(6.0f));
            open_menu_now = true;
        }
    }

    if (open_menu_now) {
        ImGui::SetNextWindowPos(menu_anchor, ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(236.0f), 0.0f), ImVec2(ui_ctx_.px(300.0f), FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface2, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
    if (ImGui::BeginPopup(kDeckBayMenu)) {
        const int b = std::clamp(deck_bay_popup_, 0, 3);
        const char* bay_name = kDeckBayNames[static_cast<std::size_t>(b)];
        const auto& pc = pmod_cards_;
        auto ssd_on = [&](int bay) noexcept { return pc.ssd_port == bay || pc.ssd_dual_port == bay; };
        auto blocker = [&](int bay, bool allow_oled, bool allow_acl, bool allow_ssd) noexcept -> const char* {
            if (!allow_oled && pc.oled_port == bay) {
                return "OLED";
            }
            if (!allow_acl && pc.acl_port == bay) {
                return "ACL";
            }
            if (!allow_ssd && ssd_on(bay)) {
                return "SSD";
            }
            return nullptr;
        };

        char title[48];
        std::snprintf(title, sizeof(title), "%s \xC2\xB7 PMOD HEADER", bay_name);
        ui::section_label(ui_ctx_, title, false);
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));

        // Menu rows never carry tooltips (they would float over the menu itself); the reason a row
        // is blocked is a footer line, like the speed menu's.
        char why_hover[80]{};
        char why_first[80]{};
        auto item = [&](const char* label, bool selected, const char* blocked_by) -> bool {
            const bool enabled = blocked_by == nullptr;
            const bool hit = ImGui::MenuItem(label, nullptr, selected, enabled);
            if (!enabled) {
                if (why_first[0] == '\0') {
                    std::snprintf(why_first, sizeof(why_first), "Occupied by Pmod %s \xE2\x80\x94 detach it first", blocked_by);
                }
                if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
                    std::snprintf(why_hover, sizeof(why_hover), "Occupied by Pmod %s \xE2\x80\x94 detach it first", blocked_by);
                }
            }
            return hit && enabled;
        };

        if (item("Pmod OLED  \xC2\xB7  128\xC3\x97" "32 display", pc.oled_port == b, blocker(b, true, false, false))) {
            set_pmod_oled_port(b);
        }
        if (item("Pmod ACL  \xC2\xB7  accelerometer", pc.acl_port == b, blocker(b, false, true, false))) {
            set_pmod_acl_port(b);
        }
        if (item("Pmod SSD  \xC2\xB7  single header", pc.ssd_port == b && pc.ssd_dual_port < 0,
                 blocker(b, false, false, true))) {
            set_pmod_ssd_port(b, -1);
        }
        const int lo = (b < 2) ? 0 : 2;
        const int hi = lo + 1;
        char dual_lbl[48];
        std::snprintf(
            dual_lbl, sizeof(dual_lbl), "Pmod SSD  \xC2\xB7  dual %s+%s",
            kDeckBayNames[static_cast<std::size_t>(lo)], kDeckBayNames[static_cast<std::size_t>(hi)]);
        const char* dual_block = blocker(lo, false, false, true);
        if (dual_block == nullptr) {
            dual_block = blocker(hi, false, false, true);
        }
        if (item(dual_lbl, pc.ssd_port == lo && pc.ssd_dual_port == hi, dual_block)) {
            set_pmod_ssd_port(lo, hi);
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Detach", nullptr, false, pmod_bay_occupant(b) != nullptr)) {
            detach_pmod_bay(b);
        }
        if (why_first[0] != '\0') {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + ui_ctx_.px(212.0f));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", why_hover[0] != '\0' ? why_hover : why_first);
            ImGui::PopTextWrapPos();
            ImGui::PopFont();
        }
        ImGui::PopFont();
        ImGui::EndPopup();
    } else if (deck_bay_popup_ >= 0) {
        deck_bay_popup_ = -1;
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace vzlab::bench3d_app

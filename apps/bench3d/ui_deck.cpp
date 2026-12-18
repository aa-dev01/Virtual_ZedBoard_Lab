// Tactile Hardware Deck: the always-visible flat benchtop faceplate under the 3D board
// (Bench / Video).
//
// Geometry comes from bench/3d/deck_layout.hpp (headless-tested); this file only draws. The
// faceplate is one `chrome` fill with a single top hairline: no cards, wells, keycaps or
// bordered tiles. Left to right:
//   1. LD lamps / bit ruler / machined SW slide switches / PIN (or bound PORT) legend rows
//   2. Inline SW / LD readouts: hex . binary . decimal, one format in every mode
//   3. Plus-shaped tonal D-pad plate (click-hold = momentary, Shift+Click = latch)
//   4. Hairline, then the JA | JB | JC | JD 6 x 2 header pictograms with attach / detach menu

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
#include <string>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

namespace {

// Indexed by bit (0..7).
constexpr std::array<const char*, 8> kDeckSwPins{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
constexpr std::array<const char*, 8> kDeckLdPins{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};
constexpr std::array<const char*, 4> kDeckBayNames{"JA", "JB", "JC", "JD"};
constexpr const char* kDeckBayMenu = "##DeckBayMenu";
constexpr const char* kDot = " \xC2\xB7 ";

// HighlightBus ring: 2 pt signal-cyan outline around a Deck control lit from another surface
// (a transient cross-highlight, not a resting frame).
void draw_deck_hl_ring(ImDrawList* dl, const ui::StudioUiContext& ctx, ImVec2 a, ImVec2 b, float rounding, ColorRgba col) {
    const float w = std::max(2.0f, ctx.stroke(2.0f));
    const float o = w * 0.5f + ctx.px(1.0f);
    dl->AddRect(ImVec2(a.x - o, a.y - o), ImVec2(b.x + o, b.y + o), ui::to_imu32(col), rounding + o, 0, w);
}

// 10 pt faceplate LED. Off: neutral lamp body + 6 % inner ring. On: `live` body with a two-ring
// bloom (alpha 0.25 / 0.10, 18 pt outer diameter) scaled by the PWM duty. X = warn, Z = signal.
void draw_faceplate_lamp(
    ImDrawList* dl,
    const ui::StudioUiContext& ctx,
    ImVec2 c,
    bool is_x,
    bool is_z,
    bool fault,
    float duty) {
    const ThemeTokens& t = *ctx.theme;
    const float r = ctx.px(5.0f);
    ColorRgba col = t.live;
    float glow = std::clamp(duty, 0.0f, 1.0f);
    if (is_x) {
        col = t.warn;
        glow = 1.0f;
    } else if (is_z) {
        col = t.signal;
        glow = 1.0f;
    }
    if (glow > 0.01f) {
        dl->AddCircleFilled(c, ctx.px(9.0f), ui::to_imu32(col, 0.10f * glow), 28);
        dl->AddCircleFilled(c, ctx.px(7.0f), ui::to_imu32(col, 0.25f * glow), 24);
        dl->AddCircleFilled(c, r, ui::to_imu32(ui::lerp_rgba(t.led_off_fill, col, std::pow(glow, 0.65f))), 20);
        dl->AddCircleFilled(
            ImVec2(c.x - r * 0.32f, c.y - r * 0.32f), r * 0.30f, ui::to_imu32(ColorRgba(1.0f, 1.0f, 1.0f, 0.55f * glow)), 10);
    } else {
        dl->AddCircleFilled(c, r, ui::to_imu32(t.led_off_fill), 20);
        const ColorRgba ring = t.is_dark ? ColorRgba(1.0f, 1.0f, 1.0f, 0.06f) : ColorRgba(0.0f, 0.0f, 0.0f, 0.10f);
        dl->AddCircle(c, r - ctx.hairline() * 0.5f, ui::to_imu32(ring), 20, ctx.hairline());
    }
    if (fault) {
        dl->AddCircle(c, r + ctx.px(3.0f), ui::to_imu32(t.fault), 20, ctx.stroke(1.5f));
    }
}

// Fits `text` into `max_w` (current font), ending in an ellipsis when it has to be cut.
std::string fit_text(std::string text, float max_w) {
    if (ImGui::CalcTextSize(text.c_str()).x <= max_w) {
        return text;
    }
    while (text.size() > 1u) {
        text.pop_back();
        const std::string probe = text + "\xE2\x80\xA6";
        if (ImGui::CalcTextSize(probe.c_str()).x <= max_w) {
            return probe;
        }
    }
    return text;
}

} // namespace

bool Bench3dApp::handle_panel_button_input(unsigned bit, bool active) {
    const bool in_range = bit < ui_btn_latched_.size();
    const bool latched = in_range && ui_btn_latched_[bit];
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
    return momentary;
}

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
        ui_ctx_, id, label, board_down || latched, t.live, tooltip, size_logical, width_logical, label_px);
    // dpad_button may open a tooltip; ImGui restores LastItemData on End(), so these
    // queries still refer to the button.
    const bool momentary = handle_panel_button_input(bit, active);

    if (in_range && ui_btn_latched_[bit]) {
        // Latched: a small signal dot in the top-right corner (no badge frame).
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float br = ui_ctx_.px(2.5f);
        const ImVec2 c(ui_ctx_.snap(p0.x + w - br - ui_ctx_.px(4.0f)), ui_ctx_.snap(p0.y + br + ui_ctx_.px(4.0f)));
        dl->AddCircleFilled(c, br, ui::to_imu32(t.signal), 12);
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
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.chrome));
    ImGui::Begin(
        "##HardwareDeck", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::hairline(dl, ui_ctx_, ImVec2(r.x, r.y), ImVec2(r.x + r.w, r.y));

    const DeckZoneRects z = compute_deck_zones(r.w, r.h, s);
    if (!z.valid) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        const char* msg = "Enlarge the window to show the Hardware Deck";
        const ImVec2 ts = ImGui::CalcTextSize(msg);
        dl->AddText(
            ImVec2(ui_ctx_.snap(r.x + (r.w - ts.x) * 0.5f), ui_ctx_.snap(r.y + (r.h - ts.y) * 0.5f)),
            ui::to_imu32(t.text_tertiary), msg);
        ImGui::PopFont();
        deck_bay_popup_ = -1;
        ImGui::End();
        return;
    }

    const SceneInput sin = build_scene_input();
    const bool powered = board_power_on_;
    auto abs_rect = [&](const Rect& lr) noexcept { return Rect{r.x + lr.x, r.y + lr.y, lr.w, lr.h}; };
    ImFont* mono = fonts_.mono != nullptr ? fonts_.mono : fonts_.sans;
    ImFont* mono_semi = ui_ctx_.font_mono_bold != nullptr ? ui_ctx_.font_mono_bold : mono;
    const ImU32 legend_col = ui::to_imu32(t.text_tertiary);
    // Bit-index digits sit one step above the legend tone (>= 4.5:1 on the chrome in both themes).
    const ImU32 ruler_col = ui::to_imu32(t.text_secondary, 0.90f);

    // ---- Zone 1: switch / LED bank ----
    const Rect zb = abs_rect(z.bits);
    const Rect row_ld = abs_rect(z.row_ld);
    const Rect row_ruler = abs_rect(z.row_ruler);
    const Rect row_sw = abs_rect(z.row_sw);
    const Rect row_pin = abs_rect(z.row_pin);
    bool any_sw_bound = false;
    for (int b = 0; b < 8; ++b) {
        any_sw_bound = any_sw_bound || rtl_bindings_.switch_bit(b) != nullptr;
    }
    if (z.legend_visible()) {
        ImGui::PushFont(mono, ui_ctx_.font_mono_px(11));
        auto legend = [&](const char* txt, const Rect& row) {
            const ImVec2 ts = ImGui::CalcTextSize(txt);
            dl->AddText(ImVec2(ui_ctx_.snap(zb.x), ui_ctx_.snap(row.y + (row.h - ts.y) * 0.5f)), legend_col, txt);
        };
        legend("LD", row_ld);
        legend("SW", row_sw);
        // Honest legend: package pins until the student's RTL bindings name the ports.
        legend(any_sw_bound ? "PORT" : "PIN", row_pin);
        ImGui::PopFont();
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

        const bool is_x = powered && (sin.has_visual_state ? (((sin.led_x_mask >> b) & 1u) != 0u) : (((sin.leds_x >> b) & 1u) != 0u));
        const bool is_z = powered && (sin.has_visual_state ? (((sin.led_z_mask >> b) & 1u) != 0u) : (((sin.leds_z >> b) & 1u) != 0u));
        const bool is_fault = sin.has_visual_state ? (((sin.led_fault_mask >> b) & 1u) != 0u) : led_fault;
        float duty = sin.has_visual_state ? std::clamp(sin.led_duty[bi], 0.0f, 1.0f)
                                          : ((((sin.leds_val >> b) & 1u) != 0u) ? 1.0f : 0.0f);
        if (!powered) {
            duty = 0.0f; // SW8 off: every lamp dark (switches stay movable, as on real hardware)
        }
        const bool sw_on = ((sin.switches_val >> b) & 1u) != 0u;

        // LD lamp.
        {
            char ld_state[16];
            if (!powered) {
                std::snprintf(ld_state, sizeof(ld_state), "board off");
            } else if (is_x) {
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
                std::snprintf(ld_tip, sizeof(ld_tip), "LD%d%s%s%s%s%s%s", b, kDot, kDeckLdPins[bi], kDot,
                              rtl_bindings_.bit_label(*rb).c_str(), kDot, ld_state);
            } else {
                std::snprintf(ld_tip, sizeof(ld_tip), "LD%d%s%s%s%s", b, kDot, kDeckLdPins[bi], kDot, ld_state);
            }
            const ImVec2 lamp_c = ui_ctx_.snap(ImVec2(cx, row_ld.y + row_ld.h * 0.5f));
            draw_faceplate_lamp(dl, ui_ctx_, lamp_c, is_x, is_z, is_fault, duty);
            if (ring.lights_led(b)) {
                dl->AddCircle(lamp_c, ui_ctx_.px(8.0f), ui::to_imu32(t.signal), 20, std::max(2.0f, ui_ctx_.stroke(2.0f)));
            }
            ImGui::SetCursorScreenPos(ImVec2(col.x, row_ld.y));
            ImGui::Dummy(ImVec2(col.w, row_ld.h));
            if (ImGui::IsItemHovered()) {
                ui::item_tooltip(ui_ctx_, ld_tip);
                deck_hover_next_ = highlight_from_deck_led(b);
            }
        }

        // Bit-index ruler (mono 11 tertiary; the nibble gap sits between 4 and 3).
        {
            char idx[4];
            std::snprintf(idx, sizeof(idx), "%d", b);
            ImGui::PushFont(mono, ui_ctx_.font_mono_px(11));
            const ImVec2 ts = ImGui::CalcTextSize(idx);
            dl->AddText(
                ImVec2(ui_ctx_.snap(cx - ts.x * 0.5f), ui_ctx_.snap(row_ruler.y + (row_ruler.h - ts.y) * 0.5f)),
                ruler_col, idx);
            ImGui::PopFont();
        }

        // Machined slide switch (ON = actuator up). Clickable even with the board powered off.
        {
            char sw_id[16];
            char sw_tip[160];
            char key[4];
            std::snprintf(sw_id, sizeof(sw_id), "##DeckSw%d", b);
            std::snprintf(key, sizeof(key), "%d", i + 1);
            if (const RtlPinBinding* rb = rtl_bindings_.switch_bit(b)) {
                std::snprintf(sw_tip, sizeof(sw_tip), "SW%d%s%s%s%s%s%s%sclick or press %s", b, kDot, kDeckSwPins[bi], kDot,
                              rtl_bindings_.bit_label(*rb).c_str(), kDot, sw_on ? "ON (1)" : "OFF (0)", kDot, key);
            } else {
                std::snprintf(sw_tip, sizeof(sw_tip), "SW%d%s%s%s%s%sclick or press %s", b, kDot, kDeckSwPins[bi], kDot,
                              sw_on ? "ON (1)" : "OFF (0)", kDot, key);
            }
            ImGui::SetCursorScreenPos(ImVec2(col.x, row_sw.y));
            if (ui::vertical_slide_switch(ui_ctx_, sw_id, sw_on, col.w, sw_tip, 14.0f, 28.0f)) {
                toggle_switch(static_cast<unsigned>(b));
            }
            const float slot_w = ui_ctx_.px_snap(14.0f);
            const ImVec2 sa(ui_ctx_.snap(cx - slot_w * 0.5f), row_sw.y);
            const ImVec2 sb(sa.x + slot_w, row_sw.y + row_sw.h);
            if (ring.lights_sw(b)) {
                draw_deck_hl_ring(dl, ui_ctx_, sa, sb, ui_ctx_.px(3.0f), t.signal);
            }
            if (deck_win_hovered && mouse.x >= col.x && mouse.x <= col.x + col.w && mouse.y >= row_sw.y &&
                mouse.y <= row_sw.y + row_sw.h) {
                deck_hover_next_ = highlight_from_deck_sw(b);
            }
            if (ui_ctx_.shortcut_xray) {
                ui::draw_xray_badge(dl, ui_ctx_, ImVec2(cx, row_sw.y + row_sw.h * 0.5f), key);
            }
        }
    }

    // PIN / PORT row: package balls (tertiary) or the student's bound ports (signal). Adjacent
    // columns bound to consecutive bits of one RTL port share one caption in either direction
    // ("sw(7:0)" / "sw(0:7)", the AR bus grammar) under a 1 pt signal bracket, so a bound span
    // stays distinguishable from an unbound ball without colour. Truncation keeps the bit suffix.
    {
        std::array<ArPinBit, 8> cols{};
        std::array<int, 8> totals{};
        for (int i = 0; i < 8; ++i) {
            if (const RtlPinBinding* rb = rtl_bindings_.switch_bit(7 - i)) {
                auto& c = cols[static_cast<std::size_t>(i)];
                c.group = ArPinGroup::Switch;
                c.pos = 7 - i;
                c.port = rb->port;
                c.port_bit = rb->port_bit;
                c.range = rb->range;
                int total = 0;
                for (const RtlPinBinding& o : rtl_bindings_.rows()) {
                    total += (o.on_board && o.port == rb->port) ? 1 : 0;
                }
                totals[static_cast<std::size_t>(i)] = total;
            }
        }
        ImGui::PushFont(mono, ui_ctx_.font_mono_px(11));
        const float ty = row_pin.y;
        const auto measure = [](const std::string& txt) { return ImGui::CalcTextSize(txt.c_str()).x; };
        for (const DeckPortSpan& sp : deck_port_spans(cols, totals)) {
            const Rect c0 = abs_rect(z.bit_column(sp.first_col));
            const Rect c1 = abs_rect(z.bit_column(sp.last_col));
            const float span_x0 = c0.x;
            const float span_x1 = c1.x + c1.w;
            if (!sp.bound) {
                // PORT legend + RTL loaded: an unbound column names no port, so it shows a muted
                // em dash (never a package ball under a PORT header); the ball stays in the tooltip.
                const std::string pin = any_sw_bound
                    ? std::string("\xE2\x80\x94")
                    : fit_label_keep_suffix(kDeckSwPins[static_cast<std::size_t>(7 - sp.first_col)], {},
                                            span_x1 - span_x0, measure);
                const ImVec2 ts = ImGui::CalcTextSize(pin.c_str());
                // Mixed banks: unbound balls recede further so the bound ports carry the row.
                dl->AddText(ImVec2(ui_ctx_.snap((span_x0 + span_x1 - ts.x) * 0.5f), ui_ctx_.snap(ty + (row_pin.h - ts.y) * 0.5f)),
                            any_sw_bound ? ui::to_imu32(t.text_tertiary, 0.70f) : legend_col, pin.c_str());
                continue;
            }
            const std::string label = fit_label_keep_suffix(sp.text, sp.suffix, span_x1 - span_x0, measure);
            const ImVec2 ts = ImGui::CalcTextSize(label.c_str());
            const float text_y = ui_ctx_.snap(ty + (row_pin.h - ts.y) * 0.5f);
            dl->AddText(ImVec2(ui_ctx_.snap((span_x0 + span_x1 - ts.x) * 0.5f), text_y), ui::to_imu32(t.signal), label.c_str());
            // Bound-port bracket: a 1 pt rule across the span with short end ticks.
            const float by = ui_ctx_.snap(ty - std::max(ui_ctx_.hairline(), ui_ctx_.px(1.0f)));
            const float bx0 = ui_ctx_.snap(span_x0 + ui_ctx_.px(3.0f));
            const float bx1 = ui_ctx_.snap(span_x1 - ui_ctx_.px(3.0f));
            const ImU32 bcol = ui::to_imu32(t.signal, 0.55f);
            ui::crisp_hline(dl, ui_ctx_, bx0, bx1, by, bcol);
            ui::crisp_vline(dl, ui_ctx_, bx0, by, by + ui_ctx_.px(3.0f), bcol);
            ui::crisp_vline(dl, ui_ctx_, bx1 - ui_ctx_.hairline(), by, by + ui_ctx_.px(3.0f), bcol);
        }
        ImGui::PopFont();
    }

    // ---- Zone 2: inline readouts beside the LD and SW rows ----
    if (z.readout_visible()) {
        const Rect zr = abs_rect(z.readouts);
        const auto ld_x = static_cast<uint8_t>((sin.has_visual_state ? sin.led_x_mask : sin.leds_x) & 0xFFu);
        const auto ld_z = static_cast<uint8_t>((sin.has_visual_state ? sin.led_z_mask : sin.leds_z) & 0xFFu);
        struct Line {
            const Rect* row;
            const char* id;
            const char* tip;
            uint8_t val;
            uint8_t x;
            uint8_t z;
        };
        const std::array<Line, 2> lines{{
            {&row_ld, "##DeckLdBus", "LED bus LD[7:0] \xC2\xB7 hex \xC2\xB7 binary \xC2\xB7 decimal",
             powered ? sin.leds_val : uint8_t{0}, powered ? ld_x : uint8_t{0}, powered ? ld_z : uint8_t{0}},
            {&row_sw, "##DeckSwBus", "Switch bus SW[7:0] \xC2\xB7 hex \xC2\xB7 binary \xC2\xB7 decimal",
             sin.switches_val, sin.switches_x, sin.switches_z},
        }};
        for (const Line& ln : lines) {
            const DeckBusReadout ro = format_deck_bus_readout(ln.val, ln.x, ln.z);
            const float mid_y = ln.row->y + ln.row->h * 0.5f;
            ImGui::PushFont(mono_semi, ui_ctx_.font_mono_px(18));
            const ImVec2 hs = ImGui::CalcTextSize(ro.hex);
            dl->AddText(ImVec2(ui_ctx_.snap(zr.x + z.readout_hex_x), ui_ctx_.snap(mid_y - hs.y * 0.5f)),
                        ui::to_imu32(t.text_primary), ro.hex);
            ImGui::PopFont();
            ImGui::PushFont(mono, ui_ctx_.font_mono_px(12));
            const ImVec2 bs = ImGui::CalcTextSize(ro.bin);
            dl->AddText(ImVec2(ui_ctx_.snap(zr.x + z.readout_bin_x), ui_ctx_.snap(mid_y - bs.y * 0.5f)),
                        ui::to_imu32(t.text_secondary), ro.bin);
            if (z.readout_decimal()) {
                const ImVec2 ds = ImGui::CalcTextSize(ro.dec);
                dl->AddText(ImVec2(ui_ctx_.snap(zr.x + z.readout_dec_x), ui_ctx_.snap(mid_y - ds.y * 0.5f)),
                            ui::to_imu32(t.text_tertiary), ro.dec);
            }
            ImGui::PopFont();
            const float hit_h = std::max(ln.row->h, ui_ctx_.px(22.0f));
            ImGui::SetCursorScreenPos(ImVec2(zr.x, mid_y - hit_h * 0.5f));
            ImGui::Dummy(ImVec2(zr.w, hit_h));
            if (ImGui::IsItemHovered()) {
                ui::item_tooltip(ui_ctx_, ln.tip);
            }
        }
    }

    // ---- Zone 3: plus-shaped tonal D-pad plate (bits: 0=BTNC, 1=BTND, 2=BTNL, 3=BTNR, 4=BTNU) ----
    {
        const Rect plate = abs_rect(z.dpad);
        const float lobe = z.dpad_lobe;
        const float rad = ui_ctx_.px(7.0f);
        const ColorRgba plate_col = composite_over(t.hover.with_alpha(std::min(1.0f, t.hover.a * 1.5f)), t.chrome);
        const ImU32 none = IM_COL32(0, 0, 0, 0);
        // Union of an 84 x 28 bar and a 28 x 84 bar: one cohesive plate, no strokes.
        ui::crisp_frame(dl, ui_ctx_, ImVec2(plate.x, plate.y + lobe), ImVec2(plate.x + plate.w, plate.y + lobe * 2.0f),
                        ui::to_imu32(plate_col), none, rad);
        ui::crisp_frame(dl, ui_ctx_, ImVec2(plate.x + lobe, plate.y), ImVec2(plate.x + lobe * 2.0f, plate.y + plate.h),
                        ui::to_imu32(plate_col), none, rad);

        const HighlightTarget dring = deck_ring_target();
        struct Key {
            unsigned bit;
            const char* id;
            const char* glyph;
            const char* name;
            const char* pin;
            const char* key;
        };
        static constexpr std::array<Key, 5> kKeys{{
            {4u, "##DeckBtnU", "\xE2\x86\x91", "BTNU", "T18", "\xE2\x86\x91"},
            {2u, "##DeckBtnL", "\xE2\x86\x90", "BTNL", "N15", "\xE2\x86\x90"},
            {3u, "##DeckBtnR", "\xE2\x86\x92", "BTNR", "R18", "\xE2\x86\x92"},
            {1u, "##DeckBtnD", "\xE2\x86\x93", "BTND", "R16", "\xE2\x86\x93"},
            {0u, "##DeckBtnC", "", "BTNC", "P16", "\xE2\x86\xB5"},
        }};
        for (const Key& k : kKeys) {
            // Hit cells tile the plus exactly (BTNC owns its whole 28 x 28 centre cell: no dead
            // strip around the 22 pt disc); the visible shapes come from dpad_key().
            const Rect kr = abs_rect(z.dpad_hit(static_cast<int>(k.bit)));
            const ImVec2 k0 = ui_ctx_.snap(ImVec2(kr.x, kr.y));
            const ImVec2 k1 = ui_ctx_.snap(ImVec2(kr.x + kr.w, kr.y + kr.h));
            const ImVec2 kc((k0.x + k1.x) * 0.5f, (k0.y + k1.y) * 0.5f);
            ImGui::SetCursorScreenPos(k0);
            ImGui::InvisibleButton(k.id, ImVec2(k1.x - k0.x, k1.y - k0.y), ImGuiButtonFlags_EnableNav);
            const bool hovered = ImGui::IsItemHovered();
            const bool held = ImGui::IsItemActive();
            const bool focus_ring = ui::show_keyboard_focus_ring();
            if (hovered) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                deck_hover_next_ = highlight_from_deck_btn(static_cast<int>(k.bit));
            }
            const bool latched = k.bit < ui_btn_latched_.size() && ui_btn_latched_[k.bit];
            const bool board_down = ((sin.buttons_val >> k.bit) & 1u) != 0u;
            const bool down = board_down || held || latched;
            const RtlPinBinding* rb = rtl_bindings_.button_bit(static_cast<int>(k.bit));
            std::string tip = std::string(k.name) + kDot + k.pin + kDot + k.key;
            if (rb != nullptr) {
                tip += kDot + rtl_bindings_.bit_label(*rb);
            }
            tip += "\nHold to press \xC2\xB7 Shift+Click latches";
            if (hovered) {
                ui::item_tooltip(ui_ctx_, tip.c_str());
            }
            (void)handle_panel_button_input(k.bit, held);

            const bool center = k.bit == 0u;
            if (center) {
                // Crisp round BTNC: a raised 22 pt disc on the plate, `pressed` tone when down.
                const float cr = z.dpad_center_d * 0.5f;
                ColorRgba disc = t.is_dark ? composite_over(ColorRgba(1.0f, 1.0f, 1.0f, 0.15f), t.raised) : t.raised;
                if (down) {
                    disc = composite_over(t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 2.0f)), plate_col);
                } else if (hovered) {
                    disc = ui::lerp_rgba(disc, t.text_secondary, 0.10f);
                }
                if (!down) {
                    dl->AddCircleFilled(ImVec2(kc.x, kc.y + ui_ctx_.hairline()), cr, IM_COL32(0, 0, 0, t.is_dark ? 140 : 50), 28);
                }
                dl->AddCircleFilled(kc, cr, ui::to_imu32(disc), 28);
                if (board_down || held) {
                    dl->AddCircleFilled(kc, ui_ctx_.px(3.0f), ui::to_imu32(t.live), 14);
                }
                if (latched) {
                    dl->AddCircle(kc, cr - ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 24, ui_ctx_.stroke(1.5f));
                }
                if (focus_ring) {
                    dl->AddCircle(kc, cr + ui_ctx_.px(3.0f), ui::to_imu32(t.focus), 28, std::max(2.0f, ui_ctx_.px(2.0f)));
                }
                if (dring.lights_btn(0)) {
                    dl->AddCircle(kc, cr + ui_ctx_.px(3.0f), ui::to_imu32(t.signal), 28, std::max(2.0f, ui_ctx_.stroke(2.0f)));
                }
            } else {
                if (down || hovered) {
                    const ColorRgba f = down ? t.pressed.with_alpha(std::min(1.0f, t.pressed.a * 1.6f)) : t.hover;
                    ui::crisp_frame(dl, ui_ctx_, k0, k1, ui::to_imu32(f), none, ui_ctx_.px(6.0f));
                }
                ImGui::PushFont(mono_semi, ui_ctx_.font_mono_px(14));
                const ImVec2 gs = ImGui::CalcTextSize(k.glyph);
                const ColorRgba gcol = (board_down || held) ? t.live : (hovered ? t.text_primary : t.text_secondary);
                dl->AddText(ImVec2(ui_ctx_.snap(kc.x - gs.x * 0.5f), ui_ctx_.snap(kc.y - gs.y * 0.5f)), ui::to_imu32(gcol), k.glyph);
                ImGui::PopFont();
                if (latched) {
                    // Latch: a signal dot at the lobe's outer end, clear of the arrow.
                    const float o = ui_ctx_.px(5.0f);
                    ImVec2 dc = kc;
                    switch (k.bit) {
                    case 4u: dc.y = k0.y + o; break;
                    case 1u: dc.y = k1.y - o; break;
                    case 2u: dc.x = k0.x + o; break;
                    default: dc.x = k1.x - o; break;
                    }
                    dl->AddCircleFilled(dc, ui_ctx_.px(2.25f), ui::to_imu32(t.signal), 10);
                }
                if (focus_ring) {
                    ui::draw_focus_ring(ui_ctx_, dl, k0, k1, ui_ctx_.px(6.0f));
                }
                if (dring.lights_btn(static_cast<int>(k.bit))) {
                    draw_deck_hl_ring(dl, ui_ctx_, k0, k1, ui_ctx_.px(6.0f), t.signal);
                }
            }
            if (ui_ctx_.shortcut_xray) {
                ui::draw_xray_badge(dl, ui_ctx_, kc, k.key);
            }
        }
    }

    // ---- Hairline, then Zone 4: Pmod rack ----
    {
        const float dx = r.x + z.divider_x;
        ui::hairline(dl, ui_ctx_, ImVec2(dx, r.y + z.bits.y), ImVec2(dx, r.y + z.bits.y + z.bits.h));
    }
    draw_deck_pmod_rack(z, r);

    ImGui::End();
}

void Bench3dApp::draw_deck_bay_menu_items(int b) {
    const ThemeTokens& t = *ui_ctx_.theme;
    b = std::clamp(b, 0, 3);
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
    if (item("Pmod SSD  \xC2\xB7  single header", pc.ssd_port == b && pc.ssd_dual_port < 0, blocker(b, false, false, true))) {
        set_pmod_ssd_port(b, -1);
    }
    const int lo = (b < 2) ? 0 : 2;
    const int hi = lo + 1;
    char dual_lbl[48];
    std::snprintf(dual_lbl, sizeof(dual_lbl), "Pmod SSD  \xC2\xB7  dual %s+%s", kDeckBayNames[static_cast<std::size_t>(lo)],
                  kDeckBayNames[static_cast<std::size_t>(hi)]);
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
}

void Bench3dApp::draw_deck_pmod_rack(const DeckZoneRects& z, const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const SceneInput sin = build_scene_input();
    ImFont* semibold = ui_ctx_.font_semibold != nullptr ? ui_ctx_.font_semibold : fonts_.sans;
    const ImU32 none = IM_COL32(0, 0, 0, 0);
    bool open_menu_now = false;
    ImVec2 menu_anchor{};
    constexpr const char* kOverflowMenu = "##DeckBayOverflow";
    const float tracking = ui_ctx_.px(0.6f);
    const float menu_w = ui_ctx_.px(236.0f);
    const float disp_w = ImGui::GetIO().DisplaySize.x;
    auto anchor_for = [&](float x, float top) {
        const float mx = std::clamp(x, ui_ctx_.px(8.0f), std::max(ui_ctx_.px(8.0f), disp_w - menu_w - ui_ctx_.px(8.0f)));
        return ImVec2(mx, top - ui_ctx_.px(6.0f));
    };

    // ---- Overflow tier (< ~500 pt): one ghost trigger with a 2 x 2 bay pip glyph ----
    if (z.rack == DeckRack::Overflow) {
        const Rect lr = z.pmod_rack;
        const ImVec2 p0 = ui_ctx_.snap(ImVec2(r.x + lr.x, r.y + lr.y));
        const ImVec2 p1 = ui_ctx_.snap(ImVec2(r.x + lr.x + lr.w, r.y + lr.y + lr.h));
        ImGui::SetCursorScreenPos(p0);
        const bool clicked = ImGui::InvisibleButton("##DeckPmodOverflow", ImVec2(p1.x - p0.x, p1.y - p0.y), ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        const bool open_here = ImGui::IsPopupOpen(kOverflowMenu);
        const float rad = ui_ctx_.px(6.0f);
        if (ImGui::IsItemActive() || open_here) {
            ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(t.pressed), none, rad);
        } else if (hovered) {
            ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(t.hover), none, rad);
        }
        if (ui::show_keyboard_focus_ring()) {
            ui::draw_focus_ring(ui_ctx_, dl, p0, p1, rad);
        }
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        // "PMOD" mono legend, 2 x 2 mini headers (filled = a card is attached), chevron.
        const float cx = (p0.x + p1.x) * 0.5f;
        {
            ImFont* mono = fonts_.mono != nullptr ? fonts_.mono : fonts_.sans;
            ImGui::PushFont(mono, ui_ctx_.font_mono_px(11));
            const ImVec2 ls = ImGui::CalcTextSize("PMOD");
            dl->AddText(ImVec2(ui_ctx_.snap(cx - ls.x * 0.5f), ui_ctx_.snap(p0.y + ui_ctx_.px(8.0f))),
                        ui::to_imu32(t.text_tertiary), "PMOD");
            ImGui::PopFont();
        }
        const float pip_w = ui_ctx_.px(10.0f);
        const float pip_h = ui_ctx_.px(7.0f);
        const float pip_gap = ui_ctx_.px(3.0f);
        const float gy0 = (p0.y + p1.y) * 0.5f - pip_h - pip_gap * 0.5f;
        std::string occupants;
        for (int b = 0; b < 4; ++b) {
            const float bx = cx + (b % 2 == 0 ? -pip_w - pip_gap * 0.5f : pip_gap * 0.5f);
            const float by = gy0 + static_cast<float>(b / 2) * (pip_h + pip_gap);
            const ImVec2 a = ui_ctx_.snap(ImVec2(bx, by));
            const ImVec2 c(a.x + ui_ctx_.px_snap(10.0f), a.y + ui_ctx_.px_snap(7.0f));
            const char* occ = pmod_bay_occupant(b);
            ui::crisp_frame(dl, ui_ctx_, a, c, ui::to_imu32(occ != nullptr ? t.signal : t.well), none, ui_ctx_.px(2.0f));
            if (occ == nullptr) {
                dl->AddRect(a, c, ui::to_imu32(t.text_tertiary, 0.6f), ui_ctx_.px(2.0f), 0, ui_ctx_.hairline());
            } else {
                occupants += occupants.empty() ? "" : ", ";
                occupants += std::string(occ) + " on " + kDeckBayNames[static_cast<std::size_t>(b)];
            }
            if (deck_ring_target().lights_pmod_bay(b)) {
                draw_deck_hl_ring(dl, ui_ctx_, a, c, ui_ctx_.px(2.0f), t.signal);
            }
        }
        ui::draw_chevron_down(dl, ImVec2(cx, p1.y - ui_ctx_.px(14.0f)), ui_ctx_.px(8.0f),
                              ui::to_imu32(hovered ? t.text_primary : t.text_secondary));
        if (hovered && !open_here) {
            const std::string tip = "Pmod headers JA\xE2\x80\x93JD" + std::string(kDot) +
                                    (occupants.empty() ? std::string("none attached") : occupants) + std::string(kDot) +
                                    "click to attach or detach";
            ui::item_tooltip(ui_ctx_, tip.c_str());
            deck_hover_next_ = highlight_from_deck_pmod(0);
        }
        if (clicked) {
            ImGui::OpenPopup(kOverflowMenu);
            ImGui::SetNextWindowPos(anchor_for(p0.x, p0.y), ImGuiCond_Always, ImVec2(0.0f, 1.0f));
        }
        ImGui::SetNextWindowSizeConstraints(ImVec2(ui_ctx_.px(180.0f), 0.0f), ImVec2(ui_ctx_.px(300.0f), FLT_MAX));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
        ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.raised));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(composite_over(t.hairline_float, t.raised)));
        if (ImGui::BeginPopup(kOverflowMenu)) {
            ui::section_label(ui_ctx_, "PMOD HEADERS", false);
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            for (int b = 0; b < 4; ++b) {
                const char* occ = pmod_bay_occupant(b);
                char lbl[48];
                std::snprintf(lbl, sizeof(lbl), "%s%s%s###DeckOvBay%d", kDeckBayNames[static_cast<std::size_t>(b)], kDot,
                              occ != nullptr ? occ : "empty", b);
                if (ImGui::BeginMenu(lbl)) {
                    draw_deck_bay_menu_items(b);
                    ImGui::EndMenu();
                }
            }
            ImGui::PopFont();
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
        deck_bay_popup_ = -1;
        return;
    }

    const bool grid = z.rack == DeckRack::Grid;
    for (int b = 0; b < 4; ++b) {
        const Rect lb = z.rack_bay(b);
        const ImVec2 p0 = ui_ctx_.snap(ImVec2(r.x + lb.x, r.y + lb.y));
        const ImVec2 p1 = ui_ctx_.snap(ImVec2(r.x + lb.x + lb.w, r.y + lb.y + lb.h));
        const char* occ = pmod_bay_occupant(b);
        const char* bay_name = kDeckBayNames[static_cast<std::size_t>(b)];

        // Generous click target: the whole bay (label, header and caption).
        const float hit_pad = ui_ctx_.px(grid ? 2.0f : 4.0f);
        const ImVec2 h0(p0.x - hit_pad, p0.y - hit_pad);
        const ImVec2 h1(p1.x + hit_pad, p1.y + hit_pad);
        char id[20];
        std::snprintf(id, sizeof(id), "##DeckBay%d", b);
        ImGui::SetCursorScreenPos(h0);
        const bool clicked = ImGui::InvisibleButton(id, ImVec2(h1.x - h0.x, h1.y - h0.y), ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        const bool held = ImGui::IsItemActive();
        const bool focus_ring = ui::show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            deck_hover_next_ = highlight_from_deck_pmod(b);
        }
        const bool menu_here = deck_bay_popup_ == b && ImGui::IsPopupOpen(kDeckBayMenu);
        const float rad = ui_ctx_.px(6.0f);
        if (held || menu_here) {
            ui::crisp_frame(dl, ui_ctx_, h0, h1, ui::to_imu32(t.pressed), none, rad);
        } else if (hovered) {
            ui::crisp_frame(dl, ui_ctx_, h0, h1, ui::to_imu32(t.hover), none, rad);
        }
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, h0, h1, rad);
        }

        // 11 pt caps label (JA..JD), tracked, tertiary. The Grid tier carries the occupant (or
        // the hover-only ghost "+") on the same line instead of a caption row.
        ImGui::PushFont(semibold, ui_ctx_.font_label_px(11));
        const float lbl_h = ImGui::GetTextLineHeight();
        const float label_y = p0.y + (z.bay_label_h - lbl_h) * 0.5f;
        if (grid) {
            const char* extra = occ != nullptr ? occ : ((hovered || menu_here) ? "+" : nullptr);
            const float name_w = ui::tracked_text_width(bay_name, tracking);
            const float gap = ui_ctx_.px(4.0f);
            float extra_w = 0.0f;
            std::string extra_s;
            if (extra != nullptr) {
                extra_s = fit_text(extra, std::max(0.0f, (p1.x - p0.x) - name_w - gap));
                extra_w = ImGui::CalcTextSize(extra_s.c_str()).x;
            }
            const float total_w = name_w + (extra != nullptr ? gap + extra_w : 0.0f);
            const float lx = p0.x + (p1.x - p0.x - total_w) * 0.5f;
            ui::draw_tracked_text(dl, ui_ctx_, ImVec2(lx, label_y), ui::to_imu32(t.text_tertiary), bay_name, tracking);
            if (extra != nullptr) {
                dl->AddText(ImVec2(ui_ctx_.snap(lx + name_w + gap), ui_ctx_.snap(label_y)),
                            ui::to_imu32(occ != nullptr ? t.text_secondary : t.text_primary), extra_s.c_str());
            }
        } else {
            const float name_w = ui::tracked_text_width(bay_name, tracking);
            ui::draw_tracked_text(dl, ui_ctx_, ImVec2(p0.x + (p1.x - p0.x - name_w) * 0.5f, label_y),
                                  ui::to_imu32(t.text_tertiary), bay_name, tracking);
        }
        ImGui::PopFont();

        // 6 x 2 header pictogram: `well` housing, 12 square contacts. Columns 0..3 carry signals
        // (pins 1-4 / 7-10), column 4 is GND and 5 is VCC (pins 5/11, 6/12). Each signal pin:
        // body = electrical level, outer rim = fading activity, diagonal mark = injected fault.
        const Rect hr = z.bay_header(b);
        const ImVec2 hh0 = ui_ctx_.snap(ImVec2(r.x + hr.x, r.y + hr.y));
        const ImVec2 hh1 = ui_ctx_.snap(ImVec2(r.x + hr.x + hr.w, r.y + hr.y + hr.h));
        ui::crisp_frame(dl, ui_ctx_, hh0, hh1, ui::to_imu32(t.well), none, ui_ctx_.px(3.0f));
        const float pitch = z.pin_pitch;
        const float half = std::max(ui_ctx_.px(1.5f), std::round(pitch * 0.28f * ui_ctx_.safe_fb_scale()) / ui_ctx_.safe_fb_scale());
        const float hl = ui_ctx_.hairline();
        for (int row = 0; row < 2; ++row) {
            for (int c = 0; c < 6; ++c) {
                const ImVec2 pc = ui_ctx_.snap(ImVec2(hh0.x + z.housing_pad + pitch * (static_cast<float>(c) + 0.5f),
                                                      hh0.y + z.housing_pad + pitch * (static_cast<float>(row) + 0.5f)));
                const ImVec2 q0(pc.x - half, pc.y - half);
                const ImVec2 q1(pc.x + half, pc.y + half);
                if (c >= 4) {
                    // Power pins: GND dimmest, VCC dim; both dark with the board off.
                    const float a = !board_power_on_ ? 0.18f : (c == 4 ? 0.22f : 0.34f);
                    dl->AddRectFilled(q0, q1, ui::to_imu32(t.text_tertiary.with_alpha(a)));
                    continue;
                }
                const auto slot = static_cast<std::size_t>(b * 8 + row * 4 + c);
                const DeckPinStyle st = deck_pmod_pin_style(sin.pmod_pins[slot], sin.has_pmod_visual);
                switch (st.body) {
                case DeckPinBody::High:
                    dl->AddRectFilled(q0, q1, ui::to_imu32(t.signal));
                    break;
                case DeckPinBody::Low:
                    dl->AddRectFilled(q0, q1, ui::to_imu32(t.text_tertiary.with_alpha(0.55f)));
                    break;
                case DeckPinBody::X:
                    dl->AddRectFilled(q0, q1, ui::to_imu32(t.warn));
                    dl->AddRectFilled(ImVec2(pc.x - half * 0.4f, pc.y - half * 0.4f), ImVec2(pc.x + half * 0.4f, pc.y + half * 0.4f),
                                      ui::to_imu32(t.well));
                    break;
                case DeckPinBody::Z:
                    dl->AddRect(q0, q1, ui::to_imu32(t.text_secondary), 0.0f, 0, std::max(hl, ui_ctx_.px(1.0f)));
                    break;
                case DeckPinBody::Idle:
                    dl->AddRectFilled(q0, q1, ui::to_imu32(occ != nullptr ? t.signal.with_alpha(0.42f) : t.text_tertiary.with_alpha(0.55f)));
                    break;
                }
                if (st.rim > 0.0f) {
                    const float o = std::max(hl, ui_ctx_.px(1.0f)) + hl;
                    dl->AddRect(ImVec2(q0.x - o, q0.y - o), ImVec2(q1.x + o, q1.y + o),
                                ui::to_imu32(t.text_primary, 0.30f + 0.70f * std::clamp(st.rim, 0.0f, 1.0f)), 0.0f, 0, hl);
                }
                if (st.fault) {
                    const ImU32 fc = ui::to_imu32(t.fault);
                    const float fw = std::max(1.5f * hl, ui_ctx_.px(1.25f));
                    dl->AddLine(ImVec2(q0.x - hl, q1.y + hl), ImVec2(q1.x + hl, q0.y - hl), fc, fw);
                }
            }
        }
        if (deck_ring_target().lights_pmod_bay(b)) {
            draw_deck_hl_ring(dl, ui_ctx_, hh0, hh1, ui_ctx_.px(3.0f), t.signal);
        }

        // Row tier caption: the attached card, or a ghost "+" that appears on hover only.
        const char* caption = occ;
        if (caption == nullptr && (hovered || menu_here)) {
            caption = "+";
        }
        if (!grid && caption != nullptr) {
            ImGui::PushFont(occ != nullptr ? fonts_.sans : semibold, ui_ctx_.font_px(occ != nullptr ? 12 : 14));
            const std::string cap = fit_text(caption, p1.x - p0.x);
            const ImVec2 cs = ImGui::CalcTextSize(cap.c_str());
            const float cy = p1.y - z.bay_name_h + (z.bay_name_h - cs.y) * 0.5f;
            dl->AddText(ImVec2(ui_ctx_.snap(p0.x + (p1.x - p0.x - cs.x) * 0.5f), ui_ctx_.snap(cy)),
                        ui::to_imu32(occ != nullptr ? t.text_secondary : t.text_primary), cap.c_str());
            ImGui::PopFont();
        }

        if (hovered && !menu_here && !clicked) {
            char tip[160];
            const char* legend = "\nPin: bright = high \xC2\xB7 dim = low \xC2\xB7 hollow = Z \xC2\xB7 rim = activity";
            if (occ != nullptr) {
                std::snprintf(tip, sizeof(tip), "%s \xC2\xB7 Pmod %s attached \xC2\xB7 click to change or detach%s", bay_name, occ, legend);
            } else {
                std::snprintf(tip, sizeof(tip), "%s \xC2\xB7 empty Pmod header \xC2\xB7 click to attach a module%s", bay_name, legend);
            }
            ui::item_tooltip(ui_ctx_, tip);
        }

        if (clicked) {
            deck_bay_popup_ = b;
            ImGui::OpenPopup(kDeckBayMenu);
            // Open upwards from the bay; keep the menu inside the display.
            menu_anchor = anchor_for(p0.x, h0.y);
            open_menu_now = true;
        }
    }

    if (open_menu_now) {
        ImGui::SetNextWindowPos(menu_anchor, ImGuiCond_Always, ImVec2(0.0f, 1.0f));
    }

    ImGui::SetNextWindowSizeConstraints(ImVec2(menu_w, 0.0f), ImVec2(ui_ctx_.px(300.0f), FLT_MAX));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.raised));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(composite_over(t.hairline_float, t.raised)));
    if (ImGui::BeginPopup(kDeckBayMenu)) {
        const int b = std::clamp(deck_bay_popup_, 0, 3);
        char title[48];
        std::snprintf(title, sizeof(title), "%s \xC2\xB7 PMOD HEADER", kDeckBayNames[static_cast<std::size_t>(b)]);
        ui::section_label(ui_ctx_, title, false);
        draw_deck_bay_menu_items(b);
        ImGui::EndPopup();
    } else if (deck_bay_popup_ >= 0) {
        deck_bay_popup_ = -1;
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);
}

} // namespace vzlab::bench3d_app

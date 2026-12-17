#include "app.hpp"
#include "artifacts.hpp"

#include "bench/3d/png_writer.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <string>
#include <utility>

namespace vzlab::bench3d_app {

using namespace vzlab::bench::d3d;

namespace {

struct VgaStatusBadge {
    std::string label;
    ColorRgba dot;
};

VgaStatusBadge describe_vga_status(
    bool demo_mode,
    bool vga_attached,
    uint32_t source,
    uint32_t signal,
    const ipc::VgaFrameInfo& info,
    bool has_frame,
    const ThemeTokens& t,
    bool powered = true) {
    if (!powered) {
        return {"NO SIGNAL", t.text_muted}; // SW8 off: the monitor loses its input
    }
    if (demo_mode) {
        return {"DEMO", t.accent_primary};
    }
    if (!vga_attached) {
        return {"NO VGA", t.text_muted};
    }
    const auto src = static_cast<ipc::VgaSource>(source);
    if (src == ipc::VgaSource::NoVgaPorts || src == ipc::VgaSource::Retired || src == ipc::VgaSource::Unbound) {
        return {"NO VGA", t.text_muted};
    }
    const auto sig = static_cast<ipc::VgaSignal>(signal);
    if (sig == ipc::VgaSignal::OutOfRange) {
        return {"OUT OF RANGE", t.accent_danger};
    }
    if (has_frame && (info.flags & ipc::kVgaFramePartial) != 0u && info.height > 0u) {
        const uint32_t pct = std::min<uint32_t>(
            99u,
            (info.rows_valid * 100u) / std::max<uint32_t>(1u, info.height));
        char buf[32];
        std::snprintf(buf, sizeof(buf), "SCANNING %u%%", static_cast<unsigned>(pct));
        return {buf, t.accent_primary};
    }
    if (sig == ipc::VgaSignal::Locked && has_frame && (info.flags & ipc::kVgaFrameComplete) != 0u) {
        return {"LOCKED", t.accent_live};
    }
    if (sig == ipc::VgaSignal::HsyncOnly || sig == ipc::VgaSignal::Locking) {
        return {"SYNCING", t.accent_primary};
    }
    return {"NO SIGNAL", t.text_muted};
}

const char* vga_pclk_label(char* buf, std::size_t n, uint32_t cpp_q8) {
    const double pclk_mhz = (cpp_q8 > 0u) ? (100.0 * 256.0 / static_cast<double>(cpp_q8)) : 0.0;
    std::snprintf(buf, n, "%.1f MHz", pclk_mhz);
    return buf;
}

} // namespace

void Bench3dApp::draw_vga_monitor(const WorkbenchRects& rects, float win_w, float win_h) {
    if (!layout_.vga_popped_out && rects.side_stage.w > 0.0f && rects.side_stage.h > 0.0f) {
        draw_vga_docked(rects.side_stage);
    } else {
        draw_vga_floating(rects.safe_viewport, win_w, win_h);
    }
}

std::string Bench3dApp::vga_footer_text(bool vga_conn) const {
    if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
        const ipc::VgaModeSpec* mode = ipc::find_vga_mode(vga_.info.timing_id);
        const char* mode_name = (mode != nullptr) ? mode->name : "Custom Raw";
        const char hs_pol = ((vga_.info.flags & ipc::kVgaFrameHsyncPositive) != 0u) ? '+' : '-';
        const char vs_pol = ((vga_.info.flags & ipc::kVgaFrameVsyncPositive) != 0u) ? '+' : '-';
        char pclk[24];
        char ln_buf[40] = "";
        if (vga_.info.rows_valid < vga_.info.height) {
            std::snprintf(
                ln_buf, sizeof(ln_buf), " (%u/%u ln)",
                static_cast<unsigned>(vga_.info.rows_valid), static_cast<unsigned>(vga_.info.height));
        }
        char fps_buf[32] = "";
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) {
            std::snprintf(fps_buf, sizeof(fps_buf), " \xC2\xB7 %.1f fps", vga_.fps_ema);
        }
        char buf[224];
        std::snprintf(
            buf, sizeof(buf),
            "%s \xC2\xB7 %ux%u%s \xC2\xB7 HS%c VS%c \xC2\xB7 %s \xC2\xB7 f#%llu%s",
            mode_name,
            static_cast<unsigned>(vga_.info.width),
            static_cast<unsigned>(vga_.info.height),
            ln_buf, hs_pol, vs_pol,
            vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8),
            static_cast<unsigned long long>(vga_.info.frame_seq),
            fps_buf);
        return buf;
    }
    const auto src = static_cast<ipc::VgaSource>(vga_.source);
    if (!opts_.demo_mode && !client_) {
        return "12-bit RGB444 \xC2\xB7 Disconnected";
    }
    if (!opts_.demo_mode && !vga_conn) {
        return "12-bit RGB444 \xC2\xB7 Channel unavailable";
    }
    if (src == ipc::VgaSource::NoVgaPorts) {
        return "12-bit RGB444 \xC2\xB7 No vga_* ports in model";
    }
    if (src == ipc::VgaSource::Retired) {
        return "12-bit RGB444 \xC2\xB7 Session retired";
    }
    return "12-bit RGB444 \xC2\xB7 Waiting for frame";
}

void Bench3dApp::save_vga_png() {
    if (!(vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u)) {
        return;
    }
    const auto dir = ensure_private_screenshot_dir();
    if (!dir.has_value()) {
        show_toast("VGA PNG export failed (private cache directory unavailable)", true);
        return;
    }
    const std::time_t now_t = std::time(nullptr);
    std::tm local_tm{};
    localtime_r(&now_t, &local_tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local_tm);
    std::filesystem::path saved_path;
    std::string err;
    if (write_png_rgba_unique(
            *dir,
            std::string("vga_") + stamp,
            vga_.info.width,
            vga_.info.height,
            vga_.rgba.data(),
            saved_path,
            err,
            false,
            100)) {
        show_toast("Saved " + saved_path.filename().string());
    } else {
        show_toast("Failed to save VGA PNG: " + err, true);
    }
}

// Fit|1:1 · Crisp|Smooth · 4:3|Square · Save PNG. Wraps onto extra rows when narrow; leaves
// the cursor below the strip.
void Bench3dApp::draw_vga_controls_row(float content_w, bool raw_raster, bool can_save) {
    static constexpr std::array<const char*, 2> kScaleLabels{"Fit", "1:1"};
    static constexpr std::array<const char*, 2> kScaleTips{
        "Scale the frame to fit the screen",
        "Integer 1:1 pixel scaling (falls back to Fit when the frame is larger than the screen)",
    };
    static constexpr std::array<const char*, 2> kFilterLabels{"Crisp", "Smooth"};
    static constexpr std::array<const char*, 2> kFilterTips{
        "Nearest-neighbour sampling (pixel-exact)",
        "Bilinear sampling",
    };
    static constexpr std::array<const char*, 2> kAspectLabels{"4:3", "Square"};
    static constexpr std::array<const char*, 2> kAspectTips{
        "4:3 CRT aspect for custom raw raster",
        "Square pixels for custom raw raster",
    };
    constexpr float kItemPad = 10.0f;
    constexpr float kCtrlH = 26.0f;

    auto seg_w = [&](const char* const* labels) {
        ImGui::PushFont(ui_ctx_.font_semibold ? ui_ctx_.font_semibold : ui_ctx_.font_sans, ui_ctx_.font_px(13));
        float w = ui_ctx_.px(6.0f);
        for (int i = 0; i < 2; ++i) {
            w += ImGui::CalcTextSize(labels[i]).x + ui_ctx_.px(kItemPad) * 2.0f;
        }
        ImGui::PopFont();
        return w;
    };
    ImGui::PushFont(ui_ctx_.font_semibold ? ui_ctx_.font_semibold : ui_ctx_.font_sans, ui_ctx_.font_px(13));
    const float save_w = ImGui::CalcTextSize("Save PNG").x + ui_ctx_.px(24.0f);
    ImGui::PopFont();

    const ImVec2 start = ImGui::GetCursorScreenPos();
    const float h = ui_ctx_.px(kCtrlH);
    const float gap = ui_ctx_.px(6.0f);
    float x = start.x;
    float y = start.y;
    auto place = [&](float w) {
        if (x > start.x + 0.5f && x + w > start.x + content_w) {
            x = start.x;
            y += h + gap;
        }
        ImGui::SetCursorScreenPos(ImVec2(x, y));
        x += w + gap;
    };

    // Honest scale toggle: when the screen is smaller than the native frame, integer 1:1
    // cannot apply, so the control shows Fit (what is actually on screen) and disables 1:1.
    const bool have_frame = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
    const bool screen_known = vga_last_screen_w_ > 0.0f && vga_last_screen_h_ > 0.0f;
    const bool integer_fits = !have_frame || !screen_known ||
        (vga_last_screen_w_ + 0.5f >= static_cast<float>(vga_.info.width) &&
         vga_last_screen_h_ + 0.5f >= static_cast<float>(vga_.info.height));
    static constexpr std::array<const char*, 2> kScaleTipsTooSmall{
        "Scale the frame to fit the screen",
        "Display pane smaller than native frame \xE2\x80\x94 scaling to Fit",
    };
    const int scale_shown = (vga_.integer_scale && integer_fits) ? 1 : 0;
    place(seg_w(kScaleLabels.data()));
    if (const int sel = ui::segmented_pills(
            ui_ctx_, "##VgaScaleMode", kScaleLabels.data(), 2, scale_shown, kCtrlH, false, false,
            integer_fits ? kScaleTips.data() : kScaleTipsTooSmall.data(), true, false, nullptr, kItemPad,
            integer_fits ? 0u : 0x2u);
        sel >= 0 && (sel == 1) != vga_.integer_scale) {
        vga_.integer_scale = (sel == 1);
        external_dirty_ = true;
    }

    place(seg_w(kFilterLabels.data()));
    if (const int sel = ui::segmented_pills(
            ui_ctx_, "##VgaFilter", kFilterLabels.data(), 2, vga_.linear ? 1 : 0, kCtrlH, false, false,
            kFilterTips.data(), true, false, nullptr, kItemPad);
        sel >= 0 && (sel == 1) != vga_.linear) {
        vga_.linear = (sel == 1);
        vga_.tex_dirty = true;
        external_dirty_ = true;
    }

    place(seg_w(kAspectLabels.data()));
    if (const int sel = ui::segmented_pills(
            ui_ctx_, "##VgaAspect", kAspectLabels.data(), 2, vga_.aspect_4x3 ? 0 : 1, kCtrlH, false, false,
            kAspectTips.data(), true, !raw_raster, "Aspect applies to custom raw raster modes", kItemPad);
        sel >= 0 && (sel == 0) != vga_.aspect_4x3) {
        vga_.aspect_4x3 = (sel == 0);
        external_dirty_ = true;
    }

    place(save_w);
    if (ui::pill_button(
            ui_ctx_, "##VgaSavePng", "Save PNG", false, std::nullopt, false, !can_save,
            "Export the current VGA frame (native resolution) to the private screenshot directory", kCtrlH,
            save_w / ui_ctx_.dpi_scale)) {
        save_vga_png();
    }

    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(ImVec2(content_w, (y + h) - start.y));
}

// Bezel + black screen + "J10 · DE-15" lip. The frame is fitted (or integer-scaled) inside the
// screen and is never cropped.
void Bench3dApp::draw_vga_screen(const ImVec2& bezel_p0, const ImVec2& bezel_p1, bool raw_raster) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float bezel_r = ui_ctx_.px(8.0f);
    ui::crisp_frame(dl, ui_ctx_, bezel_p0, bezel_p1, ui::to_imu32(t.surface3), ui::to_imu32(t.border), bezel_r);

    const float bezel_pad = ui_ctx_.px(4.0f);
    const float lip_h = ui_ctx_.px(16.0f);
    const ImVec2 scr_p0(bezel_p0.x + bezel_pad, bezel_p0.y + bezel_pad);
    const ImVec2 scr_p1(
        std::max(scr_p0.x + 1.0f, bezel_p1.x - bezel_pad),
        std::max(scr_p0.y + 1.0f, bezel_p1.y - lip_h));
    dl->AddRectFilled(scr_p0, scr_p1, IM_COL32(0, 0, 0, 255), ui_ctx_.px(3.0f));

    ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(11));
    const char* silk = "J10 \xC2\xB7 DE-15";
    const ImVec2 silk_sz = ImGui::CalcTextSize(silk);
    dl->AddText(
        ImVec2(std::round((bezel_p0.x + bezel_p1.x - silk_sz.x) * 0.5f), std::round(scr_p1.y + (lip_h - silk_sz.y) * 0.5f)),
        ui::to_imu32(t.text_secondary),
        silk);
    ImGui::PopFont();

    const bool vga_conn = (client_ && client_->vga_attached());
    const auto src = static_cast<ipc::VgaSource>(vga_.source);
    const auto sig = static_cast<ipc::VgaSignal>(vga_.signal);
    const bool show_active_image = board_power_on_ && vga_.has_frame &&
        vga_.info.width > 0u &&
        vga_.info.height > 0u &&
        renderer_.vga_texture_id() != 0u &&
        (opts_.demo_mode ||
         (vga_conn && src == ipc::VgaSource::Live &&
          (sig == ipc::VgaSignal::Locked || sig == ipc::VgaSignal::Locking)));

    vga_last_screen_w_ = scr_p1.x - scr_p0.x;
    vga_last_screen_h_ = scr_p1.y - scr_p0.y;
    if (show_active_image) {
        const float scr_w = scr_p1.x - scr_p0.x;
        const float scr_h = scr_p1.y - scr_p0.y;
        const float src_aspect = (raw_raster && !vga_.aspect_4x3)
            ? (static_cast<float>(vga_.info.width) / static_cast<float>(vga_.info.height))
            : (4.0f / 3.0f);
        float disp_w = scr_w;
        float disp_h = scr_h;
        bool used_integer = false;
        if (vga_.integer_scale) {
            const uint32_t kx = static_cast<uint32_t>(std::max(0.0f, std::floor(scr_w / static_cast<float>(vga_.info.width))));
            const uint32_t ky = static_cast<uint32_t>(std::max(0.0f, std::floor(scr_h / static_cast<float>(vga_.info.height))));
            const uint32_t k = std::min(kx, ky);
            if (k >= 1u) {
                disp_w = static_cast<float>(vga_.info.width * k);
                disp_h = static_cast<float>(vga_.info.height * k);
                used_integer = true;
            }
        }
        if (!used_integer) {
            if (scr_w / scr_h > src_aspect) {
                disp_h = scr_h;
                disp_w = disp_h * src_aspect;
            } else {
                disp_w = scr_w;
                disp_h = disp_w / src_aspect;
            }
        }
        const float iw = std::clamp(ui_ctx_.snap(disp_w), 1.0f, scr_w);
        const float ih = std::clamp(ui_ctx_.snap(disp_h), 1.0f, scr_h);
        const float ix = ui_ctx_.snap(scr_p0.x + (scr_w - iw) * 0.5f);
        const float iy = ui_ctx_.snap(scr_p0.y + (scr_h - ih) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(ix, iy));
        ImGui::Image(
            static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.vga_texture_id())),
            ImVec2(iw, ih),
            ImVec2(0.0f, 0.0f),
            ImVec2(1.0f, 1.0f));
        return;
    }

    const char* heading = "No Signal";
    const char* subline = "Drive vga_hs / vga_vs / vga_r / vga_g / vga_b on J10";
    if (!opts_.demo_mode && !client_) {
        heading = "Disconnected";
        subline = "Waiting for live simulation session";
    } else if (!opts_.demo_mode && !vga_conn) {
        heading = "VGA Channel Unavailable";
        subline = "Supervisor did not expose VGA monitor SHM";
    } else if (src == ipc::VgaSource::NoVgaPorts) {
        heading = "No VGA Ports";
        subline = "Active bitstream has no vga_* ports on J10";
    } else if (src == ipc::VgaSource::Retired) {
        heading = "Session Retired";
        subline = "Worker exited or restarted";
    } else if (src == ipc::VgaSource::Unbound) {
        heading = "Binding VGA...";
        subline = "Waiting for worker VGA source";
    } else if (sig == ipc::VgaSignal::OutOfRange) {
        heading = "Out of Range";
        subline = "Timing exceeds 1024x768 monitor envelope";
    } else if (sig == ipc::VgaSignal::HsyncOnly) {
        heading = "Syncing...";
        subline = "HSYNC detected; waiting for VSYNC lock";
    } else if (sig == ipc::VgaSignal::Locking) {
        heading = "Locking...";
        subline = "Capturing initial frame";
    }

    const float cx = (scr_p0.x + scr_p1.x) * 0.5f;
    const float cy = (scr_p0.y + scr_p1.y) * 0.5f;
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(15));
    const ImVec2 h_sz = ImGui::CalcTextSize(heading);
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    const ImVec2 s_sz = ImGui::CalcTextSize(subline);
    ImGui::PopFont();
    const float gap_txt = ui_ctx_.px(6.0f);
    const float top_txt_y = cy - (h_sz.y + gap_txt + s_sz.y) * 0.5f;
    dl->PushClipRect(scr_p0, scr_p1, true);
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(15));
    dl->AddText(ImVec2(std::round(cx - h_sz.x * 0.5f), std::round(top_txt_y)), IM_COL32(230, 233, 237, 255), heading);
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    dl->AddText(
        ImVec2(std::round(cx - s_sz.x * 0.5f), std::round(top_txt_y + h_sz.y + gap_txt)), IM_COL32(182, 188, 197, 255), subline);
    ImGui::PopFont();
    dl->PopClipRect();
}

// Key/value telemetry card under the docked screen.
void Bench3dApp::draw_vga_telemetry_card(const ImVec2& p0, float w, float max_h, bool vga_conn) {
    const ThemeTokens& t = *ui_ctx_.theme;
    std::array<std::pair<const char*, std::string>, 7> rows{};
    std::size_t n = 0;
    char buf[96];
    const char* source = "Live RTL";
    if (opts_.demo_mode) {
        source = "Demo \xC2\xB7 SMPTE test pattern";
    } else if (!client_) {
        source = "Disconnected";
    } else if (!vga_conn) {
        source = "Channel unavailable";
    }
    rows[n++] = {"Source", source};
    if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
        const ipc::VgaModeSpec* mode = ipc::find_vga_mode(vga_.info.timing_id);
        rows[n++] = {"Mode", (mode != nullptr) ? mode->name : "Custom raw raster"};
        if (vga_.info.rows_valid < vga_.info.height) {
            std::snprintf(
                buf, sizeof(buf), "%u \xC3\x97 %u (%u/%u lines)", static_cast<unsigned>(vga_.info.width),
                static_cast<unsigned>(vga_.info.height), static_cast<unsigned>(vga_.info.rows_valid),
                static_cast<unsigned>(vga_.info.height));
        } else {
            std::snprintf(
                buf, sizeof(buf), "%u \xC3\x97 %u", static_cast<unsigned>(vga_.info.width),
                static_cast<unsigned>(vga_.info.height));
        }
        rows[n++] = {"Raster", buf};
        char pclk[24];
        rows[n++] = {"Pixel clock", vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8)};
        std::snprintf(
            buf, sizeof(buf), "HS%c  VS%c",
            ((vga_.info.flags & ipc::kVgaFrameHsyncPositive) != 0u) ? '+' : '-',
            ((vga_.info.flags & ipc::kVgaFrameVsyncPositive) != 0u) ? '+' : '-');
        rows[n++] = {"Sync", buf};
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) {
            std::snprintf(
                buf, sizeof(buf), "#%llu \xC2\xB7 %.1f fps", static_cast<unsigned long long>(vga_.info.frame_seq), vga_.fps_ema);
        } else {
            std::snprintf(buf, sizeof(buf), "#%llu", static_cast<unsigned long long>(vga_.info.frame_seq));
        }
        rows[n++] = {"Frame", buf};
    } else {
        rows[n++] = {"Signal", vga_footer_text(vga_conn)};
    }
    rows[n++] = {"Colour", "12-bit RGB444 \xC2\xB7 nearest-neighbour"};
    if (vga_.linear) {
        rows[n - 1].second = "12-bit RGB444 \xC2\xB7 bilinear";
    }

    const float pad = ui_ctx_.px(12.0f);
    const float title_h = ui_ctx_.px(22.0f);
    const float row_h = ui_ctx_.px(21.0f);
    // Rows are in priority order: drop the tail (colour, frame, ...) before giving up the card.
    const float rows_fit = std::floor((max_h - pad * 2.0f - title_h) / row_h);
    if (rows_fit >= 3.0f) {
        n = std::min(n, static_cast<std::size_t>(rows_fit));
    }
    const float card_h = pad * 2.0f + title_h + row_h * static_cast<float>(n);
    if (rows_fit < 3.0f || card_h > max_h) {
        // Not enough room for the card: a single wrapped telemetry line instead.
        ImGui::SetCursorScreenPos(p0);
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w); // window-local wrap position
        ImGui::TextUnformatted(vga_footer_text(vga_conn).c_str());
        ImGui::PopTextWrapPos();
        ImGui::PopStyleColor();
        ImGui::PopFont();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const ImVec2 p1(p0.x + w, p0.y + card_h);
    ui::crisp_frame(dl, ui_ctx_, p0, p1, ui::to_imu32(t.surface2), ui::to_imu32(t.border), ui_ctx_.px(8.0f));
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(11));
    dl->AddText(ImVec2(ui_ctx_.snap(p0.x + pad), ui_ctx_.snap(p0.y + pad)), ui::to_imu32(t.text_secondary), "SIGNAL TELEMETRY");
    ImGui::PopFont();
    const float key_w = ui_ctx_.px(92.0f);
    float y = p0.y + pad + title_h;
    for (std::size_t i = 0; i < n; ++i) {
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        dl->AddText(ImVec2(ui_ctx_.snap(p0.x + pad), ui_ctx_.snap(y + ui_ctx_.px(2.0f))), ui::to_imu32(t.text_secondary), rows[i].first);
        ImGui::PopFont();
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        dl->PushClipRect(ImVec2(p0.x + pad + key_w, y), ImVec2(p1.x - pad, y + row_h), true);
        dl->AddText(ImVec2(ui_ctx_.snap(p0.x + pad + key_w), ui_ctx_.snap(y + ui_ctx_.px(2.0f))), ui::to_imu32(t.text_primary), rows[i].second.c_str());
        dl->PopClipRect();
        ImGui::PopFont();
        y += row_h;
    }
    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(w, card_h));
}

void Bench3dApp::draw_vga_docked(const Rect& stage) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(stage.x, stage.y), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(stage.w, stage.h), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 1.0f));
    const bool visible = ImGui::Begin(
        "##VgaMonitorDocked", nullptr,
        ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing);
    if (visible) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        // Hairline separating the stage from the board viewport.
        ui::crisp_vline(dl, ui_ctx_, ui_ctx_.snap(stage.x), stage.y, stage.y + stage.h, ui::to_imu32(t.border));

        const bool vga_conn = (client_ && client_->vga_attached());
        const VgaStatusBadge badge = describe_vga_status(
            opts_.demo_mode, vga_conn, vga_.source, vga_.signal, vga_.info, vga_.has_frame, t, board_power_on_);
        const float inset = ui_ctx_.px(14.0f);
        const float edge = ui_ctx_.px(6.0f);
        const float header_h = ui_ctx_.px(44.0f);
        const float mid_y = stage.y + header_h * 0.5f;

        // ---- Custom header: "VGA Monitor · J10" + status chip ... [Pop out] [×] ----
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
        const char* title = "VGA Monitor \xC2\xB7 J10";
        const ImVec2 title_sz = ImGui::CalcTextSize(title);
        dl->AddText(ImVec2(ui_ctx_.snap(stage.x + inset), ui_ctx_.snap(mid_y - title_sz.y * 0.5f)), ui::to_imu32(t.text_primary), title);
        ImGui::PopFont();
        const float close_sz = 28.0f;
        const float close_x = stage.x + stage.w - inset - ui_ctx_.px(close_sz);
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        const float pop_w = ImGui::CalcTextSize("Pop out").x + ui_ctx_.px(24.0f + 20.0f);
        ImGui::PopFont();
        const float pop_x = close_x - ui_ctx_.px(6.0f) - pop_w;
        const float chip_x = stage.x + inset + title_sz.x + ui_ctx_.px(10.0f);
        if (chip_x + ui_ctx_.px(60.0f) < pop_x) {
            ImGui::SetCursorScreenPos(ImVec2(chip_x, std::round(mid_y - ui_ctx_.px(11.0f))));
            ui::status_chip(ui_ctx_, badge.label.c_str(), badge.dot);
        }
        ImGui::SetCursorScreenPos(ImVec2(pop_x, std::round(mid_y - ui_ctx_.px(14.0f))));
        if (ui::pill_button(
                ui_ctx_, "##VgaPopOut", "Pop out", false, ui::IconId::PopOut, false, false,
                "Float the monitor over the board and return to the previous workspace", 28.0f,
                pop_w / ui_ctx_.dpi_scale, false, true)) {
            layout_.vga_popped_out = true;
            set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench);
            vga_.open = true;
            external_dirty_ = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(close_x, std::round(mid_y - ui_ctx_.px(close_sz * 0.5f))));
        if (ui::icon_button(ui_ctx_, "##VgaDockClose", ui::IconId::Close, false, "Close VGA monitor (back to Bench)", close_sz)) {
            close_vga_monitor();
        }
        ui::crisp_hline(dl, ui_ctx_, stage.x, stage.x + stage.w, stage.y + header_h, ui::to_imu32(t.border));

        // ---- Controls strip ----
        const float content_w = std::max(ui_ctx_.px(120.0f), stage.w - inset * 2.0f);
        ImGui::SetCursorScreenPos(ImVec2(stage.x + inset, stage.y + header_h + ui_ctx_.px(9.0f)));
        const bool raw_raster = vga_.has_frame && ((vga_.info.flags & ipc::kVgaFrameRawRaster) != 0u);
        const bool can_save = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
        draw_vga_controls_row(content_w, raw_raster, can_save);
        const float strip_bottom = ImGui::GetItemRectMax().y;

        // ---- 4:3 screen sized to the stage width (bezel never crops the frame) ----
        const float bezel_x0 = stage.x + edge;
        const float bezel_w = std::max(ui_ctx_.px(80.0f), stage.w - edge * 2.0f);
        const float bezel_pad = ui_ctx_.px(4.0f);
        const float lip_h = ui_ctx_.px(16.0f);
        const float bezel_y0 = strip_bottom + ui_ctx_.px(10.0f);
        const float stage_bottom = stage.y + stage.h - edge;
        const float screen_w = bezel_w - bezel_pad * 2.0f;
        const float max_screen_h = std::max(ui_ctx_.px(60.0f), stage_bottom - bezel_y0 - bezel_pad - lip_h - ui_ctx_.px(40.0f));
        const float screen_h = std::min(std::round(screen_w * 0.75f), max_screen_h);
        const ImVec2 bezel_p0(bezel_x0, bezel_y0);
        const ImVec2 bezel_p1(bezel_x0 + bezel_w, bezel_y0 + bezel_pad + screen_h + lip_h);
        draw_vga_screen(bezel_p0, bezel_p1, raw_raster);

        // ---- Telemetry footer card ----
        const ImVec2 card_p0(stage.x + inset, bezel_p1.y + ui_ctx_.px(12.0f));
        draw_vga_telemetry_card(card_p0, content_w, stage_bottom - card_p0.y, vga_conn);
    }
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
}

void Bench3dApp::draw_vga_floating(const Rect& safe_r, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float pad = ui_ctx_.px(10.0f);
    const float dock_clear = ui_ctx_.px(64.0f); // keep the bottom-left Camera Dock reachable
    const Rect bounds = (safe_r.w > ui_ctx_.px(64.0f) && safe_r.h > ui_ctx_.px(64.0f))
        ? safe_r
        : Rect{0.0f, 0.0f, std::max(1.0f, win_w), std::max(1.0f, win_h)};

    const float avail_w = std::max(ui_ctx_.px(160.0f), bounds.w - pad * 2.0f);
    const float avail_h = std::max(ui_ctx_.px(140.0f), bounds.h - pad * 2.0f);
    const float min_w = std::min(ui_ctx_.px(320.0f), avail_w);
    const float min_h = std::min(ui_ctx_.px(260.0f), avail_h);
    const float avail_default_h = std::max(min_h, std::min(avail_h, bounds.h - pad - dock_clear));
    const float def_w = std::clamp(ui_ctx_.px(536.0f), min_w, avail_w);
    const float def_h = std::clamp(ui_ctx_.px(488.0f), min_h, avail_default_h);

    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, min_h), ImVec2(avail_w, avail_h));
    ImGui::SetNextWindowSize(ImVec2(def_w, def_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(
        ImVec2(std::round(bounds.x + bounds.w - def_w - pad), std::round(bounds.y + pad)),
        ImGuiCond_FirstUseEver);

    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(10.0f), ui_ctx_.px(8.0f)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));

    bool keep_open = true;
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
    const bool visible = ImGui::Begin(
        "VGA Monitor \xC2\xB7 J10##VgaMonitorFloat",
        &keep_open,
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopFont();

    if (visible) {
        ImVec2 cur_pos = ImGui::GetWindowPos();
        ImVec2 cur_sz = ImGui::GetWindowSize();
        const ImVec2 clamped_sz(std::clamp(cur_sz.x, min_w, avail_w), std::clamp(cur_sz.y, min_h, avail_h));
        if (std::abs(clamped_sz.x - cur_sz.x) > 0.5f || std::abs(clamped_sz.y - cur_sz.y) > 0.5f) {
            ImGui::SetWindowSize(clamped_sz);
            cur_sz = clamped_sz;
        }
        const float min_x = bounds.x + pad;
        const float min_y = bounds.y + pad;
        const float max_x = std::max(min_x, bounds.x + bounds.w - cur_sz.x - pad);
        const float max_y = std::max(min_y, bounds.y + bounds.h - cur_sz.y - pad);
        const ImVec2 clamped_pos(
            std::round(std::clamp(cur_pos.x, min_x, max_x)),
            std::round(std::clamp(cur_pos.y, min_y, max_y)));
        if (std::abs(clamped_pos.x - cur_pos.x) > 0.5f || std::abs(clamped_pos.y - cur_pos.y) > 0.5f) {
            ImGui::SetWindowPos(clamped_pos);
        }

        const bool vga_conn = (client_ && client_->vga_attached());
        const VgaStatusBadge badge = describe_vga_status(
            opts_.demo_mode, vga_conn, vga_.source, vga_.signal, vga_.info, vga_.has_frame, t, board_power_on_);
        const float content_w = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x);

        // Row 1: status chip ... [Dock]
        const ImVec2 row0 = ImGui::GetCursorScreenPos();
        ImGui::SetCursorScreenPos(ImVec2(row0.x, row0.y + ui_ctx_.px(2.0f)));
        ui::status_chip(ui_ctx_, badge.label.c_str(), badge.dot);
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        const float dock_w = ImGui::CalcTextSize("Dock").x + ui_ctx_.px(24.0f);
        ImGui::PopFont();
        ImGui::SetCursorScreenPos(ImVec2(row0.x + content_w - dock_w, row0.y));
        if (ui::pill_button(
                ui_ctx_, "##VgaDock", "Dock", false, std::nullopt, false, false,
                "Dock the monitor beside the board (Video workspace, Ctrl+3)", 26.0f, dock_w / ui_ctx_.dpi_scale,
                false, true)) {
            layout_.vga_popped_out = false;
            set_workspace_mode(WorkspaceMode::Video);
        }
        ImGui::SetCursorScreenPos(ImVec2(row0.x, row0.y + ui_ctx_.px(26.0f) + ui_ctx_.px(6.0f)));

        const bool raw_raster = vga_.has_frame && ((vga_.info.flags & ipc::kVgaFrameRawRaster) != 0u);
        const bool can_save = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
        draw_vga_controls_row(content_w, raw_raster, can_save);

        const std::string footer_text = vga_footer_text(vga_conn);
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        const float footer_line_h = ImGui::GetTextLineHeight();
        const float footer_wrapped_h = ImGui::CalcTextSize(footer_text.c_str(), nullptr, false, content_w).y;
        ImGui::PopFont();
        const float footer_reserve_h = ui_ctx_.px(3.0f) + ImGui::GetStyle().ItemSpacing.y + std::max(footer_line_h, footer_wrapped_h);

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
        const float avail_bezel_h = std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - footer_reserve_h);
        const ImVec2 bezel_p0 = ImGui::GetCursorScreenPos();
        const ImVec2 bezel_p1(bezel_p0.x + content_w, bezel_p0.y + avail_bezel_h);
        draw_vga_screen(bezel_p0, bezel_p1, raw_raster);

        ImGui::SetCursorScreenPos(ImVec2(bezel_p0.x, bezel_p1.y));
        ImGui::Dummy(ImVec2(content_w, ui_ctx_.px(3.0f)));
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_mono_px(12));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::TextWrapped("%s", footer_text.c_str());
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);

    if (!keep_open) {
        close_vga_monitor();
    }
}

} // namespace vzlab::bench3d_app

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
    const ThemeTokens& t) {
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

} // namespace

void Bench3dApp::draw_vga_monitor(const Rect& safe_r, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float pad = ui_ctx_.px(10.0f);
    const float cam_bar_clear = ui_ctx_.px(66.0f);
    const Rect bounds = (safe_r.w > ui_ctx_.px(64.0f) && safe_r.h > ui_ctx_.px(64.0f))
        ? safe_r
        : Rect{0.0f, 0.0f, std::max(1.0f, win_w), std::max(1.0f, win_h)};

    const float avail_w = std::max(ui_ctx_.px(160.0f), bounds.w - pad * 2.0f);
    const float avail_h = std::max(ui_ctx_.px(140.0f), bounds.h - pad * 2.0f);
    const float min_w = std::min(ui_ctx_.px(320.0f), avail_w);
    const float min_h = std::min(ui_ctx_.px(260.0f), avail_h);
    const float avail_default_h = std::max(min_h, std::min(avail_h, bounds.h - pad - cam_bar_clear));
    const float def_w = std::clamp(ui_ctx_.px(536.0f), min_w, avail_w);
    const float def_h = std::clamp(ui_ctx_.px(484.0f), min_h, avail_default_h);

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

    const bool was_open = vga_.open;
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
    const bool visible = ImGui::Begin(
        "VGA Monitor \xC2\xB7 J10##VgaMonitor",
        &vga_.open,
        ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopFont();

    if (was_open && !vga_.open) {
        external_dirty_ = true;
    }

    if (visible) {
        ImVec2 cur_pos = ImGui::GetWindowPos();
        ImVec2 cur_sz = ImGui::GetWindowSize();
        const ImVec2 clamped_sz(
            std::clamp(cur_sz.x, min_w, avail_w),
            std::clamp(cur_sz.y, min_h, avail_h));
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
            opts_.demo_mode,
            vga_conn,
            vga_.source,
            vga_.signal,
            vga_.info,
            vga_.has_frame,
            t);

        const float content_w = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x);
        const float gap_sm = ui_ctx_.px(6.0f);

        // Measure header chip + right-aligned control strip so narrow widths wrap cleanly.
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(12));
        const float chip_w = ui_ctx_.px(18.0f + 6.4f + 6.0f) + ImGui::CalcTextSize(badge.label.c_str()).x;
        ImGui::PopFont();

        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        const float seg_w = ui_ctx_.px(6.0f) +
            (ImGui::CalcTextSize("Fit").x + ui_ctx_.px(24.0f)) +
            (ImGui::CalcTextSize("1:1").x + ui_ctx_.px(24.0f));
        const float filter_lbl_w = std::max(ImGui::CalcTextSize("Crisp").x, ImGui::CalcTextSize("Smooth").x) + ui_ctx_.px(24.0f);
        const float aspect_lbl_w = std::max(ImGui::CalcTextSize("4:3").x, ImGui::CalcTextSize("Square").x) + ui_ctx_.px(24.0f);
        const float save_w = ImGui::CalcTextSize("Save PNG").x + ui_ctx_.px(24.0f);
        ImGui::PopFont();
        const float controls_w = seg_w + gap_sm + filter_lbl_w + gap_sm + aspect_lbl_w + gap_sm + save_w;

        const float row_start_x = ImGui::GetCursorPosX();
        const float row_y = ImGui::GetCursorPosY();
        ui::status_chip(ui_ctx_, badge.label.c_str(), badge.dot);

        const bool single_row = (content_w >= chip_w + gap_sm + controls_w);
        if (single_row) {
            ImGui::SameLine(0.0f, 0.0f);
            ImGui::SetCursorPos(ImVec2(row_start_x + content_w - controls_w, row_y));
        }
        float strip_x = 0.0f;
        auto advance_strip = [&](float item_w, bool first) {
            if (first) {
                strip_x = item_w;
                return;
            }
            if (single_row || (strip_x + gap_sm + item_w <= content_w)) {
                ImGui::SameLine(0.0f, gap_sm);
                strip_x += gap_sm + item_w;
            } else {
                strip_x = item_w;
            }
        };

        advance_strip(seg_w, true);
        static constexpr std::array<const char*, 2> kScaleLabels{"Fit", "1:1"};
        static constexpr std::array<const char*, 2> kScaleTips{
            "Scale active frame to fit monitor screen",
            "Integer 1:1 pixel scaling (falls back to Fit if larger than screen)",
        };
        const int scale_sel = ui::segmented_pills(
            ui_ctx_,
            "##VgaScaleMode",
            kScaleLabels.data(),
            2,
            vga_.integer_scale ? 1 : 0,
            24.0f,
            false,
            false,
            kScaleTips.data(),
            true);
        if (scale_sel >= 0) {
            const bool next_int = (scale_sel == 1);
            if (next_int != vga_.integer_scale) {
                vga_.integer_scale = next_int;
                external_dirty_ = true;
            }
        }

        advance_strip(filter_lbl_w, false);
        if (ui::pill_button(
                ui_ctx_,
                "##VgaFilter",
                vga_.linear ? "Smooth" : "Crisp",
                vga_.linear,
                std::nullopt,
                false,
                false,
                "Toggle nearest-neighbour (Crisp) vs bilinear (Smooth) filtering",
                24.0f,
                filter_lbl_w / ui_ctx_.dpi_scale)) {
            vga_.linear = !vga_.linear;
            vga_.tex_dirty = true;
            external_dirty_ = true;
        }

        const bool raw_raster = vga_.has_frame && ((vga_.info.flags & ipc::kVgaFrameRawRaster) != 0u);
        advance_strip(aspect_lbl_w, false);
        if (ui::pill_button(
                ui_ctx_,
                "##VgaAspect",
                vga_.aspect_4x3 ? "4:3" : "Square",
                raw_raster && !vga_.aspect_4x3,
                std::nullopt,
                false,
                !raw_raster,
                raw_raster
                    ? "Toggle 4:3 CRT aspect vs square-pixel aspect for custom raw raster"
                    : "Aspect toggle applies to custom raw raster modes",
                24.0f,
                aspect_lbl_w / ui_ctx_.dpi_scale)) {
            vga_.aspect_4x3 = !vga_.aspect_4x3;
            external_dirty_ = true;
        }

        const bool can_save = vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u;
        advance_strip(save_w, false);
        if (ui::pill_button(
                ui_ctx_,
                "##VgaSavePng",
                "Save PNG",
                false,
                std::nullopt,
                false,
                !can_save,
                "Export active VGA frame to private screenshot directory",
                24.0f,
                save_w / ui_ctx_.dpi_scale)) {
            const auto dir = ensure_private_screenshot_dir();
            if (!dir.has_value()) {
                show_toast("VGA PNG export failed (private cache directory unavailable)", true);
            } else {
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
        }

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));

        const auto src = static_cast<ipc::VgaSource>(vga_.source);
        const auto sig = static_cast<ipc::VgaSignal>(vga_.signal);

        char footer_buf[224];
        const char* footer_text = nullptr;
        if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
            const ipc::VgaModeSpec* mode = ipc::find_vga_mode(vga_.info.timing_id);
            const char* mode_name = (mode != nullptr) ? mode->name : "Custom Raw";
            const char hs_pol = ((vga_.info.flags & ipc::kVgaFrameHsyncPositive) != 0u) ? '+' : '-';
            const char vs_pol = ((vga_.info.flags & ipc::kVgaFrameVsyncPositive) != 0u) ? '+' : '-';
            const double pclk_mhz = (vga_.info.cpp_q8 > 0u)
                ? (100.0 * 256.0 / static_cast<double>(vga_.info.cpp_q8))
                : 0.0;
            char ln_buf[40] = "";
            if (vga_.info.rows_valid < vga_.info.height) {
                std::snprintf(
                    ln_buf,
                    sizeof(ln_buf),
                    " (%u/%u ln)",
                    static_cast<unsigned>(vga_.info.rows_valid),
                    static_cast<unsigned>(vga_.info.height));
            }
            char fps_buf[32] = "";
            if (vga_.fps_ema > 0.0 && !opts_.deterministic) {
                std::snprintf(fps_buf, sizeof(fps_buf), " \xC2\xB7 %.1f fps", vga_.fps_ema);
            }
            std::snprintf(
                footer_buf,
                sizeof(footer_buf),
                "%s \xC2\xB7 %ux%u%s \xC2\xB7 HS%c VS%c \xC2\xB7 %.1f MHz \xC2\xB7 f#%llu%s",
                mode_name,
                static_cast<unsigned>(vga_.info.width),
                static_cast<unsigned>(vga_.info.height),
                ln_buf,
                hs_pol,
                vs_pol,
                pclk_mhz,
                static_cast<unsigned long long>(vga_.info.frame_seq),
                fps_buf);
            footer_text = footer_buf;
        } else {
            footer_text = "12-bit RGB444 \xC2\xB7 Waiting for frame";
            if (!opts_.demo_mode && !client_) {
                footer_text = "12-bit RGB444 \xC2\xB7 Disconnected";
            } else if (!opts_.demo_mode && !vga_conn) {
                footer_text = "12-bit RGB444 \xC2\xB7 Channel unavailable";
            } else if (src == ipc::VgaSource::NoVgaPorts) {
                footer_text = "12-bit RGB444 \xC2\xB7 No vga_* ports in model";
            } else if (src == ipc::VgaSource::Retired) {
                footer_text = "12-bit RGB444 \xC2\xB7 Session retired";
            }
        }

        // Reserve footer height for wrapped monospace telemetry so narrow widths do not clip.
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_px(12));
        const float footer_line_h = ImGui::GetTextLineHeight();
        const float footer_wrapped_h = ImGui::CalcTextSize(footer_text, nullptr, false, content_w).y;
        ImGui::PopFont();
        const float footer_reserve_h =
            ui_ctx_.px(4.0f) + ImGui::GetStyle().ItemSpacing.y * 2.0f +
            std::max(footer_line_h, footer_wrapped_h) + ui_ctx_.px(2.0f);

        const float avail_bezel_h = std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - footer_reserve_h);
        const ImVec2 bezel_p0 = ImGui::GetCursorScreenPos();
        const ImVec2 bezel_p1(bezel_p0.x + content_w, bezel_p0.y + avail_bezel_h);

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float bezel_r = ui_ctx_.px(8.0f);
        dl->AddRectFilled(bezel_p0, bezel_p1, ui::to_imu32(t.surface3), bezel_r);
        dl->AddRect(bezel_p0, bezel_p1, ui::to_imu32(t.border), bezel_r, ImDrawFlags_None, 1.0f);

        const float bezel_pad = ui_ctx_.px(4.0f);
        const float lip_h = ui_ctx_.px(16.0f);
        const ImVec2 scr_p0(bezel_p0.x + bezel_pad, bezel_p0.y + bezel_pad);
        const ImVec2 scr_p1(
            std::max(scr_p0.x + 1.0f, bezel_p1.x - bezel_pad),
            std::max(scr_p0.y + 1.0f, bezel_p1.y - lip_h));

        dl->AddRectFilled(scr_p0, scr_p1, IM_COL32(0, 0, 0, 255), ui_ctx_.px(3.0f));

        // Bottom bezel lip silkscreen label
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_px(12));
        const char* silk = "J10 \xC2\xB7 DE-15";
        const ImVec2 silk_sz = ImGui::CalcTextSize(silk);
        dl->AddText(
            ImVec2(
                std::round(bezel_p0.x + (content_w - silk_sz.x) * 0.5f),
                std::round(scr_p1.y + (lip_h - silk_sz.y) * 0.5f)),
            ui::to_imu32(t.text_secondary),
            silk);
        ImGui::PopFont();

        const bool show_active_image = vga_.has_frame &&
            vga_.info.width > 0u &&
            vga_.info.height > 0u &&
            renderer_.vga_texture_id() != 0u &&
            (opts_.demo_mode ||
             (vga_conn && src == ipc::VgaSource::Live &&
              (sig == ipc::VgaSignal::Locked || sig == ipc::VgaSignal::Locking)));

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

            const float iw = std::clamp(std::round(disp_w), 1.0f, scr_w);
            const float ih = std::clamp(std::round(disp_h), 1.0f, scr_h);
            const float ix = std::floor(scr_p0.x + (scr_w - iw) * 0.5f);
            const float iy = std::floor(scr_p0.y + (scr_h - ih) * 0.5f);
            ImGui::SetCursorScreenPos(ImVec2(ix, iy));
            ImGui::Image(
                static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.vga_texture_id())),
                ImVec2(iw, ih),
                ImVec2(0.0f, 0.0f),
                ImVec2(1.0f, 1.0f));
        } else {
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
            const float total_txt_h = h_sz.y + gap_txt + s_sz.y;
            const float top_txt_y = cy - total_txt_h * 0.5f;

            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(15));
            dl->AddText(
                ImVec2(std::round(cx - h_sz.x * 0.5f), std::round(top_txt_y)),
                IM_COL32(230, 233, 237, 255),
                heading);
            ImGui::PopFont();

            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            dl->AddText(
                ImVec2(std::round(cx - s_sz.x * 0.5f), std::round(top_txt_y + h_sz.y + gap_txt)),
                IM_COL32(182, 188, 197, 255),
                subline);
            ImGui::PopFont();
        }

        ImGui::SetCursorScreenPos(ImVec2(bezel_p0.x, bezel_p1.y));
        ImGui::Dummy(ImVec2(content_w, ui_ctx_.px(4.0f)));

        // Wrapped monospace telemetry footer (t.text_secondary on t.surface1)
        ImGui::PushFont(fonts_.mono ? fonts_.mono : fonts_.sans, ui_ctx_.font_px(12));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::TextWrapped("%s", footer_text);
        ImGui::PopStyleColor();
        ImGui::PopFont();
    }

    ImGui::End();
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(3);
}

} // namespace vzlab::bench3d_app

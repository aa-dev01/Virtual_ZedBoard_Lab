#include "app.hpp"
#include "artifacts.hpp"

#include "bench/3d/png_writer.hpp"
#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <string>

namespace vzlab::bench3d_app {

using namespace vzlab::bench::d3d;

namespace {

struct VgaHeadline { std::string text; ColorRgba dot; };

std::string vga_mode_text(const ipc::VgaFrameInfo& info, bool has_frame) {
    if (!has_frame || !info.width || !info.height) return {};
    char buf[64];
    unsigned hz = 0u;
    if (const auto* m = ipc::find_vga_mode(info.timing_id); m && info.cpp_q8) {
        hz = static_cast<unsigned>(std::lround((100.0e6 * 256.0 / static_cast<double>(info.cpp_q8)) / (static_cast<double>(m->h_total()) * m->v_total())));
    }
    if (hz) std::snprintf(buf, sizeof(buf), "%u\xC3\x97%u @ %u Hz", info.width, info.height, hz);
    else std::snprintf(buf, sizeof(buf), "%u\xC3\x97%u", info.width, info.height);
    return buf;
}

VgaHeadline describe_vga_headline(bool demo, bool conn, uint32_t src_u, uint32_t sig_u, const ipc::VgaFrameInfo& info, bool has_f, const ThemeTokens& t, bool pwr) {
    if (!pwr) return {"No signal", t.fault};
    if (demo) {
        const auto m = vga_mode_text(info, has_f);
        return {"Demo signal \xC2\xB7 " + (m.empty() ? std::string("640\xC3\x97" "480 @ 60 Hz") : m), t.live};
    }
    if (!conn) return {"No VGA channel", t.text_tertiary};
    const auto src = static_cast<ipc::VgaSource>(src_u);
    if (src == ipc::VgaSource::NoVgaPorts) return {"No VGA ports", t.text_tertiary};
    if (src == ipc::VgaSource::Retired || src == ipc::VgaSource::Unbound) return {"No signal", t.text_tertiary};
    const auto sig = static_cast<ipc::VgaSignal>(sig_u);
    if (sig == ipc::VgaSignal::OutOfRange) return {"Out of range", t.fault};
    if (has_f && (info.flags & ipc::kVgaFramePartial) && info.height) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "Scanning %u%%", std::min<uint32_t>(99u, (info.rows_valid * 100u) / info.height));
        return {buf, t.warn};
    }
    if (sig == ipc::VgaSignal::Locked && has_f && (info.flags & ipc::kVgaFrameComplete)) {
        const auto m = vga_mode_text(info, has_f);
        return {m.empty() ? std::string("Live") : ("Live \xC2\xB7 " + m), t.live};
    }
    if (sig == ipc::VgaSignal::HsyncOnly || sig == ipc::VgaSignal::Locking) return {"Syncing", t.warn};
    return {"No signal", t.text_tertiary};
}

const char* vga_pclk_label(char* buf, std::size_t n, uint32_t cpp_q8) {
    std::snprintf(buf, n, "%.1f MHz", cpp_q8 ? (100.0 * 256.0 / static_cast<double>(cpp_q8)) : 0.0);
    return buf;
}

} // namespace

std::string Bench3dApp::vga_footer_text(bool vga_conn) const {
    if (vga_.has_frame && vga_.info.width && vga_.info.height) {
        const auto* m = ipc::find_vga_mode(vga_.info.timing_id);
        char pclk[24], ln[40] = "", fps[32] = "", buf[224];
        if (vga_.info.rows_valid < vga_.info.height) std::snprintf(ln, sizeof(ln), " (%u/%u ln)", vga_.info.rows_valid, vga_.info.height);
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) std::snprintf(fps, sizeof(fps), " \xC2\xB7 %.1f fps", vga_.fps_ema);
        std::snprintf(buf, sizeof(buf), "%s \xC2\xB7 %ux%u%s \xC2\xB7 HS%c VS%c \xC2\xB7 %s \xC2\xB7 f#%llu%s",
                      m ? m->name : "Custom Raw", vga_.info.width, vga_.info.height, ln,
                      (vga_.info.flags & ipc::kVgaFrameHsyncPositive) ? '+' : '-',
                      (vga_.info.flags & ipc::kVgaFrameVsyncPositive) ? '+' : '-',
                      vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8),
                      static_cast<unsigned long long>(vga_.info.frame_seq), fps);
        return buf;
    }
    const auto src = static_cast<ipc::VgaSource>(vga_.source);
    if (!opts_.demo_mode && !client_) return "12-bit RGB444 \xC2\xB7 Disconnected";
    if (!opts_.demo_mode && !vga_conn) return "12-bit RGB444 \xC2\xB7 Channel unavailable";
    if (src == ipc::VgaSource::NoVgaPorts) return "12-bit RGB444 \xC2\xB7 No vga_* ports in model";
    if (src == ipc::VgaSource::Retired) return "12-bit RGB444 \xC2\xB7 Session retired";
    return "12-bit RGB444 \xC2\xB7 Waiting for frame";
}

void Bench3dApp::draw_vga_save_button(const char* id, float sz) {
    const bool can_save = vga_.has_frame && vga_.info.width && vga_.info.height;
    const auto sig = static_cast<ipc::VgaSignal>(vga_.signal);
    const bool live_sig = board_power_on_ && (opts_.demo_mode ||
        (client_ && client_->vga_attached() && static_cast<ipc::VgaSource>(vga_.source) == ipc::VgaSource::Live &&
         (sig == ipc::VgaSignal::Locked || sig == ipc::VgaSignal::Locking)));
    char tip[96];
    if (!can_save) std::snprintf(tip, sizeof(tip), "Save PNG \xC2\xB7 no frame yet");
    else std::snprintf(tip, sizeof(tip), live_sig ? "Save PNG \xC2\xB7 frame #%llu at native resolution" : "Save last frame #%llu",
                       static_cast<unsigned long long>(vga_.info.frame_seq));
    if (ui::ghost_icon_button(ui_ctx_, id, ui::IconId::Save, tip, nullptr, sz, false, !can_save)) save_vga_png();
}

void Bench3dApp::save_vga_png() {
    if (!(vga_.has_frame && vga_.info.width && vga_.info.height)) return;
    const auto dir = ensure_private_screenshot_dir();
    if (!dir) { show_toast("VGA PNG export failed (private cache directory unavailable)", true); return; }
    const std::time_t now_t = std::time(nullptr);
    std::tm tm{}; localtime_r(&now_t, &tm);
    char stamp[32]; std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &tm);
    std::filesystem::path saved; std::string err;
    if (write_png_rgba_unique(*dir, std::string("vga_") + stamp, vga_.info.width, vga_.info.height, vga_.rgba.data(), saved, err, false, 100)) {
        show_toast("Saved " + saved.filename().string());
    } else show_toast("Failed to save VGA PNG: " + err, true);
}

void Bench3dApp::draw_vga_controls_row(float content_w, bool raw_raster) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float h = ui_ctx_.px(28.0f), gap = ui_ctx_.px(2.0f), ggap = ui_ctx_.px(6.0f);
    const bool have = vga_.has_frame && vga_.info.width && vga_.info.height;
    const bool known = vga_last_screen_w_ > 0.0f && vga_last_screen_h_ > 0.0f;
    const int k = (have && known) ? std::max(0, std::min(static_cast<int>(std::floor(vga_last_screen_w_ / static_cast<float>(vga_.info.width))),
                                                         static_cast<int>(std::floor(vga_last_screen_h_ / static_cast<float>(vga_.info.height))))) : 0;
    const bool int_fits = !have || !known || k >= 1;
    char int_lbl[32];
    if (have && known && k >= 1) std::snprintf(int_lbl, sizeof(int_lbl), "Exact %d\xC3\x97", k);
    else std::snprintf(int_lbl, sizeof(int_lbl), "Exact");

    struct Choice { const char* id; const char* lbl; const char* tip; bool active; bool dis; int act; };
    const bool sc_int = vga_.integer_scale && int_fits;
    const std::array<std::array<Choice, 2>, 3> groups{{
        {{{"##VgaFit", "Fit", "Scale the frame to fit the screen", !sc_int, false, 0},
          {"##VgaInt", int_lbl, int_fits ? "Every signal pixel becomes a whole number of screen pixels" : "Needs more room: this area is smaller than the picture", sc_int, !int_fits, 1}}},
        {{{"##VgaCrisp", "Crisp", "Hard pixel edges", !vga_.linear, false, 2},
          {"##VgaSmooth", "Smooth", "Blend neighbouring pixels", vga_.linear, false, 3}}},
        {{{"##VgaAsp43", "4:3", raw_raster ? "4:3 CRT aspect for custom raw raster" : "Aspect applies to custom raw raster modes", vga_.aspect_4x3, !raw_raster, 4},
          {"##VgaAspSq", "Square", raw_raster ? "Square pixels for custom raw raster" : "Aspect applies to custom raw raster modes", !vga_.aspect_4x3, !raw_raster, 5}}},
    }};

    const ImVec2 start = ImGui::GetCursorScreenPos();
    float x = start.x, y = start.y;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    float sep_w = 0.0f;
    { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); sep_w = ImGui::CalcTextSize("\xC2\xB7").x + ggap * 2.0f; }

    for (std::size_t g = 0, ng = raw_raster ? 3u : 2u; g < ng; ++g) {
        float gw = 0.0f;
        for (const auto& c : groups[g]) gw += ui::studio_button_width(ui_ctx_, {.label = c.lbl}) + gap;
        if (g > 0u && x + sep_w + gw > start.x + content_w + 0.5f) { x = start.x; y += h + ui_ctx_.px(4.0f); }
        else if (g > 0u) {
            ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 ds = ImGui::CalcTextSize("\xC2\xB7");
            dl->AddText(ui_ctx_.snap(ImVec2(x + ggap, y + (h - ds.y) * 0.5f)), ui::to_imu32(t.text_tertiary), "\xC2\xB7");
            x += sep_w;
        }
        for (const auto& c : groups[g]) {
            ImGui::SetCursorScreenPos(ImVec2(x, y));
            const ui::BtnSpec bs{.label = c.lbl, .tooltip = c.tip, .tone = c.active ? ui::BtnTone::Selected : ui::BtnTone::Ghost, .height = 28.0f, .disabled = c.dis};
            if (ui::studio_button(ui_ctx_, c.id, bs) && !c.active) {
                if (c.act <= 1) vga_.integer_scale = (c.act == 1);
                else if (c.act <= 3) { vga_.linear = (c.act == 3); vga_.tex_dirty = true; }
                else vga_.aspect_4x3 = (c.act == 4);
                external_dirty_ = true;
            }
            x += ui::studio_button_width(ui_ctx_, bs) + gap;
        }
    }
    ImGui::SetCursorScreenPos(start);
    ImGui::Dummy(ImVec2(content_w, (y + h) - start.y));
}

void Bench3dApp::draw_vga_screen(const ImVec2& b0, const ImVec2& b1, bool raw_raster) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ui::crisp_frame(dl, ui_ctx_, b0, b1, ui::to_imu32(t.well), 0u, ui_ctx_.px(8.0f));
    const float bpad = ui_ctx_.px(12.0f), lip = ui_ctx_.px(20.0f);
    const ImVec2 s0(b0.x + bpad, b0.y + bpad), s1(std::max(s0.x + 1.0f, b1.x - bpad), std::max(s0.y + 1.0f, b1.y - lip));
    dl->AddRectFilled(s0, s1, IM_COL32(0, 0, 0, 255), ui_ctx_.px(3.0f));
    {
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(11));
        const char* silk = "J10 \xC2\xB7 DE-15";
        const ImVec2 ss = ImGui::CalcTextSize(silk);
        dl->AddText(ImVec2(std::round((b0.x + b1.x - ss.x) * 0.5f), std::round(s1.y + (lip - ss.y) * 0.5f)), ui::to_imu32(t.text_tertiary), silk);
    }

    const bool conn = client_ && client_->vga_attached();
    const auto src = static_cast<ipc::VgaSource>(vga_.source);
    const auto sig = static_cast<ipc::VgaSignal>(vga_.signal);
    vga_last_screen_w_ = s1.x - s0.x; vga_last_screen_h_ = s1.y - s0.y;
    const bool show = board_power_on_ && vga_.has_frame && vga_.info.width && vga_.info.height && renderer_.vga_texture_id() &&
        (opts_.demo_mode || (conn && src == ipc::VgaSource::Live && (sig == ipc::VgaSignal::Locked || sig == ipc::VgaSignal::Locking)));
    if (show) {
        const float sw = vga_last_screen_w_, sh = vga_last_screen_h_;
        const float asp = (raw_raster && !vga_.aspect_4x3) ? (static_cast<float>(vga_.info.width) / static_cast<float>(vga_.info.height)) : (4.0f / 3.0f);
        float dw = sw, dh = sh;
        uint32_t k = 0u;
        if (vga_.integer_scale) {
            k = std::min(static_cast<uint32_t>(std::max(0.0f, std::floor(sw / static_cast<float>(vga_.info.width)))),
                         static_cast<uint32_t>(std::max(0.0f, std::floor(sh / static_cast<float>(vga_.info.height)))));
        }
        if (k >= 1u) { dw = static_cast<float>(vga_.info.width * k); dh = static_cast<float>(vga_.info.height * k); }
        else if (sw / sh > asp) { dh = sh; dw = dh * asp; }
        else { dw = sw; dh = dw / asp; }
        const float iw = std::clamp(ui_ctx_.snap(dw), 1.0f, sw), ih = std::clamp(ui_ctx_.snap(dh), 1.0f, sh);
        ImGui::SetCursorScreenPos(ImVec2(ui_ctx_.snap(s0.x + (sw - iw) * 0.5f), ui_ctx_.snap(s0.y + (sh - ih) * 0.5f)));
        ImGui::Image(static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.vga_texture_id())), ImVec2(iw, ih));
        return;
    }

    const char* head = "No Signal", *sub = "Drive vga_hs / vga_vs / vga_r / vga_g / vga_b on J10";
    if (!opts_.demo_mode && !client_) { head = "Disconnected"; sub = "Waiting for live simulation session"; }
    else if (!opts_.demo_mode && !conn) { head = "VGA Channel Unavailable"; sub = "Supervisor did not expose VGA monitor SHM"; }
    else if (src == ipc::VgaSource::NoVgaPorts) { head = "No VGA Ports"; sub = "Active bitstream has no vga_* ports on J10"; }
    else if (src == ipc::VgaSource::Retired) { head = "Session Retired"; sub = "Worker exited or restarted"; }
    else if (src == ipc::VgaSource::Unbound) { head = "Binding VGA..."; sub = "Waiting for worker VGA source"; }
    else if (sig == ipc::VgaSignal::OutOfRange) { head = "Out of Range"; sub = "Timing exceeds 1024x768 monitor envelope"; }
    else if (sig == ipc::VgaSignal::HsyncOnly) { head = "Syncing..."; sub = "HSYNC detected; waiting for VSYNC lock"; }
    else if (sig == ipc::VgaSignal::Locking) { head = "Locking..."; sub = "Capturing initial frame"; }

    ImVec2 hs, ss;
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); hs = ImGui::CalcTextSize(head); }
    { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); ss = ImGui::CalcTextSize(sub); }
    const float cx = (s0.x + s1.x) * 0.5f, gap = ui_ctx_.px(6.0f), ty = (s0.y + s1.y - hs.y - gap - ss.y) * 0.5f;
    dl->PushClipRect(s0, s1, true);
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); dl->AddText(ImVec2(std::round(cx - hs.x * 0.5f), std::round(ty)), IM_COL32(230, 233, 237, 255), head); }
    { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ImVec2(std::round(cx - ss.x * 0.5f), std::round(ty + hs.y + gap)), IM_COL32(182, 188, 197, 255), sub); }
    dl->PopClipRect();
}

void Bench3dApp::draw_vga_telemetry_card(const ImVec2& p0, float w, float max_h, bool vga_conn) {
    const ThemeTokens& t = *ui_ctx_.theme;
    std::array<std::pair<const char*, std::string>, 7> rows{};
    std::size_t n = 0;
    char buf[96], pclk[24];
    rows[n++] = {"Source", opts_.demo_mode ? "Demo \xC2\xB7 SMPTE test pattern" : (!client_ ? "Disconnected" : (!vga_conn ? "Channel unavailable" : "Live RTL"))};
    if (vga_.has_frame && vga_.info.width && vga_.info.height) {
        const auto* m = ipc::find_vga_mode(vga_.info.timing_id);
        rows[n++] = {"Mode", m ? m->name : "Custom raw raster"};
        if (vga_.info.rows_valid < vga_.info.height)
            std::snprintf(buf, sizeof(buf), "%u \xC3\x97 %u (%u/%u lines)", vga_.info.width, vga_.info.height, vga_.info.rows_valid, vga_.info.height);
        else std::snprintf(buf, sizeof(buf), "%u \xC3\x97 %u", vga_.info.width, vga_.info.height);
        rows[n++] = {"Raster", buf};
        rows[n++] = {"Pixel clock", vga_pclk_label(pclk, sizeof(pclk), vga_.info.cpp_q8)};
        std::snprintf(buf, sizeof(buf), "HS%c  VS%c", (vga_.info.flags & ipc::kVgaFrameHsyncPositive) ? '+' : '-', (vga_.info.flags & ipc::kVgaFrameVsyncPositive) ? '+' : '-');
        rows[n++] = {"Sync", buf};
        if (vga_.fps_ema > 0.0 && !opts_.deterministic) std::snprintf(buf, sizeof(buf), "#%llu \xC2\xB7 %.1f fps", static_cast<unsigned long long>(vga_.info.frame_seq), vga_.fps_ema);
        else std::snprintf(buf, sizeof(buf), "#%llu", static_cast<unsigned long long>(vga_.info.frame_seq));
        rows[n++] = {"Frame", buf};
    } else rows[n++] = {"Signal", vga_footer_text(vga_conn)};
    rows[n++] = {"Colour", vga_.linear ? "12-bit RGB444 \xC2\xB7 smooth" : "12-bit RGB444 \xC2\xB7 crisp"};

    const float th = ui_ctx_.px(24.0f), rh = ui_ctx_.px(22.0f), rfit = std::floor((max_h - th) / rh);
    if (rfit >= 3.0f) n = std::min(n, static_cast<std::size_t>(rfit));
    const float bh = th + rh * static_cast<float>(n);
    if (rfit < 3.0f || bh > max_h) {
        ImGui::SetCursorScreenPos(p0);
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", vga_footer_text(vga_conn).c_str());
        ImGui::PopTextWrapPos();
        return;
    }
    ImDrawList* dl = ImGui::GetWindowDrawList();
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); dl->AddText(ui_ctx_.snap(p0), ui::to_imu32(t.text_primary), "Signal"); }
    const float kw = ui_ctx_.px(92.0f);
    for (std::size_t i = 0; i < n; ++i) {
        const float y = p0.y + th + rh * static_cast<float>(i);
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ui_ctx_.snap(ImVec2(p0.x, y + (rh - ImGui::GetTextLineHeight()) * 0.5f)), ui::to_imu32(t.text_secondary), rows[i].first); }
        {
            ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
            dl->PushClipRect(ImVec2(p0.x + kw, y), ImVec2(p0.x + w, y + rh), true);
            dl->AddText(ui_ctx_.snap(ImVec2(p0.x + kw, y + (rh - ImGui::GetTextLineHeight()) * 0.5f)), ui::to_imu32(t.text_primary), rows[i].second.c_str());
            dl->PopClipRect();
        }
    }
    ImGui::SetCursorScreenPos(p0);
    ImGui::Dummy(ImVec2(w, bh));
}

void Bench3dApp::draw_vga_monitor(const WorkbenchRects& rects, float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const bool docked = !layout_.vga_popped_out && rects.side_stage.w > 0.0f && rects.side_stage.h > 0.0f;
    const bool conn = client_ && client_->vga_attached();
    const VgaHeadline head = describe_vga_headline(opts_.demo_mode, conn, vga_.source, vga_.signal, vga_.info, vga_.has_frame, t, board_power_on_);
    const bool raw = vga_.has_frame && (vga_.info.flags & ipc::kVgaFrameRawRaster);

    auto draw_status = [&](ImDrawList* dl, float x0, float y0, float h, float max_w) {
        const float ds = ui_ctx_.px(12.0f);
        if (max_w <= ds + ui_ctx_.px(24.0f)) return;
        const float my = y0 + h * 0.5f;
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 sz = ImGui::CalcTextSize(head.text.c_str());
        dl->AddCircleFilled(ui_ctx_.snap(ImVec2(x0 + ui_ctx_.px(3.0f), my)), ui_ctx_.px(3.0f), ui::to_imu32(head.dot), 12);
        dl->PushClipRect(ImVec2(x0, y0), ImVec2(x0 + max_w, y0 + h), true);
        dl->AddText(ui_ctx_.snap(ImVec2(x0 + ds, my - sz.y * 0.5f)), ui::to_imu32(t.text_secondary), head.text.c_str());
        dl->PopClipRect();
    };

    if (docked) {
        const Rect& st = rects.side_stage;
        ui::ScopedWindow win("##VgaMonitorDocked", ImVec2(st.x, st.y), ImVec2(st.w, st.h),
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoTitleBar |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing,
            ImVec2(0, 0), 0.0f, 0.0f, t.chrome);
        if (!win) return;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        ui::crisp_vline(dl, ui_ctx_, ui_ctx_.snap(st.x), st.y, st.y + st.h, ui::to_imu32(t.hairline));
        const float ins = ui_ctx_.px(14.0f), hdr_h = ui_ctx_.px(44.0f), my = st.y + hdr_h * 0.5f, isz = 28.0f, igap = ui_ctx_.px(4.0f);
        float tw = 0.0f;
        {
            ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(14));
            const ImVec2 ts = ImGui::CalcTextSize("VGA \xC2\xB7 J10");
            dl->AddText(ui_ctx_.snap(ImVec2(st.x + ins, my - ts.y * 0.5f)), ui::to_imu32(t.text_primary), "VGA \xC2\xB7 J10");
            tw = ts.x;
        }
        const float iw = ui_ctx_.px(isz) * 3.0f + igap * 2.0f, ix0 = st.x + st.w - ins + ui_ctx_.px(4.0f) - iw;
        const float sx = st.x + ins + tw + ui_ctx_.px(16.0f);
        draw_status(dl, sx, st.y, hdr_h, ix0 - ui_ctx_.px(8.0f) - sx);

        const float iy = std::round(my - ui_ctx_.px(isz) * 0.5f);
        ImGui::SetCursorScreenPos(ImVec2(ix0, iy)); draw_vga_save_button("##VgaSavePng", isz);
        ImGui::SetCursorScreenPos(ImVec2(ix0 + ui_ctx_.px(isz) + igap, iy));
        if (ui::ghost_icon_button(ui_ctx_, "##VgaPopOut", ui::IconId::PopOut, "Pop out \xC2\xB7 float the monitor over the board", nullptr, isz)) {
            layout_.vga_popped_out = true; set_workspace_mode(layout_.bottom_open ? WorkspaceMode::Scope : WorkspaceMode::Bench);
            vga_.open = external_dirty_ = true;
        }
        ImGui::SetCursorScreenPos(ImVec2(ix0 + (ui_ctx_.px(isz) + igap) * 2.0f, iy));
        if (ui::ghost_icon_button(ui_ctx_, "##VgaDockClose", ui::IconId::Close, "Close the VGA monitor (back to Bench)", nullptr, isz)) close_vga_monitor();

        const float cw = std::max(ui_ctx_.px(120.0f), st.w - ins * 2.0f);
        ImGui::SetCursorScreenPos(ImVec2(st.x + ins, st.y + hdr_h));
        draw_vga_controls_row(cw, raw);
        const float by0 = ImGui::GetItemRectMax().y + ui_ctx_.px(8.0f), sb = st.y + st.h - ui_ctx_.px(6.0f);
        const float bpad = ui_ctx_.px(12.0f), lip = ui_ctx_.px(20.0f), bw = std::max(ui_ctx_.px(80.0f), st.w - ins * 2.0f);
        const float sh = std::min(std::round((bw - bpad * 2.0f) * 0.75f), std::max(ui_ctx_.px(60.0f), sb - by0 - bpad - lip - ui_ctx_.px(40.0f)));
        const ImVec2 b0(st.x + ins, by0), b1(st.x + ins + bw, by0 + bpad + sh + lip);
        draw_vga_screen(b0, b1, raw);
        draw_vga_telemetry_card(ImVec2(st.x + ins, b1.y + ui_ctx_.px(16.0f)), cw, sb - b1.y - ui_ctx_.px(16.0f), conn);
        return;
    }

    const Rect& sr = rects.safe_viewport;
    const float pad = ui_ctx_.px(10.0f);
    const Rect bnd = (sr.w > ui_ctx_.px(64.0f) && sr.h > ui_ctx_.px(64.0f)) ? sr : Rect{0, 0, std::max(1.0f, win_w), std::max(1.0f, win_h)};
    const float av_w = std::max(ui_ctx_.px(160.0f), bnd.w - pad * 2.0f), av_h = std::max(ui_ctx_.px(140.0f), bnd.h - pad * 2.0f);
    const float min_w = std::min(ui_ctx_.px(320.0f), av_w), min_h = std::min(ui_ctx_.px(260.0f), av_h);
    const float def_w = std::clamp(ui_ctx_.px(536.0f), min_w, av_w);
    const float def_h = std::clamp(ui_ctx_.px(488.0f), min_h, std::max(min_h, std::min(av_h, bnd.h - pad - ui_ctx_.px(64.0f))));
    ImGui::SetNextWindowSizeConstraints(ImVec2(min_w, min_h), ImVec2(av_w, av_h));
    ImGui::SetNextWindowSize(ImVec2(def_w, def_h), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowPos(ImVec2(std::round(bnd.x + bnd.w - def_w - pad), std::round(bnd.y + pad)), ImGuiCond_FirstUseEver);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, ui_ctx_.px(8.0f)));
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.raised, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.hairline_float));
    bool keep_open = true;
    bool vis = false;
    { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(13)); vis = ImGui::Begin("VGA \xC2\xB7 J10##VgaMonitorFloat", &keep_open, ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse); }
    if (vis) {
        ImVec2 wp = ImGui::GetWindowPos(), ws = ImGui::GetWindowSize();
        const ImVec2 cs(std::clamp(ws.x, min_w, av_w), std::clamp(ws.y, min_h, av_h));
        if (std::abs(cs.x - ws.x) > 0.5f || std::abs(cs.y - ws.y) > 0.5f) { ImGui::SetWindowSize(cs); ws = cs; }
        const ImVec2 cp(std::round(std::clamp(wp.x, bnd.x + pad, std::max(bnd.x + pad, bnd.x + bnd.w - ws.x - pad))),
                        std::round(std::clamp(wp.y, bnd.y + pad, std::max(bnd.y + pad, bnd.y + bnd.h - ws.y - pad))));
        if (std::abs(cp.x - wp.x) > 0.5f || std::abs(cp.y - wp.y) > 0.5f) ImGui::SetWindowPos(cp);

        const float cw = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x), rh = ui_ctx_.px(28.0f);
        const ImVec2 r0 = ImGui::GetCursorScreenPos();
        const ui::BtnSpec bdock{.label = "Dock", .tooltip = "Dock the monitor beside the board (Video workspace, Ctrl+3)", .height = 28.0f};
        const float dw = ui::studio_button_width(ui_ctx_, bdock), sx = r0.x + cw - dw - ui_ctx_.px(32.0f);
        draw_status(ImGui::GetWindowDrawList(), r0.x, r0.y, rh, sx - ui_ctx_.px(6.0f) - r0.x);
        ImGui::SetCursorScreenPos(ImVec2(sx, r0.y)); draw_vga_save_button("##VgaSavePngFloat", 28.0f);
        ImGui::SetCursorScreenPos(ImVec2(r0.x + cw - dw, r0.y));
        if (ui::studio_button(ui_ctx_, "##VgaDock", bdock)) { layout_.vga_popped_out = false; set_workspace_mode(WorkspaceMode::Video); }
        ImGui::SetCursorScreenPos(ImVec2(r0.x, r0.y + rh + ui_ctx_.px(4.0f)));
        draw_vga_controls_row(cw, raw);

        const std::string ftxt = vga_footer_text(conn);
        float fres = 0.0f;
        { ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12)); fres = ui_ctx_.px(3.0f) + ImGui::GetStyle().ItemSpacing.y + std::max(ImGui::GetTextLineHeight(), ImGui::CalcTextSize(ftxt.c_str(), nullptr, false, cw).y); }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(2.0f)));
        const ImVec2 b0 = ImGui::GetCursorScreenPos(), b1(b0.x + cw, b0.y + std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - fres));
        draw_vga_screen(b0, b1, raw);
        ImGui::SetCursorScreenPos(ImVec2(b0.x, b1.y)); ImGui::Dummy(ImVec2(cw, ui_ctx_.px(3.0f)));
        ui::ScopedFont sf(ui_ctx_.mono(), ui_ctx_.font_mono_px(12));
        ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
        ImGui::TextWrapped("%s", ftxt.c_str());
        ImGui::PopStyleColor();
    }
    ImGui::End();
    ImGui::PopStyleColor(2); ImGui::PopStyleVar(3);
    if (!keep_open) close_vga_monitor();
}

} // namespace vzlab::bench3d_app

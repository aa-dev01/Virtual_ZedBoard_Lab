#include "app.hpp"
#include "artifacts.hpp"
#include "net_meta.hpp"

#include "bench/3d/board_model.hpp"
#include "bench/3d/png_writer.hpp"

#include "imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <ctime>

namespace vzlab::bench3d_app {

using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

void Bench3dApp::draw_top_bar(const Rect& r) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (ImDrawList* bg_dl = ImGui::GetBackgroundDrawList()) {
        ui::draw_soft_shadow(
            bg_dl,
            ImVec2(r.x, r.y),
            ImVec2(r.x + r.w, r.y + r.h),
            0.0f,
            t.shadow_color,
            ui_ctx_.px(10.0f),
            ui_ctx_.px(2.0f));
    }

    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.98f));
    ImGui::Begin(
        "##TopBar", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse);

    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float mid_y = r.y + r.h * 0.5f;
    // Crisp bottom border: 1 pt rounded to whole physical pixels (same weight as the drawer
    // edges and window borders), snapped to the physical pixel grid.
    {
        const float hl = ui_ctx_.stroke(1.0f);
        const float y1 = ui_ctx_.snap(r.y + r.h);
        dl->AddRectFilled(ImVec2(r.x, y1 - hl), ImVec2(r.x + r.w, y1), ui::to_imu32(t.border));
    }

    // ---- Left Zone: 22px Z Emblem + 16px Semibold Title + 22px Status Chip ----
    float lx = r.x + ui_ctx_.px(14.0f);
    const float emblem_sz = ui_ctx_.px(22.0f);
    ui::draw_vector_icon(dl, ui::IconId::ChipZ, ImVec2(lx + emblem_sz * 0.5f, mid_y), emblem_sz, ui::to_imu32(t.accent_primary));
    lx += emblem_sz + ui_ctx_.px(10.0f);

    ImFont* title_font = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImGui::PushFont(title_font, ui_ctx_.font_px(16));
    const char* title = "Virtual ZedBoard";
    const ImVec2 title_sz = ImGui::CalcTextSize(title);
    dl->AddText(ImVec2(std::round(lx), std::round(mid_y - title_sz.y * 0.5f)), ui::to_imu32(t.text_primary), title);
    ImGui::PopFont();
    lx += title_sz.x + ui_ctx_.px(12.0f);

    // Truthful mode + run-state chip: always agrees with the Run/Pause button and clock.
    const char* status_lbl = "DEMO \xC2\xB7 PAUSED";
    ColorRgba status_dot = t.accent_primary;
    if (opts_.demo_mode) {
        status_lbl = demo_running_ ? "DEMO \xC2\xB7 RUNNING" : "DEMO \xC2\xB7 PAUSED";
        status_dot = demo_running_ ? t.accent_live : t.accent_primary;
    } else if (!client_) {
        status_lbl = "OFFLINE";
        status_dot = t.accent_danger;
    } else if (!has_snapshot_) {
        status_lbl = "SYNCING";
        status_dot = t.accent_primary;
    } else if (snapshot_.state == State::paused) {
        status_lbl = "LIVE \xC2\xB7 PAUSED";
        status_dot = t.accent_primary;
    } else if (snapshot_.state == State::faulted) {
        status_lbl = "LIVE \xC2\xB7 FAULTED";
        status_dot = t.accent_danger;
    } else if (snapshot_.state == State::exited) {
        status_lbl = "LIVE \xC2\xB7 EXITED";
        status_dot = t.text_muted;
    } else {
        status_lbl = "LIVE \xC2\xB7 RUNNING";
        status_dot = t.accent_live;
    }
    ImGui::SetCursorScreenPos(ImVec2(lx, std::round(mid_y - ui_ctx_.px(11.0f))));
    ui::status_chip(ui_ctx_, status_lbl, status_dot);
    float left_end_x = ImGui::GetItemRectMax().x + ui_ctx_.px(14.0f);

    if (!opts_.launch_report.empty() && !opts_.display_probe) {
        ImGui::SetCursorScreenPos(ImVec2(left_end_x, std::round(mid_y - ui_ctx_.px(13.0f))));
        if (ui::pill_button(
                ui_ctx_,
                "##LaunchVisBtn",
                "Window visible / F2",
                visibility_confirmed_,
                visibility_confirmed_ ? std::make_optional(ui::IconId::Check) : std::nullopt,
                !visibility_confirmed_,
                false,
                visibility_confirmed_ ? "Desktop window visibility confirmed" : "Confirm desktop window visibility (F2)",
                26.0f)) {
            set_visibility_confirmed(true);
        }
        left_end_x = ImGui::GetItemRectMax().x + ui_ctx_.px(12.0f);
    }

    // ---- Right Cluster: Command Palette Field + Analyzer|Inspector Pill + Theme + Overflow ----
    const bool show_cmd_field = (r.w >= ui_ctx_.px(1160.0f));
    const float cmd_w = show_cmd_field ? ui_ctx_.px(210.0f) : ui_ctx_.px(32.0f);
    const float ctrl_h = ui_ctx_.px(32.0f);
    const float ctrl_y = std::round(mid_y - ctrl_h * 0.5f);
    const float icon_sz = ui_ctx_.px(32.0f);
    const float gap_sm = ui_ctx_.px(6.0f);
    const float gap_md = ui_ctx_.px(10.0f);

    const bool show_pacing = !opts_.demo_mode && live() && has_snapshot_ && snapshot_.mode == 0u;
    const bool show_vga = opts_.vga_monitor || opts_.demo_mode ||
        (client_ && client_->vga_attached() && vga_.source == static_cast<uint32_t>(ipc::VgaSource::Live));
    static constexpr std::array<const char*, 2> kDrawerLabels{"Analyzer", "Inspector"};
    static constexpr std::array<const char*, 2> kDrawerTips{"Toggle Logic Analyzer", "Toggle Hardware Inspector"};
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
    const float pacing_w = std::max(
        ImGui::CalcTextSize("1\xC3\x97 RT").x,
        ImGui::CalcTextSize("Turbo").x) + ui_ctx_.px(24.0f);
    const float vga_w = ImGui::CalcTextSize("VGA").x + ui_ctx_.px(28.0f);
    const float drawers_w = ui_ctx_.px(9.0f) +
                            (ImGui::CalcTextSize(kDrawerLabels[0]).x + ui_ctx_.px(24.0f)) +
                            (ImGui::CalcTextSize(kDrawerLabels[1]).x + ui_ctx_.px(24.0f));
    ImGui::PopFont();

    const float right_group_w = cmd_w + gap_md +
        (show_pacing ? pacing_w + gap_md : 0.0f) +
        (show_vga ? vga_w + gap_md : 0.0f) +
        drawers_w + gap_md + icon_sz + gap_sm + icon_sz;
    const float right_start_x = std::max(left_end_x + ui_ctx_.px(12.0f), r.x + r.w - right_group_w - ui_ctx_.px(14.0f));
    float rx = right_start_x;

    // Command Palette Field Trigger (or compact search icon below 1160px)
    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (show_cmd_field) {
        const ImVec2 fp0(rx, ctrl_y);
        const ImVec2 fp1(rx + cmd_w, ctrl_y + ctrl_h);
        const bool clicked = ImGui::InvisibleButton("##TopCmdTrigger", ImVec2(cmd_w, ctrl_h), ImGuiButtonFlags_EnableNav);
        const bool hovered = ImGui::IsItemHovered();
        const bool focus_ring = ui::show_keyboard_focus_ring();
        if (hovered) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float ht = ui_ctx_.animate_id(ImGui::GetID("##TopCmdTrigger"), hovered || focus_ring, 0.14f);
        // Search field = recessed input well with an interactive control boundary.
        const ColorRgba fbg = ui::lerp_rgba(t.surface_well, t.surface2, ht);
        ui::crisp_frame(
            dl, ui_ctx_, fp0, fp1, ui::to_imu32(fbg),
            ui::to_imu32(hovered ? t.text_muted : t.border_control), ui_ctx_.px(7.0f));
        ui::top_bevel(dl, ui_ctx_, fp0, fp1, ui::recessed_lip_col(t), ui_ctx_.px(7.0f));
        if (focus_ring) {
            ui::draw_focus_ring(ui_ctx_, dl, fp0, fp1, ui_ctx_.px(7.0f));
        }

        const float s_icon = ui_ctx_.px(14.0f);
        ui::draw_vector_icon(
            dl,
            ui::IconId::Search,
            ImVec2(fp0.x + ui_ctx_.px(10.0f) + s_icon * 0.5f, mid_y),
            s_icon,
            ui::to_imu32(t.text_muted));

        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const char* ph = "Search commands\xE2\x80\xA6";
        const ImVec2 ph_sz = ImGui::CalcTextSize(ph);
        dl->AddText(
            ImVec2(std::round(fp0.x + ui_ctx_.px(30.0f)), std::round(mid_y - ph_sz.y * 0.5f)),
            ui::to_imu32(t.text_muted),
            ph);
        ImGui::PopFont();

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const char* kcap = "Ctrl K";
        const ImVec2 ksz = ImGui::CalcTextSize(kcap);
        const float kw = ksz.x + ui_ctx_.px(10.0f);
        const float kh = ui_ctx_.px(20.0f);
        const ImVec2 kp0(fp1.x - kw - ui_ctx_.px(6.0f), std::round(mid_y - kh * 0.5f));
        const ImVec2 kp1(kp0.x + kw, kp0.y + kh);
        ui::crisp_frame(dl, ui_ctx_, kp0, kp1, ui::to_imu32(t.surface3), ui::to_imu32(t.border), ui_ctx_.px(4.5f));
        dl->AddText(
            ImVec2(ui_ctx_.snap(kp0.x + (kw - ksz.x) * 0.5f), ui_ctx_.snap(kp0.y + (kh - ksz.y) * 0.5f)),
            ui::to_imu32(t.text_secondary),
            kcap);
        ImGui::PopFont();

        if (hovered) {
            ui::studio_tooltip(ui_ctx_, "Open Command Palette (Ctrl+K)");
        }
        if (clicked) {
            palette_open_ = true;
            palette_focus_input_ = true;
            palette_query_[0] = '\0';
            palette_sel_ = 0;
            external_dirty_ = true;
        }
    } else {
        if (ui::icon_button(ui_ctx_, "##TopCmdIcon", ui::IconId::Search, palette_open_, "Command Palette (Ctrl+K)", 32.0f)) {
            palette_open_ = !palette_open_;
            palette_focus_input_ = palette_open_;
            palette_query_[0] = '\0';
            palette_sel_ = 0;
            external_dirty_ = true;
        }
    }
    rx += cmd_w + gap_md;

    if (show_pacing) {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        const bool is_rt = (pacing_mode_ == ipc::SimPacingMode::RealTime1x);
        const char* pacing_lbl = is_rt ? "1\xC3\x97 RT" : "Turbo";
        const char* pacing_tip = is_rt
            ? "PL Pacing: 1\xC3\x97 Real-Time (100 MHz). Click to switch to Turbo (Max Speed)"
            : "PL Pacing: Turbo (Max Speed). Click to switch to 1\xC3\x97 Real-Time (100 MHz)";
        if (ui::pill_button(
                ui_ctx_,
                "##TopPacing",
                pacing_lbl,
                !is_rt,
                std::nullopt,
                false,
                false,
                pacing_tip,
                32.0f,
                pacing_w / ui_ctx_.dpi_scale)) {
            toggle_pl_pacing();
        }
        rx += pacing_w + gap_md;
    }

    if (show_vga) {
        ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
        if (ui::pill_button(
                ui_ctx_,
                "##TopVga",
                "VGA",
                vga_.open,
                std::nullopt,
                false,
                false,
                "Toggle Live VGA Monitor (J10)",
                32.0f,
                vga_w / ui_ctx_.dpi_scale)) {
            vga_.open = !vga_.open;
            external_dirty_ = true;
        }
        rx += vga_w + gap_md;
    }

    // Labeled Drawer Toggle Segmented Pill: Analyzer | Inspector (neutral active styling)
    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    const bool drawer_flags[2]{layout_.bottom_open, layout_.right_open};
    if (const int dclk = ui::segmented_multi_pills(ui_ctx_, "##TopDrawers", kDrawerLabels.data(), drawer_flags, 2, 32.0f, kDrawerTips.data(), true); dclk >= 0) {
        if (dclk == 0) {
            layout_.bottom_open = !layout_.bottom_open;
        } else {
            layout_.right_open = !layout_.right_open;
        }
        external_dirty_ = true;
    }
    rx += drawers_w + gap_md;

    // Far Right: Theme Toggle & Overflow •••
    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    const bool is_dark = (active_theme_ == ThemeId::ObsidianStudio);
    if (ui::icon_button(
            ui_ctx_,
            "##TopTheme",
            is_dark ? ui::IconId::Sun : ui::IconId::Moon,
            false,
            is_dark ? "Switch Theme (Precision Lab Light)" : "Switch Theme (Obsidian Studio Dark)",
            32.0f)) {
        set_theme(is_dark ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio);
    }
    rx += icon_sz + gap_sm;

    ImGui::SetCursorScreenPos(ImVec2(rx, ctrl_y));
    if (ui::icon_button(ui_ctx_, "##TopOverflow", ui::IconId::OverflowDots, ImGui::IsPopupOpen("##StudioOverflowMenu"), "More Actions", 32.0f)) {
        ImGui::OpenPopup("##StudioOverflowMenu");
    }

    // ---- Center Zone: Primary Run/Pause + Step + Reset + Sim Clock Chip ----
    const uint64_t clk_ps = opts_.demo_mode ? demo_time_ps_ : (has_snapshot_ ? snapshot_.time_ps : 0ULL);
    const std::string clk_str = format_clock_ps(clk_ps);
    ImFont* clk_font = fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono;
    ImGui::PushFont(clk_font, ui_ctx_.font_px(15));
    const ImVec2 clk_sz = ImGui::CalcTextSize(clk_str.c_str());
    ImGui::PopFont();

    const bool is_running = opts_.demo_mode ? demo_running_ : (live() && snapshot_.state == State::running);
    const bool can_run = opts_.demo_mode || live();
    const bool can_step = opts_.demo_mode || (live() && has_snapshot_ && snapshot_.mode == 0u);
    const bool can_reset = opts_.demo_mode || static_cast<bool>(client_);

    const float run_w = ui_ctx_.px(90.0f);
    const float icon_t_sz = ui_ctx_.px(34.0f);
    const float clk_pill_w = std::max(ui_ctx_.px(124.0f), clk_sz.x + ui_ctx_.px(34.0f));
    const float t_gap = ui_ctx_.px(6.0f);
    const float c_gap = ui_ctx_.px(10.0f);
    const float center_w = run_w + t_gap + icon_t_sz + t_gap + icon_t_sz + c_gap + clk_pill_w;
    const float ideal_cx = r.x + (r.w - center_w) * 0.5f;
    const float max_cx = std::max(left_end_x, right_start_x - center_w - ui_ctx_.px(14.0f));
    float cx = std::clamp(ideal_cx, left_end_x, max_cx);
    const float t_y = std::round(mid_y - ui_ctx_.px(17.0f));

    if (cx + run_w <= right_start_x - ui_ctx_.px(6.0f)) {
        ImGui::SetCursorScreenPos(ImVec2(cx, t_y));
        // Run (paused) = vivid live green; Pause (running) = warm amber. Never both green.
        if (ui::pill_button(
                ui_ctx_,
                "##TopRunPause",
                is_running ? "Pause" : "Run",
                false,
                is_running ? ui::IconId::Pause : ui::IconId::Play,
                is_running,
                !can_run,
                is_running ? "Pause Simulation (F8)" : "Run Simulation (F6)",
                34.0f,
                90.0f,
                !is_running,
                false)) {
            trigger_run_pause();
        }
        cx += run_w + t_gap;

        if (cx + icon_t_sz <= right_start_x - ui_ctx_.px(6.0f)) {
            ImGui::SetCursorScreenPos(ImVec2(cx, t_y));
            if (ui::icon_button(ui_ctx_, "##TopStep", ui::IconId::Step, false, "Step (F10)", 34.0f, !can_step)) {
                trigger_step();
            }
            cx += icon_t_sz + t_gap;
        }
        if (cx + icon_t_sz <= right_start_x - ui_ctx_.px(6.0f)) {
            ImGui::SetCursorScreenPos(ImVec2(cx, t_y));
            if (ui::icon_button(ui_ctx_, "##TopReset", ui::IconId::Reset, false, "Reset (Ctrl+R)", 34.0f, !can_reset)) {
                trigger_reset();
            }
            cx += icon_t_sz + c_gap;
        }
        if (cx + clk_pill_w <= right_start_x - ui_ctx_.px(6.0f)) {
            // Read-only sim clock: recessed display well, never styled like a button.
            const ImVec2 cp0(cx, t_y);
            const ImVec2 cp1(cx + clk_pill_w, t_y + ui_ctx_.px(34.0f));
            ui::readout_well(dl, ui_ctx_, cp0, cp1, ui_ctx_.px(7.0f));

            const float dot_r = ui_ctx_.px(3.0f); // 6 px diameter live dot
            const ImVec2 dot_c(cp0.x + ui_ctx_.px(12.0f) + dot_r, mid_y);
            const ColorRgba dot_col = is_running ? t.accent_live : (can_run ? t.accent_primary : t.text_muted);
            dl->AddCircleFilled(dot_c, dot_r * 1.7f, ui::to_imu32(dot_col, 0.24f), 14);
            dl->AddCircleFilled(dot_c, dot_r, ui::to_imu32(dot_col), 14);

            ImGui::PushFont(clk_font, ui_ctx_.font_px(15));
            dl->AddText(
                ImVec2(ui_ctx_.snap(cp1.x - clk_sz.x - ui_ctx_.px(11.0f)), ui_ctx_.snap(mid_y - clk_sz.y * 0.5f)),
                ui::to_imu32(t.text_primary),
                clk_str.c_str());
            ImGui::PopFont();
        }
    }

    // ---- Overflow Popup Menu (•••) ----
    ImGui::SetNextWindowPos(ImVec2(r.x + r.w - ui_ctx_.px(252.0f), r.y + r.h + ui_ctx_.px(6.0f)), ImGuiCond_Appearing);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(10.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_PopupRounding, ui_ctx_.px(10.0f));
    ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface2, 0.99f));
    ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
    if (ImGui::BeginPopup("##StudioOverflowMenu")) {
        ui::section_label(ui_ctx_, "LIGHTING RIG", false);
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        for (int i = 0; i < 3; ++i) {
            const auto rig = static_cast<LightingRig>(i);
            const bool selected = (active_rig_ == rig);
            if (ImGui::MenuItem(lighting_rig_name(rig).data(), nullptr, selected)) {
                set_lighting_rig(rig);
            }
        }

        ui::section_label(ui_ctx_, "VIEW & RENDERER", true);
        bool ortho = scene_.camera().ortho_mode;
        if (ImGui::MenuItem("Orthographic Projection", "O", &ortho)) {
            scene_.camera().ortho_mode = ortho;
            external_dirty_ = true;
        }
        if (ImGui::MenuItem("Telemetry Overlay", "F3", &show_telemetry_)) {
        }
        if (ImGui::BeginMenu("Quality Tier")) {
            if (ImGui::MenuItem("Auto Detect", nullptr, tier_choice_ == 0)) {
                tier_choice_ = 0;
                renderer_.set_tier_override(std::nullopt);
                external_dirty_ = true;
            }
            if (ImGui::MenuItem("GPU (4x MSAA)", nullptr, tier_choice_ == 1)) {
                tier_choice_ = 1;
                renderer_.set_tier_override(QualityTier::Gpu);
                external_dirty_ = true;
            }
            if (ImGui::MenuItem("Software (FXAA)", nullptr, tier_choice_ == 2)) {
                tier_choice_ = 2;
                renderer_.set_tier_override(QualityTier::Software);
                external_dirty_ = true;
            }
            ImGui::EndMenu();
        }

        ui::section_label(ui_ctx_, "TOOLS", true);
        if (ImGui::MenuItem("Command Palette", "Ctrl+K")) {
            palette_open_ = true;
            palette_focus_input_ = true;
            palette_query_[0] = '\0';
            palette_sel_ = 0;
        }
        if (ImGui::MenuItem("Export Viewport Screenshot")) {
            export_viewport_screenshot();
        }
        ImGui::PopFont();

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Orbit: Drag  \xC2\xB7  Pan: Shift+Drag");
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Switches: 1-8  \xC2\xB7  Buttons: Q-T");
        ImGui::PopFont();
        ImGui::EndPopup();
    }
    ImGui::PopStyleColor(2);
    ImGui::PopStyleVar(2);

    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::draw_viewport(const Rect& r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io, float dt_s) {
    (void)frame;
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin(
        "##Viewport3D", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus |
        ImGuiWindowFlags_NoFocusOnAppearing);

    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 origin = ImGui::GetCursorScreenPos();

    if (renderer_.color_texture_id() != 0u && avail.x > 1.0f && avail.y > 1.0f) {
        ImGui::Image(
            static_cast<ImTextureID>(static_cast<uintptr_t>(renderer_.color_texture_id())),
            avail, ImVec2(0.0f, 1.0f), ImVec2(1.0f, 0.0f));
    }

    ImGui::SetCursorScreenPos(origin);
    ImGui::InvisibleButton(
        "##ViewportInteract", ImVec2(std::max(1.0f, avail.x), std::max(1.0f, avail.y)),
        ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);

    const bool hovered = ImGui::IsItemHovered();
    const bool active = ImGui::IsItemActive();

    std::optional<PickHit> current_hover;
    if (hovered && !ImGui::IsMouseDown(ImGuiMouseButton_Right) && !ImGui::IsMouseDown(ImGuiMouseButton_Middle)) {
        current_hover = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r);
    } else if (!hovered && opts_.hover_part_id.has_value()) {
        if (const PartSpec* forced = find_part_by_id(*opts_.hover_part_id)) {
            current_hover = PickHit{PickHit::Kind::Part, forced->id, 0.0f, forced->center_mm};
        }
    }
    scene_.set_hovered(current_hover);
    if (hovered && is_actionable_hover(current_hover)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
        pressed_hit_ = current_hover;
        left_dragging_ = false;
        pressed_interactive_part_ = false;
        if (current_hover && current_hover->kind == PickHit::Kind::PmodCard) {
            if (current_hover->card_part_id == kPmodCardPartIdAcl) {
                dragging_acl_card_ = true;
                pressed_interactive_part_ = true;
                scene_.set_selected(current_hover);
            } else if (current_hover->card_part_id == kPmodCardPartIdOled ||
                       current_hover->card_part_id == kPmodCardPartIdSsd) {
                pressed_interactive_part_ = true;
                scene_.set_selected(current_hover);
            }
        } else if (current_hover && current_hover->kind == PickHit::Kind::Part) {
            if (const PartSpec* part = find_part_by_id(current_hover->id)) {
                if (part->kind == PartKind::TactButton && part->bit_index >= 0) {
                    pressed_interactive_part_ = true;
                    held_3d_button_ = static_cast<unsigned>(part->bit_index);
                    press_button(*held_3d_button_, true, false);
                } else if (part->kind == PartKind::SlideSwitch && part->interactive) {
                    pressed_interactive_part_ = true;
                }
            }
        }
    }

    if (dragging_acl_card_ && ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeAll);
        const ImVec2 d = io.MouseDelta;
        if (std::abs(d.x) > 1e-4f || std::abs(d.y) > 1e-4f) {
            left_dragging_ = true;
            apply_acl_drag_delta(d.x, d.y, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg);
            mark_pmod_cards_edited(bench::d3d::PmodCardCmdScope::acl_oled);
            sync_demo_acl_from_state();
            external_dirty_ = true;
            if (!opts_.demo_mode) {
                const uint64_t now_ns = monotonic_ns();
                if ((now_ns - last_acl_drag_send_ns_) >= 50'000'000ULL) {
                    send_pmod_cards_command();
                    last_acl_drag_send_ns_ = now_ns;
                }
            }
        }
    } else if (active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 3.0f) && !pressed_interactive_part_) {
        left_dragging_ = true;
        const ImVec2 d = io.MouseDelta;
        if (io.KeyShift) {
            const float pan_s = scene_.camera().distance_mm * 0.0014f;
            scene_.camera().pan(-d.x * pan_s, -d.y * pan_s);
            external_dirty_ = true;
        } else {
            scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
        }
    }

    if (dragging_acl_card_ && !ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        dragging_acl_card_ = false;
        send_pmod_cards_command();
        last_acl_drag_send_ns_ = monotonic_ns();
    }

    if (ImGui::IsMouseReleased(ImGuiMouseButton_Left)) {
        if (dragging_acl_card_) {
            dragging_acl_card_ = false;
            send_pmod_cards_command();
            last_acl_drag_send_ns_ = monotonic_ns();
        }
        if (held_3d_button_.has_value()) {
            press_button(*held_3d_button_, false, false);
            held_3d_button_.reset();
        }
        if (!left_dragging_ && pressed_hit_.has_value() && is_card_hit_valid(*pressed_hit_)) {
            scene_.set_selected(pressed_hit_);
            if (pressed_hit_->kind == PickHit::Kind::PmodPin) {
                toggle_probe_net(pressed_hit_->id);
            } else if (pressed_hit_->kind == PickHit::Kind::Part) {
                if (const PartSpec* part = find_part_by_id(pressed_hit_->id)) {
                    if (part->kind == PartKind::SlideSwitch && part->interactive && part->bit_index >= 0) {
                        toggle_switch(static_cast<unsigned>(part->bit_index));
                    } else if (part->kind == PartKind::OledModule) {
                        active_right_tab_ = 1;
                        layout_.right_open = true;
                        external_dirty_ = true;
                    } else if (part->kind == PartKind::VgaPort) {
                        vga_.open = true;
                        external_dirty_ = true;
                    }
                }
            }
        }
        pressed_hit_.reset();
        left_dragging_ = false;
        pressed_interactive_part_ = false;
    }

    if (hovered && ImGui::IsMouseClicked(ImGuiMouseButton_Right)) {
        rmb_press_pos_ = io.MousePos;
        rmb_press_hit_ = scene_.pick(io.MousePos.x, io.MousePos.y, r, safe_r);
        rmb_tracking_ = true;
        rmb_dragged_ = false;
    }

    if (rmb_tracking_ && ImGui::IsMouseDown(ImGuiMouseButton_Right)) {
        const float dx = io.MousePos.x - rmb_press_pos_.x;
        const float dy = io.MousePos.y - rmb_press_pos_.y;
        if (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) || (dx * dx + dy * dy) >= 9.0f) {
            rmb_dragged_ = true;
        }
    }

    if ((hovered || active) &&
        (ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f) ||
         ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f))) {
        if (rmb_tracking_ && ImGui::IsMouseDragging(ImGuiMouseButton_Right, 3.0f)) {
            rmb_dragged_ = true;
        }
        const ImVec2 d = io.MouseDelta;
        if (io.KeyShift || ImGui::IsMouseDragging(ImGuiMouseButton_Middle, 1.0f)) {
            const float pan_s = scene_.camera().distance_mm * 0.0014f;
            scene_.camera().pan(-d.x * pan_s, -d.y * pan_s);
            external_dirty_ = true;
        } else {
            scene_.camera().orbit(-d.x * 0.34f, d.y * 0.34f, std::max(dt_s, 1e-3f));
        }
    }

    if (rmb_tracking_ && ImGui::IsMouseReleased(ImGuiMouseButton_Right)) {
        const float dx = io.MousePos.x - rmb_press_pos_.x;
        const float dy = io.MousePos.y - rmb_press_pos_.y;
        if (!rmb_dragged_ &&
            (dx * dx + dy * dy) < 25.0f &&
            rmb_press_hit_.has_value() &&
            rmb_press_hit_->kind == PickHit::Kind::PmodPin) {
            context_menu_pin_net_ = rmb_press_hit_->id;
            scene_.set_selected(rmb_press_hit_);
            ImGui::OpenPopup("##PinContextMenu");
            external_dirty_ = true;
        }
        rmb_tracking_ = false;
        rmb_dragged_ = false;
        rmb_press_hit_.reset();
    }

    if (hovered && std::abs(io.MouseWheel) > 1e-4f) {
        scene_.camera().zoom(io.MouseWheel);
    }

    // Themed per-pin right-click context menu (Probe / Trigger / Fault Injection)
    {
        const ThemeTokens& t = *ui_ctx_.theme;
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(8.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(10.0f), ui_ctx_.px(8.0f)));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ui::to_imvec4(t.surface1, 0.98f));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
        if (ImGui::BeginPopup("##PinContextMenu")) {
            if (context_menu_pin_net_.has_value()) {
                const uint32_t net_id = *context_menu_pin_net_;
                const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
                const bool pmod_valid = has_valid_pmod_visual();
                const ipc::PmodPinVisual pv = pmod_valid ? current_pmod_pin_visual(net_id) : ipc::PmodPinVisual{};
                const uint8_t active_fault = pmod_valid
                    ? pv.fault
                    : (live() && ((analyzer_status_.active_fault_mask & (1ULL << net_id)) != 0ULL)
                        ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[net_id]))
                        : static_cast<uint8_t>(ipc::PmodPinFault::kNone));
                const bool probed = is_pmod_net_probed(net_id);
                const bool can_fault = opts_.demo_mode || live();

                if (meta != nullptr) {
                    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
                    ImGui::TextColored(
                        ui::to_imvec4(t.text_primary),
                        "%s \xC2\xB7 Pin %u \xC2\xB7 Net %u (%s)",
                        meta->name,
                        static_cast<unsigned>(meta->pin_number),
                        net_id,
                        meta->ball);
                    ImGui::PopFont();
                    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                    if (!pmod_valid) {
                        if (active_fault != ipc::PmodPinFault::kNone) {
                            ImGui::TextColored(
                                ui::to_imvec4(t.accent_danger),
                                "%s \xC2\xB7 FAULT: %s",
                                pmod_unavailable_label(),
                                pmod_fault_label(active_fault));
                        } else {
                            ImGui::TextColored(
                                ui::to_imvec4(t.text_secondary),
                                "%s \xC2\xB7 %s",
                                pmod_unavailable_label(),
                                meta->role);
                        }
                    } else if (active_fault != ipc::PmodPinFault::kNone) {
                        ImGui::TextColored(
                            ui::to_imvec4(t.accent_danger),
                            "%s \xC2\xB7 %s \xC2\xB7 FAULT: %s",
                            pmod_level_label(pv.level),
                            pmod_dir_label(pv.direction),
                            pmod_fault_label(active_fault));
                    } else {
                        ImGui::TextColored(
                            ui::to_imvec4(t.text_secondary),
                            "%s \xC2\xB7 %s \xC2\xB7 %s",
                            pmod_level_label(pv.level),
                            pmod_dir_label(pv.direction),
                            meta->role);
                    }
                    ImGui::PopFont();
                }
                ImGui::Separator();

                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
                if (ImGui::MenuItem(probed ? "Remove Probe" : "Probe in Analyzer")) {
                    toggle_probe_net(net_id);
                }
                if (ImGui::MenuItem("Set as Analyzer Trigger")) {
                    selected_net_ = static_cast<int>(net_id);
                    layout_.bottom_open = true;
                    show_toast(std::string("Analyzer trigger set to ") + (meta ? meta->name : ("Net " + std::to_string(net_id))));
                    external_dirty_ = true;
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Inject Stuck-0", nullptr, active_fault == ipc::PmodPinFault::kStuck0, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::stuck_0);
                }
                if (ImGui::MenuItem("Inject Stuck-1", nullptr, active_fault == ipc::PmodPinFault::kStuck1, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::stuck_1);
                }
                if (ImGui::MenuItem("Inject Open (Float Z)", nullptr, active_fault == ipc::PmodPinFault::kOpen, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::open_z);
                }
                if (ImGui::MenuItem("Inject Stuck-X", nullptr, active_fault == ipc::PmodPinFault::kStuckX, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::force_x);
                }
                if (ImGui::MenuItem("Inject Invert", nullptr, active_fault == ipc::PmodPinFault::kInvert, can_fault)) {
                    inject_pin_fault(net_id, FaultKind::invert);
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Clear Fault", nullptr, false, can_fault && active_fault != ipc::PmodPinFault::kNone)) {
                    clear_pin_fault(net_id);
                }
                ImGui::PopFont();
            }
            ImGui::EndPopup();
        }
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(2);
    }

    ImGui::End();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::show_toast(std::string message, bool is_error, float duration_s) {
    toast_msg_ = std::move(message);
    toast_is_error_ = is_error;
    toast_remaining_s_ = is_error ? std::max(duration_s, 4.5f) : duration_s;
    external_dirty_ = true;
}

void Bench3dApp::export_viewport_screenshot() {
    uint32_t w = 0u;
    uint32_t h = 0u;
    std::vector<uint8_t> rgba;
    if (!renderer_.read_rgba_pixels(w, h, rgba) || w == 0u || h == 0u) {
        show_toast("Screenshot export failed (viewport unavailable)", true);
        return;
    }
    const auto dir = ensure_private_screenshot_dir();
    if (!dir.has_value()) {
        show_toast("Screenshot export failed (private cache directory unavailable)", true);
        return;
    }
    const std::time_t now_t = std::time(nullptr);
    std::tm local_tm{};
    localtime_r(&now_t, &local_tm);
    char stamp[32];
    std::strftime(stamp, sizeof(stamp), "%Y%m%d-%H%M%S", &local_tm);

    const std::string base_name = std::string("zedboard_") + stamp;
    std::filesystem::path saved_path;
    std::string err;
    // read_rgba_pixels already converts OpenGL bottom-up rows to top-down scanlines.
    if (write_png_rgba_unique(*dir, base_name, w, h, rgba.data(), saved_path, err, false, 100)) {
        show_toast("Saved " + saved_path.filename().string());
    } else {
        show_toast("Failed to save screenshot PNG: " + err, true);
    }
}

std::optional<Bench3dApp::CalloutDetails> Bench3dApp::describe_hover_callout(const PickHit& hit) const {
    if (hit.kind == PickHit::Kind::PmodCard) {
        const char* pname = pmod_port_name(hit.card_port);
        CalloutDetails d{};
        if (hit.card_part_id == kPmodCardPartIdOled) {
            const bool on = opts_.demo_mode
                ? (pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on)
                : (has_live_pmod_oled_ && live_pmod_oled_.display_on != 0u);
            const unsigned contrast = opts_.demo_mode
                ? static_cast<unsigned>(pmod_oled_demo_.contrast)
                : (has_live_pmod_oled_ ? static_cast<unsigned>(live_pmod_oled_.contrast) : 0u);
            d.badge = std::string("Pmod OLED \xC2\xB7 Port ") + pname;
            d.title = "128x32 SSD1306 Snap-On Display";
            d.status_line = std::string(on ? "ON" : "OFF") + " \xC2\xB7 Contrast " + std::to_string(contrast);
            d.hint = "Click to select Pmod OLED";
            if (const auto tf = pmod_oled_card_transform(hit.card_port)) {
                d.world_anchor = tf->obb.center + Vec3{0.0f, 3.0f, 0.0f};
            } else {
                d.world_anchor = hit.hit_mm;
            }
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdAcl) {
            char tbuf[64];
            std::snprintf(
                tbuf, sizeof(tbuf),
                "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0",
                static_cast<double>(pmod_cards_.acl_pitch_deg),
                static_cast<double>(pmod_cards_.acl_roll_deg));
            d.badge = std::string("Pmod ACL (ADXL345) \xC2\xB7 Port ") + pname;
            d.title = tbuf;
            if (opts_.demo_mode) {
                const bench::Vec3 g = pmod_acl_demo_.gravity_vector();
                char sbuf[72];
                std::snprintf(
                    sbuf, sizeof(sbuf),
                    "X %+.2fg  Y %+.2fg  Z %+.2fg",
                    static_cast<double>(g.x),
                    static_cast<double>(g.y),
                    static_cast<double>(g.z));
                d.status_line = sbuf;
            } else if (has_matching_live_pmod_acl(hit.card_port)) {
                const float gx = static_cast<float>(live_pmod_acl_.raw_x) / 256.0f;
                const float gy = static_cast<float>(live_pmod_acl_.raw_y) / 256.0f;
                const float gz = static_cast<float>(live_pmod_acl_.raw_z) / 256.0f;
                char sbuf[72];
                std::snprintf(
                    sbuf, sizeof(sbuf),
                    "X %+.2fg  Y %+.2fg  Z %+.2fg",
                    static_cast<double>(gx),
                    static_cast<double>(gy),
                    static_cast<double>(gz));
                d.status_line = sbuf;
            } else {
                d.status_line = "Waiting for worker";
            }
            d.hint = "Drag LMB to tilt";
            if (const auto tf = pmod_acl_card_transform(hit.card_port, pmod_cards_.acl_pitch_deg, pmod_cards_.acl_roll_deg)) {
                d.world_anchor = tf->obb.center + Vec3{0.0f, 3.0f, 0.0f};
            } else {
                d.world_anchor = hit.hit_mm;
            }
            return d;
        }
        if (hit.card_part_id == kPmodCardPartIdSsd) {
            const bool dual = (pmod_cards_.ssd_dual_port >= 0);
            const std::string port_lbl = dual
                ? (std::string(pname) + "+" + pmod_port_name(pmod_cards_.ssd_dual_port))
                : std::string(pname);
            const bool live_ssd = !opts_.demo_mode && live() && has_live_pmod_ssd_ &&
                                  live_pmod_ssd_.port == static_cast<uint8_t>(hit.card_port);
            const uint8_t m0 = opts_.demo_mode
                ? ssd_hex_seg_mask(demo_ssd_value_ & 0x0Fu)
                : (live_ssd ? live_pmod_ssd_.digit_seg_mask[0] : 0u);
            const uint8_t m1 = opts_.demo_mode
                ? ssd_hex_seg_mask((demo_ssd_value_ >> 4u) & 0x0Fu)
                : (live_ssd ? live_pmod_ssd_.digit_seg_mask[1] : 0u);
            const bool mux_active = live_ssd && ((live_pmod_ssd_.flags & ipc::kPmodSsdVisualMuxActive) != 0u);
            char tbuf[48];
            std::snprintf(tbuf, sizeof(tbuf), "Dual 7-Segment [%c%c]",
                          ssd_decode_seg_char(m1), ssd_decode_seg_char(m0));
            d.badge = "Pmod SSD \xC2\xB7 Port " + port_lbl;
            d.title = tbuf;
            if (opts_.demo_mode) {
                char sbuf[48];
                std::snprintf(sbuf, sizeof(sbuf), "Demo 0x%02X \xC2\xB7 7-Seg POV", static_cast<unsigned>(demo_ssd_value_));
                d.status_line = sbuf;
            } else if (live_ssd) {
                char sbuf[48];
                std::snprintf(sbuf, sizeof(sbuf), "%s \xC2\xB7 D1:0x%02X D0:0x%02X",
                              mux_active ? "POV Mux" : "Static",
                              static_cast<unsigned>(m1),
                              static_cast<unsigned>(m0));
                d.status_line = sbuf;
            } else {
                d.status_line = "Waiting for worker";
            }
            d.hint = "Click to select Pmod SSD";
            if (const auto tf = pmod_ssd_card_transform(hit.card_port)) {
                d.world_anchor = tf->obb.center + Vec3{0.0f, 3.0f, 0.0f};
            } else {
                d.world_anchor = hit.hit_mm;
            }
            return d;
        }
        return std::nullopt;
    }
    if (hit.kind == PickHit::Kind::PmodPin) {
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (pin.net_id == hit.id) {
                const PmodPinMeta* meta = find_pmod_pin_meta(pin.net_id);
                const bool pmod_valid = has_valid_pmod_visual();
                const ipc::PmodPinVisual pv = pmod_valid ? current_pmod_pin_visual(pin.net_id) : ipc::PmodPinVisual{};
                const uint8_t active_fault = pmod_valid
                    ? pv.fault
                    : (live() && ((analyzer_status_.active_fault_mask & (1ULL << pin.net_id)) != 0ULL)
                        ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[pin.net_id]))
                        : static_cast<uint8_t>(ipc::PmodPinFault::kNone));
                CalloutDetails d{};
                if (meta != nullptr) {
                    d.badge = std::string(meta->name) + " \xC2\xB7 Pin " +
                              std::to_string(static_cast<unsigned>(meta->pin_number)) +
                              " (" + meta->ball + ")";
                    d.title = "Net " + std::to_string(pin.net_id) + " \xC2\xB7 " + meta->role;
                } else {
                    d.badge = std::string(pin.port_name) + " \xC2\xB7 Pin " +
                              std::to_string(static_cast<unsigned>(pin.pin_number));
                    d.title = "Pmod Signal \xC2\xB7 Net " + std::to_string(pin.net_id);
                }
                if (pmod_valid) {
                    d.status_line = std::string(pmod_level_label(pv.level)) + " \xC2\xB7 " + pmod_dir_label(pv.direction);
                    d.logic_level = pv.level;
                    d.has_logic_level = true;
                } else {
                    d.status_line = pmod_unavailable_label();
                    d.has_logic_level = false;
                }
                if (active_fault != ipc::PmodPinFault::kNone) {
                    d.fault_badge = std::string("FAULT: ") + pmod_fault_label(active_fault);
                }
                d.probed_badge = is_pmod_net_probed(pin.net_id);
                d.hint = "Click: Probe \xC2\xB7 Right-click: Fault";
                d.world_anchor = {pin.pin_tip_mm.x, pin.pin_tip_mm.y + 0.6f, pin.pin_tip_mm.z};
                return d;
            }
        }
        return std::nullopt;
    }
    const PartSpec* part = find_part_by_id(hit.id);
    if (part == nullptr || part->id == 0u) {
        return std::nullopt;
    }
    CalloutDetails d{};
    d.badge = std::string(part->name);
    d.world_anchor = {
        part->center_mm.x,
        part->center_mm.y + part->size_mm.y * 0.5f + 0.6f,
        part->center_mm.z,
    };

    auto append_pin = [&](std::string& dst) {
        if (!part->pin_label.empty()) {
            dst += " \xC2\xB7 ";
            dst.append(part->pin_label);
        }
    };

    switch (part->kind) {
    case PartKind::SlideSwitch:
        if (part->interactive && part->bit_index >= 0) {
            d.title = "Slide Switch";
            append_pin(d.title);
            d.title += " \xC2\xB7 ";
            d.title += (format_net_bit(16u, static_cast<uint32_t>(part->bit_index)) == "1") ? "ON" : "OFF";
            d.hint = "Click to toggle";
        } else {
            d.title = "Power Switch";
            append_pin(d.title);
            d.hint = "Click to inspect";
        }
        break;
    case PartKind::TactButton:
        d.title = "Pushbutton";
        append_pin(d.title);
        d.hint = "Hold to press";
        break;
    case PartKind::OledModule:
        d.title = "128x32 OLED \xC2\xB7 SPI Display";
        d.hint = "Click to open Pmod OLED";
        break;
    case PartKind::VgaPort:
        d.title = "DE-15 VGA \xC2\xB7 12-bit 4:4:4";
        if (opts_.demo_mode) {
            d.status_line = "DEMO \xC2\xB7 640x480";
        } else if (client_ && client_->vga_attached() &&
                   vga_.source == static_cast<uint32_t>(ipc::VgaSource::Live)) {
            if (vga_.has_frame && vga_.info.width > 0u && vga_.info.height > 0u) {
                d.status_line = std::to_string(vga_.info.width) + "x" + std::to_string(vga_.info.height);
            } else {
                d.status_line = "LIVE";
            }
        } else {
            d.status_line = "NO SIGNAL";
        }
        d.hint = "Click to open VGA Monitor";
        break;
    case PartKind::LedSmd:
        d.title = "SMD LED";
        append_pin(d.title);
        if (part->signal_net_id >= 0 && part->bit_index >= 0) {
            d.title += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
        }
        d.hint = "Click to inspect";
        break;
    case PartKind::Heatsink:
        d.title = "Zynq-7000 XC7Z020";
        append_pin(d.title);
        d.hint = "Click to inspect SoC";
        break;
    case PartKind::PmodHeader2x6:
        d.badge = std::string(part->silkscreen.empty() ? part->name : part->silkscreen);
        d.title = "2x6 Pmod Header";
        append_pin(d.title);
        d.hint = "Hover individual pins";
        break;
    case PartKind::Rj45Jack:
        d.title = "Gigabit Ethernet RJ-45";
        append_pin(d.title);
        d.hint = "Click to inspect";
        break;
    case PartKind::FmcConnector:
        d.title = "FMC-LPC Expansion";
        append_pin(d.title);
        d.hint = "Click to inspect";
        break;
    default:
        d.title = std::string(part->silkscreen.empty() ? part->name : part->silkscreen);
        append_pin(d.title);
        d.hint = "Click to inspect";
        break;
    }
    return d;
}

void Bench3dApp::draw_hover_leader_callout(
    const Rect& vp_r,
    const Rect& safe_r,
    const SceneFrame& frame,
    float cam_pill_y) {
    if (!frame.hovered.has_value()) {
        return;
    }
    const auto details = describe_hover_callout(*frame.hovered);
    if (!details.has_value()) {
        return;
    }

    const Vec4 clip = frame.view_proj.transform_vec4({
        details->world_anchor.x,
        details->world_anchor.y,
        details->world_anchor.z,
        1.0f,
    });
    if (clip.w <= 1e-4f) {
        return;
    }
    const float ndc_x = clip.x / clip.w;
    const float ndc_y = clip.y / clip.w;
    if (ndc_x < -1.05f || ndc_x > 1.05f || ndc_y < -1.05f || ndc_y > 1.05f) {
        return;
    }

    const float ax = vp_r.x + (ndc_x * 0.5f + 0.5f) * vp_r.w;
    const float ay = vp_r.y + (0.5f - ndc_y * 0.5f) * vp_r.h;
    if (ax < safe_r.x + ui_ctx_.px(8.0f) || ax > safe_r.x + safe_r.w - ui_ctx_.px(8.0f) ||
        ay < safe_r.y + ui_ctx_.px(8.0f) || ay > safe_r.y + safe_r.h - ui_ctx_.px(8.0f)) {
        return;
    }

    const ThemeTokens& t = *ui_ctx_.theme;
    const ColorRgba amber = t.accent_primary;

    ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
    const ImVec2 badge_sz = ImGui::CalcTextSize(details->badge.c_str());
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    const ImVec2 title_sz = ImGui::CalcTextSize(details->title.c_str());
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    const ImVec2 hint_sz = ImGui::CalcTextSize(details->hint.c_str());
    ImGui::PopFont();

    const bool has_mid_row = !details->status_line.empty() || !details->fault_badge.empty() || details->probed_badge;
    ImVec2 status_sz(0.0f, 0.0f);
    ImVec2 fault_sz(0.0f, 0.0f);
    ImVec2 probed_sz(0.0f, 0.0f);
    if (has_mid_row) {
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
        if (!details->status_line.empty()) {
            status_sz = ImGui::CalcTextSize(details->status_line.c_str());
        }
        if (!details->fault_badge.empty()) {
            fault_sz = ImGui::CalcTextSize(details->fault_badge.c_str());
        }
        if (details->probed_badge) {
            probed_sz = ImGui::CalcTextSize("PROBED");
        }
        ImGui::PopFont();
    }

    const float pad_x = ui_ctx_.px(11.0f);
    const float pad_y = ui_ctx_.px(8.0f);
    const float chip_px = ui_ctx_.px(7.0f);
    const float chip_h = badge_sz.y + ui_ctx_.px(4.0f);
    const float chip_w = badge_sz.x + chip_px * 2.0f;
    const float top_gap = ui_ctx_.px(8.0f);
    const float top_row_w = chip_w + top_gap + title_sz.x;
    const float top_row_h = std::max(chip_h, title_sz.y);
    const float row_gap = ui_ctx_.px(4.0f);

    const float tag_px = ui_ctx_.px(6.0f);
    const float tag_gap = ui_ctx_.px(6.0f);
    float mid_row_w = 0.0f;
    float mid_row_h = 0.0f;
    if (has_mid_row) {
        if (!details->status_line.empty()) {
            mid_row_w += status_sz.x;
            mid_row_h = std::max(mid_row_h, status_sz.y + ui_ctx_.px(4.0f));
        }
        if (details->probed_badge) {
            if (mid_row_w > 0.0f) mid_row_w += tag_gap;
            mid_row_w += probed_sz.x + tag_px * 2.0f;
            mid_row_h = std::max(mid_row_h, probed_sz.y + ui_ctx_.px(4.0f));
        }
        if (!details->fault_badge.empty()) {
            if (mid_row_w > 0.0f) mid_row_w += tag_gap;
            mid_row_w += fault_sz.x + tag_px * 2.0f;
            mid_row_h = std::max(mid_row_h, fault_sz.y + ui_ctx_.px(4.0f));
        }
    }

    const float card_w = std::max({top_row_w, mid_row_w, hint_sz.x}) + pad_x * 2.0f;
    const float card_h = top_row_h + (has_mid_row ? (row_gap + mid_row_h) : 0.0f) + row_gap + hint_sz.y + pad_y * 2.0f;

    const float elbow_dx = ui_ctx_.px(26.0f);
    const float elbow_dy = ui_ctx_.px(26.0f);
    const float shelf_dx = ui_ctx_.px(18.0f);

    const bool place_right = (ax + elbow_dx + shelf_dx + card_w <= safe_r.x + safe_r.w - ui_ctx_.px(14.0f));
    const float dir_x = place_right ? 1.0f : -1.0f;
    const bool place_above = (ay - elbow_dy - card_h * 0.5f >= safe_r.y + ui_ctx_.px(12.0f));
    const float dir_y = place_above ? -1.0f : 1.0f;

    const ImVec2 anchor_pt(ax, ay);
    const ImVec2 elbow_pt(ax + dir_x * elbow_dx, ay + dir_y * elbow_dy);
    const ImVec2 shelf_pt(elbow_pt.x + dir_x * shelf_dx, elbow_pt.y);

    float card_x = place_right ? shelf_pt.x : (shelf_pt.x - card_w);
    float card_y = shelf_pt.y - card_h * 0.5f;
    card_x = std::clamp(card_x, safe_r.x + ui_ctx_.px(10.0f), std::max(safe_r.x + ui_ctx_.px(10.0f), safe_r.x + safe_r.w - card_w - ui_ctx_.px(10.0f)));
    const float max_card_y = std::max(safe_r.y + ui_ctx_.px(10.0f), cam_pill_y - card_h - ui_ctx_.px(10.0f));
    card_y = std::clamp(card_y, safe_r.y + ui_ctx_.px(10.0f), max_card_y);

    const ImVec2 cp0(std::round(card_x), std::round(card_y));
    const ImVec2 cp1(std::round(card_x + card_w), std::round(card_y + card_h));
    const ImVec2 attach_pt(place_right ? cp0.x : cp1.x, std::clamp(shelf_pt.y, cp0.y + ui_ctx_.px(8.0f), cp1.y - ui_ctx_.px(8.0f)));

    ImDrawList* fg = ImGui::GetForegroundDrawList();

    const ImU32 line_shadow = IM_COL32(0, 0, 0, t.is_dark ? 130 : 55);
    const ImU32 line_col = ui::to_imu32(amber, 0.94f);
    const ImVec2 pts[3]{anchor_pt, elbow_pt, attach_pt};
    fg->AddPolyline(pts, 3, line_shadow, ImDrawFlags_None, ui_ctx_.px(3.0f));
    fg->AddPolyline(pts, 3, line_col, ImDrawFlags_None, ui_ctx_.px(1.5f));

    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(7.0f), ui::to_imu32(amber, 0.24f), 20);
    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(3.8f), ui::to_imu32(amber, 0.98f), 16);
    fg->AddCircleFilled(anchor_pt, ui_ctx_.px(1.6f), IM_COL32(255, 255, 255, 235), 12);

    const float rounding = ui_ctx_.px(9.0f);
    ui::draw_soft_shadow(fg, cp0, cp1, rounding, t.shadow_color, ui_ctx_.px(12.0f), ui_ctx_.px(3.0f));
    ui::crisp_frame(fg, ui_ctx_, cp0, cp1, ui::to_imu32(t.hud_glass.with_alpha(t.is_dark ? 0.95f : 0.97f)), ui::to_imu32(t.border), rounding);

    const ImVec2 chip_p0(cp0.x + pad_x, std::round(cp0.y + pad_y + (top_row_h - chip_h) * 0.5f));
    const ImVec2 chip_p1(chip_p0.x + chip_w, chip_p0.y + chip_h);
    fg->AddRectFilled(chip_p0, chip_p1, ui::to_imu32(amber), ui_ctx_.px(4.5f));

    ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
    fg->AddText(
        ImVec2(std::round(chip_p0.x + chip_px), std::round(chip_p0.y + (chip_h - badge_sz.y) * 0.5f)),
        ui::to_imu32(t.text_on_accent),
        details->badge.c_str());
    ImGui::PopFont();

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
    fg->AddText(
        ImVec2(std::round(chip_p1.x + top_gap), std::round(cp0.y + pad_y + (top_row_h - title_sz.y) * 0.5f)),
        ui::to_imu32(t.text_primary),
        details->title.c_str());
    ImGui::PopFont();

    float row_y = cp0.y + pad_y + top_row_h + row_gap;
    if (has_mid_row) {
        float mx = cp0.x + pad_x;
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
        if (!details->status_line.empty()) {
            ColorRgba st_col = t.text_primary;
            if (details->has_logic_level) {
                switch (details->logic_level) {
                case ipc::PmodPinLevel::kHigh: st_col = ColorRgba::from_hex_string("#22D47E"); break;
                case ipc::PmodPinLevel::kLow:  st_col = t.text_secondary; break;
                case ipc::PmodPinLevel::kX:    st_col = ColorRgba::from_hex_string("#F5A524"); break;
                case ipc::PmodPinLevel::kZ:    st_col = ColorRgba::from_hex_string("#8B949E"); break;
                default: break;
                }
            }
            fg->AddText(
                ImVec2(std::round(mx), std::round(row_y + (mid_row_h - status_sz.y) * 0.5f)),
                ui::to_imu32(st_col),
                details->status_line.c_str());
            mx += status_sz.x + tag_gap;
        }
        if (details->probed_badge) {
            const float pw = probed_sz.x + tag_px * 2.0f;
            const float ph = probed_sz.y + ui_ctx_.px(3.0f);
            const ImVec2 pp0(std::round(mx), std::round(row_y + (mid_row_h - ph) * 0.5f));
            const ImVec2 pp1(pp0.x + pw, pp0.y + ph);
            const ColorRgba cyan = t.accent_signal;
            ui::crisp_frame(
                fg, ui_ctx_, pp0, pp1, ui::to_imu32(cyan.with_alpha(t.is_dark ? 0.22f : 0.16f)),
                ui::to_imu32(cyan.with_alpha(0.80f)), ui_ctx_.px(4.0f));
            fg->AddText(
                ImVec2(ui_ctx_.snap(pp0.x + tag_px), ui_ctx_.snap(pp0.y + (ph - probed_sz.y) * 0.5f)),
                ui::to_imu32(cyan),
                "PROBED");
            mx += pw + tag_gap;
        }
        if (!details->fault_badge.empty()) {
            const float fw = fault_sz.x + tag_px * 2.0f;
            const float fh = fault_sz.y + ui_ctx_.px(3.0f);
            const ImVec2 fp0(std::round(mx), std::round(row_y + (mid_row_h - fh) * 0.5f));
            const ImVec2 fp1(fp0.x + fw, fp0.y + fh);
            const ColorRgba crimson = ColorRgba::from_hex_string("#EF4444");
            ui::crisp_frame(
                fg, ui_ctx_, fp0, fp1, ui::to_imu32(crimson.with_alpha(t.is_dark ? 0.26f : 0.18f)),
                ui::to_imu32(crimson.with_alpha(0.88f)), ui_ctx_.px(4.0f));
            fg->AddText(
                ImVec2(std::round(fp0.x + tag_px), std::round(fp0.y + (fh - fault_sz.y) * 0.5f)),
                ui::to_imu32(t.is_dark ? ColorRgba::from_hex_string("#FCA5A5") : ColorRgba::from_hex_string("#B91C1C")),
                details->fault_badge.c_str());
        }
        ImGui::PopFont();
        row_y += mid_row_h + row_gap;
    }

    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
    fg->AddText(
        ImVec2(std::round(cp0.x + pad_x), std::round(row_y)),
        ui::to_imu32(t.text_secondary),
        details->hint.c_str());
    ImGui::PopFont();
}

void Bench3dApp::draw_viewport_overlays(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io) {
    const ThemeTokens& t = *ui_ctx_.theme;
    if (safe_r.w < ui_ctx_.px(120.0f) || safe_r.h < ui_ctx_.px(80.0f)) {
        return;
    }

    // ---- 1. Bottom-Center Floating Camera & Lighting Pill (40 px tall, 16 px above bottom) ----
    static constexpr std::array<const char*, 5> kCamLabels{"Hero", "Top", "I/O", "Pmod", "Ports"};
    static constexpr std::array<const char*, 5> kCamTips{
        "Hero 3/4 Desk View (Ctrl+2)",
        "Top-Down Orthographic Overview (Ctrl+1)",
        "OLED & I/O Close-Up (Ctrl+3)",
        "Pmod Edge Headers (Ctrl+4)",
        "Ethernet & Rear Ports (Ctrl+5)",
    };
    static constexpr std::array<int, 5> kCamEnumMap{
        static_cast<int>(CameraPreset::IsometricDesk),
        static_cast<int>(CameraPreset::TopDown),
        static_cast<int>(CameraPreset::OledIoCloseUp),
        static_cast<int>(CameraPreset::PmodEdge),
        static_cast<int>(CameraPreset::EthernetPorts),
    };
    static constexpr std::array<const char*, 3> kRigLabels{"Studio", "KeyShot", "Low-Key"};
    static constexpr std::array<const char*, 3> kRigTips{
        "Balanced Studio Softbox Lighting",
        "High-Contrast KeyShot Specular Rig",
        "Low-Key Dark Lab Ambient Rig",
    };

    const float pad_x = ui_ctx_.px(10.0f);
    const float pad_y = ui_ctx_.px(5.0f);
    const float seg_h = ui_ctx_.px(30.0f);
    const float icon_sz = ui_ctx_.px(15.0f);
    const float icon_gap = ui_ctx_.px(6.0f);
    const float div_gap = ui_ctx_.px(16.0f); // 16 px total spacing around 1x20 divider
    const float div_w = ui_ctx_.px(1.0f);

    auto measure_seg_w = [&](const char* const* labels, int count) -> float {
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        float w = 0.0f;
        for (int i = 0; i < count; ++i) {
            w += ImGui::CalcTextSize(labels[i]).x + ui_ctx_.px(24.0f); // 12px horizontal padding each side
        }
        ImGui::PopFont();
        return w;
    };
    const float cam_w = measure_seg_w(kCamLabels.data(), 5);
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
    const float ortho_text_w = ImGui::CalcTextSize("Ortho").x;
    ImGui::PopFont();
    const bool ortho_on = scene_.camera().ortho_mode;
    const float ortho_w = ortho_text_w + ui_ctx_.px(24.0f) + (ortho_on ? ui_ctx_.px(20.0f) : 0.0f);
    const float rig_w = measure_seg_w(kRigLabels.data(), 3);

    const float cam_grp_w = icon_sz + icon_gap + cam_w;
    const float rig_grp_w = icon_sz + icon_gap + rig_w;
    const bool show_rig_in_pill = (safe_r.w >= pad_x * 2.0f + cam_grp_w + div_gap + div_w + ortho_w + div_gap + div_w + rig_grp_w + ui_ctx_.px(24.0f));
    const float pill_w = pad_x * 2.0f + cam_grp_w + div_gap + div_w + ortho_w +
                         (show_rig_in_pill ? (div_gap + div_w + rig_grp_w) : 0.0f);
    const float pill_h = seg_h + pad_y * 2.0f; // exact 40 px

    const float pill_x = std::round(safe_r.x + (safe_r.w - pill_w) * 0.5f);
    const float pill_y = std::round(safe_r.y + safe_r.h - pill_h - ui_ctx_.px(16.0f));

    // Background alpha 0.88 idle -> 0.96 hovered; TEXT ALPHA ALWAYS 1.0!
    const bool mouse_near_pill =
        io.MousePos.x >= pill_x - ui_ctx_.px(12.0f) &&
        io.MousePos.x <= pill_x + pill_w + ui_ctx_.px(12.0f) &&
        io.MousePos.y >= pill_y - ui_ctx_.px(12.0f) &&
        io.MousePos.y <= pill_y + pill_h + ui_ctx_.px(12.0f);

    const float shadow_pad = ui_ctx_.px(16.0f);
    ImGui::SetNextWindowPos(ImVec2(pill_x - shadow_pad, pill_y - shadow_pad));
    ImGui::SetNextWindowSize(ImVec2(pill_w + shadow_pad * 2.0f, pill_h + shadow_pad * 2.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::Begin(
        "##CameraHudPill", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBackground |
        ImGuiWindowFlags_NoFocusOnAppearing);

    const float hover_t = ui_ctx_.animate_id(ImGui::GetID("##CamPillFade"), mouse_near_pill, 0.16f);
    const float bg_alpha = opts_.deterministic ? 0.90f : (0.88f + 0.08f * hover_t);
    const float shadow_mul = opts_.deterministic ? 1.0f : (0.78f + 0.22f * hover_t);

    ImDrawList* pdl = ImGui::GetWindowDrawList();
    const ImVec2 p0(pill_x, pill_y);
    const ImVec2 p1(pill_x + pill_w, pill_y + pill_h);
    const float pill_r = ui_ctx_.px(11.0f);
    ui::draw_soft_shadow(
        pdl,
        p0,
        p1,
        pill_r,
        t.shadow_color.with_alpha(t.shadow_color.a * shadow_mul),
        ui_ctx_.px(12.0f),
        ui_ctx_.px(3.0f));
    ui::crisp_frame(pdl, ui_ctx_, p0, p1, ui::to_imu32(t.hud_glass.with_alpha(bg_alpha)), ui::to_imu32(t.border), pill_r);

    int active_pill_idx = 0;
    for (int i = 0; i < 5; ++i) {
        if (kCamEnumMap[static_cast<std::size_t>(i)] == active_preset_) {
            active_pill_idx = i;
            break;
        }
    }

    float cx = pill_x + pad_x;
    const float cy = pill_y + pad_y;
    const float pill_mid_y = pill_y + pill_h * 0.5f;

    // Camera icon before camera presets
    ui::draw_vector_icon(pdl, ui::IconId::Camera, ImVec2(cx + icon_sz * 0.5f, pill_mid_y), icon_sz, ui::to_imu32(t.text_secondary));
    cx += icon_sz + icon_gap;

    ImGui::SetCursorScreenPos(ImVec2(cx, cy));
    if (const int clicked = ui::segmented_pills(
            ui_ctx_, "##CamPresets", kCamLabels.data(), 5, active_pill_idx,
            30.0f, false, false, kCamTips.data(), false);
        clicked >= 0) {
        select_preset(kCamEnumMap[static_cast<std::size_t>(clicked)]);
    }
    cx += cam_w + div_gap * 0.5f;

    // 1x20 px vertical hairline divider
    pdl->AddRectFilled(
        ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(pill_mid_y - ui_ctx_.px(10.0f))),
        ImVec2(ui_ctx_.snap(cx) + ui_ctx_.stroke(1.0f), ui_ctx_.snap(pill_mid_y + ui_ctx_.px(10.0f))),
        ui::to_imu32(t.border_control, 0.55f));
    cx += div_w + div_gap * 0.5f;

    ImGui::SetCursorScreenPos(ImVec2(cx, cy));
    if (ui::pill_button(
            ui_ctx_,
            "##HudOrtho",
            "Ortho",
            ortho_on,
            ortho_on ? std::make_optional(ui::IconId::Check) : std::nullopt,
            false,
            false,
            "Toggle Orthographic Projection (O)",
            30.0f,
            0.0f,
            false,
            !ortho_on)) {
        scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
        external_dirty_ = true;
    }
    cx += ortho_w + div_gap * 0.5f;

    if (show_rig_in_pill) {
        pdl->AddRectFilled(
            ImVec2(ui_ctx_.snap(cx), ui_ctx_.snap(pill_mid_y - ui_ctx_.px(10.0f))),
            ImVec2(ui_ctx_.snap(cx) + ui_ctx_.stroke(1.0f), ui_ctx_.snap(pill_mid_y + ui_ctx_.px(10.0f))),
            ui::to_imu32(t.border_control, 0.55f));
        cx += div_w + div_gap * 0.5f;

        // Sun icon before lighting rigs
        ui::draw_vector_icon(pdl, ui::IconId::Sun, ImVec2(cx + icon_sz * 0.5f, pill_mid_y), icon_sz, ui::to_imu32(t.text_secondary));
        cx += icon_sz + icon_gap;

        ImGui::SetCursorScreenPos(ImVec2(cx, cy));
        if (const int rclk = ui::segmented_pills(
                ui_ctx_, "##HudRig", kRigLabels.data(), 3, static_cast<int>(active_rig_),
                30.0f, false, false, kRigTips.data(), false);
            rclk >= 0) {
            set_lighting_rig(static_cast<LightingRig>(rclk));
        }
    }

    ImGui::End();
    ImGui::PopStyleVar(1);

    // ---- 1b. 3D Projected Leader-Line Hardware Callout ----
    draw_hover_leader_callout(vp_r, safe_r, frame, pill_y);

    // ---- 2. Bottom-Left Selection Micro-Badge ----
    if (!frame.hovered.has_value() && frame.selected.has_value()) {
        const std::string badge = format_pick_badge(frame.selected);
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const ImVec2 b_sz = ImGui::CalcTextSize(badge.c_str());
        ImGui::PopFont();

        const float bw = std::min(safe_r.w * 0.45f, b_sz.x + ui_ctx_.px(24.0f));
        const float bh = b_sz.y + ui_ctx_.px(12.0f);
        const ImVec2 bp0(safe_r.x + ui_ctx_.px(14.0f), safe_r.y + safe_r.h - bh - ui_ctx_.px(16.0f));
        const ImVec2 bp1(bp0.x + bw, bp0.y + bh);

        if (bp1.x + ui_ctx_.px(10.0f) < pill_x) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            ui::draw_soft_shadow(fg, bp0, bp1, ui_ctx_.px(8.0f), t.shadow_color, ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
            ui::crisp_frame(fg, ui_ctx_, bp0, bp1, ui::to_imu32(t.hud_glass), ui::to_imu32(t.border), ui_ctx_.px(8.0f));
            fg->AddCircleFilled(
                ImVec2(bp0.x + ui_ctx_.px(10.0f), bp0.y + bh * 0.5f),
                ui_ctx_.px(3.0f),
                ui::to_imu32(t.accent_live),
                12);
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            fg->AddText(
                ImVec2(std::round(bp0.x + ui_ctx_.px(18.0f)), std::round(bp0.y + (bh - b_sz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                badge.c_str());
            ImGui::PopFont();
        }
    }

    // ---- 3. Dev Telemetry Overlay (behind F3, OFF by default) ----
    if (!palette_open_ && show_telemetry_) {
        const auto& st = renderer_.stats();
        char stats_buf[256];
        char aa_buf[32];
        char rate_lbl[24];
        if (st.msaa_samples > 1u) {
            std::snprintf(aa_buf, sizeof(aa_buf), "GPU %uxMSAA", st.msaa_samples);
        } else if (st.tier == QualityTier::Gpu) {
            std::snprintf(aa_buf, sizeof(aa_buf), "GPU FXAA");
        } else {
            std::snprintf(aa_buf, sizeof(aa_buf), "SW FXAA");
        }
        std::snprintf(
            stats_buf, sizeof(stats_buf),
            "%ux%u \xC2\xB7 %u tris \xC2\xB7 PCB %upx%s \xC2\xB7 Sh %u \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %s",
            st.fbo_w, st.fbo_h, st.triangles, st.pcb_tex_res,
            st.pcb_baked ? "" : " (bake)",
            st.shadow_map_res,
            aa_buf,
            fonts_.backend ? fonts_.backend : "builtin",
            format_render_rate(rate_lbl, sizeof(rate_lbl)));

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        const ImVec2 st_sz = ImGui::CalcTextSize(stats_buf);
        const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(14.0f), safe_r.y + ui_ctx_.px(12.0f) + st_sz.y + ui_ctx_.px(10.0f));
        const ImVec2 tp0(tp1.x - st_sz.x - ui_ctx_.px(18.0f), safe_r.y + ui_ctx_.px(12.0f));
        if (tp0.x > safe_r.x + ui_ctx_.px(10.0f)) {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(7.0f), t.shadow_color, ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
            ui::crisp_frame(fg, ui_ctx_, tp0, tp1, ui::to_imu32(t.hud_glass), ui::to_imu32(t.border), ui_ctx_.px(7.0f));
            fg->AddText(
                ImVec2(std::round(tp0.x + ui_ctx_.px(9.0f)), std::round(tp0.y + ui_ctx_.px(5.0f))),
                ui::to_imu32(t.text_secondary),
                stats_buf);
        }
        ImGui::PopFont();
    }

    // ---- 4. Bottom-Right Studio Toast Notification ----
    if (!palette_open_ && toast_remaining_s_ > 0.0f && !toast_msg_.empty()) {
        const float fade_out = std::clamp(toast_remaining_s_ / 0.35f, 0.0f, 1.0f);
        const float alpha = opts_.deterministic ? 1.0f : fade_out;
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 msg_sz = ImGui::CalcTextSize(toast_msg_.c_str());
        ImGui::PopFont();

        const float t_pad_x = ui_ctx_.px(12.0f);
        const float t_icon_sz = ui_ctx_.px(14.0f);
        const float gap = ui_ctx_.px(7.0f);
        const float max_tw = std::max(ui_ctx_.px(120.0f), safe_r.w - ui_ctx_.px(28.0f));
        const float tw = std::min(max_tw, t_pad_x * 2.0f + t_icon_sz + gap + msg_sz.x);
        const float th = msg_sz.y + ui_ctx_.px(14.0f);
        const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(14.0f), safe_r.y + safe_r.h - ui_ctx_.px(16.0f));
        const ImVec2 tp0(tp1.x - tw, tp1.y - th);

        ImDrawList* fg = ImGui::GetForegroundDrawList();
        ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(8.0f), t.shadow_color.with_alpha(t.shadow_color.a * alpha), ui_ctx_.px(10.0f), ui_ctx_.px(2.0f));
        const ColorRgba border_col = toast_is_error_ ? t.accent_danger : t.border;
        ui::crisp_frame(
            fg, ui_ctx_, tp0, tp1, ui::to_imu32(t.hud_glass.with_alpha(0.96f * alpha)),
            ui::to_imu32(border_col, alpha), ui_ctx_.px(8.0f), toast_is_error_ ? 1.5f : 1.0f);

        const ImVec2 icon_c(tp0.x + t_pad_x + t_icon_sz * 0.5f, tp0.y + th * 0.5f);
        if (toast_is_error_) {
            fg->AddCircleFilled(icon_c, t_icon_sz * 0.52f, ui::to_imu32(t.accent_danger, alpha), 16);
            const float r = t_icon_sz * 0.28f;
            const float stroke = std::max(1.5f, ui_ctx_.px(1.6f));
            const ImU32 bang_col = ui::to_imu32(t.text_on_danger, alpha);
            fg->AddLine(ImVec2(icon_c.x, icon_c.y - r), ImVec2(icon_c.x, icon_c.y + r * 0.25f), bang_col, stroke);
            fg->AddCircleFilled(ImVec2(icon_c.x, icon_c.y + r * 0.85f), std::max(1.0f, stroke * 0.62f), bang_col, 10);
        } else {
            ui::draw_vector_icon(fg, ui::IconId::Check, icon_c, t_icon_sz, ui::to_imu32(t.accent_live, alpha));
        }
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const float text_x = std::round(tp0.x + t_pad_x + t_icon_sz + gap);
        fg->PushClipRect(ImVec2(text_x, tp0.y), ImVec2(tp1.x - t_pad_x, tp1.y), true);
        fg->AddText(
            ImVec2(text_x, std::round(tp0.y + (th - msg_sz.y) * 0.5f)),
            ui::to_imu32(t.text_primary, alpha),
            toast_msg_.c_str());
        fg->PopClipRect();
        ImGui::PopFont();
    }
}

std::string Bench3dApp::format_pick_badge(const std::optional<PickHit>& hit) const {
    if (!hit) {
        return {};
    }
    if (hit->kind == PickHit::Kind::PmodCard) {
        const char* pname = pmod_port_name(hit->card_port);
        if (hit->card_part_id == kPmodCardPartIdOled) {
            return std::string("Pmod OLED \xC2\xB7 Port ") + pname;
        }
        if (hit->card_part_id == kPmodCardPartIdAcl) {
            char buf[96];
            std::snprintf(
                buf, sizeof(buf),
                "Pmod ACL \xC2\xB7 Port %s \xC2\xB7 P %+.1f\xC2\xB0 R %+.1f\xC2\xB0",
                pname,
                static_cast<double>(pmod_cards_.acl_pitch_deg),
                static_cast<double>(pmod_cards_.acl_roll_deg));
            return buf;
        }
        if (hit->card_part_id == kPmodCardPartIdSsd) {
            if (pmod_cards_.ssd_dual_port >= 0) {
                return std::string("Pmod SSD \xC2\xB7 Port ") + pname + "+" + pmod_port_name(pmod_cards_.ssd_dual_port);
            }
            return std::string("Pmod SSD \xC2\xB7 Port ") + pname;
        }
        return std::string("Pmod Card \xC2\xB7 Port ") + pname;
    }
    if (hit->kind == PickHit::Kind::PmodPin) {
        const auto pins = pmod_pin_specs();
        for (const auto& pin : pins) {
            if (pin.net_id == hit->id) {
                char buf[96];
                std::snprintf(
                    buf, sizeof(buf),
                    "%.*s Pin %u \xC2\xB7 Net %u \xC2\xB7 %s",
                    static_cast<int>(pin.port_name.size()), pin.port_name.data(),
                    static_cast<unsigned>(pin.pin_number),
                    pin.net_id,
                    format_net_bit(pin.net_id, 0u).c_str());
                return buf;
            }
        }
        return "Pmod Pin \xC2\xB7 Net " + std::to_string(hit->id);
    }
    const PartSpec* part = find_part_by_id(hit->id);
    if (part == nullptr) {
        return "Part #" + std::to_string(hit->id);
    }
    std::string out(part->name);
    if (!part->pin_label.empty()) {
        out += " \xC2\xB7 ";
        out.append(part->pin_label);
    }
    if (part->signal_net_id >= 0) {
        out += " \xC2\xB7 Net " + std::to_string(part->signal_net_id);
        if (part->bit_index >= 0) {
            out += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
        }
    }
    return out;
}

std::string Bench3dApp::format_net_bit(uint32_t net_id, uint32_t bit) const {
    if (bit >= 64u) {
        return "?";
    }
    if (opts_.demo_mode) {
        if (net_id == 16u) return (bit < 8u && ((demo_switches_ >> bit) & 1u)) ? "1" : "0";
        if (net_id == 17u) return (bit < 16u && ((demo_buttons_ >> bit) & 1u)) ? "1" : "0";
        if (net_id == 18u) return (bit < 8u && (((demo_switches_ ^ demo_press_count_) >> bit) & 1u)) ? "1" : "0";
        if (net_id >= ipc::kPmodBaseNetId && net_id < ipc::kPmodBaseNetId + ipc::kPmodPinCount && bit == 0u) {
            return pmod_level_short(current_pmod_pin_visual(net_id).level);
        }
        return "0";
    }
    if (net_id >= ipc::kPmodBaseNetId && net_id < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
        if (bit == 0u && has_valid_pmod_visual()) {
            return pmod_level_short(current_pmod_pin_visual(net_id).level);
        }
        return "?";
    }
    if (has_snapshot_ && net_id < ipc::signal_count) {
        const Value& v = snapshot_.signals[net_id];
        if (!v.width) return "?";
        if ((v.x >> bit) & 1ULL) return "X";
        if ((v.z >> bit) & 1ULL) return "Z";
        return ((v.bits >> bit) & 1ULL) ? "1" : "0";
    }
    return "?";
}

void Bench3dApp::draw_bottom_splitter(const Rect& r, float current_bottom_px, float win_h, float dpi_scale) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin(
        "##BottomSplit", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoBackground);
    ImGui::InvisibleButton("##BottomSplitBtn", ImVec2(std::max(1.0f, r.w), std::max(1.0f, r.h)));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const float delta_logical = ImGui::GetIO().MouseDelta.y / dpi_scale;
        layout_.bottom_px = std::clamp(current_bottom_px - delta_logical, 100.0f, std::max(120.0f, win_h / dpi_scale - 280.0f));
        external_dirty_ = true;
    }
    const float ht = ui_ctx_.animate_id(ImGui::GetID("##BottomSplitHover"), hot, 0.14f);
    if (ht > 0.01f) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float mid_y = r.y + r.h * 0.5f;
        dl->AddRectFilled(
            ImVec2(r.x, mid_y - ui_ctx_.px(1.0f)),
            ImVec2(r.x + r.w, mid_y + ui_ctx_.px(1.0f)),
            ui::to_imu32(t.accent_primary, ht * 0.85f));
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

void Bench3dApp::draw_right_splitter(const Rect& r, float current_right_px, float win_w, float dpi_scale) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
    ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::Begin(
        "##RightSplit", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
        ImGuiWindowFlags_NoBackground);
    ImGui::InvisibleButton("##RightSplitBtn", ImVec2(std::max(1.0f, r.w), std::max(1.0f, r.h)));
    const bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
    if (hot) {
        ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
    }
    if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
        const float delta_logical = ImGui::GetIO().MouseDelta.x / dpi_scale;
        layout_.right_px = std::clamp(current_right_px - delta_logical, 300.0f, std::max(320.0f, win_w / dpi_scale - 360.0f));
        external_dirty_ = true;
    }
    const float ht = ui_ctx_.animate_id(ImGui::GetID("##RightSplitHover"), hot, 0.14f);
    if (ht > 0.01f) {
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float mid_x = r.x + r.w * 0.5f;
        dl->AddRectFilled(
            ImVec2(mid_x - ui_ctx_.px(1.0f), r.y),
            ImVec2(mid_x + ui_ctx_.px(1.0f), r.y + r.h),
            ui::to_imu32(t.accent_primary, ht * 0.85f));
    }
    ImGui::End();
    ImGui::PopStyleVar(2);
}

} // namespace vzlab::bench3d_app

// The Open Project sheet: pick a Vivado project or HDL sources, follow the build, and read what
// went wrong in words. The process handling lives in project_launcher.cpp.

#include "app.hpp"

#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace vzlab::bench3d_app {

using namespace bench::d3d;

namespace {

uint64_t now_ns() noexcept {
    return static_cast<uint64_t>(SDL_GetTicksNS());
}

std::filesystem::path executable_dir() {
    const char* base = SDL_GetBasePath();
    return base != nullptr ? std::filesystem::path(base).parent_path() : std::filesystem::path{};
}

// "~/work/lab/counter.xpr" instead of the full home path.
std::string friendly_path(const std::string& path) {
    const char* home = std::getenv("HOME");
    if (home != nullptr && home[0] == '/' && home[1] != '\0') {
        const std::string prefix = std::string(home) + "/";
        if (path.starts_with(prefix)) {
            return "~/" + path.substr(prefix.size());
        }
    }
    return path;
}

// Shortens the middle of `text` until it fits; the start and the file name stay readable.
std::string fit_middle(const std::string& text, float max_w) {
    if (ImGui::CalcTextSize(text.c_str()).x <= max_w) {
        return text;
    }
    const auto boundary = [&](std::size_t i, bool forward) {
        while (i > 0u && i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0u) == 0x80u) {
            i = forward ? i + 1u : i - 1u;
        }
        return i;
    };
    std::size_t lo = 0u;
    std::size_t hi = text.size();
    std::string best = "\xE2\x80\xA6";
    while (lo < hi) {
        const std::size_t keep = (lo + hi + 1u) / 2u;
        const std::size_t head = boundary(keep / 3u, false);
        const std::size_t tail = boundary(text.size() - (keep - keep / 3u), true);
        const std::string s = text.substr(0u, head) + "\xE2\x80\xA6" + text.substr(tail);
        if (ImGui::CalcTextSize(s.c_str()).x <= max_w) {
            best = s;
            lo = keep;
        } else {
            hi = keep - 1u;
        }
    }
    return best;
}

void dashed_line(ImDrawList* dl, ImVec2 a, ImVec2 b, float dash, float gap, ImU32 col, float w) {
    const float len = std::hypot(b.x - a.x, b.y - a.y);
    if (len < 1.0f) {
        return;
    }
    const ImVec2 d((b.x - a.x) / len, (b.y - a.y) / len);
    for (float t = 0.0f; t < len; t += dash + gap) {
        const float e = std::min(len, t + dash);
        dl->AddLine(ImVec2(a.x + d.x * t, a.y + d.y * t), ImVec2(a.x + d.x * e, a.y + d.y * e), col, w);
    }
}

} // namespace

std::string Bench3dApp::project_button_label() const {
    if (launcher_.phase() == ProjectLauncher::Phase::Working) {
        return "Building\xE2\x80\xA6";
    }
    if (opts_.project_path.empty()) {
        return "Open project";
    }
    std::string name = project_display_name(opts_.project_path);
    if (name.size() > 24u) {
        std::size_t cut = 23u;
        while (cut > 0u && (static_cast<unsigned char>(name[cut]) & 0xC0u) == 0x80u) {
            --cut;
        }
        name = name.substr(0u, cut) + "\xE2\x80\xA6";
    }
    return name;
}

void Bench3dApp::open_project_sheet() {
    project_open_ = true;
    project_focus_input_ = false;
    palette_open_ = false;
    help_open_ = false;
    external_dirty_ = true;
}

void Bench3dApp::close_project_sheet() {
    if (!project_open_) {
        return;
    }
    // A build keeps going behind the closed sheet; a problem has been read.
    project_open_ = false;
    project_problem_ = {};
    if (launcher_.phase() == ProjectLauncher::Phase::Failed) {
        launcher_.dismiss();
    }
    external_dirty_ = true;
}

void Bench3dApp::toggle_project_sheet() {
    if (project_open_) {
        close_project_sheet();
    } else {
        open_project_sheet();
    }
}

void Bench3dApp::open_project(const std::filesystem::path& path) {
    open_project_sheet();
    launcher_.dismiss();
    last_project_try_ = path;
    std::string why;
    const std::optional<ProjectSource> source = classify_project(path, why);
    if (!source.has_value()) {
        project_problem_ = {"This cannot be opened as a project", why, path.string()};
        return;
    }
    start_project(*source, machine_launch_args(opts_.project_args));
}

void Bench3dApp::rebuild_project() {
    if (opts_.project_path.empty()) {
        open_project_sheet(); // nothing open yet: offer to open something
        return;
    }
    open_project_sheet();
    launcher_.dismiss();
    last_project_try_ = opts_.project_path;
    std::string why;
    const std::optional<ProjectSource> source = classify_project(opts_.project_path, why);
    if (!source.has_value()) {
        project_problem_ = {"The project is no longer there", why, opts_.project_path.string()};
        return;
    }
    start_project(*source, opts_.project_args);
}

void Bench3dApp::start_project(const ProjectSource& source, const std::vector<std::string>& extra) {
    project_problem_ = {};
    const std::filesystem::path exe_dir = executable_dir();
    if (launcher_.start(source, find_lab_script(exe_dir), exe_dir, extra, now_ns())) {
        settings_.note_project(source.path.string());
        save_studio_settings();
    }
    external_dirty_ = true;
}

void Bench3dApp::show_project_dialog(bool folder) {
    static constexpr SDL_DialogFileFilter kFilters[] = {
        {"Hardware projects", "xpr;zip;v;sv;vhd;vhdl"},
        {"All files", "*"},
    };
    // The dialog may outlive this window, so it owns a reference to the inbox.
    auto* keep = new std::shared_ptr<DialogInbox>(dialog_inbox_);
    const auto done = [](void* user, const char* const* files, int) {
        const std::unique_ptr<std::shared_ptr<DialogInbox>> inbox(static_cast<std::shared_ptr<DialogInbox>*>(user));
        const std::scoped_lock lock((*inbox)->mutex);
        (*inbox)->paths.clear();
        (*inbox)->error.clear();
        if (files == nullptr) {
            (*inbox)->error = SDL_GetError();
        } else {
            for (; *files != nullptr; ++files) {
                (*inbox)->paths.emplace_back(*files);
            }
        }
        (*inbox)->done = true;
    };
    if (folder) {
        SDL_ShowOpenFolderDialog(done, keep, window_, nullptr, false);
    } else {
        SDL_ShowOpenFileDialog(done, keep, window_, kFilters, 2, nullptr, false);
    }
}

bool Bench3dApp::tick_project() {
    bool changed = false;
    std::vector<std::string> picked;
    std::string dialog_error;
    {
        const std::scoped_lock lock(dialog_inbox_->mutex);
        if (dialog_inbox_->done) {
            dialog_inbox_->done = false;
            picked.swap(dialog_inbox_->paths);
            dialog_error.swap(dialog_inbox_->error);
        }
    }
    if (!picked.empty()) {
        open_project(picked.front());
        changed = true;
    } else if (!dialog_error.empty()) {
        show_toast("No file dialog on this desktop. Drop the project here or paste its path.", true, 5.0f);
        std::fprintf(stderr, "vzlab-bench-3d: file dialog: %s\n", dialog_error.c_str());
        project_focus_input_ = true;
        changed = true;
    }
    if (launcher_.poll()) {
        changed = true;
        if (launcher_.phase() == ProjectLauncher::Phase::Ready) {
            quit_requested_ = true;
        } else if (launcher_.phase() == ProjectLauncher::Phase::Failed && !project_open_) {
            open_project_sheet();
        }
    }
    if (changed) {
        external_dirty_ = true;
    }
    return changed;
}

void Bench3dApp::draw_project_chooser(float w) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;

    if (!opts_.project_path.empty()) {
        const std::string label = "Rebuild " + project_display_name(opts_.project_path);
        if (ui::action_pill(
                ui_ctx_, "##RebuildCurrent", ui::IconId::Reset, label.c_str(), shortcut_keycap(ShortcutAction::RebuildProject),
                "Compile your latest changes and restart the board with them", 38.0f, 0.0f, ui::ActionFill::Accent, false)) {
            rebuild_project();
            return;
        }
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));
    }

    // Drop zone with the two dialogs inside it.
    const ImVec2 z0 = ImGui::GetCursorScreenPos();
    const float zone_h = ui_ctx_.px(168.0f);
    const ImVec2 z1(z0.x + w, z0.y + zone_h);
    const float r = ui_ctx_.px(10.0f);
    dl->AddRectFilled(z0, z1, ui::to_imu32(drop_hover_ ? t.selected : t.surface_well), r);
    const ImU32 dash_col = ui::to_imu32(drop_hover_ ? t.accent_primary : t.border_control);
    const float dash = ui_ctx_.px(6.0f);
    const float stroke = ui_ctx_.stroke(ui_ctx_.px(1.25f));
    dashed_line(dl, ImVec2(z0.x + r, z0.y), ImVec2(z1.x - r, z0.y), dash, dash, dash_col, stroke);
    dashed_line(dl, ImVec2(z0.x + r, z1.y), ImVec2(z1.x - r, z1.y), dash, dash, dash_col, stroke);
    dashed_line(dl, ImVec2(z0.x, z0.y + r), ImVec2(z0.x, z1.y - r), dash, dash, dash_col, stroke);
    dashed_line(dl, ImVec2(z1.x, z0.y + r), ImVec2(z1.x, z1.y - r), dash, dash, dash_col, stroke);

    const auto centered = [&](const char* text, float y, ImU32 col) {
        const float tw = ImGui::CalcTextSize(text).x;
        dl->AddText(ui_ctx_.snap(ImVec2(z0.x + (w - tw) * 0.5f, y)), col, text);
    };
    ImGui::PushFont(semi, ui_ctx_.font_px(17));
    centered("Drop your project here", z0.y + ui_ctx_.px(26.0f), ui::to_imu32(t.text_primary));
    ImGui::PopFont();
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
    centered("A Vivado .xpr or .xpr.zip, a Verilog or VHDL file, or a folder of them",
             z0.y + ui_ctx_.px(56.0f), ui::to_imu32(t.text_secondary));
    ImGui::PopFont();
    const float gap = ui_ctx_.px(10.0f);
    const float bw0 = ui::action_pill_width(ui_ctx_, std::nullopt, "Choose a file", nullptr, 140.0f);
    const float bw1 = ui::action_pill_width(ui_ctx_, std::nullopt, "Choose a folder", nullptr, 140.0f);
    ImGui::SetCursorScreenPos(ImVec2(std::round(z0.x + (w - bw0 - bw1 - gap) * 0.5f), z0.y + ui_ctx_.px(98.0f)));
    // The one filled button of the sheet: rebuilding wins once a project is open.
    const ui::ActionFill first = opts_.project_path.empty() ? ui::ActionFill::Accent : ui::ActionFill::Raised;
    if (ui::action_pill(ui_ctx_, "##PickFile", std::nullopt, "Choose a file", nullptr, nullptr, 38.0f, 140.0f, first, false)) {
        show_project_dialog(false);
    }
    ImGui::SameLine(0.0f, gap);
    if (ui::action_pill(
            ui_ctx_, "##PickFolder", std::nullopt, "Choose a folder", nullptr, nullptr, 38.0f, 140.0f,
            ui::ActionFill::Raised, false)) {
        show_project_dialog(true);
    }
    ImGui::SetCursorScreenPos(ImVec2(z0.x, z1.y + ui_ctx_.px(12.0f)));

    // Typed / pasted path.
    const float open_w = ui::action_pill_width(ui_ctx_, std::nullopt, "Open", nullptr, 84.0f);
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(9.0f)));
    ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_ctx_.px(8.0f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg, ui::to_imvec4(t.surface_well));
    ImGui::SetNextItemWidth(w - open_w - gap);
    if (project_focus_input_) {
        ImGui::SetKeyboardFocusHere();
        project_focus_input_ = false;
    }
    bool go = ImGui::InputTextWithHint(
        "##ProjectPath", "Or paste a path, like ~/projects/counter", project_input_.data(), project_input_.size(),
        ImGuiInputTextFlags_EnterReturnsTrue);
    const float field_h = ImGui::GetItemRectSize().y;
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
    ImGui::PopFont();
    ImGui::SameLine(0.0f, gap);
    const bool has_input = project_input_[0] != '\0';
    go = ui::action_pill(
             ui_ctx_, "##OpenTyped", std::nullopt, "Open", nullptr, nullptr, field_h / ui_ctx_.px(1.0f), 84.0f,
             ui::ActionFill::Raised, !has_input) || go;
    if (go && has_input) {
        const std::filesystem::path typed = normalize_typed_path(project_input_.data());
        project_input_.fill('\0');
        open_project(typed);
        return;
    }

    // Recent projects.
    if (settings_.recent_projects.empty()) {
        return;
    }
    ui::section_label(ui_ctx_, "Recent projects", true);
    const float row_h = ui_ctx_.px(52.0f);
    std::string open_this;
    for (std::size_t i = 0; i < settings_.recent_projects.size(); ++i) {
        const std::string& path = settings_.recent_projects[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const ImVec2 p1(p0.x + w, p0.y + row_h);
        const bool clicked = ImGui::InvisibleButton("##Recent", ImVec2(w, row_h), ImGuiButtonFlags_EnableNav);
        const bool hot = ImGui::IsItemHovered();
        if (hot || ui::show_keyboard_focus_ring()) {
            dl->AddRectFilled(p0, p1, ui::to_imu32(t.hover), ui_ctx_.px(8.0f));
        }
        if (hot) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        const float icon = ui_ctx_.px(18.0f);
        ui::draw_vector_icon(
            dl, ui::IconId::Folder, ui_ctx_.snap(ImVec2(p0.x + ui_ctx_.px(22.0f), p0.y + row_h * 0.5f)), icon,
            ui::to_imu32(t.text_secondary));
        const float tx = p0.x + ui_ctx_.px(46.0f);
        ImGui::PushFont(semi, ui_ctx_.font_px(15));
        dl->AddText(ui_ctx_.snap(ImVec2(tx, p0.y + ui_ctx_.px(7.0f))), ui::to_imu32(t.text_primary),
                    project_display_name(path).c_str());
        ImGui::PopFont();
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const std::string shown = fit_middle(friendly_path(path), w - ui_ctx_.px(58.0f));
        dl->AddText(ui_ctx_.snap(ImVec2(tx, p0.y + ui_ctx_.px(28.0f))), ui::to_imu32(t.text_secondary), shown.c_str());
        ImGui::PopFont();
        if (clicked) {
            open_this = path;
        }
        ImGui::PopID();
    }
    if (!open_this.empty()) {
        open_project(open_this);
    }
}

void Bench3dApp::draw_project_progress(float w) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    ImFont* semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
    const uint64_t elapsed_ns = now_ns() - std::min(now_ns(), launcher_.started_ns());
    const float row_h = ui_ctx_.px(40.0f);
    for (int i = 0; i < kProjectSteps; ++i) {
        const ImVec2 p = ImGui::GetCursorScreenPos();
        const ImVec2 c = ui_ctx_.snap(ImVec2(p.x + ui_ctx_.px(12.0f), p.y + row_h * 0.5f));
        const float rad = ui_ctx_.px(9.0f);
        const bool done = i < launcher_.step();
        const bool now = i == launcher_.step();
        if (done) {
            dl->AddCircleFilled(c, rad, ui::to_imu32(t.live), 24);
            ui::draw_vector_icon(dl, ui::IconId::Check, c, rad * 1.25f, ui::to_imu32(t.surface1));
        } else {
            dl->AddCircle(c, rad, ui::to_imu32(t.border_control), 24, ui_ctx_.stroke(ui_ctx_.px(1.5f)));
            if (now) {
                const float a0 = opts_.deterministic
                    ? -1.5708f
                    : static_cast<float>(static_cast<double>(elapsed_ns % 1'000'000'000ULL) * 1e-9 * 6.2831853);
                dl->PathArcTo(c, rad, a0, a0 + 1.9f, 16);
                dl->PathStroke(ui::to_imu32(t.accent_primary), 0, ui_ctx_.px(2.5f));
            }
        }
        ImGui::PushFont(now ? semi : fonts_.sans, ui_ctx_.font_px(15));
        const float ty = p.y + (row_h - ImGui::GetTextLineHeight()) * 0.5f;
        dl->AddText(ui_ctx_.snap(ImVec2(p.x + ui_ctx_.px(34.0f), ty)),
                    ui::to_imu32(now ? t.text_primary : t.text_secondary), project_step_label(i));
        if (now) {
            char secs[24];
            std::snprintf(secs, sizeof(secs), "%llu s",
                          opts_.deterministic ? 0ULL : static_cast<unsigned long long>(elapsed_ns / 1'000'000'000ULL));
            dl->AddText(ui_ctx_.snap(ImVec2(p.x + w - ImGui::CalcTextSize(secs).x, ty)), ui::to_imu32(t.text_secondary), secs);
        }
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(w, row_h));
    }
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
    ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
    ImGui::TextUnformatted("The first build of a design takes the longest. This board keeps working until the new one "
                           "is ready, then its window takes over.");
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));
    if (ui::action_pill(ui_ctx_, "##HideBuild", std::nullopt, "Keep working", "Esc", nullptr, 36.0f, 0.0f, ui::ActionFill::Raised, false)) {
        close_project_sheet();
    }
    ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
    if (ui::action_pill(ui_ctx_, "##StopBuild", std::nullopt, "Stop", nullptr, nullptr, 36.0f, 84.0f, ui::ActionFill::Raised, false)) {
        launcher_.dismiss();
        external_dirty_ = true;
    }
}

void Bench3dApp::draw_project_problem(float w, float h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const ProjectProblem& p =
        launcher_.phase() == ProjectLauncher::Phase::Failed ? launcher_.problem() : project_problem_;
    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(15));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
    ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
    ImGui::TextUnformatted(p.hint.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

    // The tool's own words, wrapped and selectable line by line through "Copy".
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(t.surface_well));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_ctx_.px(8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(w, h));
    ImGui::BeginChild("##ProblemDetails", ImVec2(w, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY);
    ImGui::PushFont(fonts_.mono, ui_ctx_.font_mono_px(13));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(p.details.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));

    const std::string details = p.details;
    const bool built = launcher_.phase() == ProjectLauncher::Phase::Failed;
    if (built) {
        if (ui::action_pill(ui_ctx_, "##BuildAgain", ui::IconId::Reset, "Build again", nullptr, nullptr, 38.0f, 0.0f, ui::ActionFill::Accent, false)) {
            if (last_project_try_ == opts_.project_path) {
                rebuild_project();
            } else {
                open_project(std::filesystem::path(last_project_try_));
            }
            return;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
        if (ui::action_pill(ui_ctx_, "##CopyProblem", std::nullopt, "Copy details", nullptr, nullptr, 38.0f, 0.0f, ui::ActionFill::Raised, false)) {
            ImGui::SetClipboardText(details.c_str());
            show_toast("Details copied");
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
    }
    if (ui::action_pill(ui_ctx_, "##PickOther", std::nullopt, "Choose another project", nullptr, nullptr, 38.0f, 0.0f, ui::ActionFill::Raised, false)) {
        launcher_.dismiss();
        project_problem_ = {};
        external_dirty_ = true;
    }
}

void Bench3dApp::draw_project_sheet(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float margin = ui_ctx_.px(24.0f);
    const float card_w = std::min(ui_ctx_.px(640.0f), win_w - margin * 2.0f);
    const float pad = ui_ctx_.px(28.0f);
    const float max_h = win_h - margin * 2.0f;

    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)), ImGuiCond_Always);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, t.is_dark ? 0.50f : 0.30f));
    ImGui::Begin(
        "##ProjectSheet", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(3);
    ImDrawList* dl = ImGui::GetWindowDrawList();

    // Height follows the content (measured last frame), centred a little above the middle.
    const float card_h = std::clamp(project_card_h_, ui_ctx_.px(160.0f), max_h);
    const ImVec2 c0 = ui_ctx_.snap(ImVec2((win_w - card_w) * 0.5f, std::max(margin, (win_h - card_h) * 0.42f)));
    const ImVec2 c1(c0.x + card_w, c0.y + card_h);
    const float round = ui_ctx_.px(14.0f);
    ui::draw_soft_shadow(dl, c0, c1, round, t.shadow_color, ui_ctx_.px(24.0f), ui_ctx_.px(6.0f));
    dl->AddRectFilled(c0, c1, ui::to_imu32(t.surface1), round);
    dl->AddRect(c0, c1, ui::to_imu32(t.border), round, 0, 1.0f);

    ImGui::SetCursorScreenPos(c0);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, ui_ctx_.px(24.0f)));
    ImGui::BeginChild("##ProjectCard", ImVec2(card_w, card_h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground);
    ImGui::PopStyleVar();
    const float w = card_w - pad * 2.0f;
    const bool working = launcher_.phase() == ProjectLauncher::Phase::Working ||
                         launcher_.phase() == ProjectLauncher::Phase::Ready;
    const bool failed = launcher_.phase() == ProjectLauncher::Phase::Failed;
    const bool problem = failed || !project_problem_.headline.empty();
    const std::string title = working ? "Opening " + launcher_.source().name
                            : problem ? (failed ? launcher_.problem().headline : project_problem_.headline)
                                      : std::string("Open a project");

    const ImVec2 tp = ImGui::GetCursorScreenPos();
    const float close_sz = ui_ctx_.px(32.0f);
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(20));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w - close_sz - ui_ctx_.px(12.0f));
    ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(problem && !working ? t.fault : t.text_primary));
    ImGui::TextUnformatted(title.c_str());
    ImGui::PopStyleColor();
    ImGui::PopTextWrapPos();
    ImGui::PopFont();
    const float after_title = ImGui::GetCursorPosY();
    ImGui::SetCursorScreenPos(ImVec2(tp.x + w - close_sz, tp.y - ui_ctx_.px(4.0f)));
    const bool close = ui::ghost_icon_button(ui_ctx_, "##CloseProject", ui::IconId::Close, "Close", "Esc", 32.0f);
    ImGui::SetCursorPosY(after_title + ui_ctx_.px(10.0f));

    if (working) {
        draw_project_progress(w);
    } else if (problem) {
        draw_project_problem(w, std::max(ui_ctx_.px(120.0f), max_h - ui_ctx_.px(260.0f)));
    } else {
        draw_project_chooser(w);
    }
    const float content_h = ImGui::GetCursorPosY() + ui_ctx_.px(18.0f);
    if (std::abs(content_h - project_card_h_) > 0.5f) {
        project_card_h_ = content_h;
        external_dirty_ = true;
    }
    ImGui::EndChild();

    const ImVec2 mouse = ImGui::GetIO().MousePos;
    const bool on_card = mouse.x >= c0.x && mouse.y >= c0.y && mouse.x < c1.x && mouse.y < c1.y;
    const bool outside = !on_card && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
                         ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    ImGui::End();
    if (close || outside) {
        close_project_sheet();
    }
}

void Bench3dApp::draw_drop_target(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
    ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)), ImGuiCond_Always);
    ImGui::SetNextWindowFocus();
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.chrome, 0.86f));
    ImGui::Begin(
        "##DropTarget", nullptr,
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav);
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float m = ui_ctx_.px(20.0f);
    dl->AddRect(ImVec2(m, m), ImVec2(win_w - m, win_h - m), ui::to_imu32(t.accent_primary), ui_ctx_.px(16.0f), 0, ui_ctx_.px(3.0f));
    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(26));
    const char* msg = "Drop to open on the board";
    const ImVec2 sz = ImGui::CalcTextSize(msg);
    dl->AddText(ui_ctx_.snap(ImVec2((win_w - sz.x) * 0.5f, (win_h - sz.y) * 0.5f)), ui::to_imu32(t.text_primary), msg);
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar(2);
}

} // namespace vzlab::bench3d_app

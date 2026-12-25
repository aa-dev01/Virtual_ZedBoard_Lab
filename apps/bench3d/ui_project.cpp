#include "app.hpp"
#include "imgui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace vzlab::bench3d_app {

using namespace bench::d3d;

namespace {

uint64_t now_ns() noexcept { return static_cast<uint64_t>(SDL_GetTicksNS()); }

std::filesystem::path executable_dir() {
    const char* b = SDL_GetBasePath();
    return b ? std::filesystem::path(b).parent_path() : std::filesystem::path{};
}

std::string friendly_path(const std::string& p) {
    if (const char* h = std::getenv("HOME"); h && h[0] == '/' && h[1]) {
        const std::string pfx = std::string(h) + "/";
        if (p.starts_with(pfx)) return "~/" + p.substr(pfx.size());
    }
    return p;
}

std::string fit_middle(const std::string& text, float max_w) {
    if (ImGui::CalcTextSize(text.c_str()).x <= max_w) return text;
    auto boundary = [&](std::size_t i, bool fwd) {
        while (i > 0u && i < text.size() && (static_cast<unsigned char>(text[i]) & 0xC0u) == 0x80u) i = fwd ? i + 1u : i - 1u;
        return i;
    };
    std::size_t lo = 0u, hi = text.size();
    std::string best = "\xE2\x80\xA6";
    while (lo < hi) {
        const std::size_t k = (lo + hi + 1u) / 2u;
        const std::string s = text.substr(0u, boundary(k / 3u, false)) + "\xE2\x80\xA6" + text.substr(boundary(text.size() - (k - k / 3u), true));
        if (ImGui::CalcTextSize(s.c_str()).x <= max_w) { best = s; lo = k; } else hi = k - 1u;
    }
    return best;
}

void dashed_line(ImDrawList* dl, ImVec2 a, ImVec2 b, float dash, float gap, ImU32 col, float w) {
    const float len = std::hypot(b.x - a.x, b.y - a.y);
    if (len < 1.0f) return;
    const ImVec2 d((b.x - a.x) / len, (b.y - a.y) / len);
    for (float t = 0.0f; t < len; t += dash + gap) {
        const float e = std::min(len, t + dash);
        dl->AddLine(ImVec2(a.x + d.x * t, a.y + d.y * t), ImVec2(a.x + d.x * e, a.y + d.y * e), col, w);
    }
}

} // namespace

std::string Bench3dApp::project_button_label() const {
    if (launcher_.phase() == ProjectLauncher::Phase::Working) return "Building\xE2\x80\xA6";
    if (opts_.project_path.empty()) return "Open project";
    std::string name = project_display_name(opts_.project_path);
    if (name.size() > 24u) {
        std::size_t cut = 23u;
        while (cut > 0u && (static_cast<unsigned char>(name[cut]) & 0xC0u) == 0x80u) --cut;
        name = name.substr(0u, cut) + "\xE2\x80\xA6";
    }
    return name;
}

void Bench3dApp::open_project_sheet() {
    project_open_ = external_dirty_ = true; project_focus_input_ = palette_open_ = help_open_ = false;
}
void Bench3dApp::close_project_sheet() {
    if (!project_open_) return;
    project_open_ = false; project_problem_ = {};
    if (launcher_.phase() == ProjectLauncher::Phase::Failed) launcher_.dismiss();
    external_dirty_ = true;
}
void Bench3dApp::toggle_project_sheet() { if (project_open_) close_project_sheet(); else open_project_sheet(); }

void Bench3dApp::open_project(const std::filesystem::path& path) {
    open_project_sheet(); launcher_.dismiss(); last_project_try_ = path;
    std::string why;
    if (const auto src = classify_project(path, why)) start_project(*src, machine_launch_args(opts_.project_args));
    else project_problem_ = {"This cannot be opened as a project", why, path.string()};
}

void Bench3dApp::rebuild_project() {
    if (opts_.project_path.empty()) { open_project_sheet(); return; }
    open_project_sheet(); launcher_.dismiss(); last_project_try_ = opts_.project_path;
    std::string why;
    if (const auto src = classify_project(opts_.project_path, why)) start_project(*src, opts_.project_args);
    else project_problem_ = {"The project is no longer there", why, opts_.project_path.string()};
}

void Bench3dApp::start_project(const ProjectSource& source, const std::vector<std::string>& extra) {
    project_problem_ = {};
    const auto dir = executable_dir();
    if (launcher_.start(source, find_lab_script(dir), dir, extra, now_ns())) save_studio_settings(source.path.string());
    external_dirty_ = true;
}

void Bench3dApp::show_project_dialog(bool folder) {
    static constexpr SDL_DialogFileFilter kFilters[] = {{"Hardware projects", "xpr;zip;v;sv;vhd;vhdl"}, {"All files", "*"}};
    auto* keep = new std::shared_ptr<DialogInbox>(dialog_inbox_);
    const auto done = [](void* u, const char* const* files, int) {
        const std::unique_ptr<std::shared_ptr<DialogInbox>> box(static_cast<std::shared_ptr<DialogInbox>*>(u));
        const std::scoped_lock lk((*box)->mutex);
        (*box)->paths.clear(); (*box)->error.clear();
        if (!files) (*box)->error = SDL_GetError();
        else for (; *files; ++files) (*box)->paths.emplace_back(*files);
        (*box)->done = true;
    };
    if (folder) SDL_ShowOpenFolderDialog(done, keep, window_, nullptr, false);
    else SDL_ShowOpenFileDialog(done, keep, window_, kFilters, 2, nullptr, false);
}

bool Bench3dApp::tick_project() {
    bool ch = false;
    std::vector<std::string> picked; std::string err;
    {
        const std::scoped_lock lk(dialog_inbox_->mutex);
        if (dialog_inbox_->done) { dialog_inbox_->done = false; picked.swap(dialog_inbox_->paths); err.swap(dialog_inbox_->error); }
    }
    if (!picked.empty()) { open_project(picked.front()); ch = true; }
    else if (!err.empty()) {
        show_toast("No file dialog on this desktop. Drop the project here or paste its path.", true, 5.0f);
        std::fprintf(stderr, "vzlab-bench-3d: file dialog: %s\n", err.c_str());
        project_focus_input_ = ch = true;
    }
    if (launcher_.poll()) {
        ch = true;
        if (launcher_.phase() == ProjectLauncher::Phase::Ready) quit_requested_ = true;
        else if (launcher_.phase() == ProjectLauncher::Phase::Failed && !project_open_) open_project_sheet();
    }
    if (ch) external_dirty_ = true;
    return ch;
}

void Bench3dApp::draw_project_chooser(float w) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (!opts_.project_path.empty()) {
        const std::string lbl = "Rebuild " + project_display_name(opts_.project_path);
        if (ui::studio_button(ui_ctx_, "##RebuildCurrent", {
                .label = lbl.c_str(), .icon = ui::IconId::Reset,
                .tooltip = "Compile your latest changes and restart the board with them",
                .keycap = shortcut_keycap(ShortcutAction::RebuildProject), .tone = ui::BtnTone::Accent, .height = 38.0f})) {
            rebuild_project(); return;
        }
        ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
    }
    const ImVec2 z0 = ImGui::GetCursorScreenPos(), z1(z0.x + w, z0.y + ui_ctx_.px(168.0f));
    const float r = ui_ctx_.px(10.0f), dash = ui_ctx_.px(6.0f), st = ui_ctx_.stroke(ui_ctx_.px(1.25f));
    dl->AddRectFilled(z0, z1, ui::to_imu32(drop_hover_ ? t.selected : t.surface_well), r);
    const ImU32 dc = ui::to_imu32(drop_hover_ ? t.accent_primary : t.border_control);
    dashed_line(dl, ImVec2(z0.x + r, z0.y), ImVec2(z1.x - r, z0.y), dash, dash, dc, st);
    dashed_line(dl, ImVec2(z0.x + r, z1.y), ImVec2(z1.x - r, z1.y), dash, dash, dc, st);
    dashed_line(dl, ImVec2(z0.x, z0.y + r), ImVec2(z0.x, z1.y - r), dash, dash, dc, st);
    dashed_line(dl, ImVec2(z1.x, z0.y + r), ImVec2(z1.x, z1.y - r), dash, dash, dc, st);
    auto center_txt = [&](ImFont* f, int sz, const char* s, float dy, ColorRgba col) {
        ui::ScopedFont sf(f, ui_ctx_.font_px(sz));
        dl->AddText(ui_ctx_.snap(ImVec2(z0.x + (w - ImGui::CalcTextSize(s).x) * 0.5f, z0.y + ui_ctx_.px(dy))), ui::to_imu32(col), s);
    };
    center_txt(ui_ctx_.semi(), 17, "Drop your project here", 26.0f, t.text_primary);
    center_txt(fonts_.sans, 14, "A Vivado .xpr or .xpr.zip, a Verilog or VHDL file, or a folder of them", 56.0f, t.text_secondary);

    const float gap = ui_ctx_.px(10.0f);
    const ui::BtnSpec bf{.label = "Choose a file", .tone = opts_.project_path.empty() ? ui::BtnTone::Accent : ui::BtnTone::Raised, .height = 38.0f, .min_w = 140.0f};
    const ui::BtnSpec bd{.label = "Choose a folder", .tone = ui::BtnTone::Raised, .height = 38.0f, .min_w = 140.0f};
    const float bw0 = ui::studio_button_width(ui_ctx_, bf), bw1 = ui::studio_button_width(ui_ctx_, bd);
    ImGui::SetCursorScreenPos(ImVec2(std::round(z0.x + (w - bw0 - bw1 - gap) * 0.5f), z0.y + ui_ctx_.px(98.0f)));
    if (ui::studio_button(ui_ctx_, "##PickFile", bf)) show_project_dialog(false);
    ImGui::SameLine(0.0f, gap);
    if (ui::studio_button(ui_ctx_, "##PickFolder", bd)) show_project_dialog(true);
    ImGui::SetCursorScreenPos(ImVec2(z0.x, z1.y + ui_ctx_.px(12.0f)));

    const ui::BtnSpec bopen{.label = "Open", .tone = ui::BtnTone::Raised, .min_w = 84.0f};
    const float ow = ui::studio_button_width(ui_ctx_, bopen);
    bool go = false; float fh = ui_ctx_.px(36.0f);
    {
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(14));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(9.0f)));
        ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, ui_ctx_.px(8.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ui::to_imvec4(t.surface_well));
        ImGui::SetNextItemWidth(w - ow - gap);
        if (project_focus_input_) { ImGui::SetKeyboardFocusHere(); project_focus_input_ = false; }
        go = ImGui::InputTextWithHint("##ProjectPath", "Or paste a path, like ~/projects/counter", project_input_.data(), project_input_.size(), ImGuiInputTextFlags_EnterReturnsTrue);
        fh = ImGui::GetItemRectSize().y;
        ImGui::PopStyleColor(); ImGui::PopStyleVar(2);
    }
    ImGui::SameLine(0.0f, gap);
    const bool has_in = project_input_[0] != '\0';
    go = ui::studio_button(ui_ctx_, "##OpenTyped", {.label = "Open", .tone = ui::BtnTone::Raised, .height = fh / ui_ctx_.px(1.0f), .min_w = 84.0f, .disabled = !has_in}) || go;
    if (go && has_in) {
        const auto typed = normalize_typed_path(project_input_.data());
        project_input_.fill('\0'); open_project(typed); return;
    }

    if (settings_.recent_projects.empty()) return;
    ui::section_label(ui_ctx_, "Recent projects", true);
    const float rh = ui_ctx_.px(52.0f);
    std::string open_this;
    for (std::size_t i = 0; i < settings_.recent_projects.size(); ++i) {
        const std::string& p = settings_.recent_projects[i];
        ImGui::PushID(static_cast<int>(i));
        const ImVec2 p0 = ImGui::GetCursorScreenPos(), p1(p0.x + w, p0.y + rh);
        const bool clk = ImGui::InvisibleButton("##Recent", ImVec2(w, rh), ImGuiButtonFlags_EnableNav);
        const bool hot = ImGui::IsItemHovered();
        if (hot || ui::show_keyboard_focus_ring()) dl->AddRectFilled(p0, p1, ui::to_imu32(t.hover), ui_ctx_.px(8.0f));
        if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        ui::draw_vector_icon(dl, ui::IconId::Folder, ui_ctx_.snap(ImVec2(p0.x + ui_ctx_.px(22.0f), p0.y + rh * 0.5f)), ui_ctx_.px(18.0f), ui::to_imu32(t.text_secondary));
        const float tx = p0.x + ui_ctx_.px(46.0f);
        { ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(15)); dl->AddText(ui_ctx_.snap(ImVec2(tx, p0.y + ui_ctx_.px(7.0f))), ui::to_imu32(t.text_primary), project_display_name(p).c_str()); }
        { ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(13)); dl->AddText(ui_ctx_.snap(ImVec2(tx, p0.y + ui_ctx_.px(28.0f))), ui::to_imu32(t.text_secondary), fit_middle(friendly_path(p), w - ui_ctx_.px(58.0f)).c_str()); }
        if (clk) open_this = p;
        ImGui::PopID();
    }
    if (!open_this.empty()) open_project(open_this);
}

void Bench3dApp::draw_project_progress(float w) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const uint64_t el = now_ns() - std::min(now_ns(), launcher_.started_ns());
    const float rh = ui_ctx_.px(40.0f);
    for (int i = 0; i < kProjectSteps; ++i) {
        const ImVec2 p = ImGui::GetCursorScreenPos(), c = ui_ctx_.snap(ImVec2(p.x + ui_ctx_.px(12.0f), p.y + rh * 0.5f));
        const float rad = ui_ctx_.px(9.0f);
        const bool done = i < launcher_.step(), now = i == launcher_.step();
        if (done) {
            dl->AddCircleFilled(c, rad, ui::to_imu32(t.live), 24);
            ui::draw_vector_icon(dl, ui::IconId::Check, c, rad * 1.25f, ui::to_imu32(t.surface1));
        } else {
            dl->AddCircle(c, rad, ui::to_imu32(t.border_control), 24, ui_ctx_.stroke(ui_ctx_.px(1.5f)));
            if (now) {
                const float a0 = opts_.deterministic ? -1.5708f : static_cast<float>(static_cast<double>(el % 1'000'000'000ULL) * 1e-9 * 6.2831853);
                dl->PathArcTo(c, rad, a0, a0 + 1.9f, 16);
                dl->PathStroke(ui::to_imu32(t.accent_primary), 0, ui_ctx_.px(2.5f));
            }
        }
        {
            ui::ScopedFont sf(now ? ui_ctx_.semi() : fonts_.sans, ui_ctx_.font_px(15));
            const float ty = p.y + (rh - ImGui::GetTextLineHeight()) * 0.5f;
            dl->AddText(ui_ctx_.snap(ImVec2(p.x + ui_ctx_.px(34.0f), ty)), ui::to_imu32(now ? t.text_primary : t.text_secondary), project_step_label(i));
            if (now) {
                char s[24];
                std::snprintf(s, sizeof(s), "%llu s", opts_.deterministic ? 0ULL : static_cast<unsigned long long>(el / 1'000'000'000ULL));
                dl->AddText(ui_ctx_.snap(ImVec2(p.x + w - ImGui::CalcTextSize(s).x, ty)), ui::to_imu32(t.text_secondary), s);
            }
        }
        ImGui::Dummy(ImVec2(w, rh));
    }
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
    {
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(14));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "The first build of a design takes the longest. This board keeps working until the new one is ready, then its window takes over.");
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));
    if (ui::studio_button(ui_ctx_, "##HideBuild", {.label = "Keep working", .keycap = "Esc", .tone = ui::BtnTone::Raised, .height = 36.0f})) close_project_sheet();
    ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
    if (ui::studio_button(ui_ctx_, "##StopBuild", {.label = "Stop", .tone = ui::BtnTone::Raised, .height = 36.0f, .min_w = 84.0f})) { launcher_.dismiss(); external_dirty_ = true; }
}

void Bench3dApp::draw_project_problem(float w, float h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const ProjectProblem& p = (launcher_.phase() == ProjectLauncher::Phase::Failed) ? launcher_.problem() : project_problem_;
    {
        ui::ScopedFont sf(fonts_.sans, ui_ctx_.font_px(15));
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", p.hint.c_str());
        ImGui::PopTextWrapPos();
    }
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(6.0f)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, ui::to_imvec4(t.surface_well));
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, ui_ctx_.px(8.0f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)));
    ImGui::SetNextWindowSizeConstraints(ImVec2(w, 0.0f), ImVec2(w, h));
    if (ImGui::BeginChild("##ProblemDetails", ImVec2(w, 0.0f), ImGuiChildFlags_AlwaysUseWindowPadding | ImGuiChildFlags_AutoResizeY)) {
        ui::ScopedFont sf(fonts_.mono, ui_ctx_.font_mono_px(13));
        ImGui::PushTextWrapPos(0.0f); ImGui::TextUnformatted(p.details.c_str()); ImGui::PopTextWrapPos();
    }
    ImGui::EndChild();
    ImGui::PopStyleVar(2); ImGui::PopStyleColor();
    ImGui::Dummy(ImVec2(0, ui_ctx_.px(8.0f)));

    const std::string details = p.details;
    if (launcher_.phase() == ProjectLauncher::Phase::Failed) {
        if (ui::studio_button(ui_ctx_, "##BuildAgain", {.label = "Build again", .icon = ui::IconId::Reset, .tone = ui::BtnTone::Accent, .height = 38.0f})) {
            if (last_project_try_ == opts_.project_path) rebuild_project();
            else open_project(std::filesystem::path(last_project_try_));
            return;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
        if (ui::studio_button(ui_ctx_, "##CopyProblem", {.label = "Copy details", .tone = ui::BtnTone::Raised, .height = 38.0f})) {
            ImGui::SetClipboardText(details.c_str()); show_toast("Details copied");
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
    }
    if (ui::studio_button(ui_ctx_, "##PickOther", {.label = "Choose another project", .tone = ui::BtnTone::Raised, .height = 38.0f})) {
        launcher_.dismiss(); project_problem_ = {}; external_dirty_ = true;
    }
}

void Bench3dApp::draw_project_sheet(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    const float margin = ui_ctx_.px(24.0f), card_w = std::min(ui_ctx_.px(640.0f), win_w - margin * 2.0f);
    const float pad = ui_ctx_.px(28.0f), max_h = win_h - margin * 2.0f;
    bool close = false, outside = false;
    {
        ui::ScopedWindow win("##ProjectSheet", ImVec2(0, 0), ImVec2(win_w, win_h),
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse,
            ImVec2(0, 0), 0.0f, 0.0f, ColorRgba(0, 0, 0, t.is_dark ? 0.50f : 0.30f));
        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float card_h = std::clamp(project_card_h_, ui_ctx_.px(160.0f), max_h);
        const ImVec2 c0 = ui_ctx_.snap(ImVec2((win_w - card_w) * 0.5f, std::max(margin, (win_h - card_h) * 0.42f)));
        const ImVec2 c1(c0.x + card_w, c0.y + card_h);
        const float rnd = ui_ctx_.px(14.0f);
        ui::draw_soft_shadow(dl, c0, c1, rnd, t.shadow_color, ui_ctx_.px(24.0f), ui_ctx_.px(6.0f));
        dl->AddRectFilled(c0, c1, ui::to_imu32(t.surface1), rnd);
        dl->AddRect(c0, c1, ui::to_imu32(t.border), rnd, 0, 1.0f);

        ImGui::SetCursorScreenPos(c0);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, ui_ctx_.px(24.0f)));
        ImGui::BeginChild("##ProjectCard", ImVec2(card_w, card_h), ImGuiChildFlags_AlwaysUseWindowPadding, ImGuiWindowFlags_NoBackground);
        ImGui::PopStyleVar();
        const float w = card_w - pad * 2.0f;
        const bool working = launcher_.phase() == ProjectLauncher::Phase::Working || launcher_.phase() == ProjectLauncher::Phase::Ready;
        const bool failed = launcher_.phase() == ProjectLauncher::Phase::Failed;
        const bool problem = failed || !project_problem_.headline.empty();
        const std::string title = working ? ("Opening " + launcher_.source().name)
                                : problem ? (failed ? launcher_.problem().headline : project_problem_.headline) : std::string("Open a project");
        const ImVec2 tp = ImGui::GetCursorScreenPos();
        const float csz = ui_ctx_.px(32.0f);
        {
            ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(20));
            ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w - csz - ui_ctx_.px(12.0f));
            ImGui::TextColored(ui::to_imvec4(problem && !working ? t.fault : t.text_primary), "%s", title.c_str());
            ImGui::PopTextWrapPos();
        }
        const float after_y = ImGui::GetCursorPosY();
        ImGui::SetCursorScreenPos(ImVec2(tp.x + w - csz, tp.y - ui_ctx_.px(4.0f)));
        close = ui::ghost_icon_button(ui_ctx_, "##CloseProject", ui::IconId::Close, "Close", "Esc", 32.0f);
        ImGui::SetCursorPosY(after_y + ui_ctx_.px(10.0f));

        if (working) draw_project_progress(w);
        else if (problem) draw_project_problem(w, std::max(ui_ctx_.px(120.0f), max_h - ui_ctx_.px(260.0f)));
        else draw_project_chooser(w);

        const float ch = ImGui::GetCursorPosY() + ui_ctx_.px(18.0f);
        if (std::abs(ch - project_card_h_) > 0.5f) { project_card_h_ = ch; external_dirty_ = true; }
        ImGui::EndChild();

        const ImVec2 m = ImGui::GetIO().MousePos;
        outside = !(m.x >= c0.x && m.y >= c0.y && m.x < c1.x && m.y < c1.y) &&
                  ImGui::IsMouseClicked(ImGuiMouseButton_Left) && ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows);
    }
    if (close || outside) close_project_sheet();
}

void Bench3dApp::draw_drop_target(float win_w, float win_h) {
    const ThemeTokens& t = *ui_ctx_.theme;
    ImGui::SetNextWindowFocus();
    ui::ScopedWindow win("##DropTarget", ImVec2(0, 0), ImVec2(win_w, win_h),
        ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoNav, ImVec2(0, 0), 0.0f, 0.0f, t.chrome.with_alpha(0.86f));
    ImDrawList* dl = ImGui::GetWindowDrawList();
    const float m = ui_ctx_.px(20.0f);
    dl->AddRect(ImVec2(m, m), ImVec2(win_w - m, win_h - m), ui::to_imu32(t.accent_primary), ui_ctx_.px(16.0f), 0, ui_ctx_.px(3.0f));
    ui::ScopedFont sf(ui_ctx_.semi(), ui_ctx_.font_px(26));
    const char* msg = "Drop to open on the board";
    const ImVec2 sz = ImGui::CalcTextSize(msg);
    dl->AddText(ui_ctx_.snap(ImVec2((win_w - sz.x) * 0.5f, (win_h - sz.y) * 0.5f)), ui::to_imu32(t.text_primary), msg);
}

} // namespace vzlab::bench3d_app

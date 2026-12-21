#pragma once

// User preferences of the 3D studio (pure, SDL/ImGui-free so it is unit tested headlessly).
//
// The private state file ($XDG_STATE_HOME/vzlab/studio.state) is a tiny line-based record:
//
//   version=1
//   text=75..200       text size in percent (Ctrl + / Ctrl -)
//   theme=dark|light
//   rig=0..2           lighting rig
//   recent=PATH        most recently opened project first (one line per project)
//
// Unknown or malformed lines are ignored so older and newer builds can share the file.

#include "bench/3d/display_metrics.hpp"
#include "bench/3d/theme.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr std::size_t kMaxRecentProjects = 6u;
// The state file reader rejects anything above 4 KiB, so the writer stays well below it.
inline constexpr std::size_t kMaxSettingsBytes = 4000u;
inline constexpr std::size_t kMaxRecentPathBytes = 3900u; // one such entry and the header still fit

struct StudioSettings {
    float text_zoom{1.0f};
    ThemeId theme{ThemeId::ObsidianStudio};
    LightingRig rig{LightingRig::Studio};
    std::vector<std::string> recent_projects{};

    // Moves `path` to the front of the recent list. Paths that cannot be stored are ignored.
    void note_project(std::string_view path) {
        if (path.empty() || path.size() > kMaxRecentPathBytes || path.find_first_of("\r\n") != std::string_view::npos ||
            path.find('\0') != std::string_view::npos) {
            return;
        }
        std::erase(recent_projects, path);
        recent_projects.insert(recent_projects.begin(), std::string(path));
        if (recent_projects.size() > kMaxRecentProjects) {
            recent_projects.resize(kMaxRecentProjects);
        }
    }

    bool operator==(const StudioSettings&) const = default;
};

inline StudioSettings parse_studio_settings(std::string_view text) {
    StudioSettings s{};
    while (!text.empty()) {
        const std::size_t eol = text.find('\n');
        std::string_view line = text.substr(0u, eol);
        text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1u);
        if (line.ends_with('\r')) {
            line.remove_suffix(1u);
        }
        if (line.starts_with("text=")) {
            line.remove_prefix(5u);
            int pct = 0;
            const auto [end, ec] = std::from_chars(line.data(), line.data() + line.size(), pct);
            if (ec == std::errc{} && end == line.data() + line.size()) {
                s.text_zoom = std::clamp(static_cast<float>(pct) / 100.0f, kMinUserZoom, kMaxUserZoom);
            }
        } else if (line == "theme=light") {
            s.theme = ThemeId::PrecisionLab;
        } else if (line == "theme=dark") {
            s.theme = ThemeId::ObsidianStudio;
        } else if (line.size() == 5u && line.starts_with("rig=") && line[4] >= '0' && line[4] <= '2') {
            s.rig = static_cast<LightingRig>(line[4] - '0');
        } else if (line.starts_with("recent=") && line.size() > 7u &&
                   s.recent_projects.size() < kMaxRecentProjects) {
            const std::string_view path = line.substr(7u);
            if (std::find(s.recent_projects.begin(), s.recent_projects.end(), path) == s.recent_projects.end()) {
                s.recent_projects.emplace_back(path);
            }
        }
    }
    return s;
}

inline std::string serialize_studio_settings(const StudioSettings& s) {
    std::string out = "version=1\n";
    out += "text=" + std::to_string(static_cast<int>(std::lround(s.text_zoom * 100.0f))) + "\n";
    out += s.theme == ThemeId::PrecisionLab ? "theme=light\n" : "theme=dark\n";
    out += "rig=" + std::to_string(static_cast<int>(s.rig)) + "\n";
    for (const std::string& p : s.recent_projects) {
        if (out.size() + p.size() + 8u > kMaxSettingsBytes) {
            continue; // a shorter, older one may still fit
        }
        out += "recent=" + p + "\n";
    }
    return out;
}

} // namespace vzlab::bench::d3d

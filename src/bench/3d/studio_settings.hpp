#pragma once

#include "bench/3d/display_metrics.hpp"
#include "bench/3d/theme.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr std::size_t kMaxRecentProjects = 6u;
inline constexpr std::size_t kMaxSettingsBytes = 4000u;
inline constexpr std::size_t kMaxRecentPathBytes = 3900u;

struct StudioSettings {
    float text_zoom{1.0f};
    ThemeId theme{ThemeId::ObsidianStudio};
    LightingRig rig{LightingRig::Studio};
    std::vector<std::string> recent_projects{};

    void note_project(std::string_view path);
    bool operator==(const StudioSettings&) const = default;
};

StudioSettings parse_studio_settings(std::string_view text);
std::string serialize_studio_settings(const StudioSettings& s);

} // namespace vzlab::bench::d3d

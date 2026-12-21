#pragma once
#include <filesystem>

// Paths to runtime files are compiled in, which ties a build to its checkout. A portable build
// (VZLAB_PORTABLE, used for the download) keeps the same folder layout but may be unpacked
// anywhere: there, compiled paths are moved from the build machine's checkout to this program's.
namespace vzlab {

// Moves `built` from below `built_root` to below `actual_root`; other paths stay as they are.
inline std::filesystem::path relocate_path(
    const std::filesystem::path& built, const std::filesystem::path& built_root,
    const std::filesystem::path& actual_root) {
    const auto below = built.lexically_relative(built_root);
    if (below.empty() || *below.begin() == "..") {
        return built;
    }
    return below == "." ? actual_root : actual_root / below;
}

inline std::filesystem::path installed_path(const std::filesystem::path& built) {
#ifdef VZLAB_PORTABLE_ROOT
    static const std::filesystem::path root =
        (std::filesystem::read_symlink("/proc/self/exe").parent_path() / VZLAB_PORTABLE_UP).lexically_normal();
    return relocate_path(built, VZLAB_PORTABLE_ROOT, root);
#else
    return built;
#endif
}

} // namespace vzlab

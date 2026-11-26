#include "bench/3d/board_model.hpp"
#include "bench/3d/control_client.hpp"
#include "bench/3d/gl_renderer.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/png_writer.hpp"
#include "bench/3d/probe_mask_sync.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/3d/workspace3d.hpp"
#include "bench/controls.hpp"
#include "bench/pmod_widgets.hpp"
#include "bench/waveform.hpp"
#include "bench/workspace.hpp"
#include "ipc/transport.hpp"
#include "trace/analyzer.hpp"
#include "trace/decoder.hpp"
#include "ui_widgets.hpp"

#include <SDL3/SDL.h>
#include "imgui.h"
#include "imgui_impl_opengl3.h"
#include "imgui_impl_sdl3.h"
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
#include "imgui_freetype.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <deque>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <signal.h>
#include <string>
#include <stdexcept>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace {

using namespace vzlab;
using namespace vzlab::ipc;
using namespace vzlab::bench::d3d;

constexpr const char* kCanonicalNetItems[] = {
    "clk", "reset_n", "rom_data", "external_ff", "stimulus",
    "pull_low", "sda", "addr", "comb", "captured",
    "i2c_scl", "i2c_sda", "irq", "sync_count", "skew_clk",
    "loop", "SW[7:0]", "BTN[4:0]", "LD[7:0]", "seg_lo",
    "seg_hi", "spi_sclk", "spi_cs_n", "spi_mosi",
    "spi_miso", "spi_reset_n", "i2c_reset_n",
    "JA1", "JA2", "JA3", "JA4", "JA7", "JA8", "JA9", "JA10",
    "JB1", "JB2", "JB3", "JB4", "JB7", "JB8", "JB9", "JB10",
    "JC1", "JC2", "JC3", "JC4", "JC7", "JC8", "JC9", "JC10",
    "JD1", "JD2", "JD3", "JD4", "JD7", "JD8", "JD9", "JD10"
};
static_assert(IM_ARRAYSIZE(kCanonicalNetItems) == 59, "all 59 canonical nets selectable");

struct PmodPinMeta {
    uint32_t net_id;
    const char* name;
    const char* header;
    uint8_t pin_number;
    const char* ball;
    const char* role;
};

constexpr std::array<PmodPinMeta, 32> kPmodPinMeta{{
    // JA (Nets 27..34): LD0..LD7 (PL Out)
    {27u, "JA1",  "JA",  1u, "Y11",  "LD0 (PL Out)"},
    {28u, "JA2",  "JA",  2u, "AA11", "LD1 (PL Out)"},
    {29u, "JA3",  "JA",  3u, "Y10",  "LD2 (PL Out)"},
    {30u, "JA4",  "JA",  4u, "AA9",  "LD3 (PL Out)"},
    {31u, "JA7",  "JA",  7u, "AB11", "LD4 (PL Out)"},
    {32u, "JA8",  "JA",  8u, "AB10", "LD5 (PL Out)"},
    {33u, "JA9",  "JA",  9u, "AB9",  "LD6 (PL Out)"},
    {34u, "JA10", "JA", 10u, "AA8",  "LD7 (PL Out)"},
    // JB (Nets 35..42): SPI + BTN0..3
    {35u, "JB1",  "JB",  1u, "W12",  "SPI_CS_N"},
    {36u, "JB2",  "JB",  2u, "W11",  "SPI_MOSI"},
    {37u, "JB3",  "JB",  3u, "V10",  "SPI_MISO"},
    {38u, "JB4",  "JB",  4u, "W8",   "SPI_SCLK"},
    {39u, "JB7",  "JB",  7u, "V12",  "BTN0 (BTNC)"},
    {40u, "JB8",  "JB",  8u, "W10",  "BTN1 (BTND)"},
    {41u, "JB9",  "JB",  9u, "V9",   "BTN2 (BTNL)"},
    {42u, "JB10", "JB", 10u, "V8",   "BTN3 (BTNR)"},
    // JC (Nets 43..50): I2C_SCL/SDA (OD) + GPIO/Hi-Z (ZedBoard Rev D.2 ballout)
    {43u, "JC1",  "JC",  1u, "AB7",  "I2C_SCL (OD)"},
    {44u, "JC2",  "JC",  2u, "AB6",  "I2C_SDA (OD)"},
    {45u, "JC3",  "JC",  3u, "AA4",  "GPIO / Hi-Z"},
    {46u, "JC4",  "JC",  4u, "Y4",   "GPIO / Hi-Z"},
    {47u, "JC7",  "JC",  7u, "R6",   "GPIO / Hi-Z"},
    {48u, "JC8",  "JC",  8u, "T6",   "GPIO / Hi-Z"},
    {49u, "JC9",  "JC",  9u, "U4",   "GPIO / Hi-Z"},
    {50u, "JC10", "JC", 10u, "T4",   "GPIO / Hi-Z"},
    // JD (Nets 51..58): GPIO/Hi-Z
    {51u, "JD1",  "JD",  1u, "V7",   "GPIO / Hi-Z"},
    {52u, "JD2",  "JD",  2u, "W7",   "GPIO / Hi-Z"},
    {53u, "JD3",  "JD",  3u, "V5",   "GPIO / Hi-Z"},
    {54u, "JD4",  "JD",  4u, "V4",   "GPIO / Hi-Z"},
    {55u, "JD7",  "JD",  7u, "W6",   "GPIO / Hi-Z"},
    {56u, "JD8",  "JD",  8u, "W5",   "GPIO / Hi-Z"},
    {57u, "JD9",  "JD",  9u, "U6",   "GPIO / Hi-Z"},
    {58u, "JD10", "JD", 10u, "U5",   "GPIO / Hi-Z"},
}};

constexpr const PmodPinMeta* find_pmod_pin_meta(uint32_t net_id) noexcept {
    if (net_id < ipc::kPmodBaseNetId || net_id >= ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
        return nullptr;
    }
    return &kPmodPinMeta[net_id - ipc::kPmodBaseNetId];
}

constexpr const char* pmod_level_label(uint8_t level) noexcept {
    switch (level) {
    case ipc::PmodPinLevel::kLow:  return "LOW";
    case ipc::PmodPinLevel::kHigh: return "HIGH";
    case ipc::PmodPinLevel::kX:    return "X";
    case ipc::PmodPinLevel::kZ:    return "Z";
    default:                       return "?";
    }
}

constexpr const char* pmod_level_short(uint8_t level) noexcept {
    switch (level) {
    case ipc::PmodPinLevel::kLow:  return "0";
    case ipc::PmodPinLevel::kHigh: return "1";
    case ipc::PmodPinLevel::kX:    return "X";
    case ipc::PmodPinLevel::kZ:    return "Z";
    default:                       return "?";
    }
}

constexpr const char* pmod_dir_label(uint8_t dir) noexcept {
    switch (dir) {
    case ipc::PmodPinDir::kHiZ:      return "Hi-Z";
    case ipc::PmodPinDir::kOutput:   return "Out";
    case ipc::PmodPinDir::kOpenDrain:return "OD";
    case ipc::PmodPinDir::kConflict: return "Conflict";
    default:                         return "?";
    }
}

constexpr const char* pmod_fault_label(uint8_t fault) noexcept {
    switch (fault) {
    case ipc::PmodPinFault::kNone:   return "NONE";
    case ipc::PmodPinFault::kStuck0: return "STUCK-0";
    case ipc::PmodPinFault::kStuck1: return "STUCK-1";
    case ipc::PmodPinFault::kOpen:   return "OPEN-Z";
    case ipc::PmodPinFault::kStuckX: return "STUCK-X";
    case ipc::PmodPinFault::kInvert: return "INVERT";
    default:                         return "FAULT";
    }
}

constexpr uint8_t pmod_pin_fault_from_kind(FaultKind kind) noexcept {
    switch (kind) {
    case FaultKind::none:    return ipc::PmodPinFault::kNone;
    case FaultKind::stuck_0: return ipc::PmodPinFault::kStuck0;
    case FaultKind::stuck_1: return ipc::PmodPinFault::kStuck1;
    case FaultKind::open_z:  return ipc::PmodPinFault::kOpen;
    case FaultKind::force_x: return ipc::PmodPinFault::kStuckX;
    case FaultKind::invert:  return ipc::PmodPinFault::kInvert;
    }
    return ipc::PmodPinFault::kNone;
}

struct StudioFonts {
    ImFont* sans{nullptr};
    ImFont* semibold{nullptr};
    ImFont* mono{nullptr};
    ImFont* mono_bold{nullptr};
    const char* backend{"builtin"};
};

StudioFonts load_studio_fonts(float dpi_scale, bool builtin_font) {
    ImGuiIO& io = ImGui::GetIO();
    const float scale = std::clamp(dpi_scale, 0.75f, 3.0f);
    const float base_px = std::round(13.0f * scale);
    StudioFonts out{};

    if (!builtin_font) {
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
        io.Fonts->SetFontLoader(ImGuiFreeType::GetFontLoader());
        io.Fonts->FontLoaderFlags = ImGuiFreeTypeLoaderFlags_LightHinting;
#endif
        constexpr std::array<const char*, 4> kSansPaths{
            "/usr/share/fonts/open-sans/OpenSans-Regular.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Regular.ttf",
            ".deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9/misc/fonts/Roboto-Medium.ttf",
        };
        constexpr std::array<const char*, 4> kSemiboldPaths{
            "/usr/share/fonts/open-sans/OpenSans-Semibold.ttf",
            "/usr/share/fonts/open-sans/OpenSans-Bold.ttf",
            "/usr/share/fonts/liberation-sans-fonts/LiberationSans-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationSans-Bold.ttf",
        };
        constexpr std::array<const char*, 4> kMonoPaths{
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Regular.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Regular.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Regular.ttf",
            ".deps/src/imgui-6ded5230d043aa32c755e65c910c2af5002fb9f9/misc/fonts/Cousine-Regular.ttf",
        };
        constexpr std::array<const char*, 3> kMonoBoldPaths{
            "/usr/share/fonts/adwaita-mono-fonts/AdwaitaMono-Bold.ttf",
            "/usr/share/fonts/liberation-mono-fonts/LiberationMono-Bold.ttf",
            "/usr/share/fonts/truetype/liberation/LiberationMono-Bold.ttf",
        };

        auto make_font_cfg = []() {
            ImFontConfig cfg{};
            cfg.OversampleH = 2;
            cfg.OversampleV = 1;
            cfg.PixelSnapH = true;
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
            cfg.RasterizerMultiply = 1.0f;
#else
            cfg.RasterizerMultiply = 1.08f;
#endif
            return cfg;
        };

        auto load_first = [&](const auto& paths, float sz) -> ImFont* {
            for (const char* path : paths) {
                std::error_code ec;
                if (std::filesystem::exists(path, ec)) {
                    ImFontConfig cfg = make_font_cfg();
                    if (ImFont* f = io.Fonts->AddFontFromFileTTF(path, sz, &cfg)) {
                        return f;
                    }
                }
            }
            return nullptr;
        };

        out.sans = load_first(kSansPaths, base_px);
        out.semibold = load_first(kSemiboldPaths, base_px);
        out.mono = load_first(kMonoPaths, base_px);
        out.mono_bold = load_first(kMonoBoldPaths, base_px);
        if (out.sans != nullptr) {
            if (out.semibold == nullptr) out.semibold = out.sans;
            if (out.mono == nullptr) out.mono = out.sans;
            if (out.mono_bold == nullptr) out.mono_bold = out.mono;
#ifdef VZLAB_BENCH3D_HAS_FREETYPE
            out.backend = "freetype-light";
#else
            out.backend = "stb_truetype";
#endif
            return out;
        }
    }

    ImFontConfig cfg{};
    cfg.SizePixels = base_px;
    cfg.OversampleH = 2;
    cfg.OversampleV = 1;
    cfg.PixelSnapH = true;
    ImFont* def = io.Fonts->AddFontDefault(&cfg);
    out.sans = def;
    out.semibold = def;
    out.mono = def;
    out.mono_bold = def;
    out.backend = "builtin";
    return out;
}

std::optional<int> fuzzy_match_score(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty()) {
        return 0;
    }
    int score = 0;
    std::size_t qi = 0u;
    std::size_t last_match = std::string_view::npos;
    for (std::size_t i = 0u; i < hay.size() && qi < needle.size(); ++i) {
        const auto a = static_cast<unsigned char>(hay[i]);
        const auto b = static_cast<unsigned char>(needle[qi]);
        if (std::tolower(a) == std::tolower(b)) {
            int pts = 10;
            if (i == 0u) {
                pts += 22;
            } else {
                const char prev = hay[i - 1u];
                if (prev == ' ' || prev == ':' || prev == '/' || prev == '-' || prev == '(' || prev == '_') {
                    pts += 16;
                }
            }
            if (last_match != std::string_view::npos && i == last_match + 1u) {
                pts += 14;
            }
            if (last_match != std::string_view::npos && i > last_match + 1u) {
                pts -= static_cast<int>(std::min<std::size_t>(i - last_match - 1u, 6u));
            }
            score += pts;
            last_match = i;
            ++qi;
        }
    }
    if (qi < needle.size()) {
        return std::nullopt;
    }
    score -= static_cast<int>(hay.size() / 4u);
    return score;
}

std::string format_time_ps(uint64_t ps) {
    char buf[40];
    if (ps == 0ULL) {
        return "0 \xC2\xB5s";
    }
    auto fmt_clean = [&](double v, const char* unit) -> std::string {
        const double rounded = std::round(v);
        if (std::abs(v - rounded) < 1e-4) {
            std::snprintf(buf, sizeof(buf), "%.0f %s", rounded, unit);
        } else if (std::abs(v * 10.0 - std::round(v * 10.0)) < 1e-3 || v >= 100.0) {
            std::snprintf(buf, sizeof(buf), "%.1f %s", v, unit);
        } else {
            std::snprintf(buf, sizeof(buf), "%.2f %s", v, unit);
        }
        return buf;
    };
    if (ps >= 1'000'000'000'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-12, "s");
    }
    if (ps >= 1'000'000'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-9, "ms");
    }
    if (ps >= 1'000'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-6, "\xC2\xB5s");
    }
    if (ps >= 1'000ULL) {
        return fmt_clean(static_cast<double>(ps) * 1e-3, "ns");
    }
    std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    return buf;
}

std::string format_clock_ps(uint64_t ps) {
    char buf[40];
    if (ps >= 1'000'000'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.3f s", static_cast<double>(ps) * 1e-12);
    } else if (ps >= 1'000'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.3f ms", static_cast<double>(ps) * 1e-9);
    } else if (ps >= 1'000'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.3f \xC2\xB5s", static_cast<double>(ps) * 1e-6);
    } else if (ps >= 1'000ULL) {
        std::snprintf(buf, sizeof(buf), "%.1f ns", static_cast<double>(ps) * 1e-3);
    } else if (ps > 0ULL) {
        std::snprintf(buf, sizeof(buf), "%llu ps", static_cast<unsigned long long>(ps));
    } else {
        std::snprintf(buf, sizeof(buf), "0.000 \xC2\xB5s");
    }
    return buf;
}

uint64_t compute_nice_tick_step(uint64_t span_ps, float wave_w, float target_px_per_tick) noexcept {
    if (span_ps == 0ULL || wave_w <= 1.0f) {
        return 1000ULL;
    }
    const double approx_ticks = std::max(2.0, static_cast<double>(wave_w / std::max(40.0f, target_px_per_tick)));
    const double raw_step = static_cast<double>(span_ps) / approx_ticks;
    if (raw_step <= 1.0) {
        return 1ULL;
    }
    const double exp10 = std::pow(10.0, std::floor(std::log10(raw_step)));
    const double frac = raw_step / exp10;
    double nice = 1.0;
    if (frac <= 1.5) {
        nice = 1.0;
    } else if (frac <= 3.5) {
        nice = 2.0;
    } else if (frac <= 7.5) {
        nice = 5.0;
    } else {
        nice = 10.0;
    }
    const double step_d = nice * exp10;
    if (!std::isfinite(step_d) || step_d <= 1.0) {
        return 1ULL;
    }
    if (step_d >= static_cast<double>(std::numeric_limits<int64_t>::max() / 2LL)) {
        return std::max<uint64_t>(1ULL, span_ps / 4ULL);
    }
    return std::max<uint64_t>(1ULL, static_cast<uint64_t>(std::llround(step_d)));
}

bool is_actionable_hover(const std::optional<PickHit>& hit) noexcept {
    if (!hit.has_value()) {
        return false;
    }
    if (hit->kind == PickHit::Kind::PmodPin || hit->kind == PickHit::Kind::PmodCard) {
        return true;
    }
    const PartSpec* part = find_part_by_id(hit->id);
    if (part == nullptr) {
        return false;
    }
    return (part->kind == PartKind::SlideSwitch && part->interactive) ||
           part->kind == PartKind::TactButton ||
           part->kind == PartKind::OledModule;
}

std::string json_escape(std::string_view s) {
    std::string out;
    out.reserve(s.size() + 8u);
    for (unsigned char c : s) {
        switch (c) {
        case '"':  out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20u) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
                out += buf;
            } else {
                out.push_back(static_cast<char>(c));
            }
            break;
        }
    }
    return out;
}

bool write_all_fd(int fd, const void* buf, std::size_t len) noexcept {
    const auto* ptr = static_cast<const uint8_t*>(buf);
    std::size_t rem = len;
    while (rem > 0u) {
        const ssize_t n = ::write(fd, ptr, rem);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            return false;
        }
        ptr += static_cast<std::size_t>(n);
        rem -= static_cast<std::size_t>(n);
    }
    return true;
}

bool write_ppm_fd(
    int fd,
    uint32_t w,
    uint32_t h,
    const std::vector<uint8_t>& rgba) {
    if (fd < 0) {
        return false;
    }
    if (w == 0u || h == 0u) {
        (void)::close(fd);
        return false;
    }
    const std::size_t pixels = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
    if (pixels / static_cast<std::size_t>(w) != static_cast<std::size_t>(h) ||
        pixels > (std::numeric_limits<std::size_t>::max() / 4u) ||
        rgba.size() < pixels * 4u) {
        (void)::close(fd);
        return false;
    }
    char header[64];
    const int hdr_len = std::snprintf(header, sizeof(header), "P6\n%u %u\n255\n", w, h);
    bool ok = (hdr_len > 0 && static_cast<std::size_t>(hdr_len) < sizeof(header)) &&
              write_all_fd(fd, header, static_cast<std::size_t>(hdr_len));
    if (ok) {
        std::vector<uint8_t> rgb(static_cast<std::size_t>(w) * 3u);
        for (uint32_t y = 0u; y < h && ok; ++y) {
            for (uint32_t x = 0u; x < w; ++x) {
                const std::size_t s = (static_cast<std::size_t>(y) * w + x) * 4u;
                rgb[x * 3u + 0u] = rgba[s + 0u];
                rgb[x * 3u + 1u] = rgba[s + 1u];
                rgb[x * 3u + 2u] = rgba[s + 2u];
            }
            ok = write_all_fd(fd, rgb.data(), rgb.size());
        }
    }
    const bool closed_ok = (::close(fd) == 0);
    return ok && closed_ok;
}

std::optional<std::filesystem::path> ensure_private_screenshot_dir() {
    std::filesystem::path base;
    if (const char* xdg = std::getenv("XDG_CACHE_HOME"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path p(xdg);
        if (p.is_absolute()) {
            base = p / "vzlab" / "screenshots";
        }
    }
    if (base.empty()) {
        if (const char* home = std::getenv("HOME"); home != nullptr && home[0] != '\0') {
            const std::filesystem::path p(home);
            if (p.is_absolute()) {
                base = p / ".cache" / "vzlab" / "screenshots";
            }
        }
    }
    if (base.empty()) {
        return std::nullopt;
    }
    std::error_code ec;
    std::filesystem::create_directories(base, ec);
    if (ec) {
        return std::nullopt;
    }
    (void)::chmod(base.c_str(), 0700);
    struct stat st{};
    if (::lstat(base.c_str(), &st) != 0 ||
        !S_ISDIR(st.st_mode) ||
        st.st_uid != ::geteuid() ||
        (st.st_mode & 0077u) != 0u) {
        return std::nullopt;
    }
    return base;
}

bool verify_trusted_socket_path(const std::filesystem::path& sock_path, std::string& reason) {
    if (sock_path.empty()) {
        reason = "empty socket path";
        return false;
    }
    const uid_t self_uid = ::geteuid();
    struct stat lst{};
    if (::lstat(sock_path.c_str(), &lst) != 0) {
        reason = "socket does not exist or cannot be lstat'd";
        return false;
    }
    if (!S_ISSOCK(lst.st_mode)) {
        reason = "path is not a Unix domain socket";
        return false;
    }
    if (lst.st_uid != self_uid) {
        reason = "socket is not owned by current user";
        return false;
    }
    std::filesystem::path parent = sock_path.parent_path();
    if (parent.empty()) {
        parent = ".";
    }
    struct stat pst{};
    if (::stat(parent.c_str(), &pst) != 0) {
        reason = "socket parent directory cannot be stat'd";
        return false;
    }
    if (!S_ISDIR(pst.st_mode)) {
        reason = "socket parent is not a directory";
        return false;
    }
    const bool owner_private_dir = (pst.st_uid == self_uid) && ((pst.st_mode & 0022u) == 0u);
    const bool sticky_root_dir = (pst.st_uid == 0u) && ((pst.st_mode & S_ISVTX) != 0u);
    if (!owner_private_dir && !sticky_root_dir) {
        reason = "socket parent directory has unsafe ownership or permissions";
        return false;
    }
    return true;
}

std::filesystem::path default_socket_path() {
    const uid_t uid = ::geteuid();
    const std::string sock_name = "vzlab-" + std::to_string(uid) + ".sock";
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path xdg_dir(xdg);
        if (xdg_dir.is_absolute()) {
            struct stat st{};
            if (::lstat(xdg_dir.c_str(), &st) == 0 &&
                S_ISDIR(st.st_mode) &&
                st.st_uid == uid &&
                (st.st_mode & 0077u) == 0u) {
                const std::filesystem::path xdg_sock = xdg_dir / sock_name;
                std::string reason;
                if (verify_trusted_socket_path(xdg_sock, reason)) {
                    return xdg_sock;
                }
            }
        }
    }
    return std::filesystem::path("/tmp") / sock_name;
}

bool write_ppm_from_rgba(
    const std::filesystem::path& path,
    uint32_t w,
    uint32_t h,
    const std::vector<uint8_t>& rgba) {
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, 0600);
    if (fd < 0) {
        return false;
    }
    return write_ppm_fd(fd, w, h, rgba);
}

class Bench3dApp {
public:
    struct Options {
        std::filesystem::path socket_path{};
        bool socket_explicit{false};
        bool demo_mode{false};
        bool force_software{false};
        int window_width{1440};
        int window_height{900};
        CameraPreset initial_preset{CameraPreset::IsometricDesk};
        bool initial_ortho{false};
        ThemeId initial_theme{ThemeId::ObsidianStudio};
        LightingRig initial_rig{LightingRig::Studio};
        bool builtin_font{false};
        bool deterministic{false};
        std::optional<uint32_t> hover_part_id{};
        std::vector<uint32_t> initial_probe_nets{};
        int initial_pmod_oled_port{-1};
        int initial_pmod_acl_port{-1};
        float initial_acl_pitch_deg{0.0f};
        float initial_acl_roll_deg{0.0f};
        std::filesystem::path smoke_out{};
        std::filesystem::path window_out{};
        std::filesystem::path screenshot_out{};
    };

    explicit Bench3dApp(Options opts)
        : opts_(std::move(opts))
        , renderer_(opts_.force_software)
        , active_theme_(opts_.initial_theme)
        , active_rig_(opts_.initial_rig) {
        if (opts_.smoke_out.empty() && opts_.window_out.empty() && opts_.screenshot_out.empty() &&
            !opts_.socket_explicit && !opts_.demo_mode) {
            std::string reason;
            if (!verify_trusted_socket_path(opts_.socket_path, reason)) {
                opts_.demo_mode = true;
            }
        }
        scene_.camera().apply_preset(opts_.initial_preset, true);
        scene_.camera().ortho_mode = opts_.initial_ortho;
        active_preset_ = static_cast<int>(opts_.initial_preset);

        oled_.load_demo_pattern();
        pmod_oled_demo_.load_demo_pattern();
        pmod_cards_.oled_port = opts_.initial_pmod_oled_port;
        pmod_cards_.acl_port = opts_.initial_pmod_acl_port;
        pmod_cards_.acl_pitch_deg = std::clamp(opts_.initial_acl_pitch_deg, -85.0f, 85.0f);
        pmod_cards_.acl_roll_deg = std::clamp(opts_.initial_acl_roll_deg, -85.0f, 85.0f);
        sync_demo_acl_from_state();
        pmod_card_tracker_.reset();
        cli_requested_pmod_cards_ =
            (opts_.initial_pmod_oled_port >= 0) ||
            (opts_.initial_pmod_acl_port >= 0);
        pending_pmod_cards_sync_ = (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0);
        pmod_oled_tex_dirty_ = true;

        if (!opts_.smoke_out.empty() || !opts_.window_out.empty() || !opts_.screenshot_out.empty()) {
            demo_switches_ = 0xA5u;
            demo_press_count_ = 0u;
            demo_eth_link_ = true;
            demo_eth_act_ = true;
            demo_done_led_ = true;
            oled_.step_phosphor(0.05f);
        } else if (opts_.demo_mode) {
            demo_switches_ = 0x05u;
            demo_eth_link_ = true;
            demo_done_led_ = true;
            oled_.step_phosphor(0.05f);
        }

        seed_demo_waveform();
        for (const uint32_t nid : opts_.initial_probe_nets) {
            toggle_probe_net(nid, true, true);
        }
        if (opts_.hover_part_id.has_value()) {
            if (const PartSpec* p = find_part_by_id(*opts_.hover_part_id)) {
                scene_.set_hovered(PickHit{PickHit::Kind::Part, p->id, 0.0f, p->center_mm});
            }
        }
    }

    ~Bench3dApp() = default;

    void init_gl() {
        renderer_.init();
        renderer_.set_backdrop_theme(active_theme_, active_rig_);
    }

    void shutdown_gl() {
        renderer_.destroy();
    }

    GlRenderer& renderer() noexcept { return renderer_; }
    const GlRenderer& renderer() const noexcept { return renderer_; }
    ThemeId active_theme() const noexcept { return active_theme_; }
    bool live_cli_cards_satisfied(std::string* missing_reason = nullptr) const {
        if (!cli_requested_pmod_cards_) {
            return true;
        }
        if (!client_ || !client_->visual_attached()) {
            if (missing_reason != nullptr) {
                *missing_reason = "board visual channel not attached";
            }
            return false;
        }
        if (visual_expired_) {
            if (missing_reason != nullptr) {
                *missing_reason = "board visual channel expired";
            }
            return false;
        }
        if (!has_visual_state_) {
            if (missing_reason != nullptr) {
                *missing_reason = "no board visual snapshot received yet";
            }
            return false;
        }
        if (pending_pmod_cards_sync_ || has_pending_pmod_cards_command()) {
            if (missing_reason != nullptr) {
                *missing_reason = "Pmod card sync command still pending";
            }
            return false;
        }
        if (opts_.initial_pmod_oled_port >= 0) {
            const uint8_t want_oled = static_cast<uint8_t>(opts_.initial_pmod_oled_port);
            if (!has_live_pmod_oled_ || live_pmod_oled_port_ != want_oled) {
                if (missing_reason != nullptr) {
                    const int got_port = (live_pmod_oled_port_ <= 3u)
                        ? static_cast<int>(live_pmod_oled_port_)
                        : -1;
                    *missing_reason = "requested Pmod OLED on " +
                        std::string(pmod_port_name(opts_.initial_pmod_oled_port)) +
                        " not settled (has_live=" + (has_live_pmod_oled_ ? "true" : "false") +
                        ", live_port=" + std::string(pmod_port_name(got_port)) + ")";
                }
                return false;
            }
        }
        if (opts_.initial_pmod_acl_port >= 0) {
            const uint8_t want_acl = static_cast<uint8_t>(opts_.initial_pmod_acl_port);
            if (!has_live_pmod_acl_ ||
                live_pmod_acl_port_ != want_acl ||
                live_pmod_acl_.acl_port != want_acl) {
                if (missing_reason != nullptr) {
                    const int got_port = (live_pmod_acl_port_ <= 3u)
                        ? static_cast<int>(live_pmod_acl_port_)
                        : -1;
                    *missing_reason = "requested Pmod ACL on " +
                        std::string(pmod_port_name(opts_.initial_pmod_acl_port)) +
                        " not settled (has_live=" + (has_live_pmod_acl_ ? "true" : "false") +
                        ", live_port=" + std::string(pmod_port_name(got_port)) + ")";
                }
                return false;
            }
            const float clamped_pitch = std::clamp(opts_.initial_acl_pitch_deg, -85.0f, 85.0f);
            const float clamped_roll = std::clamp(opts_.initial_acl_roll_deg, -85.0f, 85.0f);
            const int want_pitch_cdeg = static_cast<int>(std::clamp(
                std::llround(static_cast<double>(clamped_pitch) * 100.0),
                -9000LL, 9000LL));
            const int want_roll_cdeg = static_cast<int>(std::clamp(
                std::llround(static_cast<double>(clamped_roll) * 100.0),
                -9000LL, 9000LL));
            if (std::abs(static_cast<int>(live_pmod_acl_.pitch_cdeg) - want_pitch_cdeg) > 2 ||
                std::abs(static_cast<int>(live_pmod_acl_.roll_cdeg) - want_roll_cdeg) > 2) {
                if (missing_reason != nullptr) {
                    *missing_reason = "requested Pmod ACL tilt not settled (actual pitch=" +
                        std::to_string(live_pmod_acl_.pitch_cdeg) + " cdeg, roll=" +
                        std::to_string(live_pmod_acl_.roll_cdeg) + " cdeg; expected pitch=" +
                        std::to_string(want_pitch_cdeg) + " cdeg, roll=" +
                        std::to_string(want_roll_cdeg) + " cdeg)";
                }
                return false;
            }
        }
        return true;
    }

    std::string describe_live_not_ready_reason() const {
        if (!client_) {
            return "not connected to worker (" + status_message_ + ")";
        }
        if (!live()) {
            return "worker session not live (" + status_message_ + ")";
        }
        if (cli_requested_pmod_cards_) {
            std::string missing;
            if (!live_cli_cards_satisfied(&missing)) {
                return missing;
            }
        }
        if (client_->visual_attached() && !visual_expired_ && !has_visual_state_) {
            return "board visual snapshot not received yet";
        }
        return "worker state not settled (" + status_message_ + ")";
    }

    bool is_live_ready() const {
        if (!live()) {
            return false;
        }
        if (cli_requested_pmod_cards_) {
            return live_cli_cards_satisfied(nullptr);
        }
        if (client_ && client_->visual_attached() && !visual_expired_) {
            if (!has_visual_state_) {
                if (!visual_attach_wait_since_.has_value()) {
                    return false;
                }
                if ((SteadyClock::now() - *visual_attach_wait_since_) < kVisualAttachWarmupTimeout) {
                    return false;
                }
            }
        }
        return true;
    }

    void set_fonts(const StudioFonts& f) noexcept {
        fonts_ = f;
    }

    bool wants_redraw() const noexcept {
        return last_scene_wants_redraw_ ||
               ui_ctx_.any_animating ||
               external_dirty_ ||
               scroll_to_probed_net_.has_value() ||
               toast_remaining_s_ > 0.0f ||
               !renderer_.stats().pcb_bake_done ||
               (fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_) ||
               (opts_.demo_mode && demo_running_ && !opts_.deterministic);
    }

    bool needs_active_poll() const noexcept {
        return wants_redraw() || !opts_.demo_mode;
    }

    bool tick(float dt_s) {
        const auto now = monotonic_ns();
        bool changed = false;

        if (!layout_.right_open || active_right_tab_ != 0) {
            release_ui_held_buttons();
        }

        if (toast_remaining_s_ > 0.0f) {
            toast_remaining_s_ = std::max(0.0f, toast_remaining_s_ - dt_s);
            changed = true;
        }

        if (!opts_.deterministic) {
            if (step_oled_phosphor_and_mark_dirty(dt_s)) {
                changed = true;
            }
        }

        if (opts_.demo_mode) {
            if (demo_running_ && !opts_.deterministic) {
                const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                demo_time_ps_ += static_cast<uint64_t>(std::max(1.0f, dt_s * 1e9f));
                if ((demo_time_ps_ / 1'000'000ULL) != prev_step) {
                    emit_demo_spi_pmod_events();
                }
                changed = true;
            }
            return changed;
        }

        if (!client_ && !connecting_.valid() && now >= retry_connect_ns_) {
            const auto path = opts_.socket_path;
            connecting_ = std::async(std::launch::async, [path]() {
                std::string reason;
                if (!verify_trusted_socket_path(path, reason)) {
                    throw ipc::Error("untrusted or missing socket: " + reason);
                }
                return std::make_unique<VerifiedControlClient>(path);
            });
        }
        if (connecting_.valid() && connecting_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
            try {
                client_ = connecting_.get();
                reset_session_state();
                status_message_ = "Connected; awaiting settled worker snapshot";
                status_is_error_ = false;
                changed = true;
            } catch (const std::exception& e) {
                reset_session_state();
                status_message_ = e.what();
                status_is_error_ = true;
                retry_connect_ns_ = now + 500'000'000ULL;
                changed = true;
            }
        }

        if (client_) {
            try {
                Snapshot next{};
                if (client_->snapshot(next)) {
                    if (has_snapshot_ && next.wall_ns > snapshot_.wall_ns && next.cycles >= snapshot_.cycles) {
                        throughput_ = static_cast<double>(next.cycles - snapshot_.cycles) * 1e9 /
                                      static_cast<double>(next.wall_ns - snapshot_.wall_ns);
                    }
                    snapshot_ = next;
                    has_snapshot_ = true;
                    changed = true;
                    if (controls_.queue.empty()) {
                        controls_.switches = static_cast<uint32_t>(next.signals[16].bits);
                        controls_.buttons = static_cast<uint32_t>(next.signals[17].bits);
                    }
                }
                for (const auto& reply : client_->receive()) {
                    changed = true;
                    if (reply.kind == Kind::session_lost) {
                        throw ipc::Error("worker session lost; pending actions discarded");
                    }
                    if (controls_.queue.empty() || reply.request_id != controls_.queue.front().message.request_id) {
                        continue;
                    }
                    auto& action = controls_.queue.front();
                    if (reply.kind == Kind::completed) {
                        if (action.complete) {
                            continue;
                        }
                        if (reply.status == again) {
                            if (action.message.op == ipc::kOpPmodAclSet) {
                                (void)pmod_card_tracker_.on_reply(false, true, pending_pmod_cards_sync_);
                            }
                            if (pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_) {
                                pending_arm_req_id_.reset();
                                pending_arm_retrying_ = true;
                            }
                            action.sent = false;
                            action.message.request_id = 0;
                            retry_send_ns_ = now + 10'000'000ULL;
                            status_message_ = "Worker queue full: pending command retained";
                            status_is_error_ = false;
                        } else if (reply.status) {
                            if (pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_) {
                                pending_arm_req_id_.reset();
                                pending_arm_retrying_ = false;
                                pending_arm_deferred_ = false;
                            }
                            bool cancelled_deferred_shock = false;
                            if (action.message.op == ipc::kOpPmodAclSet) {
                                const PmodCardTrackedState vis_fallback =
                                    pmod_card_visual_fallback(has_visual_state_, visual_state_);
                                const PmodCardRejectionResult decision = pmod_card_tracker_.on_reply(
                                    false, false, pending_pmod_cards_sync_, vis_fallback);
                                if (decision.should_rollback) {
                                    pending_pmod_cards_sync_ = false;
                                    const int rejected_acl_port = pmod_cards_.acl_port;
                                    apply_tracked_pmod_state(decision.restore_state);
                                    if (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != rejected_acl_port) {
                                        dragging_acl_card_ = false;
                                    }
                                    if (pending_pmod_acl_shock_ &&
                                        (pmod_cards_.acl_port < 0 ||
                                         pmod_cards_.acl_port != pending_pmod_acl_shock_port_)) {
                                        pending_pmod_acl_shock_ = false;
                                        pending_pmod_acl_shock_port_ = -1;
                                        cancelled_deferred_shock = true;
                                    }
                                    prune_stale_card_selection();
                                    sync_demo_acl_from_state();
                                    external_dirty_ = true;
                                } else if (decision.request_resync) {
                                    pending_pmod_cards_sync_ = true;
                                }
                            }
                            ++controls_.rejected;
                            status_message_ = "Command rejected: " + std::to_string(reply.status) + " " + reply.diagnostic;
                            status_is_error_ = true;
                            show_toast(
                                cancelled_deferred_shock
                                    ? (status_message_ + "; Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed")
                                    : status_message_,
                                true);
                            pop_front_control_action();
                        } else {
                            if (action.message.op == ipc::kOpPmodAclSet) {
                                (void)pmod_card_tracker_.on_reply(true, false, pending_pmod_cards_sync_);
                            }
                            const bool trigger_arm =
                                pending_arm_req_id_.has_value() && reply.request_id == *pending_arm_req_id_;
                            if (trigger_arm) {
                                pending_arm_req_id_.reset();
                                pending_arm_retrying_ = false;
                            }
                            action.complete = true;
                            if (action.message.op == Op::analyzer_configure ||
                                action.message.op == Op::analyzer_control) {
                                // The worker published status while applying this
                                // command, before acknowledging it: distrust the
                                // cached status until the next poll completes.
                                analyzer_status_fence_.on_command_acked();
                            }
                            action.boundary = reply.boundary;
                            action.snapshot_serial = reply.value;
                            status_message_ = "Confirmed cmd " + std::to_string(reply.command_id) +
                                              " @ " + std::to_string(reply.time_ps) + " ps";
                            status_is_error_ = false;
                            if (action.message.op == Op::fault_inject) {
                                const FaultConfig fcfg = unpack_fault_inject(action.message);
                                if (const PmodPinMeta* meta = find_pmod_pin_meta(fcfg.net_id)) {
                                    show_toast(std::string("Injected ") + std::string(fault_kind_name(fcfg.kind)) + " on " + meta->name);
                                }
                            } else if (action.message.op == Op::fault_clear) {
                                const uint32_t fnid = unpack_fault_clear(action.message);
                                if (const PmodPinMeta* meta = find_pmod_pin_meta(fnid)) {
                                    show_toast(std::string("Cleared fault on ") + meta->name);
                                }
                            }
                            if (has_snapshot_ &&
                                snapshot_.boundary >= action.boundary &&
                                snapshot_.serial >= action.snapshot_serial) {
                                pop_front_control_action();
                            }
                            if (trigger_arm) {
                                if (!controls_.command(pack_analyzer_control(AnalyzerSubop::arm, pending_arm_channel_mask_))) {
                                    pending_arm_deferred_ = true;
                                    status_message_ = "Command queue full: Arm deferred for retry";
                                    status_is_error_ = true;
                                    show_toast(status_message_, true);
                                } else {
                                    pending_arm_deferred_ = false;
                                }
                            }
                        }
                    }
                }
                if (!controls_.queue.empty()) {
                    auto& action = controls_.queue.front();
                    if (action.complete && has_snapshot_ &&
                        snapshot_.boundary >= action.boundary &&
                        snapshot_.serial >= action.snapshot_serial) {
                        pop_front_control_action();
                        changed = true;
                    } else if (!action.sent && now >= retry_send_ns_) {
                        if (!action.message.request_id) {
                            action.message.request_id = next_req_id_++;
                        }
                        if (pending_arm_retrying_ && action.message.op == Op::analyzer_configure) {
                            pending_arm_req_id_ = action.message.request_id;
                            pending_arm_retrying_ = false;
                        }
                        action.sent = client_->send(action.message);
                        if (!action.sent) {
                            retry_send_ns_ = now + 10'000'000ULL;
                        }
                        changed = true;
                    }
                }
                if (pending_arm_deferred_ &&
                    controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity) {
                    if (controls_.command(pack_analyzer_control(AnalyzerSubop::arm, pending_arm_channel_mask_))) {
                        pending_arm_deferred_ = false;
                        status_message_ = "Deferred Arm enqueued";
                        status_is_error_ = false;
                        changed = true;
                    }
                }
                if (!opts_.demo_mode && live() && pending_probe_mask_sync_ &&
                    analyzer_status_.status_seq > 0u &&
                    !analyzer_is_capturing_or_armed() &&
                    !has_pending_analyzer_command() &&
                    controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity) {
                    if (send_probe_mask_configure()) {
                        changed = true;
                    }
                }
                if (!opts_.demo_mode && live() && pending_pmod_cards_sync_ &&
                    controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity) {
                    if (send_pmod_cards_command()) {
                        changed = true;
                    }
                }
                if (!opts_.demo_mode && live() && pending_pmod_acl_shock_ &&
                    (pending_pmod_acl_shock_port_ < 0 ||
                     pmod_cards_.acl_port != pending_pmod_acl_shock_port_)) {
                    pending_pmod_acl_shock_ = false;
                    pending_pmod_acl_shock_port_ = -1;
                    show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
                    changed = true;
                }
                if (!opts_.demo_mode && live() && pending_pmod_acl_shock_ && pmod_cards_.acl_free_fall) {
                    pending_pmod_acl_shock_ = false;
                    pending_pmod_acl_shock_port_ = -1;
                    show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 Free-Fall is enabled", true);
                    changed = true;
                }
                if (!opts_.demo_mode && live() && !pending_pmod_cards_sync_ &&
                    pending_pmod_acl_shock_ && pmod_cards_.acl_port >= 0 &&
                    pmod_cards_.acl_port == pending_pmod_acl_shock_port_ &&
                    controls_.queue.size() + 1u + static_cast<std::size_t>(std::popcount(controls_.buttons)) <= bench::Controls::capacity) {
                    if (enqueue_pmod_cards_command(true, pending_pmod_acl_shock_mg_, pending_pmod_acl_shock_dur_ms_)) {
                        pending_pmod_acl_shock_ = false;
                        pending_pmod_acl_shock_port_ = -1;
                        changed = true;
                    }
                }
                if (!live()) {
                    const bool had_visual = has_visual_state_ || oled_live_uploaded_ || has_live_pmod_oled_ || has_live_pmod_acl_;
                    visual_state_ = ipc::BoardVisualState{};
                    has_visual_state_ = false;
                    last_visual_epoch_ = 0u;
                    visual_expired_ = false;
                    has_visual_v11_baseline_ = false;
                    last_v11_time_ps_ = 0u;
                    last_v11_cycles_ = 0u;
                    last_v11_leds_ = 0u;
                    v11_advance_without_visual_since_.reset();
                    visual_attach_wait_since_.reset();
                    clear_live_oled();
                    clear_live_pmod_cards();
                    pending_pmod_acl_shock_ = false;
                    pending_pmod_acl_shock_port_ = -1;
                    if (had_visual) {
                        changed = true;
                    }
                } else if (client_->visual_attached()) {
                    const auto steady_now = SteadyClock::now();
                    if (!visual_attach_wait_since_.has_value()) {
                        visual_attach_wait_since_ = steady_now;
                    }
                    const uint64_t cur_v11_leds = snapshot_.signals[18].bits & 0xFFu;
                    const bool v11_progressed = has_visual_v11_baseline_ &&
                        (snapshot_.time_ps != last_v11_time_ps_ ||
                         snapshot_.cycles != last_v11_cycles_ ||
                         cur_v11_leds != last_v11_leds_);

                    const bool sim_paused = (snapshot_.state == static_cast<uint32_t>(ipc::State::paused));
                    auto handle_stalled_visual = [&]() {
                        if (!has_visual_state_) {
                            return;
                        }
                        if (sim_paused) {
                            v11_advance_without_visual_since_.reset();
                            return;
                        }
                        if (v11_progressed) {
                            if (!v11_advance_without_visual_since_.has_value()) {
                                v11_advance_without_visual_since_ = steady_now;
                            } else if ((steady_now - *v11_advance_without_visual_since_) >= kVisualStaleTimeout) {
                                visual_state_ = ipc::BoardVisualState{};
                                has_visual_state_ = false;
                                visual_expired_ = true;
                                v11_advance_without_visual_since_.reset();
                                clear_live_oled();
                                clear_live_pmod_cards();
                                changed = true;
                            }
                        }
                    };

                    ipc::BoardVisualState next_vis{};
                    if (client_->read_visual(next_vis)) {
                        const bool valid = (next_vis.flags & ipc::kVisualFlagValid) != 0u;
                        const bool fresh_epoch = (next_vis.epoch != last_visual_epoch_);
                        if (!valid) {
                            if (has_visual_state_ || oled_live_uploaded_ || has_live_pmod_oled_ || has_live_pmod_acl_ || fresh_epoch) {
                                visual_state_ = ipc::BoardVisualState{};
                                has_visual_state_ = false;
                                last_visual_epoch_ = next_vis.epoch;
                                v11_advance_without_visual_since_.reset();
                                clear_live_oled();
                                clear_live_pmod_cards();
                                changed = true;
                            }
                        } else if (fresh_epoch) {
                            visual_state_ = next_vis;
                            last_visual_epoch_ = next_vis.epoch;
                            has_visual_state_ = true;
                            visual_expired_ = false;
                            v11_advance_without_visual_since_.reset();
                            changed = true;
                            if ((next_vis.flags & ipc::kVisualFlagOled0Valid) != 0u) {
                                const auto& ov = next_vis.oled[0];
                                if (!oled_live_uploaded_ || ov.frame_seq != last_oled_frame_seq_) {
                                    oled_.vdd_on = true;
                                    oled_.vbat_on = true;
                                    oled_.display_on = (ov.display_on != 0u);
                                    oled_.inverted = (ov.inverted != 0u);
                                    oled_.entire_on = (ov.entire_on != 0u);
                                    oled_.contrast = ov.contrast;
                                    oled_.start_line = 0u;
                                    oled_.com_scan_desc = 0u;
                                    oled_.display_offset = 0u;
                                    oled_.seg_remap = 0u;
                                    oled_.frame_seq = ov.frame_seq;
                                    oled_.gddram = ov.gddram;
                                    if (opts_.deterministic || !oled_live_uploaded_) {
                                        oled_.phosphor.fill(0.0f);
                                        oled_.step_phosphor(1.0f);
                                    } else {
                                        oled_.step_phosphor(dt_s);
                                    }
                                    last_oled_frame_seq_ = ov.frame_seq;
                                    oled_live_uploaded_ = true;
                                    oled_dirty_ = true;
                                    changed = true;
                                }
                            } else if (oled_live_uploaded_) {
                                clear_live_oled();
                                changed = true;
                            }

                            if ((next_vis.flags & ipc::kVisualFlagOled1Valid) != 0u) {
                                const auto& ov1 = next_vis.oled[1];
                                if (!has_live_pmod_oled_ ||
                                    ov1.frame_seq != last_pmod_oled_frame_seq_ ||
                                    ov1.display_on != live_pmod_oled_.display_on ||
                                    ov1.inverted != live_pmod_oled_.inverted ||
                                    ov1.entire_on != live_pmod_oled_.entire_on ||
                                    ov1.contrast != live_pmod_oled_.contrast ||
                                    ov1.gddram != live_pmod_oled_.gddram) {
                                    live_pmod_oled_ = ov1;
                                    last_pmod_oled_frame_seq_ = ov1.frame_seq;
                                    has_live_pmod_oled_ = true;
                                    renderer_.upload_pmod_oled_gddram(live_pmod_oled_.gddram.data());
                                    pmod_oled_tex_dirty_ = false;
                                    changed = true;
                                }
                            } else if (has_live_pmod_oled_) {
                                live_pmod_oled_ = ipc::OledVisualFrame{};
                                last_pmod_oled_frame_seq_ = 0u;
                                has_live_pmod_oled_ = false;
                                renderer_.upload_pmod_oled_gddram(nullptr);
                                pmod_oled_tex_dirty_ = false;
                                changed = true;
                            }

                            // Always mirror both card port assignments from valid IPC v12 visual packets
                            // regardless of kVisualFlagPmodAclValid (e.g., OLED-only attach).
                            live_pmod_acl_port_ = next_vis.pmod_acl.acl_port;
                            live_pmod_oled_port_ = next_vis.pmod_acl.oled_port;
                            if ((next_vis.flags & ipc::kVisualFlagPmodAclValid) != 0u) {
                                live_pmod_acl_ = next_vis.pmod_acl;
                                has_live_pmod_acl_ = true;
                                // Never overwrite pmod_cards_.acl_pitch_deg/roll_deg while dragging_acl_card_ is active!
                                changed = true;
                            } else {
                                const bool had_acl = has_live_pmod_acl_;
                                live_pmod_acl_ = ipc::PmodAclVisualState{};
                                live_pmod_acl_.acl_port = live_pmod_acl_port_;
                                live_pmod_acl_.oled_port = live_pmod_oled_port_;
                                has_live_pmod_acl_ = false;
                                if (had_acl) {
                                    changed = true;
                                }
                            }
                        } else {
                            handle_stalled_visual();
                        }
                    } else {
                        handle_stalled_visual();
                    }

                    has_visual_v11_baseline_ = true;
                    last_v11_time_ps_ = snapshot_.time_ps;
                    last_v11_cycles_ = snapshot_.cycles;
                    last_v11_leds_ = cur_v11_leds;
                }
                if (has_snapshot_) {
                    AnalyzerStatus next_analyzer_status{};
                    const bool polled_new_status = latest_analyzer_status(client_->region(), next_analyzer_status);
                    if (polled_new_status) {
                        analyzer_status_ = next_analyzer_status;
                        changed = true;
                    }
                    // Every poll after an analyzer-command ack satisfies the
                    // fence, even one that returns nothing new (the poll drains
                    // all ready slots, so the post-apply status is then already
                    // cached).  Clear the sync only once the gate confirms the
                    // queue has drained and the cache is fenced-fresh; otherwise
                    // the resync path re-evaluates.
                    analyzer_status_fence_.on_status_polled();
                    if (pending_probe_mask_sync_ &&
                        probe_mask_sync_decision() == ProbeMaskSyncAction::clear) {
                        pending_probe_mask_sync_ = false;
                    }
                    if (!analyzer_paused_) {
                        const bool had_events = !analyzer_events_.empty();
                        read_analyzer_events(client_->region(), analyzer_events_, 2048);
                        if (!had_events && !analyzer_events_.empty() && !pending_view_range_.has_value()) {
                            fit_waveform_requested_ = true;
                            changed = true;
                        }
                        frozen_trigger_ps_ = analyzer_status_.trigger_hit
                            ? std::make_optional(analyzer_status_.trigger_time_ps)
                            : std::nullopt;
                    }
                }
            } catch (const std::exception& e) {
                controls_.lost += controls_.queue.size();
                if (client_) {
                    client_->close();
                }
                reset_session_state();
                status_message_ = std::string(e.what()) + "; pending actions discarded";
                status_is_error_ = true;
                client_.reset();
                retry_connect_ns_ = now + 100'000'000ULL;
                changed = true;
            }
        }
        return changed;
    }

    void handle_sdl_event(const SDL_Event& ev) {
        if (ev.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
            release_ui_held_buttons();
            keyboard_mask_ = 0u;
            mouse_mask_ = 0u;
            accepted_key_buttons_.fill(false);
            controls_.release();
            rmb_tracking_ = false;
            rmb_dragged_ = false;
            rmb_press_hit_.reset();
            if (dragging_acl_card_) {
                dragging_acl_card_ = false;
                send_pmod_cards_command();
            }
            if (held_3d_button_.has_value()) {
                press_button(*held_3d_button_, false, false);
                held_3d_button_.reset();
            }
            if (opts_.demo_mode && demo_buttons_ != 0u) {
                const uint16_t prev_buttons = demo_buttons_;
                demo_buttons_ = 0u;
                if (!analyzer_paused_) {
                    const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                    demo_time_ps_ += 500'000ULL;
                    const uint64_t t_ps = demo_time_ps_;
                    append_demo_event_at(t_ps, 17u, demo_buttons_);
                    for (std::size_t bit = 0u; bit < 4u; ++bit) {
                        if ((prev_buttons & (1u << bit)) != 0u) {
                            emit_demo_pmod_pin_events_at(t_ps, 12u + bit, 13u + bit);
                        }
                    }
                    if ((t_ps / 1'000'000ULL) != prev_step) {
                        emit_demo_spi_pmod_events();
                    }
                }
                external_dirty_ = true;
            } else {
                demo_buttons_ = 0u;
            }
            return;
        }
        if (ev.type == SDL_EVENT_MOUSE_BUTTON_UP && ev.button.button == SDL_BUTTON_LEFT) {
            release_ui_held_buttons();
            return;
        }
        if (ev.type != SDL_EVENT_KEY_DOWN && ev.type != SDL_EVENT_KEY_UP) {
            return;
        }
        if (ev.key.repeat) {
            return;
        }

        const SDL_Keycode key = ev.key.key;
        const bool down = (ev.type == SDL_EVENT_KEY_DOWN);
        const bool ctrl = (ev.key.mod & SDL_KMOD_CTRL) != 0;

        if (down && ctrl && key == SDLK_K) {
            palette_open_ = !palette_open_;
            palette_focus_input_ = palette_open_;
            palette_query_[0] = '\0';
            palette_sel_ = 0;
            external_dirty_ = true;
            return;
        }
        if (down && key == SDLK_ESCAPE && palette_open_) {
            palette_open_ = false;
            return;
        }

        constexpr std::array<SDL_Keycode, 5> kBtnKeys{SDLK_Q, SDLK_W, SDLK_E, SDLK_R, SDLK_T};

        const ImGuiIO& io = ImGui::GetIO();
        const bool popup_open = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
        const bool item_owns_kb = io.WantTextInput || palette_open_ || popup_open;
        if (item_owns_kb) {
            if (!down) {
                for (unsigned n = 0u; n < 5u; ++n) {
                    if (key == kBtnKeys[n] && accepted_key_buttons_[n]) {
                        accepted_key_buttons_[n] = false;
                        press_button(n, false, true);
                        return;
                    }
                }
            }
            return;
        }

        const bool nav_focused_item = io.NavVisible || ImGui::IsAnyItemActive() || ImGui::IsAnyItemFocused();

        if (down && key == SDLK_F3) {
            show_telemetry_ = !show_telemetry_;
            return;
        }
        if (down && ctrl && key >= SDLK_1 && key <= SDLK_5) {
            select_preset(static_cast<int>(key - SDLK_1));
            return;
        }
        if (down && key == SDLK_F1) {
            select_preset(0);
            return;
        }
        if (down && key == SDLK_F2) {
            select_preset(1);
            return;
        }
        if (down && key == SDLK_F4) {
            select_preset(3);
            return;
        }
        if (down && key == SDLK_F5) {
            select_preset(4);
            return;
        }
        if (down && key == SDLK_O) {
            scene_.camera().ortho_mode = !scene_.camera().ortho_mode;
            external_dirty_ = true;
            return;
        }
        if (down && key == SDLK_SPACE) {
            if (!nav_focused_item) {
                set_analyzer_paused(!analyzer_paused_);
            }
            return;
        }
        if (down && ctrl && key == SDLK_R) {
            trigger_reset();
            return;
        }
        if (down && !ctrl && key == SDLK_F) {
            fit_waveform_requested_ = true;
            external_dirty_ = true;
            return;
        }
        if (down && !ctrl && key == SDLK_A) {
            trigger_arm_or_disarm();
            return;
        }

        if (!ctrl && key >= SDLK_1 && key <= SDLK_8 && down) {
            toggle_switch(static_cast<unsigned>(key - SDLK_1));
            return;
        }

        for (unsigned n = 0u; n < 5u; ++n) {
            if (key == kBtnKeys[n]) {
                if (down) {
                    if (!ctrl) {
                        accepted_key_buttons_[n] = true;
                        press_button(n, true, true);
                        return;
                    }
                } else if (accepted_key_buttons_[n]) {
                    accepted_key_buttons_[n] = false;
                    press_button(n, false, true);
                    return;
                }
            }
        }

        if (!down) {
            return;
        }
        if (key == SDLK_F10) {
            trigger_step();
            return;
        }
        if (live()) {
            if (key == SDLK_F6 && !snapshot_.mode) {
                controls_.command(Op::advance, 6);
            } else if (key == SDLK_F7 && !snapshot_.mode) {
                controls_.command(Op::step);
            } else if (key == SDLK_F8) {
                controls_.command(Op::pause);
            }
        }
        if (client_) {
            if (key == SDLK_F9) {
                controls_.command(Op::restart);
            }
        }
    }

    void render_frame(SDL_Window* window, float dt_s, bool force_sync_bake = false) {
        int win_w_px = 0;
        int win_h_px = 0;
        SDL_GetWindowSizeInPixels(window, &win_w_px, &win_h_px);
        if (win_w_px <= 0 || win_h_px <= 0) {
            win_w_px = 1440;
            win_h_px = 900;
        }

        const ImGuiIO& io = ImGui::GetIO();
        const float logical_w = (io.DisplaySize.x > 1.0f) ? io.DisplaySize.x : static_cast<float>(win_w_px);
        const float logical_h = (io.DisplaySize.y > 1.0f) ? io.DisplaySize.y : static_cast<float>(win_h_px);
        const float px_scale_x = static_cast<float>(win_w_px) / logical_w;
        const float px_scale_y = static_cast<float>(win_h_px) / logical_h;
        float dpi_scale = opts_.deterministic ? 1.0f : SDL_GetWindowDisplayScale(window);
        if (dpi_scale <= 0.0f) {
            dpi_scale = 1.0f;
        }
        dpi_scale = std::clamp(dpi_scale, 0.75f, 3.0f);
        if (std::abs(dpi_scale - last_dpi_scale_) > 1e-3f) {
            theme_dirty_ = true;
            last_dpi_scale_ = dpi_scale;
        }

        if (theme_dirty_) {
            ui::apply_studio_theme(theme_tokens(active_theme_), dpi_scale);
            renderer_.set_backdrop_theme(active_theme_, active_rig_);
            theme_dirty_ = false;
            external_dirty_ = true;
        }

        ui_ctx_.theme = &theme_tokens(active_theme_);
        ui_ctx_.dpi_scale = dpi_scale;
        ui_ctx_.dt_s = dt_s;
        ui_ctx_.deterministic = opts_.deterministic;
        ui_ctx_.any_animating = false;
        ui_ctx_.font_sans = fonts_.sans;
        ui_ctx_.font_semibold = fonts_.semibold;
        ui_ctx_.font_mono = fonts_.mono;
        ui_ctx_.font_mono_bold = fonts_.mono_bold;

        const WorkbenchRects rects = compute_workbench_rects(layout_, logical_w, logical_h, dpi_scale);
        if (!same_rect(rects.safe_viewport, last_safe_viewport_)) {
            last_safe_viewport_ = rects.safe_viewport;
            external_dirty_ = true;
        }

        const bool inspector_visible = layout_.right_open && (rects.right_drawer.w > 0.0f) && (active_right_tab_ == 0);
        if (!inspector_visible || !ImGui::IsAnyItemActive()) {
            release_ui_held_buttons();
        }

        const uint32_t target_fbo_w = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.w * px_scale_x)));
        const uint32_t target_fbo_h = static_cast<uint32_t>(std::max(64L, std::lround(rects.viewport.h * px_scale_y)));
        update_debounced_fbo_size(target_fbo_w, target_fbo_h);

        if (force_sync_bake) {
            renderer_.finish_pending_bake();
            fbo_w_ = target_fbo_w;
            fbo_h_ = target_fbo_h;
            external_dirty_ = true;
        }

        const SceneInput scene_in = build_scene_input();
        const SceneFrame frame = scene_.step(scene_in, rects.viewport, dt_s, external_dirty_, rects.safe_viewport);
        last_scene_wants_redraw_ = frame.needs_redraw;
        external_dirty_ = false;

        if (oled_dirty_) {
            renderer_.upload_oled_gddram(
                oled_.gddram,
                oled_.phosphor,
                oled_.display_on && oled_.vdd_on && oled_.vbat_on,
                oled_.inverted,
                oled_.entire_on,
                static_cast<float>(oled_.contrast) / 255.0f);
            oled_dirty_ = false;
        }
        if (pmod_oled_tex_dirty_) {
            if (opts_.demo_mode) {
                renderer_.upload_pmod_oled_gddram(pmod_oled_demo_.gddram.data());
            } else if (has_live_pmod_oled_) {
                renderer_.upload_pmod_oled_gddram(live_pmod_oled_.gddram.data());
            } else {
                renderer_.upload_pmod_oled_gddram(nullptr);
            }
            pmod_oled_tex_dirty_ = false;
        }
        renderer_.render(frame, fbo_w_, fbo_h_);

        // 1. Full-bleed 3D Viewport FIRST (always behind floating chrome)
        draw_viewport(rects.viewport, rects.safe_viewport, frame, io, dt_s);

        // 2. Floating HUD overlays inside safe_viewport (incl. 3D leader-line hardware callout & toast)
        draw_viewport_overlays(rects.viewport, rects.safe_viewport, frame, io);

        // 3. Floating borderless drawers + splitters
        if (rects.bottom_drawer.h > 0.0f) {
            draw_bottom_splitter(rects.bottom_splitter, rects.bottom_drawer.h / dpi_scale, logical_h, dpi_scale);
            draw_bottom_drawer(rects.bottom_drawer);
        } else if (hovered_analyzer_net_.has_value()) {
            hovered_analyzer_net_.reset();
            external_dirty_ = true;
        }
        if (rects.right_drawer.w > 0.0f) {
            draw_right_splitter(rects.right_splitter, rects.right_drawer.w / dpi_scale, logical_w, dpi_scale);
            draw_right_drawer(rects.right_drawer);
        }

        // 4. Floating Studio Top Bar
        draw_top_bar(rects.top_bar);

        // 5. Command Palette modal (Ctrl+K)
        if (palette_open_) {
            draw_command_palette(logical_w, logical_h);
        }
    }

    bool write_smoke_artifacts(const std::filesystem::path& out_dir) const {
        uint32_t w = 0u;
        uint32_t h = 0u;
        std::vector<uint8_t> rgba;
        if (!renderer_.read_rgba_pixels(w, h, rgba) || w == 0u || h == 0u || rgba.size() != static_cast<std::size_t>(w) * h * 4u) {
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(out_dir, ec);
        if (ec) {
            return false;
        }

        {
            std::ofstream raw_out(out_dir / "frame.rgba", std::ios::binary | std::ios::trunc);
            if (!raw_out.is_open()) {
                return false;
            }
            raw_out.write(reinterpret_cast<const char*>(rgba.data()), static_cast<std::streamsize>(rgba.size()));
        }

        if (!write_ppm_from_rgba(out_dir / "frame.ppm", w, h, rgba)) {
            return false;
        }

        uint64_t emerald_px = 0u;
        uint64_t dark_desk_px = 0u;
        uint64_t bright_led_px = 0u;
        std::set<uint32_t> quantized_palette;
        double sum_luma = 0.0;
        double sum_luma2 = 0.0;

        const std::size_t pixel_count = static_cast<std::size_t>(w) * h;
        for (std::size_t i = 0; i < pixel_count; ++i) {
            const uint8_t r = rgba[i * 4u + 0u];
            const uint8_t g = rgba[i * 4u + 1u];
            const uint8_t b = rgba[i * 4u + 2u];
            const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            sum_luma += luma;
            sum_luma2 += luma * luma;

            const uint32_t q = (static_cast<uint32_t>(r >> 4u) << 8u) |
                               (static_cast<uint32_t>(g >> 4u) << 4u) |
                               static_cast<uint32_t>(b >> 4u);
            quantized_palette.insert(q);

            if (g > static_cast<uint16_t>(r) + 18u && g > b && g > 40u) {
                ++emerald_px;
            }
            if (r < 60u && g < 65u && b < 75u) {
                ++dark_desk_px;
            }
            if ((g >= 180u && r < 220u) || (r >= 190u && g >= 150u) || (b >= 190u && g >= 130u)) {
                ++bright_led_px;
            }
        }
        const double mean_luma = sum_luma / static_cast<double>(pixel_count);
        const double luma_stddev = std::sqrt(std::max(0.0, sum_luma2 / static_cast<double>(pixel_count) - mean_luma * mean_luma));

        const auto& st = renderer_.stats();
        std::ofstream json_out(out_dir / "summary.json", std::ios::trunc);
        if (!json_out.is_open()) {
            return false;
        }
        json_out << "{\n"
                 << "  \"fbo_w\": " << w << ",\n"
                 << "  \"fbo_h\": " << h << ",\n"
                 << "  \"triangles\": " << st.triangles << ",\n"
                 << "  \"pcb_tex_res\": " << st.pcb_tex_res << ",\n"
                 << "  \"pcb_baked\": " << (st.pcb_baked ? "true" : "false") << ",\n"
                 << "  \"tier\": \"" << (st.tier == QualityTier::Gpu ? "gpu" : "software") << "\",\n"
                 << "  \"gl_renderer\": \"" << json_escape(renderer_.gl_renderer_name()) << "\",\n"
                 << "  \"msaa_samples\": " << st.msaa_samples << ",\n"
                 << "  \"msaa_fallback\": " << (st.msaa_fallback ? "true" : "false") << ",\n"
                 << "  \"id_mrt_active\": " << (st.id_mrt_active ? "true" : "false") << ",\n"
                 << "  \"shadow_map_res\": " << st.shadow_map_res << ",\n"
                 << "  \"shadow_renders\": " << st.shadow_renders << ",\n"
                 << "  \"max_anisotropy\": " << st.max_anisotropy << ",\n"
                 << "  \"redraws\": " << st.redraws << ",\n"
                 << "  \"pixel_count\": " << pixel_count << ",\n"
                 << "  \"luma_stddev\": " << luma_stddev << ",\n"
                 << "  \"emerald_pixels\": " << emerald_px << ",\n"
                 << "  \"dark_desk_pixels\": " << dark_desk_px << ",\n"
                 << "  \"bright_led_pixels\": " << bright_led_px << ",\n"
                 << "  \"unique_quantized_colors\": " << quantized_palette.size() << "\n"
                 << "}\n";
        return json_out.good();
    }

    bool write_window_artifacts(const std::filesystem::path& out_dir, uint32_t win_w, uint32_t win_h) const {
        std::vector<uint8_t> rgba;
        if (!GlRenderer::read_default_framebuffer_rgba(win_w, win_h, rgba) ||
            rgba.size() != static_cast<std::size_t>(win_w) * win_h * 4u) {
            return false;
        }

        std::error_code ec;
        std::filesystem::create_directories(out_dir, ec);
        if (ec) {
            return false;
        }

        if (!write_ppm_from_rgba(out_dir / "window.ppm", win_w, win_h, rgba)) {
            return false;
        }

        std::set<uint32_t> quantized_palette;
        double sum_luma = 0.0;
        double sum_luma2 = 0.0;
        const std::size_t pixel_count = static_cast<std::size_t>(win_w) * win_h;
        for (std::size_t i = 0; i < pixel_count; ++i) {
            const uint8_t r = rgba[i * 4u + 0u];
            const uint8_t g = rgba[i * 4u + 1u];
            const uint8_t b = rgba[i * 4u + 2u];
            const double luma = 0.2126 * r + 0.7152 * g + 0.0722 * b;
            sum_luma += luma;
            sum_luma2 += luma * luma;
            const uint32_t q = (static_cast<uint32_t>(r >> 4u) << 8u) |
                               (static_cast<uint32_t>(g >> 4u) << 4u) |
                               static_cast<uint32_t>(b >> 4u);
            quantized_palette.insert(q);
        }
        const double mean_luma = sum_luma / static_cast<double>(pixel_count);
        const double luma_stddev = std::sqrt(std::max(0.0, sum_luma2 / static_cast<double>(pixel_count) - mean_luma * mean_luma));

        const auto& st = renderer_.stats();
        const ThemeTokens& tok = theme_tokens(active_theme_);
        std::ofstream json_out(out_dir / "window_summary.json", std::ios::trunc);
        if (!json_out.is_open()) {
            return false;
        }
        json_out << "{\n"
                 << "  \"width\": " << win_w << ",\n"
                 << "  \"height\": " << win_h << ",\n"
                 << "  \"theme\": \"" << tok.name << "\",\n"
                 << "  \"lighting_rig\": \"" << lighting_rig_name(active_rig_) << "\",\n"
                 << "  \"font_backend\": \"" << json_escape(fonts_.backend ? fonts_.backend : "builtin") << "\",\n"
                 << "  \"tier\": \"" << (st.tier == QualityTier::Gpu ? "gpu" : "software") << "\",\n"
                 << "  \"gl_renderer\": \"" << json_escape(renderer_.gl_renderer_name()) << "\",\n"
                 << "  \"msaa_samples\": " << st.msaa_samples << ",\n"
                 << "  \"msaa_fallback\": " << (st.msaa_fallback ? "true" : "false") << ",\n"
                 << "  \"id_mrt_active\": " << (st.id_mrt_active ? "true" : "false") << ",\n"
                 << "  \"shadow_map_res\": " << st.shadow_map_res << ",\n"
                 << "  \"shadow_renders\": " << st.shadow_renders << ",\n"
                 << "  \"max_anisotropy\": " << st.max_anisotropy << ",\n"
                 << "  \"triangles\": " << st.triangles << ",\n"
                 << "  \"pcb_tex_res\": " << st.pcb_tex_res << ",\n"
                 << "  \"pcb_baked\": " << (st.pcb_baked ? "true" : "false") << ",\n"
                 << "  \"full_bleed\": " << (layout_.full_bleed ? "true" : "false") << ",\n"
                 << "  \"mean_luma\": " << mean_luma << ",\n"
                 << "  \"luma_stddev\": " << luma_stddev << ",\n"
                 << "  \"unique_quantized_colors\": " << quantized_palette.size() << "\n"
                 << "}\n";
        return json_out.good();
    }

    bool write_screenshot_png(
        const std::filesystem::path& png_path,
        uint32_t win_w,
        uint32_t win_h,
        std::string& err) const {
        err.clear();
        std::vector<uint8_t> rgba;
        if (!GlRenderer::read_default_framebuffer_rgba(win_w, win_h, rgba) ||
            rgba.size() != static_cast<std::size_t>(win_w) * win_h * 4u) {
            err = "failed to read default framebuffer RGBA pixels";
            return false;
        }
        // read_default_framebuffer_rgba already converts GL bottom-up rows to top-down scanlines.
        return write_png_rgba(png_path, win_w, win_h, rgba.data(), err, false);
    }

private:
    static bool same_rect(const Rect& a, const Rect& b) noexcept {
        return std::abs(a.x - b.x) < 0.5f &&
               std::abs(a.y - b.y) < 0.5f &&
               std::abs(a.w - b.w) < 0.5f &&
               std::abs(a.h - b.h) < 0.5f;
    }

    void set_theme(ThemeId next) noexcept {
        if (active_theme_ != next) {
            active_theme_ = next;
            theme_dirty_ = true;
            external_dirty_ = true;
        }
    }

    void set_lighting_rig(LightingRig next) noexcept {
        if (active_rig_ != next) {
            active_rig_ = next;
            renderer_.set_backdrop_theme(active_theme_, active_rig_);
            external_dirty_ = true;
        }
    }

    void release_ui_held_buttons() {
        for (unsigned bit = 0u; bit < ui_btn_held_.size(); ++bit) {
            if (ui_btn_held_[bit]) {
                ui_btn_held_[bit] = false;
                press_button(bit, false, false);
            }
        }
    }

    void clear_live_oled() noexcept {
        if (oled_live_uploaded_) {
            oled_.clear();
            oled_.phosphor.fill(0.0f);
            oled_.display_on = false;
            oled_live_uploaded_ = false;
            oled_dirty_ = true;
        }
        last_oled_frame_seq_ = 0u;
    }

    void clear_live_pmod_cards() noexcept {
        live_pmod_acl_ = ipc::PmodAclVisualState{};
        live_pmod_acl_port_ = ipc::kPmodPortDetached;
        live_pmod_oled_port_ = ipc::kPmodPortDetached;
        has_live_pmod_acl_ = false;
        if (has_live_pmod_oled_) {
            live_pmod_oled_ = ipc::OledVisualFrame{};
            has_live_pmod_oled_ = false;
            pmod_oled_tex_dirty_ = true;
        }
        last_pmod_oled_frame_seq_ = 0u;
    }

    bool has_pending_pmod_cards_command() const noexcept {
        for (const auto& act : controls_.queue) {
            if (act.message.op == ipc::kOpPmodAclSet) {
                return true;
            }
        }
        return false;
    }

    void pop_front_control_action() noexcept {
        if (controls_.queue.empty()) {
            return;
        }
        controls_.queue.pop_front();
    }

    void mark_pmod_cards_edited() noexcept {
        (void)pmod_card_tracker_.mark_edited();
    }

    bool is_card_hit_valid(const PickHit& hit) const noexcept {
        if (hit.kind != PickHit::Kind::PmodCard) {
            return true;
        }
        if (hit.card_part_id == kPmodCardPartIdOled) {
            return pmod_cards_.oled_port >= 0 &&
                   hit.card_port == pmod_cards_.oled_port;
        }
        if (hit.card_part_id == kPmodCardPartIdAcl) {
            return pmod_cards_.acl_port >= 0 &&
                   hit.card_port == pmod_cards_.acl_port;
        }
        return false;
    }

    bool has_matching_live_pmod_acl(int expected_port) const noexcept {
        return !opts_.demo_mode &&
               live() &&
               expected_port >= 0 &&
               expected_port <= 3 &&
               has_live_pmod_acl_ &&
               live_pmod_acl_port_ == static_cast<uint8_t>(expected_port) &&
               live_pmod_acl_.acl_port == static_cast<uint8_t>(expected_port);
    }

    void prune_stale_card_selection() noexcept {
        if (const auto& sel = scene_.selected(); sel.has_value() && !is_card_hit_valid(*sel)) {
            scene_.set_selected(std::nullopt);
        }
        if (const auto& hov = scene_.hovered(); hov.has_value() && !is_card_hit_valid(*hov)) {
            scene_.set_hovered(std::nullopt);
        }
        if (pressed_hit_.has_value() && !is_card_hit_valid(*pressed_hit_)) {
            pressed_hit_.reset();
        }
    }

    static constexpr const char* pmod_port_name(int port) noexcept {
        switch (port) {
        case 0: return "JA";
        case 1: return "JB";
        case 2: return "JC";
        case 3: return "JD";
        default: return "Detached";
        }
    }

    PmodCardTrackedState current_tracked_pmod_state() const noexcept {
        return PmodCardTrackedState{
            pmod_cards_.oled_port,
            pmod_cards_.acl_port,
            pmod_cards_.acl_pitch_deg,
            pmod_cards_.acl_roll_deg,
            pmod_cards_.acl_yaw_deg,
            pmod_cards_.acl_free_fall,
            pmod_cards_.acl_vibration,
            pmod_cards_.acl_vib_amp_g,
            pmod_cards_.acl_vib_freq_hz,
        };
    }

    void apply_tracked_pmod_state(const PmodCardTrackedState& st) noexcept {
        pmod_cards_.oled_port = (st.oled_port >= 0 && st.oled_port <= 3) ? st.oled_port : -1;
        pmod_cards_.acl_port = (st.acl_port >= 0 && st.acl_port <= 3) ? st.acl_port : -1;
        if (pmod_cards_.oled_port >= 0 && pmod_cards_.acl_port == pmod_cards_.oled_port) {
            pmod_cards_.acl_port = -1;
        }
        pmod_cards_.acl_pitch_deg = std::isfinite(st.acl_pitch_deg)
            ? std::clamp(st.acl_pitch_deg, -85.0f, 85.0f) : 0.0f;
        pmod_cards_.acl_roll_deg = std::isfinite(st.acl_roll_deg)
            ? std::clamp(st.acl_roll_deg, -85.0f, 85.0f) : 0.0f;
        pmod_cards_.acl_yaw_deg = std::isfinite(st.acl_yaw_deg)
            ? std::clamp(st.acl_yaw_deg, -180.0f, 180.0f) : 0.0f;
        pmod_cards_.acl_free_fall = st.acl_free_fall;
        pmod_cards_.acl_vibration = st.acl_vibration;
        pmod_cards_.acl_vib_amp_g = std::isfinite(st.acl_vib_amp_g)
            ? std::clamp(st.acl_vib_amp_g, 0.0f, 16.0f) : 0.25f;
        pmod_cards_.acl_vib_freq_hz = std::isfinite(st.acl_vib_freq_hz)
            ? std::clamp(st.acl_vib_freq_hz, 0.0f, 500.0f) : 12.0f;
    }

    void sync_demo_acl_from_state() noexcept {
        pmod_acl_demo_.pitch_deg = std::clamp(pmod_cards_.acl_pitch_deg, -85.0f, 85.0f);
        pmod_acl_demo_.roll_deg = std::clamp(pmod_cards_.acl_roll_deg, -85.0f, 85.0f);
        pmod_acl_demo_.yaw_deg = std::clamp(pmod_cards_.acl_yaw_deg, -180.0f, 180.0f);
        pmod_acl_demo_.free_fall = pmod_cards_.acl_free_fall;
        pmod_acl_demo_.vibration_enabled = pmod_cards_.acl_vibration;
        pmod_acl_demo_.vib_amp_g = std::clamp(pmod_cards_.acl_vib_amp_g, 0.0f, 16.0f);
        pmod_acl_demo_.vib_freq_hz = std::clamp(pmod_cards_.acl_vib_freq_hz, 0.0f, 500.0f);
        pmod_acl_demo_.manual_xyz = false;
        acl_ = pmod_acl_demo_;
    }

    bool enqueue_pmod_cards_command(
        bool include_shock,
        uint16_t shock_mg = 4000u,
        uint16_t shock_dur_ms = 40u) {
        if (pmod_cards_.oled_port < -1 || pmod_cards_.oled_port > 3) {
            pmod_cards_.oled_port = -1;
        }
        if (pmod_cards_.acl_port < -1 || pmod_cards_.acl_port > 3) {
            pmod_cards_.acl_port = -1;
        }
        if (pmod_cards_.oled_port >= 0 && pmod_cards_.acl_port == pmod_cards_.oled_port) {
            pmod_cards_.acl_port = -1;
        }
        if (pmod_cards_.acl_port < 0) {
            dragging_acl_card_ = false;
        }
        if (pending_pmod_acl_shock_ &&
            (pmod_cards_.acl_port < 0 || pmod_cards_.acl_port != pending_pmod_acl_shock_port_)) {
            pending_pmod_acl_shock_ = false;
            pending_pmod_acl_shock_port_ = -1;
            if (!include_shock) {
                show_toast("Deferred Shock Impulse cancelled \xE2\x80\x94 ACL port changed", true);
            }
        }
        prune_stale_card_selection();
        pmod_cards_.acl_pitch_deg = std::isfinite(pmod_cards_.acl_pitch_deg)
            ? std::clamp(pmod_cards_.acl_pitch_deg, -85.0f, 85.0f) : 0.0f;
        pmod_cards_.acl_roll_deg = std::isfinite(pmod_cards_.acl_roll_deg)
            ? std::clamp(pmod_cards_.acl_roll_deg, -85.0f, 85.0f) : 0.0f;
        pmod_cards_.acl_yaw_deg = std::isfinite(pmod_cards_.acl_yaw_deg)
            ? std::clamp(pmod_cards_.acl_yaw_deg, -180.0f, 180.0f) : 0.0f;
        pmod_cards_.acl_vib_amp_g = std::isfinite(pmod_cards_.acl_vib_amp_g)
            ? std::clamp(pmod_cards_.acl_vib_amp_g, 0.0f, 16.0f) : 0.25f;
        pmod_cards_.acl_vib_freq_hz = std::isfinite(pmod_cards_.acl_vib_freq_hz)
            ? std::clamp(pmod_cards_.acl_vib_freq_hz, 0.0f, 500.0f) : 12.0f;

        sync_demo_acl_from_state();
        if (include_shock && opts_.demo_mode) {
            pmod_acl_demo_.trigger_shock(4u);
            acl_.trigger_shock(4u);
        }
        external_dirty_ = true;

        if (opts_.demo_mode) {
            if (pmod_cards_.oled_port >= 0) {
                pmod_oled_tex_dirty_ = true;
            }
            return true;
        }

        if (!live()) {
            return false;
        }
        if (include_shock && pmod_cards_.acl_free_fall) {
            return false;
        }

        ipc::PmodAclCommand cmd{};
        cmd.version = ipc::kPmodAclCmdVersion;
        cmd.flags = 0u;
        if (pmod_cards_.acl_free_fall) {
            cmd.flags |= ipc::kPmodAclCmdFreeFall;
        }
        if (pmod_cards_.acl_vibration) {
            cmd.flags |= ipc::kPmodAclCmdVibration;
        }
        if (include_shock) {
            cmd.flags |= ipc::kPmodAclCmdShock;
            cmd.shock_mg = static_cast<int32_t>(shock_mg);
            cmd.shock_dur_ms = shock_dur_ms;
        }
        cmd.acl_port = (pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3)
            ? static_cast<uint8_t>(pmod_cards_.acl_port)
            : ipc::kPmodPortDetached;
        cmd.oled_port = (pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3)
            ? static_cast<uint8_t>(pmod_cards_.oled_port)
            : ipc::kPmodPortDetached;
        cmd.pitch_mdeg = std::clamp(
            static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_pitch_deg) * 1000.0)),
            -90000, 90000);
        cmd.roll_mdeg = std::clamp(
            static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_roll_deg) * 1000.0)),
            -90000, 90000);
        cmd.yaw_mdeg = std::clamp(
            static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_yaw_deg) * 1000.0)),
            -180000, 180000);
        cmd.vib_amp_mg = std::clamp(
            static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_vib_amp_g) * 1000.0)),
            0, 16000);
        cmd.vib_freq_mhz = std::clamp(
            static_cast<int32_t>(std::llround(static_cast<double>(pmod_cards_.acl_vib_freq_hz) * 1000.0)),
            0, 500000);

        if (controls_.command(ipc::pack_pmod_acl_set(cmd))) {
            pmod_card_tracker_.record_enqueued(current_tracked_pmod_state());
            return true;
        }
        return false;
    }

    bool send_pmod_cards_command() {
        if (enqueue_pmod_cards_command(false)) {
            pending_pmod_cards_sync_ = false;
            return true;
        }
        if (opts_.demo_mode) {
            pending_pmod_cards_sync_ = false;
            return true;
        }
        pending_pmod_cards_sync_ = !live()
            ? (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0)
            : true;
        return false;
    }

    void request_pmod_acl_shock(uint16_t amp_mg = 4000u, uint16_t dur_ms = 40u) {
        if (opts_.demo_mode) {
            pmod_acl_demo_.trigger_shock(4u);
            acl_.trigger_shock(4u);
            external_dirty_ = true;
            return;
        }
        if (!live()) {
            show_toast("Connect to a live worker to inject Shock Impulse", true);
            return;
        }
        if (pmod_cards_.acl_port < 0) {
            show_toast("Attach Pmod ACL to a header before injecting Shock Impulse", true);
            return;
        }
        if (pmod_cards_.acl_free_fall) {
            pending_pmod_acl_shock_ = false;
            pending_pmod_acl_shock_port_ = -1;
            show_toast("Shock Impulse suppressed while Free-Fall is enabled \xE2\x80\x94 disable Free-Fall first", true);
            return;
        }
        if (!pending_pmod_cards_sync_ && enqueue_pmod_cards_command(true, amp_mg, dur_ms)) {
            pending_pmod_acl_shock_ = false;
            pending_pmod_acl_shock_port_ = -1;
            return;
        }
        pending_pmod_acl_shock_ = true;
        pending_pmod_acl_shock_port_ = pmod_cards_.acl_port;
        pending_pmod_acl_shock_mg_ = amp_mg;
        pending_pmod_acl_shock_dur_ms_ = dur_ms;
        show_toast("Command queue busy \xE2\x80\x94 Shock Impulse queued to send once", false);
    }

    void reset_session_state() noexcept {
        controls_.reset();
        pmod_card_tracker_.reset();
        pending_pmod_acl_shock_ = false;
        pending_pmod_acl_shock_port_ = -1;
        has_snapshot_ = false;
        snapshot_ = Snapshot{};
        visual_state_ = ipc::BoardVisualState{};
        has_visual_state_ = false;
        last_visual_epoch_ = 0u;
        visual_expired_ = false;
        has_visual_v11_baseline_ = false;
        last_v11_time_ps_ = 0u;
        last_v11_cycles_ = 0u;
        last_v11_leds_ = 0u;
        v11_advance_without_visual_since_.reset();
        visual_attach_wait_since_.reset();
        clear_live_oled();
        clear_live_pmod_cards();
        dragging_acl_card_ = false;
        pending_pmod_cards_sync_ = (pmod_cards_.oled_port >= 0 || pmod_cards_.acl_port >= 0);
        analyzer_status_ = AnalyzerStatus{};
        analyzer_status_fence_.reset();
        analyzer_events_.clear();
        frozen_trigger_ps_.reset();
        pending_view_range_.reset();
        throughput_ = 0.0;
        pending_arm_req_id_.reset();
        pending_arm_retrying_ = false;
        pending_arm_deferred_ = false;
        for (const uint32_t nid : probed_pmod_nets_) {
            if (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
                analyzer_channel_mask_ |= (1ULL << nid);
            }
        }
        pending_probe_mask_sync_ = !probed_pmod_nets_.empty();
        keyboard_mask_ = 0u;
        mouse_mask_ = 0u;
        accepted_key_buttons_.fill(false);
        ui_btn_held_.fill(false);
        external_dirty_ = true;
    }

    bool live() const noexcept {
        return !opts_.demo_mode &&
               client_ &&
               ipc::load(client_->region().alive) &&
               has_snapshot_ &&
               snapshot_.boundary &&
               snapshot_.state != State::faulted &&
               snapshot_.state != State::exited;
    }

    void select_preset(int idx) noexcept {
        const int clamped = std::clamp(idx, 0, 4);
        active_preset_ = clamped;
        scene_.camera().apply_preset(static_cast<CameraPreset>(clamped), opts_.deterministic);
        external_dirty_ = true;
    }

    void toggle_switch(unsigned bit) {
        if (bit >= 8u) {
            return;
        }
        if (opts_.demo_mode) {
            demo_switches_ ^= static_cast<uint8_t>(1u << bit);
            if (!analyzer_paused_) {
                const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                demo_time_ps_ += 500'000ULL;
                const uint64_t t_ps = demo_time_ps_;
                const uint8_t next_leds = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
                append_demo_event_at(t_ps, 16u, demo_switches_);
                append_demo_event_at(t_ps, 18u, next_leds);
                emit_demo_pmod_pin_events_at(t_ps, 0u, 8u);
                if ((t_ps / 1'000'000ULL) != prev_step) {
                    emit_demo_spi_pmod_events();
                }
            }
            external_dirty_ = true;
        } else if (live()) {
            controls_.toggle(bit);
        }
    }

    void press_button(unsigned bit, bool down, bool keyboard) {
        if (opts_.demo_mode) {
            if (bit < 5u) {
                const uint16_t mask = static_cast<uint16_t>(1u << bit);
                const bool was_down = (demo_buttons_ & mask) != 0u;
                if (down && !was_down) {
                    demo_buttons_ |= mask;
                    ++demo_press_count_;
                    if (!analyzer_paused_) {
                        const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                        demo_time_ps_ += 500'000ULL;
                        const uint64_t t_ps = demo_time_ps_;
                        append_demo_event_at(t_ps, 17u, demo_buttons_);
                        append_demo_event_at(t_ps, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
                        emit_demo_pmod_pin_events_at(t_ps, 0u, 8u);
                        if (bit < 4u) {
                            emit_demo_pmod_pin_events_at(t_ps, 12u + bit, 13u + bit);
                        }
                        if ((t_ps / 1'000'000ULL) != prev_step) {
                            emit_demo_spi_pmod_events();
                        }
                    }
                } else if (!down && was_down) {
                    demo_buttons_ &= static_cast<uint16_t>(~mask);
                    if (!analyzer_paused_) {
                        const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                        demo_time_ps_ += 500'000ULL;
                        const uint64_t t_ps = demo_time_ps_;
                        append_demo_event_at(t_ps, 17u, demo_buttons_);
                        if (bit < 4u) {
                            emit_demo_pmod_pin_events_at(t_ps, 12u + bit, 13u + bit);
                        }
                        if ((t_ps / 1'000'000ULL) != prev_step) {
                            emit_demo_spi_pmod_events();
                        }
                    }
                }
            } else if (bit < 9u) {
                const uint16_t mask = static_cast<uint16_t>(1u << bit);
                if (down) {
                    demo_buttons_ |= mask;
                    if (bit == 8u) {
                        demo_switches_ = 0u;
                        demo_press_count_ = 0u;
                        demo_armed_ = false;
                        demo_freerun_ = false;
                        demo_pmod_faults_.fill(ipc::PmodPinFault::kNone);
                        seed_demo_waveform();
                    }
                } else {
                    demo_buttons_ &= static_cast<uint16_t>(~mask);
                }
            }
            external_dirty_ = true;
            return;
        }

        if (bit < 5u) {
            auto& src = keyboard ? keyboard_mask_ : mouse_mask_;
            const uint32_t prev = src;
            src = down ? (src | (1u << bit)) : (src & ~(1u << bit));
            if (live() || !down) {
                if (!controls_.button(bit, ((keyboard_mask_ | mouse_mask_) >> bit) & 1u)) {
                    src = prev;
                }
            }
        } else if (bit == 8u && down && client_) {
            controls_.command(Op::restart);
        }
    }

    void trigger_reset() {
        if (opts_.demo_mode) {
            demo_switches_ = 0u;
            demo_press_count_ = 0u;
            demo_buttons_ = 0u;
            demo_armed_ = false;
            demo_freerun_ = false;
            demo_pmod_faults_.fill(ipc::PmodPinFault::kNone);
            pending_view_range_.reset();
            seed_demo_waveform();
            external_dirty_ = true;
        } else if (client_) {
            controls_.command(Op::restart);
        }
    }

    void trigger_step() {
        if (opts_.demo_mode) {
            const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
            demo_time_ps_ += 1'000'000ULL;
            const uint64_t t_ps = demo_time_ps_;
            append_demo_event_at(t_ps, 0u, (t_ps / 1'000'000ULL) & 1ULL);
            if ((t_ps / 1'000'000ULL) != prev_step) {
                emit_demo_spi_pmod_events();
            }
            external_dirty_ = true;
        } else if (live() && has_snapshot_ && snapshot_.mode == 0u) {
            controls_.command(Op::step);
        }
    }

    void trigger_run_pause() {
        if (opts_.demo_mode) {
            demo_running_ = !demo_running_;
            emit_demo_spi_pmod_events();
            external_dirty_ = true;
        } else if (live()) {
            const bool is_running = (snapshot_.state == State::running);
            controls_.command(is_running ? Op::pause : Op::resume);
        }
    }

    void trigger_arm_or_disarm() {
        if (opts_.demo_mode) {
            demo_armed_ = !demo_armed_;
            if (demo_armed_) {
                demo_freerun_ = false;
            }
            external_dirty_ = true;
            return;
        }
        if (!live()) {
            return;
        }
        const bool is_armed =
            (analyzer_status_.state == AnalyzerState::armed ||
             analyzer_status_.state == AnalyzerState::triggered);
        if (is_armed) {
            pending_arm_req_id_.reset();
            pending_arm_retrying_ = false;
            pending_arm_deferred_ = false;
            controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
            return;
        }
        const TriggerConfig cfg = build_current_trigger_config();
        Message msg{};
        pack_analyzer_configure(msg, cfg);
        msg.request_id = next_req_id_++;
        if (controls_.command(msg)) {
            pending_arm_req_id_ = msg.request_id;
            pending_arm_channel_mask_ = cfg.channel_mask;
            pending_arm_retrying_ = false;
            pending_arm_deferred_ = false;
            pending_probe_mask_sync_ = false;
        }
    }

    static void apply_pmod_fault_overlay(ipc::PmodPinVisual& pv, uint8_t fault) noexcept {
        pv.fault = fault;
        switch (fault) {
        case ipc::PmodPinFault::kStuck0:
            pv.level = ipc::PmodPinLevel::kLow;
            break;
        case ipc::PmodPinFault::kStuck1:
            pv.level = ipc::PmodPinLevel::kHigh;
            break;
        case ipc::PmodPinFault::kOpen:
            pv.level = ipc::PmodPinLevel::kZ;
            pv.direction = ipc::PmodPinDir::kHiZ;
            break;
        case ipc::PmodPinFault::kStuckX:
            pv.level = ipc::PmodPinLevel::kX;
            pv.direction = ipc::PmodPinDir::kConflict;
            break;
        case ipc::PmodPinFault::kInvert:
            if (pv.level == ipc::PmodPinLevel::kLow) {
                pv.level = ipc::PmodPinLevel::kHigh;
            } else if (pv.level == ipc::PmodPinLevel::kHigh) {
                pv.level = ipc::PmodPinLevel::kLow;
            }
            break;
        case ipc::PmodPinFault::kNone:
        default:
            break;
        }
    }

    std::array<ipc::PmodPinVisual, 32> synthesize_demo_pmod_pins(bool apply_faults = true) const noexcept {
        std::array<ipc::PmodPinVisual, 32> pins{};
        const uint8_t demo_leds = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
        const uint64_t tick_step = demo_time_ps_ / 1'000'000ULL;

        // JA1..JA4, JA7..JA10 (indices 0..7): LD0..LD7 push-pull output
        for (std::size_t i = 0u; i < 8u; ++i) {
            pins[i].direction = ipc::PmodPinDir::kOutput;
            pins[i].level = (((demo_leds >> i) & 1u) != 0u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
        }

        // JB1..JB4 (indices 8..11): SPI CS_N, MOSI, MISO, SCLK
        pins[8].direction = ipc::PmodPinDir::kOutput;
        pins[8].level = demo_running_
            ? (((tick_step / 4ULL) & 1ULL) != 0ULL ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow)
            : ipc::PmodPinLevel::kLow;
        pins[9].direction = ipc::PmodPinDir::kOutput;
        pins[9].level = (((0xA5u >> (tick_step & 7ULL)) & 1u) != 0u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
        pins[10].direction = ipc::PmodPinDir::kOutput;
        pins[10].level = ipc::PmodPinLevel::kLow;
        pins[11].direction = ipc::PmodPinDir::kOutput;
        pins[11].level = ((tick_step & 1ULL) != 0ULL) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;

        // JB7..JB10 (indices 12..15): BTN0..BTN3
        for (std::size_t i = 0u; i < 4u; ++i) {
            pins[12u + i].direction = ipc::PmodPinDir::kOutput;
            pins[12u + i].level = (((demo_buttons_ >> i) & 1u) != 0u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow;
        }

        // JC1..JC2 (indices 16..17): I2C_SCL / I2C_SDA open-drain pulled high
        pins[16].direction = ipc::PmodPinDir::kOpenDrain;
        pins[16].level = ipc::PmodPinLevel::kHigh;
        pins[17].direction = ipc::PmodPinDir::kOpenDrain;
        pins[17].level = ipc::PmodPinLevel::kHigh;

        // JC3..JD10 (indices 18..31): GPIO / Hi-Z
        for (std::size_t i = 18u; i < 32u; ++i) {
            pins[i].direction = ipc::PmodPinDir::kHiZ;
            pins[i].level = ipc::PmodPinLevel::kZ;
        }

        if (apply_faults) {
            for (std::size_t i = 0u; i < 32u; ++i) {
                if (demo_pmod_faults_[i] != ipc::PmodPinFault::kNone) {
                    apply_pmod_fault_overlay(pins[i], demo_pmod_faults_[i]);
                }
            }
        }
        return pins;
    }

    // Version-neutral wording unless the client genuinely fell back to IPC v11
    // (visual region not attached); a missing/stale v12 sample is not a v11 fallback.
    const char* pmod_unavailable_label() const noexcept {
        if (!live()) {
            return "Unavailable";
        }
        if (client_ && !client_->visual_attached()) {
            return "Unavailable (IPC v11)";
        }
        return "Unavailable (no visual sample)";
    }

    bool has_valid_pmod_visual() const noexcept {
        return opts_.demo_mode ||
               (live() && has_visual_state_ && ((visual_state_.flags & ipc::kVisualFlagPmodValid) != 0u));
    }

    ipc::PmodPinVisual current_pmod_pin_visual(uint32_t net_id) const noexcept {
        ipc::PmodPinVisual pv{};
        pv.direction = ipc::PmodPinDir::kHiZ;
        pv.level = ipc::PmodPinLevel::kZ;
        if (net_id < ipc::kPmodBaseNetId || net_id >= ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
            return pv;
        }
        const std::size_t idx = static_cast<std::size_t>(net_id - ipc::kPmodBaseNetId);
        if (opts_.demo_mode) {
            return synthesize_demo_pmod_pins()[idx];
        }
        if (has_visual_state_ && live() && ((visual_state_.flags & ipc::kVisualFlagPmodValid) != 0u)) {
            return visual_state_.pmod_pins[idx];
        }
        return pv;
    }

    bool is_pmod_net_probed(uint32_t net_id) const noexcept {
        return std::find(probed_pmod_nets_.begin(), probed_pmod_nets_.end(), net_id) != probed_pmod_nets_.end();
    }

    uint32_t compute_probed_pmod_mask() const noexcept {
        uint32_t mask = 0u;
        for (const uint32_t nid : probed_pmod_nets_) {
            if (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
                mask |= (1u << (nid - ipc::kPmodBaseNetId));
            }
        }
        return mask;
    }

    uint64_t required_probed_channel_mask() const noexcept {
        uint64_t mask = 0ULL;
        for (const uint32_t nid : probed_pmod_nets_) {
            if (nid >= ipc::kPmodBaseNetId && nid < ipc::kPmodBaseNetId + ipc::kPmodPinCount) {
                mask |= (1ULL << nid);
            }
        }
        return mask;
    }

    bool analyzer_is_capturing_or_armed() const noexcept {
        return analyzer_status_.state == AnalyzerState::armed ||
               analyzer_status_.state == AnalyzerState::triggered ||
               analyzer_status_.state == AnalyzerState::freerun ||
               analyzer_status_.state == AnalyzerState::captured;
    }

    bool has_pending_analyzer_command() const noexcept {
        if (pending_arm_deferred_ || pending_arm_req_id_.has_value() || pending_arm_retrying_) {
            return true;
        }
        for (const auto& act : controls_.queue) {
            if (act.message.op == Op::analyzer_configure || act.message.op == Op::analyzer_control) {
                return true;
            }
        }
        return false;
    }

    TriggerConfig build_current_trigger_config() const noexcept {
        TriggerConfig cfg{};
        cfg.kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
        cfg.net_id = static_cast<uint32_t>(std::clamp(
            selected_net_,
            0,
            static_cast<int>(IM_ARRAYSIZE(kCanonicalNetItems)) - 1));
        if (workspace_cfg_.trigger.mask != 0ULL) {
            cfg.mask = workspace_cfg_.trigger.mask;
            cfg.expected = workspace_cfg_.trigger.expected;
        } else {
            cfg.mask = 1ULL;
            cfg.expected = 1ULL;
        }
        cfg.qual_enabled = workspace_cfg_.trigger.qual_enabled;
        cfg.qual_net_id = workspace_cfg_.trigger.qual_net_id;
        cfg.qual_mask = workspace_cfg_.trigger.qual_mask;
        cfg.qual_expected = workspace_cfg_.trigger.qual_expected;
        cfg.channel_mask = analyzer_channel_mask_;
        cfg.post_trigger_limit = workspace_cfg_.trigger.post_trigger_limit ? workspace_cfg_.trigger.post_trigger_limit : 4096u;
        cfg.pause_on_trigger = (pause_on_trigger_ && snapshot_.mode == 0u) ? 1u : 0u;
        return cfg;
    }

    ProbeMaskSyncAction probe_mask_sync_decision() const noexcept {
        ProbeMaskSyncInput in{};
        in.required_mask = required_probed_channel_mask();
        in.status_seq = analyzer_status_.status_seq;
        in.active_mask = analyzer_status_.active_config.channel_mask;
        in.awaiting_status_poll = analyzer_status_fence_.awaiting_poll;
        in.command_pending = has_pending_analyzer_command();
        in.capturing_or_armed = analyzer_is_capturing_or_armed();
        return decide_probe_mask_sync(in);
    }

    bool send_probe_mask_configure() {
        switch (probe_mask_sync_decision()) {
        case ProbeMaskSyncAction::keep_pending:
            pending_probe_mask_sync_ = true;
            return false;
        case ProbeMaskSyncAction::clear:
            pending_probe_mask_sync_ = false;
            return true;
        case ProbeMaskSyncAction::send:
            break;
        }
        const TriggerConfig cfg = widen_probe_config(analyzer_status_.active_config, required_probed_channel_mask());
        // Stay pending after a successful enqueue: the flag is only cleared
        // once a fenced-fresh status (polled after the command ack) shows the
        // mask applied.
        pending_probe_mask_sync_ = true;
        return controls_.command(ipc::pack_analyzer_configure(cfg));
    }

    void toggle_probe_net(uint32_t net_id, bool force_enable = false, bool silent = false) {
        const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
        if (meta == nullptr) {
            return;
        }
        const auto it = std::find(probed_pmod_nets_.begin(), probed_pmod_nets_.end(), net_id);
        if (it != probed_pmod_nets_.end()) {
            if (force_enable) {
                layout_.bottom_open = true;
                scroll_to_probed_net_ = net_id;
                external_dirty_ = true;
                return;
            }
            probed_pmod_nets_.erase(it);
            if (scroll_to_probed_net_.has_value() && *scroll_to_probed_net_ == net_id) {
                scroll_to_probed_net_.reset();
            }
            if (!silent) {
                show_toast(std::string("Removed probe ") + meta->name + " (Net " + std::to_string(net_id) + ")");
            }
            external_dirty_ = true;
            return;
        }
        if (probed_pmod_nets_.size() >= 16u) {
            if (!silent) {
                show_toast("Maximum 16 Pmod probes active", true);
            }
            return;
        }
        probed_pmod_nets_.push_back(net_id);
        layout_.bottom_open = true;
        const float target_bottom = 286.0f + static_cast<float>(std::min<std::size_t>(probed_pmod_nets_.size(), 3u)) * 24.0f;
        if (layout_.bottom_px < target_bottom) {
            layout_.bottom_px = target_bottom;
        }
        scroll_to_probed_net_ = net_id;

        const uint64_t ch_bit = 1ULL << net_id;
        const bool mask_changed = (analyzer_channel_mask_ & ch_bit) == 0ULL;
        analyzer_channel_mask_ |= ch_bit;
        const bool worker_missing_bit = !opts_.demo_mode && live() &&
            (analyzer_status_.status_seq == 0u || (analyzer_status_.active_config.channel_mask & ch_bit) == 0ULL);
        bool deferred_sync = false;
        if ((mask_changed || pending_probe_mask_sync_ || worker_missing_bit) && !opts_.demo_mode && live()) {
            pending_probe_mask_sync_ = true;
            if (!send_probe_mask_configure()) {
                deferred_sync = true;
            }
        }
        if (!silent) {
            if (deferred_sync) {
                show_toast(std::string("Probed ") + meta->name + " locally; worker channel mask will sync when disarmed/re-armed");
            } else {
                show_toast(std::string("Probed ") + meta->name + " (Net " + std::to_string(net_id) + ")");
            }
        }
        external_dirty_ = true;
    }

    void inject_pin_fault(uint32_t net_id, FaultKind kind) {
        const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
        if (meta == nullptr) {
            return;
        }
        if (opts_.demo_mode) {
            const std::size_t idx = static_cast<std::size_t>(net_id - ipc::kPmodBaseNetId);
            demo_pmod_faults_[idx] = pmod_pin_fault_from_kind(kind);
            if (!analyzer_paused_) {
                const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                demo_time_ps_ += 500'000ULL;
                const uint64_t t_ps = demo_time_ps_;
                emit_demo_pmod_pin_events_at(t_ps, idx, idx + 1u);
                if ((t_ps / 1'000'000ULL) != prev_step) {
                    emit_demo_spi_pmod_events();
                }
            }
            show_toast(std::string("Injected ") + std::string(fault_kind_name(kind)) + " on " + meta->name);
            external_dirty_ = true;
        } else if (live()) {
            if (!controls_.command(pack_fault_inject({net_id, kind, 1ULL}))) {
                show_toast("Command queue full: fault request dropped", true);
            } else {
                show_toast(std::string("Fault inject queued: ") + std::string(fault_kind_name(kind)) + " on " + meta->name);
            }
            external_dirty_ = true;
        } else {
            show_toast("Connect to a live worker or use Demo mode to inject faults", true);
        }
    }

    void clear_pin_fault(uint32_t net_id) {
        const PmodPinMeta* meta = find_pmod_pin_meta(net_id);
        if (meta == nullptr) {
            return;
        }
        if (opts_.demo_mode) {
            const std::size_t idx = static_cast<std::size_t>(net_id - ipc::kPmodBaseNetId);
            demo_pmod_faults_[idx] = ipc::PmodPinFault::kNone;
            if (!analyzer_paused_) {
                const uint64_t prev_step = demo_time_ps_ / 1'000'000ULL;
                demo_time_ps_ += 500'000ULL;
                const uint64_t t_ps = demo_time_ps_;
                emit_demo_pmod_pin_events_at(t_ps, idx, idx + 1u);
                if ((t_ps / 1'000'000ULL) != prev_step) {
                    emit_demo_spi_pmod_events();
                }
            }
            show_toast(std::string("Cleared fault on ") + meta->name);
            external_dirty_ = true;
        } else if (live()) {
            if (!controls_.command(pack_fault_clear(net_id))) {
                show_toast("Command queue full: fault request dropped", true);
            } else {
                show_toast(std::string("Fault clear queued on ") + meta->name);
            }
            external_dirty_ = true;
        }
    }

    bool matches_board_highlight(uint32_t ch_net_id) const noexcept {
        const auto& active_hit = scene_.hovered().has_value() ? scene_.hovered() : scene_.selected();
        if (!active_hit.has_value()) {
            return false;
        }
        if (active_hit->kind == PickHit::Kind::PmodPin) {
            return ch_net_id == active_hit->id;
        }
        const PartSpec* part = find_part_by_id(active_hit->id);
        if (part == nullptr) {
            return false;
        }
        switch (part->kind) {
        case PartKind::SlideSwitch:
            return part->interactive && ch_net_id == 16u;
        case PartKind::LedSmd:
            return part->signal_net_id == 18 && ch_net_id == 18u;
        case PartKind::TactButton:
            return part->signal_net_id == 17 && ch_net_id == 17u;
        case PartKind::Heatsink:
            return ch_net_id == 0u;
        case PartKind::PmodHeader2x6:
            if (part->id == 28u) {
                return ch_net_id >= 27u && ch_net_id <= 34u;
            }
            if (part->id == 29u) {
                return (ch_net_id >= 21u && ch_net_id <= 25u) || (ch_net_id >= 35u && ch_net_id <= 42u);
            }
            if (part->id == 30u) {
                return ch_net_id == 10u || ch_net_id == 11u || ch_net_id == 26u ||
                       (ch_net_id >= 43u && ch_net_id <= 50u);
            }
            if (part->id == 31u) {
                return ch_net_id >= 51u && ch_net_id <= 58u;
            }
            return false;
        default:
            return false;
        }
    }

    SceneInput build_scene_input() const noexcept {
        SceneInput in{};
        in.show_pin_overlays = show_pin_overlays_;
        in.probed_pmod_mask = compute_probed_pmod_mask();
        in.cross_highlight_net = hovered_analyzer_net_;
        in.pmod_cards.oled_port = pmod_cards_.oled_port;
        in.pmod_cards.acl_port = pmod_cards_.acl_port;
        in.pmod_cards.acl_pitch_deg = pmod_cards_.acl_pitch_deg;
        in.pmod_cards.acl_roll_deg = pmod_cards_.acl_roll_deg;
        if (opts_.demo_mode) {
            in.pmod_cards.oled_valid = (pmod_cards_.oled_port >= 0);
            in.pmod_cards.oled_display_on = pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on;
            in.pmod_cards.oled_inverted = pmod_oled_demo_.inverted;
            in.pmod_cards.oled_entire_on = pmod_oled_demo_.entire_on;
            in.pmod_cards.oled_contrast = pmod_oled_demo_.contrast;
            in.pmod_cards.oled_frame_seq = static_cast<uint32_t>(pmod_oled_demo_.frame_seq);
        } else if (has_live_pmod_oled_) {
            in.pmod_cards.oled_valid = true;
            in.pmod_cards.oled_display_on = (live_pmod_oled_.display_on != 0u);
            in.pmod_cards.oled_inverted = (live_pmod_oled_.inverted != 0u);
            in.pmod_cards.oled_entire_on = (live_pmod_oled_.entire_on != 0u);
            in.pmod_cards.oled_contrast = live_pmod_oled_.contrast;
            in.pmod_cards.oled_frame_seq = live_pmod_oled_.frame_seq;
        }
        if (opts_.demo_mode) {
            in.switches_val = demo_switches_;
            in.buttons_val = demo_buttons_;
            in.leds_val = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);
            in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
            in.eth_link = demo_eth_link_;
            in.eth_act = demo_eth_act_;
            in.power_good = true;
            in.done_led = demo_done_led_;
            in.has_pmod_visual = true;
            in.pmod_pins = synthesize_demo_pmod_pins();
            return in;
        }
        in.oled_active = oled_.display_on && oled_.vdd_on && oled_.vbat_on;
        if (!has_snapshot_) {
            return in;
        }
        in.switches_val = static_cast<uint8_t>(snapshot_.signals[16].bits & 0xFFu);
        in.switches_x = static_cast<uint8_t>(snapshot_.signals[16].x & 0xFFu);
        in.switches_z = static_cast<uint8_t>(snapshot_.signals[16].z & 0xFFu);
        in.buttons_val = static_cast<uint16_t>(controls_.buttons & 0x1Fu);
        in.leds_val = static_cast<uint8_t>(snapshot_.signals[18].bits & 0xFFu);
        in.leds_x = static_cast<uint8_t>(snapshot_.signals[18].x & 0xFFu);
        in.leds_z = static_cast<uint8_t>(snapshot_.signals[18].z & 0xFFu);
        in.fault_mask_64 = analyzer_status_.active_fault_mask;
        if (has_visual_state_ && live()) {
            in.has_visual_state = true;
            const bool phy_valid = (visual_state_.flags & ipc::kVisualFlagPhyValid) != 0u;
            for (std::size_t i = 0u; i < ipc::kBoardLedCount; ++i) {
                in.led_duty[i] = static_cast<float>(visual_state_.led_duty_q16[i]) / 65535.0f;
            }
            if (!phy_valid) {
                in.led_duty[ipc::kBoardLedEthLink] = 0.0f;
                in.led_duty[ipc::kBoardLedEthAct] = 0.0f;
            }
            in.led_x_mask = visual_state_.led_x_mask;
            in.led_z_mask = visual_state_.led_z_mask;
            in.led_fault_mask = visual_state_.led_fault_mask;
            in.power_good = in.led_duty[ipc::kBoardLedPower] > 0.01f;
            in.done_led = in.led_duty[ipc::kBoardLedDone] > 0.01f;
            in.eth_link = phy_valid && (in.led_duty[ipc::kBoardLedEthLink] > 0.01f);
            in.eth_act = phy_valid && (in.led_duty[ipc::kBoardLedEthAct] > 0.01f);
            if ((visual_state_.flags & ipc::kVisualFlagPmodValid) != 0u) {
                in.has_pmod_visual = true;
                in.pmod_pins = visual_state_.pmod_pins;
            }
        } else {
            in.power_good = snapshot_.state != State::exited;
            in.done_led = snapshot_.boundary > 0u;
            in.eth_link = (snapshot_.mode >= 2u);
            in.eth_act = (snapshot_.mode >= 2u) && ((snapshot_.cycles & 0x10u) != 0u);
        }
        return in;
    }

    void update_debounced_fbo_size(uint32_t target_w, uint32_t target_h) noexcept {
        const uint64_t now = monotonic_ns();
        if (fbo_w_ == 0u || fbo_h_ == 0u) {
            fbo_w_ = target_w;
            fbo_h_ = target_h;
            pending_fbo_w_ = target_w;
            pending_fbo_h_ = target_h;
            last_fbo_apply_ns_ = now;
            return;
        }
        if (target_w != pending_fbo_w_ || target_h != pending_fbo_h_) {
            pending_fbo_w_ = target_w;
            pending_fbo_h_ = target_h;
            pending_fbo_since_ns_ = now;
        }
        if (fbo_w_ != pending_fbo_w_ || fbo_h_ != pending_fbo_h_) {
            const bool settled = (now - pending_fbo_since_ns_) >= 80'000'000ULL;
            const bool drag_cadence = (now - last_fbo_apply_ns_) >= 100'000'000ULL;
            if (settled || drag_cadence) {
                fbo_w_ = pending_fbo_w_;
                fbo_h_ = pending_fbo_h_;
                last_fbo_apply_ns_ = now;
                external_dirty_ = true;
            }
        }
    }

    void seed_demo_waveform() {
        demo_events_.clear();
        demo_spi_last_levels_.reset();
        demo_spi_last_raw_.reset();
        uint64_t t = 0ULL;
        uint64_t seq = 1ULL;

        auto push_ev = [&](uint64_t time_ps, uint32_t net_id, uint8_t width, uint64_t bits, uint64_t x_m = 0ULL, uint64_t z_m = 0ULL) {
            EventSlot ev{};
            ev.time_ps = time_ps;
            ev.sequence = seq++;
            ev.net_id = net_id;
            ev.value.width = width;
            ev.value.bits = bits;
            ev.value.x = x_m;
            ev.value.z = z_m;
            demo_events_.push_back(ev);
        };

        auto push_pmod_ev = [&](uint64_t time_ps, std::size_t idx, uint8_t base_level) {
            ipc::PmodPinVisual pv{};
            pv.level = base_level;
            if (demo_pmod_faults_[idx] != ipc::PmodPinFault::kNone) {
                apply_pmod_fault_overlay(pv, demo_pmod_faults_[idx]);
            }
            const uint64_t b = (pv.level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
            const uint64_t xm = (pv.level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
            const uint64_t zm = (pv.level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
            push_ev(time_ps, ipc::kPmodBaseNetId + static_cast<uint32_t>(idx), 1u, b, xm, zm);
        };

        const uint8_t final_sw = demo_switches_;
        const uint8_t final_ld = static_cast<uint8_t>(demo_switches_ ^ demo_press_count_);

        // Initial bus, SPI, I2C & Pmod JA..JD states at t = 0
        push_ev(0ULL, 16u, 8u, 0x00u);
        push_ev(0ULL, 18u, 8u, 0x00u);
        push_ev(0ULL, 22u, 1u, 1u);
        push_ev(0ULL, 23u, 1u, 0u);
        push_ev(0ULL, 10u, 1u, 1u);
        push_ev(0ULL, 11u, 1u, 1u);
        for (std::size_t b = 0u; b < 8u; ++b) {
            push_pmod_ev(0ULL, b, ipc::PmodPinLevel::kLow);
        }
        push_pmod_ev(0ULL, 8u, ipc::PmodPinLevel::kHigh);  // JB1 SPI_CS_N
        push_pmod_ev(0ULL, 9u, ipc::PmodPinLevel::kLow);   // JB2 SPI_MOSI
        push_pmod_ev(0ULL, 10u, ipc::PmodPinLevel::kLow);  // JB3 SPI_MISO
        push_pmod_ev(0ULL, 11u, ipc::PmodPinLevel::kLow);  // JB4 SPI_SCLK
        for (std::size_t b = 0u; b < 4u; ++b) {
            push_pmod_ev(0ULL, 12u + b, ipc::PmodPinLevel::kLow);
        }
        push_pmod_ev(0ULL, 16u, ipc::PmodPinLevel::kHigh); // JC1 I2C_SCL
        push_pmod_ev(0ULL, 17u, ipc::PmodPinLevel::kHigh); // JC2 I2C_SDA
        for (std::size_t i = 18u; i < 32u; ++i) {
            push_pmod_ev(0ULL, i, ipc::PmodPinLevel::kZ);
        }

        for (int i = 0; i < 64; ++i) {
            push_ev(t, 0u, 1u, static_cast<uint64_t>(i & 1));

            if (i == 12) {
                push_ev(t, 16u, 8u, 0x3Cu);
                push_ev(t, 18u, 8u, 0x3Cu);
                for (std::size_t b = 0u; b < 8u; ++b) {
                    push_pmod_ev(t, b, ((0x3Cu >> b) & 1u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
                }
            } else if (i == 28) {
                push_ev(t, 16u, 8u, 0x5Au);
                push_ev(t, 18u, 8u, 0x5Au);
                for (std::size_t b = 0u; b < 8u; ++b) {
                    push_pmod_ev(t, b, ((0x5Au >> b) & 1u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
                }
            } else if (i == 44) {
                push_ev(t, 16u, 8u, final_sw);
                push_ev(t, 18u, 8u, final_ld);
                for (std::size_t b = 0u; b < 8u; ++b) {
                    push_pmod_ev(t, b, ((final_ld >> b) & 1u) ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
                }
            }

            if (i % 4 == 0) {
                const uint64_t sclk = static_cast<uint64_t>((i / 4) & 1);
                push_ev(t, 21u, 1u, sclk);
                push_pmod_ev(t, 11u, sclk ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
            }
            if (i == 4 || i == 60) {
                const uint64_t cs_n = (i == 4) ? 0u : 1u;
                push_ev(t, 22u, 1u, cs_n);
                push_pmod_ev(t, 8u, cs_n ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
            }
            if (i >= 4 && i < 60 && (i % 8 == 0)) {
                const uint64_t mosi = static_cast<uint64_t>((0xA5u >> ((i / 8) & 7)) & 1u);
                push_ev(t, 23u, 1u, mosi);
                push_pmod_ev(t, 9u, mosi ? ipc::PmodPinLevel::kHigh : ipc::PmodPinLevel::kLow);
            }
            t += 1'000'000ULL;
        }
        demo_time_ps_ = t;
        const auto end_pins = synthesize_demo_pmod_pins();
        demo_spi_last_levels_.emplace();
        for (std::size_t k = 0u; k < 4u; ++k) {
            const std::size_t idx = 8u + k;
            const auto& pv = end_pins[idx];
            (*demo_spi_last_levels_)[k] = pv.level;
            const uint64_t b = (pv.level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
            const uint64_t xm = (pv.level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
            const uint64_t zm = (pv.level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
            push_ev(demo_time_ps_, ipc::kPmodBaseNetId + static_cast<uint32_t>(idx), 1u, b, xm, zm);
        }
        // Raw SPI source nets are recorded fault-free at the same timestamp as
        // their JB pin aliases; pin faults only affect the aliases.
        const auto end_raw = synthesize_demo_pmod_pins(false);
        demo_spi_last_raw_.emplace();
        for (std::size_t k = 0u; k < 4u; ++k) {
            const uint8_t level = end_raw[8u + k].level;
            (*demo_spi_last_raw_)[k] = level;
            if (kDemoSpiRawNets[k] != 0u) {
                push_ev(demo_time_ps_, kDemoSpiRawNets[k], 1u, (level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL);
            }
        }
        view_start_ps_ = 0ULL;
        view_end_ps_ = std::max<uint64_t>(t, 64'000'000ULL);
        base_span_ps_ = view_end_ps_ - view_start_ps_;
    }

    // Drops the oldest `drop_count` demo events while preserving each channel's
    // effective value at the new history boundary: any channel that would lose
    // all samples at or before the boundary (e.g. a signal held since its seeded
    // t=0 event) gets one baseline event re-inserted at the boundary timestamp.
    // Baselines keep their original (smaller) sequence numbers, so ordering by
    // (time, sequence) stays valid and back().sequence stays monotonic.
    void trim_demo_history(std::size_t drop_count) {
        if (drop_count == 0u || demo_events_.empty()) {
            return;
        }
        if (drop_count >= demo_events_.size()) {
            demo_events_.clear();
            return;
        }
        const auto split = demo_events_.begin() + static_cast<std::ptrdiff_t>(drop_count);
        const uint64_t boundary_ps = split->time_ps;

        std::map<uint32_t, EventSlot> last_dropped;
        for (auto it = demo_events_.begin(); it != split; ++it) {
            last_dropped[it->net_id] = *it;
        }
        for (auto it = split; it != demo_events_.end() && !last_dropped.empty(); ++it) {
            if (it->time_ps > boundary_ps) {
                break;
            }
            last_dropped.erase(it->net_id);
        }

        std::vector<EventSlot> baselines;
        baselines.reserve(last_dropped.size());
        for (auto& [net_id, ev] : last_dropped) {
            (void)net_id;
            ev.time_ps = boundary_ps;
            baselines.push_back(ev);
        }
        std::sort(baselines.begin(), baselines.end(), [](const EventSlot& a, const EventSlot& b) {
            return a.sequence < b.sequence;
        });

        demo_events_.erase(demo_events_.begin(), split);
        demo_events_.insert(demo_events_.begin(), baselines.begin(), baselines.end());
    }

    void append_demo_event_at(uint64_t t_ps, uint32_t net_id, uint64_t bits, uint64_t x_m = 0ULL, uint64_t z_m = 0ULL) {
        if (analyzer_paused_) {
            return;
        }
        EventSlot ev{};
        ev.time_ps = t_ps;
        ev.sequence = demo_events_.empty() ? 1ULL : (demo_events_.back().sequence + 1ULL);
        ev.net_id = net_id;
        ev.value.width = (net_id == 16u || net_id == 18u || net_id == 17u) ? 8u : 1u;
        ev.value.bits = bits;
        ev.value.x = x_m;
        ev.value.z = z_m;
        demo_events_.push_back(ev);
        if (demo_events_.size() > 4096u) {
            trim_demo_history(512u);
        }
        if (t_ps > view_end_ps_) {
            view_end_ps_ = t_ps + 2'000'000ULL;
        }
    }

    void emit_demo_pmod_pin_events_at(uint64_t t_ps, std::size_t idx_begin, std::size_t idx_end) {
        if (analyzer_paused_) {
            return;
        }
        const auto pins = synthesize_demo_pmod_pins();
        const std::size_t end_clamped = std::min<std::size_t>(idx_end, pins.size());
        for (std::size_t i = idx_begin; i < end_clamped; ++i) {
            const auto& pv = pins[i];
            const uint64_t b = (pv.level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
            const uint64_t xm = (pv.level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
            const uint64_t zm = (pv.level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
            append_demo_event_at(t_ps, ipc::kPmodBaseNetId + static_cast<uint32_t>(i), b, xm, zm);
            if (demo_spi_last_levels_.has_value() && i >= 8u && i < 12u) {
                (*demo_spi_last_levels_)[i - 8u] = pv.level;
            }
        }
    }

    // Records the fault-free SPI source nets (CS_N/MOSI/SCLK) that back the JB1..JB4
    // pin aliases. Pin faults never apply to these raw nets.
    void emit_demo_spi_raw_sources_at(uint64_t t_ps, bool force) {
        if (analyzer_paused_) {
            return;
        }
        const auto raw = synthesize_demo_pmod_pins(false);
        for (std::size_t k = 0u; k < 4u; ++k) {
            const uint8_t level = raw[8u + k].level;
            if (kDemoSpiRawNets[k] != 0u &&
                (force || !demo_spi_last_raw_.has_value() || (*demo_spi_last_raw_)[k] != level)) {
                append_demo_event_at(t_ps, kDemoSpiRawNets[k], (level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL);
            }
        }
        if (!demo_spi_last_raw_.has_value()) {
            demo_spi_last_raw_.emplace();
        }
        for (std::size_t k = 0u; k < 4u; ++k) {
            (*demo_spi_last_raw_)[k] = raw[8u + k].level;
        }
    }

    // Samples sw/btn/led, all 32 Pmod pins and the raw SPI source nets at a fresh timestamp.
    // Used when demo inputs change outside the toggle/press paths (analyzer resume after a
    // freeze, workspace preset load): history recorded earlier is left untouched. A no-op
    // while Freeze is active; resume records the baseline instead.
    void record_demo_baseline() {
        if (!opts_.demo_mode || analyzer_paused_) {
            return;
        }
        demo_time_ps_ += 500'000ULL;
        const uint64_t t_ps = demo_time_ps_;
        append_demo_event_at(t_ps, 16u, demo_switches_);
        append_demo_event_at(t_ps, 17u, demo_buttons_);
        append_demo_event_at(t_ps, 18u, static_cast<uint8_t>(demo_switches_ ^ demo_press_count_));
        emit_demo_pmod_pin_events_at(t_ps, 0u, ipc::kPmodPinCount);
        emit_demo_spi_raw_sources_at(t_ps, true);
        external_dirty_ = true;
    }

    void set_analyzer_paused(bool paused) {
        if (analyzer_paused_ == paused) {
            return;
        }
        analyzer_paused_ = paused;
        external_dirty_ = true;
        if (!paused) {
            record_demo_baseline();
        }
    }

    void emit_demo_spi_pmod_events() {
        if (analyzer_paused_) {
            return;
        }
        emit_demo_spi_raw_sources_at(demo_time_ps_, false);
        const auto pins = synthesize_demo_pmod_pins();
        for (std::size_t k = 0u; k < 4u; ++k) {
            const std::size_t idx = 8u + k;
            const uint8_t level = pins[idx].level;
            if (demo_spi_last_levels_.has_value() && (*demo_spi_last_levels_)[k] == level) {
                continue;
            }
            const uint64_t b = (level == ipc::PmodPinLevel::kHigh) ? 1ULL : 0ULL;
            const uint64_t xm = (level == ipc::PmodPinLevel::kX) ? 1ULL : 0ULL;
            const uint64_t zm = (level == ipc::PmodPinLevel::kZ) ? 1ULL : 0ULL;
            append_demo_event_at(demo_time_ps_, ipc::kPmodBaseNetId + static_cast<uint32_t>(idx), b, xm, zm);
        }
        if (!demo_spi_last_levels_.has_value()) {
            demo_spi_last_levels_.emplace();
        }
        for (std::size_t k = 0u; k < 4u; ++k) {
            (*demo_spi_last_levels_)[k] = pins[8u + k].level;
        }
    }

    void draw_top_bar(const Rect& r) {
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
        // Crisp bottom hairline border
        dl->AddLine(ImVec2(r.x, r.y + r.h - 1.0f), ImVec2(r.x + r.w, r.y + r.h - 1.0f), ui::to_imu32(t.border), 1.0f);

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

        const char* status_lbl = "DEMO";
        ColorRgba status_dot = t.accent_live;
        if (opts_.demo_mode) {
            status_lbl = "DEMO";
            status_dot = demo_running_ ? t.accent_live : t.accent_primary;
        } else if (!client_) {
            status_lbl = "OFFLINE";
            status_dot = t.accent_danger;
        } else if (!has_snapshot_) {
            status_lbl = "SYNCING";
            status_dot = t.accent_primary;
        } else if (snapshot_.state == State::paused) {
            status_lbl = "PAUSED";
            status_dot = t.accent_primary;
        } else {
            status_lbl = "LIVE";
            status_dot = t.accent_live;
        }
        ImGui::SetCursorScreenPos(ImVec2(lx, std::round(mid_y - ui_ctx_.px(11.0f))));
        ui::status_chip(ui_ctx_, status_lbl, status_dot);
        const float left_end_x = ImGui::GetItemRectMax().x + ui_ctx_.px(14.0f);

        // ---- Right Cluster: Command Palette Field + Analyzer|Inspector Pill + Theme + Overflow ----
        const bool show_cmd_field = (r.w >= ui_ctx_.px(1160.0f));
        const float cmd_w = show_cmd_field ? ui_ctx_.px(210.0f) : ui_ctx_.px(32.0f);
        const float ctrl_h = ui_ctx_.px(32.0f);
        const float ctrl_y = std::round(mid_y - ctrl_h * 0.5f);
        const float icon_sz = ui_ctx_.px(32.0f);
        const float gap_sm = ui_ctx_.px(6.0f);
        const float gap_md = ui_ctx_.px(10.0f);

        static constexpr std::array<const char*, 2> kDrawerLabels{"Analyzer", "Inspector"};
        static constexpr std::array<const char*, 2> kDrawerTips{"Toggle Logic Analyzer", "Toggle Hardware Inspector"};
        ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
        const float drawers_w = ui_ctx_.px(9.0f) +
                                (ImGui::CalcTextSize(kDrawerLabels[0]).x + ui_ctx_.px(24.0f)) +
                                (ImGui::CalcTextSize(kDrawerLabels[1]).x + ui_ctx_.px(24.0f));
        ImGui::PopFont();

        const float right_group_w = cmd_w + gap_md + drawers_w + gap_md + icon_sz + gap_sm + icon_sz;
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
            const ColorRgba fbg = ui::lerp_rgba(t.surface2, t.surface3, ht);
            dl->AddRectFilled(fp0, fp1, ui::to_imu32(fbg), ui_ctx_.px(7.0f));
            dl->AddRect(fp0, fp1, ui::to_imu32(hovered ? t.text_muted : t.border), ui_ctx_.px(7.0f), ImDrawFlags_None, 1.0f);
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
            dl->AddRectFilled(kp0, kp1, ui::to_imu32(t.surface3), ui_ctx_.px(4.5f));
            dl->AddRect(kp0, kp1, ui::to_imu32(t.border), ui_ctx_.px(4.5f), ImDrawFlags_None, 1.0f);
            dl->AddText(
                ImVec2(std::round(kp0.x + (kw - ksz.x) * 0.5f), std::round(kp0.y + (kh - ksz.y) * 0.5f)),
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
            if (ui::pill_button(
                    ui_ctx_,
                    "##TopRunPause",
                    is_running ? "Pause" : "Run",
                    is_running,
                    is_running ? ui::IconId::Pause : ui::IconId::Play,
                    false,
                    !can_run,
                    is_running ? "Pause Simulation (F8)" : "Run Simulation (F6)",
                    34.0f,
                    90.0f,
                    true,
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
                const ImVec2 cp0(cx, t_y);
                const ImVec2 cp1(cx + clk_pill_w, t_y + ui_ctx_.px(34.0f));
                dl->AddRectFilled(cp0, cp1, ui::to_imu32(t.surface2), ui_ctx_.px(7.0f));
                dl->AddRect(cp0, cp1, ui::to_imu32(t.border), ui_ctx_.px(7.0f), ImDrawFlags_None, 1.0f);

                const float dot_r = ui_ctx_.px(3.0f); // 6 px diameter live dot
                const ImVec2 dot_c(cp0.x + ui_ctx_.px(12.0f) + dot_r, mid_y);
                const ColorRgba dot_col = is_running ? t.accent_live : (can_run ? t.accent_primary : t.text_muted);
                dl->AddCircleFilled(dot_c, dot_r * 1.7f, ui::to_imu32(dot_col, 0.24f), 14);
                dl->AddCircleFilled(dot_c, dot_r, ui::to_imu32(dot_col), 14);

                ImGui::PushFont(clk_font, ui_ctx_.font_px(15));
                dl->AddText(
                    ImVec2(std::round(cp1.x - clk_sz.x - ui_ctx_.px(11.0f)), std::round(mid_y - clk_sz.y * 0.5f)),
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

    void draw_viewport(const Rect& r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io, float dt_s) {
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
                } else if (current_hover->card_part_id == kPmodCardPartIdOled) {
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
                mark_pmod_cards_edited();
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

    void show_toast(std::string message, bool is_error = false, float duration_s = 2.5f) {
        toast_msg_ = std::move(message);
        toast_is_error_ = is_error;
        toast_remaining_s_ = is_error ? std::max(duration_s, 4.5f) : duration_s;
        external_dirty_ = true;
    }

    void export_viewport_screenshot() {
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

    struct CalloutDetails {
        std::string badge;
        std::string title;
        std::string status_line;
        std::string fault_badge;
        bool probed_badge{false};
        uint8_t logic_level{ipc::PmodPinLevel::kLow};
        bool has_logic_level{false};
        std::string hint;
        Vec3 world_anchor{};
    };

    std::optional<CalloutDetails> describe_hover_callout(const PickHit& hit) const {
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
                dst += " · ";
                dst.append(part->pin_label);
            }
        };

        switch (part->kind) {
        case PartKind::SlideSwitch:
            if (part->interactive && part->bit_index >= 0) {
                d.title = "Slide Switch";
                append_pin(d.title);
                d.title += " · ";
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
            d.title = "128x32 OLED · SPI Display";
            d.hint = "Click to open Pmod OLED";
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

    void draw_hover_leader_callout(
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
        fg->AddRectFilled(cp0, cp1, ui::to_imu32(t.hud_glass.with_alpha(t.is_dark ? 0.95f : 0.97f)), rounding);
        fg->AddRect(cp0, cp1, ui::to_imu32(t.border), rounding, ImDrawFlags_None, 1.0f);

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
                const ColorRgba cyan = ColorRgba::from_hex_string("#38BDF8");
                fg->AddRectFilled(pp0, pp1, ui::to_imu32(cyan.with_alpha(t.is_dark ? 0.22f : 0.16f)), ui_ctx_.px(4.0f));
                fg->AddRect(pp0, pp1, ui::to_imu32(cyan.with_alpha(0.80f)), ui_ctx_.px(4.0f), ImDrawFlags_None, 1.0f);
                fg->AddText(
                    ImVec2(std::round(pp0.x + tag_px), std::round(pp0.y + (ph - probed_sz.y) * 0.5f)),
                    ui::to_imu32(t.is_dark ? cyan : ColorRgba::from_hex_string("#0284C7")),
                    "PROBED");
                mx += pw + tag_gap;
            }
            if (!details->fault_badge.empty()) {
                const float fw = fault_sz.x + tag_px * 2.0f;
                const float fh = fault_sz.y + ui_ctx_.px(3.0f);
                const ImVec2 fp0(std::round(mx), std::round(row_y + (mid_row_h - fh) * 0.5f));
                const ImVec2 fp1(fp0.x + fw, fp0.y + fh);
                const ColorRgba crimson = ColorRgba::from_hex_string("#EF4444");
                fg->AddRectFilled(fp0, fp1, ui::to_imu32(crimson.with_alpha(t.is_dark ? 0.26f : 0.18f)), ui_ctx_.px(4.0f));
                fg->AddRect(fp0, fp1, ui::to_imu32(crimson.with_alpha(0.88f)), ui_ctx_.px(4.0f), ImDrawFlags_None, 1.0f);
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

    void draw_viewport_overlays(const Rect& vp_r, const Rect& safe_r, const SceneFrame& frame, const ImGuiIO& io) {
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
        pdl->AddRectFilled(p0, p1, ui::to_imu32(t.hud_glass.with_alpha(bg_alpha)), pill_r);
        pdl->AddRect(p0, p1, ui::to_imu32(t.border), pill_r, ImDrawFlags_None, 1.0f);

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
        pdl->AddLine(
            ImVec2(std::round(cx), std::round(pill_mid_y - ui_ctx_.px(10.0f))),
            ImVec2(std::round(cx), std::round(pill_mid_y + ui_ctx_.px(10.0f))),
            ui::to_imu32(t.border),
            div_w);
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
            pdl->AddLine(
                ImVec2(std::round(cx), std::round(pill_mid_y - ui_ctx_.px(10.0f))),
                ImVec2(std::round(cx), std::round(pill_mid_y + ui_ctx_.px(10.0f))),
                ui::to_imu32(t.border),
                div_w);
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
                fg->AddRectFilled(bp0, bp1, ui::to_imu32(t.hud_glass), ui_ctx_.px(8.0f));
                fg->AddRect(bp0, bp1, ui::to_imu32(t.border), ui_ctx_.px(8.0f), ImDrawFlags_None, 1.0f);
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
        if (show_telemetry_) {
            const auto& st = renderer_.stats();
            char stats_buf[256];
            char aa_buf[32];
            if (st.msaa_samples > 1u) {
                std::snprintf(aa_buf, sizeof(aa_buf), "GPU %uxMSAA", st.msaa_samples);
            } else if (st.tier == QualityTier::Gpu) {
                std::snprintf(aa_buf, sizeof(aa_buf), "GPU FXAA");
            } else {
                std::snprintf(aa_buf, sizeof(aa_buf), "SW FXAA");
            }
            std::snprintf(
                stats_buf, sizeof(stats_buf),
                "%ux%u \xC2\xB7 %u tris \xC2\xB7 PCB %upx%s \xC2\xB7 Sh %u \xC2\xB7 %s \xC2\xB7 %s \xC2\xB7 %.0f fps",
                st.fbo_w, st.fbo_h, st.triangles, st.pcb_tex_res,
                st.pcb_baked ? "" : " (bake)",
                st.shadow_map_res,
                aa_buf,
                fonts_.backend ? fonts_.backend : "builtin",
                opts_.deterministic ? 60.0f : io.Framerate);

            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            const ImVec2 st_sz = ImGui::CalcTextSize(stats_buf);
            const ImVec2 tp1(safe_r.x + safe_r.w - ui_ctx_.px(14.0f), safe_r.y + ui_ctx_.px(12.0f) + st_sz.y + ui_ctx_.px(10.0f));
            const ImVec2 tp0(tp1.x - st_sz.x - ui_ctx_.px(18.0f), safe_r.y + ui_ctx_.px(12.0f));
            if (tp0.x > safe_r.x + ui_ctx_.px(10.0f)) {
                ImDrawList* fg = ImGui::GetForegroundDrawList();
                ui::draw_soft_shadow(fg, tp0, tp1, ui_ctx_.px(7.0f), t.shadow_color, ui_ctx_.px(8.0f), ui_ctx_.px(2.0f));
                fg->AddRectFilled(tp0, tp1, ui::to_imu32(t.hud_glass), ui_ctx_.px(7.0f));
                fg->AddRect(tp0, tp1, ui::to_imu32(t.border), ui_ctx_.px(7.0f), ImDrawFlags_None, 1.0f);
                fg->AddText(
                    ImVec2(std::round(tp0.x + ui_ctx_.px(9.0f)), std::round(tp0.y + ui_ctx_.px(5.0f))),
                    ui::to_imu32(t.text_secondary),
                    stats_buf);
            }
            ImGui::PopFont();
        }

        // ---- 4. Bottom-Right Studio Toast Notification ----
        if (toast_remaining_s_ > 0.0f && !toast_msg_.empty()) {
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
            fg->AddRectFilled(tp0, tp1, ui::to_imu32(t.hud_glass.with_alpha(0.96f * alpha)), ui_ctx_.px(8.0f));
            const ColorRgba border_col = toast_is_error_ ? t.accent_danger : t.border;
            fg->AddRect(tp0, tp1, ui::to_imu32(border_col, alpha), ui_ctx_.px(8.0f), ImDrawFlags_None, toast_is_error_ ? 1.5f : 1.0f);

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

    std::string format_pick_badge(const std::optional<PickHit>& hit) const {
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
            return std::string("Pmod Card \xC2\xB7 Port ") + pname;
        }
        if (hit->kind == PickHit::Kind::PmodPin) {
            const auto pins = pmod_pin_specs();
            for (const auto& pin : pins) {
                if (pin.net_id == hit->id) {
                    char buf[96];
                    std::snprintf(
                        buf, sizeof(buf),
                        "%.*s Pin %u · Net %u · %s",
                        static_cast<int>(pin.port_name.size()), pin.port_name.data(),
                        static_cast<unsigned>(pin.pin_number),
                        pin.net_id,
                        format_net_bit(pin.net_id, 0u).c_str());
                    return buf;
                }
            }
            return "Pmod Pin · Net " + std::to_string(hit->id);
        }
        const PartSpec* part = find_part_by_id(hit->id);
        if (part == nullptr) {
            return "Part #" + std::to_string(hit->id);
        }
        std::string out(part->name);
        if (!part->pin_label.empty()) {
            out += " · ";
            out.append(part->pin_label);
        }
        if (part->signal_net_id >= 0) {
            out += " · Net " + std::to_string(part->signal_net_id);
            if (part->bit_index >= 0) {
                out += " = " + format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index));
            }
        }
        return out;
    }

    std::string format_net_bit(uint32_t net_id, uint32_t bit) const {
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

    void draw_bottom_splitter(const Rect& r, float current_bottom_px, float win_h, float dpi_scale) {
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

    void draw_right_splitter(const Rect& r, float current_right_px, float win_w, float dpi_scale) {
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

    void draw_bottom_drawer(const Rect& r) {
        const ThemeTokens& t = *ui_ctx_.theme;
        if (ImDrawList* bg_dl = ImGui::GetBackgroundDrawList()) {
            ui::draw_soft_shadow(
                bg_dl,
                ImVec2(r.x, r.y),
                ImVec2(r.x + r.w, r.y + r.h),
                0.0f,
                t.shadow_color,
                ui_ctx_.px(12.0f),
                -ui_ctx_.px(2.0f));
        }

        const float pad = ui_ctx_.px(12.0f);
        const float tb_h = ui_ctx_.px(36.0f);
        const float ctrl_h = ui_ctx_.px(30.0f);
        const float row_step = ui_ctx_.px(36.0f);
        const float tb_mid_offset = tb_h * 0.5f;
        const float ruler_h = ui_ctx_.px(24.0f);
        const float min_wave_h = ruler_h + ui_ctx_.px(96.0f);

        const bool is_live = live();
        const bool is_armed = opts_.demo_mode
            ? demo_armed_
            : (is_live && (analyzer_status_.state == AnalyzerState::armed || analyzer_status_.state == AnalyzerState::triggered));
        const bool is_freerun = opts_.demo_mode
            ? demo_freerun_
            : (is_live && analyzer_status_.state == AnalyzerState::freerun);

        const char* st_badge = opts_.demo_mode ? (demo_armed_ ? "ARMED" : "TRACE") : "OFFLINE";
        ColorRgba st_dot = t.text_muted;
        if (opts_.demo_mode) {
            st_dot = demo_armed_ ? t.accent_primary : t.accent_live;
        } else if (!has_snapshot_) {
            st_badge = "OFFLINE";
            st_dot = t.accent_danger;
        } else {
            switch (analyzer_status_.state) {
            case AnalyzerState::disarmed:  st_badge = "DISARMED"; st_dot = t.text_muted; break;
            case AnalyzerState::freerun:   st_badge = "FREE-RUN"; st_dot = t.accent_live; break;
            case AnalyzerState::armed:     st_badge = "ARMED"; st_dot = t.accent_primary; break;
            case AnalyzerState::triggered: st_badge = "TRIGGERED"; st_dot = t.accent_primary; break;
            case AnalyzerState::captured:  st_badge = "CAPTURED"; st_dot = t.accent_live; break;
            }
        }

        static constexpr std::array<const char*, 2> kCapModeLabels{"Single", "Free-run"};
        static constexpr std::array<const char*, 2> kCapModeTips{
            "Single-shot capture on trigger",
            "Continuous free-run waveform streaming",
        };
        const char* arm_lbl = is_armed ? "Armed \xC2\xB7 Disarm" : "Arm";
        const char* arm_tip = is_armed ? "Disarm active trigger (A)" : "Arm trigger capture (A)";

        // Measure trigger-group and view-group controls accurately so narrow drawers never clip
        ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
        ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
        const float chip_w = ui_ctx_.px(18.0f + 6.4f + 6.0f) + ImGui::CalcTextSize(st_badge).x;
        ImGui::PopFont();

        ImGui::PushFont(f_semi, ui_ctx_.font_px(13));
        const float mode_w = ui_ctx_.px(6.0f) +
                             (ImGui::CalcTextSize(kCapModeLabels[0]).x + ui_ctx_.px(24.0f)) +
                             (ImGui::CalcTextSize(kCapModeLabels[1]).x + ui_ctx_.px(24.0f));
        const float arm_w = ui_ctx_.px(24.0f) + ImGui::CalcTextSize(arm_lbl).x;
        ImGui::PopFont();

        const char* freeze_lbl = analyzer_paused_ ? "Frozen" : "Freeze";
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        const ImVec2 on_sz = ImGui::CalcTextSize("on");
        const float freeze_w = ui_ctx_.px(24.0f + 14.0f + 6.0f) + ImGui::CalcTextSize(freeze_lbl).x;
        const float fit_w = ui_ctx_.px(24.0f) + ImGui::CalcTextSize("Fit").x;
        const float clear_w = ui_ctx_.px(24.0f + 14.0f + 6.0f) + ImGui::CalcTextSize("Clear").x;
        ImGui::PopFont();

        const float combo_gap = ui_ctx_.px(7.0f);
        const float on_block_w = combo_gap + on_sz.x + combo_gap;
        const float l_gap = ui_ctx_.px(8.0f);
        const float r_gap = ui_ctx_.px(6.0f);
        const float zoom_btn_w = ui_ctx_.px(32.0f);

        struct ToolbarLayoutMetrics {
            float sig_combo_w{0.0f};
            float edge_combo_w{0.0f};
            float trig_pair_w{0.0f};
            float zoom_mid_w{0.0f};
            float zoom_grp_w{0.0f};
            float right_single_w{0.0f};
            bool single_row{false};
            int row_count{1};
        };
        auto measure_toolbar_layout = [&](float avail_w) -> ToolbarLayoutMetrics {
            ToolbarLayoutMetrics m{};
            const bool compact_combos = (avail_w < ui_ctx_.px(980.0f));
            m.sig_combo_w = ui_ctx_.px(compact_combos ? 132.0f : 180.0f);
            m.edge_combo_w = ui_ctx_.px(compact_combos ? 100.0f : 130.0f);
            if (m.sig_combo_w + on_block_w + m.edge_combo_w > avail_w) {
                const float budget = std::max(ui_ctx_.px(128.0f), avail_w - on_block_w);
                const float min_combo = ui_ctx_.px(64.0f);
                m.sig_combo_w = std::max(min_combo, std::min(std::floor(budget * 0.56f), budget - min_combo));
                m.edge_combo_w = budget - m.sig_combo_w;
            }
            m.trig_pair_w = m.sig_combo_w + on_block_w + m.edge_combo_w;
            m.zoom_mid_w = ui_ctx_.px(compact_combos ? 46.0f : 52.0f);
            m.zoom_grp_w = zoom_btn_w * 2.0f + m.zoom_mid_w;

            const float left_single_w = chip_w + l_gap + mode_w + l_gap + arm_w + l_gap + m.trig_pair_w;
            m.right_single_w = freeze_w + r_gap + m.zoom_grp_w + r_gap + fit_w + r_gap + clear_w;
            m.single_row = (left_single_w + ui_ctx_.px(10.0f) + m.right_single_w <= avail_w + 0.5f);
            if (m.single_row) {
                m.row_count = 1;
                return m;
            }

            float sim_x = 0.0f;
            int rows = 1;
            auto sim_next = [&](float item_w, float item_gap) {
                if (sim_x > 0.5f && (sim_x + item_w) > (avail_w + 0.5f)) {
                    sim_x = 0.0f;
                    ++rows;
                }
                sim_x += item_w + item_gap;
            };
            sim_next(chip_w, l_gap);
            sim_next(mode_w, l_gap);
            sim_next(arm_w, l_gap);
            sim_next(m.trig_pair_w, l_gap);
            if (sim_x > 0.5f && (sim_x + m.right_single_w) > (avail_w + 0.5f)) {
                sim_x = 0.0f;
                ++rows;
            }
            sim_next(freeze_w, r_gap);
            sim_next(m.zoom_grp_w, r_gap);
            sim_next(fit_w, r_gap);
            sim_next(clear_w, 0.0f);
            m.row_count = rows;
            return m;
        };

        const float inner_h = r.h - 2.0f * pad;
        const float no_sb_tb_w = std::max(ui_ctx_.px(160.0f), r.w - 2.0f * pad);
        const ToolbarLayoutMetrics est_tb = measure_toolbar_layout(no_sb_tb_w);
        const float est_toolbar_h = ui_ctx_.px(44.0f) + static_cast<float>(est_tb.row_count - 1) * row_step;
        const bool drawer_cramped = (inner_h - est_toolbar_h) < min_wave_h;

        ImGuiWindowFlags drawer_flags =
            ImGuiWindowFlags_NoDecoration |
            ImGuiWindowFlags_NoMove |
            ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollWithMouse;
        if (!drawer_cramped) {
            drawer_flags |= ImGuiWindowFlags_NoScrollbar;
        }

        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(pad, pad));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.98f));
        ImGui::Begin("##BottomAnalyzer", nullptr, drawer_flags);
        if (!drawer_cramped && ImGui::GetScrollY() != 0.0f) {
            ImGui::SetScrollY(0.0f);
        }

        ImDrawList* win_dl = ImGui::GetWindowDrawList();
        // Crisp structural top & right hairlines flush to viewport and right sidebar
        win_dl->AddLine(ImVec2(r.x, r.y + 0.5f), ImVec2(r.x + r.w, r.y + 0.5f), ui::to_imu32(t.border), 1.0f);
        if (layout_.right_open) {
            win_dl->AddLine(ImVec2(r.x + r.w - 0.5f, r.y), ImVec2(r.x + r.w - 0.5f, r.y + r.h), ui::to_imu32(t.border), 1.0f);
        }

        const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;

        constexpr uint64_t kMaxViewSpanPs = 100'000'000'000'000ULL;
        constexpr uint64_t kMaxU64 = std::numeric_limits<uint64_t>::max();
        auto apply_view_range = [&](uint64_t start_ps, uint64_t new_span) {
            const uint64_t clamped_span = std::clamp<uint64_t>(new_span, 1000ULL, kMaxViewSpanPs);
            view_start_ps_ = std::min(start_ps, kMaxU64 - clamped_span);
            view_end_ps_ = view_start_ps_ + clamped_span;
        };

        auto fit_waveform = [&]() {
            if (!events.empty()) {
                uint64_t mn = events.front().time_ps;
                uint64_t mx = events.back().time_ps;
                for (const auto& ev : events) {
                    mn = std::min(mn, ev.time_ps);
                    mx = std::max(mx, ev.time_ps);
                }
                const uint64_t min_end = (mn <= kMaxU64 - 100'000ULL) ? (mn + 100'000ULL) : kMaxU64;
                view_start_ps_ = mn;
                view_end_ps_ = std::max<uint64_t>(mx, min_end);
                base_span_ps_ = std::max<uint64_t>(1000ULL, view_end_ps_ - view_start_ps_);
            }
        };
        if (pending_view_range_.has_value()) {
            apply_view_range(pending_view_range_->first, pending_view_range_->second);
            pending_view_range_.reset();
        }
        if (fit_waveform_requested_) {
            fit_waveform();
            fit_waveform_requested_ = false;
        }

        // ---- 44 px Logic Analyzer Toolbar (Left: Trigger Group | Right: View Group, responsive flow-wrap) ----
        const ImVec2 tb_org = ImGui::GetCursorScreenPos();
        const float tb_w = std::max(ui_ctx_.px(160.0f), ImGui::GetContentRegionAvail().x);
        const float ctrl_y0 = std::round(tb_org.y + tb_mid_offset - ctrl_h * 0.5f);
        const ToolbarLayoutMetrics tb_m = measure_toolbar_layout(tb_w);
        const float sig_combo_w = tb_m.sig_combo_w;
        const float edge_combo_w = tb_m.edge_combo_w;
        const float trig_pair_w = tb_m.trig_pair_w;
        const float zoom_mid_w = tb_m.zoom_mid_w;
        const float zoom_grp_w = tb_m.zoom_grp_w;
        const float right_single_w = tb_m.right_single_w;
        const bool single_row = tb_m.single_row;

        float fx = tb_org.x;
        float fy = ctrl_y0;
        int row_count = 1;
        auto flow_next = [&](float item_w, float item_gap) -> ImVec2 {
            if (!single_row && fx > tb_org.x + 0.5f && (fx + item_w) > (tb_org.x + tb_w + 0.5f)) {
                fx = tb_org.x;
                fy += row_step;
                ++row_count;
            }
            const ImVec2 pos(fx, fy);
            fx += item_w + item_gap;
            return pos;
        };

        // 1. Status chip
        {
            const ImVec2 pos = flow_next(chip_w, l_gap);
            ImGui::SetCursorScreenPos(ImVec2(pos.x, std::round(pos.y + (ctrl_h - ui_ctx_.px(22.0f)) * 0.5f)));
            ui::status_chip(ui_ctx_, st_badge, st_dot);
        }

        // 2. Single | Free-run segmented toggle
        {
            const ImVec2 pos = flow_next(mode_w, l_gap);
            ImGui::SetCursorScreenPos(pos);
            if (const int mclk = ui::segmented_pills(
                    ui_ctx_, "##AnMode", kCapModeLabels.data(), 2, is_freerun ? 1 : 0,
                    30.0f, false, false, kCapModeTips.data());
                mclk >= 0) {
                if (opts_.demo_mode) {
                    demo_freerun_ = (mclk == 1);
                    if (demo_freerun_) {
                        demo_armed_ = false;
                    }
                    external_dirty_ = true;
                } else if (is_live) {
                    pending_arm_req_id_.reset();
                    pending_arm_retrying_ = false;
                    pending_arm_deferred_ = false;
                    if (mclk == 1) {
                        controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, analyzer_channel_mask_));
                    } else {
                        controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
                    }
                }
            }
        }

        // 3. Arm / Armed · Disarm primary button
        {
            const ImVec2 pos = flow_next(arm_w, l_gap);
            ImGui::SetCursorScreenPos(pos);
            if (ui::pill_button(
                    ui_ctx_,
                    "##AnArm",
                    arm_lbl,
                    is_armed,
                    std::nullopt,
                    !is_armed,
                    !opts_.demo_mode && !is_live,
                    arm_tip,
                    30.0f)) {
                trigger_arm_or_disarm();
            }
        }

        // 4. Signal combo + "on" + Edge combo (cohesive condition group, reflows cleanly when narrow)
        {
            const ImVec2 pos = flow_next(trig_pair_w, l_gap);
            float cx = pos.x;
            ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
            ui::studio_combo(
                ui_ctx_, "##TrigNet", selected_net_, kCanonicalNetItems, IM_ARRAYSIZE(kCanonicalNetItems),
                sig_combo_w, "Trigger source signal net");
            cx += sig_combo_w + combo_gap;

            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            win_dl->AddText(
                ImVec2(std::round(cx), std::round(pos.y + (ctrl_h - on_sz.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                "on");
            ImGui::PopFont();
            cx += on_sz.x + combo_gap;

            static constexpr const char* kKindItems[] = {
                "none", "rising_edge", "falling_edge", "any_edge", "value_eq", "has_x", "has_z"
            };
            ImGui::SetCursorScreenPos(ImVec2(cx, pos.y));
            ui::studio_combo(
                ui_ctx_, "##TrigKind", selected_kind_, kKindItems, IM_ARRAYSIZE(kKindItems),
                edge_combo_w, "Trigger edge or bus condition");
        }

        // ---- Right View Group: Pause | - 100% + | Fit | Clear ----
        uint64_t span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;
        const uint64_t mid = view_start_ps_ + span / 2ULL;
        const double base_span = static_cast<double>(std::max<uint64_t>(base_span_ps_, 1000ULL));
        const int zoom_pct = std::clamp(static_cast<int>(std::llround((base_span / static_cast<double>(span)) * 100.0)), 1, 99999);
        char zoom_buf[16];
        std::snprintf(zoom_buf, sizeof(zoom_buf), "%d%%", zoom_pct);

        if (single_row) {
            fx = tb_org.x + tb_w - right_single_w;
        } else if (fx > tb_org.x + 0.5f && (fx + right_single_w) > (tb_org.x + tb_w + 0.5f)) {
            fx = tb_org.x;
            fy += row_step;
            ++row_count;
        }

        {
            const ImVec2 pos = flow_next(freeze_w, r_gap);
            ImGui::SetCursorScreenPos(pos);
            if (ui::pill_button(
                    ui_ctx_,
                    "##AnPauseCap",
                    freeze_lbl,
                    analyzer_paused_,
                    ui::IconId::Pause,
                    false,
                    false,
                    analyzer_paused_ ? "Resume live waveform capture (Space)" : "Freeze waveform capture (Space)",
                    30.0f)) {
                set_analyzer_paused(!analyzer_paused_);
            }
        }

        // Unified Zoom Segmented Group: −  100%  +
        {
            const ImVec2 zp0 = flow_next(zoom_grp_w, r_gap);
            const ImVec2 zp1(zp0.x + zoom_grp_w, zp0.y + ctrl_h);
            const float zr = ui_ctx_.px(7.0f);
            win_dl->AddRectFilled(zp0, zp1, ui::to_imu32(t.surface3), zr);
            win_dl->AddRect(zp0, zp1, ui::to_imu32(t.border), zr, ImDrawFlags_None, 1.0f);

            // Minus button (min width 32 px)
            ImGui::SetCursorScreenPos(zp0);
            const bool zout_clk = ImGui::InvisibleButton("##AnZoomOut", ImVec2(zoom_btn_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            const bool zout_hov = ImGui::IsItemHovered();
            const bool zout_focus = ui::show_keyboard_focus_ring();
            if (zout_hov) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                win_dl->AddRectFilled(zp0, ImVec2(zp0.x + zoom_btn_w, zp1.y), ui::to_imu32(t.surface_hover), zr, ImDrawFlags_RoundCornersLeft);
                ui::studio_tooltip(ui_ctx_, "Zoom out (-)");
            }
            if (zout_focus) {
                ui::draw_focus_ring(ui_ctx_, win_dl, zp0, ImVec2(zp0.x + zoom_btn_w, zp1.y), zr);
            }
            ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(13));
            const char* minus_glyph = "\xE2\x88\x92";
            const ImVec2 msz = ImGui::CalcTextSize(minus_glyph);
            win_dl->AddText(
                ImVec2(std::round(zp0.x + (zoom_btn_w - msz.x) * 0.5f), std::round(zp0.y + (ctrl_h - msz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                minus_glyph);
            ImGui::PopFont();
            if (zout_clk) {
                const uint64_t next_span = (span >= kMaxViewSpanPs / 2ULL) ? kMaxViewSpanPs : (span * 2ULL);
                const uint64_t next_start = (mid > next_span / 2ULL) ? (mid - next_span / 2ULL) : 0ULL;
                apply_view_range(next_start, next_span);
            }

            // Dividers + Live Zoom % readout
            win_dl->AddLine(ImVec2(zp0.x + zoom_btn_w, zp0.y + ui_ctx_.px(5.0f)), ImVec2(zp0.x + zoom_btn_w, zp1.y - ui_ctx_.px(5.0f)), ui::to_imu32(t.border), 1.0f);
            win_dl->AddLine(ImVec2(zp1.x - zoom_btn_w, zp0.y + ui_ctx_.px(5.0f)), ImVec2(zp1.x - zoom_btn_w, zp1.y - ui_ctx_.px(5.0f)), ui::to_imu32(t.border), 1.0f);

            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            const ImVec2 pct_sz = ImGui::CalcTextSize(zoom_buf);
            win_dl->AddText(
                ImVec2(std::round(zp0.x + zoom_btn_w + (zoom_mid_w - pct_sz.x) * 0.5f), std::round(zp0.y + (ctrl_h - pct_sz.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                zoom_buf);
            ImGui::PopFont();

            // Plus button (min width 32 px)
            const ImVec2 pp0(zp1.x - zoom_btn_w, zp0.y);
            ImGui::SetCursorScreenPos(pp0);
            const bool zin_clk = ImGui::InvisibleButton("##AnZoomIn", ImVec2(zoom_btn_w, ctrl_h), ImGuiButtonFlags_EnableNav);
            const bool zin_hov = ImGui::IsItemHovered();
            const bool zin_focus = ui::show_keyboard_focus_ring();
            if (zin_hov) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                win_dl->AddRectFilled(pp0, zp1, ui::to_imu32(t.surface_hover), zr, ImDrawFlags_RoundCornersRight);
                ui::studio_tooltip(ui_ctx_, "Zoom in (+)");
            }
            if (zin_focus) {
                ui::draw_focus_ring(ui_ctx_, win_dl, pp0, zp1, zr);
            }
            ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(13));
            const ImVec2 psz = ImGui::CalcTextSize("+");
            win_dl->AddText(
                ImVec2(std::round(pp0.x + (zoom_btn_w - psz.x) * 0.5f), std::round(pp0.y + (ctrl_h - psz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                "+");
            ImGui::PopFont();
            if (zin_clk) {
                const uint64_t next_span = std::max<uint64_t>(1000ULL, span / 2ULL);
                const uint64_t next_start = (mid > next_span / 2ULL) ? (mid - next_span / 2ULL) : 0ULL;
                apply_view_range(next_start, next_span);
            }
        }

        {
            const ImVec2 pos = flow_next(fit_w, r_gap);
            ImGui::SetCursorScreenPos(pos);
            if (ui::pill_button(ui_ctx_, "##AnFit", "Fit", false, std::nullopt, false, false, "Fit waveform to window (F)", 30.0f)) {
                fit_waveform();
            }
        }

        {
            const ImVec2 pos = flow_next(clear_w, 0.0f);
            ImGui::SetCursorScreenPos(pos);
            if (ui::pill_button(
                    ui_ctx_,
                    "##AnClear",
                    "Clear",
                    false,
                    ui::IconId::Clear,
                    false,
                    !opts_.demo_mode && !is_live,
                    "Clear captured events",
                    30.0f,
                    0.0f,
                    false,
                    true)) {
                frozen_trigger_ps_.reset();
                if (opts_.demo_mode) {
                    demo_events_.clear();
                    demo_spi_last_levels_.reset();
                    demo_spi_last_raw_.reset();
                    demo_armed_ = false;
                    external_dirty_ = true;
                } else if (is_live) {
                    pending_arm_req_id_.reset();
                    pending_arm_retrying_ = false;
                    pending_arm_deferred_ = false;
                    controls_.command(pack_analyzer_control(AnalyzerSubop::clear));
                }
            }
        }

        // Advance cursor below the toolbar rows (44 px single row, +36 px per wrapped row)
        const float toolbar_h = ui_ctx_.px(44.0f) + static_cast<float>(row_count - 1) * row_step;
        ImGui::SetCursorScreenPos(ImVec2(tb_org.x, tb_org.y + toolbar_h));

        // ---- Waveform Canvas (Sticky 24 px Time Ruler + Base 8 Lanes + Dynamic Probed Pmod Tracks) ----
        struct ChannelInfo {
            uint32_t net_id;
            std::string name;
            bool is_bus;
            bool is_pmod_probe;
        };
        std::vector<ChannelInfo> channels;
        channels.reserve(8u + probed_pmod_nets_.size());
        channels.push_back({0u,  "clk",      false, false});
        channels.push_back({16u, "switches", true,  false});
        channels.push_back({18u, "leds",     true,  false});
        channels.push_back({21u, "spi_sclk", false, false});
        channels.push_back({22u, "spi_cs_n", false, false});
        channels.push_back({23u, "spi_mosi", false, false});
        channels.push_back({10u, "i2c_scl",  false, false});
        channels.push_back({11u, "i2c_sda",  false, false});
        for (const uint32_t nid : probed_pmod_nets_) {
            const PmodPinMeta* meta = find_pmod_pin_meta(nid);
            channels.push_back({
                nid,
                meta != nullptr ? std::string(meta->name) : ("Pmod" + std::to_string(nid)),
                false,
                true,
            });
        }

        const ImVec2 canvas_avail = ImGui::GetContentRegionAvail();
        const float canvas_w = std::max(ui_ctx_.px(260.0f), canvas_avail.x);
        const float unscrolled_avail_h = inner_h - toolbar_h;
        const float canvas_h = drawer_cramped
            ? std::max(unscrolled_avail_h, min_wave_h)
            : std::max(ui_ctx_.px(84.0f), unscrolled_avail_h);
        const float label_w = ui_ctx_.px(150.0f);
        const float wave_w = std::max(ui_ctx_.px(64.0f), canvas_w - label_w);
        const float lanes_viewport_h = std::max(ui_ctx_.px(48.0f), canvas_h - ruler_h);

        const ImVec2 p0 = ImGui::GetCursorScreenPos();
        const float x_start = p0.x + label_w;
        const float y_lanes = p0.y + ruler_h;
        const ImGuiIO& io = ImGui::GetIO();

        const ColorRgba well_bg = t.is_dark ? t.surface0 : t.surface2;
        const ColorRgba ruler_bg = t.is_dark ? t.surface2 : t.surface3;
        win_dl->AddRectFilled(p0, ImVec2(p0.x + canvas_w, p0.y + canvas_h), ui::to_imu32(well_bg), ui_ctx_.px(7.0f));
        win_dl->AddRectFilled(
            p0,
            ImVec2(p0.x + canvas_w, y_lanes),
            ui::to_imu32(ruler_bg),
            ui_ctx_.px(7.0f),
            ImDrawFlags_RoundCornersTop);
        win_dl->AddRect(p0, ImVec2(p0.x + canvas_w, p0.y + canvas_h), ui::to_imu32(t.border), ui_ctx_.px(7.0f), ImDrawFlags_None, 1.0f);

        span = (view_end_ps_ > view_start_ps_) ? (view_end_ps_ - view_start_ps_) : 100'000ULL;

        // Gather nice ruler ticks once for both the sticky ruler and lane vertical gridlines
        const uint64_t tick_step = std::max<uint64_t>(
            1ULL,
            std::max<uint64_t>(compute_nice_tick_step(span, wave_w, ui_ctx_.px(108.0f)), span / 256ULL));
        std::vector<std::pair<float, uint64_t>> ticks;
        const uint64_t start_rem = view_start_ps_ % tick_step;
        const uint64_t align_add = (start_rem == 0ULL) ? 0ULL : (tick_step - start_rem);
        if (view_end_ps_ >= view_start_ps_ && align_add <= kMaxU64 - view_start_ps_) {
            uint64_t tk = view_start_ps_ + align_add;
            while (tk <= view_end_ps_) {
                const float u = static_cast<float>(static_cast<double>(tk - view_start_ps_) / static_cast<double>(span));
                const float tick_x = x_start + u * wave_w;
                if (tick_x >= x_start && tick_x <= x_start + wave_w - ui_ctx_.px(2.0f)) {
                    ticks.emplace_back(tick_x, tk);
                }
                if (view_end_ps_ - tk < tick_step) {
                    break;
                }
                tk += tick_step;
            }
        }

        // Sticky 24 px Time Ruler
        const ImU32 grid_col = ui::to_imu32(t.wave_grid);
        const ImU32 tick_col = ui::to_imu32(t.text_muted, 0.75f);
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        {
            const std::string win_lbl = "Window " + format_time_ps(span);
            const ImVec2 win_sz = ImGui::CalcTextSize(win_lbl.c_str());
            win_dl->AddText(
                ImVec2(std::round(p0.x + ui_ctx_.px(10.0f)), std::round(p0.y + (ruler_h - win_sz.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                win_lbl.c_str());
        }
        for (const auto& [tick_x, tk] : ticks) {
            win_dl->AddLine(ImVec2(std::round(tick_x), y_lanes - ui_ctx_.px(5.0f)), ImVec2(std::round(tick_x), y_lanes), tick_col, 1.0f);
            const std::string t_lbl = format_time_ps(tk);
            const ImVec2 ts = ImGui::CalcTextSize(t_lbl.c_str());
            if (tick_x + ts.x + ui_ctx_.px(5.0f) <= p0.x + canvas_w - ui_ctx_.px(4.0f)) {
                win_dl->AddText(
                    ImVec2(std::round(tick_x + ui_ctx_.px(3.0f)), std::round(p0.y + (ruler_h - ts.y) * 0.5f)),
                    ui::to_imu32(t.text_secondary),
                    t_lbl.c_str());
            }
        }
        ImGui::PopFont();
        win_dl->AddLine(ImVec2(x_start, p0.y), ImVec2(x_start, y_lanes), ui::to_imu32(t.border), 1.0f);
        win_dl->AddLine(ImVec2(p0.x, y_lanes), ImVec2(p0.x + canvas_w, y_lanes), ui::to_imu32(t.border), 1.0f);

        // Compute total lanes height (exact 23 px for 1-bit, 26 px for 8-bit buses)
        float total_lanes_h = 0.0f;
        std::vector<float> lane_ys(channels.size(), 0.0f);
        std::vector<float> lane_hs(channels.size(), 0.0f);
        for (std::size_t ch = 0; ch < channels.size(); ++ch) {
            lane_ys[ch] = total_lanes_h;
            lane_hs[ch] = ui_ctx_.px(channels[ch].is_bus ? 26.0f : 23.0f);
            total_lanes_h += lane_hs[ch];
        }

        // Scrollable Waveform Lanes Child
        ImGui::SetCursorScreenPos(ImVec2(p0.x + 1.0f, y_lanes + 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        const ImGuiWindowFlags scroll_flags =
            ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse;
        bool wheel_handled = false;
        std::optional<uint32_t> unprobe_requested;
        if (ImGui::BeginChild("##WaveLanesScroll", ImVec2(canvas_w - 2.0f, std::max(ui_ctx_.px(32.0f), lanes_viewport_h - 2.0f)), ImGuiChildFlags_None, scroll_flags)) {
            ImDrawList* dl = ImGui::GetWindowDrawList();
            const ImVec2 l0 = ImGui::GetCursorScreenPos();
            const float lx_start = l0.x + label_w - 1.0f;
            const float l_wave_w = std::max(ui_ctx_.px(48.0f), (canvas_w - 2.0f) - (label_w - 1.0f));

            // Interactive hitbox over the waveform tracks (wheel zoom, drag pan, double-click Fit)
            ImGui::SetCursorScreenPos(ImVec2(lx_start, l0.y));
            ImGui::InvisibleButton("##WaveTrackInteract", ImVec2(l_wave_w, total_lanes_h), ImGuiButtonFlags_MouseButtonLeft);
            const bool wave_hovered = ImGui::IsItemHovered();
            const bool wave_active = ImGui::IsItemActive();

            // Bidirectional cross-highlighting: detect hovered Analyzer track row (label OR waveform)
            std::optional<uint32_t> next_hovered_analyzer_net;
            if (ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                io.MousePos.x >= l0.x && io.MousePos.x <= l0.x + canvas_w - 2.0f) {
                for (std::size_t ch = 0; ch < channels.size(); ++ch) {
                    const float ry0 = l0.y + lane_ys[ch];
                    const float ry1 = ry0 + lane_hs[ch];
                    if (io.MousePos.y >= ry0 && io.MousePos.y < ry1) {
                        next_hovered_analyzer_net = channels[ch].net_id;
                        break;
                    }
                }
            }
            if (next_hovered_analyzer_net != hovered_analyzer_net_) {
                hovered_analyzer_net_ = next_hovered_analyzer_net;
                external_dirty_ = true;
            }

            if (wave_hovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
                fit_waveform_requested_ = true;
                external_dirty_ = true;
            }
            if (std::abs(io.MouseWheel) > 1e-4f) {
                if (wave_hovered) {
                    const double u = std::clamp(static_cast<double>(io.MousePos.x - lx_start) / static_cast<double>(l_wave_w), 0.0, 1.0);
                    const uint64_t anchor_ps = view_start_ps_ + static_cast<uint64_t>(u * static_cast<double>(span));
                    const double zoom_mul = (io.MouseWheel > 0.0f) ? 0.72 : 1.38;
                    const uint64_t new_span = std::clamp<uint64_t>(
                        static_cast<uint64_t>(std::llround(static_cast<double>(span) * zoom_mul)),
                        1000ULL,
                        kMaxViewSpanPs);
                    const uint64_t left_part = static_cast<uint64_t>(u * static_cast<double>(new_span));
                    const uint64_t next_start = (anchor_ps > left_part) ? (anchor_ps - left_part) : 0ULL;
                    pending_view_range_ = std::make_pair(next_start, new_span);
                    external_dirty_ = true;
                    wheel_handled = true;
                } else if (ImGui::IsWindowHovered() && ImGui::GetScrollMaxY() > 0.0f) {
                    const float scroll_step = ui_ctx_.px(36.0f);
                    const float next_scroll = std::clamp(
                        ImGui::GetScrollY() - io.MouseWheel * scroll_step,
                        0.0f,
                        ImGui::GetScrollMaxY());
                    ImGui::SetScrollY(next_scroll);
                    external_dirty_ = true;
                    wheel_handled = true;
                }
            }
            if (wave_active && ImGui::IsMouseDragging(ImGuiMouseButton_Left, 1.0f)) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
                const double raw_delta_ps = -static_cast<double>(io.MouseDelta.x) * (static_cast<double>(span) / static_cast<double>(l_wave_w));
                const double clamped_delta_ps = std::isfinite(raw_delta_ps)
                    ? std::clamp(raw_delta_ps, -static_cast<double>(kMaxViewSpanPs), static_cast<double>(kMaxViewSpanPs))
                    : 0.0;
                if (clamped_delta_ps < 0.0) {
                    const uint64_t shift = static_cast<uint64_t>(std::llround(-clamped_delta_ps));
                    const uint64_t next_start = (view_start_ps_ > shift) ? (view_start_ps_ - shift) : 0ULL;
                    pending_view_range_ = std::make_pair(next_start, span);
                } else {
                    const uint64_t shift = static_cast<uint64_t>(std::llround(clamped_delta_ps));
                    const uint64_t max_start = kMaxU64 - span;
                    const uint64_t next_start = (shift >= max_start - std::min(view_start_ps_, max_start))
                        ? max_start
                        : (view_start_ps_ + shift);
                    pending_view_range_ = std::make_pair(next_start, span);
                }
                external_dirty_ = true;
            }

            const bool crosshair_active =
                wave_hovered &&
                io.MousePos.x >= lx_start &&
                io.MousePos.x <= lx_start + l_wave_w;
            const float crosshair_x = crosshair_active ? std::clamp(io.MousePos.x, lx_start, lx_start + l_wave_w) : 0.0f;
            const double crosshair_u = crosshair_active
                ? std::clamp(static_cast<double>(crosshair_x - lx_start) / static_cast<double>(l_wave_w), 0.0, 1.0)
                : 1.0;
            const uint64_t probe_ps = view_start_ps_ + static_cast<uint64_t>(crosshair_u * static_cast<double>(span));

            // Alternating wave_stripe lane backgrounds + bidirectional cross-highlight wash
            const ColorRgba amber_hi = ColorRgba::from_hex_string("#F5A524");
            for (std::size_t ch = 0; ch < channels.size(); ++ch) {
                const float ly0 = l0.y + lane_ys[ch];
                const float ly1 = ly0 + lane_hs[ch];
                if ((ch & 1u) == 1u) {
                    dl->AddRectFilled(ImVec2(l0.x, ly0), ImVec2(l0.x + canvas_w - 2.0f, ly1), ui::to_imu32(t.wave_stripe));
                }
                const bool board_match = matches_board_highlight(channels[ch].net_id);
                const bool self_hover = hovered_analyzer_net_.has_value() && (*hovered_analyzer_net_ == channels[ch].net_id);
                if (board_match || self_hover) {
                    dl->AddRectFilled(
                        ImVec2(l0.x, ly0),
                        ImVec2(l0.x + canvas_w - 2.0f, ly1),
                        ui::to_imu32(amber_hi, board_match ? (t.is_dark ? 0.14f : 0.12f) : (t.is_dark ? 0.08f : 0.07f)));
                    dl->AddRectFilled(
                        ImVec2(l0.x, ly0),
                        ImVec2(l0.x + ui_ctx_.px(3.0f), ly1),
                        ui::to_imu32(amber_hi, board_match ? 0.96f : 0.72f));
                }
            }

            // Vertical dashed gridlines across all lanes
            for (const auto& [tick_x, tk] : ticks) {
                (void)tk;
                const float dash_len = ui_ctx_.px(3.5f);
                const float dash_gap = ui_ctx_.px(3.5f);
                for (float dy = l0.y + ui_ctx_.px(2.0f); dy < l0.y + total_lanes_h - ui_ctx_.px(2.0f); dy += dash_len + dash_gap) {
                    dl->AddLine(ImVec2(std::round(tick_x), dy), ImVec2(std::round(tick_x), std::min(dy + dash_len, l0.y + total_lanes_h)), grid_col, 1.0f);
                }
            }

            // Gutter divider line
            dl->AddLine(ImVec2(lx_start, l0.y), ImVec2(lx_start, l0.y + total_lanes_h), ui::to_imu32(t.border), 1.0f);

            const uint32_t cols = static_cast<uint32_t>(std::clamp(l_wave_w, 16.0f, 1024.0f));
            const std::optional<uint64_t> trig_ps = analyzer_paused_
                ? frozen_trigger_ps_
                : (analyzer_status_.trigger_hit
                    ? std::make_optional(analyzer_status_.trigger_time_ps)
                    : std::nullopt);

            const ImU32 wave_col = ui::to_imu32(t.wave_accent);
            const ImU32 bus_fill = ui::to_imu32(t.wave_accent, t.is_dark ? 0.14f : 0.10f);
            const ImU32 busy_fill = ui::to_imu32(t.accent_primary, 0.24f);
            const ImU32 busy_edge = ui::to_imu32(t.accent_primary);
            const ImU32 x_col = ui::to_imu32(t.accent_primary, 0.72f);
            const ImU32 z_col = t.is_dark ? IM_COL32(90, 165, 245, 255) : IM_COL32(37, 99, 235, 255);
            const ImU32 trig_col = ui::to_imu32(t.accent_danger, 0.88f);

            struct ProbeResult {
                uint64_t bits{0ULL};
                uint64_t x_mask{0ULL};
                uint64_t z_mask{0ULL};
                bool found{false};
            };
            auto probe_channel = [&](uint32_t net_id, uint64_t at_ps) -> ProbeResult {
                ProbeResult res{};
                for (const auto& ev : events) {
                    if (ev.net_id != net_id) continue;
                    if (ev.time_ps > at_ps) break;
                    res.found = true;
                    res.bits = ev.value.bits;
                    res.x_mask = ev.value.x;
                    res.z_mask = ev.value.z;
                }
                return res;
            };

            std::optional<std::pair<float, float>> target_scroll_row_y;
            const bool pmod_valid_now = has_valid_pmod_visual();
            for (std::size_t ch = 0; ch < channels.size(); ++ch) {
                const auto& info = channels[ch];
                const float rh = lane_hs[ch];
                const float y_row0 = l0.y + lane_ys[ch];
                const float y_row1 = y_row0 + rh;
                const float y_mid = (y_row0 + y_row1) * 0.5f;
                const float y_hi = y_row0 + ui_ctx_.px(4.0f);
                const float y_lo = y_row1 - ui_ctx_.px(4.0f);
                if (info.is_pmod_probe && scroll_to_probed_net_.has_value() && info.net_id == *scroll_to_probed_net_) {
                    target_scroll_row_y = std::make_pair(lane_ys[ch], lane_ys[ch] + rh);
                }

                const ipc::PmodPinVisual pv = (info.is_pmod_probe && pmod_valid_now)
                    ? current_pmod_pin_visual(info.net_id)
                    : ipc::PmodPinVisual{};
                const bool has_pin_fault = info.is_pmod_probe &&
                    (pmod_valid_now
                        ? (pv.fault != ipc::PmodPinFault::kNone)
                        : (live() && ((analyzer_status_.active_fault_mask & (1ULL << info.net_id)) != 0ULL)));

                // Channel Name (Mono 13, cyan probe dot for probed Pmod tracks)
                float lbl_x = l0.x + ui_ctx_.px(10.0f);
                if (info.is_pmod_probe) {
                    const ColorRgba probe_dot_col = has_pin_fault
                        ? ColorRgba::from_hex_string("#EF4444")
                        : ColorRgba::from_hex_string("#38BDF8");
                    dl->AddCircleFilled(
                        ImVec2(std::round(l0.x + ui_ctx_.px(10.5f)), std::round(y_mid)),
                        ui_ctx_.px(3.0f),
                        ui::to_imu32(probe_dot_col),
                        12);
                    lbl_x = l0.x + ui_ctx_.px(18.0f);
                }
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
                const ImVec2 lbl_sz = ImGui::CalcTextSize(info.name.c_str());
                dl->AddText(
                    ImVec2(std::round(lbl_x), std::round(y_mid - lbl_sz.y * 0.5f)),
                    ui::to_imu32(info.is_pmod_probe ? t.text_primary : t.text_secondary),
                    info.name.c_str());
                ImGui::PopFont();

                if (has_pin_fault) {
                    ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(10));
                    const ImVec2 flt_sz = ImGui::CalcTextSize("FLT");
                    const float flt_w = flt_sz.x + ui_ctx_.px(6.0f);
                    const float flt_h = ui_ctx_.px(14.0f);
                    const ImVec2 fp0(std::round(lbl_x + lbl_sz.x + ui_ctx_.px(5.0f)), std::round(y_mid - flt_h * 0.5f));
                    const ColorRgba crim = ColorRgba::from_hex_string("#EF4444");
                    dl->AddRectFilled(fp0, ImVec2(fp0.x + flt_w, fp0.y + flt_h), ui::to_imu32(crim, 0.24f), ui_ctx_.px(3.0f));
                    dl->AddText(
                        ImVec2(std::round(fp0.x + ui_ctx_.px(3.0f)), std::round(fp0.y + (flt_h - flt_sz.y) * 0.5f)),
                        ui::to_imu32(t.is_dark ? ColorRgba::from_hex_string("#FCA5A5") : ColorRgba::from_hex_string("#B91C1C")),
                        "FLT");
                    ImGui::PopFont();
                }

                // Inline '×' unprobe button for Pmod probe tracks (keyboard navigable)
                float chip_right_anchor = lx_start - ui_ctx_.px(8.0f);
                if (info.is_pmod_probe) {
                    const float btn_sz = ui_ctx_.px(17.0f);
                    const ImVec2 bx0(std::round(lx_start - btn_sz - ui_ctx_.px(5.0f)), std::round(y_mid - btn_sz * 0.5f));
                    const ImVec2 bx1(bx0.x + btn_sz, bx0.y + btn_sz);
                    ImGui::SetCursorScreenPos(bx0);
                    ImGui::PushID(static_cast<int>(1000u + info.net_id));
                    const bool rm_clk = ImGui::InvisibleButton("##UnprobePin", ImVec2(btn_sz, btn_sz), ImGuiButtonFlags_EnableNav);
                    const bool rm_hov = ImGui::IsItemHovered();
                    const bool rm_focus = ui::show_keyboard_focus_ring();
                    ImGui::PopID();
                    if (rm_hov) {
                        ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                        dl->AddRectFilled(bx0, bx1, ui::to_imu32(t.surface_hover), ui_ctx_.px(3.5f));
                        ui::studio_tooltip(ui_ctx_, "Remove pin probe");
                    }
                    if (rm_focus) {
                        ui::draw_focus_ring(ui_ctx_, dl, bx0, bx1, ui_ctx_.px(3.5f));
                    }
                    ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
                    const char* x_glyph = "\xC3\x97";
                    const ImVec2 xsz = ImGui::CalcTextSize(x_glyph);
                    dl->AddText(
                        ImVec2(std::round(bx0.x + (btn_sz - xsz.x) * 0.5f), std::round(bx0.y + (btn_sz - xsz.y) * 0.5f)),
                        ui::to_imu32(rm_hov ? t.text_primary : t.text_muted),
                        x_glyph);
                    ImGui::PopFont();
                    if (rm_clk) {
                        unprobe_requested = info.net_id;
                    }
                    chip_right_anchor = bx0.x - ui_ctx_.px(4.0f);
                }

                // Right-aligned Value Chip (Mono 12, 42 px for 8-bit hex buses, 22 px for 1-bit)
                const ProbeResult pr = probe_channel(info.net_id, probe_ps);
                char chip_txt[12]{};
                ColorRgba chip_bg = t.surface3;
                ColorRgba chip_fg = t.text_secondary;
                if (!pr.found) {
                    std::snprintf(chip_txt, sizeof(chip_txt), "\xE2\x80\x94");
                    chip_fg = t.text_muted;
                } else if (info.is_bus) {
                    if (pr.x_mask & 0xFFu) {
                        std::snprintf(chip_txt, sizeof(chip_txt), "0xXX");
                        chip_bg = t.amber_tint;
                        chip_fg = t.amber_tint_text;
                    } else if (pr.z_mask & 0xFFu) {
                        std::snprintf(chip_txt, sizeof(chip_txt), "0xZZ");
                        chip_bg = t.is_dark ? ColorRgba::from_rgba(90, 165, 245, 0.24f) : ColorRgba::from_rgba(37, 99, 235, 0.16f);
                        chip_fg = t.is_dark ? ColorRgba::from_rgba(120, 188, 255, 1.0f) : ColorRgba::from_rgba(37, 99, 235, 1.0f);
                    } else {
                        const unsigned byte_val = static_cast<unsigned>(pr.bits & 0xFFu);
                        std::snprintf(chip_txt, sizeof(chip_txt), "0x%02X", byte_val);
                        if (byte_val != 0u) {
                            chip_bg = t.wave_accent.with_alpha(t.is_dark ? 0.20f : 0.14f);
                            chip_fg = t.wave_accent;
                        }
                    }
                } else {
                    char bit_ch = '0';
                    if (pr.x_mask & 1ULL) {
                        bit_ch = 'X';
                        chip_bg = t.amber_tint;
                        chip_fg = t.amber_tint_text;
                    } else if (pr.z_mask & 1ULL) {
                        bit_ch = 'Z';
                        chip_bg = t.is_dark ? ColorRgba::from_rgba(90, 165, 245, 0.24f) : ColorRgba::from_rgba(37, 99, 235, 0.16f);
                        chip_fg = t.is_dark ? ColorRgba::from_rgba(120, 188, 255, 1.0f) : ColorRgba::from_rgba(37, 99, 235, 1.0f);
                    } else if (pr.bits & 1ULL) {
                        bit_ch = '1';
                        chip_bg = t.wave_accent.with_alpha(t.is_dark ? 0.20f : 0.14f);
                        chip_fg = t.wave_accent;
                    }
                    if (has_pin_fault) {
                        const ColorRgba crim = ColorRgba::from_hex_string("#EF4444");
                        chip_bg = crim.with_alpha(t.is_dark ? 0.28f : 0.18f);
                        chip_fg = t.is_dark ? ColorRgba::from_hex_string("#FCA5A5") : ColorRgba::from_hex_string("#B91C1C");
                    }
                    chip_txt[0] = bit_ch;
                    chip_txt[1] = '\0';
                }

                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                const ImVec2 csz = ImGui::CalcTextSize(chip_txt);
                const float chip_w = info.is_bus ? std::max(ui_ctx_.px(42.0f), csz.x + ui_ctx_.px(10.0f)) : ui_ctx_.px(22.0f);
                const float chip_h = ui_ctx_.px(18.0f);
                const ImVec2 cp0(std::round(chip_right_anchor - chip_w), std::round(y_mid - chip_h * 0.5f));
                const ImVec2 cp1(cp0.x + chip_w, cp0.y + chip_h);
                dl->AddRectFilled(cp0, cp1, ui::to_imu32(chip_bg), ui_ctx_.px(4.0f));
                dl->AddText(
                    ImVec2(std::round(cp0.x + (chip_w - csz.x) * 0.5f), std::round(cp0.y + (chip_h - csz.y) * 0.5f)),
                    ui::to_imu32(chip_fg),
                    chip_txt);
                ImGui::PopFont();

                // Horizontal lane hairline
                if (ch + 1u < channels.size()) {
                    dl->AddLine(ImVec2(lx_start, y_row1), ImVec2(l0.x + canvas_w - 2.0f, y_row1), grid_col, 1.0f);
                }

                if (info.is_bus) {
                    // Authentic 8-bit hex bus elongated-hexagon polygon waveform
                    struct BusSeg {
                        uint64_t t0;
                        uint64_t t1;
                        uint8_t val;
                        uint8_t x_m;
                        uint8_t z_m;
                        bool has_left_edge;
                        bool has_right_edge;
                    };
                    std::vector<BusSeg> segs;
                    uint8_t cur_v = 0u;
                    uint8_t cur_x = 0u;
                    uint8_t cur_z = 0u;
                    bool have_init = false;
                    uint64_t seg_start = view_start_ps_;
                    bool left_edge = false;

                    for (const auto& ev : events) {
                        if (ev.net_id != info.net_id) continue;
                        const uint8_t ev_v = static_cast<uint8_t>(ev.value.bits & 0xFFu);
                        const uint8_t ev_x = static_cast<uint8_t>(ev.value.x & 0xFFu);
                        const uint8_t ev_z = static_cast<uint8_t>(ev.value.z & 0xFFu);
                        if (ev.time_ps <= view_start_ps_) {
                            cur_v = ev_v;
                            cur_x = ev_x;
                            cur_z = ev_z;
                            have_init = true;
                            continue;
                        }
                        if (ev.time_ps >= view_end_ps_) {
                            break;
                        }
                        if (ev.time_ps < seg_start) {
                            continue;
                        }
                        if (ev_v != cur_v || ev_x != cur_x || ev_z != cur_z || !have_init) {
                            if (have_init && ev.time_ps > seg_start) {
                                segs.push_back({seg_start, ev.time_ps, cur_v, cur_x, cur_z, left_edge, true});
                            }
                            cur_v = ev_v;
                            cur_x = ev_x;
                            cur_z = ev_z;
                            have_init = true;
                            seg_start = ev.time_ps;
                            left_edge = true;
                        }
                    }
                    if (have_init && view_end_ps_ > seg_start) {
                        segs.push_back({seg_start, view_end_ps_, cur_v, cur_x, cur_z, left_edge, false});
                    }

                    const float by_hi = y_row0 + ui_ctx_.px(3.5f);
                    const float by_lo = y_row1 - ui_ctx_.px(3.5f);
                    const float max_slope = ui_ctx_.px(5.0f);

                    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                    for (const auto& s : segs) {
                        const float u0 = static_cast<float>(static_cast<double>(s.t0 - view_start_ps_) / static_cast<double>(span));
                        const float u1 = static_cast<float>(static_cast<double>(s.t1 - view_start_ps_) / static_cast<double>(span));
                        const float sx0 = lx_start + u0 * l_wave_w;
                        const float sx1 = lx_start + u1 * l_wave_w;
                        const float sw = sx1 - sx0;
                        if (sw < 1.0f) {
                            dl->AddLine(ImVec2(sx0, by_hi), ImVec2(sx0, by_lo), wave_col, 1.5f);
                            continue;
                        }
                        const float sl = s.has_left_edge ? std::min(max_slope, sw * 0.35f) : 0.0f;
                        const float sr = s.has_right_edge ? std::min(max_slope, sw * 0.35f) : 0.0f;

                        ImU32 edge_c = wave_col;
                        ImU32 fill_c = bus_fill;
                        if (s.x_m != 0u) {
                            edge_c = busy_edge;
                            fill_c = busy_fill;
                        } else if (s.z_m != 0u) {
                            edge_c = z_col;
                            fill_c = t.is_dark ? IM_COL32(90, 165, 245, 36) : IM_COL32(37, 99, 235, 28);
                        }

                        const ImVec2 hex[6]{
                            {sx0,      y_mid},
                            {sx0 + sl, by_hi},
                            {sx1 - sr, by_hi},
                            {sx1,      y_mid},
                            {sx1 - sr, by_lo},
                            {sx0 + sl, by_lo},
                        };
                        dl->AddConvexPolyFilled(hex, 6, fill_c);
                        dl->AddPolyline(hex, 6, edge_c, ImDrawFlags_Closed, ui_ctx_.px(1.5f));

                        char full_hex[8];
                        char short_hex[6];
                        if (s.x_m != 0u) {
                            std::snprintf(full_hex, sizeof(full_hex), "0xXX");
                            std::snprintf(short_hex, sizeof(short_hex), "XX");
                        } else if (s.z_m != 0u) {
                            std::snprintf(full_hex, sizeof(full_hex), "0xZZ");
                            std::snprintf(short_hex, sizeof(short_hex), "ZZ");
                        } else {
                            std::snprintf(full_hex, sizeof(full_hex), "0x%02X", static_cast<unsigned>(s.val));
                            std::snprintf(short_hex, sizeof(short_hex), "%02X", static_cast<unsigned>(s.val));
                        }
                        const float inner_w = sw - sl - sr - ui_ctx_.px(8.0f);
                        const ImVec2 fsz = ImGui::CalcTextSize(full_hex);
                        const ImVec2 ssz = ImGui::CalcTextSize(short_hex);
                        const char* draw_lbl = nullptr;
                        ImVec2 dsz{};
                        if (inner_w >= fsz.x) {
                            draw_lbl = full_hex;
                            dsz = fsz;
                        } else if (inner_w >= ssz.x) {
                            draw_lbl = short_hex;
                            dsz = ssz;
                        }
                        if (draw_lbl != nullptr) {
                            dl->AddText(
                                ImVec2(std::round(sx0 + sl + (sw - sl - sr - dsz.x) * 0.5f), std::round(y_mid - dsz.y * 0.5f)),
                                ui::to_imu32(t.text_primary),
                                draw_lbl);
                        }
                    }
                    ImGui::PopFont();
                } else {
                    // 1-bit digital signal lane
                    std::optional<uint64_t> first_ev_ps;
                    if (info.is_pmod_probe) {
                        for (const auto& ev : events) {
                            if (ev.net_id == info.net_id) {
                                first_ev_ps = ev.time_ps;
                                break;
                            }
                        }
                    }
                    if (!info.is_pmod_probe || first_ev_ps.has_value()) {
                        auto base = vzlab::bench::build_channel_waveform(
                            events, info.net_id, 0u, view_start_ps_, view_end_ps_, cols, trig_ps);
                        auto pyr = vzlab::bench::build_waveform_pyramid(base, 3);
                        const std::size_t lvl = (span > 1'000'000ULL && pyr.size() > 2) ? 2 :
                                                ((span > 100'000ULL && pyr.size() > 1) ? 1 : 0);
                        const auto& wave = pyr[lvl];
                        const std::size_t n_cols = wave.columns.size();
                        const float col_w = (n_cols > 0u) ? (l_wave_w / static_cast<float>(n_cols)) : l_wave_w;
                        const ImU32 lane_wave_col = has_pin_fault
                            ? ui::to_imu32(ColorRgba::from_hex_string("#EF4444"))
                            : wave_col;
                        const bool clip_before_first =
                            info.is_pmod_probe && first_ev_ps.has_value() && (*first_ev_ps > view_start_ps_);
                        const float first_x = clip_before_first
                            ? (lx_start + std::clamp(
                                  static_cast<float>(static_cast<double>(*first_ev_ps - view_start_ps_) / static_cast<double>(span)),
                                  0.0f, 1.0f) * l_wave_w)
                            : lx_start;

                        for (std::size_t k = 0; k < n_cols; ++k) {
                            const auto& c = wave.columns[k];
                            const float x0 = lx_start + static_cast<float>(k) * col_w;
                            const float x1 = lx_start + static_cast<float>(k + 1u) * col_w;
                            if (c.contains_trigger) {
                                dl->AddLine(ImVec2(x0, l0.y), ImVec2(x0, l0.y + total_lanes_h), trig_col, ui_ctx_.px(1.5f));
                            }
                            if (clip_before_first && x1 <= first_x) {
                                continue;
                            }
                            const float dx0 = clip_before_first ? std::max(x0, first_x) : x0;
                            if (c.transition_count > 1u) {
                                dl->AddRectFilled(ImVec2(dx0, y_hi), ImVec2(x1, y_lo), busy_fill);
                                dl->AddLine(ImVec2(dx0, y_hi), ImVec2(x1, y_hi), busy_edge);
                                dl->AddLine(ImVec2(dx0, y_lo), ImVec2(x1, y_lo), busy_edge);
                            } else if (c.state_mask & 0x04u) {
                                dl->AddRectFilled(ImVec2(dx0, y_hi), ImVec2(x1, y_lo), x_col);
                            } else if ((c.state_mask & 0x08u) || c.first_state == trace::BitState::z) {
                                dl->AddLine(ImVec2(dx0, y_mid), ImVec2(x1, y_mid), z_col, ui_ctx_.px(1.5f));
                            } else if (c.transition_count == 0u) {
                                const float yv = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                                dl->AddLine(ImVec2(dx0, yv), ImVec2(x1, yv), lane_wave_col, ui_ctx_.px(1.5f));
                            } else {
                                const float y0 = (c.first_state == trace::BitState::one) ? y_hi : y_lo;
                                const float y1 = (c.last_state == trace::BitState::one) ? y_hi : y_lo;
                                const float xm = (dx0 + x1) * 0.5f;
                                dl->AddLine(ImVec2(dx0, y0), ImVec2(xm, y0), lane_wave_col, ui_ctx_.px(1.5f));
                                dl->AddLine(ImVec2(xm, y0), ImVec2(xm, y1), lane_wave_col, ui_ctx_.px(1.5f));
                                dl->AddLine(ImVec2(xm, y1), ImVec2(x1, y1), lane_wave_col, ui_ctx_.px(1.5f));
                            }
                        }
                    }
                }
            }

            // Interactive Vertical Hover Crosshair + Floating Ruler Timestamp Pill
            if (crosshair_active) {
                dl->AddLine(
                    ImVec2(std::round(crosshair_x), l0.y),
                    ImVec2(std::round(crosshair_x), l0.y + total_lanes_h),
                    ui::to_imu32(t.accent_primary, 0.90f),
                    ui_ctx_.px(1.25f));
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                const std::string probe_txt = format_time_ps(probe_ps);
                const ImVec2 psz = ImGui::CalcTextSize(probe_txt.c_str());
                const float pill_w = psz.x + ui_ctx_.px(12.0f);
                const float pill_h = ruler_h - ui_ctx_.px(4.0f);
                const float px0 = std::clamp(
                    crosshair_x - pill_w * 0.5f,
                    x_start + ui_ctx_.px(2.0f),
                    std::max(x_start + ui_ctx_.px(2.0f), x_start + wave_w - pill_w - ui_ctx_.px(2.0f)));
                const float py0 = p0.y + ui_ctx_.px(2.0f);
                win_dl->AddRectFilled(
                    ImVec2(px0, py0),
                    ImVec2(px0 + pill_w, py0 + pill_h),
                    ui::to_imu32(t.accent_primary),
                    ui_ctx_.px(4.5f));
                win_dl->AddText(
                    ImVec2(std::round(px0 + (pill_w - psz.x) * 0.5f), std::round(py0 + (pill_h - psz.y) * 0.5f)),
                    ui::to_imu32(t.text_on_accent),
                    probe_txt.c_str());
                ImGui::PopFont();
            }

            ImGui::SetCursorScreenPos(l0);
            ImGui::Dummy(ImVec2(canvas_w - 2.0f, total_lanes_h));
            if (scroll_to_probed_net_.has_value()) {
                if (!target_scroll_row_y.has_value()) {
                    scroll_to_probed_net_.reset();
                } else {
                    const float row_top = target_scroll_row_y->first;
                    const float row_bottom = target_scroll_row_y->second;
                    const float view_h = ImGui::GetWindowHeight();
                    const float scroll_y = ImGui::GetScrollY();
                    const float scroll_max_y = ImGui::GetScrollMaxY();
                    const float needed_max_y = std::max(0.0f, total_lanes_h - view_h);

                    if (row_bottom <= view_h) {
                        if (scroll_y > row_top) {
                            ImGui::SetScrollY(row_top);
                        }
                        scroll_to_probed_net_.reset();
                    } else {
                        const float target_scroll = std::max(0.0f, row_bottom - view_h);
                        if (scroll_max_y + 0.5f < std::min(target_scroll, needed_max_y)) {
                            ImGui::SetScrollY(scroll_max_y);
                            external_dirty_ = true;
                        } else {
                            if (row_top < scroll_y) {
                                ImGui::SetScrollY(std::clamp(row_top, 0.0f, scroll_max_y));
                            } else if (row_bottom > scroll_y + view_h) {
                                ImGui::SetScrollY(std::clamp(target_scroll, 0.0f, scroll_max_y));
                            }
                            scroll_to_probed_net_.reset();
                        }
                    }
                }
            }
        }
        ImGui::EndChild();
        ImGui::PopStyleVar(1);
        if (unprobe_requested.has_value()) {
            toggle_probe_net(*unprobe_requested);
        }

        if (drawer_cramped) {
            ImGui::SetCursorScreenPos(ImVec2(p0.x, p0.y + canvas_h));
            ImGui::Dummy(ImVec2(canvas_w, 0.0f));
            if (!wheel_handled && std::abs(io.MouseWheel) > 1e-4f &&
                ImGui::IsWindowHovered(ImGuiHoveredFlags_ChildWindows) &&
                ImGui::GetScrollMaxY() > 0.0f) {
                const float scroll_step = ui_ctx_.px(36.0f);
                const float next_scroll = std::clamp(
                    ImGui::GetScrollY() - io.MouseWheel * scroll_step,
                    0.0f,
                    ImGui::GetScrollMaxY());
                ImGui::SetScrollY(next_scroll);
                external_dirty_ = true;
            }
        }

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    void draw_right_drawer(const Rect& r) {
        const ThemeTokens& t = *ui_ctx_.theme;
        if (ImDrawList* bg_dl = ImGui::GetBackgroundDrawList()) {
            ui::draw_soft_shadow(
                bg_dl,
                ImVec2(r.x, r.y),
                ImVec2(r.x + r.w, r.y + r.h),
                0.0f,
                t.shadow_color,
                ui_ctx_.px(12.0f),
                0.0f);
        }

        ImGui::SetNextWindowPos(ImVec2(r.x, r.y));
        ImGui::SetNextWindowSize(ImVec2(r.w, r.h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(12.0f), ui_ctx_.px(12.0f)));
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.98f));
        ImGui::Begin(
            "##RightInspector", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        ImDrawList* rdl = ImGui::GetWindowDrawList();
        rdl->AddLine(ImVec2(r.x + 0.5f, r.y), ImVec2(r.x + 0.5f, r.y + r.h), ui::to_imu32(t.border), 1.0f);

        static constexpr std::array<const char*, 4> kTabLabels{"Board", "Pmod", "Decoders", "Faults"};
        static constexpr std::array<const char*, 4> kTabTips{
            "Board I/O, Push Buttons & Telemetry",
            "Pmod OLED Display & ADXL345 Tilt Sensor",
            "Live SPI, I2C & UART Protocol Decoders",
            "Pin Fault Injection & Workspace Presets",
        };
        if (const int clk = ui::segmented_pills(
                ui_ctx_, "##RightTabs", kTabLabels.data(), 4, active_right_tab_,
                34.0f, true, false, kTabTips.data());
            clk >= 0) {
            active_right_tab_ = clk;
        }
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));

        if (ImGui::BeginChild("##RightTabBody", ImVec2(0.0f, 0.0f), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
            if (active_right_tab_ == 0) {
                draw_tab_inspector();
            } else if (active_right_tab_ == 1) {
                draw_tab_pmod();
            } else if (active_right_tab_ == 2) {
                draw_tab_decoders();
            } else {
                draw_tab_faults_ws();
            }
        }
        ImGui::EndChild();

        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);
    }

    void draw_tab_inspector() {
        const ThemeTokens& t = *ui_ctx_.theme;
        const SceneInput sin = build_scene_input();

        // ---- 1. SELECTION Card ----
        ui::section_label(ui_ctx_, "SELECTION", false);
        ui::begin_studio_card(ui_ctx_, "##CardSelection", 10.0f);
        const auto& sel = scene_.selected();
        if (!sel) {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
            ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(t.text_secondary));
            ImGui::TextWrapped("Click any component or Pmod pin on the 3D board to inspect.");
            ImGui::PopStyleColor();
            ImGui::PopFont();
        } else if (sel->kind == PickHit::Kind::PmodCard) {
            const char* pname = pmod_port_name(sel->card_port);
            if (sel->card_part_id == kPmodCardPartIdOled) {
                ui::pin_badge(ui_ctx_, pname);
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
                ImGui::TextUnformatted("Pmod OLED (SSD1306)");
                ImGui::PopFont();
                const bool on = opts_.demo_mode
                    ? (pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on)
                    : (has_live_pmod_oled_ && live_pmod_oled_.display_on != 0u);
                const unsigned contrast = opts_.demo_mode
                    ? static_cast<unsigned>(pmod_oled_demo_.contrast)
                    : (has_live_pmod_oled_ ? static_cast<unsigned>(live_pmod_oled_.contrast) : 0u);
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::TextColored(
                    ui::to_imvec4(t.text_secondary),
                    "128x32 SPI \xC2\xB7 %s \xC2\xB7 Contrast %u",
                    on ? "ON" : "OFF",
                    contrast);
                ImGui::PopFont();
            } else if (sel->card_part_id == kPmodCardPartIdAcl) {
                ui::pin_badge(ui_ctx_, pname);
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
                ImGui::TextUnformatted("Pmod ACL (ADXL345)");
                ImGui::PopFont();
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::TextColored(
                    ui::to_imvec4(t.text_secondary),
                    "Pitch %+.1f\xC2\xB0 \xC2\xB7 Roll %+.1f\xC2\xB0 \xC2\xB7 Drag LMB to tilt",
                    static_cast<double>(pmod_cards_.acl_pitch_deg),
                    static_cast<double>(pmod_cards_.acl_roll_deg));
                ImGui::PopFont();
            }
        } else if (sel->kind == PickHit::Kind::PmodPin) {
            const auto pins = pmod_pin_specs();
            for (const auto& pin : pins) {
                if (pin.net_id == sel->id) {
                    const PmodPinMeta* meta = find_pmod_pin_meta(pin.net_id);
                    const bool pmod_valid = has_valid_pmod_visual();
                    const ipc::PmodPinVisual pv = pmod_valid ? current_pmod_pin_visual(pin.net_id) : ipc::PmodPinVisual{};
                    const uint8_t active_fault = pmod_valid
                        ? pv.fault
                        : (live() && ((analyzer_status_.active_fault_mask & (1ULL << pin.net_id)) != 0ULL)
                            ? pmod_pin_fault_from_kind(static_cast<FaultKind>(analyzer_status_.net_fault_kind[pin.net_id]))
                            : static_cast<uint8_t>(ipc::PmodPinFault::kNone));
                    const bool probed = is_pmod_net_probed(pin.net_id);
                    const bool can_fault = opts_.demo_mode || live();

                    char badge[24];
                    if (meta != nullptr) {
                        std::snprintf(badge, sizeof(badge), "%s · %s", meta->name, meta->ball);
                    } else {
                        std::snprintf(badge, sizeof(badge), "%.*s P%u",
                                      static_cast<int>(pin.port_name.size()), pin.port_name.data(),
                                      static_cast<unsigned>(pin.pin_number));
                    }
                    ui::pin_badge(ui_ctx_, badge);
                    ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
                    ImGui::Text("%s", meta != nullptr ? meta->role : "Pmod Signal Pin");
                    ImGui::PopFont();
                    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                    if (pmod_valid) {
                        ImGui::TextColored(
                            ui::to_imvec4(t.text_secondary),
                            "Net %u \xC2\xB7 %s \xC2\xB7 %s%s%s",
                            pin.net_id,
                            pmod_level_label(pv.level),
                            pmod_dir_label(pv.direction),
                            active_fault != ipc::PmodPinFault::kNone ? " \xC2\xB7 FAULT: " : "",
                            active_fault != ipc::PmodPinFault::kNone ? pmod_fault_label(active_fault) : "");
                    } else {
                        ImGui::TextColored(
                            ui::to_imvec4(t.text_secondary),
                            "Net %u \xC2\xB7 %s%s%s",
                            pin.net_id,
                            pmod_unavailable_label(),
                            active_fault != ipc::PmodPinFault::kNone ? " \xC2\xB7 FAULT: " : "",
                            active_fault != ipc::PmodPinFault::kNone ? pmod_fault_label(active_fault) : "");
                    }
                    ImGui::PopFont();

                    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
                    if (ui::pill_button(ui_ctx_, "##SelPinProbe", probed ? "Unprobe" : "Probe", probed, std::nullopt, !probed, false, "Toggle Logic Analyzer probe for this pin", 26.0f)) {
                        toggle_probe_net(pin.net_id);
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                    if (ui::pill_button(ui_ctx_, "##SelPinTrig", "Trigger", selected_net_ == static_cast<int>(pin.net_id), std::nullopt, false, false, "Set as Logic Analyzer trigger net", 26.0f)) {
                        selected_net_ = static_cast<int>(pin.net_id);
                        layout_.bottom_open = true;
                        external_dirty_ = true;
                    }
                    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
                    if (ui::pill_button(ui_ctx_, "##SelPinS0", "S0", active_fault == ipc::PmodPinFault::kStuck0, std::nullopt, false, !can_fault, "Inject Stuck-0 fault", 24.0f)) {
                        inject_pin_fault(pin.net_id, FaultKind::stuck_0);
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
                    if (ui::pill_button(ui_ctx_, "##SelPinS1", "S1", active_fault == ipc::PmodPinFault::kStuck1, std::nullopt, false, !can_fault, "Inject Stuck-1 fault", 24.0f)) {
                        inject_pin_fault(pin.net_id, FaultKind::stuck_1);
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
                    if (ui::pill_button(ui_ctx_, "##SelPinOz", "Open", active_fault == ipc::PmodPinFault::kOpen, std::nullopt, false, !can_fault, "Inject Open-Z fault", 24.0f)) {
                        inject_pin_fault(pin.net_id, FaultKind::open_z);
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(4.0f));
                    if (ui::pill_button(ui_ctx_, "##SelPinClr", "Clear", false, std::nullopt, false, !can_fault || active_fault == ipc::PmodPinFault::kNone, "Clear pin fault", 24.0f)) {
                        clear_pin_fault(pin.net_id);
                    }
                    break;
                }
            }
        } else if (const PartSpec* part = find_part_by_id(sel->id)) {
            const std::string part_name(part->name);
            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
            const ImVec2 dsz = ImGui::CalcTextSize(part_name.c_str());
            const ImVec2 dp0 = ImGui::GetCursorScreenPos();
            const float dw = dsz.x + ui_ctx_.px(12.0f);
            const float dh = ui_ctx_.px(22.0f);
            ImGui::Dummy(ImVec2(dw, dh));
            ImDrawList* dl = ImGui::GetWindowDrawList();
            dl->AddRectFilled(dp0, ImVec2(dp0.x + dw, dp0.y + dh), ui::to_imu32(t.amber_tint), ui_ctx_.px(5.0f));
            dl->AddText(
                ImVec2(std::round(dp0.x + ui_ctx_.px(6.0f)), std::round(dp0.y + (dh - dsz.y) * 0.5f)),
                ui::to_imu32(t.amber_tint_text),
                part_name.c_str());
            ImGui::PopFont();

            if (!part->pin_label.empty()) {
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                const std::string pin_str(part->pin_label);
                ImGui::SetCursorPosY(ImGui::GetCursorPosY() + ui_ctx_.px(2.0f));
                ui::pin_badge(ui_ctx_, pin_str.c_str());
            }
            if (!part->silkscreen.empty() && part->silkscreen != part->name) {
                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
                ImGui::TextColored(ui::to_imvec4(t.text_primary), "%.*s", static_cast<int>(part->silkscreen.size()), part->silkscreen.data());
                ImGui::PopFont();
            }
            if (part->signal_net_id >= 0) {
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
                ImGui::TextColored(
                    ui::to_imvec4(t.text_secondary),
                    "Net %d  \xC2\xB7  Bit %d  \xC2\xB7  Val %s",
                    part->signal_net_id, static_cast<int>(part->bit_index),
                    (part->bit_index >= 0) ? format_net_bit(static_cast<uint32_t>(part->signal_net_id), static_cast<uint32_t>(part->bit_index)).c_str() : "-");
                ImGui::PopFont();
            }
        }
        ui::end_studio_card(ui_ctx_);

        // ---- 2. BOARD I/O Card (Responsive 8x1 or 4x2 Grid: LD7..LD0 directly above SW7..SW0 + Pin Badges) ----
        ui::section_label(ui_ctx_, "BOARD I/O");
        ui::begin_studio_card(ui_ctx_, "##CardBoardIo", 10.0f);
        static constexpr std::array<const char*, 8> kSwPins{"F22", "G22", "H22", "F21", "H19", "H18", "H17", "M15"};
        static constexpr std::array<const char*, 8> kLdPins{"T22", "T21", "U22", "U21", "V22", "W22", "U19", "U14"};
        const bool led_fault = (sin.fault_mask_64 & (1ULL << 18u)) != 0u;
        const float grid_w = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f);
        const float col_min_w = ui_ctx_.px(31.0f);
        const bool two_rows = (grid_w < 8.0f * col_min_w);
        const int cols_per_row = two_rows ? 4 : 8;
        const float col_w = grid_w / static_cast<float>(cols_per_row);
        const ImVec2 io_org = ImGui::GetCursorScreenPos();
        const float row_h = ui_ctx_.px(116.0f);
        const float row_gap = ui_ctx_.px(10.0f);
        const float total_io_h = two_rows ? (row_h * 2.0f + row_gap) : row_h;

        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (two_rows) {
            const float div_y = std::round(io_org.y + row_h + row_gap * 0.5f);
            dl->AddLine(ImVec2(io_org.x, div_y), ImVec2(io_org.x + grid_w, div_y), ui::to_imu32(t.border, 0.75f), 1.0f);
        }
        for (int idx = 0; idx < 8; ++idx) {
            const int b = 7 - idx; // Left-to-right 7..0 matching physical ZedBoard (row 1: 7..4, row 2: 3..0)
            const int row = idx / cols_per_row;
            const int col = idx % cols_per_row;
            const float cx = io_org.x + static_cast<float>(col) * col_w;
            const float y_led = io_org.y + static_cast<float>(row) * (row_h + row_gap);
            const float y_sw = y_led + ui_ctx_.px(42.0f);
            const float y_sw_lbl = y_sw + ui_ctx_.px(38.0f);
            const float y_pin = y_sw_lbl + ui_ctx_.px(17.0f);
            const bool is_x = sin.has_visual_state
                ? (((sin.led_x_mask >> b) & 1u) != 0u)
                : (((sin.leds_x >> b) & 1u) != 0u);
            const bool is_z = sin.has_visual_state
                ? (((sin.led_z_mask >> b) & 1u) != 0u)
                : (((sin.leds_z >> b) & 1u) != 0u);
            const bool is_fault = sin.has_visual_state
                ? (((sin.led_fault_mask >> b) & 1u) != 0u)
                : led_fault;
            const float pwm_duty = sin.has_visual_state
                ? std::clamp(sin.led_duty[static_cast<std::size_t>(b)], 0.0f, 1.0f)
                : -1.0f;
            const bool ld_on = sin.has_visual_state ? (pwm_duty > 0.01f) : (((sin.leds_val >> b) & 1u) != 0u);
            const bool sw_on = ((sin.switches_val >> b) & 1u) != 0u;

            char ld_lbl[8];
            char sw_lbl[8];
            char sw_id[20];
            char ld_state_buf[16];
            char tip[112];
            std::snprintf(ld_lbl, sizeof(ld_lbl), "LD%d", b);
            std::snprintf(sw_lbl, sizeof(sw_lbl), "SW%d", b);
            std::snprintf(sw_id, sizeof(sw_id), "##VSw%d", b);
            if (is_x) {
                std::snprintf(ld_state_buf, sizeof(ld_state_buf), "X");
            } else if (is_z) {
                std::snprintf(ld_state_buf, sizeof(ld_state_buf), "Z");
            } else if (sin.has_visual_state) {
                const int pct = static_cast<int>(std::lround(pwm_duty * 100.0f));
                if (pct <= 0) {
                    std::snprintf(ld_state_buf, sizeof(ld_state_buf), "OFF");
                } else {
                    std::snprintf(ld_state_buf, sizeof(ld_state_buf), "%d%%", pct);
                }
            } else {
                std::snprintf(ld_state_buf, sizeof(ld_state_buf), "%s", ld_on ? "ON" : "OFF");
            }
            std::snprintf(
                tip, sizeof(tip),
                "SW%d \xC2\xB7 pin %s \xC2\xB7 click to toggle\nLD%d \xC2\xB7 pin %s (%s)",
                b, kSwPins[static_cast<std::size_t>(b)],
                b, kLdPins[static_cast<std::size_t>(b)],
                ld_state_buf);

            // Top: 16 px LED dot + LD7..LD0
            ImGui::SetCursorScreenPos(ImVec2(cx, y_led));
            ui::led_lamp(ui_ctx_, ld_lbl, ld_on, is_x, is_z, is_fault, col_w, tip, pwm_duty);

            // Middle: 18x32 vertical tactile slide switch
            ImGui::SetCursorScreenPos(ImVec2(cx, y_sw));
            if (ui::vertical_slide_switch(ui_ctx_, sw_id, sw_on, col_w, tip)) {
                toggle_switch(static_cast<unsigned>(b));
            }

            // SW7..SW0 label (Mono 12)
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
            const ImVec2 sw_ts = ImGui::CalcTextSize(sw_lbl);
            dl->AddText(
                ImVec2(std::round(cx + (col_w - sw_ts.x) * 0.5f), std::round(y_sw_lbl)),
                ui::to_imu32(sw_on ? t.text_primary : t.text_secondary),
                sw_lbl);
            ImGui::PopFont();

            // Bottom: M15..F22 pin badge (18 px tall, Mono 12)
            const float badge_w = std::min(col_w - ui_ctx_.px(3.0f), ui_ctx_.px(34.0f));
            ImGui::SetCursorScreenPos(ImVec2(std::round(cx + (col_w - badge_w) * 0.5f), std::round(y_pin)));
            ui::pin_badge(ui_ctx_, kSwPins[static_cast<std::size_t>(b)], badge_w);
        }
        ImGui::SetCursorScreenPos(ImVec2(io_org.x, io_org.y + total_io_h));
        ImGui::Dummy(ImVec2(grid_w, 0.0f));
        ui::end_studio_card(ui_ctx_);

        // ---- 3. PUSH BUTTONS Card (5-Way D-Pad Cross + PB1/PB2 Stack) ----
        ui::section_label(ui_ctx_, "PUSH BUTTONS");
        ui::begin_studio_card(ui_ctx_, "##CardButtons", 11.0f);
        const float pb_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        const ImVec2 pb_org = ImGui::GetCursorScreenPos();
        const float d_sz = ui_ctx_.px(36.0f);
        const float d_gap = ui_ctx_.px(6.0f);
        const float d_step = d_sz + d_gap;

        auto draw_hold_btn = [&](unsigned bit, const char* id, const char* lbl, const char* tip, ImVec2 pos, float w_logical = 36.0f) {
            ImGui::SetCursorScreenPos(pos);
            const bool cur_down = ((sin.buttons_val >> bit) & 1u) != 0u;
            const bool held_now = ui::dpad_button(ui_ctx_, id, lbl, cur_down, t.accent_primary, tip, 36.0f, w_logical);
            if (bit < ui_btn_held_.size() && held_now != ui_btn_held_[bit]) {
                ui_btn_held_[bit] = held_now;
                press_button(bit, held_now, false);
            }
        };

        // 5-Way D-Pad cross (bits: 0=BTNC, 1=BTND, 2=BTNL, 3=BTNR, 4=BTNU)
        draw_hold_btn(4u, "##DpU", "U", "BTNU \xC2\xB7 pin T18 \xC2\xB7 Hold to press (T)", ImVec2(pb_org.x + d_step, pb_org.y));
        draw_hold_btn(2u, "##DpL", "L", "BTNL \xC2\xB7 pin N15 \xC2\xB7 Hold to press (E)", ImVec2(pb_org.x, pb_org.y + d_step));
        draw_hold_btn(0u, "##DpC", "C", "BTNC \xC2\xB7 pin P16 \xC2\xB7 Hold to press (Q)", ImVec2(pb_org.x + d_step, pb_org.y + d_step));
        draw_hold_btn(3u, "##DpR", "R", "BTNR \xC2\xB7 pin R18 \xC2\xB7 Hold to press (R)", ImVec2(pb_org.x + d_step * 2.0f, pb_org.y + d_step));
        draw_hold_btn(1u, "##DpD", "D", "BTND \xC2\xB7 pin R16 \xC2\xB7 Hold to press (W)", ImVec2(pb_org.x + d_step, pb_org.y + d_step * 2.0f));

        // Subtle D-pad legend + PB1 (MIO50) & PB2 (MIO51) stack on right
        const float dpad_total_w = d_sz * 3.0f + d_gap * 2.0f;
        const float dpad_total_h = d_sz * 3.0f + d_gap * 2.0f;
        const float aux_x = pb_org.x + dpad_total_w + ui_ctx_.px(16.0f);
        const float aux_w = std::max(ui_ctx_.px(110.0f), pb_w - (dpad_total_w + ui_ctx_.px(16.0f)));
        const float aux_btn_w_logical = std::max(56.0f, (aux_w - ui_ctx_.px(56.0f)) / ui_ctx_.dpi_scale);

        // Vertical hairline separating D-pad from PB1/PB2
        dl->AddLine(
            ImVec2(pb_org.x + dpad_total_w + ui_ctx_.px(8.0f), pb_org.y + ui_ctx_.px(4.0f)),
            ImVec2(pb_org.x + dpad_total_w + ui_ctx_.px(8.0f), pb_org.y + dpad_total_h - ui_ctx_.px(4.0f)),
            ui::to_imu32(t.border),
            1.0f);

        const float pb1_y = pb_org.y + ui_ctx_.px(14.0f);
        const float pb2_y = pb1_y + d_sz + ui_ctx_.px(14.0f);
        draw_hold_btn(5u, "##AuxPb1", "PB1", "PB1 \xC2\xB7 pin MIO50 \xC2\xB7 Hold to press", ImVec2(aux_x, pb1_y), aux_btn_w_logical);
        ImGui::SetCursorScreenPos(ImVec2(aux_x + ui_ctx_.px(aux_btn_w_logical) + ui_ctx_.px(8.0f), pb1_y + ui_ctx_.px(9.0f)));
        ui::pin_badge(ui_ctx_, "MIO50");

        draw_hold_btn(6u, "##AuxPb2", "PB2", "PB2 \xC2\xB7 pin MIO51 \xC2\xB7 Hold to press", ImVec2(aux_x, pb2_y), aux_btn_w_logical);
        ImGui::SetCursorScreenPos(ImVec2(aux_x + ui_ctx_.px(aux_btn_w_logical) + ui_ctx_.px(8.0f), pb2_y + ui_ctx_.px(9.0f)));
        ui::pin_badge(ui_ctx_, "MIO51");

        ImGui::SetCursorScreenPos(ImVec2(pb_org.x, pb_org.y + dpad_total_h));
        ImGui::Dummy(ImVec2(pb_w, 0.0f));
        ui::end_studio_card(ui_ctx_);

        if (!opts_.demo_mode && has_snapshot_ && snapshot_.mode == 0u) {
            ui::section_label(ui_ctx_, "PL 7-SEGMENT PANEL");
            ui::begin_studio_card(ui_ctx_, "##CardSevenSeg");
            const auto pos = ImGui::GetCursorScreenPos();
            ImGui::InvisibleButton("##SevenSegMini", ImVec2(ui_ctx_.px(166.0f), ui_ctx_.px(78.0f)));
            dl->AddRectFilled(pos, ImVec2(pos.x + ui_ctx_.px(166.0f), pos.y + ui_ctx_.px(78.0f)), ui::to_imu32(t.surface0), ui_ctx_.px(6.0f));
            auto draw_digit = [&](ImVec2 p, const Value& v) {
                const ImVec2 segs[7][2]{
                    {{9, 2}, {40, 7}}, {{41, 8}, {46, 31}}, {{41, 37}, {46, 60}},
                    {{9, 61}, {40, 66}}, {{3, 37}, {8, 60}}, {{3, 8}, {8, 31}}, {{9, 31}, {40, 36}}
                };
                for (unsigned n = 0u; n < 7u; ++n) {
                    const bool is_x = v.width && ((v.x >> n) & 1u);
                    const bool is_z = v.width && ((v.z >> n) & 1u);
                    const bool is_1 = v.width && ((v.bits >> n) & 1u);
                    const ImU32 c = is_x ? ui::to_imu32(t.accent_primary) :
                                    is_z ? IM_COL32(83, 164, 240, 255) :
                                    is_1 ? ui::to_imu32(t.accent_live) : ui::to_imu32(t.surface3);
                    dl->AddRectFilled(
                        ImVec2(p.x + ui_ctx_.px(segs[n][0].x), p.y + ui_ctx_.px(segs[n][0].y)),
                        ImVec2(p.x + ui_ctx_.px(segs[n][1].x), p.y + ui_ctx_.px(segs[n][1].y)),
                        c, ui_ctx_.px(2.0f));
                }
            };
            draw_digit(ImVec2(pos.x + ui_ctx_.px(18.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[20]);
            draw_digit(ImVec2(pos.x + ui_ctx_.px(92.0f), pos.y + ui_ctx_.px(5.0f)), snapshot_.signals[19]);
            ui::end_studio_card(ui_ctx_);
        }

        // ---- 4. TELEMETRY Card (Header + IPC Transport Badge, SW/LD KPIs & Metric Rows) ----
        {
            ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));
            const ImVec2 hdr_p = ImGui::GetCursorScreenPos();
            const float hdr_avail_w = std::max(ui_ctx_.px(60.0f), ImGui::GetContentRegionAvail().x);
            ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
            ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
            const char* ipc_lbl = "Demo";
            ColorRgba ipc_dot = t.accent_primary;
            ColorRgba ipc_bg = t.surface3;
            ColorRgba ipc_fg = t.text_primary;
            if (!opts_.demo_mode) {
                if (client_ && client_->visual_attached()) {
                    ipc_lbl = "IPC v12";
                    ipc_dot = t.accent_live;
                    ipc_bg = t.accent_live.with_alpha(t.is_dark ? 0.16f : 0.12f);
                    ipc_fg = t.text_primary;
                } else if (client_) {
                    ipc_lbl = "IPC v11";
                    ipc_dot = t.accent_primary;
                    ipc_bg = t.surface3;
                    ipc_fg = t.text_primary;
                } else {
                    ipc_lbl = "Offline";
                    ipc_dot = t.accent_danger;
                    ipc_bg = t.surface3;
                    ipc_fg = t.text_secondary;
                }
            }
            const ImVec2 title_sz = ImGui::CalcTextSize("TELEMETRY");
            const ImVec2 bdg_sz = ImGui::CalcTextSize(ipc_lbl);
            const float bdg_h = ui_ctx_.px(18.0f);
            const float bdg_pad_x = ui_ctx_.px(7.0f);
            const float bdg_dot_r = ui_ctx_.px(2.8f);
            const float bdg_gap = ui_ctx_.px(5.0f);
            const float bdg_w = bdg_pad_x * 2.0f + bdg_dot_r * 2.0f + bdg_gap + bdg_sz.x;
            const float row_h_hdr = std::max(title_sz.y, bdg_h);

            dl->AddText(
                ImVec2(std::round(hdr_p.x), std::round(hdr_p.y + (row_h_hdr - title_sz.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                "TELEMETRY");

            const ImVec2 bp0(std::round(hdr_p.x + hdr_avail_w - bdg_w), std::round(hdr_p.y + (row_h_hdr - bdg_h) * 0.5f));
            const ImVec2 bp1(bp0.x + bdg_w, bp0.y + bdg_h);
            dl->AddRectFilled(bp0, bp1, ui::to_imu32(ipc_bg), bdg_h * 0.5f);
            dl->AddRect(bp0, bp1, ui::to_imu32(t.border), bdg_h * 0.5f, ImDrawFlags_None, 1.0f);
            const ImVec2 dc(bp0.x + bdg_pad_x + bdg_dot_r, bp0.y + bdg_h * 0.5f);
            dl->AddCircleFilled(dc, bdg_dot_r, ui::to_imu32(ipc_dot), 12);
            dl->AddText(
                ImVec2(std::round(dc.x + bdg_dot_r + bdg_gap), std::round(bp0.y + (bdg_h - bdg_sz.y) * 0.5f)),
                ui::to_imu32(ipc_fg),
                ipc_lbl);
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(hdr_avail_w, row_h_hdr));
        }
        ui::begin_studio_card(ui_ctx_, "##CardTelemetry", 10.0f);
        const float tel_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        const float kpi_gap = ui_ctx_.px(8.0f);
        const float kpi_w = (tel_w - kpi_gap) * 0.5f;
        const float kpi_h = ui_ctx_.px(54.0f);
        const ImVec2 kpi_org = ImGui::GetCursorScreenPos();

        auto draw_kpi_tile = [&](ImVec2 p, const char* title, const char* hex_val, ColorRgba val_col) {
            const ImVec2 p1(p.x + kpi_w, p.y + kpi_h);
            const ColorRgba tile_bg = t.is_dark ? t.surface1 : t.surface3;
            dl->AddRectFilled(p, p1, ui::to_imu32(tile_bg), ui_ctx_.px(7.0f));
            dl->AddRect(p, p1, ui::to_imu32(t.border), ui_ctx_.px(7.0f), ImDrawFlags_None, 1.0f);

            ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(12));
            dl->AddText(ImVec2(std::round(p.x + ui_ctx_.px(10.0f)), std::round(p.y + ui_ctx_.px(7.0f))), ui::to_imu32(t.text_secondary), title);
            ImGui::PopFont();

            ImFont* mb = fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono;
            ImGui::PushFont(mb, ui_ctx_.font_px(18));
            dl->AddText(ImVec2(std::round(p.x + ui_ctx_.px(10.0f)), std::round(p.y + ui_ctx_.px(25.0f))), ui::to_imu32(val_col), hex_val);
            ImGui::PopFont();
        };

        char sw_hex[12];
        char ld_hex[12];
        std::snprintf(sw_hex, sizeof(sw_hex), "0x%02X", static_cast<unsigned>(sin.switches_val));
        std::snprintf(ld_hex, sizeof(ld_hex), "0x%02X", static_cast<unsigned>(sin.leds_val));
        draw_kpi_tile(kpi_org, "SW", sw_hex, t.text_primary);
        draw_kpi_tile(ImVec2(kpi_org.x + kpi_w + kpi_gap, kpi_org.y), "LD", ld_hex, (sin.leds_val != 0u) ? t.accent_live : t.text_primary);
        ImGui::Dummy(ImVec2(tel_w, kpi_h + ui_ctx_.px(8.0f)));

        auto draw_metric_row = [&](const char* key, const char* val) {
            const ImVec2 rp = ImGui::GetCursorScreenPos();
            const float rh = ui_ctx_.px(22.0f);
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            const ImVec2 ksz = ImGui::CalcTextSize(key);
            dl->AddText(ImVec2(std::round(rp.x), std::round(rp.y + (rh - ksz.y) * 0.5f)), ui::to_imu32(t.text_secondary), key);
            ImGui::PopFont();

            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
            const ImVec2 vsz = ImGui::CalcTextSize(val);
            dl->AddText(
                ImVec2(std::round(rp.x + tel_w - vsz.x), std::round(rp.y + (rh - vsz.y) * 0.5f)),
                ui::to_imu32(t.text_primary),
                val);
            ImGui::PopFont();
            ImGui::Dummy(ImVec2(tel_w, rh));
        };

        char rate_buf[48];
        if (opts_.demo_mode) {
            std::snprintf(rate_buf, sizeof(rate_buf), "Interactive Demo");
        } else if (has_snapshot_) {
            std::snprintf(rate_buf, sizeof(rate_buf), "%.0f cyc/s", throughput_);
        } else {
            std::snprintf(rate_buf, sizeof(rate_buf), "Disconnected");
        }
        draw_metric_row("Mode / Rate", rate_buf);

        char cyc_buf[48];
        if (opts_.demo_mode) {
            const std::string clk_s = format_clock_ps(demo_time_ps_);
            std::snprintf(cyc_buf, sizeof(cyc_buf), "%s", clk_s.c_str());
        } else if (has_snapshot_) {
            std::snprintf(cyc_buf, sizeof(cyc_buf), "%llu cyc", static_cast<unsigned long long>(snapshot_.cycles));
        } else {
            std::snprintf(cyc_buf, sizeof(cyc_buf), "0 cyc");
        }
        draw_metric_row("Sim Clock", cyc_buf);

        char phy_buf[64];
        if (opts_.demo_mode) {
            std::snprintf(phy_buf, sizeof(phy_buf), "%s", demo_eth_link_ ? "1000M FD (Demo)" : "No Link (Demo)");
        } else if (has_visual_state_ && live()) {
            if ((visual_state_.flags & ipc::kVisualFlagPhyValid) != 0u) {
                if (visual_state_.phy_link_up != 0u) {
                    const char* spd = (visual_state_.phy_speed_code >= 2u)
                        ? "1000M"
                        : ((visual_state_.phy_speed_code == 1u) ? "100M" : "10M");
                    const char* dup = (visual_state_.phy_full_duplex != 0u) ? "FD" : "HD";
                    std::snprintf(
                        phy_buf, sizeof(phy_buf),
                        "%s %s \xC2\xB7 TX %llu / RX %llu",
                        spd, dup,
                        static_cast<unsigned long long>(visual_state_.phy_tx_frames),
                        static_cast<unsigned long long>(visual_state_.phy_rx_frames));
                } else {
                    std::snprintf(phy_buf, sizeof(phy_buf), "No Link");
                }
            } else {
                std::snprintf(phy_buf, sizeof(phy_buf), "PL Only");
            }
        } else if (has_snapshot_) {
            if (snapshot_.mode >= 2u) {
                std::snprintf(phy_buf, sizeof(phy_buf), "Mode %u (v11)", static_cast<unsigned>(snapshot_.mode));
            } else {
                std::snprintf(phy_buf, sizeof(phy_buf), "PL Only");
            }
        } else {
            std::snprintf(phy_buf, sizeof(phy_buf), "Disconnected");
        }
        draw_metric_row("Ethernet PHY", phy_buf);

        const auto& rst = renderer_.stats();
        char tier_buf[48];
        const float fps = opts_.deterministic ? 60.0f : ImGui::GetIO().Framerate;
        if (rst.msaa_samples > 1u) {
            std::snprintf(tier_buf, sizeof(tier_buf), "GPU %ux MSAA \xC2\xB7 %.0f fps", rst.msaa_samples, fps);
        } else if (rst.tier == QualityTier::Gpu) {
            std::snprintf(tier_buf, sizeof(tier_buf), "GPU FXAA \xC2\xB7 %.0f fps", fps);
        } else {
            std::snprintf(tier_buf, sizeof(tier_buf), "SW FXAA \xC2\xB7 %.0f fps", fps);
        }
        draw_metric_row("Render Tier", tier_buf);

        if ((!opts_.demo_mode || status_is_error_) && !status_message_.empty()) {
            ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
            const ImVec2 sp = ImGui::GetCursorScreenPos();
            dl->AddLine(sp, ImVec2(sp.x + tel_w, sp.y), ui::to_imu32(t.border, 0.75f), 1.0f);
            ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

            ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
            ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
            ImGui::TextColored(
                ui::to_imvec4(status_is_error_ ? t.accent_danger : t.text_secondary),
                "%s",
                status_is_error_ ? "WORKER DIAGNOSTIC" : "WORKER STATUS");
            ImGui::PopFont();
            if (status_is_error_) {
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                if (ui::pill_button(ui_ctx_, "##ClrWorkerDiag", "Dismiss", false, std::nullopt, false, false, "Clear diagnostic message", 22.0f, 0.0f, false, true)) {
                    status_message_.clear();
                    status_is_error_ = false;
                }
            }
            if (!status_message_.empty()) {
                ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                ImGui::PushStyleColor(ImGuiCol_Text, ui::to_imvec4(status_is_error_ ? t.text_primary : t.text_secondary));
                ImGui::TextWrapped("%s", status_message_.c_str());
                ImGui::PopStyleColor();
                ImGui::PopFont();
            }
        }

        ui::end_studio_card(ui_ctx_);

        // ---- 5. 3D PMOD CARDS (SNAP-ON) Collapsible Studio Section ----
        {
            ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(8.0f)));
            const ImVec2 hdr_p = ImGui::GetCursorScreenPos();
            const float hdr_w = std::max(ui_ctx_.px(100.0f), ImGui::GetContentRegionAvail().x);
            const float hdr_h = ui_ctx_.px(22.0f);
            if (ImGui::InvisibleButton("##TogglePmodCardsSec", ImVec2(hdr_w, hdr_h), ImGuiButtonFlags_EnableNav)) {
                pmod_cards_section_open_ = !pmod_cards_section_open_;
                external_dirty_ = true;
            }
            if (ImGui::IsItemHovered()) {
                ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            }
            ImFont* f_semi = fonts_.semibold ? fonts_.semibold : fonts_.sans;
            ImGui::PushFont(f_semi, ui_ctx_.font_px(12));
            const float chev_r = ui_ctx_.px(3.2f);
            const ImVec2 chev_c(std::round(hdr_p.x + ui_ctx_.px(5.0f)), std::round(hdr_p.y + hdr_h * 0.5f));
            const ImU32 chev_col = ui::to_imu32(t.text_secondary);
            if (pmod_cards_section_open_) {
                const ImVec2 pts[3]{
                    {chev_c.x - chev_r, chev_c.y - chev_r * 0.45f},
                    {chev_c.x, chev_c.y + chev_r * 0.55f},
                    {chev_c.x + chev_r, chev_c.y - chev_r * 0.45f},
                };
                dl->AddPolyline(pts, 3, chev_col, ImDrawFlags_None, ui_ctx_.px(1.5f));
            } else {
                const ImVec2 pts[3]{
                    {chev_c.x - chev_r * 0.45f, chev_c.y - chev_r},
                    {chev_c.x + chev_r * 0.55f, chev_c.y},
                    {chev_c.x - chev_r * 0.45f, chev_c.y + chev_r},
                };
                dl->AddPolyline(pts, 3, chev_col, ImDrawFlags_None, ui_ctx_.px(1.5f));
            }
            const char* sec_title = "3D PMOD CARDS (SNAP-ON)";
            const ImVec2 tsz = ImGui::CalcTextSize(sec_title);
            dl->AddText(
                ImVec2(std::round(hdr_p.x + ui_ctx_.px(14.0f)), std::round(hdr_p.y + (hdr_h - tsz.y) * 0.5f)),
                ui::to_imu32(t.text_secondary),
                sec_title);
            const int attached_cnt = (pmod_cards_.oled_port >= 0 ? 1 : 0) + (pmod_cards_.acl_port >= 0 ? 1 : 0);
            char cnt_buf[20];
            std::snprintf(cnt_buf, sizeof(cnt_buf), "%d attached", attached_cnt);
            const ImVec2 csz = ImGui::CalcTextSize(cnt_buf);
            dl->AddText(
                ImVec2(std::round(hdr_p.x + hdr_w - csz.x), std::round(hdr_p.y + (hdr_h - csz.y) * 0.5f)),
                ui::to_imu32(attached_cnt > 0 ? t.accent_live : t.text_muted),
                cnt_buf);
            ImGui::PopFont();
        }
        if (pmod_cards_section_open_) {
            ui::begin_studio_card(ui_ctx_, "##CardPmodCards3d", 10.0f);
            const float cw = std::max(ui_ctx_.px(120.0f), ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f);
            static constexpr const char* kPortItems[] = {"Detached", "JA", "JB", "JC", "JD"};

            // --- Pmod OLED Card Controls ---
            {
                const bool oled_attached = (pmod_cards_.oled_port >= 0 && pmod_cards_.oled_port <= 3);
                const bool oled_on = opts_.demo_mode
                    ? (oled_attached && pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on)
                    : (has_live_pmod_oled_ && live_pmod_oled_.display_on != 0u);
                const unsigned contrast = opts_.demo_mode
                    ? static_cast<unsigned>(pmod_oled_demo_.contrast)
                    : (has_live_pmod_oled_ ? static_cast<unsigned>(live_pmod_oled_.contrast) : 0u);

                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
                ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod OLED");
                ImGui::PopFont();
                ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
                char oled_badge[36];
                if (!oled_attached) {
                    std::snprintf(oled_badge, sizeof(oled_badge), "DETACHED");
                } else {
                    std::snprintf(oled_badge, sizeof(oled_badge), "%s \xC2\xB7 C:%u", oled_on ? "ON" : "OFF", contrast);
                }
                ui::status_chip(
                    ui_ctx_,
                    oled_badge,
                    !oled_attached ? t.text_muted : (oled_on ? t.accent_live : t.accent_primary));

                int oled_idx = oled_attached ? (pmod_cards_.oled_port + 1) : 0;
                if (ui::studio_combo(
                        ui_ctx_, "##Card3dOledPort", oled_idx, kPortItems, IM_ARRAYSIZE(kPortItems),
                        cw, "Snap-on 3D Pmod OLED header port", false, 28.0f)) {
                    const int desired_port = oled_idx - 1;
                    if (desired_port >= 0 && desired_port == pmod_cards_.acl_port) {
                        show_toast(std::string("Port ") + pmod_port_name(desired_port) + " is occupied by Pmod ACL", true);
                    } else if (desired_port != pmod_cards_.oled_port) {
                        pmod_cards_.oled_port = desired_port;
                        mark_pmod_cards_edited();
                        send_pmod_cards_command();
                    }
                }
                if (opts_.demo_mode && oled_attached) {
                    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
                    const bool demo_on = pmod_oled_demo_.display_on && pmod_oled_demo_.vdd_on && pmod_oled_demo_.vbat_on;
                    if (ui::pill_button(ui_ctx_, "##CardOledDemoPat", "Demo Pattern", demo_on && !pmod_oled_demo_.inverted, std::nullopt, false, false, "Toggle 3D Pmod OLED demo pattern", 26.0f)) {
                        if (demo_on) {
                            pmod_oled_demo_.display_on = false;
                        } else {
                            pmod_oled_demo_.load_demo_pattern();
                        }
                        pmod_oled_tex_dirty_ = true;
                        external_dirty_ = true;
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                    if (ui::pill_button(ui_ctx_, "##CardOledDemoInv", "Invert", pmod_oled_demo_.inverted, std::nullopt, false, false, "Invert 3D Pmod OLED pixels", 26.0f)) {
                        pmod_oled_demo_.inverted = !pmod_oled_demo_.inverted;
                        external_dirty_ = true;
                    }
                }
            }

            ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
            {
                const ImVec2 sp = ImGui::GetCursorScreenPos();
                dl->AddLine(sp, ImVec2(sp.x + cw, sp.y), ui::to_imu32(t.border, 0.75f), 1.0f);
            }
            ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

            // --- Pmod ACL (ADXL345) Card Controls ---
            {
                const bool acl_attached = (pmod_cards_.acl_port >= 0 && pmod_cards_.acl_port <= 3);
                ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(13));
                ImGui::TextColored(ui::to_imvec4(t.text_primary), "Pmod ACL (ADXL345)");
                ImGui::PopFont();

                int acl_idx = acl_attached ? (pmod_cards_.acl_port + 1) : 0;
                if (ui::studio_combo(
                        ui_ctx_, "##Card3dAclPort", acl_idx, kPortItems, IM_ARRAYSIZE(kPortItems),
                        cw, "Snap-on 3D Pmod ACL header port", false, 28.0f)) {
                    const int desired_port = acl_idx - 1;
                    if (desired_port >= 0 && desired_port == pmod_cards_.oled_port) {
                        show_toast(std::string("Port ") + pmod_port_name(desired_port) + " is occupied by Pmod OLED", true);
                    } else if (desired_port != pmod_cards_.acl_port) {
                        pmod_cards_.acl_port = desired_port;
                        mark_pmod_cards_edited();
                        send_pmod_cards_command();
                    }
                }

                if (acl_attached) {
                    bool acl_changed = false;
                    bool card_acl_shock = false;
                    ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
                    ImGui::SetNextItemWidth(cw);
                    if (ImGui::SliderFloat("##CardAclPitch", &pmod_cards_.acl_pitch_deg, -85.0f, 85.0f, "Pitch %+.1f deg")) {
                        acl_changed = true;
                    }
                    ImGui::SetNextItemWidth(cw);
                    if (ImGui::SliderFloat("##CardAclRoll", &pmod_cards_.acl_roll_deg, -85.0f, 85.0f, "Roll %+.1f deg")) {
                        acl_changed = true;
                    }
                    ImGui::SetNextItemWidth(cw);
                    if (ImGui::SliderFloat("##CardAclYaw", &pmod_cards_.acl_yaw_deg, -180.0f, 180.0f, "Yaw %+.1f deg")) {
                        acl_changed = true;
                    }
                    ImGui::PopFont();

                    if (ui::pill_button(ui_ctx_, "##CardAclFlat", "Reset Flat", false, std::nullopt, false, false, "Reset ACL card pitch/roll/yaw to 0 deg", 26.0f)) {
                        pmod_cards_.acl_pitch_deg = 0.0f;
                        pmod_cards_.acl_roll_deg = 0.0f;
                        pmod_cards_.acl_yaw_deg = 0.0f;
                        pmod_cards_.acl_free_fall = false;
                        pmod_cards_.acl_vibration = false;
                        acl_changed = true;
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
                    if (ui::pill_button(ui_ctx_, "##CardAclShock", "Shock Impulse", false, std::nullopt, false, false, "Inject +4g 40 ms shock impulse into ADXL345", 26.0f)) {
                        card_acl_shock = true;
                    }

                    if (ui::studio_toggle(ui_ctx_, "##CardAclFF", "Free-Fall", pmod_cards_.acl_free_fall, "Simulate 0 g free-fall", false)) {
                        acl_changed = true;
                    }
                    ImGui::SameLine(0.0f, ui_ctx_.px(10.0f));
                    if (ui::studio_toggle(ui_ctx_, "##CardAclVib", "Vibration", pmod_cards_.acl_vibration, "Inject sinusoidal vibration", true)) {
                        acl_changed = true;
                    }
                    if (pmod_cards_.acl_vibration) {
                        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
                        ImGui::SetNextItemWidth(cw);
                        if (ImGui::SliderFloat("##CardAclVibAmp", &pmod_cards_.acl_vib_amp_g, 0.0f, 4.0f, "Vib Amp %.2f g")) {
                            acl_changed = true;
                        }
                        ImGui::SetNextItemWidth(cw);
                        if (ImGui::SliderFloat("##CardAclVibFreq", &pmod_cards_.acl_vib_freq_hz, 1.0f, 100.0f, "Vib Freq %.1f Hz")) {
                            acl_changed = true;
                        }
                        ImGui::PopFont();
                    }

                    if (acl_changed) {
                        mark_pmod_cards_edited();
                        send_pmod_cards_command();
                    }
                    if (card_acl_shock) {
                        request_pmod_acl_shock();
                    }

                    // Live ADXL345 X / Y / Z (g + LSB + INT1/INT2 + samples) telemetry readout
                    const bool live_acl = has_matching_live_pmod_acl(pmod_cards_.acl_port);
                    const bool waiting_for_worker = (!opts_.demo_mode && !live_acl);

                    ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
                    const ImVec2 tb0 = ImGui::GetCursorScreenPos();
                    const float tb_h = ui_ctx_.px(72.0f);
                    const ImVec2 tb1(tb0.x + cw, tb0.y + tb_h);
                    dl->AddRectFilled(tb0, tb1, ui::to_imu32(t.is_dark ? t.surface1 : t.surface3), ui_ctx_.px(6.0f));
                    dl->AddRect(tb0, tb1, ui::to_imu32(t.border), ui_ctx_.px(6.0f), ImDrawFlags_None, 1.0f);

                    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(11));
                    const float lx = std::round(tb0.x + ui_ctx_.px(8.0f));
                    const float ly = std::round(tb0.y + ui_ctx_.px(6.0f));
                    const float lstep = ui_ctx_.px(16.0f);
                    if (waiting_for_worker) {
                        dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), "Waiting for worker");
                        char pbuf[64];
                        std::snprintf(pbuf, sizeof(pbuf), "Target port: %s (sync pending)", pmod_port_name(pmod_cards_.acl_port));
                        dl->AddText(ImVec2(lx, ly + lstep), ui::to_imu32(t.text_secondary), pbuf);
                        dl->AddText(ImVec2(lx, ly + lstep * 2.0f), ui::to_imu32(t.text_secondary), "Live ADXL345 telemetry unavailable");
                        dl->AddText(ImVec2(lx, ly + lstep * 3.0f), ui::to_imu32(t.text_muted), "Tip: Drag LMB on 3D ACL card to tilt");
                    } else {
                        int16_t rx = 0;
                        int16_t ry = 0;
                        int16_t rz = 256;
                        float gx = 0.0f;
                        float gy = 0.0f;
                        float gz = 1.0f;
                        bool int1 = false;
                        bool int2 = false;
                        uint32_t samples = 0u;
                        if (live_acl) {
                            rx = live_pmod_acl_.raw_x;
                            ry = live_pmod_acl_.raw_y;
                            rz = live_pmod_acl_.raw_z;
                            gx = static_cast<float>(rx) / 256.0f;
                            gy = static_cast<float>(ry) / 256.0f;
                            gz = static_cast<float>(rz) / 256.0f;
                            int1 = (live_pmod_acl_.flags & ipc::kPmodAclVisualInt1) != 0u;
                            int2 = (live_pmod_acl_.flags & ipc::kPmodAclVisualInt2) != 0u;
                            samples = live_pmod_acl_.sample_count;
                        } else {
                            const bench::Vec3 g = pmod_acl_demo_.gravity_vector();
                            const auto lsb = pmod_acl_demo_.quantized_full_res_lsb();
                            gx = g.x;
                            gy = g.y;
                            gz = g.z;
                            rx = lsb[0];
                            ry = lsb[1];
                            rz = lsb[2];
                        }
                        char lbuf[64];
                        std::snprintf(lbuf, sizeof(lbuf), "X %+.2fg (%+4d)   Y %+.2fg (%+4d)",
                                      static_cast<double>(gx), static_cast<int>(rx),
                                      static_cast<double>(gy), static_cast<int>(ry));
                        dl->AddText(ImVec2(lx, ly), ui::to_imu32(t.text_primary), lbuf);
                        std::snprintf(lbuf, sizeof(lbuf), "Z %+.2fg (%+4d)",
                                      static_cast<double>(gz), static_cast<int>(rz));
                        dl->AddText(ImVec2(lx, ly + lstep), ui::to_imu32(t.accent_live), lbuf);
                        std::snprintf(lbuf, sizeof(lbuf), "INT1:%d  INT2:%d  Samples:%u%s",
                                      int1 ? 1 : 0, int2 ? 1 : 0, samples, live_acl ? "" : " (Demo)");
                        dl->AddText(ImVec2(lx, ly + lstep * 2.0f), ui::to_imu32(t.text_secondary), lbuf);
                        dl->AddText(ImVec2(lx, ly + lstep * 3.0f), ui::to_imu32(t.text_muted), "Tip: Drag LMB on 3D ACL card to tilt");
                    }
                    ImGui::PopFont();
                    ImGui::Dummy(ImVec2(cw, tb_h));
                }
            }
            ui::end_studio_card(ui_ctx_);
        }
    }

    void draw_tab_pmod() {
        const ThemeTokens& t = *ui_ctx_.theme;

        ui::section_label(ui_ctx_, "PMOD OLED  DISP1 128x32", false);
        ui::begin_studio_card(ui_ctx_, "##CardOled");
        const bool live_oled_active =
            !opts_.demo_mode && live() && has_visual_state_ &&
            ((visual_state_.flags & ipc::kVisualFlagOled0Valid) != 0u);
        const char* const kLiveOledHint =
            "DISP1 is driven live by the worker (Demo mode enables manual OLED edits)";

        const bool oled_on = oled_.vdd_on && oled_.vbat_on && oled_.display_on;
        const float inner_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        ImGui::BeginGroup();
        ImGui::BeginDisabled(live_oled_active);
        if (ui::pill_button(ui_ctx_, "##OledPwr", "Power", oled_on, std::nullopt, false, live_oled_active, "Toggle OLED VDD/VBAT power", 30.0f)) {
            oled_.vdd_on = !oled_on;
            oled_.vbat_on = !oled_on;
            oled_.display_on = !oled_on;
            oled_dirty_ = true;
            external_dirty_ = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::pill_button(ui_ctx_, "##OledInv", "Invert", oled_.inverted, std::nullopt, false, live_oled_active, "Invert OLED display polarity", 30.0f)) {
            oled_.inverted = !oled_.inverted;
            oled_dirty_ = true;
            external_dirty_ = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::pill_button(ui_ctx_, "##OledDemo", "Demo", false, std::nullopt, false, live_oled_active, "Load demo banner & spectrum pattern", 30.0f)) {
            oled_.load_demo_pattern();
            oled_.step_phosphor(0.05f);
            oled_dirty_ = true;
            external_dirty_ = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(6.0f));
        if (ui::pill_button(ui_ctx_, "##OledClr", "Clear", false, std::nullopt, false, live_oled_active, "Clear OLED GDDRAM framebuffer", 30.0f)) {
            oled_.clear();
            oled_dirty_ = true;
            external_dirty_ = true;
        }

        int contrast_i = static_cast<int>(oled_.contrast);
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::SetNextItemWidth(inner_w);
        if (ImGui::SliderInt("##OledContrast", &contrast_i, 0, 255, "Contrast %d")) {
            oled_.contrast = static_cast<uint8_t>(std::clamp(contrast_i, 0, 255));
            oled_dirty_ = true;
            external_dirty_ = true;
        }
        ImGui::PopFont();
        ImGui::EndDisabled();
        ImGui::EndGroup();
        if (live_oled_active && ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) {
            ImGui::SetTooltip("%s", kLiveOledHint);
        }

        const float scale = std::max(1.0f, inner_w / static_cast<float>(bench::OledCanvasModel::kWidth));
        const float cw = static_cast<float>(bench::OledCanvasModel::kWidth) * scale;
        const float ch = static_cast<float>(bench::OledCanvasModel::kHeight) * scale;
        const ImVec2 org = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##OledMini", ImVec2(cw, ch));
        if (live_oled_active) {
            if (ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", kLiveOledHint);
            }
        } else if (ImGui::IsItemHovered() && (ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right))) {
            const ImVec2 mp = ImGui::GetIO().MousePos;
            const int px = static_cast<int>((mp.x - org.x) / scale);
            const int py = static_cast<int>((mp.y - org.y) / scale);
            if (px >= 0 && px < 128 && py >= 0 && py < 32) {
                oled_.set_pixel(static_cast<unsigned>(px), static_cast<unsigned>(py), ImGui::IsMouseDown(ImGuiMouseButton_Left));
                oled_.step_phosphor(0.05f);
                oled_dirty_ = true;
                external_dirty_ = true;
            }
        }
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddRectFilled(org, ImVec2(org.x + cw, org.y + ch), IM_COL32(8, 12, 16, 255), ui_ctx_.px(4.0f));
        for (unsigned y = 0u; y < bench::OledCanvasModel::kHeight; ++y) {
            for (unsigned x = 0u; x < bench::OledCanvasModel::kWidth; ++x) {
                const float p = oled_.phosphor[y * bench::OledCanvasModel::kWidth + x];
                if (p <= 0.01f) continue;
                const int r = static_cast<int>(std::clamp(12.0f + p * 82.0f, 0.0f, 255.0f));
                const int g = static_cast<int>(std::clamp(24.0f + p * 220.0f, 0.0f, 255.0f));
                const int b = static_cast<int>(std::clamp(36.0f + p * 219.0f, 0.0f, 255.0f));
                dl->AddRectFilled(
                    ImVec2(org.x + static_cast<float>(x) * scale, org.y + static_cast<float>(y) * scale),
                    ImVec2(org.x + static_cast<float>(x + 1u) * scale, org.y + static_cast<float>(y + 1u) * scale),
                    IM_COL32(r, g, b, 255));
            }
        }
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(
            ui::to_imvec4(t.text_secondary),
            "%s",
            live_oled_active ? kLiveOledHint : "Paint pixels directly onto 3D DISP1");
        ImGui::PopFont();
        ui::end_studio_card(ui_ctx_);

        ui::section_label(ui_ctx_, "PMOD ACL  ADXL345");
        ui::begin_studio_card(ui_ctx_, "##CardAcl");
        const float sbox = ui_ctx_.px(116.0f);
        const float rad = ui_ctx_.px(48.0f);
        const ImVec2 sc = ImGui::GetCursorScreenPos();
        ImGui::InvisibleButton("##AclSphere3D", ImVec2(sbox, sbox));
        if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
        }
        bool pmod_tab_acl_changed = false;
        if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
            const ImVec2 d = ImGui::GetIO().MouseDelta;
            acl_.manual_xyz = false;
            acl_.roll_deg = std::clamp(acl_.roll_deg + d.x * 0.6f, -85.0f, 85.0f);
            acl_.pitch_deg = std::clamp(acl_.pitch_deg - d.y * 0.6f, -85.0f, 85.0f);
            pmod_tab_acl_changed = true;
        }
        const ImVec2 center(sc.x + sbox * 0.5f, sc.y + sbox * 0.5f);
        dl->AddCircleFilled(center, rad + ui_ctx_.px(2.0f), ui::to_imu32(t.surface1), 40);
        dl->AddCircle(center, rad, ui::to_imu32(t.border), 40, ui_ctx_.px(1.5f));
        ImGui::PushFont(fonts_.mono_bold ? fonts_.mono_bold : fonts_.mono, ui_ctx_.font_px(12));
        const auto draw_axis = [&](bench::Vec3 ax, ImU32 col, const char* lbl) {
            const auto proj = acl_.project_sphere(acl_.rotate_point(ax), rad * 0.85f);
            const ImVec2 tip(center.x + proj.x, center.y + proj.y);
            dl->AddLine(center, tip, col, ui_ctx_.px(2.0f));
            dl->AddText(ImVec2(std::round(tip.x + ui_ctx_.px(3.0f)), std::round(tip.y - ui_ctx_.px(6.0f))), col, lbl);
        };
        draw_axis({1, 0, 0}, IM_COL32(235, 85, 85, 255), "X");
        draw_axis({0, 1, 0}, ui::to_imu32(t.accent_live), "Y");
        draw_axis({0, 0, 1}, IM_COL32(85, 165, 245, 255), "Z");
        ImGui::PopFont();

        // Live numeric X / Y / Z (g) readout beside the tilt sphere
        const bench::Vec3 gvec = acl_.gravity_vector();
        const float rx = sc.x + sbox + ui_ctx_.px(12.0f);
        const float acl_w = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        const float read_w = std::max(ui_ctx_.px(80.0f), acl_w - sbox - ui_ctx_.px(12.0f));
        const ImVec2 r_box0(rx, sc.y + ui_ctx_.px(4.0f));
        const ImVec2 r_box1(rx + read_w, sc.y + sbox - ui_ctx_.px(4.0f));
        dl->AddRectFilled(r_box0, r_box1, ui::to_imu32(t.is_dark ? t.surface1 : t.surface3), ui_ctx_.px(7.0f));
        dl->AddRect(r_box0, r_box1, ui::to_imu32(t.border), ui_ctx_.px(7.0f), ImDrawFlags_None, 1.0f);

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
        char gbuf[32];
        const float row_step = ui_ctx_.px(28.0f);
        std::snprintf(gbuf, sizeof(gbuf), "X  %+.2f g", static_cast<double>(gvec.x));
        dl->AddText(ImVec2(std::round(r_box0.x + ui_ctx_.px(10.0f)), std::round(r_box0.y + ui_ctx_.px(12.0f))), IM_COL32(235, 95, 95, 255), gbuf);
        std::snprintf(gbuf, sizeof(gbuf), "Y  %+.2f g", static_cast<double>(gvec.y));
        dl->AddText(ImVec2(std::round(r_box0.x + ui_ctx_.px(10.0f)), std::round(r_box0.y + ui_ctx_.px(12.0f) + row_step)), ui::to_imu32(t.accent_live), gbuf);
        std::snprintf(gbuf, sizeof(gbuf), "Z  %+.2f g", static_cast<double>(gvec.z));
        dl->AddText(ImVec2(std::round(r_box0.x + ui_ctx_.px(10.0f)), std::round(r_box0.y + ui_ctx_.px(12.0f) + row_step * 2.0f)), IM_COL32(85, 165, 245, 255), gbuf);
        ImGui::PopFont();

        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Drag sphere to tilt ADXL345");
        ImGui::SetNextItemWidth(acl_w);
        if (ImGui::SliderFloat("##AclPitch", &acl_.pitch_deg, -85.0f, 85.0f, "Pitch %.1f deg")) {
            pmod_tab_acl_changed = true;
        }
        ImGui::SetNextItemWidth(acl_w);
        if (ImGui::SliderFloat("##AclRoll", &acl_.roll_deg, -85.0f, 85.0f, "Roll %.1f deg")) {
            pmod_tab_acl_changed = true;
        }
        ImGui::PopFont();

        if (ui::studio_toggle(ui_ctx_, "##AclFF", "Free-Fall", acl_.free_fall, "Simulate 0 g free-fall condition", false)) {
            pmod_tab_acl_changed = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(12.0f));
        if (ui::studio_toggle(ui_ctx_, "##AclVib", "Vibration", acl_.vibration_enabled, "Inject sinusoidal vibration noise", true)) {
            pmod_tab_acl_changed = true;
        }
        bool pmod_tab_shock = false;
        if (ui::pill_button(ui_ctx_, "##AclShock", "Shock", false, std::nullopt, false, false, "Inject 4 g shock impulse", 30.0f)) {
            pmod_tab_shock = true;
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::pill_button(ui_ctx_, "##AclReset", "Level", false, std::nullopt, false, false, "Reset accelerometer to flat 1 g Z", 30.0f)) {
            acl_.reset_level();
            pmod_tab_acl_changed = true;
        }
        if (pmod_tab_acl_changed) {
            pmod_cards_.acl_pitch_deg = std::clamp(acl_.pitch_deg, -85.0f, 85.0f);
            pmod_cards_.acl_roll_deg = std::clamp(acl_.roll_deg, -85.0f, 85.0f);
            pmod_cards_.acl_yaw_deg = std::clamp(acl_.yaw_deg, -180.0f, 180.0f);
            pmod_cards_.acl_free_fall = acl_.free_fall;
            pmod_cards_.acl_vibration = acl_.vibration_enabled;
            mark_pmod_cards_edited();
            send_pmod_cards_command();
        }
        if (pmod_tab_shock) {
            request_pmod_acl_shock();
        }
        ui::end_studio_card(ui_ctx_);

        ui::section_label(ui_ctx_, "3D PIN OVERLAYS");
        ui::begin_studio_card(ui_ctx_, "##CardPinOverlays");
        if (ui::studio_toggle(
                ui_ctx_,
                "##ShowPinOverlays",
                "Pin Overlays",
                show_pin_overlays_,
                "Toggle live 0/1/X/Z logic beads and fault/probe rings on JA..JD",
                false)) {
            external_dirty_ = true;
        }
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(11));
        ImGui::TextColored(
            ui::to_imvec4(t.text_secondary),
            "1:Green \xC2\xB7 0:Slate \xC2\xB7 X:Amber \xC2\xB7 Z:Ring");
        ImGui::TextColored(
            ui::to_imvec4(t.text_secondary),
            "Probe:Cyan \xC2\xB7 Fault:Crimson \xC2\xB7 Probed: %zu",
            probed_pmod_nets_.size());
        ImGui::PopFont();
        ui::end_studio_card(ui_ctx_);
    }

    void draw_tab_decoders() {
        const ThemeTokens& t = *ui_ctx_.theme;
        const auto& events = opts_.demo_mode ? demo_events_ : analyzer_events_;

        ui::section_label(ui_ctx_, "PROTOCOL DECODER", false);
        static constexpr std::array<const char*, 3> kProtoNames{"SPI", "I2C", "UART"};
        static constexpr std::array<const char*, 3> kProtoTips{
            "Decode SPI SCLK / CS_N / MOSI frames",
            "Decode I2C SCL / SDA transactions",
            "Decode UART serial bytes",
        };
        if (const int p = ui::segmented_pills(
                ui_ctx_, "##ProtoSel", kProtoNames.data(), 3, protocol_decoder_,
                32.0f, true, false, kProtoTips.data());
            p >= 0) {
            protocol_decoder_ = p;
        }
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

        std::vector<trace::DecodeAnnotation> anns;
        if (protocol_decoder_ == 0) {
            anns = trace::decode_spi(events);
        } else if (protocol_decoder_ == 1) {
            anns = trace::decode_i2c(events);
        } else {
            const uint64_t bit_ps = 1'000'000'000'000ULL / std::max<uint64_t>(1u, workspace_cfg_.uart_baud);
            anns = trace::decode_uart(events, trace::UartDecodeConfig{workspace_cfg_.uart_rx_net, bit_ps, 0u});
        }

        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Decoded frames: %zu", anns.size());
        const float tbl_h = std::max(ui_ctx_.px(240.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(8.0f));
        if (ImGui::BeginTable("##DecTable", 3, ImGuiTableFlags_RowBg | ImGuiTableFlags_ScrollY | ImGuiTableFlags_BordersOuter, ImVec2(0.0f, tbl_h))) {
            ImGui::TableSetupColumn("Time", ImGuiTableColumnFlags_WidthFixed, ui_ctx_.px(112.0f));
            ImGui::TableSetupColumn("Kind", ImGuiTableColumnFlags_WidthFixed, ui_ctx_.px(86.0f));
            ImGui::TableSetupColumn("Label", ImGuiTableColumnFlags_WidthStretch);
            ImGui::TableHeadersRow();
            const std::size_t n = std::min<std::size_t>(anns.size(), 64u);
            for (std::size_t i = 0; i < n; ++i) {
                const auto& a = anns[anns.size() - 1u - i];
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                const std::string t_str = format_time_ps(a.start_time_ps);
                ImGui::TextUnformatted(t_str.c_str());
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(trace::decode_event_kind_name(a.kind));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(a.label.c_str());
            }
            ImGui::EndTable();
        }
        ImGui::PopFont();
    }

    void draw_tab_faults_ws() {
        const ThemeTokens& t = *ui_ctx_.theme;

        ui::section_label(ui_ctx_, "FAULT INJECTION", false);
        ui::begin_studio_card(ui_ctx_, "##CardFaults", 12.0f);
        const float fw = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        const bool is_live = live();
        ui::studio_combo(
            ui_ctx_, "##FaultNet", fault_net_, kCanonicalNetItems, IM_ARRAYSIZE(kCanonicalNetItems),
            fw, "Target net for pin/protocol fault injection", !is_live, 30.0f);
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(2.0f)));
        static constexpr const char* kFaultKinds[] = {
            "none", "stuck_0", "stuck_1", "force_x", "open_z", "invert"
        };
        ui::studio_combo(
            ui_ctx_, "##FaultKind", fault_kind_, kFaultKinds, IM_ARRAYSIZE(kFaultKinds),
            fw, "Fault mode to force on target net", !is_live, 30.0f);
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));

        if (ui::pill_button(ui_ctx_, "##FaultInj", "Inject Fault", false, std::nullopt, is_live, !is_live, "Inject selected fault into live simulation", 30.0f)) {
            controls_.command(pack_fault_inject({
                static_cast<uint32_t>(fault_net_),
                static_cast<FaultKind>(fault_kind_),
                0xFFFFFFFFFFFFFFFFULL}));
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::pill_button(ui_ctx_, "##FaultClr", "Clear All", false, ui::IconId::Clear, false, !is_live, "Clear all active injected faults", 30.0f)) {
            controls_.command(pack_fault_clear(0xFFFFFFFFu));
        }

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
        if (analyzer_status_.active_fault_mask != 0u) {
            ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
            for (uint32_t i = 0u; i < ipc::analyzer_max_nets; ++i) {
                if (analyzer_status_.active_fault_mask & (1ULL << i)) {
                    const auto k = static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]);
                    const auto nm = trace::analyzer_net_name(i);
                    ImGui::BulletText("Net %u (%.*s): %s", i, static_cast<int>(nm.size()), nm.data(), fault_kind_name(k).data());
                }
            }
            ImGui::PopFont();
        } else {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), is_live ? "No active faults" : "Connect to a live worker to inject pin faults.");
            ImGui::PopFont();
        }
        ui::end_studio_card(ui_ctx_);

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
        ui::section_label(ui_ctx_, "WORKSPACE PRESETS", false);
        ui::begin_studio_card(ui_ctx_, "##CardWs", 12.0f);
        const float wsw = ui_ctx_.card.width - ui_ctx_.card.pad_x * 2.0f;
        ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(13));
        ImGui::SetNextItemWidth(wsw);
        ImGui::InputText("##WsPath", workspace_path_buf_, sizeof(workspace_path_buf_));
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(4.0f)));
        if (ui::pill_button(ui_ctx_, "##WsSave", "Save Preset", false, std::nullopt, false, false, "Save switches, triggers, camera, layout, probes & 3D Pmod cards to JSON", 30.0f)) {
            Workspace3dConfig ws3d{};
            bench::WorkspaceConfig& cfg = ws3d.base;
            cfg = workspace_cfg_;
            cfg.schema_version = 1u;
            cfg.profile = opts_.demo_mode ? "demo" : (snapshot_.mode == 0u ? "pl" : "arm");
            cfg.switches = opts_.demo_mode ? demo_switches_ : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[16].bits) : 0u);
            cfg.buttons = opts_.demo_mode ? static_cast<uint8_t>(demo_buttons_) : (has_snapshot_ ? static_cast<uint8_t>(snapshot_.signals[17].bits) : 0u);
            cfg.view_start_ps = view_start_ps_;
            cfg.view_end_ps = view_end_ps_;
            cfg.active_decoder = static_cast<uint32_t>(protocol_decoder_);
            cfg.faults.clear();
            if (live()) {
                for (uint32_t i = 0u; i < ipc::analyzer_max_nets; ++i) {
                    if ((analyzer_status_.active_fault_mask & (1ULL << i)) != 0ULL &&
                        analyzer_status_.net_fault_kind[i] != 0u) {
                        cfg.faults.push_back(bench::FaultPresetEntry{
                            i,
                            static_cast<FaultKind>(analyzer_status_.net_fault_kind[i]),
                            analyzer_status_.net_fault_mask[i]});
                    }
                }
                cfg.trigger = analyzer_status_.active_config;
                cfg.channel_mask = (analyzer_status_.active_config.channel_mask != 0ULL)
                    ? analyzer_status_.active_config.channel_mask
                    : analyzer_channel_mask_;
                cfg.analyzer_freerun = (analyzer_status_.state == AnalyzerState::freerun);
                cfg.analyzer_armed =
                    (analyzer_status_.state == AnalyzerState::armed ||
                     analyzer_status_.state == AnalyzerState::triggered);
            } else {
                cfg.trigger.kind = static_cast<TriggerKind>(std::clamp(selected_kind_, 0, 6));
                cfg.trigger.net_id = static_cast<uint32_t>(std::clamp(selected_net_, 0, static_cast<int>(IM_ARRAYSIZE(kCanonicalNetItems)) - 1));
                cfg.trigger.mask = workspace_cfg_.trigger.mask ? workspace_cfg_.trigger.mask : 1ULL;
                cfg.trigger.expected = workspace_cfg_.trigger.mask ? workspace_cfg_.trigger.expected : 1ULL;
                cfg.trigger.channel_mask = analyzer_channel_mask_;
                cfg.trigger.post_trigger_limit = workspace_cfg_.trigger.post_trigger_limit ? workspace_cfg_.trigger.post_trigger_limit : 4096u;
                cfg.trigger.pause_on_trigger = pause_on_trigger_ ? 1u : 0u;
                cfg.channel_mask = analyzer_channel_mask_;
                cfg.analyzer_freerun = demo_freerun_;
                cfg.analyzer_armed = demo_armed_;
            }

            ws3d.has_3d_state = true;
            const OrbitCamera& cam = scene_.camera();
            ws3d.camera = Camera3dState{
                cam.target.x,
                cam.target.y,
                cam.target.z,
                cam.yaw_deg,
                cam.pitch_deg,
                cam.distance_mm,
                cam.fov_deg,
                cam.ortho_mode,
                active_preset_,
            };
            ws3d.layout = Layout3dState{
                layout_.bottom_open,
                layout_.right_open,
                layout_.full_bleed,
                layout_.bottom_px,
                layout_.right_px,
                static_cast<int>(active_theme_),
                static_cast<int>(active_rig_),
                show_pin_overlays_,
                false,
            };
            ws3d.probed_pmod_nets = probed_pmod_nets_;
            ws3d.pmod_cards = pmod_cards_;

            std::string err;
            if (save_workspace3d_file(workspace_path_buf_, ws3d, err)) {
                workspace_status_ = std::string("Saved ") + workspace_path_buf_;
            } else {
                workspace_status_ = "Save error: " + err;
            }
        }
        ImGui::SameLine(0.0f, ui_ctx_.px(8.0f));
        if (ui::pill_button(ui_ctx_, "##WsLoad", "Load Preset", false, std::nullopt, false, false, "Restore workspace preset JSON (v1 or 3D)", 30.0f)) {
            Workspace3dConfig ws3d{};
            std::string err;
            if (load_workspace3d_file(workspace_path_buf_, ws3d, err)) {
                if (ws3d.has_3d_state) {
                    OrbitCamera& cam = scene_.camera();
                    cam.target = {
                        std::clamp(ws3d.camera.target_x_mm, kCamTargetMinMm, kCamTargetMaxMm),
                        std::clamp(ws3d.camera.target_y_mm, kCamTargetMinMm, kCamTargetMaxMm),
                        std::clamp(ws3d.camera.target_z_mm, kCamTargetMinMm, kCamTargetMaxMm),
                    };
                    cam.yaw_deg = std::clamp(ws3d.camera.yaw_deg, kCamYawMinDeg, kCamYawMaxDeg);
                    cam.pitch_deg = std::clamp(ws3d.camera.pitch_deg, kCamPitchMinDeg, kCamPitchMaxDeg);
                    cam.distance_mm = std::clamp(ws3d.camera.distance_mm, kCamDistanceMinMm, kCamDistanceMaxMm);
                    cam.fov_deg = std::clamp(ws3d.camera.fov_deg, kCamFovMinDeg, kCamFovMaxDeg);
                    cam.ortho_mode = ws3d.camera.ortho_mode;
                    cam.transitioning = false;
                    cam.yaw_vel_deg_s = 0.0f;
                    cam.pitch_vel_deg_s = 0.0f;
                    cam.zoom_vel = 0.0f;
                    cam.target_dirty = true;
                    active_preset_ = std::clamp(ws3d.camera.preset, kCamPresetMin, kCamPresetMax);

                    layout_.bottom_open = ws3d.layout.bottom_open;
                    layout_.right_open = ws3d.layout.right_open;
                    layout_.full_bleed = ws3d.layout.full_bleed;
                    layout_.bottom_px = std::clamp(ws3d.layout.bottom_px, 100.0f, 2000.0f);
                    layout_.right_px = std::clamp(ws3d.layout.right_px, 300.0f, 2000.0f);
                    show_pin_overlays_ = ws3d.layout.show_pin_overlays;
                    set_theme(static_cast<ThemeId>(std::clamp(ws3d.layout.theme_id, 0, 1)));
                    set_lighting_rig(static_cast<LightingRig>(std::clamp(ws3d.layout.lighting_rig, 0, 2)));

                    probed_pmod_nets_ = ws3d.probed_pmod_nets;
                    scroll_to_probed_net_.reset();

                    pmod_cards_ = ws3d.pmod_cards;
                    mark_pmod_cards_edited();
                    external_dirty_ = true;
                }

                bench::WorkspaceConfig& cfg = ws3d.base;
                selected_net_ = std::clamp(
                    static_cast<int>(cfg.trigger.net_id),
                    0,
                    static_cast<int>(IM_ARRAYSIZE(kCanonicalNetItems)) - 1);
                selected_kind_ = std::clamp(static_cast<int>(cfg.trigger.kind), 0, 6);
                pause_on_trigger_ = (cfg.trigger.pause_on_trigger != 0u);
                uint64_t loaded_ch_mask =
                    (cfg.channel_mask != 0ULL)
                        ? cfg.channel_mask
                        : ((cfg.trigger.channel_mask != 0ULL) ? cfg.trigger.channel_mask : 0xFFFFFFFFFFFFFFFFULL);
                loaded_ch_mask |= required_probed_channel_mask();
                analyzer_channel_mask_ = loaded_ch_mask;
                cfg.channel_mask = loaded_ch_mask;
                cfg.trigger.channel_mask = loaded_ch_mask;

                std::size_t refused_base_cmds = 0u;
                if (opts_.demo_mode) {
                    demo_switches_ = cfg.switches;
                    demo_buttons_ = cfg.buttons;
                    demo_freerun_ = cfg.analyzer_freerun;
                    demo_armed_ = cfg.analyzer_armed && !cfg.analyzer_freerun;
                    // Switches/buttons changed without a toggle event: record the new source
                    // and pin levels so waveforms match the board (skipped while frozen).
                    record_demo_baseline();
                    external_dirty_ = true;
                } else if (live()) {
                    pending_arm_req_id_.reset();
                    pending_arm_retrying_ = false;
                    pending_arm_deferred_ = false;
                    if (!controls_.inputs(cfg.switches, cfg.buttons)) {
                        ++refused_base_cmds;
                    }
                    if (!controls_.command(pack_fault_clear(0xFFFFFFFFu))) {
                        ++refused_base_cmds;
                    }
                    for (const auto& f : cfg.faults) {
                        if (!controls_.command(pack_fault_inject({f.net_id, f.kind, f.bit_mask}))) {
                            ++refused_base_cmds;
                        }
                    }

                    TriggerConfig trig_cfg = cfg.trigger;
                    trig_cfg.net_id = static_cast<uint32_t>(selected_net_);
                    trig_cfg.kind = static_cast<TriggerKind>(selected_kind_);
                    trig_cfg.channel_mask = loaded_ch_mask;
                    trig_cfg.pause_on_trigger = (pause_on_trigger_ && snapshot_.mode == 0u) ? 1u : 0u;
                    if (trig_cfg.post_trigger_limit == 0u) {
                        trig_cfg.post_trigger_limit = 4096u;
                    }
                    Message trig_msg{};
                    pack_analyzer_configure(trig_msg, trig_cfg);

                    bool queued_mask = false;
                    if (cfg.analyzer_freerun) {
                        const bool ok_cfg = controls_.command(trig_msg);
                        const bool ok_ctrl = controls_.command(pack_analyzer_control(AnalyzerSubop::freerun, loaded_ch_mask));
                        if (!ok_cfg) ++refused_base_cmds;
                        if (!ok_ctrl) ++refused_base_cmds;
                        queued_mask = ok_cfg && ok_ctrl;
                    } else if (cfg.analyzer_armed) {
                        trig_msg.request_id = next_req_id_++;
                        if (controls_.command(trig_msg)) {
                            pending_arm_req_id_ = trig_msg.request_id;
                            pending_arm_channel_mask_ = loaded_ch_mask;
                            pending_arm_retrying_ = false;
                            pending_arm_deferred_ = false;
                            queued_mask = true;
                        } else {
                            ++refused_base_cmds;
                        }
                    } else {
                        const bool ok_cfg = controls_.command(trig_msg);
                        const bool ok_disarm = controls_.command(pack_analyzer_control(AnalyzerSubop::disarm));
                        if (!ok_cfg) ++refused_base_cmds;
                        if (!ok_disarm) ++refused_base_cmds;
                        queued_mask = ok_cfg;
                    }
                    pending_probe_mask_sync_ = !queued_mask && !probed_pmod_nets_.empty();
                } else {
                    pending_probe_mask_sync_ = !probed_pmod_nets_.empty();
                }

                bool cards_queued_ok = true;
                if (ws3d.has_3d_state) {
                    cards_queued_ok = send_pmod_cards_command();
                }

                constexpr uint64_t kMaxSpan = 100'000'000'000'000ULL;
                const uint64_t loaded_span = (cfg.view_end_ps > cfg.view_start_ps)
                    ? std::clamp<uint64_t>(cfg.view_end_ps - cfg.view_start_ps, 1000ULL, kMaxSpan)
                    : 100'000ULL;
                view_start_ps_ = std::min(cfg.view_start_ps, std::numeric_limits<uint64_t>::max() - loaded_span);
                view_end_ps_ = view_start_ps_ + loaded_span;
                protocol_decoder_ = std::clamp(static_cast<int>(cfg.active_decoder), 0, 2);
                workspace_cfg_ = cfg;
                if (refused_base_cmds > 0u) {
                    workspace_status_ =
                        "Restore incomplete: " + std::to_string(refused_base_cmds) +
                        " command(s) refused (queue full)";
                    show_toast(workspace_status_, true);
                } else if (!opts_.demo_mode && live() && ws3d.has_3d_state && !cards_queued_ok) {
                    workspace_status_ = std::string("Loaded ") + workspace_path_buf_ + " (3D Pmod cards queued)";
                    show_toast(workspace_status_, false);
                } else {
                    workspace_status_ = std::string("Loaded ") + workspace_path_buf_;
                }
            } else {
                workspace_status_ = "Load error: " + err;
            }
        }
        if (!workspace_status_.empty()) {
            ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(13));
            ImGui::TextColored(ui::to_imvec4(t.text_secondary), "%s", workspace_status_.c_str());
            ImGui::PopFont();
        }
        ui::end_studio_card(ui_ctx_);
    }

    void draw_command_palette(float win_w, float win_h) {
        const ThemeTokens& t = *ui_ctx_.theme;
        const float mw = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(490.0f), win_w - ui_ctx_.px(40.0f)));
        const float mh = std::max(ui_ctx_.px(160.0f), std::min(ui_ctx_.px(410.0f), win_h - ui_ctx_.px(80.0f)));
        const ImVec2 mpos(std::max(0.0f, (win_w - mw) * 0.5f), std::max(ui_ctx_.px(56.0f), (win_h - mh) * 0.24f));

        // Subtle dimmed scrim + soft modal shadow behind the centered command palette
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.0f, 0.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.0f, 0.0f, 0.0f, t.is_dark ? 0.44f : 0.24f));
        ImGui::Begin(
            "##PaletteScrim", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
            ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing);
        if (ImDrawList* sdl = ImGui::GetWindowDrawList()) {
            ui::draw_soft_shadow(
                sdl,
                mpos,
                ImVec2(mpos.x + mw, mpos.y + mh),
                ui_ctx_.px(12.0f),
                t.shadow_color,
                ui_ctx_.px(22.0f),
                ui_ctx_.px(6.0f));
        }
        if (ImGui::InvisibleButton("##ScrimDismiss", ImVec2(std::max(1.0f, win_w), std::max(1.0f, win_h)))) {
            palette_open_ = false;
        }
        ImGui::End();
        ImGui::PopStyleColor();
        ImGui::PopStyleVar(2);

        if (!palette_open_) {
            return;
        }

        ImGui::SetNextWindowPos(mpos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(mw, mh), ImGuiCond_Always);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, ui_ctx_.px(12.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(ui_ctx_.px(14.0f), ui_ctx_.px(12.0f)));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ui::to_imvec4(t.surface1, 0.99f));
        ImGui::PushStyleColor(ImGuiCol_Border, ui::to_imvec4(t.border));
        ImGui::Begin(
            "##CommandPalette", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);

        if (ImGui::IsKeyPressed(ImGuiKey_Escape)) {
            palette_open_ = false;
        }

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const ImVec2 sp = ImGui::GetCursorScreenPos();
        ui::draw_vector_icon(
            dl,
            ui::IconId::Search,
            ImVec2(sp.x + ui_ctx_.px(10.0f), sp.y + ui_ctx_.px(15.0f)),
            ui_ctx_.px(15.0f),
            ui::to_imu32(t.accent_primary));
        ImGui::SetCursorScreenPos(ImVec2(sp.x + ui_ctx_.px(28.0f), sp.y));
        if (palette_focus_input_) {
            ImGui::SetKeyboardFocusHere();
            palette_focus_input_ = false;
        }
        ImGui::SetNextItemWidth(mw - ui_ctx_.px(56.0f));
        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
        const bool query_edited = ImGui::InputTextWithHint(
            "##PalQuery",
            "Search commands (camera, lighting, theme, simulation, export)\xE2\x80\xA6",
            palette_query_,
            sizeof(palette_query_));
        ImGui::PopFont();
        if (query_edited) {
            palette_sel_ = 0;
        }

        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));
        const ImVec2 div_p = ImGui::GetCursorScreenPos();
        dl->AddLine(
            ImVec2(mpos.x + ui_ctx_.px(12.0f), div_p.y),
            ImVec2(mpos.x + mw - ui_ctx_.px(12.0f), div_p.y),
            ui::to_imu32(t.border),
            1.0f);
        ImGui::Dummy(ImVec2(0.0f, ui_ctx_.px(6.0f)));

        struct CmdItem {
            const char* category;
            const char* label;
            const char* shortcut;
            int action_id;
        };
        static constexpr std::array<CmdItem, 19> kCommands{{
            {"CAMERA",      "Hero 3/4",                           "Ctrl+2", 0},
            {"CAMERA",      "Top-Down",                           "Ctrl+1", 1},
            {"CAMERA",      "OLED & I/O",                         "Ctrl+3", 2},
            {"CAMERA",      "Pmod Edge",                          "Ctrl+4", 3},
            {"CAMERA",      "Top Ports",                          "Ctrl+5", 4},
            {"CAMERA",      "Toggle Orthographic",                "O",      5},
            {"LIGHTING",    "Studio Rig",                         "",       6},
            {"LIGHTING",    "KeyShot Rig",                        "",       7},
            {"LIGHTING",    "Low-Key Rig",                        "",       8},
            {"THEME",       "Obsidian Studio (Dark)",             "",       9},
            {"THEME",       "Precision Lab (Light)",              "",       10},
            {"DRAWERS",     "Toggle Logic Analyzer",              "",       11},
            {"DRAWERS",     "Toggle Inspector",                   "",       12},
            {"DIAGNOSTICS", "Toggle Telemetry HUD",               "F3",     13},
            {"OVERLAYS",    "Toggle Pin Overlays",                "",       18},
            {"SIMULATION",  "Run / Pause",                        "F6/F8",  14},
            {"SIMULATION",  "Step",                               "F7",     15},
            {"SIMULATION",  "Reset",                              "F9",     16},
            {"EXPORT",      "Export Viewport Screenshot (.png)",  "",       17},
        }};

        struct MatchedCmd {
            const CmdItem* item;
            int score;
            std::size_t order;
        };
        std::vector<MatchedCmd> matches;
        matches.reserve(kCommands.size());
        const std::string_view q(palette_query_);
        for (std::size_t i = 0; i < kCommands.size(); ++i) {
            std::string combined = std::string(kCommands[i].category) + " " + kCommands[i].label;
            if (const auto sc = fuzzy_match_score(combined, q)) {
                matches.push_back({&kCommands[i], *sc, i});
            }
        }
        if (!q.empty()) {
            std::stable_sort(matches.begin(), matches.end(), [](const MatchedCmd& a, const MatchedCmd& b) {
                if (a.score != b.score) {
                    return a.score > b.score;
                }
                return a.order < b.order;
            });
        }

        bool palette_key_nav = false;
        if (!matches.empty()) {
            const int n_matches = static_cast<int>(matches.size());
            if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) {
                palette_sel_ = (palette_sel_ + 1) % n_matches;
                palette_key_nav = true;
            } else if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) {
                palette_sel_ = (palette_sel_ + n_matches - 1) % n_matches;
                palette_key_nav = true;
            }
            palette_sel_ = std::clamp(palette_sel_, 0, n_matches - 1);
        } else {
            palette_sel_ = 0;
        }

        auto run_cmd = [&](int id) {
            switch (id) {
            case 0: select_preset(static_cast<int>(CameraPreset::IsometricDesk)); break;
            case 1: select_preset(static_cast<int>(CameraPreset::TopDown)); break;
            case 2: select_preset(static_cast<int>(CameraPreset::OledIoCloseUp)); break;
            case 3: select_preset(static_cast<int>(CameraPreset::PmodEdge)); break;
            case 4: select_preset(static_cast<int>(CameraPreset::EthernetPorts)); break;
            case 5: scene_.camera().ortho_mode = !scene_.camera().ortho_mode; external_dirty_ = true; break;
            case 6: set_lighting_rig(LightingRig::Studio); break;
            case 7: set_lighting_rig(LightingRig::KeyShot); break;
            case 8: set_lighting_rig(LightingRig::DarkLab); break;
            case 9: set_theme(ThemeId::ObsidianStudio); break;
            case 10: set_theme(ThemeId::PrecisionLab); break;
            case 11: layout_.bottom_open = !layout_.bottom_open; external_dirty_ = true; break;
            case 12: layout_.right_open = !layout_.right_open; external_dirty_ = true; break;
            case 13: show_telemetry_ = !show_telemetry_; break;
            case 14: trigger_run_pause(); break;
            case 15: trigger_step(); break;
            case 16: trigger_reset(); break;
            case 17: export_viewport_screenshot(); break;
            case 18: show_pin_overlays_ = !show_pin_overlays_; external_dirty_ = true; break;
            default: break;
            }
            palette_open_ = false;
        };

        int trigger_action = -1;
        if (!matches.empty() && (ImGui::IsKeyPressed(ImGuiKey_Enter) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))) {
            trigger_action = matches[static_cast<std::size_t>(palette_sel_)].item->action_id;
        }

        const float list_h = std::max(ui_ctx_.px(80.0f), ImGui::GetContentRegionAvail().y - ui_ctx_.px(24.0f));
        if (ImGui::BeginChild("##PalList", ImVec2(0.0f, list_h), ImGuiChildFlags_None, ImGuiWindowFlags_NoBackground)) {
            ImDrawList* ldl = ImGui::GetWindowDrawList();
            const float row_w = std::max(ui_ctx_.px(120.0f), ImGui::GetContentRegionAvail().x);
            const float row_h = ui_ctx_.px(34.0f);
            std::string_view last_cat;

            if (matches.empty()) {
                ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(14));
                ImGui::TextColored(ui::to_imvec4(t.text_muted), "No matching studio commands.");
                ImGui::PopFont();
            }

            for (std::size_t idx = 0; idx < matches.size(); ++idx) {
                const CmdItem& cmd = *matches[idx].item;
                if (q.empty() && last_cat != cmd.category) {
                    last_cat = cmd.category;
                    ui::section_label(ui_ctx_, cmd.category, idx > 0u);
                }

                const ImVec2 rp0 = ImGui::GetCursorScreenPos();
                const ImVec2 rp1(rp0.x + row_w, rp0.y + row_h);
                ImGui::PushID(cmd.action_id);
                const bool clicked = ImGui::InvisibleButton("##PalRow", ImVec2(row_w, row_h));
                const bool row_hovered = ImGui::IsItemHovered();
                ImGui::PopID();

                const ImVec2 md = ImGui::GetIO().MouseDelta;
                const bool pointer_moved = (std::abs(md.x) > 0.5f || std::abs(md.y) > 0.5f);
                if (row_hovered) {
                    if (pointer_moved || clicked) {
                        palette_sel_ = static_cast<int>(idx);
                    }
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                }
                const bool is_selected = (static_cast<int>(idx) == palette_sel_);
                if (is_selected && palette_key_nav) {
                    ImGui::SetScrollHereY(0.5f);
                }
                if (is_selected) {
                    ldl->AddRectFilled(rp0, rp1, ui::to_imu32(t.surface3), ui_ctx_.px(6.5f));
                    ldl->AddRectFilled(
                        ImVec2(rp0.x + ui_ctx_.px(2.0f), rp0.y + ui_ctx_.px(7.0f)),
                        ImVec2(rp0.x + ui_ctx_.px(4.5f), rp1.y - ui_ctx_.px(7.0f)),
                        ui::to_imu32(t.accent_primary),
                        ui_ctx_.px(2.0f));
                }

                float tx = rp0.x + ui_ctx_.px(12.0f);
                if (!q.empty()) {
                    ImGui::PushFont(fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(12));
                    const ImVec2 csz = ImGui::CalcTextSize(cmd.category);
                    const float cw = csz.x + ui_ctx_.px(10.0f);
                    const float ch = csz.y + ui_ctx_.px(4.0f);
                    const ImVec2 cp0(tx, rp0.y + (row_h - ch) * 0.5f);
                    ldl->AddRectFilled(cp0, ImVec2(cp0.x + cw, cp0.y + ch), ui::to_imu32(t.surface2), ui_ctx_.px(4.0f));
                    ldl->AddText(
                        ImVec2(std::round(cp0.x + ui_ctx_.px(5.0f)), std::round(cp0.y + (ch - csz.y) * 0.5f)),
                        ui::to_imu32(t.text_secondary),
                        cmd.category);
                    ImGui::PopFont();
                    tx += cw + ui_ctx_.px(8.0f);
                }

                ImGui::PushFont(is_selected && fonts_.semibold ? fonts_.semibold : fonts_.sans, ui_ctx_.font_px(14));
                const ImVec2 lsz = ImGui::CalcTextSize(cmd.label);
                ldl->AddText(
                    ImVec2(std::round(tx), std::round(rp0.y + (row_h - lsz.y) * 0.5f)),
                    ui::to_imu32(is_selected ? t.text_primary : t.text_secondary),
                    cmd.label);
                ImGui::PopFont();

                if (cmd.shortcut[0] != '\0') {
                    ImGui::PushFont(fonts_.mono, ui_ctx_.font_px(12));
                    const ImVec2 ksz = ImGui::CalcTextSize(cmd.shortcut);
                    const float kw = ksz.x + ui_ctx_.px(10.0f);
                    const float kh = ksz.y + ui_ctx_.px(4.0f);
                    const ImVec2 kp0(rp1.x - kw - ui_ctx_.px(8.0f), rp0.y + (row_h - kh) * 0.5f);
                    ldl->AddRectFilled(kp0, ImVec2(kp0.x + kw, kp0.y + kh), ui::to_imu32(t.surface2), ui_ctx_.px(4.0f));
                    ldl->AddRect(kp0, ImVec2(kp0.x + kw, kp0.y + kh), ui::to_imu32(t.border), ui_ctx_.px(4.0f), ImDrawFlags_None, 1.0f);
                    ldl->AddText(
                        ImVec2(std::round(kp0.x + ui_ctx_.px(5.0f)), std::round(kp0.y + (kh - ksz.y) * 0.5f)),
                        ui::to_imu32(t.text_secondary),
                        cmd.shortcut);
                    ImGui::PopFont();
                }

                if (clicked) {
                    trigger_action = cmd.action_id;
                }
            }
        }
        ImGui::EndChild();

        ImGui::PushFont(fonts_.sans, ui_ctx_.font_px(12));
        ImGui::TextColored(ui::to_imvec4(t.text_secondary), "Up/Down navigate  \xC2\xB7  Enter execute  \xC2\xB7  Esc close");
        ImGui::PopFont();

        if (trigger_action >= 0) {
            run_cmd(trigger_action);
        }

        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
    }

    bool step_oled_phosphor_and_mark_dirty(float dt_s) noexcept {
        const auto prev = oled_.phosphor;
        oled_.step_phosphor(dt_s);
        for (std::size_t i = 0u; i < prev.size(); ++i) {
            if (std::abs(prev[i] - oled_.phosphor[i]) > 1e-4f) {
                oled_dirty_ = true;
                return true;
            }
        }
        return false;
    }

    Options opts_{};
    GlRenderer renderer_;
    BenchScene scene_{};
    WorkbenchLayoutState layout_{};
    StudioFonts fonts_{};
    ui::StudioUiContext ui_ctx_{};

    ThemeId active_theme_{ThemeId::ObsidianStudio};
    LightingRig active_rig_{LightingRig::Studio};
    bool theme_dirty_{true};
    float last_dpi_scale_{1.0f};
    Rect last_safe_viewport_{};

    std::unique_ptr<VerifiedControlClient> client_{};
    std::future<std::unique_ptr<VerifiedControlClient>> connecting_{};
    bench::Controls controls_{};
    Snapshot snapshot_{};
    bool has_snapshot_{false};
    using SteadyClock = std::chrono::steady_clock;
    static constexpr auto kVisualStaleTimeout = std::chrono::milliseconds(1500);
    static constexpr auto kVisualAttachWarmupTimeout = std::chrono::milliseconds(500);

    ipc::BoardVisualState visual_state_{};
    bool has_visual_state_{false};
    bool visual_expired_{false};
    uint64_t last_visual_epoch_{0u};
    bool has_visual_v11_baseline_{false};
    uint64_t last_v11_time_ps_{0u};
    uint64_t last_v11_cycles_{0u};
    uint64_t last_v11_leds_{0u};
    std::optional<SteadyClock::time_point> v11_advance_without_visual_since_{};
    std::optional<SteadyClock::time_point> visual_attach_wait_since_{};
    uint32_t last_oled_frame_seq_{0u};
    bool oled_live_uploaded_{false};
    bool oled_dirty_{true};
    uint64_t retry_connect_ns_{0u};
    uint64_t retry_send_ns_{0u};
    uint64_t next_req_id_{1u};
    double throughput_{0.0};
    std::string status_message_{"Disconnected"};
    bool status_is_error_{false};

    uint32_t keyboard_mask_{0u};
    uint32_t mouse_mask_{0u};
    std::array<bool, 5> accepted_key_buttons_{};
    std::optional<uint64_t> pending_arm_req_id_{};
    uint64_t pending_arm_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pending_arm_retrying_{false};
    bool pending_arm_deferred_{false};
    bool pending_probe_mask_sync_{false};
    AnalyzerStatusFence analyzer_status_fence_{};

    // Standalone demo state
    bool demo_running_{false};
    bool demo_armed_{false};
    bool demo_freerun_{false};
    uint8_t demo_switches_{0u};
    uint16_t demo_buttons_{0u};
    uint8_t demo_press_count_{0u};
    bool demo_eth_link_{false};
    bool demo_eth_act_{false};
    bool demo_done_led_{false};
    uint64_t demo_time_ps_{0u};
    std::vector<EventSlot> demo_events_{};
    std::optional<std::array<uint8_t, 4>> demo_spi_last_levels_{};
    std::optional<std::array<uint8_t, 4>> demo_spi_last_raw_{};
    // Raw SPI source nets behind JB1..JB4 (CS_N, MOSI, MISO, SCLK); 0 = no raw net.
    static constexpr std::array<uint32_t, 4> kDemoSpiRawNets{22u, 23u, 0u, 21u};

    // Analyzer & Decoders & Faults & Workspace
    AnalyzerStatus analyzer_status_{};
    std::vector<EventSlot> analyzer_events_{};
    std::optional<uint64_t> frozen_trigger_ps_{};
    std::optional<std::pair<uint64_t, uint64_t>> pending_view_range_{};
    int selected_net_{16};
    int selected_kind_{1};
    uint64_t analyzer_channel_mask_{0xFFFFFFFFFFFFFFFFULL};
    bool pause_on_trigger_{false};
    bool analyzer_paused_{false};
    bool fit_waveform_requested_{false};
    uint64_t view_start_ps_{0u};
    uint64_t view_end_ps_{64'000'000ULL};
    uint64_t base_span_ps_{64'000'000ULL};
    std::array<bool, 7> ui_btn_held_{};
    int protocol_decoder_{0};
    int fault_net_{0};
    int fault_kind_{1};
    char workspace_path_buf_[256]{"workspace.json"};
    std::string workspace_status_{};
    bench::WorkspaceConfig workspace_cfg_{};

    // Peripherals & UI State
    bench::OledCanvasModel oled_{};
    bench::AclTiltModel acl_{};
    PmodCards3dState pmod_cards_{};
    bench::OledCanvasModel pmod_oled_demo_{};
    bench::AclTiltModel pmod_acl_demo_{};
    ipc::PmodAclVisualState live_pmod_acl_{};
    uint8_t live_pmod_acl_port_{ipc::kPmodPortDetached};
    uint8_t live_pmod_oled_port_{ipc::kPmodPortDetached};
    bool has_live_pmod_acl_{false};
    ipc::OledVisualFrame live_pmod_oled_{};
    bool has_live_pmod_oled_{false};
    uint32_t last_pmod_oled_frame_seq_{0u};
    bool pmod_oled_tex_dirty_{true};
    bool cli_requested_pmod_cards_{false};
    bool pending_pmod_cards_sync_{false};
    PmodCardCommandTracker pmod_card_tracker_{};
    bool pending_pmod_acl_shock_{false};
    int pending_pmod_acl_shock_port_{-1};
    uint16_t pending_pmod_acl_shock_mg_{4000u};
    uint16_t pending_pmod_acl_shock_dur_ms_{40u};
    bool dragging_acl_card_{false};
    uint64_t last_acl_drag_send_ns_{0u};
    bool pmod_cards_section_open_{true};
    int active_preset_{1};
    int tier_choice_{0};
    int active_right_tab_{0};
    bool show_telemetry_{false};
    bool palette_open_{false};
    bool palette_focus_input_{false};
    char palette_query_[128]{};
    int palette_sel_{0};
    std::string toast_msg_{};
    bool toast_is_error_{false};
    float toast_remaining_s_{0.0f};
    bool external_dirty_{true};
    bool last_scene_wants_redraw_{true};

    // Debounced FBO sizing
    uint32_t fbo_w_{0u};
    uint32_t fbo_h_{0u};
    uint32_t pending_fbo_w_{0u};
    uint32_t pending_fbo_h_{0u};
    uint64_t pending_fbo_since_ns_{0u};
    uint64_t last_fbo_apply_ns_{0u};

    // Viewport mouse interaction & M3B Pmod probe/overlay state
    std::optional<PickHit> pressed_hit_{};
    std::optional<unsigned> held_3d_button_{};
    bool left_dragging_{false};
    bool pressed_interactive_part_{false};
    ImVec2 rmb_press_pos_{0.0f, 0.0f};
    std::optional<PickHit> rmb_press_hit_{};
    bool rmb_tracking_{false};
    bool rmb_dragged_{false};
    std::optional<uint32_t> context_menu_pin_net_{};
    bool show_pin_overlays_{true};
    std::array<uint8_t, 32> demo_pmod_faults_{};
    std::vector<uint32_t> probed_pmod_nets_{};
    std::optional<uint32_t> hovered_analyzer_net_{};
    std::optional<uint32_t> scroll_to_probed_net_{};
};

struct CliUsageError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

// Parses an entire decimal operand: rejects empty input, trailing junk, and overflow.
int parse_cli_int(std::string_view operand, const char* usage_message) {
    const std::string text(operand);
    try {
        std::size_t pos = 0u;
        const int value = std::stoi(text, &pos);
        if (pos != text.size()) {
            throw CliUsageError(usage_message);
        }
        return value;
    } catch (const std::invalid_argument&) {
        throw CliUsageError(usage_message);
    } catch (const std::out_of_range&) {
        throw CliUsageError(usage_message);
    }
}

float parse_cli_float(std::string_view operand, const char* usage_message) {
    if (operand.empty() || std::isspace(static_cast<unsigned char>(operand.front())) ||
        std::isspace(static_cast<unsigned char>(operand.back()))) {
        throw CliUsageError(usage_message);
    }
    const std::string text(operand);
    char* end = nullptr;
    errno = 0;
    const float val = std::strtof(text.c_str(), &end);
    if (errno == ERANGE || end != text.c_str() + text.size() || !std::isfinite(val)) {
        throw CliUsageError(usage_message);
    }
    return val;
}

int parse_pmod_port_cli(std::string_view operand, const char* usage_message) {
    if (operand.size() != 2u) {
        throw CliUsageError(usage_message);
    }
    const char c0 = static_cast<char>(std::toupper(static_cast<unsigned char>(operand[0])));
    const char c1 = static_cast<char>(std::toupper(static_cast<unsigned char>(operand[1])));
    if (c0 != 'J' || c1 < 'A' || c1 > 'D') {
        throw CliUsageError(usage_message);
    }
    return static_cast<int>(c1 - 'A');
}

Bench3dApp::Options parse_cli(int argc, char** argv) {
    Bench3dApp::Options opts{};
    opts.socket_path = default_socket_path();
    std::set<uint32_t> distinct_probe_nets;
    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "--socket" || arg == "--connect") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                throw CliUsageError("Invalid --socket (expected Unix socket path)");
            }
            opts.socket_path = argv[++i];
            opts.socket_explicit = true;
        } else if (arg == "--demo") {
            opts.demo_mode = true;
        } else if (arg == "--software") {
            opts.force_software = true;
        } else if (arg == "--light") {
            opts.initial_theme = ThemeId::PrecisionLab;
        } else if (arg == "--dark") {
            opts.initial_theme = ThemeId::ObsidianStudio;
        } else if (arg == "--size") {
            constexpr const char* kSizeUsage = "Invalid --size (expected <W>x<H>, e.g. 1440x900)";
            if (i + 1 >= argc) {
                throw CliUsageError(kSizeUsage);
            }
            const std::string_view sv = argv[++i];
            const std::size_t xpos = sv.find_first_of("xX");
            if (xpos == std::string_view::npos || xpos == 0u || xpos + 1u >= sv.size() ||
                sv.find_first_of("xX", xpos + 1u) != std::string_view::npos) {
                throw CliUsageError(kSizeUsage);
            }
            const int w = parse_cli_int(sv.substr(0u, xpos), kSizeUsage);
            const int h = parse_cli_int(sv.substr(xpos + 1u), kSizeUsage);
            if (w < 64 || w > 8192 || h < 64 || h > 8192) {
                throw CliUsageError(kSizeUsage);
            }
            opts.window_width = w;
            opts.window_height = h;
        } else if (arg == "--pmod-oled") {
            constexpr const char* kOledUsage = "Invalid --pmod-oled (expected JA|JB|JC|JD)";
            if (i + 1 >= argc) {
                throw CliUsageError(kOledUsage);
            }
            opts.initial_pmod_oled_port = parse_pmod_port_cli(argv[++i], kOledUsage);
        } else if (arg == "--pmod-acl") {
            constexpr const char* kAclUsage = "Invalid --pmod-acl (expected JA|JB|JC|JD)";
            if (i + 1 >= argc) {
                throw CliUsageError(kAclUsage);
            }
            opts.initial_pmod_acl_port = parse_pmod_port_cli(argv[++i], kAclUsage);
        } else if (arg == "--acl-tilt") {
            constexpr const char* kTiltUsage = "Invalid --acl-tilt (expected <pitch>,<roll> in [-85, 85] deg)";
            if (i + 1 >= argc) {
                throw CliUsageError(kTiltUsage);
            }
            const std::string_view sv = argv[++i];
            const std::size_t comma = sv.find(',');
            if (comma == std::string_view::npos || comma == 0u || comma + 1u >= sv.size() ||
                sv.find(',', comma + 1u) != std::string_view::npos) {
                throw CliUsageError(kTiltUsage);
            }
            const float pitch = parse_cli_float(sv.substr(0u, comma), kTiltUsage);
            const float roll = parse_cli_float(sv.substr(comma + 1u), kTiltUsage);
            if (pitch < -85.0f || pitch > 85.0f || roll < -85.0f || roll > 85.0f) {
                throw CliUsageError(kTiltUsage);
            }
            opts.initial_acl_pitch_deg = pitch;
            opts.initial_acl_roll_deg = roll;
        } else if (arg == "--screenshot") {
            constexpr const char* kShotUsage =
                "Invalid --screenshot (expected non-empty output PNG path; prefix '-' filenames with ./)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kShotUsage);
            }
            opts.screenshot_out = argv[++i];
        } else if (arg == "--preset") {
            if (i + 1 >= argc) {
                throw CliUsageError("Invalid --preset (expected 0..4 or hero|top|io|pmod|ports|ortho)");
            }
            const std::string_view pv = argv[++i];
            if (pv == "hero") {
                opts.initial_preset = CameraPreset::IsometricDesk;
            } else if (pv == "top") {
                opts.initial_preset = CameraPreset::TopDown;
            } else if (pv == "io") {
                opts.initial_preset = CameraPreset::OledIoCloseUp;
            } else if (pv == "pmod") {
                opts.initial_preset = CameraPreset::PmodEdge;
            } else if (pv == "ports") {
                opts.initial_preset = CameraPreset::EthernetPorts;
            } else if (pv == "ortho") {
                opts.initial_preset = CameraPreset::TopDown;
                opts.initial_ortho = true;
            } else {
                constexpr const char* kPresetUsage =
                    "Invalid --preset (expected 0..4 or hero|top|io|pmod|ports|ortho)";
                const int p = parse_cli_int(pv, kPresetUsage);
                if (p < 0 || p > 4) {
                    throw CliUsageError(kPresetUsage);
                }
                opts.initial_preset = static_cast<CameraPreset>(p);
            }
        } else if (arg == "--probe-net") {
            if (i + 1 >= argc) {
                throw CliUsageError("Invalid --probe-net (expected 27..58)");
            }
            const int nid = parse_cli_int(argv[++i], "Invalid --probe-net (expected 27..58)");
            if (nid < static_cast<int>(ipc::kPmodBaseNetId) ||
                nid >= static_cast<int>(ipc::kPmodBaseNetId + ipc::kPmodPinCount)) {
                throw CliUsageError("Invalid --probe-net (expected 27..58)");
            }
            const uint32_t unid = static_cast<uint32_t>(nid);
            if (distinct_probe_nets.insert(unid).second) {
                if (distinct_probe_nets.size() > 16u) {
                    throw CliUsageError("Too many distinct --probe-net values (maximum 16 Pmod probes supported)");
                }
                opts.initial_probe_nets.push_back(unid);
            }
        } else if (arg == "--theme" && i + 1 < argc) {
            const std::string_view th = argv[++i];
            if (th == "obsidian" || th == "dark") {
                opts.initial_theme = ThemeId::ObsidianStudio;
            } else if (th == "light" || th == "precision") {
                opts.initial_theme = ThemeId::PrecisionLab;
            } else {
                throw CliUsageError("Invalid --theme (expected obsidian|light)");
            }
        } else if (arg == "--rig" && i + 1 < argc) {
            const std::string_view rg = argv[++i];
            if (rg == "studio") {
                opts.initial_rig = LightingRig::Studio;
            } else if (rg == "keyshot") {
                opts.initial_rig = LightingRig::KeyShot;
            } else if (rg == "darklab" || rg == "dark" || rg == "low-key" || rg == "lowkey") {
                opts.initial_rig = LightingRig::DarkLab;
            } else {
                throw CliUsageError("Invalid --rig (expected studio|keyshot|low-key|darklab)");
            }
        } else if (arg == "--hover-part" && i + 1 < argc) {
            const int pid = parse_cli_int(argv[++i], "Invalid --hover-part (expected valid non-zero part id)");
            if (pid <= 0 || find_part_by_id(static_cast<uint32_t>(pid)) == nullptr) {
                throw CliUsageError("Invalid --hover-part (expected valid non-zero part id)");
            }
            opts.hover_part_id = static_cast<uint32_t>(pid);
        } else if (arg == "--deterministic") {
            opts.deterministic = true;
        } else if (arg == "--builtin-font") {
            opts.builtin_font = true;
        } else if (arg == "--smoke-out" && i + 1 < argc) {
            opts.smoke_out = argv[++i];
        } else if (arg == "--window-out" && i + 1 < argc) {
            opts.window_out = argv[++i];
        } else {
            throw CliUsageError(
                "usage: vzlab-bench-3d [--socket|--connect PATH] [--demo] [--software] [--size WxH] "
                "[--preset 0..4|hero|top|io|pmod|ports|ortho] [--probe-net 27..58] "
                "[--pmod-oled JA|JB|JC|JD] [--pmod-acl JA|JB|JC|JD] [--acl-tilt P,R] "
                "[--theme obsidian|light] [--light|--dark] [--rig studio|keyshot|darklab] [--hover-part ID] "
                "[--deterministic] [--builtin-font] [--smoke-out PATH] [--window-out PATH] [--screenshot PATH.png]");
        }
    }
    if (opts.initial_pmod_oled_port >= 0 &&
        opts.initial_pmod_acl_port >= 0 &&
        opts.initial_pmod_oled_port == opts.initial_pmod_acl_port) {
        throw CliUsageError("Invalid --pmod-acl (port collision: OLED and ACL cannot attach to the same Pmod header)");
    }
    if (!opts.smoke_out.empty()) {
        opts.demo_mode = true;
        opts.builtin_font = true;
        opts.deterministic = true;
    }
    if (!opts.window_out.empty() || !opts.screenshot_out.empty()) {
        if (!opts.socket_explicit) {
            opts.demo_mode = true;
        }
        opts.deterministic = true;
    }
    return opts;
}

} // namespace

int main(int argc, char** argv) {
    try {
        const Bench3dApp::Options opts = parse_cli(argc, argv);
        const bool is_smoke = !opts.smoke_out.empty();
        const bool is_window_out = !opts.window_out.empty();
        const bool is_screenshot = !opts.screenshot_out.empty();
        const bool is_capture = is_smoke || is_window_out || is_screenshot;

        struct CleanupGuard {
            SDL_Window* window{nullptr};
            SDL_GLContext gl_ctx{nullptr};
            bool imgui_ctx{false};
            bool imgui_sdl3{false};
            bool imgui_gl3{false};
            bool sdl_init{false};

            ~CleanupGuard() {
                if (imgui_gl3) {
                    ImGui_ImplOpenGL3_Shutdown();
                }
                if (imgui_sdl3) {
                    ImGui_ImplSDL3_Shutdown();
                }
                if (imgui_ctx) {
                    ImGui::DestroyContext();
                }
                if (gl_ctx != nullptr) {
                    SDL_GL_DestroyContext(gl_ctx);
                }
                if (window != nullptr) {
                    SDL_DestroyWindow(window);
                }
                if (sdl_init) {
                    SDL_Quit();
                }
            }
        } cleanup{};

        if (!SDL_Init(SDL_INIT_VIDEO)) {
            throw std::runtime_error(SDL_GetError());
        }
        cleanup.sdl_init = true;

        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
        SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);

        const SDL_WindowFlags win_flags = is_capture
            ? (SDL_WINDOW_OPENGL | SDL_WINDOW_HIDDEN)
            : (SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE);

        SDL_Window* window = SDL_CreateWindow(
            "Virtual ZedBoard Lab — 3D Studio Workbench",
            opts.window_width, opts.window_height, win_flags);
        if (window == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        cleanup.window = window;
        if (!is_capture) {
            SDL_SetWindowMinimumSize(window, 960, 620);
        }

        SDL_GLContext gl_ctx = SDL_GL_CreateContext(window);
        if (gl_ctx == nullptr) {
            throw std::runtime_error(SDL_GetError());
        }
        cleanup.gl_ctx = gl_ctx;
        if (!SDL_GL_MakeCurrent(window, gl_ctx)) {
            throw std::runtime_error(SDL_GetError());
        }
        SDL_GL_SetSwapInterval(is_capture ? 0 : 1);

        float dpi_scale = opts.deterministic ? 1.0f : SDL_GetWindowDisplayScale(window);
        if (dpi_scale <= 0.0f) {
            dpi_scale = 1.0f;
        }
        dpi_scale = std::clamp(dpi_scale, 0.75f, 3.0f);

        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        cleanup.imgui_ctx = true;
        ImGuiIO& imgui_io = ImGui::GetIO();
        imgui_io.IniFilename = nullptr;
        imgui_io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        const StudioFonts fonts = load_studio_fonts(dpi_scale, opts.builtin_font);
        ui::apply_studio_theme(theme_tokens(opts.initial_theme), dpi_scale);

        if (!ImGui_ImplSDL3_InitForOpenGL(window, gl_ctx)) {
            throw std::runtime_error("ImGui SDL3 initialization failed");
        }
        cleanup.imgui_sdl3 = true;
        if (!ImGui_ImplOpenGL3_Init("#version 330 core")) {
            throw std::runtime_error("ImGui OpenGL3 initialization failed");
        }
        cleanup.imgui_gl3 = true;

        Bench3dApp app(opts);
        app.set_fonts(fonts);
        app.init_gl();
        struct AppGlGuard {
            Bench3dApp& app;
            ~AppGlGuard() { app.shutdown_gl(); }
        } app_gl_guard{app};

        bool running = true;
        bool needs_redraw = true;
        bool smoke_written = !is_smoke;
        bool window_written = !is_window_out;
        bool screenshot_written = !is_screenshot;
        const bool wait_for_live_window = (is_window_out || is_screenshot) && opts.socket_explicit && !opts.demo_mode;
        constexpr uint64_t kLiveCaptureTimeoutNs = 10'000'000'000ULL;
        const uint64_t capture_start_ns = SDL_GetTicksNS();
        uint64_t frame_idx = 0u;
        uint64_t live_ready_frames = 0u;
        uint64_t warmup_frames = is_capture ? 4u : 3u;
        uint64_t prev_ticks_ns = capture_start_ns;

        while (running) {
            SDL_Event ev{};
            if (!is_capture && !needs_redraw && warmup_frames == 0u && !app.wants_redraw()) {
                const int timeout_ms = app.needs_active_poll() ? 16 : 100;
                if (SDL_WaitEventTimeout(&ev, timeout_ms)) {
                    ImGui_ImplSDL3_ProcessEvent(&ev);
                    app.handle_sdl_event(ev);
                    if (ev.type == SDL_EVENT_QUIT) {
                        running = false;
                    } else if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                               ev.window.windowID == SDL_GetWindowID(window)) {
                        running = false;
                    }
                    needs_redraw = true;
                }
            }

            while (SDL_PollEvent(&ev)) {
                ImGui_ImplSDL3_ProcessEvent(&ev);
                app.handle_sdl_event(ev);
                if (ev.type == SDL_EVENT_QUIT) {
                    running = false;
                } else if (ev.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED &&
                           ev.window.windowID == SDL_GetWindowID(window)) {
                    running = false;
                }
                needs_redraw = true;
            }
            if (!running) {
                break;
            }

            const uint64_t frame_start_ns = SDL_GetTicksNS();
            const float dt_s = opts.deterministic
                ? (1.0f / 60.0f)
                : std::clamp(static_cast<float>(frame_start_ns - prev_ticks_ns) * 1e-9f, 1e-4f, 0.1f);
            prev_ticks_ns = frame_start_ns;

            if (app.tick(dt_s)) {
                needs_redraw = true;
            }

            if (!is_capture && !needs_redraw && warmup_frames == 0u && !app.wants_redraw()) {
                continue;
            }

            const bool live_ready_this_frame = !wait_for_live_window || app.is_live_ready();
            if (wait_for_live_window) {
                if (live_ready_this_frame) {
                    ++live_ready_frames;
                } else {
                    live_ready_frames = 0u;
                }
            }

            ImGui_ImplOpenGL3_NewFrame();
            ImGui_ImplSDL3_NewFrame();
            ImGui::NewFrame();

            const bool sync_bake = is_capture && (frame_idx == 2u);
            app.render_frame(window, dt_s, sync_bake);

            ImGui::Render();
            int win_w = 0;
            int win_h = 0;
            SDL_GetWindowSizeInPixels(window, &win_w, &win_h);
            const uint32_t uw = static_cast<uint32_t>(std::max(1, win_w));
            const uint32_t uh = static_cast<uint32_t>(std::max(1, win_h));
            GlRenderer::clear_default_framebuffer(uw, uh, theme_tokens(app.active_theme()).cyclorama_edge);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

            if ((!window_written || !screenshot_written) && frame_idx >= 3u) {
                const bool ready_to_capture = !wait_for_live_window || (live_ready_this_frame && live_ready_frames >= 12u);
                if (ready_to_capture) {
                    if (!window_written) {
                        if (!app.write_window_artifacts(opts.window_out, uw, uh)) {
                            throw std::runtime_error("Failed to write --window-out verification artifacts");
                        }
                        window_written = true;
                    }
                    if (!screenshot_written) {
                        std::string png_err;
                        if (!app.write_screenshot_png(opts.screenshot_out, uw, uh, png_err)) {
                            throw std::runtime_error("Failed to write --screenshot PNG: " + png_err);
                        }
                        screenshot_written = true;
                    }
                } else if ((SDL_GetTicksNS() - capture_start_ns) >= kLiveCaptureTimeoutNs) {
                    throw std::runtime_error(
                        "Timed out waiting for settled worker snapshot before capture: " +
                        app.describe_live_not_ready_reason());
                }
            }

            if (!is_capture) {
                if (!SDL_GL_SwapWindow(window)) {
                    throw std::runtime_error(SDL_GetError());
                }
            }

            ++frame_idx;
            if (warmup_frames > 0u) {
                --warmup_frames;
            }
            if (!smoke_written && frame_idx >= 3u) {
                if (!app.write_smoke_artifacts(opts.smoke_out)) {
                    throw std::runtime_error("Failed to write --smoke-out verification artifacts");
                }
                smoke_written = true;
            }
            if (is_capture) {
                if (smoke_written && window_written && screenshot_written) {
                    running = false;
                } else if ((!window_written || !screenshot_written) && wait_for_live_window && frame_idx >= 3u && !live_ready_this_frame) {
                    SDL_DelayNS(5'000'000ULL);
                }
            }

            needs_redraw = app.wants_redraw();
            if (!is_capture && needs_redraw) {
                const uint64_t elapsed_ns = SDL_GetTicksNS() - frame_start_ns;
                if (elapsed_ns < 16'000'000ULL) {
                    SDL_DelayNS(16'000'000ULL - elapsed_ns);
                }
            }
        }

        return 0;
    } catch (const CliUsageError& e) {
        std::cerr << "vzlab-bench-3d: " << e.what() << '\n';
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "vzlab-bench-3d: " << e.what() << '\n';
        return 1;
    }
}

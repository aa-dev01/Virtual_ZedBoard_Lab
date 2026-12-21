#include "cli.hpp"

#include "bench/3d/board_model.hpp"
#include "ipc/protocol.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <set>
#include <string_view>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace vzlab::bench3d_app {

namespace {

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

std::pair<int, int> parse_pmod_ssd_cli(std::string_view operand, const char* usage_message) {
    const std::size_t plus = operand.find('+');
    if (plus == std::string_view::npos) {
        return {parse_pmod_port_cli(operand, usage_message), -1};
    }
    const int p0 = parse_pmod_port_cli(operand.substr(0u, plus), usage_message);
    const int p1 = parse_pmod_port_cli(operand.substr(plus + 1u), usage_message);
    if (!((p0 == 0 && p1 == 1) || (p0 == 2 && p1 == 3))) {
        throw CliUsageError(usage_message);
    }
    return {p0, p1};
}

} // namespace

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

Bench3dOptions parse_cli(int argc, char** argv) {
    using namespace vzlab::bench::d3d;
    Bench3dOptions opts{};
    opts.socket_path = default_socket_path();
    std::set<uint32_t> distinct_probe_nets;
    bool has_launch_report = false;
    bool has_display_probe = false;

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
            opts.theme_explicit = true;
        } else if (arg == "--dark") {
            opts.initial_theme = ThemeId::ObsidianStudio;
            opts.theme_explicit = true;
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
            opts.size_explicit = true;
        } else if (arg == "--text-size") {
            constexpr const char* kTextUsage = "Invalid --text-size (expected 75..200 percent)";
            if (i + 1 >= argc) {
                throw CliUsageError(kTextUsage);
            }
            const int pct = parse_cli_int(argv[++i], kTextUsage);
            if (pct < 75 || pct > 200) {
                throw CliUsageError(kTextUsage);
            }
            opts.text_zoom = static_cast<float>(pct) / 100.0f;
        } else if (arg == "--project" || arg == "--open" || arg == "--project-arg") {
            if (i + 1 >= argc || argv[i + 1][0] == '\0') {
                throw CliUsageError("Invalid " + std::string(arg) + " (expected a non-empty value)");
            }
            const std::string value = argv[++i];
            if (arg == "--project") {
                opts.project_path = value;
            } else if (arg == "--open") {
                opts.open_project = value;
            } else {
                opts.project_args.push_back(value);
            }
        } else if (arg == "--show") {
            constexpr const char* kShowUsage =
                "Invalid --show (expected board|pmod|protocols|faults|palette|help|project)";
            constexpr std::array<std::string_view, 7> kPanels{
                "board", "pmod", "protocols", "faults", "palette", "help", "project"};
            if (i + 1 >= argc || std::find(kPanels.begin(), kPanels.end(), std::string_view(argv[i + 1])) == kPanels.end()) {
                throw CliUsageError(kShowUsage);
            }
            opts.open_panel = argv[++i];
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
        } else if (arg == "--pmod-ssd") {
            constexpr const char* kSsdUsage = "Invalid --pmod-ssd (expected JA|JB|JC|JD|JA+JB|JC+JD)";
            if (i + 1 >= argc) {
                throw CliUsageError(kSsdUsage);
            }
            const auto [p0, p1] = parse_pmod_ssd_cli(argv[++i], kSsdUsage);
            opts.initial_pmod_ssd_port = p0;
            opts.initial_pmod_ssd_dual_port = p1;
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
            opts.initial_acl_tilt_explicit = true;
        } else if (arg == "--screenshot") {
            constexpr const char* kShotUsage =
                "Invalid --screenshot (expected non-empty output PNG path; prefix '-' filenames with ./)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kShotUsage);
            }
            opts.screenshot_out = argv[++i];
        } else if (arg == "--launch-report") {
            constexpr const char* kReportUsage =
                "Invalid --launch-report (expected non-empty report path; prefix '-' filenames with ./)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kReportUsage);
            }
            opts.launch_report = argv[++i];
            has_launch_report = true;
        } else if (arg == "--rtl-bindings") {
            constexpr const char* kBindingsUsage =
                "Invalid --rtl-bindings (expected non-empty bindings.tsv path; prefix '-' filenames with ./)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kBindingsUsage);
            }
            opts.rtl_bindings_path = argv[++i];
        } else if (arg == "--display-probe") {
            constexpr const char* kProbeUsage =
                "Invalid --display-probe (expected non-empty report path; prefix '-' filenames with ./)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kProbeUsage);
            }
            opts.launch_report = argv[++i];
            opts.display_probe = true;
            has_display_probe = true;
        } else if (arg == "--profile-label") {
            constexpr const char* kLabelUsage =
                "Invalid --profile-label (expected non-empty label <= 128 characters)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kLabelUsage);
            }
            const std::string_view label = argv[++i];
            if (label.size() > 128u) {
                throw CliUsageError(kLabelUsage);
            }
            opts.profile_label = std::string(label);
        } else if (arg == "--workspace") {
            // One flag, two operand kinds: a workspace mode (bench|scope|video) or a workspace
            // JSON path to preload. Paths must look like paths (contain '/' or '.'), so a typo
            // such as "--workspace vidoe" is rejected instead of silently treated as a file.
            constexpr const char* kWsUsage =
                "Invalid --workspace (expected bench|scope|video, or a workspace JSON path such as "
                "./lab.json; prefix '-' filenames with ./)";
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || argv[i + 1][0] == '-') {
                throw CliUsageError(kWsUsage);
            }
            const std::string_view wv = argv[++i];
            if (const auto mode = bench::d3d::parse_workspace_mode(wv)) {
                opts.initial_workspace = *mode;
                opts.workspace_explicit = true;
            } else if (wv.find('/') != std::string_view::npos || wv.find('.') != std::string_view::npos) {
                opts.workspace_preload = std::filesystem::path(std::string(wv));
            } else {
                throw CliUsageError(kWsUsage);
            }
        } else if (arg == "--preset") {
            if (i + 1 >= argc) {
                throw CliUsageError("Invalid --preset (expected 0..4 or hero|top|io|pmod|ports|ortho)");
            }
            const std::string_view pv = argv[++i];
            if (pv == "hero") {
                opts.initial_preset = CameraPreset::IsometricDesk;
                opts.initial_ortho = false;
            } else if (pv == "top") {
                opts.initial_preset = CameraPreset::TopDown;
                opts.initial_ortho = false;
            } else if (pv == "io") {
                opts.initial_preset = CameraPreset::OledIoCloseUp;
                opts.initial_ortho = false;
            } else if (pv == "pmod") {
                opts.initial_preset = CameraPreset::PmodEdge;
                opts.initial_ortho = false;
            } else if (pv == "ports") {
                opts.initial_preset = CameraPreset::EthernetPorts;
                opts.initial_ortho = false;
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
                opts.initial_ortho = false;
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
                opts.theme_explicit = true;
            } else if (th == "light" || th == "precision") {
                opts.initial_theme = ThemeId::PrecisionLab;
                opts.theme_explicit = true;
            } else {
                throw CliUsageError("Invalid --theme (expected obsidian|light)");
            }
        } else if (arg == "--rig" && i + 1 < argc) {
            const std::string_view rg = argv[++i];
            if (rg == "studio") {
                opts.initial_rig = LightingRig::Studio;
                opts.rig_explicit = true;
            } else if (rg == "keyshot") {
                opts.initial_rig = LightingRig::KeyShot;
                opts.rig_explicit = true;
            } else if (rg == "darklab" || rg == "dark" || rg == "low-key" || rg == "lowkey") {
                opts.initial_rig = LightingRig::DarkLab;
                opts.rig_explicit = true;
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
        } else if (arg == "--vga-monitor") {
            opts.vga_monitor = true;
        } else if (arg == "--pacing") {
            constexpr const char* kPacingUsage = "Invalid --pacing (expected realtime|max)";
            if (i + 1 >= argc) {
                throw CliUsageError(kPacingUsage);
            }
            const std::string_view pv = argv[++i];
            if (pv == "realtime") {
                opts.pacing = ipc::SimPacingMode::RealTime1x;
            } else if (pv == "max") {
                opts.pacing = ipc::SimPacingMode::MaxSpeed;
            } else {
                throw CliUsageError(kPacingUsage);
            }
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
                "[--pmod-oled JA|JB|JC|JD] [--pmod-acl JA|JB|JC|JD] [--pmod-ssd JA|JB|JC|JD|JA+JB|JC+JD] [--acl-tilt P,R] "
                "[--theme obsidian|light] [--light|--dark] [--rig studio|keyshot|darklab] [--hover-part ID] "
                "[--vga-monitor] [--pacing realtime|max] [--deterministic] [--builtin-font] [--smoke-out PATH] [--window-out PATH] [--screenshot PATH.png] "
                "[--launch-report PATH | --display-probe PATH] [--profile-label STR] [--rtl-bindings PATH.tsv] "
                "[--workspace bench|scope|video] [--workspace PATH.json] [--text-size 75..200] "
                "[--show board|pmod|protocols|faults|palette|help|project] [--open PROJECT] "
                "[--project PATH] [--project-arg ARG]");
        }
    }

    if (has_launch_report && has_display_probe) {
        throw CliUsageError("Invalid --display-probe (--display-probe and --launch-report are mutually exclusive)");
    }
    const bool has_capture = !opts.smoke_out.empty() || !opts.window_out.empty() || !opts.screenshot_out.empty();
    if (has_display_probe && has_capture) {
        throw CliUsageError("Invalid --display-probe (--display-probe cannot be combined with capture flags)");
    }
    if (has_launch_report && has_capture) {
        throw CliUsageError("Invalid --launch-report (--launch-report cannot be combined with capture flags)");
    }
    if (opts.initial_pmod_oled_port >= 0 &&
        opts.initial_pmod_acl_port >= 0 &&
        opts.initial_pmod_oled_port == opts.initial_pmod_acl_port) {
        throw CliUsageError("Invalid --pmod-acl (port collision: OLED and ACL cannot attach to the same Pmod header)");
    }
    if (opts.initial_pmod_ssd_port >= 0) {
        if (opts.initial_pmod_ssd_port == opts.initial_pmod_oled_port ||
            (opts.initial_pmod_ssd_dual_port >= 0 &&
             opts.initial_pmod_ssd_dual_port == opts.initial_pmod_oled_port)) {
            throw CliUsageError("Invalid --pmod-ssd (port collision: SSD and OLED cannot attach to the same Pmod header)");
        }
        if (opts.initial_pmod_ssd_port == opts.initial_pmod_acl_port ||
            (opts.initial_pmod_ssd_dual_port >= 0 &&
             opts.initial_pmod_ssd_dual_port == opts.initial_pmod_acl_port)) {
            throw CliUsageError("Invalid --pmod-ssd (port collision: SSD and ACL cannot attach to the same Pmod header)");
        }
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

} // namespace vzlab::bench3d_app

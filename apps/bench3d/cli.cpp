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

int parse_int(std::string_view op, const char* msg) {
    const std::string text(op);
    try {
        std::size_t pos = 0u;
        const int v = std::stoi(text, &pos);
        if (pos != text.size()) throw CliUsageError(msg);
        return v;
    } catch (const std::exception&) {
        throw CliUsageError(msg);
    }
}

float parse_float(std::string_view op, const char* msg) {
    if (op.empty() || std::isspace(static_cast<unsigned char>(op.front())) ||
        std::isspace(static_cast<unsigned char>(op.back()))) {
        throw CliUsageError(msg);
    }
    const std::string text(op);
    char* end = nullptr;
    errno = 0;
    const float v = std::strtof(text.c_str(), &end);
    if (errno == ERANGE || end != text.c_str() + text.size() || !std::isfinite(v)) throw CliUsageError(msg);
    return v;
}

int parse_pmod_port(std::string_view op, const char* msg) {
    if (op.size() != 2u) throw CliUsageError(msg);
    const char c0 = static_cast<char>(std::toupper(static_cast<unsigned char>(op[0])));
    const char c1 = static_cast<char>(std::toupper(static_cast<unsigned char>(op[1])));
    if (c0 != 'J' || c1 < 'A' || c1 > 'D') throw CliUsageError(msg);
    return static_cast<int>(c1 - 'A');
}

std::pair<int, int> parse_pmod_ssd(std::string_view op, const char* msg) {
    const std::size_t plus = op.find('+');
    if (plus == std::string_view::npos) return {parse_pmod_port(op, msg), -1};
    const int p0 = parse_pmod_port(op.substr(0u, plus), msg);
    const int p1 = parse_pmod_port(op.substr(plus + 1u), msg);
    if (!((p0 == 0 && p1 == 1) || (p0 == 2 && p1 == 3))) throw CliUsageError(msg);
    return {p0, p1};
}

constexpr const char* kUsageText =
    "usage: vzlab-bench-3d [--socket|--connect PATH] [--demo] [--software] [--size WxH] "
    "[--preset 0..4|hero|top|io|pmod|ports|ortho] [--probe-net 27..58] "
    "[--pmod-oled JA|JB|JC|JD] [--pmod-acl JA|JB|JC|JD] [--pmod-ssd JA|JB|JC|JD|JA+JB|JC+JD] [--acl-tilt P,R] "
    "[--theme obsidian|light] [--light|--dark] [--rig studio|keyshot|darklab] [--hover-part ID] "
    "[--vga-monitor] [--pacing realtime|max] [--deterministic] [--builtin-font] [--smoke-out PATH] [--window-out PATH] [--screenshot PATH.png] "
    "[--launch-report PATH | --display-probe PATH] [--profile-label STR] [--rtl-bindings PATH.tsv] "
    "[--workspace bench|scope|video] [--workspace PATH.json] [--text-size 75..200] "
    "[--show board|pmod|protocols|faults|palette|help|project] [--open PROJECT] "
    "[--project PATH] [--project-arg ARG]";

} // namespace

bool verify_trusted_socket_path(const std::filesystem::path& sock_path, std::string& reason) {
    if (sock_path.empty()) { reason = "empty socket path"; return false; }
    const uid_t self_uid = ::geteuid();
    struct stat lst{};
    if (::lstat(sock_path.c_str(), &lst) != 0) { reason = "socket does not exist or cannot be lstat'd"; return false; }
    if (!S_ISSOCK(lst.st_mode)) { reason = "path is not a Unix domain socket"; return false; }
    if (lst.st_uid != self_uid) { reason = "socket is not owned by current user"; return false; }
    std::filesystem::path parent = sock_path.parent_path();
    if (parent.empty()) parent = ".";
    struct stat pst{};
    if (::stat(parent.c_str(), &pst) != 0) { reason = "socket parent directory cannot be stat'd"; return false; }
    if (!S_ISDIR(pst.st_mode)) { reason = "socket parent is not a directory"; return false; }
    const bool owner_priv = (pst.st_uid == self_uid) && ((pst.st_mode & 0022u) == 0u);
    const bool sticky_root = (pst.st_uid == 0u) && ((pst.st_mode & S_ISVTX) != 0u);
    if (!owner_priv && !sticky_root) { reason = "socket parent directory has unsafe ownership or permissions"; return false; }
    return true;
}

std::filesystem::path default_socket_path() {
    const uid_t uid = ::geteuid();
    const std::string sock_name = "vzlab-" + std::to_string(uid) + ".sock";
    if (const char* xdg = std::getenv("XDG_RUNTIME_DIR"); xdg != nullptr && xdg[0] != '\0') {
        const std::filesystem::path dir(xdg);
        struct stat st{};
        if (dir.is_absolute() && ::lstat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) &&
            st.st_uid == uid && (st.st_mode & 0077u) == 0u) {
            const auto sock = dir / sock_name;
            std::string reason;
            if (verify_trusted_socket_path(sock, reason)) return sock;
        }
    }
    return std::filesystem::path("/tmp") / sock_name;
}

Bench3dOptions parse_cli(int argc, char** argv) {
    using namespace vzlab::bench::d3d;
    Bench3dOptions opts{};
    opts.socket_path = default_socket_path();
    std::set<uint32_t> probe_nets;
    bool has_launch_report = false, has_display_probe = false;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        auto need = [&](const char* msg, bool reject_dash = false) -> std::string_view {
            if (i + 1 >= argc || argv[i + 1][0] == '\0' || (reject_dash && argv[i + 1][0] == '-')) {
                throw CliUsageError(msg);
            }
            return argv[++i];
        };
        auto need_any = [&](const char* msg) -> std::string_view {
            if (i + 1 >= argc) throw CliUsageError(msg);
            return argv[++i];
        };

        if (arg == "--socket" || arg == "--connect") {
            opts.socket_path = need("Invalid --socket (expected Unix socket path)");
            opts.socket_explicit = true;
        } else if (arg == "--demo") { opts.demo_mode = true;
        } else if (arg == "--software") { opts.force_software = true;
        } else if (arg == "--deterministic") { opts.deterministic = true;
        } else if (arg == "--vga-monitor") { opts.vga_monitor = true;
        } else if (arg == "--builtin-font") { opts.builtin_font = true;
        } else if (arg == "--light" || arg == "--dark") {
            opts.initial_theme = (arg == "--light") ? ThemeId::PrecisionLab : ThemeId::ObsidianStudio;
            opts.theme_explicit = true;
        } else if (arg == "--size") {
            constexpr const char* kMsg = "Invalid --size (expected <W>x<H>, e.g. 1440x900)";
            const auto sv = need_any(kMsg);
            const auto xp = sv.find_first_of("xX");
            if (xp == std::string_view::npos || xp == 0u || xp + 1u >= sv.size() ||
                sv.find_first_of("xX", xp + 1u) != std::string_view::npos) throw CliUsageError(kMsg);
            const int w = parse_int(sv.substr(0u, xp), kMsg), h = parse_int(sv.substr(xp + 1u), kMsg);
            if (w < 64 || w > 8192 || h < 64 || h > 8192) throw CliUsageError(kMsg);
            opts.window_width = w; opts.window_height = h; opts.size_explicit = true;
        } else if (arg == "--text-size") {
            constexpr const char* kMsg = "Invalid --text-size (expected 75..200 percent)";
            const int pct = parse_int(need_any(kMsg), kMsg);
            if (pct < 75 || pct > 200) throw CliUsageError(kMsg);
            opts.text_zoom = static_cast<float>(pct) / 100.0f;
        } else if (arg == "--project" || arg == "--open" || arg == "--project-arg") {
            const std::string val(need(("Invalid " + std::string(arg) + " (expected a non-empty value)").c_str()));
            if (arg == "--project") opts.project_path = val;
            else if (arg == "--open") opts.open_project = val;
            else opts.project_args.push_back(val);
        } else if (arg == "--show") {
            constexpr std::array<std::string_view, 7> kPanels{"board", "pmod", "protocols", "faults", "palette", "help", "project"};
            constexpr const char* kMsg = "Invalid --show (expected board|pmod|protocols|faults|palette|help|project)";
            const auto sv = need_any(kMsg);
            if (std::find(kPanels.begin(), kPanels.end(), sv) == kPanels.end()) throw CliUsageError(kMsg);
            opts.open_panel = std::string(sv);
        } else if (arg == "--pmod-oled") {
            opts.initial_pmod_oled_port = parse_pmod_port(need_any("Invalid --pmod-oled (expected JA|JB|JC|JD)"), "Invalid --pmod-oled (expected JA|JB|JC|JD)");
        } else if (arg == "--pmod-acl") {
            opts.initial_pmod_acl_port = parse_pmod_port(need_any("Invalid --pmod-acl (expected JA|JB|JC|JD)"), "Invalid --pmod-acl (expected JA|JB|JC|JD)");
        } else if (arg == "--pmod-ssd") {
            constexpr const char* kMsg = "Invalid --pmod-ssd (expected JA|JB|JC|JD|JA+JB|JC+JD)";
            std::tie(opts.initial_pmod_ssd_port, opts.initial_pmod_ssd_dual_port) = parse_pmod_ssd(need_any(kMsg), kMsg);
        } else if (arg == "--acl-tilt") {
            constexpr const char* kMsg = "Invalid --acl-tilt (expected <pitch>,<roll> in [-85, 85] deg)";
            const auto sv = need_any(kMsg);
            const auto c = sv.find(',');
            if (c == std::string_view::npos || c == 0u || c + 1u >= sv.size() || sv.find(',', c + 1u) != std::string_view::npos) throw CliUsageError(kMsg);
            const float p = parse_float(sv.substr(0u, c), kMsg), r = parse_float(sv.substr(c + 1u), kMsg);
            if (p < -85.0f || p > 85.0f || r < -85.0f || r > 85.0f) throw CliUsageError(kMsg);
            opts.initial_acl_pitch_deg = p; opts.initial_acl_roll_deg = r; opts.initial_acl_tilt_explicit = true;
        } else if (arg == "--screenshot") {
            opts.screenshot_out = need("Invalid --screenshot (expected non-empty output PNG path; prefix '-' filenames with ./)", true);
        } else if (arg == "--launch-report") {
            opts.launch_report = need("Invalid --launch-report (expected non-empty report path; prefix '-' filenames with ./)", true);
            has_launch_report = true;
        } else if (arg == "--rtl-bindings") {
            opts.rtl_bindings_path = need("Invalid --rtl-bindings (expected non-empty bindings.tsv path; prefix '-' filenames with ./)", true);
        } else if (arg == "--display-probe") {
            opts.launch_report = need("Invalid --display-probe (expected non-empty report path; prefix '-' filenames with ./)", true);
            opts.display_probe = true;
            has_display_probe = true;
        } else if (arg == "--profile-label") {
            constexpr const char* kMsg = "Invalid --profile-label (expected non-empty label <= 128 characters)";
            const auto lbl = need(kMsg, true);
            if (lbl.size() > 128u) throw CliUsageError(kMsg);
            opts.profile_label = std::string(lbl);
        } else if (arg == "--workspace") {
            constexpr const char* kMsg = "Invalid --workspace (expected bench|scope|video, or a workspace JSON path such as ./lab.json; prefix '-' filenames with ./)";
            const auto wv = need(kMsg, true);
            if (const auto mode = parse_workspace_mode(wv)) {
                opts.initial_workspace = *mode; opts.workspace_explicit = true;
            } else if (wv.find('/') != std::string_view::npos || wv.find('.') != std::string_view::npos) {
                opts.workspace_preload = std::filesystem::path(std::string(wv));
            } else {
                throw CliUsageError(kMsg);
            }
        } else if (arg == "--preset") {
            constexpr const char* kMsg = "Invalid --preset (expected 0..4 or hero|top|io|pmod|ports|ortho)";
            const auto pv = need_any(kMsg);
            struct PresetEntry { std::string_view name; CameraPreset preset; bool ortho; };
            static constexpr std::array<PresetEntry, 6> kPresets{{
                {"hero", CameraPreset::IsometricDesk, false}, {"top", CameraPreset::TopDown, false},
                {"io", CameraPreset::OledIoCloseUp, false}, {"pmod", CameraPreset::PmodEdge, false},
                {"ports", CameraPreset::EthernetPorts, false}, {"ortho", CameraPreset::TopDown, true},
            }};
            if (const auto it = std::find_if(kPresets.begin(), kPresets.end(), [&](const auto& e) { return e.name == pv; }); it != kPresets.end()) {
                opts.initial_preset = it->preset; opts.initial_ortho = it->ortho;
            } else {
                const int p = parse_int(pv, kMsg);
                if (p < 0 || p > 4) throw CliUsageError(kMsg);
                opts.initial_preset = static_cast<CameraPreset>(p); opts.initial_ortho = false;
            }
        } else if (arg == "--probe-net") {
            constexpr const char* kMsg = "Invalid --probe-net (expected 27..58)";
            const int nid = parse_int(need_any(kMsg), kMsg);
            if (nid < static_cast<int>(ipc::kPmodBaseNetId) || nid >= static_cast<int>(ipc::kPmodBaseNetId + ipc::kPmodPinCount)) throw CliUsageError(kMsg);
            const auto unid = static_cast<uint32_t>(nid);
            if (probe_nets.insert(unid).second) {
                if (probe_nets.size() > 16u) throw CliUsageError("Too many distinct --probe-net values (maximum 16 Pmod probes supported)");
                opts.initial_probe_nets.push_back(unid);
            }
        } else if (arg == "--theme" && i + 1 < argc) {
            const std::string_view th = argv[++i];
            if (th == "obsidian" || th == "dark") opts.initial_theme = ThemeId::ObsidianStudio;
            else if (th == "light" || th == "precision") opts.initial_theme = ThemeId::PrecisionLab;
            else throw CliUsageError("Invalid --theme (expected obsidian|light)");
            opts.theme_explicit = true;
        } else if (arg == "--rig" && i + 1 < argc) {
            const std::string_view rg = argv[++i];
            if (rg == "studio") opts.initial_rig = LightingRig::Studio;
            else if (rg == "keyshot") opts.initial_rig = LightingRig::KeyShot;
            else if (rg == "darklab" || rg == "dark" || rg == "low-key" || rg == "lowkey") opts.initial_rig = LightingRig::DarkLab;
            else throw CliUsageError("Invalid --rig (expected studio|keyshot|low-key|darklab)");
            opts.rig_explicit = true;
        } else if (arg == "--hover-part" && i + 1 < argc) {
            constexpr const char* kMsg = "Invalid --hover-part (expected valid non-zero part id)";
            const int pid = parse_int(argv[++i], kMsg);
            if (pid <= 0 || find_part_by_id(static_cast<uint32_t>(pid)) == nullptr) throw CliUsageError(kMsg);
            opts.hover_part_id = static_cast<uint32_t>(pid);
        } else if (arg == "--pacing") {
            constexpr const char* kMsg = "Invalid --pacing (expected realtime|max)";
            const auto pv = need_any(kMsg);
            if (pv == "realtime") opts.pacing = ipc::SimPacingMode::RealTime1x;
            else if (pv == "max") opts.pacing = ipc::SimPacingMode::MaxSpeed;
            else throw CliUsageError(kMsg);
        } else if (arg == "--smoke-out" && i + 1 < argc) { opts.smoke_out = argv[++i];
        } else if (arg == "--window-out" && i + 1 < argc) { opts.window_out = argv[++i];
        } else {
            throw CliUsageError(kUsageText);
        }
    }

    if (has_launch_report && has_display_probe) throw CliUsageError("Invalid --display-probe (--display-probe and --launch-report are mutually exclusive)");
    const bool has_capture = !opts.smoke_out.empty() || !opts.window_out.empty() || !opts.screenshot_out.empty();
    if (has_display_probe && has_capture) throw CliUsageError("Invalid --display-probe (--display-probe cannot be combined with capture flags)");
    if (has_launch_report && has_capture) throw CliUsageError("Invalid --launch-report (--launch-report cannot be combined with capture flags)");
    if (opts.initial_pmod_oled_port >= 0 && opts.initial_pmod_oled_port == opts.initial_pmod_acl_port) {
        throw CliUsageError("Invalid --pmod-acl (port collision: OLED and ACL cannot attach to the same Pmod header)");
    }
    auto ssd_hits = [&](int p) {
        return opts.initial_pmod_ssd_port >= 0 && (opts.initial_pmod_ssd_port == p || opts.initial_pmod_ssd_dual_port == p);
    };
    if (opts.initial_pmod_oled_port >= 0 && ssd_hits(opts.initial_pmod_oled_port)) {
        throw CliUsageError("Invalid --pmod-ssd (port collision: SSD and OLED cannot attach to the same Pmod header)");
    }
    if (opts.initial_pmod_acl_port >= 0 && ssd_hits(opts.initial_pmod_acl_port)) {
        throw CliUsageError("Invalid --pmod-ssd (port collision: SSD and ACL cannot attach to the same Pmod header)");
    }
    if (!opts.smoke_out.empty()) { opts.demo_mode = opts.builtin_font = opts.deterministic = true; }
    if (!opts.window_out.empty() || !opts.screenshot_out.empty()) {
        if (!opts.socket_explicit) opts.demo_mode = true;
        opts.deterministic = true;
    }
    return opts;
}

} // namespace vzlab::bench3d_app

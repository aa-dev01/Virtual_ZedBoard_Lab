#include "project_launcher.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <spawn.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

extern char** environ;

namespace vzlab::bench3d_app {

namespace fs = std::filesystem;

namespace {

// The launcher prints a few hundred bytes; this only guards against a runaway child.
constexpr std::size_t kMaxOutputBytes = 512u * 1024u;
constexpr std::size_t kMaxFolderEntries = 20'000u;

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string extension_of(const fs::path& p) {
    return lower(p.extension().string());
}

bool is_hdl_extension(std::string_view ext) {
    constexpr std::array<std::string_view, 5> kExts{".v", ".sv", ".vhd", ".vhdl", ".svh"};
    return std::find(kExts.begin(), kExts.end(), ext) != kExts.end();
}

struct FolderScan {
    std::vector<fs::path> vivado{};
    std::vector<fs::path> xdc{};
    std::size_t hdl{0u};
};

// Bounded: a dropped home folder must not freeze the window.
FolderScan scan_folder(const fs::path& dir) {
    FolderScan out{};
    std::error_code ec;
    fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
    std::size_t seen = 0u;
    for (; !ec && it != fs::recursive_directory_iterator{} && seen < kMaxFolderEntries; it.increment(ec), ++seen) {
        const fs::path& p = it->path();
        std::error_code entry_ec;
        if (it->is_directory(entry_ec)) {
            const std::string name = p.filename().string();
            if (name.starts_with('.') || it.depth() >= 8) {
                it.disable_recursion_pending();
            }
            continue;
        }
        const std::string ext = extension_of(p);
        if (ext == ".xpr") {
            out.vivado.push_back(p);
        } else if (ext == ".xdc") {
            out.xdc.push_back(p);
        } else if (is_hdl_extension(ext)) {
            ++out.hdl;
        }
    }
    return out;
}

fs::path only_xdc_in(const fs::path& dir) {
    fs::path found;
    std::error_code ec;
    for (fs::directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec);
         !ec && it != fs::directory_iterator{}; it.increment(ec)) {
        if (extension_of(it->path()) == ".xdc") {
            if (!found.empty()) {
                return {}; // more than one: the user has to choose
            }
            found = it->path();
        }
    }
    return found;
}

int hex_digit(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int step_for_stage(std::string_view stage) noexcept {
    if (stage.starts_with("ghdl") || stage == "verilator-ast") {
        return 1;
    }
    if (stage == "verilator-cc" || stage.starts_with("cxx")) {
        return 2;
    }
    return 0;
}

std::string trimmed(std::string_view s) {
    constexpr std::string_view kBlank = " \t\r\n";
    const std::size_t a = s.find_first_not_of(kBlank);
    if (a == std::string_view::npos) {
        return {};
    }
    return std::string(s.substr(a, s.find_last_not_of(kBlank) - a + 1u));
}

} // namespace

std::string project_display_name(const fs::path& path) {
    fs::path p = path.lexically_normal();
    if (!p.has_filename()) {
        p = p.parent_path();
    }
    std::string name = p.filename().string();
    for (const std::string_view suffix : {".zip", ".xpr", ".vhdl", ".vhd", ".sv", ".v"}) {
        if (name.size() > suffix.size() && lower(name).ends_with(suffix)) {
            name.resize(name.size() - suffix.size());
        }
    }
    return name.empty() ? path.string() : name;
}

fs::path normalize_typed_path(std::string_view typed) {
    std::string s = trimmed(typed);
    if (s.size() >= 2u && (s.front() == '"' || s.front() == '\'') && s.back() == s.front()) {
        s = s.substr(1u, s.size() - 2u);
    }
    if (s.starts_with("file://")) {
        std::string decoded;
        for (std::size_t i = 7u; i < s.size(); ++i) {
            if (s[i] == '%' && i + 2u < s.size() && hex_digit(s[i + 1u]) >= 0 && hex_digit(s[i + 2u]) >= 0) {
                decoded.push_back(static_cast<char>(hex_digit(s[i + 1u]) * 16 + hex_digit(s[i + 2u])));
                i += 2u;
            } else {
                decoded.push_back(s[i]);
            }
        }
        s = std::move(decoded);
    }
    if (s == "~" || s.starts_with("~/")) {
        if (const char* home = std::getenv("HOME"); home != nullptr && home[0] == '/') {
            s = std::string(home) + s.substr(1u);
        }
    }
    return fs::path(s);
}

std::optional<ProjectSource> classify_project(const fs::path& path, std::string& why) {
    why.clear();
    std::error_code ec;
    const fs::path abs = path.empty() ? path : fs::absolute(path, ec).lexically_normal();
    const fs::file_status st = fs::status(abs, ec);
    if (path.empty() || !fs::exists(st)) {
        why = "There is no file or folder at this location.";
        return std::nullopt;
    }
    ProjectSource src{};
    src.path = abs;
    if (!fs::is_directory(st)) {
        const std::string ext = extension_of(abs);
        if (ext == ".xpr" || ext == ".zip") {
            src.vivado = true;
        } else if (is_hdl_extension(ext) && ext != ".svh") {
            src.xdc = only_xdc_in(abs.parent_path());
        } else if (ext == ".xdc") {
            return classify_project(abs.parent_path(), why); // constraints belong to the folder
        } else {
            why = "This file type is not a hardware project. Use a Vivado .xpr or .xpr.zip, "
                  "a Verilog or VHDL file, or the folder that holds them.";
            return std::nullopt;
        }
        src.name = project_display_name(abs);
        return src;
    }
    const FolderScan scan = scan_folder(abs);
    if (scan.vivado.size() == 1u) {
        src.vivado = true;
        src.path = scan.vivado.front();
    } else if (scan.vivado.size() > 1u) {
        why = "This folder holds " + std::to_string(scan.vivado.size()) +
              " Vivado projects. Open the .xpr file of the one you want.";
        return std::nullopt;
    } else if (scan.hdl == 0u) {
        why = "No Vivado project, Verilog or VHDL file was found in this folder.";
        return std::nullopt;
    } else if (scan.xdc.size() == 1u) {
        src.xdc = scan.xdc.front();
    }
    src.name = project_display_name(src.path);
    return src;
}

const char* project_step_label(int step) noexcept {
    constexpr std::array<const char*, kProjectSteps> kLabels{
        "Read the project", "Convert the hardware design", "Compile the simulation", "Start the board"};
    return kLabels[static_cast<std::size_t>(std::clamp(step, 0, kProjectSteps - 1))];
}

LauncherOutput parse_launcher_output(std::string_view text) {
    LauncherOutput out{};
    constexpr std::string_view kProgress = "VZLAB_PROGRESS ";
    constexpr std::string_view kFailed = "Launch failed: ";
    bool in_failure = false;
    while (!text.empty()) {
        const std::size_t eol = text.find('\n');
        const std::string_view line = text.substr(0u, eol);
        text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1u);
        if (line.starts_with("Session ended: ")) {
            in_failure = false;
        } else if (line.starts_with(kProgress)) {
            out.step = std::max(out.step, step_for_stage(line.substr(kProgress.size())));
        } else if (line.starts_with(kFailed) || line.starts_with("Lab: ")) {
            out.failed = true;
            in_failure = true;
            out.failure = std::string(line.substr(line.find(": ") + 2u));
        } else if (in_failure) {
            out.failure += '\n';
            out.failure += line;
        } else if (line.starts_with("Custom RTL (")) {
            out.step = kProjectSteps - 1;
        } else if (line.starts_with("Owned session connected.")) {
            out.connected = true;
        }
    }
    return out;
}

ProjectProblem explain_project_failure(std::string_view failure) {
    ProjectProblem p{};
    p.details = trimmed(failure);
    std::string_view body = p.details;
    std::string stage;
    if (body.starts_with("[stage: ")) {
        const std::size_t end = body.find(']');
        if (end != std::string_view::npos) {
            stage = std::string(body.substr(8u, end - 8u));
            p.details = trimmed(body.substr(end + 1u));
        }
    }
    if (p.details.empty()) {
        p.details = "The launcher stopped without a message.";
    }
    const auto mentions = [&](std::string_view needle) {
        return p.details.find(needle) != std::string::npos;
    };
    if (mentions("IP or Block Design")) {
        p.headline = "This project uses Xilinx IP";
        p.hint = "Encrypted IP cores and block designs cannot be simulated here. Replace them with plain "
                 "Verilog or VHDL, or open only your own source folder.";
    } else if (stage == "tool") {
        p.headline = "A build tool is missing";
        p.hint = mentions("compiler not found")
                     ? "Install a C++ compiler, then try again. Ubuntu and Debian: sudo apt install g++. "
                       "Fedora: sudo dnf install gcc-c++."
                     : "The design was not touched. Run scripts/bootstrap.py once, then try again.";
    } else if (stage == "xdc-parse") {
        p.headline = "The pin constraints do not match the design";
        p.hint = "Check the line named below in your .xdc file: every port it names must exist in the top "
                 "module, on a ZedBoard pin.";
    } else if (stage.starts_with("ghdl")) {
        p.headline = "The VHDL code has an error";
        p.hint = "The message names the file and line. Fix it there, save, and build again.";
    } else if (stage == "verilator-ast" || stage == "verilator-cc") {
        p.headline = "The design does not compile";
        p.hint = "The first message names the file and line. Fix it there, save, and build again.";
    } else if (stage.starts_with("cxx")) {
        p.headline = "The simulation could not be compiled";
        p.hint = "Your design was read correctly, so this is likely a bug in this app. Please report the "
                 "details below.";
    } else if (stage == "input" || stage == "vivado") {
        p.headline = "The project could not be read";
        p.hint = "Check that the project opens in Vivado and that all of its source files are present.";
    } else if (mentions("GUI ") || mentions("Supervisor") || mentions("first-frame")) {
        p.headline = "The design was built, but the board did not start";
        p.hint = "Try again. If it keeps happening, the details below say which part stopped.";
    } else {
        p.headline = "The project could not be opened";
        p.hint = "The details below are what the launcher reported.";
    }
    return p;
}

fs::path find_lab_script(const fs::path& exe_dir) {
    fs::path dir = exe_dir;
    for (int up = 0; up < 6 && !dir.empty(); ++up) {
        const fs::path candidate = dir / "scripts" / "lab.py";
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec)) {
            return candidate;
        }
        if (dir == dir.parent_path()) {
            break;
        }
        dir = dir.parent_path();
    }
    return {};
}

std::vector<std::string> machine_launch_args(const std::vector<std::string>& args) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < args.size(); ++i) {
        if (args[i] == "--top" || args[i] == "--xdc" || args[i] == "--vhdl-std") {
            ++i; // skip the operand too
            continue;
        }
        out.push_back(args[i]);
    }
    return out;
}

ProjectLauncher::~ProjectLauncher() {
    // A session that connected now belongs to its own window; an unfinished build does not.
    if (phase_ == Phase::Working) {
        cancel();
    }
    close_output();
}

void ProjectLauncher::close_output() noexcept {
    if (out_fd_ >= 0) {
        ::close(out_fd_);
        out_fd_ = -1;
    }
}

void ProjectLauncher::fail(ProjectProblem problem) {
    problem_ = std::move(problem);
    phase_ = Phase::Failed;
    close_output();
}

void ProjectLauncher::reap_cancelled() noexcept {
    std::erase_if(cancelled_, [](pid_t pid) { return ::waitpid(pid, nullptr, WNOHANG) != 0; });
}

void ProjectLauncher::dismiss() {
    cancel();
    phase_ = Phase::Idle;
}

void ProjectLauncher::cancel() {
    if (pid_ > 0) {
        // The launcher turns SIGTERM into an orderly stop of everything it started. The UI never
        // waits for that; reap_cancelled() collects it later.
        (void)::kill(pid_, SIGTERM);
        cancelled_.push_back(pid_);
        pid_ = -1;
    }
    close_output();
    if (phase_ == Phase::Working) {
        phase_ = Phase::Idle;
    }
}

bool ProjectLauncher::start(
    const ProjectSource& source,
    const fs::path& lab_script,
    const fs::path& build_dir,
    const std::vector<std::string>& extra,
    uint64_t now_ns) {
    cancel();
    source_ = source;
    problem_ = {};
    output_.clear();
    step_ = 0;
    started_ns_ = now_ns;

    if (lab_script.empty()) {
        fail({"The project builder was not found",
              "Start the app from its own checkout (build/<profile>/vzlab-bench-3d).",
              "scripts/lab.py is missing next to this build."});
        return false;
    }

    std::vector<std::string> argv{
        "python3", lab_script.string(), "--build", build_dir.string(),
        source.vivado ? "--xpr" : "--rtl", source.path.string()};
    if (!source.xdc.empty() && std::find(extra.begin(), extra.end(), "--xdc") == extra.end()) {
        argv.insert(argv.end(), {"--xdc", source.xdc.string()});
    }
    argv.insert(argv.end(), extra.begin(), extra.end());
    std::vector<char*> cargv;
    for (std::string& a : argv) {
        cargv.push_back(a.data());
    }
    cargv.push_back(nullptr);

    std::string progress = "VZLAB_PROGRESS=1";
    std::vector<char*> cenv;
    for (char** e = environ; *e != nullptr; ++e) {
        if (std::strncmp(*e, "VZLAB_PROGRESS=", 15u) != 0) {
            cenv.push_back(*e);
        }
    }
    cenv.push_back(progress.data());
    cenv.push_back(nullptr);

    // Output goes to an anonymous file, not a pipe: the new session keeps writing to it after this
    // window has closed, and a broken pipe there would end that session.
    out_fd_ = ::memfd_create("vzlab-open-project", MFD_CLOEXEC);
    if (out_fd_ < 0) {
        fail({"The project could not be opened", "Try again.", std::string("memfd_create: ") + std::strerror(errno)});
        return false;
    }

    posix_spawn_file_actions_t actions;
    posix_spawnattr_t attr;
    posix_spawn_file_actions_init(&actions);
    posix_spawnattr_init(&attr);
    posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&actions, out_fd_, STDOUT_FILENO);
    posix_spawn_file_actions_adddup2(&actions, out_fd_, STDERR_FILENO);
    posix_spawn_file_actions_addclosefrom_np(&actions, 3);
    // Its own session: closing this window (and its launcher's group cleanup) must not reach it.
    sigset_t defaults;
    sigemptyset(&defaults);
    for (const int sig : {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGCHLD}) {
        sigaddset(&defaults, sig);
    }
    sigset_t unblocked;
    sigemptyset(&unblocked);
    posix_spawnattr_setsigdefault(&attr, &defaults);
    posix_spawnattr_setsigmask(&attr, &unblocked);
    posix_spawnattr_setflags(
        &attr, static_cast<short>(POSIX_SPAWN_SETSID | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSIGMASK));
    pid_t pid = -1;
    const int rc = ::posix_spawnp(&pid, "python3", &actions, &attr, cargv.data(), cenv.data());
    posix_spawnattr_destroy(&attr);
    posix_spawn_file_actions_destroy(&actions);
    if (rc != 0) {
        fail({"Python 3 could not be started", "The project builder needs python3 on your PATH.", std::strerror(rc)});
        return false;
    }
    pid_ = pid;
    phase_ = Phase::Working;
    return true;
}

bool ProjectLauncher::poll() {
    reap_cancelled();
    if (phase_ != Phase::Working) {
        return false;
    }
    int status = 0;
    const bool exited = ::waitpid(pid_, &status, WNOHANG) == pid_; // before reading: no lost tail
    std::array<char, 8192> buf{};
    bool grew = false;
    while (output_.size() < kMaxOutputBytes) {
        const ssize_t n = ::pread(out_fd_, buf.data(), buf.size(), static_cast<off_t>(output_.size()));
        if (n <= 0) {
            break;
        }
        output_.append(buf.data(), static_cast<std::size_t>(n));
        grew = true;
    }
    if (!grew && !exited) {
        return false;
    }
    const LauncherOutput out = parse_launcher_output(output_);
    const int prev_step = step_;
    step_ = std::max(step_, out.step);
    if (exited) {
        pid_ = -1;
        fail(explain_project_failure(out.failed ? std::string_view(out.failure) : std::string_view(output_)));
        return true;
    }
    if (out.connected) {
        phase_ = Phase::Ready;
        close_output();
        return true;
    }
    return step_ != prev_step;
}

} // namespace vzlab::bench3d_app

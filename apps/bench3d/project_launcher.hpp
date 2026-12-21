#pragma once

// Opens a user's hardware project (Vivado .xpr / .xpr.zip, a Verilog/VHDL file or a folder of
// them) from inside the studio.
//
// The build and the new simulation belong to scripts/lab.py, exactly as on the command line: the
// studio starts it as an independent process, follows its output, and hands over to the new window
// once that session is connected. The running session is untouched until then, so a design that
// does not compile never costs the user the board they were looking at. SDL/ImGui-free, so the
// whole file is unit tested headlessly.

#include <sys/types.h>

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace vzlab::bench3d_app {

struct ProjectSource {
    bool vivado{false};              // --xpr (else --rtl)
    std::filesystem::path path{};    // what is built
    std::filesystem::path xdc{};     // constraints found next to plain HDL sources
    std::string name{};              // short display name ("tz_lib")
};

// Works out what a dropped / picked path is. On failure `why` is a sentence for the user.
std::optional<ProjectSource> classify_project(const std::filesystem::path& path, std::string& why);
// "/x/counter.xpr.zip" -> "counter", "/x/my_rtl/" -> "my_rtl".
std::string project_display_name(const std::filesystem::path& path);
// Replaces a leading "~" or "~/" with $HOME, trims blanks and quotes, decodes "file://" URIs.
std::filesystem::path normalize_typed_path(std::string_view typed);

// The four steps shown while a project is being opened.
inline constexpr int kProjectSteps = 4;
const char* project_step_label(int step) noexcept;

struct LauncherOutput {
    int step{0};              // furthest step reached (0..kProjectSteps-1)
    bool connected{false};    // the new window is up and its simulation is connected
    bool failed{false};
    std::string failure{};    // text after "Launch failed:" (may span lines)
};
LauncherOutput parse_launcher_output(std::string_view text);

// A build failure in words a student can act on; `details` keeps the full tool output.
struct ProjectProblem {
    std::string headline{};
    std::string hint{};
    std::string details{};
};
ProjectProblem explain_project_failure(std::string_view failure);

// scripts/lab.py of the checkout this executable was built from ("" when not found).
std::filesystem::path find_lab_script(const std::filesystem::path& exe_dir);

// Launcher options that describe the design rather than the machine; dropped for a new project.
std::vector<std::string> machine_launch_args(const std::vector<std::string>& args);

class ProjectLauncher {
public:
    enum class Phase : uint8_t { Idle, Working, Ready, Failed };

    ProjectLauncher() = default;
    ~ProjectLauncher();
    ProjectLauncher(const ProjectLauncher&) = delete;
    ProjectLauncher& operator=(const ProjectLauncher&) = delete;

    // `extra` are additional scripts/lab.py arguments. False when the launcher could not start
    // (phase becomes Failed and problem() says why).
    bool start(
        const ProjectSource& source,
        const std::filesystem::path& lab_script,
        const std::filesystem::path& build_dir,
        const std::vector<std::string>& extra,
        uint64_t now_ns);
    // Reads new output and the process state. True when anything visible changed.
    bool poll();
    // Stops a build in progress; the launcher cleans up its own children.
    void cancel();
    void dismiss(); // back to Idle (stops a build that is still running)

    Phase phase() const noexcept { return phase_; }
    int step() const noexcept { return step_; }
    const ProjectSource& source() const noexcept { return source_; }
    const ProjectProblem& problem() const noexcept { return problem_; }
    uint64_t started_ns() const noexcept { return started_ns_; }

private:
    void fail(ProjectProblem problem);
    void close_output() noexcept;
    void reap_cancelled() noexcept;

    Phase phase_{Phase::Idle};
    ProjectSource source_{};
    ProjectProblem problem_{};
    std::string output_{};
    int out_fd_{-1};
    pid_t pid_{-1};
    std::vector<pid_t> cancelled_{}; // stopped builds that are still cleaning up after themselves
    int step_{0};
    uint64_t started_ns_{0u};
};

} // namespace vzlab::bench3d_app

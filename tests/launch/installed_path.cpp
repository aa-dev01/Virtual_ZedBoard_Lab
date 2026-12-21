// A portable build moves compiled-in paths to wherever the download was unpacked.
#include "common/installed_path.hpp"
#include <iostream>
#include <string>

int main() {
    int failures = 0;
    const auto expect = [&](const char* built, const char* wanted) {
        const std::string got = vzlab::relocate_path(built, "/src", "/home/me/Übung 1/app").string();
        if (got != wanted) {
            std::cerr << built << ": got " << got << ", expected " << wanted << '\n';
            ++failures;
        }
    };
    expect("/src/build/app/vzlab-plsim", "/home/me/Übung 1/app/build/app/vzlab-plsim");
    expect("/src", "/home/me/Übung 1/app");
    expect("/srcs/other", "/srcs/other"); // a neighbour with the same beginning is not inside
    expect("/usr/lib/libGL.so.1", "/usr/lib/libGL.so.1");
    // A normal build keeps its compiled paths.
    if (vzlab::installed_path("/src/build/app/x") != "/src/build/app/x") {
        std::cerr << "normal build moved a path\n";
        ++failures;
    }
    return failures == 0 ? 0 : 1;
}

#include "bench/launch_report.hpp"
#include <iostream>
#include <sstream>
#include <stdexcept>

int main() {
    std::ostringstream out;
    vzlab::bench::quoted_json(out, static_cast<const char*>(nullptr));
    if (out.str() != "\"unavailable\"") {
        throw std::runtime_error("null SDL C string must be reported as unavailable");
    }
    out.str("");
    out.clear();
    vzlab::bench::quoted_json(out, "");
    if (out.str() != "\"\"") {
        throw std::runtime_error("empty SDL C string must remain an empty JSON string");
    }
    out.str("");
    out.clear();
    vzlab::bench::quoted_json(out, "driver\"\\name");
    if (out.str() != "\"driver\\\"\\\\name\"") {
        throw std::runtime_error("SDL C string JSON escaping changed");
    }
    std::cout << "PASS null-safe SDL report strings and JSON escaping\n";
}

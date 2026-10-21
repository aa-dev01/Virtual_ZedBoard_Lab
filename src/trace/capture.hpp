#pragma once
#include "common/logic.hpp"
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace vzlab {
struct Stamp { uint64_t time_ps{}, local_delta{}, sequence{}; };
struct Record { Stamp stamp; uint32_t net_id; std::string net; Logic value; };
class Capture {
public:
    explicit Capture(bool enabled) : enabled_(enabled) {}
    void record(uint64_t time, uint64_t delta, uint32_t net, const std::string& name, Logic value);
    void commit();
    void write_csv(const std::filesystem::path& path);
    const std::vector<Record>& records() const { return records_; }
private:
    bool enabled_;
    uint64_t sequence_{};
    std::vector<Record> pending_, records_;
};
} // namespace vzlab

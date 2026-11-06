#include "trace/capture.hpp"
#include "trace/analyzer.hpp"
#include <algorithm>
#include <fstream>
#include <tuple>

namespace vzlab {
void Capture::record(uint64_t t, uint64_t d, uint32_t id, const std::string& name, Logic value) {
    if (enabled_) pending_.push_back({{t, d, 0}, id, name, value});
    if (analyzer_) analyzer_pending_.push_back({t, d, id, value});
}
void Capture::commit() {
    if (enabled_ && !pending_.empty()) {
        // Within a delta, independent channel update registration order is not causality.
        // Stable elaboration IDs give one canonical order without dropping transitions.
        std::stable_sort(pending_.begin(), pending_.end(), [](const Record& a, const Record& b) {
            return std::tie(a.stamp.time_ps, a.stamp.local_delta, a.net_id) <
                   std::tie(b.stamp.time_ps, b.stamp.local_delta, b.net_id);
        });
        for (auto& r : pending_) { r.stamp.sequence = sequence_++; records_.push_back(std::move(r)); }
        pending_.clear();
    }
    if (analyzer_ && !analyzer_pending_.empty()) {
        std::stable_sort(analyzer_pending_.begin(), analyzer_pending_.end(), [](const trace::RawEvent& a, const trace::RawEvent& b) {
            return std::tie(a.time_ps, a.local_delta, a.net_id) <
                   std::tie(b.time_ps, b.local_delta, b.net_id);
        });
        analyzer_->ingest_batch(analyzer_pending_);
        analyzer_pending_.clear();
    }
}
void Capture::write_csv(const std::filesystem::path& path) {
    commit();
    std::ofstream out(path);
    if (!out) throw Error("cannot open trace: " + path.string());
    out << "time_ps,local_delta,sequence,net,width,value,bits,x_mask,z_mask\n";
    for (const auto& r : records_)
        out << r.stamp.time_ps << ',' << r.stamp.local_delta << ',' << r.stamp.sequence << ','
            << r.net << ',' << unsigned(r.value.width) << ',' << r.value.str() << ','
            << r.value.bits << ',' << r.value.x << ',' << r.value.z << '\n';
    if (!out) throw Error("trace write failed: " + path.string());
}
} // namespace vzlab

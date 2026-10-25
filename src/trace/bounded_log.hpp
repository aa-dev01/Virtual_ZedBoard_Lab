#pragma once
#include <cstdint>
#include <fstream>
#include <sstream>
#include <string_view>
#include <utility>

namespace vzlab::trace {
inline constexpr uint64_t capture_limit=1048576;
inline constexpr std::string_view truncation_notice="TRACE_TRUNCATED byte_limit=1048576\n";
inline constexpr uint64_t capture_payload_limit=capture_limit-truncation_notice.size();
inline int truncation_slot(){static const int slot=std::ios_base::xalloc();return slot;}

// One owner, one fresh file per session. All writers sharing that stream share
// its retirement flag. Reserve the one notice INSIDE the total byte budget;
// never append a partial row or run the formatter after truncation. Ordinary
// capture failure does not change controller state or simulation admission.
template<class Format> bool bounded_log(std::ofstream* log,Format&& format){
    if(!log || !log->is_open() || !log->good() || log->iword(truncation_slot()))return false;
    const auto offset=log->tellp();
    if(offset<0)return false;
    const auto position=static_cast<uint64_t>(offset);
    std::ostringstream row;std::forward<Format>(format)(row);
    const auto bytes=std::move(row).str();
    if(position<=capture_payload_limit && bytes.size()<=capture_payload_limit-position){
        log->write(bytes.data(),static_cast<std::streamsize>(bytes.size()));log->flush();return log->good();
    }
    log->iword(truncation_slot())=1;
    // Owned production files start empty. Also never grow externally supplied
    // already-full files: there may be no space to insert a notice in that case.
    if(position<=capture_limit && truncation_notice.size()<=capture_limit-position){
        log->write(truncation_notice.data(),truncation_notice.size());log->flush();
    }
    return false;
}
}

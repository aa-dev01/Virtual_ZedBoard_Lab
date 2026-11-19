#include "trace/analyzer.hpp"
#include <charconv>

namespace vzlab::trace {

std::string_view analyzer_net_name(uint32_t net_id, bool arm_mode) {
    if (arm_mode) {
        switch (net_id) {
        case 1: return "fabric_reset";
        case 10: return "i2c_scl";
        case 11: return "i2c_sda";
        case 12: return "irq";
        case 18: return "gpio";
        default: break;
        }
    }
    switch (net_id) {
    case 0: return "clk";
    case 1: return "reset_n";
    case 2: return "rom_data";
    case 3: return "external_ff";
    case 4: return "stimulus";
    case 5: return "pull_low";
    case 6: return "sda";
    case 7: return "addr";
    case 8: return "comb";
    case 9: return "captured";
    case 10: return "cross_capture";
    case 11: return "stim_capture";
    case 12: return "sda_read";
    case 13: return "sync_count";
    case 14: return "skew_clk";
    case 15: return "loop";
    case 16: return "switches";
    case 17: return "buttons";
    case 18: return "leds";
    case 19: return "segments_lo";
    case 20: return "segments_hi";
    case 21: return "spi_sclk";
    case 22: return "spi_cs_n";
    case 23: return "spi_mosi";
    case 24: return "spi_miso";
    case 25: return "spi_reset_n";
    case 26: return "i2c_reset_n";
    case 27: return "ja1";
    case 28: return "ja2";
    case 29: return "ja3";
    case 30: return "ja4";
    case 31: return "ja7";
    case 32: return "ja8";
    case 33: return "ja9";
    case 34: return "ja10";
    case 35: return "jb1";
    case 36: return "jb2";
    case 37: return "jb3";
    case 38: return "jb4";
    case 39: return "jb7";
    case 40: return "jb8";
    case 41: return "jb9";
    case 42: return "jb10";
    case 43: return "jc1";
    case 44: return "jc2";
    case 45: return "jc3";
    case 46: return "jc4";
    case 47: return "jc7";
    case 48: return "jc8";
    case 49: return "jc9";
    case 50: return "jc10";
    case 51: return "jd1";
    case 52: return "jd2";
    case 53: return "jd3";
    case 54: return "jd4";
    case 55: return "jd7";
    case 56: return "jd8";
    case 57: return "jd9";
    case 58: return "jd10";
    default: return "unknown";
    }
}

std::optional<uint32_t> parse_analyzer_net(std::string_view text) {
    if (text.empty()) return std::nullopt;
    bool all_digits = true;
    for (char c : text) {
        if (c < '0' || c > '9') { all_digits = false; break; }
    }
    if (all_digits) {
        uint32_t val = 0;
        const auto res = std::from_chars(text.data(), text.data() + text.size(), val);
        if (res.ec == std::errc{} && res.ptr == text.data() + text.size() && val < ipc::analyzer_max_nets) {
            return val;
        }
        return std::nullopt;
    }
    if (text == "clk") return 0;
    if (text == "reset_n" || text == "fabric_reset") return 1;
    if (text == "rom_data") return 2;
    if (text == "external_ff") return 3;
    if (text == "stimulus") return 4;
    if (text == "pull_low") return 5;
    if (text == "sda") return 6;
    if (text == "addr") return 7;
    if (text == "comb") return 8;
    if (text == "captured") return 9;
    if (text == "cross_capture" || text == "i2c_scl") return 10;
    if (text == "stim_capture" || text == "i2c_sda") return 11;
    if (text == "sda_read" || text == "irq") return 12;
    if (text == "sync_count") return 13;
    if (text == "skew_clk") return 14;
    if (text == "loop") return 15;
    if (text == "switches") return 16;
    if (text == "buttons") return 17;
    if (text == "leds" || text == "gpio") return 18;
    if (text == "segments_lo") return 19;
    if (text == "segments_hi") return 20;
    if (text == "spi_sclk") return 21;
    if (text == "spi_cs_n" || text == "spi_cs") return 22;
    if (text == "spi_mosi") return 23;
    if (text == "spi_miso") return 24;
    if (text == "spi_reset_n") return 25;
    if (text == "i2c_reset_n") return 26;
    if (text == "ja1" || text == "oled_cs_n") return 27;
    if (text == "ja2" || text == "oled_mosi") return 28;
    if (text == "ja3" || text == "oled_miso") return 29;
    if (text == "ja4" || text == "oled_sclk") return 30;
    if (text == "ja7" || text == "oled_dc_n") return 31;
    if (text == "ja8" || text == "oled_res_n") return 32;
    if (text == "ja9" || text == "oled_vbat_n") return 33;
    if (text == "ja10" || text == "oled_vdd_n") return 34;
    if (text == "jb1" || text == "acl_cs_n") return 35;
    if (text == "jb2" || text == "acl_sdo") return 36;
    if (text == "jb3" || text == "acl_sda" || text == "acl_sdi") return 37;
    if (text == "jb4" || text == "acl_scl" || text == "acl_sclk") return 38;
    if (text == "jb7" || text == "acl_int1") return 39;
    if (text == "jb8" || text == "acl_int2") return 40;
    if (text == "jb9") return 41;
    if (text == "jb10") return 42;
    if (text == "jc1") return 43;
    if (text == "jc2") return 44;
    if (text == "jc3") return 45;
    if (text == "jc4") return 46;
    if (text == "jc7") return 47;
    if (text == "jc8") return 48;
    if (text == "jc9") return 49;
    if (text == "jc10") return 50;
    if (text == "jd1") return 51;
    if (text == "jd2") return 52;
    if (text == "jd3") return 53;
    if (text == "jd4") return 54;
    if (text == "jd7") return 55;
    if (text == "jd8") return 56;
    if (text == "jd9") return 57;
    if (text == "jd10") return 58;
    return std::nullopt;
}

Analyzer::Analyzer() {
    status_.state = ipc::AnalyzerState::disarmed;
    status_.net_fault_mask.fill(0);
}

void Analyzer::set_fault_state(uint32_t net_id, ipc::FaultKind kind, uint64_t bit_mask) {
    if (net_id < ipc::analyzer_max_nets) {
        if (kind == ipc::FaultKind::none) {
            status_.active_fault_mask &= ~(1ULL << net_id);
            status_.net_fault_kind[net_id] = 0;
            status_.net_fault_mask[net_id] = 0;
        } else {
            status_.active_fault_mask |= (1ULL << net_id);
            status_.net_fault_kind[net_id] = static_cast<uint8_t>(kind);
            status_.net_fault_mask[net_id] = bit_mask;
        }
        status_.fault_generation++;
        publish_status();
    }
}

void Analyzer::clear_fault_state(uint32_t net_id) {
    if (net_id == 0xFFFFFFFFu) {
        status_.active_fault_mask = 0;
        status_.net_fault_kind.fill(0);
        status_.net_fault_mask.fill(0);
        status_.fault_generation++;
        publish_status();
    } else if (net_id < ipc::analyzer_max_nets) {
        status_.active_fault_mask &= ~(1ULL << net_id);
        status_.net_fault_kind[net_id] = 0;
        status_.net_fault_mask[net_id] = 0;
        status_.fault_generation++;
        publish_status();
    }
}

void Analyzer::bind_region(ipc::Region* region, EventSink event_sink, StatusSink status_sink) {
    region_ = region;
    event_sink_ = event_sink;
    status_sink_ = status_sink;
    publish_status();
}

void Analyzer::seed_net(uint32_t net_id, const Logic& value) {
    if (net_id < ipc::analyzer_max_nets) {
        known_[net_id] = value;
        valid_[net_id] = true;
    }
}

void Analyzer::configure(const ipc::TriggerConfig& cfg) {
    config_ = cfg;
    status_.state = (cfg.kind == ipc::TriggerKind::none) ? ipc::AnalyzerState::disarmed : ipc::AnalyzerState::armed;
    status_.config_epoch++;
    status_.pause_triggered = 0;
    status_.trigger_hit = 0;
    pause_trigger_fired_ = false;
    post_trigger_remaining_ = 0;
    publish_status();
}

void Analyzer::control(ipc::AnalyzerSubop subop, uint64_t channel_mask) {
    switch (subop) {
    case ipc::AnalyzerSubop::disarm:
        status_.state = ipc::AnalyzerState::disarmed;
        status_.pause_triggered = 0;
        pause_trigger_fired_ = false;
        break;
    case ipc::AnalyzerSubop::arm:
        status_.state = ipc::AnalyzerState::armed;
        status_.pause_triggered = 0;
        status_.trigger_hit = 0;
        pause_trigger_fired_ = false;
        post_trigger_remaining_ = 0;
        break;
    case ipc::AnalyzerSubop::freerun:
        config_.channel_mask = channel_mask;
        status_.state = ipc::AnalyzerState::freerun;
        status_.pause_triggered = 0;
        pause_trigger_fired_ = false;
        break;
    case ipc::AnalyzerSubop::clear:
        status_.state = ipc::AnalyzerState::disarmed;
        status_.pause_triggered = 0;
        status_.total_events = 0;
        status_.written_events = 0;
        status_.overwritten_events = 0;
        status_.dropped_after_freeze = 0;
        status_.trigger_sequence = 0;
        status_.trigger_time_ps = 0;
        status_.trigger_delta = 0;
        status_.trigger_net_id = 0;
        status_.trigger_hit = 0;
        sequence_ = 0;
        events_recorded_ = 0;
        pause_trigger_fired_ = false;
        post_trigger_remaining_ = 0;
        internal_ring_.clear();
        if (region_) {
            ipc::clear_analyzer_events(*region_);
        }
        break;
    }
    publish_status();
}

bool Analyzer::pause_on_trigger_armed() const {
    return (status_.state == ipc::AnalyzerState::armed || status_.state == ipc::AnalyzerState::triggered) &&
           config_.pause_on_trigger != 0;
}

bool Analyzer::consume_pause_trigger() {
    if (pause_trigger_fired_) {
        pause_trigger_fired_ = false;
        return true;
    }
    return false;
}

void Analyzer::clear_internal_events() {
    internal_ring_.clear();
}

void Analyzer::publish_status() {
    status_.active_config = config_;
    ++status_.status_seq;
    if (region_ && status_sink_) {
        status_sink_(*region_, status_);
    }
}

void Analyzer::record_event(ipc::EventSlot slot) {
    events_recorded_++;
    if (events_recorded_ <= ipc::analyzer_capacity) {
        status_.written_events = events_recorded_;
        status_.overwritten_events = 0;
    } else {
        status_.written_events = ipc::analyzer_capacity;
        status_.overwritten_events = events_recorded_ - ipc::analyzer_capacity;
    }
    if (region_ && event_sink_) {
        event_sink_(*region_, slot);
    } else {
        if (internal_ring_.size() < ipc::analyzer_capacity) {
            internal_ring_.push_back(slot);
        } else {
            internal_ring_[(events_recorded_ - 1) % ipc::analyzer_capacity] = slot;
        }
    }
}

bool Analyzer::evaluate_trigger(uint32_t net_id, const Logic& prev, bool had_prev,
                                const Logic& curr, const Logic& qual_val, bool qual_valid) {
    if (net_id != config_.net_id) return false;
    if (config_.qual_enabled) {
        if (!qual_valid) return false;
        const uint64_t qm = config_.qual_mask;
        const uint64_t qe = config_.qual_expected;
        if (((qual_val.bits & qm) != (qe & qm)) || ((qual_val.x & qm) != 0) || ((qual_val.z & qm) != 0)) {
            return false;
        }
    }
    const uint64_t mask = config_.mask;
    const uint64_t expected = config_.expected;
    switch (config_.kind) {
    case ipc::TriggerKind::none:
        return false;
    case ipc::TriggerKind::rising_edge:
        if (!had_prev) return false;
        if (((prev.x & mask) != 0) || ((prev.z & mask) != 0) || ((curr.x & mask) != 0) || ((curr.z & mask) != 0)) return false;
        return ((prev.bits & mask) == 0) && ((curr.bits & mask) == mask);
    case ipc::TriggerKind::falling_edge:
        if (!had_prev) return false;
        if (((prev.x & mask) != 0) || ((prev.z & mask) != 0) || ((curr.x & mask) != 0) || ((curr.z & mask) != 0)) return false;
        return ((prev.bits & mask) == mask) && ((curr.bits & mask) == 0);
    case ipc::TriggerKind::any_edge:
        if (!had_prev) return false;
        return (((prev.bits ^ curr.bits) & mask) != 0) ||
               (((prev.x ^ curr.x) & mask) != 0) ||
               (((prev.z ^ curr.z) & mask) != 0);
    case ipc::TriggerKind::value_eq:
        return ((curr.x & mask) == 0) && ((curr.z & mask) == 0) &&
               ((curr.bits & mask) == (expected & mask));
    case ipc::TriggerKind::has_unknown_x:
        return (curr.x & mask) != 0;
    case ipc::TriggerKind::has_high_z:
        return (curr.z & mask) != 0;
    }
    return false;
}

void Analyzer::ingest_batch(const std::vector<RawEvent>& batch) {
    if (batch.empty()) return;
    size_t i = 0;
    while (i < batch.size()) {
        size_t j = i;
        while (j < batch.size() && batch[j].time_ps == batch[i].time_ps && batch[j].local_delta == batch[i].local_delta) {
            ++j;
        }
        std::array<Logic, ipc::analyzer_max_nets> post_delta = known_;
        std::array<bool, ipc::analyzer_max_nets> post_valid = valid_;
        for (size_t k = i; k < j; ++k) {
            uint32_t nid = batch[k].net_id;
            if (nid < ipc::analyzer_max_nets) {
                post_delta[nid] = batch[k].value;
                post_valid[nid] = true;
            }
        }
        for (size_t k = i; k < j; ++k) {
            const auto& ev = batch[k];
            uint32_t nid = ev.net_id;
            status_.total_events++;
            Logic prev{}; bool had_prev = false;
            if (nid < ipc::analyzer_max_nets) {
                prev = known_[nid];
                had_prev = valid_[nid];
            }
            Logic curr = ev.value;

            Logic qual_val{}; bool qual_valid = false;
            if (config_.qual_enabled) {
                uint32_t qid = config_.qual_net_id;
                if (qid < ipc::analyzer_max_nets && post_valid[qid]) {
                    qual_val = post_delta[qid];
                    qual_valid = true;
                }
            }

            bool hit = false;
            if (status_.state == ipc::AnalyzerState::armed) {
                hit = evaluate_trigger(nid, prev, had_prev, curr, qual_val, qual_valid);
                if (hit) {
                    status_.trigger_hit = 1;
                    status_.trigger_sequence = sequence_;
                    status_.trigger_time_ps = ev.time_ps;
                    status_.trigger_delta = ev.local_delta;
                    status_.trigger_net_id = nid;
                    if (config_.pause_on_trigger) {
                        status_.pause_triggered = 1;
                        pause_trigger_fired_ = true;
                    }
                    if (config_.post_trigger_limit == 0) {
                        status_.state = ipc::AnalyzerState::captured;
                    } else {
                        status_.state = ipc::AnalyzerState::triggered;
                        post_trigger_remaining_ = config_.post_trigger_limit;
                    }
                }
            }

            const bool channel_selected =
                (nid < ipc::analyzer_max_nets && (config_.channel_mask & (1ULL << nid)) != 0);

            bool record_this = false;
            if (status_.state == ipc::AnalyzerState::freerun || status_.state == ipc::AnalyzerState::armed) {
                record_this = true;
            } else if (status_.state == ipc::AnalyzerState::triggered) {
                record_this = true;
                if (!hit && channel_selected && post_trigger_remaining_ > 0) {
                    post_trigger_remaining_--;
                    if (post_trigger_remaining_ == 0) {
                        status_.state = ipc::AnalyzerState::captured;
                    }
                }
            } else if (status_.state == ipc::AnalyzerState::captured) {
                if (hit) {
                    record_this = true;
                } else {
                    status_.dropped_after_freeze++;
                }
            }

            if (record_this && channel_selected) {
                ipc::EventSlot slot{};
                slot.time_ps = ev.time_ps;
                slot.local_delta = ev.local_delta;
                slot.sequence = sequence_;
                slot.net_id = nid;
                if (hit) slot.flags |= ipc::event_flag_trigger_hit;
                slot.value = {curr.bits, curr.x, curr.z, curr.width, 0};
                record_event(slot);
            }

            sequence_++;
            if (nid < ipc::analyzer_max_nets) {
                known_[nid] = curr;
                valid_[nid] = true;
            }
        }
        known_ = post_delta;
        valid_ = post_valid;
        i = j;
    }
    publish_status();
}

} // namespace vzlab::trace

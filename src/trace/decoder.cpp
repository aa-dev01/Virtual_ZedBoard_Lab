#include "trace/decoder.hpp"
#include <algorithm>
#include <cstdio>

namespace vzlab::trace {

const char* protocol_kind_name(ProtocolKind k) noexcept {
    switch (k) {
    case ProtocolKind::spi:  return "SPI";
    case ProtocolKind::i2c:  return "I2C";
    case ProtocolKind::uart: return "UART";
    default: return "UNKNOWN";
    }
}

const char* decode_event_kind_name(DecodeEventKind k) noexcept {
    switch (k) {
    case DecodeEventKind::spi_frame_start:     return "spi_frame_start";
    case DecodeEventKind::spi_byte:            return "spi_byte";
    case DecodeEventKind::spi_frame_end:       return "spi_frame_end";
    case DecodeEventKind::spi_error:           return "spi_error";
    case DecodeEventKind::i2c_start:           return "i2c_start";
    case DecodeEventKind::i2c_repeated_start:  return "i2c_repeated_start";
    case DecodeEventKind::i2c_address:         return "i2c_address";
    case DecodeEventKind::i2c_ack:             return "i2c_ack";
    case DecodeEventKind::i2c_nack:            return "i2c_nack";
    case DecodeEventKind::i2c_data_byte:       return "i2c_data_byte";
    case DecodeEventKind::i2c_stop:            return "i2c_stop";
    case DecodeEventKind::i2c_error:           return "i2c_error";
    case DecodeEventKind::uart_start_bit:      return "uart_start_bit";
    case DecodeEventKind::uart_data_byte:      return "uart_data_byte";
    case DecodeEventKind::uart_stop_bit:       return "uart_stop_bit";
    case DecodeEventKind::uart_framing_error:  return "uart_framing_error";
    case DecodeEventKind::uart_unknown_error:  return "uart_unknown_error";
    default: return "unknown";
    }
}

std::vector<DecodeAnnotation> decode_spi(
    std::span<const ipc::EventSlot> events,
    const SpiDecodeConfig& cfg) {
    std::vector<DecodeAnnotation> annotations;

    BitState cs_n_state = BitState::one;
    BitState sclk_state = (cfg.cpol == 0) ? BitState::zero : BitState::one;
    BitState mosi_state = BitState::zero;
    BitState miso_state = BitState::zero;
    bool in_frame = false;
    uint32_t bit_count = 0;
    uint32_t mosi_accum = 0;
    uint32_t miso_accum = 0;
    bool byte_has_x = false;
    bool byte_has_z = false;
    uint64_t byte_start_time = 0;
    uint64_t byte_start_seq = 0;

    for (const auto& slot : events) {
        if (slot.net_id != cfg.sclk_net && slot.net_id != cfg.cs_n_net &&
            slot.net_id != cfg.mosi_net && slot.net_id != cfg.miso_net) {
            continue;
        }

        const BitState new_val = extract_bit_state(slot.value, 0);

        if (slot.net_id == cfg.cs_n_net) {
            const BitState prev_cs = cs_n_state;
            cs_n_state = new_val;

            if (new_val == BitState::x) {
                DecodeAnnotation err;
                err.protocol = ProtocolKind::spi;
                err.kind = DecodeEventKind::spi_error;
                err.start_time_ps = slot.time_ps;
                err.end_time_ps = slot.time_ps;
                err.start_sequence = slot.sequence;
                err.end_sequence = slot.sequence;
                err.has_unknown_x = true;
                err.label = "CS# unknown X";
                annotations.push_back(err);
            } else if (prev_cs != BitState::zero && new_val == BitState::zero) {
                // Falling edge -> Frame Start
                in_frame = true;
                bit_count = 0;
                mosi_accum = 0;
                miso_accum = 0;
                byte_has_x = false;
                byte_has_z = false;
                byte_start_time = slot.time_ps;
                byte_start_seq = slot.sequence;

                DecodeAnnotation ann;
                ann.protocol = ProtocolKind::spi;
                ann.kind = DecodeEventKind::spi_frame_start;
                ann.start_time_ps = slot.time_ps;
                ann.end_time_ps = slot.time_ps;
                ann.start_sequence = slot.sequence;
                ann.end_sequence = slot.sequence;
                ann.label = "CS# ASSERT";
                annotations.push_back(ann);
            } else if (in_frame && (new_val == BitState::one || new_val == BitState::z)) {
                // Deassertion -> Frame End
                if (in_frame) {
                    if (bit_count % 8 != 0) {
                        DecodeAnnotation err;
                        err.protocol = ProtocolKind::spi;
                        err.kind = DecodeEventKind::spi_error;
                        err.start_time_ps = byte_start_time;
                        err.end_time_ps = slot.time_ps;
                        err.start_sequence = byte_start_seq;
                        err.end_sequence = slot.sequence;
                        err.label = "Partial SPI byte";
                        annotations.push_back(err);
                    }
                    DecodeAnnotation ann;
                    ann.protocol = ProtocolKind::spi;
                    ann.kind = DecodeEventKind::spi_frame_end;
                    ann.start_time_ps = slot.time_ps;
                    ann.end_time_ps = slot.time_ps;
                    ann.start_sequence = slot.sequence;
                    ann.end_sequence = slot.sequence;
                    ann.label = "CS# DEASSERT";
                    annotations.push_back(ann);
                    in_frame = false;
                }
            }
            continue;
        }

        if (slot.net_id == cfg.mosi_net) {
            mosi_state = new_val;
            continue;
        }

        if (slot.net_id == cfg.miso_net) {
            miso_state = new_val;
            continue;
        }

        if (slot.net_id == cfg.sclk_net) {
            const BitState prev_clk = sclk_state;
            sclk_state = new_val;

            if (in_frame) {
                if (new_val == BitState::x || prev_clk == BitState::x ||
                    new_val == BitState::z || prev_clk == BitState::z) {
                    DecodeAnnotation err;
                    err.protocol = ProtocolKind::spi;
                    err.kind = DecodeEventKind::spi_error;
                    err.start_time_ps = slot.time_ps;
                    err.end_time_ps = slot.time_ps;
                    err.start_sequence = slot.sequence;
                    err.end_sequence = slot.sequence;
                    err.has_unknown_x = (new_val == BitState::x || prev_clk == BitState::x);
                    err.has_high_z = (new_val == BitState::z || prev_clk == BitState::z);
                    if (err.has_unknown_x && err.has_high_z) {
                        err.label = "SCLK X/Z hazard";
                    } else if (err.has_unknown_x) {
                        err.label = (new_val == BitState::x) ? "SCLK unknown X" : "SCLK recovered from X";
                    } else {
                        err.label = (new_val == BitState::z) ? "SCLK high Z" : "SCLK recovered from Z";
                    }
                    annotations.push_back(err);
                } else {
                    const bool is_active_edge = (cfg.cpol == cfg.cpha) ?
                        (prev_clk == BitState::zero && new_val == BitState::one) :
                        (prev_clk == BitState::one && new_val == BitState::zero);

                    if (is_active_edge) {
                        if (bit_count % 8 == 0) {
                            byte_start_time = slot.time_ps;
                            byte_start_seq = slot.sequence;
                        }

                        if (mosi_state == BitState::x || miso_state == BitState::x) byte_has_x = true;
                        if (mosi_state == BitState::z || miso_state == BitState::z) byte_has_z = true;

                        const uint8_t mosi_bit = (mosi_state == BitState::one) ? 1 : 0;
                        const uint8_t miso_bit = (miso_state == BitState::one) ? 1 : 0;

                        if (cfg.msb_first) {
                            mosi_accum = (mosi_accum << 1) | mosi_bit;
                            miso_accum = (miso_accum << 1) | miso_bit;
                        } else {
                            mosi_accum |= (mosi_bit << (bit_count % 8));
                            miso_accum |= (miso_bit << (bit_count % 8));
                        }
                        bit_count++;

                        if (bit_count % 8 == 0) {
                            DecodeAnnotation ann;
                            ann.protocol = ProtocolKind::spi;
                            ann.kind = DecodeEventKind::spi_byte;
                            ann.start_time_ps = byte_start_time;
                            ann.end_time_ps = slot.time_ps;
                            ann.start_sequence = byte_start_seq;
                            ann.end_sequence = slot.sequence;
                            ann.primary_byte = static_cast<uint8_t>(mosi_accum & 0xFF);
                            ann.secondary_byte = static_cast<uint8_t>(miso_accum & 0xFF);
                            ann.has_unknown_x = byte_has_x;
                            ann.has_high_z = byte_has_z;

                            char buf[64];
                            std::snprintf(buf, sizeof(buf), "MOSI:0x%02X MISO:0x%02X",
                                ann.primary_byte, ann.secondary_byte);
                            ann.label = buf;
                            if (byte_has_x) ann.label += " [X]";
                            if (byte_has_z) ann.label += " [Z]";
                            annotations.push_back(ann);

                            mosi_accum = 0;
                            miso_accum = 0;
                            byte_has_x = false;
                            byte_has_z = false;
                        }
                    }
                }
            }
        }
    }

    return annotations;
}

std::vector<DecodeAnnotation> decode_i2c(
    std::span<const ipc::EventSlot> events,
    const I2cDecodeConfig& cfg) {
    std::vector<DecodeAnnotation> annotations;

    auto eff = [&](BitState raw) noexcept -> BitState {
        if (cfg.treat_z_as_high && raw == BitState::z) {
            return BitState::one;
        }
        return raw;
    };

    BitState raw_scl = BitState::one;
    BitState raw_sda = BitState::one;
    bool active = false;
    bool in_address = false;
    uint32_t bit_count = 0;
    uint32_t completed_bits = 0;
    bool after_ack = false;
    uint8_t current_byte = 0;
    bool byte_has_x = false;
    bool byte_has_z = false;
    uint64_t byte_start_time = 0;
    uint64_t byte_start_seq = 0;

    for (const auto& slot : events) {
        if (slot.net_id != cfg.scl_net && slot.net_id != cfg.sda_net) {
            continue;
        }

        const BitState new_val = extract_bit_state(slot.value, 0);
        if (new_val == BitState::x) {
            DecodeAnnotation err;
            err.protocol = ProtocolKind::i2c;
            err.kind = DecodeEventKind::i2c_error;
            err.start_time_ps = slot.time_ps;
            err.end_time_ps = slot.time_ps;
            err.start_sequence = slot.sequence;
            err.end_sequence = slot.sequence;
            err.has_unknown_x = true;
            err.label = "Bus X contention";
            annotations.push_back(err);
        }

        const BitState prev_eff_scl = eff(raw_scl);
        const BitState prev_eff_sda = eff(raw_sda);

        if (slot.net_id == cfg.scl_net) {
            raw_scl = new_val;
        } else {
            raw_sda = new_val;
        }

        const BitState curr_eff_scl = eff(raw_scl);
        const BitState curr_eff_sda = eff(raw_sda);

        // Check for START / STOP when SCL is high (effective one)
        if (curr_eff_scl == BitState::one && slot.net_id == cfg.sda_net) {
            // SDA falling: one -> zero
            if (prev_eff_sda == BitState::one && curr_eff_sda == BitState::zero) {
                DecodeAnnotation ann;
                ann.protocol = ProtocolKind::i2c;
                ann.start_time_ps = slot.time_ps;
                ann.end_time_ps = slot.time_ps;
                ann.start_sequence = slot.sequence;
                ann.end_sequence = slot.sequence;
                if (!active) {
                    ann.kind = DecodeEventKind::i2c_start;
                    ann.label = "START";
                    active = true;
                } else {
                    ann.kind = DecodeEventKind::i2c_repeated_start;
                    ann.label = "REPEATED_START";
                }
                annotations.push_back(ann);
                in_address = true;
                bit_count = 0;
                completed_bits = 0;
                after_ack = false;
                current_byte = 0;
                byte_has_x = false;
                byte_has_z = false;
                byte_start_time = slot.time_ps;
                byte_start_seq = slot.sequence;
                continue;
            }

            // SDA rising: zero -> one
            if (prev_eff_sda == BitState::zero && curr_eff_sda == BitState::one) {
                if (active) {
                    const bool is_mid_byte = (!after_ack && bit_count > 0 && bit_count < 8) || (completed_bits > 0);
                    if (is_mid_byte) {
                        DecodeAnnotation err;
                        err.protocol = ProtocolKind::i2c;
                        err.kind = DecodeEventKind::i2c_error;
                        err.start_time_ps = byte_start_time;
                        err.end_time_ps = slot.time_ps;
                        err.start_sequence = byte_start_seq;
                        err.end_sequence = slot.sequence;
                        err.label = "Unexpected STOP mid-byte";
                        annotations.push_back(err);
                    }
                    DecodeAnnotation ann;
                    ann.protocol = ProtocolKind::i2c;
                    ann.kind = DecodeEventKind::i2c_stop;
                    ann.start_time_ps = slot.time_ps;
                    ann.end_time_ps = slot.time_ps;
                    ann.start_sequence = slot.sequence;
                    ann.end_sequence = slot.sequence;
                    ann.label = "STOP";
                    annotations.push_back(ann);
                    active = false;
                    in_address = false;
                    bit_count = 0;
                    completed_bits = 0;
                    after_ack = false;
                    current_byte = 0;
                    continue;
                }
            }
        }

        // Track SCL falling edge
        if (active && slot.net_id == cfg.scl_net && prev_eff_scl == BitState::one && curr_eff_scl == BitState::zero) {
            if (bit_count > 0) {
                completed_bits++;
                after_ack = false;
            } else {
                completed_bits = 0;
            }
        }

        // When active, check for SCL rising edge (zero -> one)
        if (active && slot.net_id == cfg.scl_net && prev_eff_scl == BitState::zero && curr_eff_scl == BitState::one) {
            if (bit_count == 0) {
                byte_start_time = slot.time_ps;
                byte_start_seq = slot.sequence;
            }

            if (bit_count < 8) {
                // Bits 0..7
                if (raw_sda == BitState::x) byte_has_x = true;
                if (raw_sda == BitState::z && !cfg.treat_z_as_high) byte_has_z = true;
                const uint8_t bit_val = (curr_eff_sda == BitState::one) ? 1 : 0;
                current_byte = static_cast<uint8_t>((current_byte << 1) | bit_val);
                bit_count++;
                if (bit_count == 8) {
                    DecodeAnnotation ann;
                    ann.protocol = ProtocolKind::i2c;
                    ann.start_time_ps = byte_start_time;
                    ann.end_time_ps = slot.time_ps;
                    ann.start_sequence = byte_start_seq;
                    ann.end_sequence = slot.sequence;
                    ann.has_unknown_x = byte_has_x;
                    ann.has_high_z = byte_has_z;
                    if (in_address) {
                        ann.kind = DecodeEventKind::i2c_address;
                        ann.primary_byte = static_cast<uint8_t>(current_byte >> 1);
                        ann.secondary_byte = static_cast<uint8_t>(current_byte & 1);
                        char buf[32];
                        std::snprintf(buf, sizeof(buf), "ADDR 0x%02X %c", ann.primary_byte, ann.secondary_byte ? 'R' : 'W');
                        ann.label = buf;
                    } else {
                        ann.kind = DecodeEventKind::i2c_data_byte;
                        ann.primary_byte = current_byte;
                        ann.secondary_byte = 0;
                        char buf[32];
                        std::snprintf(buf, sizeof(buf), "DATA 0x%02X", current_byte);
                        ann.label = buf;
                    }
                    if (byte_has_x) ann.label += " [X]";
                    if (byte_has_z) ann.label += " [Z]";
                    annotations.push_back(ann);
                }
            } else if (bit_count == 8) {
                // 9th SCL rising edge: ACK cycle!
                DecodeAnnotation ann;
                ann.protocol = ProtocolKind::i2c;
                ann.start_time_ps = slot.time_ps;
                ann.end_time_ps = slot.time_ps;
                ann.start_sequence = slot.sequence;
                ann.end_sequence = slot.sequence;
                if (raw_sda == BitState::x) {
                    ann.kind = DecodeEventKind::i2c_error;
                    ann.has_unknown_x = true;
                    ann.label = "ACK X contention";
                } else if (curr_eff_sda == BitState::zero) {
                    ann.kind = DecodeEventKind::i2c_ack;
                    ann.label = "ACK";
                    ann.primary_byte = 0;
                } else {
                    ann.kind = DecodeEventKind::i2c_nack;
                    ann.label = "NACK";
                    ann.primary_byte = 1;
                }
                annotations.push_back(ann);
                bit_count = 0;
                completed_bits = 0;
                after_ack = true;
                in_address = false;
                current_byte = 0;
                byte_has_x = false;
                byte_has_z = false;
            }
        }
    }

    return annotations;
}

std::vector<DecodeAnnotation> decode_uart(
    std::span<const ipc::EventSlot> events,
    const UartDecodeConfig& cfg) {
    std::vector<DecodeAnnotation> annotations;
    if (events.empty() || cfg.bit_period_ps == 0) {
        return annotations;
    }

    struct RxEvent {
        uint64_t time_ps{};
        uint64_t sequence{};
        BitState state{BitState::one};
    };
    std::vector<RxEvent> rx_events;
    rx_events.reserve(events.size());

    uint64_t max_time_ps = events.front().time_ps;
    for (const auto& ev : events) {
        if (ev.time_ps > max_time_ps) {
            max_time_ps = ev.time_ps;
        }
        if (ev.net_id == cfg.rx_net) {
            rx_events.push_back({ev.time_ps, ev.sequence, extract_bit_state(ev.value, cfg.bit_index)});
        }
    }

    if (rx_events.empty()) {
        return annotations;
    }

    auto query_rx = [&](uint64_t t) -> std::pair<BitState, uint64_t> {
        if (rx_events.empty() || t < rx_events.front().time_ps) {
            return {BitState::one, rx_events.empty() ? 0 : rx_events.front().sequence};
        }
        auto it = std::upper_bound(rx_events.begin(), rx_events.end(), t,
            [](uint64_t val, const RxEvent& e) {
                return val < e.time_ps;
            });
        --it;
        return {it->state, it->sequence};
    };

    uint64_t cursor_time = 0;
    size_t event_idx = 0;

    while (event_idx < rx_events.size()) {
        if (rx_events[event_idx].time_ps < cursor_time) {
            event_idx++;
            continue;
        }

        const auto& ev = rx_events[event_idx];
        BitState prev_state = BitState::one;
        if (event_idx > 0) {
            prev_state = rx_events[event_idx - 1].state;
        }

        const bool is_falling = (prev_state == BitState::one || prev_state == BitState::z) &&
                                (ev.state == BitState::zero);
        if (!is_falling) {
            event_idx++;
            continue;
        }

        const uint64_t t_start = ev.time_ps;
        const uint64_t t_mid_start = t_start + cfg.bit_period_ps / 2;
        const uint64_t t_stop_sample = t_start + (19 * cfg.bit_period_ps) / 2;

        if (t_stop_sample > max_time_ps) {
            break;
        }

        const auto [mid_start_state, mid_start_seq] = query_rx(t_mid_start);
        if (mid_start_state != BitState::zero) {
            // False start / glitch
            event_idx++;
            continue;
        }

        // Start bit
        DecodeAnnotation start_ann;
        start_ann.protocol = ProtocolKind::uart;
        start_ann.kind = DecodeEventKind::uart_start_bit;
        start_ann.start_time_ps = t_start;
        start_ann.end_time_ps = t_start + cfg.bit_period_ps;
        start_ann.start_sequence = ev.sequence;
        start_ann.end_sequence = mid_start_seq;
        start_ann.label = "START";
        annotations.push_back(start_ann);

        // 8 data bits (LSB first)
        uint8_t byte = 0;
        bool has_x = false;
        bool has_z = false;
        uint64_t byte_end_seq = ev.sequence;

        for (uint32_t i = 0; i < 8; ++i) {
            const uint64_t t_sample = t_start + ((2 * i + 3) * cfg.bit_period_ps) / 2;
            const auto [bit_state, bit_seq] = query_rx(t_sample);
            byte_end_seq = bit_seq;
            if (bit_state == BitState::one) {
                byte |= static_cast<uint8_t>(1u << i);
            } else if (bit_state == BitState::x) {
                has_x = true;
            } else if (bit_state == BitState::z) {
                has_z = true;
            }
        }

        if (has_x || has_z) {
            DecodeAnnotation err;
            err.protocol = ProtocolKind::uart;
            err.kind = DecodeEventKind::uart_unknown_error;
            err.start_time_ps = t_start + cfg.bit_period_ps;
            err.end_time_ps = t_start + 9 * cfg.bit_period_ps;
            err.start_sequence = start_ann.end_sequence;
            err.end_sequence = byte_end_seq;
            err.has_unknown_x = has_x;
            err.has_high_z = has_z;
            err.label = has_x ? "UART unknown X" : "UART high Z";
            annotations.push_back(err);
        }

        DecodeAnnotation data_ann;
        data_ann.protocol = ProtocolKind::uart;
        data_ann.kind = DecodeEventKind::uart_data_byte;
        data_ann.start_time_ps = t_start + cfg.bit_period_ps;
        data_ann.end_time_ps = t_start + 9 * cfg.bit_period_ps;
        data_ann.start_sequence = start_ann.end_sequence;
        data_ann.end_sequence = byte_end_seq;
        data_ann.primary_byte = byte;
        data_ann.has_unknown_x = has_x;
        data_ann.has_high_z = has_z;
        char buf[64];
        if (byte >= 0x20 && byte <= 0x7E) {
            std::snprintf(buf, sizeof(buf), "DATA 0x%02X '%c'", byte, static_cast<char>(byte));
        } else {
            std::snprintf(buf, sizeof(buf), "DATA 0x%02X", byte);
        }
        data_ann.label = buf;
        if (has_x) data_ann.label += " [X]";
        if (has_z) data_ann.label += " [Z]";
        annotations.push_back(data_ann);

        // Stop bit
        const auto [stop_state, stop_seq] = query_rx(t_stop_sample);
        DecodeAnnotation stop_ann;
        stop_ann.protocol = ProtocolKind::uart;
        stop_ann.start_time_ps = t_start + 9 * cfg.bit_period_ps;
        stop_ann.end_time_ps = t_start + 10 * cfg.bit_period_ps;
        stop_ann.start_sequence = byte_end_seq;
        stop_ann.end_sequence = stop_seq;

        if (stop_state == BitState::one || stop_state == BitState::z) {
            stop_ann.kind = DecodeEventKind::uart_stop_bit;
            stop_ann.label = "STOP";
            annotations.push_back(stop_ann);
        } else if (stop_state == BitState::zero) {
            stop_ann.kind = DecodeEventKind::uart_framing_error;
            stop_ann.label = "Framing error (stop bit 0)";
            annotations.push_back(stop_ann);
        } else {
            stop_ann.kind = DecodeEventKind::uart_unknown_error;
            stop_ann.has_unknown_x = true;
            stop_ann.label = "Stop bit unknown X";
            annotations.push_back(stop_ann);
        }

        cursor_time = t_start + (19 * cfg.bit_period_ps) / 2;
        event_idx++;
    }

    return annotations;
}

} // namespace vzlab::trace

#pragma once
#include "ipc/protocol.hpp"
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace vzlab::bench {

struct FaultPresetEntry {
    uint32_t net_id{};
    ipc::FaultKind kind{ipc::FaultKind::none};
    uint64_t bit_mask{0xFFFFFFFFFFFFFFFFULL};
};

struct PeripheralAttachment {
    std::string type;
    std::string model;
    std::string device;
    uint32_t base_address{};
    uint32_t irq_line{};
};

struct WorkspaceConfig {
    uint32_t schema_version{1};
    std::string profile{"pl"};
    uint8_t switches{0};
    uint8_t buttons{0};
    ipc::TriggerConfig trigger{};
    bool analyzer_armed{false};
    bool analyzer_freerun{false};
    uint64_t channel_mask{0xFFFFFFFFFFFFFFFFULL};
    uint64_t view_start_ps{0};
    uint64_t view_end_ps{100'000'000ULL};
    uint32_t pyramid_lod{0};
    uint32_t active_decoder{0};
    uint32_t uart_baud{115200};
    uint32_t uart_rx_net{4};
    std::vector<PeripheralAttachment> peripherals{};
    std::vector<FaultPresetEntry> faults{};
};

inline constexpr std::string_view trigger_kind_name(ipc::TriggerKind k) noexcept {
    switch (k) {
    case ipc::TriggerKind::none: return "none";
    case ipc::TriggerKind::rising_edge: return "rising_edge";
    case ipc::TriggerKind::falling_edge: return "falling_edge";
    case ipc::TriggerKind::any_edge: return "any_edge";
    case ipc::TriggerKind::value_eq: return "value_eq";
    case ipc::TriggerKind::has_unknown_x: return "has_unknown_x";
    case ipc::TriggerKind::has_high_z: return "has_high_z";
    }
    return "none";
}

inline std::optional<ipc::TriggerKind> parse_trigger_kind_str(std::string_view s) noexcept {
    if (s == "none") return ipc::TriggerKind::none;
    if (s == "rising_edge" || s == "rising") return ipc::TriggerKind::rising_edge;
    if (s == "falling_edge" || s == "falling") return ipc::TriggerKind::falling_edge;
    if (s == "any_edge" || s == "edge") return ipc::TriggerKind::any_edge;
    if (s == "value_eq" || s == "value" || s == "equal") return ipc::TriggerKind::value_eq;
    if (s == "has_unknown_x" || s == "has_x" || s == "unknown_x" || s == "x") return ipc::TriggerKind::has_unknown_x;
    if (s == "has_high_z" || s == "has_z" || s == "high_z" || s == "z") return ipc::TriggerKind::has_high_z;
    return std::nullopt;
}

inline std::optional<ipc::FaultKind> parse_fault_kind_str(std::string_view s) noexcept {
    if (s == "none") return ipc::FaultKind::none;
    if (s == "stuck_0" || s == "stuck0") return ipc::FaultKind::stuck_0;
    if (s == "stuck_1" || s == "stuck1") return ipc::FaultKind::stuck_1;
    if (s == "force_x" || s == "x") return ipc::FaultKind::force_x;
    if (s == "open_z" || s == "z") return ipc::FaultKind::open_z;
    if (s == "invert") return ipc::FaultKind::invert;
    return std::nullopt;
}

namespace detail {
inline void quote_json_string(std::ostream& os, std::string_view s) {
    os << '"';
    for (char c : s) {
        if (c == '"') os << "\\\"";
        else if (c == '\\') os << "\\\\";
        else if (c == '\b') os << "\\b";
        else if (c == '\f') os << "\\f";
        else if (c == '\n') os << "\\n";
        else if (c == '\r') os << "\\r";
        else if (c == '\t') os << "\\t";
        else if (static_cast<unsigned char>(c) < 0x20) {
            constexpr char hex[] = "0123456789ABCDEF";
            os << "\\u00" << hex[(c >> 4) & 0xF] << hex[c & 0xF];
        } else {
            os << c;
        }
    }
    os << '"';
}

struct JsonValue {
    enum Type { Null, Bool, Number, String, Array, Object } type{Null};
    bool bool_val{false};
    uint64_t uint_val{0};
    int64_t int_val{0};
    std::string str_val;
    std::vector<JsonValue> arr_val;
    std::vector<std::pair<std::string, JsonValue>> obj_val;

    const JsonValue* find(std::string_view key) const {
        if (type != Object) return nullptr;
        for (const auto& [k, v] : obj_val) {
            if (k == key) return &v;
        }
        return nullptr;
    }
};

class JsonParser {
public:
    explicit JsonParser(std::string_view src) : src_(src) {}

    bool parse(JsonValue& root, std::string& err) {
        skip_ws();
        if (!parse_value(root, err)) return false;
        skip_ws();
        if (pos_ < src_.size()) {
            err = "unexpected trailing character at index " + std::to_string(pos_);
            return false;
        }
        return true;
    }

private:
    void skip_ws() {
        while (pos_ < src_.size() && (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\n' || src_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool parse_value(JsonValue& val, std::string& err) {
        skip_ws();
        if (pos_ >= src_.size()) {
            err = "unexpected end of input";
            return false;
        }
        char c = src_[pos_];
        if (c == '{') return parse_object(val, err);
        if (c == '[') return parse_array(val, err);
        if (c == '"') return parse_string(val, err);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(val, err);
        if (c == 't' || c == 'f') return parse_bool(val, err);
        if (c == 'n') return parse_null(val, err);
        err = std::string("unexpected character '") + c + "' at index " + std::to_string(pos_);
        return false;
    }

    bool parse_object(JsonValue& val, std::string& err) {
        ++pos_; // consume '{'
        val.type = JsonValue::Object;
        val.obj_val.clear();
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        for (;;) {
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                err = "expected string key in object at index " + std::to_string(pos_);
                return false;
            }
            JsonValue key_val;
            if (!parse_string(key_val, err)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                err = "expected ':' after object key at index " + std::to_string(pos_);
                return false;
            }
            ++pos_; // consume ':'
            JsonValue field_val;
            if (!parse_value(field_val, err)) return false;
            val.obj_val.emplace_back(std::move(key_val.str_val), std::move(field_val));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (pos_ >= src_.size() || src_[pos_] != ',') {
                err = "expected ',' or '}' in object at index " + std::to_string(pos_);
                return false;
            }
            ++pos_; // consume ','
        }
    }

    bool parse_array(JsonValue& val, std::string& err) {
        ++pos_; // consume '['
        val.type = JsonValue::Array;
        val.arr_val.clear();
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        for (;;) {
            JsonValue elem;
            if (!parse_value(elem, err)) return false;
            val.arr_val.push_back(std::move(elem));
            skip_ws();
            if (pos_ < src_.size() && src_[pos_] == ']') {
                ++pos_;
                return true;
            }
            if (pos_ >= src_.size() || src_[pos_] != ',') {
                err = "expected ',' or ']' in array at index " + std::to_string(pos_);
                return false;
            }
            ++pos_; // consume ','
        }
    }

    bool parse_string(JsonValue& val, std::string& err) {
        ++pos_; // consume '"'
        val.type = JsonValue::String;
        val.str_val.clear();
        while (pos_ < src_.size()) {
            char c = src_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err = "unterminated escape sequence in string";
                    return false;
                }
                char esc = src_[pos_++];
                switch (esc) {
                case '"': val.str_val += '"'; break;
                case '\\': val.str_val += '\\'; break;
                case '/': val.str_val += '/'; break;
                case 'b': val.str_val += '\b'; break;
                case 'f': val.str_val += '\f'; break;
                case 'n': val.str_val += '\n'; break;
                case 'r': val.str_val += '\r'; break;
                case 't': val.str_val += '\t'; break;
                case 'u': {
                    if (pos_ + 4 > src_.size()) {
                        err = "incomplete unicode escape in string";
                        return false;
                    }
                    val.str_val += '?';
                    pos_ += 4;
                    break;
                }
                default:
                    val.str_val += esc;
                    break;
                }
            } else {
                val.str_val += c;
            }
        }
        err = "unterminated string";
        return false;
    }

    bool parse_number(JsonValue& val, std::string& err) {
        size_t start = pos_;
        bool negative = false;
        if (src_[pos_] == '-') {
            negative = true;
            ++pos_;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            err = "malformed number at index " + std::to_string(start);
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
        std::string_view num_str = src_.substr(start, pos_ - start);
        val.type = JsonValue::Number;
        if (negative) {
            int64_t n = 0;
            auto res = std::from_chars(num_str.data(), num_str.data() + num_str.size(), n);
            if (res.ec != std::errc{}) {
                err = "number overflow: " + std::string(num_str);
                return false;
            }
            val.int_val = n;
            val.uint_val = static_cast<uint64_t>(n);
        } else {
            uint64_t u = 0;
            auto res = std::from_chars(num_str.data(), num_str.data() + num_str.size(), u);
            if (res.ec != std::errc{}) {
                err = "number overflow: " + std::string(num_str);
                return false;
            }
            val.uint_val = u;
            val.int_val = static_cast<int64_t>(u);
        }
        return true;
    }

    bool parse_bool(JsonValue& val, std::string& err) {
        if (src_.substr(pos_, 4) == "true") {
            pos_ += 4;
            val.type = JsonValue::Bool;
            val.bool_val = true;
            val.uint_val = 1;
            return true;
        }
        if (src_.substr(pos_, 5) == "false") {
            pos_ += 5;
            val.type = JsonValue::Bool;
            val.bool_val = false;
            val.uint_val = 0;
            return true;
        }
        err = "invalid boolean literal at index " + std::to_string(pos_);
        return false;
    }

    bool parse_null(JsonValue& val, std::string& err) {
        if (src_.substr(pos_, 4) == "null") {
            pos_ += 4;
            val.type = JsonValue::Null;
            return true;
        }
        err = "invalid null literal at index " + std::to_string(pos_);
        return false;
    }

    std::string_view src_;
    size_t pos_{0};
};

inline bool parse_u64_mask(const JsonValue& v, uint64_t& out) {
    if (v.type == JsonValue::Number) {
        out = v.uint_val;
        return true;
    }
    if (v.type == JsonValue::String && !v.str_val.empty()) {
        std::string_view sv = v.str_val;
        int base = 10;
        if (sv.starts_with("0x") || sv.starts_with("0X")) {
            sv.remove_prefix(2);
            base = 16;
        }
        if (sv.empty()) return false;
        uint64_t parsed = 0;
        const auto res = std::from_chars(sv.data(), sv.data() + sv.size(), parsed, base);
        if (res.ec == std::errc{} && res.ptr == sv.data() + sv.size()) {
            out = parsed;
            return true;
        }
    }
    return false;
}
} // namespace detail

inline std::string serialize_workspace_json(const WorkspaceConfig& cfg) {
    std::ostringstream os;
    os << "{\n";
    os << "  \"schema_version\": " << cfg.schema_version << ",\n";
    os << "  \"profile\": "; detail::quote_json_string(os, cfg.profile); os << ",\n";
    os << "  \"switches\": " << static_cast<uint32_t>(cfg.switches) << ",\n";
    os << "  \"buttons\": " << static_cast<uint32_t>(cfg.buttons) << ",\n";
    os << "  \"trigger\": {\n";
    os << "    \"kind\": "; detail::quote_json_string(os, trigger_kind_name(cfg.trigger.kind)); os << ",\n";
    os << "    \"net_id\": " << cfg.trigger.net_id << ",\n";
    os << "    \"mask\": " << cfg.trigger.mask << ",\n";
    os << "    \"expected\": " << cfg.trigger.expected << ",\n";
    os << "    \"qual_enabled\": " << (cfg.trigger.qual_enabled ? "true" : "false") << ",\n";
    os << "    \"qual_net_id\": " << cfg.trigger.qual_net_id << ",\n";
    os << "    \"qual_mask\": " << cfg.trigger.qual_mask << ",\n";
    os << "    \"qual_expected\": " << cfg.trigger.qual_expected << ",\n";
    os << "    \"post_trigger_limit\": " << cfg.trigger.post_trigger_limit << ",\n";
    os << "    \"channel_mask\": " << cfg.trigger.channel_mask << ",\n";
    os << "    \"pause_on_trigger\": " << (cfg.trigger.pause_on_trigger ? "true" : "false") << "\n";
    os << "  },\n";
    os << "  \"analyzer_armed\": " << (cfg.analyzer_armed ? "true" : "false") << ",\n";
    os << "  \"analyzer_freerun\": " << (cfg.analyzer_freerun ? "true" : "false") << ",\n";
    os << "  \"channel_mask\": " << cfg.channel_mask << ",\n";
    os << "  \"view_start_ps\": " << cfg.view_start_ps << ",\n";
    os << "  \"view_end_ps\": " << cfg.view_end_ps << ",\n";
    os << "  \"pyramid_lod\": " << cfg.pyramid_lod << ",\n";
    os << "  \"active_decoder\": " << cfg.active_decoder << ",\n";
    os << "  \"uart_baud\": " << cfg.uart_baud << ",\n";
    os << "  \"uart_rx_net\": " << cfg.uart_rx_net << ",\n";
    os << "  \"peripherals\": [";
    if (!cfg.peripherals.empty()) {
        os << "\n";
        for (size_t i = 0; i < cfg.peripherals.size(); ++i) {
            const auto& p = cfg.peripherals[i];
            os << "    {\n";
            os << "      \"type\": "; detail::quote_json_string(os, p.type); os << ",\n";
            os << "      \"model\": "; detail::quote_json_string(os, p.model); os << ",\n";
            os << "      \"device\": "; detail::quote_json_string(os, p.device); os << ",\n";
            os << "      \"base_address\": " << p.base_address << ",\n";
            os << "      \"irq_line\": " << p.irq_line << "\n";
            os << "    }" << (i + 1 < cfg.peripherals.size() ? ",\n" : "\n");
        }
        os << "  ";
    }
    os << "],\n";
    os << "  \"faults\": [";
    if (!cfg.faults.empty()) {
        os << "\n";
        for (size_t i = 0; i < cfg.faults.size(); ++i) {
            const auto& f = cfg.faults[i];
            os << "    {\n";
            os << "      \"net_id\": " << f.net_id << ",\n";
            os << "      \"kind\": "; detail::quote_json_string(os, ipc::fault_kind_name(f.kind)); os << ",\n";
            os << "      \"bit_mask\": " << f.bit_mask << "\n";
            os << "    }" << (i + 1 < cfg.faults.size() ? ",\n" : "\n");
        }
        os << "  ";
    }
    os << "]\n";
    os << "}\n";
    return os.str();
}

inline bool parse_workspace_json(std::string_view json, WorkspaceConfig& cfg, std::string& error) {
    detail::JsonParser parser(json);
    detail::JsonValue root;
    if (!parser.parse(root, error)) return false;
    if (root.type != detail::JsonValue::Object) {
        error = "root JSON entity must be an object";
        return false;
    }

    const auto* schema_val = root.find("schema_version");
    if (!schema_val || schema_val->type != detail::JsonValue::Number) {
        error = "missing or invalid schema_version";
        return false;
    }
    if (schema_val->uint_val != 1) {
        error = "unsupported schema_version: " + std::to_string(schema_val->uint_val);
        return false;
    }
    cfg.schema_version = static_cast<uint32_t>(schema_val->uint_val);

    if (const auto* v = root.find("profile")) {
        if (v->type == detail::JsonValue::String) cfg.profile = v->str_val;
    }
    if (const auto* v = root.find("switches")) {
        if (v->type == detail::JsonValue::Number) cfg.switches = static_cast<uint8_t>(v->uint_val);
    }
    if (const auto* v = root.find("buttons")) {
        if (v->type == detail::JsonValue::Number) cfg.buttons = static_cast<uint8_t>(v->uint_val);
    }
    if (const auto* trig_val = root.find("trigger")) {
        if (trig_val->type == detail::JsonValue::Object) {
            if (const auto* v = trig_val->find("kind")) {
                if (v->type == detail::JsonValue::String) {
                    auto pk = parse_trigger_kind_str(v->str_val);
                    if (!pk) {
                        error = "unknown trigger kind: " + v->str_val;
                        return false;
                    }
                    cfg.trigger.kind = *pk;
                } else if (v->type == detail::JsonValue::Number) {
                    if (v->uint_val > 6) {
                        error = "out-of-range trigger kind number";
                        return false;
                    }
                    cfg.trigger.kind = static_cast<ipc::TriggerKind>(v->uint_val);
                }
            }
            if (const auto* v = trig_val->find("net_id")) {
                if (v->type == detail::JsonValue::Number) {
                    if (v->uint_val >= ipc::analyzer_max_nets) {
                        error = "out-of-range net ID in trigger";
                        return false;
                    }
                    cfg.trigger.net_id = static_cast<uint32_t>(v->uint_val);
                }
            }
            if (const auto* v = trig_val->find("mask")) {
                if (v->type == detail::JsonValue::Number) cfg.trigger.mask = v->uint_val;
            }
            if (const auto* v = trig_val->find("expected")) {
                if (v->type == detail::JsonValue::Number) cfg.trigger.expected = v->uint_val;
            }
            if (const auto* v = trig_val->find("qual_enabled")) {
                cfg.trigger.qual_enabled = (v->type == detail::JsonValue::Bool) ? (v->bool_val ? 1 : 0) : static_cast<uint32_t>(v->uint_val);
            }
            if (const auto* v = trig_val->find("qual_net_id")) {
                if (v->type == detail::JsonValue::Number) {
                    if (v->uint_val >= ipc::analyzer_max_nets) {
                        error = "out-of-range qual_net_id in trigger";
                        return false;
                    }
                    cfg.trigger.qual_net_id = static_cast<uint32_t>(v->uint_val);
                }
            }
            if (const auto* v = trig_val->find("qual_mask")) {
                if (v->type == detail::JsonValue::Number) cfg.trigger.qual_mask = v->uint_val;
            }
            if (const auto* v = trig_val->find("qual_expected")) {
                if (v->type == detail::JsonValue::Number) cfg.trigger.qual_expected = v->uint_val;
            }
            if (const auto* v = trig_val->find("post_trigger_limit")) {
                if (v->type == detail::JsonValue::Number) cfg.trigger.post_trigger_limit = static_cast<uint32_t>(v->uint_val);
            }
            if (const auto* v = trig_val->find("channel_mask")) {
                detail::parse_u64_mask(*v, cfg.trigger.channel_mask);
            }
            if (const auto* v = trig_val->find("pause_on_trigger")) {
                cfg.trigger.pause_on_trigger = (v->type == detail::JsonValue::Bool) ? (v->bool_val ? 1 : 0) : static_cast<uint32_t>(v->uint_val);
            }
        }
    }
    if (const auto* v = root.find("analyzer_armed")) {
        cfg.analyzer_armed = (v->type == detail::JsonValue::Bool) ? v->bool_val : (v->uint_val != 0);
    }
    if (const auto* v = root.find("analyzer_freerun")) {
        cfg.analyzer_freerun = (v->type == detail::JsonValue::Bool) ? v->bool_val : (v->uint_val != 0);
    }
    if (const auto* v = root.find("channel_mask")) {
        detail::parse_u64_mask(*v, cfg.channel_mask);
    }
    if (const auto* v = root.find("view_start_ps")) {
        if (v->type == detail::JsonValue::Number) cfg.view_start_ps = v->uint_val;
    }
    if (const auto* v = root.find("view_end_ps")) {
        if (v->type == detail::JsonValue::Number) cfg.view_end_ps = v->uint_val;
    }
    if (const auto* v = root.find("pyramid_lod")) {
        if (v->type == detail::JsonValue::Number) cfg.pyramid_lod = static_cast<uint32_t>(v->uint_val);
    }
    if (const auto* v = root.find("active_decoder")) {
        if (v->type == detail::JsonValue::Number) cfg.active_decoder = static_cast<uint32_t>(v->uint_val);
    }
    if (const auto* v = root.find("uart_baud")) {
        if (v->type == detail::JsonValue::Number) cfg.uart_baud = static_cast<uint32_t>(v->uint_val);
    }
    if (const auto* v = root.find("uart_rx_net")) {
        if (v->type == detail::JsonValue::Number) {
            if (v->uint_val >= ipc::analyzer_max_nets) {
                error = "out-of-range uart_rx_net";
                return false;
            }
            cfg.uart_rx_net = static_cast<uint32_t>(v->uint_val);
        }
    }

    if (const auto* periph_arr = root.find("peripherals")) {
        if (periph_arr->type != detail::JsonValue::Array) {
            error = "peripherals must be an array";
            return false;
        }
        cfg.peripherals.clear();
        for (const auto& elem : periph_arr->arr_val) {
            if (elem.type != detail::JsonValue::Object) {
                error = "peripherals array elements must be objects";
                return false;
            }
            PeripheralAttachment pa{};
            if (const auto* v = elem.find("type")) if (v->type == detail::JsonValue::String) pa.type = v->str_val;
            if (const auto* v = elem.find("model")) if (v->type == detail::JsonValue::String) pa.model = v->str_val;
            if (const auto* v = elem.find("device")) if (v->type == detail::JsonValue::String) pa.device = v->str_val;
            if (const auto* v = elem.find("base_address")) if (v->type == detail::JsonValue::Number) pa.base_address = static_cast<uint32_t>(v->uint_val);
            if (const auto* v = elem.find("irq_line")) if (v->type == detail::JsonValue::Number) pa.irq_line = static_cast<uint32_t>(v->uint_val);
            cfg.peripherals.push_back(std::move(pa));
        }
    }

    if (const auto* fault_arr = root.find("faults")) {
        if (fault_arr->type != detail::JsonValue::Array) {
            error = "faults must be an array";
            return false;
        }
        cfg.faults.clear();
        for (const auto& elem : fault_arr->arr_val) {
            if (elem.type != detail::JsonValue::Object) {
                error = "faults array elements must be objects";
                return false;
            }
            FaultPresetEntry fe{};
                if (const auto* v = elem.find("net_id")) {
                    if (v->type == detail::JsonValue::Number) {
                        if (v->uint_val >= ipc::analyzer_max_nets) {
                            error = "out-of-range net ID in fault config: " + std::to_string(v->uint_val);
                            return false;
                        }
                        fe.net_id = static_cast<uint32_t>(v->uint_val);
                    } else {
                        error = "net_id must be a number in fault entry";
                        return false;
                    }
                } else {
                    error = "missing net_id in fault entry";
                    return false;
                }
                if (const auto* v = elem.find("kind")) {
                    if (v->type == detail::JsonValue::String) {
                        auto fk = parse_fault_kind_str(v->str_val);
                        if (!fk) {
                            error = "unknown fault kind: " + v->str_val;
                            return false;
                        }
                        fe.kind = *fk;
                    } else if (v->type == detail::JsonValue::Number) {
                        if (v->uint_val > 5) {
                            error = "unknown fault kind number: " + std::to_string(v->uint_val);
                            return false;
                        }
                        fe.kind = static_cast<ipc::FaultKind>(v->uint_val);
                    } else {
                        error = "invalid fault kind field";
                        return false;
                    }
                } else {
                    error = "missing fault kind in fault entry";
                    return false;
                }
                if (const auto* v = elem.find("bit_mask")) {
                    if (v->type == detail::JsonValue::Number) {
                        fe.bit_mask = v->uint_val;
                    }
                }
                cfg.faults.push_back(fe);
            }
        }

        return true;
    }

inline bool save_workspace_file(const std::filesystem::path& path, const WorkspaceConfig& cfg, std::string& error) {
    try {
        const auto parent = path.parent_path();
        if (!parent.empty()) std::filesystem::create_directories(parent);
        const std::filesystem::path tmp_path = path.string() + ".tmp";
        {
            std::ofstream out(tmp_path, std::ios::out | std::ios::trunc);
            if (!out) {
                error = "failed to create temporary workspace file: " + tmp_path.string();
                return false;
            }
            out << serialize_workspace_json(cfg);
            out.flush();
            if (!out) {
                error = "failed to write workspace data to: " + tmp_path.string();
                return false;
            }
        }
        std::error_code ec;
        std::filesystem::rename(tmp_path, path, ec);
        if (ec) {
            error = "atomic rename failed: " + ec.message();
            std::filesystem::remove(tmp_path, ec);
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

inline bool load_workspace_file(const std::filesystem::path& path, WorkspaceConfig& cfg, std::string& error) {
    try {
        if (!std::filesystem::exists(path)) {
            error = "workspace file does not exist: " + path.string();
            return false;
        }
        std::ifstream in(path, std::ios::in | std::ios::binary);
        if (!in) {
            error = "cannot open workspace file: " + path.string();
            return false;
        }
        std::ostringstream ss;
        ss << in.rdbuf();
        return parse_workspace_json(ss.str(), cfg, error);
    } catch (const std::exception& e) {
        error = e.what();
        return false;
    }
}

} // namespace vzlab::bench

#pragma once

#include "bench/workspace.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace vzlab::bench::d3d {

inline constexpr std::size_t kMaxWorkspace3dBytes = 1024u * 1024u;

inline constexpr float kCamTargetMinMm = -500.0f;
inline constexpr float kCamTargetMaxMm = 500.0f;
inline constexpr float kCamYawMinDeg = -3600.0f;
inline constexpr float kCamYawMaxDeg = 3600.0f;
inline constexpr float kCamPitchMinDeg = 5.0f;
inline constexpr float kCamPitchMaxDeg = 90.0f;
inline constexpr float kCamDistanceMinMm = 30.0f;
inline constexpr float kCamDistanceMaxMm = 2000.0f;
inline constexpr float kCamFovMinDeg = 10.0f;
inline constexpr float kCamFovMaxDeg = 90.0f;
inline constexpr int kCamPresetMin = 0;
inline constexpr int kCamPresetMax = 4;

struct Camera3dState {
    float target_x_mm{0.0f};
    float target_y_mm{2.0f};
    float target_z_mm{0.0f};
    float yaw_deg{0.0f};
    float pitch_deg{90.0f};
    float distance_mm{620.0f};
    float fov_deg{14.0f};
    bool ortho_mode{false};
    int preset{0};
};

struct Layout3dState {
    bool bottom_open{true};
    bool right_open{true};
    bool full_bleed{true};
    float bottom_px{286.0f};
    float right_px{360.0f};
    int theme_id{0};
    int lighting_rig{0};
    bool show_pin_overlays{true};
    bool show_labels{false};
    // Appended last so positional aggregate initialisers stay valid.
    int workspace_mode{0};
    bool vga_popped_out{false};
    bool deck_open{true};
};

struct PmodCards3dState {
    int oled_port{-1};
    int acl_port{-1};
    float acl_pitch_deg{0.0f};
    float acl_roll_deg{0.0f};
    float acl_yaw_deg{0.0f};
    bool acl_free_fall{false};
    bool acl_vibration{false};
    float acl_vib_amp_g{0.25f};
    float acl_vib_freq_hz{12.0f};
    int ssd_port{-1};
    int ssd_dual_port{-1};
};

struct Workspace3dConfig {
    bench::WorkspaceConfig base{};
    bool has_3d_state{false};
    bool has_acl_oled_ports{false};
    bool has_ssd_port{false};
    Camera3dState camera{};
    Layout3dState layout{};
    std::vector<uint32_t> probed_pmod_nets{};
    PmodCards3dState pmod_cards{};
};

namespace detail_ws3d {

struct Json3dVal {
    enum Type { Null, Bool, Int, Uint, Float, String, Array, Object } type{Null};
    bool bool_val{false};
    int64_t int_val{0};
    uint64_t uint_val{0};
    double float_val{0.0};
    std::string str_val;
    std::vector<Json3dVal> arr_val;
    std::vector<std::pair<std::string, Json3dVal>> obj_val;

    const Json3dVal* find(std::string_view key) const noexcept {
        if (type != Object) {
            return nullptr;
        }
        for (const auto& [k, v] : obj_val) {
            if (k == key) {
                return &v;
            }
        }
        return nullptr;
    }

    bool as_double(double& out) const noexcept {
        if (type == Int) {
            out = static_cast<double>(int_val);
            return std::isfinite(out);
        }
        if (type == Uint) {
            out = static_cast<double>(uint_val);
            return std::isfinite(out);
        }
        if (type == Float) {
            if (!std::isfinite(float_val)) {
                return false;
            }
            out = float_val;
            return true;
        }
        return false;
    }

    bool as_int64(int64_t& out) const noexcept {
        if (type == Int) {
            out = int_val;
            return true;
        }
        return false;
    }
};

class Json3dParser {
public:
    explicit Json3dParser(std::string_view src) : src_(src) {}

    bool parse(Json3dVal& root, std::string& err,
               std::size_t& bench3d_pair_begin,
               std::size_t& bench3d_pair_end,
               bool& found_bench3d) {
        found_bench3d = false;
        bench3d_pair_begin = 0u;
        bench3d_pair_end = 0u;
        skip_ws();
        if (!parse_value(root, err, 0)) {
            return false;
        }
        skip_ws();
        if (pos_ < src_.size()) {
            err = "unexpected trailing character at index " + std::to_string(pos_);
            return false;
        }
        found_bench3d = found_bench3d_;
        bench3d_pair_begin = bench3d_begin_;
        bench3d_pair_end = bench3d_end_;
        return true;
    }

private:
    void skip_ws() noexcept {
        while (pos_ < src_.size() &&
               (src_[pos_] == ' ' || src_[pos_] == '\t' || src_[pos_] == '\n' || src_[pos_] == '\r')) {
            ++pos_;
        }
    }

    bool parse_value(Json3dVal& val, std::string& err, int depth) {
        if (depth > 32) {
            err = "JSON nesting depth exceeded";
            return false;
        }
        skip_ws();
        if (pos_ >= src_.size()) {
            err = "unexpected end of JSON input";
            return false;
        }
        const char c = src_[pos_];
        if (c == '{') return parse_object(val, err, depth + 1);
        if (c == '[') return parse_array(val, err, depth + 1);
        if (c == '"') return parse_string(val, err);
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number(val, err);
        if (c == 't' || c == 'f') return parse_bool(val, err);
        if (c == 'n') return parse_null(val, err);
        err = std::string("unexpected JSON character '") + c + "' at index " + std::to_string(pos_);
        return false;
    }

    bool parse_object(Json3dVal& val, std::string& err, int depth) {
        ++pos_; // '{'
        val.type = Json3dVal::Object;
        val.obj_val.clear();
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == '}') {
            ++pos_;
            return true;
        }
        std::size_t prev_comma_pos = std::string_view::npos;
        for (;;) {
            skip_ws();
            const std::size_t pair_start = pos_;
            if (pos_ >= src_.size() || src_[pos_] != '"') {
                err = "expected string key in object at index " + std::to_string(pos_);
                return false;
            }
            Json3dVal key_val;
            if (!parse_string(key_val, err)) return false;
            skip_ws();
            if (pos_ >= src_.size() || src_[pos_] != ':') {
                err = "expected ':' after key at index " + std::to_string(pos_);
                return false;
            }
            ++pos_; // ':'
            Json3dVal field_val;
            if (!parse_value(field_val, err, depth)) return false;
            const std::size_t pair_end = pos_;

            skip_ws();
            const bool has_next = (pos_ < src_.size() && src_[pos_] == ',');
            const std::size_t comma_after = has_next ? pos_ : std::string_view::npos;

            if (depth == 1 && key_val.str_val == "bench3d") {
                if (found_bench3d_) {
                    err = "duplicate root \"bench3d\" key at index " + std::to_string(pair_start);
                    return false;
                }
                found_bench3d_ = true;
                if (prev_comma_pos != std::string_view::npos) {
                    bench3d_begin_ = prev_comma_pos;
                    bench3d_end_ = pair_end;
                } else if (comma_after != std::string_view::npos) {
                    bench3d_begin_ = pair_start;
                    bench3d_end_ = comma_after + 1u;
                } else {
                    bench3d_begin_ = pair_start;
                    bench3d_end_ = pair_end;
                }
            }

            val.obj_val.emplace_back(std::move(key_val.str_val), std::move(field_val));
            if (pos_ < src_.size() && src_[pos_] == '}') {
                ++pos_;
                return true;
            }
            if (!has_next) {
                err = "expected ',' or '}' in object at index " + std::to_string(pos_);
                return false;
            }
            prev_comma_pos = pos_;
            ++pos_; // ','
        }
    }

    bool parse_array(Json3dVal& val, std::string& err, int depth) {
        ++pos_; // '['
        val.type = Json3dVal::Array;
        val.arr_val.clear();
        skip_ws();
        if (pos_ < src_.size() && src_[pos_] == ']') {
            ++pos_;
            return true;
        }
        for (;;) {
            Json3dVal elem;
            if (!parse_value(elem, err, depth)) return false;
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
            ++pos_; // ','
        }
    }

    static bool parse_hex4(std::string_view sv, uint16_t& out) noexcept {
        if (sv.size() != 4u) {
            return false;
        }
        uint16_t acc = 0u;
        for (char hc : sv) {
            uint16_t nibble = 0u;
            if (hc >= '0' && hc <= '9') {
                nibble = static_cast<uint16_t>(hc - '0');
            } else if (hc >= 'a' && hc <= 'f') {
                nibble = static_cast<uint16_t>(10 + (hc - 'a'));
            } else if (hc >= 'A' && hc <= 'F') {
                nibble = static_cast<uint16_t>(10 + (hc - 'A'));
            } else {
                return false;
            }
            acc = static_cast<uint16_t>((acc << 4u) | nibble);
        }
        out = acc;
        return true;
    }

    static void append_utf8(std::string& dst, uint32_t cp) {
        if (cp <= 0x7Fu) {
            dst.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFu) {
            dst.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
            dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else if (cp <= 0xFFFFu) {
            dst.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
            dst.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
            dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        } else {
            dst.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
            dst.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
            dst.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
            dst.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
        }
    }

    bool parse_string(Json3dVal& val, std::string& err) {
        ++pos_; // '"'
        val.type = Json3dVal::String;
        val.str_val.clear();
        while (pos_ < src_.size()) {
            const char c = src_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20u) {
                err = "unescaped control character in JSON string";
                return false;
            }
            if (c == '\\') {
                if (pos_ >= src_.size()) {
                    err = "unterminated escape in JSON string";
                    return false;
                }
                const char esc = src_[pos_++];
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
                    if (pos_ + 4u > src_.size()) {
                        err = "incomplete unicode escape in JSON string";
                        return false;
                    }
                    uint16_t code = 0u;
                    if (!parse_hex4(src_.substr(pos_, 4u), code)) {
                        err = "invalid hex digits in unicode escape";
                        return false;
                    }
                    pos_ += 4u;
                    if (code >= 0xD800u && code <= 0xDBFFu) {
                        if (pos_ + 6u > src_.size() || src_[pos_] != '\\' || src_[pos_ + 1u] != 'u') {
                            err = "unpaired high surrogate in JSON string";
                            return false;
                        }
                        uint16_t low = 0u;
                        if (!parse_hex4(src_.substr(pos_ + 2u, 4u), low) ||
                            low < 0xDC00u || low > 0xDFFFu) {
                            err = "invalid low surrogate in JSON string";
                            return false;
                        }
                        pos_ += 6u;
                        const uint32_t cp =
                            0x10000u +
                            ((static_cast<uint32_t>(code - 0xD800u) << 10u) |
                             static_cast<uint32_t>(low - 0xDC00u));
                        append_utf8(val.str_val, cp);
                    } else if (code >= 0xDC00u && code <= 0xDFFFu) {
                        err = "unpaired low surrogate in JSON string";
                        return false;
                    } else {
                        append_utf8(val.str_val, static_cast<uint32_t>(code));
                    }
                    break;
                }
                default:
                    err = "invalid escape sequence in JSON string";
                    return false;
                }
            } else {
                val.str_val += c;
            }
        }
        err = "unterminated JSON string";
        return false;
    }

    bool parse_number(Json3dVal& val, std::string& err) {
        const std::size_t start = pos_;
        if (src_[pos_] == '-') {
            ++pos_;
        }
        if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            err = "malformed JSON number at index " + std::to_string(start);
            return false;
        }
        while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
            ++pos_;
        }
        bool is_float = false;
        if (pos_ < src_.size() && src_[pos_] == '.') {
            is_float = true;
            ++pos_;
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "malformed fractional number at index " + std::to_string(start);
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        if (pos_ < src_.size() && (src_[pos_] == 'e' || src_[pos_] == 'E')) {
            is_float = true;
            ++pos_;
            if (pos_ < src_.size() && (src_[pos_] == '+' || src_[pos_] == '-')) {
                ++pos_;
            }
            if (pos_ >= src_.size() || !std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                err = "malformed exponent in number at index " + std::to_string(start);
                return false;
            }
            while (pos_ < src_.size() && std::isdigit(static_cast<unsigned char>(src_[pos_]))) {
                ++pos_;
            }
        }
        const std::string_view token = src_.substr(start, pos_ - start);
        if (!is_float) {
            int64_t iv = 0;
            const auto res = std::from_chars(token.data(), token.data() + token.size(), iv);
            if (res.ec == std::errc{} && res.ptr == token.data() + token.size()) {
                val.type = Json3dVal::Int;
                val.int_val = iv;
                val.float_val = static_cast<double>(iv);
                return true;
            }
            // Preserve unsigned integers > INT64_MAX as Uint (e.g. 64-bit masks in base config)
            // without wrapping to negative int64_t; as_int64() rejects Uint cleanly.
            if (!token.empty() && token[0] != '-') {
                uint64_t uv = 0u;
                const auto ures = std::from_chars(token.data(), token.data() + token.size(), uv);
                if (ures.ec == std::errc{} && ures.ptr == token.data() + token.size()) {
                    val.type = Json3dVal::Uint;
                    val.uint_val = uv;
                    val.float_val = static_cast<double>(uv);
                    return true;
                }
            }
        }
        std::string buf(token);
        char* end = nullptr;
        const double dv = std::strtod(buf.c_str(), &end);
        if (end != buf.c_str() + buf.size() || !std::isfinite(dv)) {
            err = "non-finite or out-of-range JSON number: " + buf;
            return false;
        }
        val.type = Json3dVal::Float;
        val.float_val = dv;
        return true;
    }

    bool parse_bool(Json3dVal& val, std::string& err) {
        if (src_.substr(pos_, 4u) == "true") {
            pos_ += 4u;
            val.type = Json3dVal::Bool;
            val.bool_val = true;
            return true;
        }
        if (src_.substr(pos_, 5u) == "false") {
            pos_ += 5u;
            val.type = Json3dVal::Bool;
            val.bool_val = false;
            return true;
        }
        err = "invalid JSON boolean at index " + std::to_string(pos_);
        return false;
    }

    bool parse_null(Json3dVal& val, std::string& err) {
        if (src_.substr(pos_, 4u) == "null") {
            pos_ += 4u;
            val.type = Json3dVal::Null;
            return true;
        }
        err = "invalid JSON null at index " + std::to_string(pos_);
        return false;
    }

    std::string_view src_;
    std::size_t pos_{0u};
    bool found_bench3d_{false};
    std::size_t bench3d_begin_{0u};
    std::size_t bench3d_end_{0u};
};

inline int64_t clamp_round_milli(float v, float lo, float hi) noexcept {
    const float safe = std::isfinite(v) ? std::clamp(v, lo, hi) : std::clamp(0.0f, lo, hi);
    return static_cast<int64_t>(std::llround(static_cast<double>(safe) * 1000.0));
}

inline bool read_scaled_float(
    const Json3dVal& obj,
    std::string_view milli_key,
    std::string_view float_key,
    double lo,
    double hi,
    float& out,
    std::string& err) {
    if (const auto* mv = obj.find(milli_key)) {
        double d = 0.0;
        if (!mv->as_double(d)) {
            err = "invalid numeric field: " + std::string(milli_key);
            return false;
        }
        const double scaled = d * 1e-3;
        if (!std::isfinite(scaled) || scaled < lo || scaled > hi) {
            err = "out-of-range field: " + std::string(milli_key);
            return false;
        }
        out = static_cast<float>(scaled);
        return true;
    }
    if (const auto* fv = obj.find(float_key)) {
        double d = 0.0;
        if (!fv->as_double(d)) {
            err = "invalid numeric field: " + std::string(float_key);
            return false;
        }
        if (!std::isfinite(d) || d < lo || d > hi) {
            err = "out-of-range field: " + std::string(float_key);
            return false;
        }
        out = static_cast<float>(d);
        return true;
    }
    return true;
}

inline bool read_bool_field(
    const Json3dVal& obj,
    std::string_view key,
    bool& out,
    std::string& err) {
    if (const auto* v = obj.find(key)) {
        if (v->type != Json3dVal::Bool) {
            err = "expected boolean for field: " + std::string(key);
            return false;
        }
        out = v->bool_val;
    }
    return true;
}

inline bool read_int_field(
    const Json3dVal& obj,
    std::string_view key,
    int64_t lo,
    int64_t hi,
    int& out,
    std::string& err) {
    if (const auto* v = obj.find(key)) {
        int64_t n = 0;
        if (!v->as_int64(n)) {
            err = "expected integer for field: " + std::string(key);
            return false;
        }
        if (n < lo || n > hi) {
            err = "out-of-range integer for field: " + std::string(key);
            return false;
        }
        out = static_cast<int>(n);
    }
    return true;
}

inline bool write_all_fd(int fd, const char* data, std::size_t len) noexcept {
    std::size_t written = 0u;
    while (written < len) {
        const ssize_t n = ::write(fd, data + written, len - written);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return false;
        }
        if (n == 0) {
            errno = EIO;
            return false;
        }
        written += static_cast<std::size_t>(n);
    }
    return true;
}

} // namespace detail_ws3d

inline std::string serialize_workspace3d_json(const Workspace3dConfig& cfg) {
    std::string base_json = bench::serialize_workspace_json(cfg.base);
    if (!cfg.has_3d_state) {
        return base_json;
    }

    const std::size_t close_pos = base_json.rfind('}');
    if (close_pos == std::string::npos) {
        return base_json;
    }

    std::size_t trim_pos = close_pos;
    while (trim_pos > 0u &&
           (base_json[trim_pos - 1u] == '\n' ||
            base_json[trim_pos - 1u] == '\r' ||
            base_json[trim_pos - 1u] == ' ' ||
            base_json[trim_pos - 1u] == '\t')) {
        --trim_pos;
    }

    // Deduplicate and bound probed_pmod_nets to [27..58], max 16
    std::vector<uint32_t> clean_nets;
    clean_nets.reserve(16u);
    for (uint32_t n : cfg.probed_pmod_nets) {
        if (n >= 27u && n <= 58u &&
            std::find(clean_nets.begin(), clean_nets.end(), n) == clean_nets.end()) {
            clean_nets.push_back(n);
            if (clean_nets.size() == 16u) {
                break;
            }
        }
    }

    int oled_port = (cfg.pmod_cards.oled_port >= 0 && cfg.pmod_cards.oled_port <= 3)
        ? cfg.pmod_cards.oled_port : -1;
    int acl_port = (cfg.pmod_cards.acl_port >= 0 && cfg.pmod_cards.acl_port <= 3)
        ? cfg.pmod_cards.acl_port : -1;
    if (oled_port >= 0 && acl_port == oled_port) {
        acl_port = -1;
    }
    int ssd_port = (cfg.pmod_cards.ssd_port >= 0 && cfg.pmod_cards.ssd_port <= 3)
        ? cfg.pmod_cards.ssd_port : -1;
    int ssd_dual_port = -1;
    if (ssd_port >= 0 &&
        ((ssd_port == 0 && cfg.pmod_cards.ssd_dual_port == 1) ||
         (ssd_port == 2 && cfg.pmod_cards.ssd_dual_port == 3))) {
        ssd_dual_port = cfg.pmod_cards.ssd_dual_port;
    }
    if (ssd_port >= 0 &&
        (ssd_port == oled_port || ssd_port == acl_port ||
         (ssd_dual_port >= 0 && (ssd_dual_port == oled_port || ssd_dual_port == acl_port)))) {
        ssd_port = -1;
        ssd_dual_port = -1;
    }

    // NOTE: All numbers inside "bench3d" are serialized as exact integers (um/mdeg/mg/mHz/px)
    // so the sealed integer-only JSON parser in src/bench/workspace.hpp parses the entire file
    // natively without rejecting unknown keys or floating-point tokens!
    std::ostringstream ext;
    ext << ",\n";
    ext << "  \"bench3d\": {\n";
    ext << "    \"version\": 1,\n";
    ext << "    \"camera\": {\n";
    ext << "      \"target_x_um\": " << detail_ws3d::clamp_round_milli(cfg.camera.target_x_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n";
    ext << "      \"target_y_um\": " << detail_ws3d::clamp_round_milli(cfg.camera.target_y_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n";
    ext << "      \"target_z_um\": " << detail_ws3d::clamp_round_milli(cfg.camera.target_z_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n";
    ext << "      \"yaw_mdeg\": " << detail_ws3d::clamp_round_milli(cfg.camera.yaw_deg, kCamYawMinDeg, kCamYawMaxDeg) << ",\n";
    ext << "      \"pitch_mdeg\": " << detail_ws3d::clamp_round_milli(cfg.camera.pitch_deg, kCamPitchMinDeg, kCamPitchMaxDeg) << ",\n";
    ext << "      \"distance_um\": " << detail_ws3d::clamp_round_milli(cfg.camera.distance_mm, kCamDistanceMinMm, kCamDistanceMaxMm) << ",\n";
    ext << "      \"fov_mdeg\": " << detail_ws3d::clamp_round_milli(cfg.camera.fov_deg, kCamFovMinDeg, kCamFovMaxDeg) << ",\n";
    ext << "      \"ortho_mode\": " << (cfg.camera.ortho_mode ? "true" : "false") << ",\n";
    ext << "      \"preset\": " << std::clamp(cfg.camera.preset, kCamPresetMin, kCamPresetMax) << "\n";
    ext << "    },\n";
    ext << "    \"layout\": {\n";
    ext << "      \"bottom_open\": " << (cfg.layout.bottom_open ? "true" : "false") << ",\n";
    ext << "      \"right_open\": " << (cfg.layout.right_open ? "true" : "false") << ",\n";
    ext << "      \"full_bleed\": " << (cfg.layout.full_bleed ? "true" : "false") << ",\n";
    ext << "      \"bottom_px\": " << static_cast<int64_t>(std::llround(
               std::isfinite(cfg.layout.bottom_px) ? std::clamp(cfg.layout.bottom_px, 60.0f, 4000.0f) : 286.0f)) << ",\n";
    ext << "      \"right_px\": " << static_cast<int64_t>(std::llround(
               std::isfinite(cfg.layout.right_px) ? std::clamp(cfg.layout.right_px, 200.0f, 4000.0f) : 360.0f)) << ",\n";
    ext << "      \"theme_id\": " << std::clamp(cfg.layout.theme_id, 0, 1) << ",\n";
    ext << "      \"lighting_rig\": " << std::clamp(cfg.layout.lighting_rig, 0, 2) << ",\n";
    ext << "      \"show_pin_overlays\": " << (cfg.layout.show_pin_overlays ? "true" : "false") << ",\n";
    ext << "      \"show_labels\": " << (cfg.layout.show_labels ? "true" : "false") << ",\n";
    ext << "      \"workspace_mode\": " << std::clamp(cfg.layout.workspace_mode, 0, 2) << ",\n";
    ext << "      \"vga_popped_out\": " << (cfg.layout.vga_popped_out ? "true" : "false") << ",\n";
    ext << "      \"deck_open\": " << (cfg.layout.deck_open ? "true" : "false") << "\n";
    ext << "    },\n";
    ext << "    \"probed_pmod_nets\": [";
    for (std::size_t i = 0u; i < clean_nets.size(); ++i) {
        if (i > 0u) ext << ", ";
        ext << clean_nets[i];
    }
    ext << "],\n";
    ext << "    \"pmod_cards\": {\n";
    // Port keys are emitted only for assigned cards or explicit detach intent, so a
    // never-assigned card reloads with has_*_port == false (no detach on restore).
    if (cfg.has_acl_oled_ports || oled_port >= 0 || acl_port >= 0) {
        ext << "      \"oled_port\": " << oled_port << ",\n";
        ext << "      \"acl_port\": " << acl_port << ",\n";
    }
    if (cfg.has_ssd_port || ssd_port >= 0) {
        ext << "      \"ssd_port\": " << ssd_port << ",\n";
        ext << "      \"ssd_dual_port\": " << ssd_dual_port << ",\n";
    }
    ext << "      \"acl_pitch_mdeg\": " << detail_ws3d::clamp_round_milli(cfg.pmod_cards.acl_pitch_deg, -90.0f, 90.0f) << ",\n";
    ext << "      \"acl_roll_mdeg\": " << detail_ws3d::clamp_round_milli(cfg.pmod_cards.acl_roll_deg, -90.0f, 90.0f) << ",\n";
    ext << "      \"acl_yaw_mdeg\": " << detail_ws3d::clamp_round_milli(cfg.pmod_cards.acl_yaw_deg, -180.0f, 180.0f) << ",\n";
    ext << "      \"acl_free_fall\": " << (cfg.pmod_cards.acl_free_fall ? "true" : "false") << ",\n";
    ext << "      \"acl_vibration\": " << (cfg.pmod_cards.acl_vibration ? "true" : "false") << ",\n";
    ext << "      \"acl_vib_amp_mg\": " << detail_ws3d::clamp_round_milli(cfg.pmod_cards.acl_vib_amp_g, 0.0f, 16.0f) << ",\n";
    ext << "      \"acl_vib_freq_mhz\": " << detail_ws3d::clamp_round_milli(cfg.pmod_cards.acl_vib_freq_hz, 0.0f, 500.0f) << "\n";
    ext << "    }\n";
    ext << "  }\n";
    ext << "}\n";

    std::string out = base_json.substr(0u, trim_pos);
    out += ext.str();
    return out;
}

inline bool parse_workspace3d_json(
    std::string_view json,
    Workspace3dConfig& out,
    std::string& err) {
    err.clear();
    detail_ws3d::Json3dParser parser(json);
    detail_ws3d::Json3dVal root;
    std::size_t b3d_begin = 0u;
    std::size_t b3d_end = 0u;
    bool has_b3d = false;
    if (!parser.parse(root, err, b3d_begin, b3d_end, has_b3d)) {
        return false;
    }
    if (root.type != detail_ws3d::Json3dVal::Object) {
        err = "workspace3d root JSON must be an object";
        return false;
    }

    // Strip "bench3d" before passing to bench::parse_workspace_json so even hand-edited
    // JSON files containing decimal floats inside "bench3d" parse cleanly through workspace.hpp.
    std::string base_json;
    std::string_view base_view = json;
    if (has_b3d && b3d_end > b3d_begin && b3d_end <= json.size()) {
        base_json.reserve(json.size() - (b3d_end - b3d_begin));
        base_json.append(json.substr(0u, b3d_begin));
        base_json.append(json.substr(b3d_end));
        base_view = base_json;
    }

    Workspace3dConfig tmp{};
    if (!bench::parse_workspace_json(base_view, tmp.base, err)) {
        return false;
    }

    const auto* b3d = root.find("bench3d");
    if (b3d == nullptr) {
        tmp.has_3d_state = false;
        out = std::move(tmp);
        return true;
    }
    if (b3d->type != detail_ws3d::Json3dVal::Object) {
        err = "bench3d field must be a JSON object";
        return false;
    }
    tmp.has_3d_state = true;

    if (const auto* ver = b3d->find("version")) {
        int64_t v = 0;
        if (!ver->as_int64(v) || v != 1) {
            err = "unsupported bench3d version";
            return false;
        }
    }

    if (const auto* cam = b3d->find("camera")) {
        if (cam->type != detail_ws3d::Json3dVal::Object) {
            err = "bench3d.camera must be an object";
            return false;
        }
        if (!detail_ws3d::read_scaled_float(*cam, "target_x_um", "target_x_mm", static_cast<double>(kCamTargetMinMm), static_cast<double>(kCamTargetMaxMm), tmp.camera.target_x_mm, err) ||
            !detail_ws3d::read_scaled_float(*cam, "target_y_um", "target_y_mm", static_cast<double>(kCamTargetMinMm), static_cast<double>(kCamTargetMaxMm), tmp.camera.target_y_mm, err) ||
            !detail_ws3d::read_scaled_float(*cam, "target_z_um", "target_z_mm", static_cast<double>(kCamTargetMinMm), static_cast<double>(kCamTargetMaxMm), tmp.camera.target_z_mm, err) ||
            !detail_ws3d::read_scaled_float(*cam, "yaw_mdeg", "yaw_deg", static_cast<double>(kCamYawMinDeg), static_cast<double>(kCamYawMaxDeg), tmp.camera.yaw_deg, err) ||
            !detail_ws3d::read_scaled_float(*cam, "pitch_mdeg", "pitch_deg", static_cast<double>(kCamPitchMinDeg), static_cast<double>(kCamPitchMaxDeg), tmp.camera.pitch_deg, err) ||
            !detail_ws3d::read_scaled_float(*cam, "distance_um", "distance_mm", static_cast<double>(kCamDistanceMinMm), static_cast<double>(kCamDistanceMaxMm), tmp.camera.distance_mm, err) ||
            !detail_ws3d::read_scaled_float(*cam, "fov_mdeg", "fov_deg", static_cast<double>(kCamFovMinDeg), static_cast<double>(kCamFovMaxDeg), tmp.camera.fov_deg, err) ||
            !detail_ws3d::read_bool_field(*cam, "ortho_mode", tmp.camera.ortho_mode, err) ||
            !detail_ws3d::read_int_field(*cam, "preset", kCamPresetMin, kCamPresetMax, tmp.camera.preset, err)) {
            return false;
        }
    }

    if (const auto* lay = b3d->find("layout")) {
        if (lay->type != detail_ws3d::Json3dVal::Object) {
            err = "bench3d.layout must be an object";
            return false;
        }
        if (!detail_ws3d::read_bool_field(*lay, "bottom_open", tmp.layout.bottom_open, err) ||
            !detail_ws3d::read_bool_field(*lay, "right_open", tmp.layout.right_open, err) ||
            !detail_ws3d::read_bool_field(*lay, "full_bleed", tmp.layout.full_bleed, err) ||
            !detail_ws3d::read_scaled_float(*lay, "bottom_px_milli", "bottom_px", 0.0, 4000.0, tmp.layout.bottom_px, err) ||
            !detail_ws3d::read_scaled_float(*lay, "right_px_milli", "right_px", 0.0, 4000.0, tmp.layout.right_px, err) ||
            !detail_ws3d::read_int_field(*lay, "theme_id", 0, 1, tmp.layout.theme_id, err) ||
            !detail_ws3d::read_int_field(*lay, "lighting_rig", 0, 2, tmp.layout.lighting_rig, err) ||
            !detail_ws3d::read_bool_field(*lay, "show_pin_overlays", tmp.layout.show_pin_overlays, err) ||
            !detail_ws3d::read_bool_field(*lay, "show_labels", tmp.layout.show_labels, err) ||
            !detail_ws3d::read_int_field(*lay, "workspace_mode", 0, 2, tmp.layout.workspace_mode, err) ||
            !detail_ws3d::read_bool_field(*lay, "vga_popped_out", tmp.layout.vga_popped_out, err) ||
            !detail_ws3d::read_bool_field(*lay, "deck_open", tmp.layout.deck_open, err)) {
            return false;
        }
    }

    if (const auto* nets = b3d->find("probed_pmod_nets")) {
        if (nets->type != detail_ws3d::Json3dVal::Array) {
            err = "bench3d.probed_pmod_nets must be an array";
            return false;
        }
        tmp.probed_pmod_nets.clear();
        for (const auto& elem : nets->arr_val) {
            int64_t nid = 0;
            if (!elem.as_int64(nid) || nid < 27 || nid > 58) {
                err = "probed_pmod_nets element out of range [27..58]";
                return false;
            }
            const uint32_t u = static_cast<uint32_t>(nid);
            if (std::find(tmp.probed_pmod_nets.begin(), tmp.probed_pmod_nets.end(), u) ==
                tmp.probed_pmod_nets.end()) {
                if (tmp.probed_pmod_nets.size() >= 16u) {
                    err = "probed_pmod_nets exceeds maximum of 16 unique nets";
                    return false;
                }
                tmp.probed_pmod_nets.push_back(u);
            }
        }
    }

    if (const auto* cards = b3d->find("pmod_cards")) {
        if (cards->type != detail_ws3d::Json3dVal::Object) {
            err = "bench3d.pmod_cards must be an object";
            return false;
        }
        tmp.has_acl_oled_ports =
            (cards->find("oled_port") != nullptr || cards->find("acl_port") != nullptr);
        tmp.has_ssd_port = (cards->find("ssd_port") != nullptr);
        if (!detail_ws3d::read_int_field(*cards, "oled_port", -1, 3, tmp.pmod_cards.oled_port, err) ||
            !detail_ws3d::read_int_field(*cards, "acl_port", -1, 3, tmp.pmod_cards.acl_port, err) ||
            !detail_ws3d::read_int_field(*cards, "ssd_port", -1, 3, tmp.pmod_cards.ssd_port, err) ||
            !detail_ws3d::read_int_field(*cards, "ssd_dual_port", -1, 3, tmp.pmod_cards.ssd_dual_port, err) ||
            !detail_ws3d::read_scaled_float(*cards, "acl_pitch_mdeg", "acl_pitch_deg", -90.0, 90.0, tmp.pmod_cards.acl_pitch_deg, err) ||
            !detail_ws3d::read_scaled_float(*cards, "acl_roll_mdeg", "acl_roll_deg", -90.0, 90.0, tmp.pmod_cards.acl_roll_deg, err) ||
            !detail_ws3d::read_scaled_float(*cards, "acl_yaw_mdeg", "acl_yaw_deg", -180.0, 180.0, tmp.pmod_cards.acl_yaw_deg, err) ||
            !detail_ws3d::read_bool_field(*cards, "acl_free_fall", tmp.pmod_cards.acl_free_fall, err) ||
            !detail_ws3d::read_bool_field(*cards, "acl_vibration", tmp.pmod_cards.acl_vibration, err) ||
            !detail_ws3d::read_scaled_float(*cards, "acl_vib_amp_mg", "acl_vib_amp_g", 0.0, 16.0, tmp.pmod_cards.acl_vib_amp_g, err) ||
            !detail_ws3d::read_scaled_float(*cards, "acl_vib_freq_mhz", "acl_vib_freq_hz", 0.0, 500.0, tmp.pmod_cards.acl_vib_freq_hz, err)) {
            return false;
        }
        if (tmp.pmod_cards.ssd_port < 0 && tmp.pmod_cards.ssd_dual_port >= 0) {
            err = "bench3d.pmod_cards invalid ssd_dual_port without ssd_port";
            return false;
        }
        if (tmp.pmod_cards.ssd_dual_port >= 0 &&
            !((tmp.pmod_cards.ssd_port == 0 && tmp.pmod_cards.ssd_dual_port == 1) ||
              (tmp.pmod_cards.ssd_port == 2 && tmp.pmod_cards.ssd_dual_port == 3))) {
            err = "bench3d.pmod_cards invalid dual SSD pair (only JA+JB or JC+JD supported)";
            return false;
        }
        if (tmp.pmod_cards.oled_port >= 0 &&
            tmp.pmod_cards.acl_port >= 0 &&
            tmp.pmod_cards.oled_port == tmp.pmod_cards.acl_port) {
            err = "bench3d.pmod_cards port collision: oled_port == acl_port";
            return false;
        }
        if (tmp.pmod_cards.ssd_port >= 0) {
            if (tmp.pmod_cards.ssd_port == tmp.pmod_cards.oled_port ||
                (tmp.pmod_cards.ssd_dual_port >= 0 && tmp.pmod_cards.ssd_dual_port == tmp.pmod_cards.oled_port)) {
                err = "bench3d.pmod_cards port collision: ssd_port collides with oled_port";
                return false;
            }
            if (tmp.pmod_cards.ssd_port == tmp.pmod_cards.acl_port ||
                (tmp.pmod_cards.ssd_dual_port >= 0 && tmp.pmod_cards.ssd_dual_port == tmp.pmod_cards.acl_port)) {
                err = "bench3d.pmod_cards port collision: ssd_port collides with acl_port";
                return false;
            }
        }
    }

    out = std::move(tmp);
    return true;
}

inline bool save_workspace3d_file(
    const std::filesystem::path& path,
    const Workspace3dConfig& cfg,
    std::string& err) {
    err.clear();
    if (path.empty()) {
        err = "workspace3d file path is empty";
        return false;
    }
    std::error_code ec;
    const auto parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            err = "failed to create workspace3d directory: " + ec.message();
            return false;
        }
    }
    const std::string payload = serialize_workspace3d_json(cfg);
    const std::filesystem::path dir = parent.empty() ? std::filesystem::path(".") : parent;
    std::string tmpl = (dir / ".vzlab_ws3d_tmp_XXXXXX").string();
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) {
        err = std::string("failed to create exclusive temporary workspace3d file: ") + std::strerror(errno);
        return false;
    }
    const std::filesystem::path tmp_path(tmpl);

    if (::fchmod(fd, 0600) != 0) {
        const int saved_errno = errno;
        (void)::close(fd);
        (void)::unlink(tmpl.c_str());
        err = std::string("failed to set 0600 mode on temporary workspace3d file: ") + std::strerror(saved_errno);
        return false;
    }

    const bool write_ok = detail_ws3d::write_all_fd(fd, payload.data(), payload.size());
    const int write_errno = write_ok ? 0 : errno;
    const bool close_ok = (::close(fd) == 0);
    const int close_errno = close_ok ? 0 : errno;
    if (!write_ok || !close_ok) {
        (void)::unlink(tmpl.c_str());
        err = std::string(write_ok ? "failed closing temporary workspace3d file: " : "failed writing workspace3d data: ") +
              std::strerror(write_ok ? close_errno : write_errno);
        return false;
    }

    std::filesystem::rename(tmp_path, path, ec);
    if (ec) {
        const std::string rename_msg = ec.message();
        (void)::unlink(tmpl.c_str());
        err = "atomic workspace3d rename failed: " + rename_msg;
        return false;
    }
    return true;
}

inline bool load_workspace3d_file(
    const std::filesystem::path& path,
    Workspace3dConfig& out,
    std::string& err) {
    err.clear();
    if (path.empty()) {
        err = "workspace3d file path is empty";
        return false;
    }
    struct FdGuard {
        int fd{-1};
        ~FdGuard() {
            if (fd >= 0) {
                (void)::close(fd);
            }
        }
    };
    const int raw_fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (raw_fd < 0) {
        const int saved_errno = errno;
        if (saved_errno == ENOENT) {
            err = "workspace3d file does not exist: " + path.string();
        } else {
            err = "cannot open workspace3d file: " + path.string() + " (" + std::strerror(saved_errno) + ")";
        }
        return false;
    }
    FdGuard guard{raw_fd};
    struct stat st{};
    if (::fstat(guard.fd, &st) != 0) {
        err = "cannot stat workspace3d file: " + path.string() + " (" + std::strerror(errno) + ")";
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        err = "workspace3d path is not a regular file: " + path.string();
        return false;
    }
    if (st.st_size < 0 || static_cast<uint64_t>(st.st_size) > kMaxWorkspace3dBytes) {
        err = "workspace3d file exceeds maximum size (" + std::to_string(kMaxWorkspace3dBytes) + " bytes)";
        return false;
    }

    std::string content;
    content.reserve(static_cast<std::size_t>(st.st_size));
    std::array<char, 8192> buf{};
    for (;;) {
        const ssize_t n = ::read(guard.fd, buf.data(), buf.size());
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            err = "failed reading workspace3d file: " + path.string() + " (" + std::strerror(errno) + ")";
            return false;
        }
        if (n == 0) {
            break;
        }
        const std::size_t chunk = static_cast<std::size_t>(n);
        if (content.size() + chunk > kMaxWorkspace3dBytes) {
            err = "workspace3d file exceeds maximum size (" + std::to_string(kMaxWorkspace3dBytes) + " bytes)";
            return false;
        }
        content.append(buf.data(), chunk);
    }
    return parse_workspace3d_json(content, out, err);
}

} // namespace vzlab::bench::d3d

#include "bench/3d/workspace3d.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

namespace vzlab::bench::d3d {
namespace {

int64_t clamp_round_milli(float v, float lo, float hi) noexcept {
    const float safe = std::isfinite(v) ? std::clamp(v, lo, hi) : std::clamp(0.0f, lo, hi);
    return static_cast<int64_t>(std::llround(static_cast<double>(safe) * 1000.0));
}

bool write_all_fd(int fd, const char* data, std::size_t len) noexcept {
    std::size_t w = 0u;
    while (w < len) {
        const ssize_t n = ::write(fd, data + w, len - w);
        if (n < 0) { if (errno == EINTR) continue; return false; }
        if (n == 0) { errno = EIO; return false; }
        w += static_cast<std::size_t>(n);
    }
    return true;
}

// Zero-DOM streaming RFC 8259 JSON parser tailored for the optional "bench3d" extension.
struct StreamJson {
    std::string_view src;
    std::size_t pos{0u};
    std::string err{};

    void ws() noexcept {
        while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n' || src[pos] == '\r')) ++pos;
    }
    bool fail(std::string m) { err = std::move(m); return false; }

    static bool hex4(std::string_view sv, uint16_t& out) noexcept {
        if (sv.size() != 4u) return false;
        uint16_t a = 0u;
        for (char c : sv) {
            uint16_t n = 0u;
            if (c >= '0' && c <= '9') n = static_cast<uint16_t>(c - '0');
            else if (c >= 'a' && c <= 'f') n = static_cast<uint16_t>(10 + c - 'a');
            else if (c >= 'A' && c <= 'F') n = static_cast<uint16_t>(10 + c - 'A');
            else return false;
            a = static_cast<uint16_t>((a << 4u) | n);
        }
        out = a;
        return true;
    }

    static void push_utf8(std::string& s, uint32_t cp) {
        if (cp <= 0x7Fu) s.push_back(static_cast<char>(cp));
        else if (cp <= 0x7FFu) { s.push_back(static_cast<char>(0xC0u | (cp >> 6u))); s.push_back(static_cast<char>(0x80u | (cp & 0x3Fu))); }
        else if (cp <= 0xFFFFu) { s.push_back(static_cast<char>(0xE0u | (cp >> 12u))); s.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu))); s.push_back(static_cast<char>(0x80u | (cp & 0x3Fu))); }
        else { s.push_back(static_cast<char>(0xF0u | (cp >> 18u))); s.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu))); s.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu))); s.push_back(static_cast<char>(0x80u | (cp & 0x3Fu))); }
    }

    bool read_string(std::string& out) {
        ws();
        if (pos >= src.size() || src[pos] != '"') return fail("expected JSON string");
        ++pos;
        out.clear();
        while (pos < src.size()) {
            const char c = src[pos++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20u) return fail("unescaped control character in JSON string");
            if (c != '\\') { out.push_back(c); continue; }
            if (pos >= src.size()) return fail("unterminated escape in JSON string");
            const char e = src[pos++];
            switch (e) {
            case '"': case '\\': case '/': out.push_back(e); break;
            case 'b': out.push_back('\b'); break; case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break; case 'r': out.push_back('\r'); break;
            case 't': out.push_back('\t'); break;
            case 'u': {
                uint16_t u1 = 0u;
                if (pos + 4u > src.size() || !hex4(src.substr(pos, 4u), u1)) return fail("invalid unicode escape");
                pos += 4u;
                if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
                    uint16_t u2 = 0u;
                    if (pos + 6u > src.size() || src[pos] != '\\' || src[pos + 1u] != 'u' ||
                        !hex4(src.substr(pos + 2u, 4u), u2) || u2 < 0xDC00u || u2 > 0xDFFFu)
                        return fail("invalid UTF-16 surrogate pair");
                    pos += 6u;
                    push_utf8(out, 0x10000u + ((uint32_t(u1 - 0xD800u) << 10u) | uint32_t(u2 - 0xDC00u)));
                } else if (u1 >= 0xDC00u && u1 <= 0xDFFFu) {
                    return fail("unpaired low surrogate");
                } else {
                    push_utf8(out, u1);
                }
                break;
            }
            default: return fail("invalid escape sequence in JSON string");
            }
        }
        return fail("unterminated JSON string");
    }

    struct Num { enum Kind { Int, Uint, Float } kind{Int}; int64_t i{0}; uint64_t u{0}; double d{0.0}; };

    bool read_number(Num& out) {
        ws();
        const std::size_t st = pos;
        if (pos < src.size() && src[pos] == '-') ++pos;
        if (pos >= src.size() || !std::isdigit(static_cast<unsigned char>(src[pos]))) return fail("malformed JSON number");
        while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        bool is_flt = false;
        if (pos < src.size() && src[pos] == '.') {
            is_flt = true; ++pos;
            if (pos >= src.size() || !std::isdigit(static_cast<unsigned char>(src[pos]))) return fail("malformed fraction");
            while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        }
        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) {
            is_flt = true; ++pos;
            if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos;
            if (pos >= src.size() || !std::isdigit(static_cast<unsigned char>(src[pos]))) return fail("malformed exponent");
            while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        }
        const std::string_view tok = src.substr(st, pos - st);
        if (!is_flt) {
            int64_t iv = 0;
            if (auto r = std::from_chars(tok.data(), tok.data() + tok.size(), iv); r.ec == std::errc{} && r.ptr == tok.data() + tok.size()) {
                out = {Num::Int, iv, 0u, static_cast<double>(iv)}; return true;
            }
            if (tok[0] != '-') {
                uint64_t uv = 0u;
                if (auto r = std::from_chars(tok.data(), tok.data() + tok.size(), uv); r.ec == std::errc{} && r.ptr == tok.data() + tok.size()) {
                    out = {Num::Uint, 0, uv, static_cast<double>(uv)}; return true;
                }
            }
        }
        std::string buf(tok); char* end = nullptr;
        const double dv = std::strtod(buf.c_str(), &end);
        if (end != buf.c_str() + buf.size() || !std::isfinite(dv)) return fail("non-finite or out-of-range JSON number");
        out = {Num::Float, 0, 0u, dv};
        return true;
    }

    bool read_bool(bool& out) {
        ws();
        if (src.substr(pos, 4u) == "true")  { pos += 4u; out = true;  return true; }
        if (src.substr(pos, 5u) == "false") { pos += 5u; out = false; return true; }
        return fail("expected JSON boolean");
    }

    bool read_int(int64_t lo, int64_t hi, int& out, std::string_view k) {
        Num n{};
        if (!read_number(n) || n.kind != Num::Int) return fail("expected integer for field: " + std::string(k));
        if (n.i < lo || n.i > hi) return fail("out-of-range integer for field: " + std::string(k));
        out = static_cast<int>(n.i);
        return true;
    }

    bool read_float(double scale, double lo, double hi, float& out, std::string_view k) {
        Num n{};
        if (!read_number(n)) return fail("invalid numeric field: " + std::string(k));
        const double v = n.d * scale;
        if (!std::isfinite(v) || v < lo || v > hi) return fail("out-of-range field: " + std::string(k));
        out = static_cast<float>(v);
        return true;
    }

    template <typename Fn>
    bool for_each_object(int depth, Fn&& on_field) {
        if (depth > 32) return fail("JSON nesting depth exceeded");
        ws();
        if (pos >= src.size() || src[pos] != '{') return fail("expected JSON object");
        ++pos; ws();
        if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
        std::string key;
        std::size_t prev_comma = std::string_view::npos;
        for (;;) {
            ws();
            const std::size_t pair_start = pos;
            if (!read_string(key)) return false;
            ws();
            if (pos >= src.size() || src[pos] != ':') return fail("expected ':' after key");
            ++pos;
            if (!on_field(key, pair_start, prev_comma)) return false;
            ws();
            if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
            if (pos >= src.size() || src[pos] != ',') return fail("expected ',' or '}' in object");
            prev_comma = pos++;
        }
    }

    bool skip_value(int depth) {
        if (depth > 32) return fail("JSON nesting depth exceeded");
        ws();
        if (pos >= src.size()) return fail("unexpected end of JSON input");
        const char c = src[pos];
        if (c == '{') return for_each_object(depth + 1, [&](const std::string&, std::size_t, std::size_t) { return skip_value(depth + 1); });
        if (c == '[') {
            ++pos; ws();
            if (pos < src.size() && src[pos] == ']') { ++pos; return true; }
            for (;;) {
                if (!skip_value(depth + 1)) return false;
                ws();
                if (pos < src.size() && src[pos] == ']') { ++pos; return true; }
                if (pos >= src.size() || src[pos] != ',') return fail("expected ',' or ']' in array");
                ++pos;
            }
        }
        if (c == '"') { std::string tmp; return read_string(tmp); }
        if (c == '-' || (c >= '0' && c <= '9')) { Num n{}; return read_number(n); }
        if (c == 't' || c == 'f') { bool b{}; return read_bool(b); }
        if (src.substr(pos, 4u) == "null") { pos += 4u; return true; }
        return fail("unexpected JSON character");
    }
};

bool parse_bench3d_obj(StreamJson& js, Workspace3dConfig& cfg) {
    return js.for_each_object(2, [&](const std::string& key, std::size_t, std::size_t) -> bool {
        if (key == "version") {
            int v = 0;
            if (!js.read_int(1, 1, v, key)) return js.fail("unsupported bench3d version");
            return true;
        }
        if (key == "camera") {
            uint32_t seen_milli = 0u;
            struct FSpec { std::string_view mkey, fkey; double lo, hi; float Camera3dState::*ptr; uint32_t bit; };
            static constexpr std::array<FSpec, 7> kCamF{{
                {"target_x_um", "target_x_mm", kCamTargetMinMm, kCamTargetMaxMm, &Camera3dState::target_x_mm, 1u << 0},
                {"target_y_um", "target_y_mm", kCamTargetMinMm, kCamTargetMaxMm, &Camera3dState::target_y_mm, 1u << 1},
                {"target_z_um", "target_z_mm", kCamTargetMinMm, kCamTargetMaxMm, &Camera3dState::target_z_mm, 1u << 2},
                {"yaw_mdeg",    "yaw_deg",     kCamYawMinDeg,   kCamYawMaxDeg,   &Camera3dState::yaw_deg,     1u << 3},
                {"pitch_mdeg",  "pitch_deg",   kCamPitchMinDeg, kCamPitchMaxDeg, &Camera3dState::pitch_deg,   1u << 4},
                {"distance_um", "distance_mm", kCamDistanceMinMm, kCamDistanceMaxMm, &Camera3dState::distance_mm, 1u << 5},
                {"fov_mdeg",    "fov_deg",     kCamFovMinDeg,   kCamFovMaxDeg,   &Camera3dState::fov_deg,     1u << 6},
            }};
            return js.for_each_object(3, [&](const std::string& k, std::size_t, std::size_t) -> bool {
                for (const auto& f : kCamF) {
                    if (k == f.mkey) { seen_milli |= f.bit; return js.read_float(1e-3, f.lo, f.hi, cfg.camera.*(f.ptr), k); }
                    if (k == f.fkey) {
                        float tmp = 0.0f;
                        if (!js.read_float(1.0, f.lo, f.hi, tmp, k)) return false;
                        if ((seen_milli & f.bit) == 0u) cfg.camera.*(f.ptr) = tmp;
                        return true;
                    }
                }
                if (k == "ortho_mode") return js.read_bool(cfg.camera.ortho_mode);
                if (k == "preset")     return js.read_int(kCamPresetMin, kCamPresetMax, cfg.camera.preset, k);
                return js.skip_value(3);
            });
        }
        if (key == "layout") {
            uint32_t seen_milli = 0u;
            struct BSpec { std::string_view k; bool Layout3dState::*ptr; };
            static constexpr std::array<BSpec, 7> kLayB{{
                {"bottom_open", &Layout3dState::bottom_open}, {"right_open", &Layout3dState::right_open},
                {"full_bleed", &Layout3dState::full_bleed}, {"show_pin_overlays", &Layout3dState::show_pin_overlays},
                {"show_labels", &Layout3dState::show_labels}, {"vga_popped_out", &Layout3dState::vga_popped_out},
                {"deck_open", &Layout3dState::deck_open},
            }};
            return js.for_each_object(3, [&](const std::string& k, std::size_t, std::size_t) -> bool {
                for (const auto& b : kLayB) if (k == b.k) return js.read_bool(cfg.layout.*(b.ptr));
                if (k == "bottom_px_milli") { seen_milli |= 1u; return js.read_float(1e-3, 0.0, 4000.0, cfg.layout.bottom_px, k); }
                if (k == "bottom_px") { float t{}; if (!js.read_float(1.0, 0.0, 4000.0, t, k)) return false; if (!(seen_milli & 1u)) cfg.layout.bottom_px = t; return true; }
                if (k == "right_px_milli") { seen_milli |= 2u; return js.read_float(1e-3, 0.0, 4000.0, cfg.layout.right_px, k); }
                if (k == "right_px") { float t{}; if (!js.read_float(1.0, 0.0, 4000.0, t, k)) return false; if (!(seen_milli & 2u)) cfg.layout.right_px = t; return true; }
                if (k == "theme_id")       return js.read_int(0, 1, cfg.layout.theme_id, k);
                if (k == "lighting_rig")   return js.read_int(0, 2, cfg.layout.lighting_rig, k);
                if (k == "workspace_mode") return js.read_int(0, 2, cfg.layout.workspace_mode, k);
                return js.skip_value(3);
            });
        }
        if (key == "probed_pmod_nets") {
            js.ws();
            if (js.pos >= js.src.size() || js.src[js.pos] != '[') return js.fail("bench3d.probed_pmod_nets must be an array");
            ++js.pos; js.ws();
            cfg.probed_pmod_nets.clear();
            if (js.pos < js.src.size() && js.src[js.pos] == ']') { ++js.pos; return true; }
            for (;;) {
                int nid = 0;
                if (!js.read_int(27, 58, nid, "probed_pmod_nets")) return false;
                const auto u = static_cast<uint32_t>(nid);
                if (std::find(cfg.probed_pmod_nets.begin(), cfg.probed_pmod_nets.end(), u) == cfg.probed_pmod_nets.end()) {
                    if (cfg.probed_pmod_nets.size() >= 16u) return js.fail("probed_pmod_nets exceeds maximum of 16 unique nets");
                    cfg.probed_pmod_nets.push_back(u);
                }
                js.ws();
                if (js.pos < js.src.size() && js.src[js.pos] == ']') { ++js.pos; return true; }
                if (js.pos >= js.src.size() || js.src[js.pos] != ',') return js.fail("expected ',' or ']' in probed_pmod_nets");
                ++js.pos;
            }
        }
        if (key == "pmod_cards") {
            uint32_t seen_milli = 0u;
            struct CSpec { std::string_view mkey, fkey; double lo, hi; float PmodCards3dState::*ptr; uint32_t bit; };
            static constexpr std::array<CSpec, 5> kCardF{{
                {"acl_pitch_mdeg",   "acl_pitch_deg",   -90.0,  90.0, &PmodCards3dState::acl_pitch_deg,   1u << 0},
                {"acl_roll_mdeg",    "acl_roll_deg",    -90.0,  90.0, &PmodCards3dState::acl_roll_deg,    1u << 1},
                {"acl_yaw_mdeg",     "acl_yaw_deg",    -180.0, 180.0, &PmodCards3dState::acl_yaw_deg,     1u << 2},
                {"acl_vib_amp_mg",   "acl_vib_amp_g",     0.0,  16.0, &PmodCards3dState::acl_vib_amp_g,   1u << 3},
                {"acl_vib_freq_mhz", "acl_vib_freq_hz",   0.0, 500.0, &PmodCards3dState::acl_vib_freq_hz, 1u << 4},
            }};
            if (!js.for_each_object(3, [&](const std::string& k, std::size_t, std::size_t) -> bool {
                if (k == "oled_port")     { cfg.has_acl_oled_ports = true; return js.read_int(-1, 3, cfg.pmod_cards.oled_port, k); }
                if (k == "acl_port")      { cfg.has_acl_oled_ports = true; return js.read_int(-1, 3, cfg.pmod_cards.acl_port, k); }
                if (k == "ssd_port")      { cfg.has_ssd_port = true;       return js.read_int(-1, 3, cfg.pmod_cards.ssd_port, k); }
                if (k == "ssd_dual_port") return js.read_int(-1, 3, cfg.pmod_cards.ssd_dual_port, k);
                if (k == "acl_free_fall") return js.read_bool(cfg.pmod_cards.acl_free_fall);
                if (k == "acl_vibration") return js.read_bool(cfg.pmod_cards.acl_vibration);
                for (const auto& f : kCardF) {
                    if (k == f.mkey) { seen_milli |= f.bit; return js.read_float(1e-3, f.lo, f.hi, cfg.pmod_cards.*(f.ptr), k); }
                    if (k == f.fkey) {
                        float t{};
                        if (!js.read_float(1.0, f.lo, f.hi, t, k)) return false;
                        if (!(seen_milli & f.bit)) cfg.pmod_cards.*(f.ptr) = t;
                        return true;
                    }
                }
                return js.skip_value(3);
            })) return false;
            const auto& pc = cfg.pmod_cards;
            if (pc.ssd_port < 0 && pc.ssd_dual_port >= 0) return js.fail("invalid ssd_dual_port without ssd_port");
            if (pc.ssd_dual_port >= 0 && !((pc.ssd_port == 0 && pc.ssd_dual_port == 1) || (pc.ssd_port == 2 && pc.ssd_dual_port == 3)))
                return js.fail("invalid dual SSD pair (only JA+JB or JC+JD supported)");
            if (pc.oled_port >= 0 && pc.acl_port >= 0 && pc.oled_port == pc.acl_port) return js.fail("port collision: oled_port == acl_port");
            if (pc.ssd_port >= 0) {
                if (pc.ssd_port == pc.oled_port || (pc.ssd_dual_port >= 0 && pc.ssd_dual_port == pc.oled_port))
                    return js.fail("port collision: ssd_port collides with oled_port");
                if (pc.ssd_port == pc.acl_port || (pc.ssd_dual_port >= 0 && pc.ssd_dual_port == pc.acl_port))
                    return js.fail("port collision: ssd_port collides with acl_port");
            }
            return true;
        }
        return js.skip_value(2);
    });
}

} // namespace

std::string serialize_workspace3d_json(const Workspace3dConfig& cfg) {
    std::string base_json = bench::serialize_workspace_json(cfg.base);
    if (!cfg.has_3d_state) return base_json;
    const std::size_t close_pos = base_json.rfind('}');
    if (close_pos == std::string::npos) return base_json;
    std::size_t trim = close_pos;
    while (trim > 0u && (base_json[trim - 1u] == '\n' || base_json[trim - 1u] == '\r' || base_json[trim - 1u] == ' ' || base_json[trim - 1u] == '\t')) --trim;

    std::vector<uint32_t> nets;
    nets.reserve(16u);
    for (uint32_t n : cfg.probed_pmod_nets) {
        if (n >= 27u && n <= 58u && std::find(nets.begin(), nets.end(), n) == nets.end()) {
            nets.push_back(n);
            if (nets.size() == 16u) break;
        }
    }

    int oled = (cfg.pmod_cards.oled_port >= 0 && cfg.pmod_cards.oled_port <= 3) ? cfg.pmod_cards.oled_port : -1;
    int acl  = (cfg.pmod_cards.acl_port >= 0 && cfg.pmod_cards.acl_port <= 3) ? cfg.pmod_cards.acl_port : -1;
    if (oled >= 0 && acl == oled) acl = -1;
    int ssd = (cfg.pmod_cards.ssd_port >= 0 && cfg.pmod_cards.ssd_port <= 3) ? cfg.pmod_cards.ssd_port : -1;
    int sdual = (ssd >= 0 && ((ssd == 0 && cfg.pmod_cards.ssd_dual_port == 1) || (ssd == 2 && cfg.pmod_cards.ssd_dual_port == 3)))
        ? cfg.pmod_cards.ssd_dual_port : -1;
    if (ssd >= 0 && (ssd == oled || ssd == acl || (sdual >= 0 && (sdual == oled || sdual == acl)))) { ssd = -1; sdual = -1; }

    auto bstr = [](bool b) { return b ? "true" : "false"; };
    std::ostringstream ext;
    ext << ",\n  \"bench3d\": {\n    \"version\": 1,\n    \"camera\": {\n"
        << "      \"target_x_um\": " << clamp_round_milli(cfg.camera.target_x_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n"
        << "      \"target_y_um\": " << clamp_round_milli(cfg.camera.target_y_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n"
        << "      \"target_z_um\": " << clamp_round_milli(cfg.camera.target_z_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n"
        << "      \"yaw_mdeg\": "    << clamp_round_milli(cfg.camera.yaw_deg, kCamYawMinDeg, kCamYawMaxDeg) << ",\n"
        << "      \"pitch_mdeg\": "  << clamp_round_milli(cfg.camera.pitch_deg, kCamPitchMinDeg, kCamPitchMaxDeg) << ",\n"
        << "      \"distance_um\": " << clamp_round_milli(cfg.camera.distance_mm, kCamDistanceMinMm, kCamDistanceMaxMm) << ",\n"
        << "      \"fov_mdeg\": "    << clamp_round_milli(cfg.camera.fov_deg, kCamFovMinDeg, kCamFovMaxDeg) << ",\n"
        << "      \"ortho_mode\": "  << bstr(cfg.camera.ortho_mode) << ",\n"
        << "      \"preset\": "      << std::clamp(cfg.camera.preset, kCamPresetMin, kCamPresetMax) << "\n    },\n"
        << "    \"layout\": {\n"
        << "      \"bottom_open\": " << bstr(cfg.layout.bottom_open) << ",\n"
        << "      \"right_open\": "  << bstr(cfg.layout.right_open) << ",\n"
        << "      \"full_bleed\": "  << bstr(cfg.layout.full_bleed) << ",\n"
        << "      \"bottom_px\": "   << static_cast<int64_t>(std::llround(std::isfinite(cfg.layout.bottom_px) ? std::clamp(cfg.layout.bottom_px, 60.0f, 4000.0f) : 286.0f)) << ",\n"
        << "      \"right_px\": "    << static_cast<int64_t>(std::llround(std::isfinite(cfg.layout.right_px) ? std::clamp(cfg.layout.right_px, 200.0f, 4000.0f) : 360.0f)) << ",\n"
        << "      \"theme_id\": "    << std::clamp(cfg.layout.theme_id, 0, 1) << ",\n"
        << "      \"lighting_rig\": " << std::clamp(cfg.layout.lighting_rig, 0, 2) << ",\n"
        << "      \"show_pin_overlays\": " << bstr(cfg.layout.show_pin_overlays) << ",\n"
        << "      \"show_labels\": " << bstr(cfg.layout.show_labels) << ",\n"
        << "      \"workspace_mode\": " << std::clamp(cfg.layout.workspace_mode, 0, 2) << ",\n"
        << "      \"vga_popped_out\": " << bstr(cfg.layout.vga_popped_out) << ",\n"
        << "      \"deck_open\": "   << bstr(cfg.layout.deck_open) << "\n    },\n"
        << "    \"probed_pmod_nets\": [";
    for (std::size_t i = 0u; i < nets.size(); ++i) { if (i > 0u) ext << ", "; ext << nets[i]; }
    ext << "],\n    \"pmod_cards\": {\n";
    if (cfg.has_acl_oled_ports || oled >= 0 || acl >= 0) ext << "      \"oled_port\": " << oled << ",\n      \"acl_port\": " << acl << ",\n";
    if (cfg.has_ssd_port || ssd >= 0) ext << "      \"ssd_port\": " << ssd << ",\n      \"ssd_dual_port\": " << sdual << ",\n";
    ext << "      \"acl_pitch_mdeg\": "  << clamp_round_milli(cfg.pmod_cards.acl_pitch_deg, -90.0f, 90.0f) << ",\n"
        << "      \"acl_roll_mdeg\": "   << clamp_round_milli(cfg.pmod_cards.acl_roll_deg, -90.0f, 90.0f) << ",\n"
        << "      \"acl_yaw_mdeg\": "    << clamp_round_milli(cfg.pmod_cards.acl_yaw_deg, -180.0f, 180.0f) << ",\n"
        << "      \"acl_free_fall\": "   << bstr(cfg.pmod_cards.acl_free_fall) << ",\n"
        << "      \"acl_vibration\": "   << bstr(cfg.pmod_cards.acl_vibration) << ",\n"
        << "      \"acl_vib_amp_mg\": "  << clamp_round_milli(cfg.pmod_cards.acl_vib_amp_g, 0.0f, 16.0f) << ",\n"
        << "      \"acl_vib_freq_mhz\": " << clamp_round_milli(cfg.pmod_cards.acl_vib_freq_hz, 0.0f, 500.0f) << "\n    }\n  }\n}\n";
    return base_json.substr(0u, trim) + ext.str();
}

bool parse_workspace3d_json(std::string_view json, Workspace3dConfig& out, std::string& err) {
    err.clear();
    StreamJson js{json, 0u, {}};
    Workspace3dConfig tmp{};
    bool found_b3d = false;
    std::size_t b3d_begin = 0u, b3d_end = 0u;

    const bool ok = js.for_each_object(1, [&](const std::string& key, std::size_t pair_start, std::size_t prev_comma) -> bool {
        if (key == "bench3d") {
            if (found_b3d) return js.fail("duplicate root \"bench3d\" key");
            found_b3d = true;
            tmp.has_3d_state = true;
            if (!parse_bench3d_obj(js, tmp)) return false;
            const std::size_t pair_end = js.pos;
            js.ws();
            if (prev_comma != std::string_view::npos) { b3d_begin = prev_comma; b3d_end = pair_end; }
            else if (js.pos < js.src.size() && js.src[js.pos] == ',') { b3d_begin = pair_start; b3d_end = js.pos + 1u; }
            else { b3d_begin = pair_start; b3d_end = pair_end; }
            return true;
        }
        return js.skip_value(1);
    });
    if (!ok) { err = js.err; return false; }
    js.ws();
    if (js.pos < js.src.size()) { err = "unexpected trailing character"; return false; }

    std::string base_json;
    std::string_view base_view = json;
    if (found_b3d && b3d_end > b3d_begin && b3d_end <= json.size()) {
        base_json.reserve(json.size() - (b3d_end - b3d_begin));
        base_json.append(json.substr(0u, b3d_begin));
        base_json.append(json.substr(b3d_end));
        base_view = base_json;
    }
    if (!bench::parse_workspace_json(base_view, tmp.base, err)) return false;
    out = std::move(tmp);
    return true;
}

bool save_workspace3d_file(const std::filesystem::path& path, const Workspace3dConfig& cfg, std::string& err) {
    err.clear();
    if (path.empty()) { err = "workspace3d file path is empty"; return false; }
    std::error_code ec;
    const auto parent = path.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) { err = "failed to create workspace3d directory: " + ec.message(); return false; }
    }
    const std::string payload = serialize_workspace3d_json(cfg);
    std::string tmpl = ((parent.empty() ? std::filesystem::path(".") : parent) / ".vzlab_ws3d_tmp_XXXXXX").string();
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) { err = std::string("failed to create temporary workspace3d file: ") + std::strerror(errno); return false; }
    if (::fchmod(fd, 0600) != 0) {
        const int e = errno; (void)::close(fd); (void)::unlink(tmpl.c_str());
        err = std::string("failed to set 0600 mode: ") + std::strerror(e); return false;
    }
    const bool wok = write_all_fd(fd, payload.data(), payload.size());
    const int we = wok ? 0 : errno;
    const bool cok = (::close(fd) == 0);
    const int ce = cok ? 0 : errno;
    if (!wok || !cok) {
        (void)::unlink(tmpl.c_str());
        err = std::string(wok ? "failed closing workspace3d file: " : "failed writing workspace3d data: ") + std::strerror(wok ? ce : we);
        return false;
    }
    std::filesystem::rename(std::filesystem::path(tmpl), path, ec);
    if (ec) { (void)::unlink(tmpl.c_str()); err = "atomic workspace3d rename failed: " + ec.message(); return false; }
    return true;
}

bool load_workspace3d_file(const std::filesystem::path& path, Workspace3dConfig& out, std::string& err) {
    err.clear();
    if (path.empty()) { err = "workspace3d file path is empty"; return false; }
    const int raw_fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (raw_fd < 0) {
        err = (errno == ENOENT ? "workspace3d file does not exist: " : "cannot open workspace3d file: ") + path.string();
        return false;
    }
    struct Guard { int fd; ~Guard() { if (fd >= 0) (void)::close(fd); } } g{raw_fd};
    struct stat st{};
    if (::fstat(g.fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        err = "workspace3d path is not a regular file: " + path.string(); return false;
    }
    if (st.st_size < 0 || static_cast<uint64_t>(st.st_size) > kMaxWorkspace3dBytes) {
        err = "workspace3d file exceeds maximum size (" + std::to_string(kMaxWorkspace3dBytes) + " bytes)"; return false;
    }
    std::string content;
    content.reserve(static_cast<std::size_t>(st.st_size));
    std::array<char, 8192> buf{};
    for (;;) {
        const ssize_t n = ::read(g.fd, buf.data(), buf.size());
        if (n < 0) { if (errno == EINTR) continue; err = "failed reading workspace3d file"; return false; }
        if (n == 0) break;
        if (content.size() + static_cast<std::size_t>(n) > kMaxWorkspace3dBytes) {
            err = "workspace3d file exceeds maximum size (" + std::to_string(kMaxWorkspace3dBytes) + " bytes)"; return false;
        }
        content.append(buf.data(), static_cast<std::size_t>(n));
    }
    return parse_workspace3d_json(content, out, err);
}

} // namespace vzlab::bench::d3d

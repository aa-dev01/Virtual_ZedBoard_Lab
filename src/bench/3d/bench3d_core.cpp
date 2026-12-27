#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/board_power.hpp"
#include "bench/3d/control_client.hpp"
#include "bench/3d/deck_layout.hpp"
#include "bench/3d/highlight_bus.hpp"
#include "bench/3d/hud_layout.hpp"
#include "bench/3d/label_layout.hpp"
#include "bench/3d/lighting.hpp"
#include "bench/3d/onboarding.hpp"
#include "bench/3d/png_writer.hpp"
#include "bench/3d/scope_markers.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/3d/studio_settings.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/top_bar_plan.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/3d/workspace3d.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cerrno>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <iostream>
#include <limits>
#include <numeric>
#include <poll.h>
#include <sstream>
#include <sys/socket.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace vzlab::bench::d3d {
namespace {

bool write_all_fd(int fd, const void* buf, std::size_t len) noexcept {
    const auto* p = static_cast<const uint8_t*>(buf);
    std::size_t w = 0u;
    while (w < len) {
        const ssize_t n = ::write(fd, p + w, len - w);
        if (n < 0) { if (errno == EINTR) continue; return false; }
        if (n == 0) { errno = EIO; return false; }
        w += static_cast<std::size_t>(n);
    }
    return true;
}

bool stage_atomic_temp(const std::filesystem::path& dir, const char* prefix, const void* data, std::size_t len,
                       std::string& out_tmp, std::string& err, const char* what) {
    out_tmp.clear();
    std::error_code ec;
    const auto tdir = dir.empty() ? std::filesystem::path(".") : dir;
    if (!dir.empty()) {
        std::filesystem::create_directories(dir, ec);
        if (ec) { err = std::string("failed to create ") + what + " directory: " + ec.message(); return false; }
    }
    std::string tmpl = (tdir / prefix).string();
    const int fd = ::mkstemp(tmpl.data());
    if (fd < 0) { err = std::string("failed to create temporary ") + what + " file: " + std::strerror(errno); return false; }
    if (::fchmod(fd, 0600) != 0) {
        const int e = errno; (void)::close(fd); (void)::unlink(tmpl.c_str());
        err = std::string("failed to set 0600 mode: ") + std::strerror(e); return false;
    }
    const bool wok = write_all_fd(fd, data, len);
    const int we = wok ? 0 : errno;
    const bool cok = (::close(fd) == 0);
    const int ce = cok ? 0 : errno;
    if (!wok || !cok) {
        (void)::unlink(tmpl.c_str());
        err = std::string(wok ? "failed closing " : "failed writing ") + what + ": " + std::strerror(wok ? ce : we);
        return false;
    }
    out_tmp = std::move(tmpl);
    return true;
}

bool contains_icase(std::string_view hay, std::string_view needle) noexcept {
    if (needle.empty() || hay.size() < needle.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j)
            if (std::tolower(static_cast<unsigned char>(hay[i + j])) != std::tolower(static_cast<unsigned char>(needle[j]))) { ok = false; break; }
        if (ok) return true;
    }
    return false;
}

bool is_cancelled(const std::atomic<bool>* c) noexcept { return c && c->load(std::memory_order_acquire); }

void wait_readable_or_cancel(int fd, const std::atomic<bool>* cancel) {
    if (!cancel) return;
    for (;;) {
        if (is_cancelled(cancel)) throw ipc::Error("connection cancelled");
        pollfd pfd{fd, POLLIN, 0};
        const int rc = ::poll(&pfd, 1, 25);
        if (rc > 0 || (rc < 0 && errno != EINTR)) return;
    }
}

} // namespace

// ============================================================================
// 1. VerifiedControlClient (IPC v11 + v12 Visual + VGA)
// ============================================================================
VerifiedControlClient::VerifiedControlClient(const std::filesystem::path& path, const std::atomic<bool>* cancel) {
    ipc::Message hello{};
    connect_v11_session(path, hello, cancel);
    const uint32_t vgen = ipc::visual_generation_tag(hello.generation);
    if (vgen == 0u || is_cancelled(cancel)) {
        visual_mapping_.reset(); visual_attached_ = false;
        if (is_cancelled(cancel)) { close(); throw ipc::Error("connection cancelled"); }
        return;
    }
    std::string err; uint32_t caps = 0u;
    const auto out = ipc::request_board_visual_shared_ex(socket_.value, vgen, visual_mapping_, 250, err, &caps);
    if (out == ipc::BoardVisualAttachOutcome::Attached) {
        visual_attached_ = true;
        if ((caps & ipc::kBoardVisualAttachCapVga) != 0u && !is_cancelled(cancel)) try_attach_vga(vgen, cancel);
        return;
    }
    visual_mapping_.reset(); visual_attached_ = false;
    if (out == ipc::BoardVisualAttachOutcome::Rejected) {
        if (!err.empty()) std::cerr << "vzlab-bench-3d: IPC v12 visual channel rejected (" << err << "); continuing in IPC v11 mode\n";
        return;
    }
    if (!err.empty()) std::cerr << "vzlab-bench-3d: IPC v12 visual channel unavailable (" << err << "); reconnecting cleanly in IPC v11 mode\n";
    close(); shared_ = ipc::Shared{};
    if (is_cancelled(cancel)) throw ipc::Error("connection cancelled");
    ipc::Message v11_hello{};
    connect_v11_session(path, v11_hello, cancel);
}

bool VerifiedControlClient::read_visual(ipc::BoardVisualState& out) const noexcept {
    return visual_attached_ && visual_mapping_.region != nullptr && ipc::read_board_visual(*visual_mapping_.region, out);
}
void VerifiedControlClient::close() noexcept {
    vga_mapping_.reset(); vga_attached_ = false; visual_mapping_.reset(); visual_attached_ = false; socket_ = ipc::Fd{};
}
bool VerifiedControlClient::send(ipc::Message m) { m.generation = generation(); return ipc::send(socket_.value, m); }
std::vector<ipc::Message> VerifiedControlClient::receive() {
    std::vector<ipc::Message> msgs; ipc::Message msg{};
    for (;;) {
        drain_late_visual_attach_replies();
        if (!ipc::receive(socket_.value, msg)) break;
        if (msg.generation != generation()) throw ipc::Error("stale acknowledgement generation");
        msgs.push_back(msg);
    }
    return msgs;
}
bool VerifiedControlClient::snapshot(ipc::Snapshot& out) { ipc::drain(event_fd()); return ipc::latest(region(), generation(), out); }

void VerifiedControlClient::connect_v11_session(const std::filesystem::path& path, ipc::Message& hello, const std::atomic<bool>* cancel) {
    if (is_cancelled(cancel)) throw ipc::Error("connection cancelled");
    socket_ = ipc::connect(path);
    struct ucred cred{}; socklen_t len = sizeof(cred);
    if (::getsockopt(socket_.value, SOL_SOCKET, SO_PEERCRED, &cred, &len) != 0 || len != sizeof(cred) || cred.uid != ::geteuid()) {
        socket_ = ipc::Fd{}; throw ipc::Error("untrusted socket peer UID");
    }
    wait_readable_or_cancel(socket_.value, cancel);
    hello = ipc::Message{};
    shared_ = ipc::receive_shared(socket_.value, 2, hello);
}

void VerifiedControlClient::try_attach_vga(uint32_t gen, const std::atomic<bool>* cancel) noexcept {
    using Clk = std::chrono::steady_clock;
    const auto dl = Clk::now() + std::chrono::milliseconds(250);
    std::string err;
    for (;;) {
        if (is_cancelled(cancel)) break;
        const int rem = std::clamp<int>(static_cast<int>(std::chrono::ceil<std::chrono::milliseconds>(dl - Clk::now()).count()), 1, 250);
        uint32_t st = 0u; err.clear();
        const auto out = ipc::request_vga_visual_shared_ex(socket_.value, gen, vga_mapping_, rem, err, &st);
        if (out == ipc::BoardVisualAttachOutcome::Attached && static_cast<bool>(vga_mapping_)) { vga_attached_ = true; return; }
        if (out == ipc::BoardVisualAttachOutcome::Rejected && st == static_cast<uint32_t>(-static_cast<int>(ipc::Status::again))) {
            const auto now = Clk::now();
            if (now < dl && !is_cancelled(cancel)) {
                std::this_thread::sleep_for(std::min<Clk::duration>(std::chrono::milliseconds(5), dl - now));
                if (Clk::now() < dl) continue;
            }
        }
        break;
    }
    vga_mapping_.reset(); vga_attached_ = false;
    std::cerr << "vzlab-bench-3d: VGA monitor channel unavailable (" << (err.empty() ? "attach failed" : err) << "); continuing without VGA\n";
}

void VerifiedControlClient::drain_late_visual_attach_replies() const noexcept {
    static_assert(sizeof(ipc::VgaVisualAttachReply) == sizeof(ipc::BoardVisualAttachReply));
    if (!socket_) return;
    for (;;) {
        ipc::BoardVisualAttachReply peek{}; ssize_t pn = -1;
        do { pn = ::recv(socket_.value, &peek, sizeof(peek), MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT); } while (pn < 0 && errno == EINTR);
        if (pn != static_cast<ssize_t>(sizeof(peek)) || (peek.magic_value != ipc::kBoardVisualAttachMagic && peek.magic_value != ipc::kVgaAttachMagic)) return;
        ipc::BoardVisualAttachReply disc{}; iovec data{&disc, sizeof(disc)};
        alignas(cmsghdr) char ctrl[CMSG_SPACE(8 * sizeof(int))]{};
        msghdr pkt{}; pkt.msg_iov = &data; pkt.msg_iovlen = 1; pkt.msg_control = ctrl; pkt.msg_controllen = sizeof(ctrl);
        ssize_t got = -1;
        do { got = ::recvmsg(socket_.value, &pkt, MSG_DONTWAIT | MSG_CMSG_CLOEXEC); } while (got < 0 && errno == EINTR);
        if (got < 0) return;
        for (auto* c = CMSG_FIRSTHDR(&pkt); c; c = CMSG_NXTHDR(&pkt, c))
            if (c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS) {
                const std::size_t n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
                const auto* raw = reinterpret_cast<const unsigned char*>(CMSG_DATA(c));
                for (std::size_t i = 0; i < n; ++i) { int fd = -1; std::memcpy(&fd, raw + i * sizeof(int), sizeof(int)); if (fd >= 0) ::close(fd); }
            }
        if (got == 0) return;
    }
}

// ============================================================================
// 2. Deck Layout, Top Bar Plan, HUD Allocator & Workbench Rects
// ============================================================================
DeckBusReadout format_deck_bus_readout(uint8_t val, uint8_t xm, uint8_t zm) noexcept {
    DeckBusReadout out{}; std::size_t k = 0u;
    for (int bit = 7; bit >= 0; --bit) {
        if (bit == 3) out.bin[k++] = ' ';
        const unsigned m = 1u << static_cast<unsigned>(bit);
        out.bin[k++] = (xm & m) ? 'X' : ((zm & m) ? 'Z' : ((val & m) ? '1' : '0'));
    }
    static constexpr char kHex[] = "0123456789ABCDEF";
    out.hex[0] = '0'; out.hex[1] = 'x';
    for (int nib = 1; nib >= 0; --nib) {
        const unsigned sh = static_cast<unsigned>(nib) * 4u, m = 0xFu << sh;
        out.hex[static_cast<std::size_t>(3 - nib)] = (xm & m) ? 'X' : ((zm & m) ? 'Z' : kHex[(val >> sh) & 0xFu]);
    }
    if ((xm | zm) != 0u) { out.dec[0] = '?'; }
    else { std::snprintf(out.dec, sizeof(out.dec), "%u", static_cast<unsigned>(val)); }
    return out;
}

Rect DeckZoneRects::bit_column(int i) const noexcept {
    const int c = std::clamp(i, 0, 7);
    return {bits.x + bit_legend_w + c * bit_col_w + (c >= 4 ? nibble_gap : 0.0f), bits.y, bit_col_w, bits.h};
}
Rect DeckZoneRects::dpad_key(int dir) const noexcept {
    return dir == kDpadCenter ? Rect{dpad.x + (dpad.w - dpad_center_d) * 0.5f, dpad.y + (dpad.h - dpad_center_d) * 0.5f, dpad_center_d, dpad_center_d} : dpad_hit(dir);
}
Rect DeckZoneRects::dpad_hit(int dir) const noexcept {
    constexpr std::array<std::array<int, 2>, 5> kOff{{{1, 1}, {1, 2}, {0, 1}, {2, 1}, {1, 0}}};
    const auto [ox, oy] = kOff[(dir >= 0 && dir <= 4) ? static_cast<std::size_t>(dir) : 0u];
    return {dpad.x + ox * dpad_lobe, dpad.y + oy * dpad_lobe, dpad_lobe, dpad_lobe};
}
Rect DeckZoneRects::rack_bay(int b) const noexcept {
    const int i = std::clamp(b, 0, 3);
    if (rack == DeckRack::Row) { const float bw = (pmod_rack.w - rack_gap * 3.f) * 0.25f; return {pmod_rack.x + i * (bw + rack_gap), pmod_rack.y, bw, pmod_rack.h}; }
    if (rack == DeckRack::Grid) {
        const float bw = (pmod_rack.w - rack_gap) * 0.5f, bh = (pmod_rack.h - rack_gap_y) * 0.5f;
        return {pmod_rack.x + (i % 2) * (bw + rack_gap), pmod_rack.y + (i / 2) * (bh + rack_gap_y), bw, bh};
    }
    return pmod_rack;
}
Rect DeckZoneRects::bay_header(int b) const noexcept {
    if (rack == DeckRack::Overflow) return {};
    const Rect bay = rack_bay(b);
    const float hw = pin_pitch * 6.f + housing_pad * 2.f, hh = pin_pitch * 2.f + housing_pad * 2.f;
    return {bay.x + (bay.w - hw) * 0.5f, bay.y + bay_pad + bay_label_h + bay_inner_gap, hw, hh};
}

DeckZoneRects compute_deck_zones(float dw, float dh, float us) noexcept {
    using namespace detail_deck;
    DeckZoneRects z{};
    const float s = (std::isfinite(us) && us > 0.f) ? std::clamp(us, 0.5f, 4.f) : 1.f;
    const float W = (std::isfinite(dw) ? std::max(0.f, dw) : 0.f) / s, H = (std::isfinite(dh) ? std::max(0.f, dh) : 0.f) / s;
    const bool tall = H >= kTallRowsMinH;
    const RowSizes rows = tall ? kTallRows : kShortRows;
    const float lobe_p = tall ? std::clamp(std::floor((H - kPadYMin) / 3.f), kDpadLobeMin, kDpadLobe) : kDpadLobeMin;
    const float rgap = std::clamp(std::floor((H - kPadYMin * 2.f - rows.bare()) / 3.f), kRowGapMin, kRowGap);
    const float rh = rows.bare() + rgap * 3.f, py = std::min(kPadYPref, std::floor((H - rh) * 0.5f));
    if (py < kPadYMin || H < kDpadLobeMin * 3.f || W < 240.f) return z;

    const float ppref = std::clamp(std::floor((H - 2.f * kPadYMin - kBayPad * 2.f - kBayLabelH - kBayInnerGap - kHousingPad * 2.f) * 0.5f), kPinPitchMin, kPinPitchPref);
    auto bay_w = [](float p) noexcept { return p * 6.f + kHousingPad * 2.f + kBayPad * 2.f; };
    auto rmin_of = [&](DeckRack r) noexcept { return r == DeckRack::Row ? (bay_w(kPinPitchMin) * 4.f + kBayGapMin * 3.f) : (r == DeckRack::Grid ? (kGridBayW * 2.f + kGridGapX) : kOverflowW); };
    struct Plan { DeckReadout ro; DeckRack rk; float px, zg, hw, cm, nm; };
    static constexpr std::array<Plan, 7> kP{{
        {DeckReadout::HexDec, DeckRack::Row, kPadXWide, 28, kHeaderFullW, kColMin, kNibbleMin},
        {DeckReadout::Hex, DeckRack::Row, kPadXWide, 24, kHeaderHexW, kColMin, kNibbleMin},
        {DeckReadout::Hex, DeckRack::Row, kPadXTight, 16, kHeaderHexW, kColMin, kNibbleMin},
        {DeckReadout::Hex, DeckRack::Grid, kPadXTight, 16, kHeaderHexW, kColMin, kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Grid, 10, 12, kHeaderNameW, kColMin, kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Overflow, 8, 8, kHeaderNameW, kColMinCompact, kNibbleMin},
        {DeckReadout::Hidden, DeckRack::Overflow, 4, 4, 0, kColMinCompact - 2.f, kNibbleMinCompact},
    }};
    const Plan* ch = nullptr; float nmin = 0.f;
    for (const Plan& p : kP) {
        const float lb = p.rk == DeckRack::Overflow ? kDpadLobeMin : lobe_p;
        const float need = p.px * 2.f + p.hw + p.cm * 8.f + p.nm + p.zg * 2.f + lb * 3.f + rmin_of(p.rk);
        if (need <= W + 0.01f) { ch = &p; nmin = need; break; }
    }
    if (!ch) return z;

    const float lobe = ch->rk == DeckRack::Overflow ? kDpadLobeMin : lobe_p, plate = lobe * 3.f;
    const float bmin = ch->hw + ch->cm * 8.f + ch->nm, bpref = ch->hw + kColPref * 8.f + kNibblePref;
    const float rmin = rmin_of(ch->rk), rpref = ch->rk == DeckRack::Row ? (bay_w(ppref) * 4.f + kBayGapPref * 3.f) : rmin;
    float ex = W - nmin;
    const float bg = std::min(ex, bpref - bmin); ex -= bg;
    const float rg = std::min(ex, rpref - rmin); ex -= rg;
    const float gg = std::max(0.f, std::min(ex * 0.5f, kZoneGapMax - ch->zg)); ex -= gg * 2.f;
    const float bt = bpref > bmin ? bg / (bpref - bmin) : 0.f, rt = rpref > rmin ? rg / (rpref - rmin) : 0.f;
    const float cw = ch->cm + (kColPref - ch->cm) * bt, nib = ch->nm + (kNibblePref - ch->nm) * bt, bw = ch->hw + cw * 8.f + nib;
    const float rw = rmin + rg, zg = ch->zg + gg, px = ch->px + std::max(0.f, std::floor(ex * 0.5f));

    float x = px, ry = std::floor((H - rh) * 0.5f);
    z.bits = {x * s, ry * s, bw * s, rh * s};
    z.row_ld = {x * s, ry * s, bw * s, rows.ld * s}; ry += rows.ld + rgap;
    z.row_ruler = {x * s, ry * s, bw * s, rows.ruler * s}; ry += rows.ruler + rgap;
    z.row_sw = {x * s, ry * s, bw * s, rows.sw * s}; ry += rows.sw + rgap;
    z.row_pin = {x * s, ry * s, bw * s, rows.pin * s}; x += bw + zg;
    z.readout = ch->ro; z.switch_w = rows.switch_w * s; z.lamp_r = rows.lamp_r * s;
    const float pl_y = std::floor((H - plate) * 0.5f);
    z.dpad = {x * s, pl_y * s, plate * s, plate * s}; z.dpad_lobe = lobe * s; z.dpad_center_d = std::round(lobe * kDpadCenterFrac) * s;
    x += plate + zg; z.rack = ch->rk; z.housing_pad = kHousingPad * s;
    if (ch->rk == DeckRack::Row) {
        const float pt = std::floor(kPinPitchMin + (ppref - kPinPitchMin) * rt);
        const float rkh = kBayPad * 2.f + kBayLabelH + kBayInnerGap + pt * 2.f + kHousingPad * 2.f;
        z.pmod_rack = {x * s, std::floor((H - rkh) * 0.5f) * s, rw * s, rkh * s};
        z.rack_gap = (kBayGapMin + (kBayGapPref - kBayGapMin) * rt) * s;
        z.pin_pitch = pt * s; z.bay_label_h = kBayLabelH * s; z.bay_pad = kBayPad * s; z.bay_inner_gap = kBayInnerGap * s;
    } else if (ch->rk == DeckRack::Grid) {
        const float rkh = (kGridLabelH + kGridInnerGap + kGridPitch * 2.f + kHousingPad * 2.f) * 2.f + kGridGapY;
        z.pmod_rack = {x * s, std::floor((H - rkh) * 0.5f) * s, rw * s, rkh * s};
        z.rack_gap = kGridGapX * s; z.rack_gap_y = kGridGapY * s; z.pin_pitch = kGridPitch * s;
        z.bay_label_h = kGridLabelH * s; z.bay_inner_gap = kGridInnerGap * s;
    } else z.pmod_rack = {x * s, pl_y * s, kOverflowW * s, plate * s};
    z.row_gap = rgap * s; z.bit_legend_w = ch->hw * s; z.bit_col_w = cw * s;
    z.nibble_gap = nib * s; z.pad_x = px * s; z.pad_y = py * s; z.valid = true;
    return z;
}

DeckPinStyle deck_pmod_pin_style(const ipc::PmodPinVisual& pv, bool hv) noexcept {
    if (!hv) return {};
    const DeckPinBody b = pv.level == ipc::PmodPinLevel::kHigh ? DeckPinBody::High
                        : pv.level == ipc::PmodPinLevel::kX ? DeckPinBody::X
                        : pv.level == ipc::PmodPinLevel::kZ ? DeckPinBody::Z : DeckPinBody::Low;
    return {b, static_cast<float>(pv.activity_q8) / 255.0f, pv.fault != ipc::PmodPinFault::kNone};
}

bool HudRegionAllocator::overlaps_reserved(const HudRect& r) const noexcept {
    for (const HudRect& f : reserved_) if (r.overlaps(f)) return true;
    return false;
}
std::optional<HudRect> HudRegionAllocator::place_card(float w, float h, const HudPoint& anc, const HudPoint& cur, float elbow) const noexcept {
    if (!(w > 0.f) || !(h > 0.f)) return std::nullopt;
    const HudRect area{bounds_.x0 + margin_, bounds_.y0 + margin_, bounds_.x1 - margin_, bounds_.y1 - margin_};
    if (area.width() < w || area.height() < h) return std::nullopt;
    std::optional<HudRect> best; float bsc = 1e30f;
    auto consider = [&](const HudRect& r, float pen) noexcept {
        if (overlaps_reserved(r) || r.inflated(7.f).contains(cur.x, cur.y) || r.inflated(7.f).contains(anc.x, anc.y)) return;
        const float cx = (r.x0 + r.x1) * 0.5f, cy = (r.y0 + r.y1) * 0.5f;
        const float sc = (cx-anc.x)*(cx-anc.x) + (cy-anc.y)*(cy-anc.y) + pen - 0.25f * ((cx-cur.x)*(cx-cur.x) + (cy-cur.y)*(cy-cur.y));
        if (sc < bsc) { bsc = sc; best = r; }
    };
    for (const auto& [dx, dy] : std::array<std::array<float, 2>, 4>{{{1, -1}, {1, 1}, {-1, -1}, {-1, 1}}})
        consider(HudRect::from_size(std::clamp(dx > 0 ? anc.x + elbow : anc.x - elbow - w, area.x0, std::max(area.x0, area.x1 - w)),
                                    std::clamp(dy > 0 ? anc.y + elbow * 0.5f : anc.y - elbow * 0.5f - h, area.y0, std::max(area.y0, area.y1 - h)), w, h), 0.f);
    if (best) return best;
    for (int iy = 0; iy <= 12; ++iy) for (int ix = 0; ix <= 12; ++ix)
        consider(HudRect::from_size(area.x0 + (area.width() - w) * (ix / 12.f), area.y0 + (area.height() - h) * (iy / 12.f), w, h), 1e6f);
    return best;
}

namespace {
void measure_bar(TopBarPlan& p, const TopBarMetrics& m) noexcept {
    p.left_w = p.edge_pad + m.mark + (p.show_wordmark ? m.wordmark_gap + m.wordmark : 0.f) + m.mark_gap + (p.tabs_full ? m.tabs : m.tabs_compact);
    p.center_w = (p.run_label ? m.run : m.transport_btn) + 2.f * (m.transport_gap + m.transport_btn) + m.readout_gap + m.clock
               + (p.show_cycles ? m.readout_inner_gap + m.cycles : 0.f) + m.readout_inner_gap + (p.speed_text ? m.speed : m.speed_glyph);
    const float sw = p.status_text ? m.status_short : (p.show_source ? m.status_source : m.status_dot);
    p.right_w = (p.show_design_name ? m.project : m.icon_btn) + m.project_gap + sw + m.status_gap
              + (p.show_search ? (p.search_field ? m.search_field : m.icon_btn) + m.icon_gap : 0.f) + 3.f * m.icon_btn + 2.f * m.icon_gap + p.edge_pad;
    p.est_total_w = p.left_w + 2.f * m.zone_gap + p.center_w + p.right_w;
    p.free_w = p.effective_w - (p.left_w + p.center_w + p.right_w);
}
} // namespace

float top_bar_min_width(const TopBarMetrics& m) noexcept {
    TopBarPlan p{}; p.edge_pad = m.edge_pad;
    p.search_field = p.show_wordmark = p.show_design_name = p.show_cycles = p.speed_text = p.status_text = p.run_label = p.tabs_full = p.show_search = p.show_source = false;
    measure_bar(p, m); return p.est_total_w;
}
TopBarTier top_bar_tier_for(float e) noexcept {
    return e >= kTopBarWideBreakpointPt ? TopBarTier::Wide : e >= 1360.f ? TopBarTier::Full : e >= 1160.f ? TopBarTier::Medium : e >= kTopBarRunIconBreakpointPt ? TopBarTier::Compact : TopBarTier::Ultra;
}
TopBarPlan plan_top_bar(float lw, float us, const TopBarMetrics& m) noexcept {
    const float sc = (std::isfinite(us) && us > 0.25f) ? us : 1.f;
    const float eff = ((std::isfinite(lw) && lw > 0.f) ? lw : 0.f) / sc;
    TopBarPlan p{}; p.effective_w = eff; p.tier = top_bar_tier_for(eff);
    const bool wide = p.tier == TopBarTier::Wide;
    p.edge_pad = wide ? m.edge_pad_wide : m.edge_pad; p.search_field = p.show_wordmark = wide;
    p.run_label = eff >= kTopBarRunIconBreakpointPt;
    measure_bar(p, m);
    auto fits = [&]() noexcept { return p.est_total_w <= eff + 0.01f; };
    auto comf = [&]() noexcept { return p.est_total_w + kTopBarComfortFrac * eff <= eff + 0.01f; };
    for (bool* f : {&p.search_field, &p.show_wordmark, &p.show_design_name, &p.show_cycles, &p.speed_text, &p.status_text})
        if (!comf() && *f) { *f = false; measure_bar(p, m); }
    for (bool* f : {&p.run_label, &p.tabs_full, &p.show_search, &p.show_source})
        if (!fits() && *f) { *f = false; measure_bar(p, m); }
    p.fits = fits();
    return p;
}
std::string top_bar_status_text(SessionSource src, std::string_view st, std::string_view des, bool show_d, bool with_s) {
    constexpr std::string_view kSep = " \xC2\xB7 ";
    std::string out;
    if (show_d && !des.empty() && src != SessionSource::Offline) { out.append(des); out.append(kSep); }
    out.append(session_source_label(src));
    if (with_s && src != SessionSource::Offline && !st.empty()) { out.append(kSep); out.append(st); }
    return out;
}

QualityTier select_tier(std::string_view ren, bool force_sw) noexcept {
    if (force_sw) return QualityTier::Software;
    for (std::string_view tok : {"llvmpipe", "softpipe", "swrast", "swiftshader"}) if (contains_icase(ren, tok)) return QualityTier::Software;
    return QualityTier::Gpu;
}
std::optional<WorkspaceMode> parse_workspace_mode(std::string_view s) noexcept {
    for (WorkspaceMode m : {WorkspaceMode::Bench, WorkspaceMode::Scope, WorkspaceMode::Video})
        if (const auto nm = workspace_mode_name(m); s.size() == nm.size() && contains_icase(s, nm)) return m;
    return std::nullopt;
}
WorkbenchRects compute_workbench_rects(const WorkbenchLayoutState& st, float ww, float wh, float dpi) noexcept {
    const float sc = std::clamp(std::isfinite(dpi) ? dpi : 1.f, 0.75f, 3.f);
    const float mvw = 320.f * sc, mvh = 220.f * sc, sp = 5.f * sc, mdw = 300.f * sc, mpw = 260.f * sc, mdh = 100.f * sc, mth = 24.f * sc, msw = 240.f * sc, mdk = 48.f * sc;
    const float sw = std::isfinite(ww) ? std::max(0.f, ww) : 0.f, sh = std::isfinite(wh) ? std::max(0.f, wh) : 0.f, lw = sw / sc;
    const bool prop = lw < kProportionalBreakpointPt - 0.5f;
    const float dtop = st.top_bar_px * sc, top_h = (sh >= mvh + mth) ? std::clamp(dtop, mth, sh - mvh) : std::min(dtop, sh * 0.15f);
    const float ah = std::max(0.f, sh - top_h);
    float rw = 0.f, rsw = 0.f;
    if (st.right_open) {
        const float md = prop ? mpw : mdw, mr = std::max(0.f, sw - mvw - sp);
        float des = (std::isfinite(st.right_px) ? st.right_px : 360.f) * sc;
        if (prop) des = std::min(des, kRightDrawerMaxFrac * sw);
        if (mr >= md) { rw = std::clamp(des, md, mr); rsw = sp; }
    }
    float side_w = 0.f;
    if (st.mode == WorkspaceMode::Video && !st.vga_popped_out) {
        const float des = std::max(0.f, std::isfinite(st.side_stage_px) ? st.side_stage_px : 560.f) * sc * std::min(1.f, lw / kProportionalBreakpointPt);
        const float min_s = std::max(mvw, kVideoMinSafeFrac * sw);
        float room = sw - rw - rsw - min_s;
        if (room < msw && rw > 0.f) { rw = rsw = 0.f; room = sw - min_s; }
        if (room >= msw) side_w = std::clamp(des, msw, room);
    }
    const float lcw = std::max(0.f, sw - side_w - rw - rsw);
    float dh = 0.f;
    if (st.deck_open) {
        if (const float md = std::max(0.f, ah - mvh); md >= mdk) {
            float pr = std::isfinite(st.deck_px) ? st.deck_px : 144.f;
            if (lw < kDeckCompactBreakpointPt - 0.5f) pr = std::min(pr, kDeckCompactPx);
            dh = std::clamp(pr * sc, mdk, md);
        }
    }
    float bh = 0.f, bsh = 0.f;
    if (st.bottom_open) {
        if (const float mb = std::max(0.f, ah - dh - mvh - sp); mb >= 60.f * sc) {
            const float hi = std::min(mb, std::max(kBottomDrawerMaxFrac * ah, std::min(mdh, mb)));
            bh = std::clamp((std::isfinite(st.bottom_px) ? st.bottom_px : 470.f) * sc, std::min(mdh, hi), hi);
            bsh = sp;
        }
    }
    const float vh = std::max(0.f, ah - dh - bh - bsh), cw = (rw > 0.f && side_w <= 0.f) ? lcw + rsw : lcw;
    WorkbenchRects r{};
    r.top_bar = {0, 0, sw, top_h}; r.safe_viewport = {0, top_h, lcw, vh};
    r.viewport = st.full_bleed ? Rect{0, 0, sw, sh} : r.safe_viewport;
    if (dh > 0.f) r.deck = {0, top_h + vh, cw, dh};
    if (bh > 0.f) { r.bottom_splitter = {0, top_h + vh + dh, cw, bsh}; r.bottom_drawer = {0, top_h + vh + dh + bsh, cw, bh}; }
    if (side_w > 0.f) r.side_stage = {lcw, top_h, side_w, ah};
    if (rw > 0.f) { r.right_splitter = {lcw + side_w, top_h, rsw, ah}; r.right_drawer = {lcw + side_w + rsw, top_h, rw, ah}; }
    return r;
}

// ============================================================================
// 3. AR Label Layout & Bus Grouping
// ============================================================================
namespace {
constexpr std::array<const char*, 5> kBtnNames{"BTNC", "BTND", "BTNL", "BTNR", "BTNU"};
constexpr std::array<const char*, 4> kBayNames{"JA", "JB", "JC", "JD"};
std::string pin_name(ArPinGroup g, int p) {
    switch (g) {
    case ArPinGroup::Switch: return "SW" + std::to_string(p);
    case ArPinGroup::Led:    return "LD" + std::to_string(p);
    case ArPinGroup::Button: return (p >= 0 && p < 5) ? kBtnNames[static_cast<std::size_t>(p)] : "BTN";
    case ArPinGroup::Pmod:   return (p >= 0 && p < 4) ? kBayNames[static_cast<std::size_t>(p)] : "Pmod";
    case ArPinGroup::Vga:    return "J10 VGA";
    case ArPinGroup::Clock:  return "GCLK";
    }
    return {};
}
std::string rng_lbl(const std::string& p, int a, int b) { return p + "(" + std::to_string(a) + ":" + std::to_string(b) + ")"; }
int crossings(const ArMarginRequest& q, ArSide side, const ArRect& bd, const std::vector<ArRect>& pts) noexcept {
    const float xa = side == ArSide::Left ? bd.x0 : q.ax, xb = side == ArSide::Left ? q.ax : bd.x1;
    int n = 0;
    for (const ArRect& r : pts)
        if (q.ay >= r.y0 && q.ay <= r.y1 && !(q.ax >= r.x0 && q.ax <= r.x1) && r.x1 > xa && r.x0 < xb) ++n;
    return n;
}
bool fits_g(const ArMarginRequest& q, float gw) noexcept { return q.w <= gw + 0.01f || (q.w2 > 0.f && q.h2 > 0.f && q.w2 <= gw + 0.01f); }

std::vector<std::size_t> stack_gutter(
    const std::vector<ArMarginRequest>& reqs, const std::vector<std::size_t>& ord, ArSide side,
    float x0, float x1, const ArRect& safe, const std::vector<ArRect>& hud,
    const ArMarginParams& p, std::vector<ArMarginPlacement>& out, std::size_t& vis) {
    std::vector<std::size_t> ov, pl;
    float cy = safe.y0; const float gw = x1 - x0;
    for (std::size_t idx : ord) {
        const auto& q = reqs[idx];
        const bool wr = q.w > gw + 0.01f && q.w2 > 0.f && q.h2 > 0.f && q.w2 <= gw + 0.01f;
        const float qw = wr ? q.w2 : q.w, qh = wr ? q.h2 : q.h;
        if (vis >= p.max_visible || qw > gw + 0.01f || qh > safe.h()) { ov.push_back(idx); continue; }
        const float rx0 = side == ArSide::Left ? x1 - qw : x0;
        float y = std::max(q.ay - qh * 0.5f, cy);
        for (int g = 0; g < 16; ++g) {
            bool mv = false;
            for (const ArRect& hr : hud) if (ArRect{rx0, y, rx0 + qw, y + qh}.overlaps(hr, p.spacing)) { y = hr.y1 + p.spacing; mv = true; }
            if (!mv) break;
        }
        if (y + qh > safe.y1 + 0.01f) { ov.push_back(idx); continue; }
        out[idx].visible = out[idx].margin = true; out[idx].wrapped = wr; out[idx].side = side;
        out[idx].rect = {rx0, y, rx0 + qw, y + qh};
        cy = y + qh + p.spacing; pl.push_back(idx); ++vis;
    }
    for (std::size_t k = pl.size(); k-- > 0;) {
        auto& o = out[pl[k]]; const float ph = o.rect.h(), wy0 = std::max(safe.y0, reqs[pl[k]].ay - ph * 0.5f);
        if (o.rect.y0 <= wy0 + 0.01f) continue;
        const float ny0 = std::max(wy0, k == 0 ? safe.y0 : out[pl[k - 1]].rect.y1 + p.spacing);
        const ArRect r{o.rect.x0, ny0, o.rect.x1, ny0 + ph};
        bool clash = false;
        for (const ArRect& hr : hud) clash |= r.overlaps(hr, p.spacing);
        if (!clash && ny0 < o.rect.y0) o.rect = r;
    }
    return ov;
}
void place_fallback(const std::vector<ArMarginRequest>& reqs, const std::vector<std::size_t>& idxs, const ArRect& safe,
                    std::vector<ArRect> obs, const ArMarginParams& p, std::size_t max_v, std::vector<ArMarginPlacement>& out) {
    if (idxs.empty() || max_v == 0u) return;
    std::vector<ArLabelRequest> fb; fb.reserve(idxs.size());
    for (std::size_t i : idxs) {
        const auto& q = reqs[i];
        fb.push_back({q.id, q.ax, q.ay, q.is_bus ? q.span_x0 : q.ax, q.is_bus ? q.span_x1 : q.ax, q.span_y0, q.span_y1, q.w, q.h, q.prefer, q.priority, q.is_bus});
        if (q.part.w() > 0.f && q.part.h() > 0.f) obs.push_back(q.part);
    }
    ArLayoutParams lp = p.fallback; lp.max_visible = std::min(lp.max_visible, max_v);
    const auto pl = solve_ar_labels(fb, safe, obs, lp);
    for (std::size_t k = 0; k < pl.size(); ++k) {
        auto& o = out[idxs[k]];
        o.visible = pl[k].visible; o.margin = false; o.rect = pl[k].rect; o.side = pl[k].side;
        o.attach_x = o.elbow_x = pl[k].attach_x; o.attach_y = o.elbow_y = pl[k].attach_y;
    }
}
} // namespace

std::string ar_bit_label(const std::string& p, int bit, int tot, ArRange r) {
    return (r == ArRange::Unspecified && tot <= 1 && bit == 0) ? p : (p + "(" + std::to_string(bit) + ")");
}
std::string deck_label_suffix(const std::string& l) {
    if (l.empty() || l.back() != ')') return {};
    const auto o = l.rfind('(');
    return (o == std::string::npos || o == 0u) ? std::string{} : l.substr(o);
}
std::vector<DeckPortSpan> deck_port_spans(const std::array<ArPinBit, 8>& cols, const std::array<int, 8>& tot) {
    std::vector<DeckPortSpan> out;
    for (int i = 0; i < 8;) {
        const auto& f = cols[static_cast<std::size_t>(i)];
        DeckPortSpan sp{i, i, !f.port.empty(), {}, {}};
        if (!sp.bound) { out.push_back(sp); ++i; continue; }
        int dir = 0, j = i + 1;
        while (j < 8) {
            const int d = cols[static_cast<std::size_t>(j)].port_bit - cols[static_cast<std::size_t>(j - 1)].port_bit;
            if (cols[static_cast<std::size_t>(j)].port != f.port || (d != 1 && d != -1) || (dir != 0 && d != dir)) break;
            dir = d; ++j;
        }
        sp.last_col = j - 1;
        if (j - i >= 2) {
            const int a = f.port_bit, b = cols[static_cast<std::size_t>(j - 1)].port_bit;
            sp.text = f.range == ArRange::To ? rng_lbl(f.port, std::min(a, b), std::max(a, b)) : rng_lbl(f.port, std::max(a, b), std::min(a, b));
        } else sp.text = ar_bit_label(f.port, f.port_bit, tot[static_cast<std::size_t>(i)], f.range);
        sp.suffix = deck_label_suffix(sp.text); out.push_back(std::move(sp)); i = j;
    }
    return out;
}

std::vector<ArBusRun> infer_ar_bus_runs(std::vector<ArPinBit> bits) {
    std::stable_sort(bits.begin(), bits.end(), [](const ArPinBit& a, const ArPinBit& b) {
        return std::tie(a.group, a.pos, a.port_bit) < std::tie(b.group, b.pos, b.port_bit);
    });
    if (!bits.empty()) {
        std::vector<ArPinBit> u; u.reserve(bits.size());
        for (const auto& b : bits) {
            const bool agg = b.group == ArPinGroup::Pmod || b.group == ArPinGroup::Vga;
            if (!agg && !u.empty() && u.back().group == b.group && u.back().pos == b.pos) continue;
            u.push_back(b);
        }
        bits = std::move(u);
    }
    auto ptot = [&](const std::string& p) { return static_cast<int>(std::count_if(bits.begin(), bits.end(), [&](const ArPinBit& b) { return !b.port.empty() && b.port == p; })); };
    std::vector<ArBusRun> runs;
    for (std::size_t i = 0; i < bits.size();) {
        const auto& f = bits[i];
        ArBusRun run{f.group, f.port, f.pos, f.pos, f.port_bit, f.port_bit, 1, f.output, {}};
        auto blbl = [&] { return f.range == ArRange::To ? rng_lbl(run.port, run.bit_lo, run.bit_hi) : rng_lbl(run.port, run.bit_hi, run.bit_lo); };
        std::size_t j = i + 1;
        if (f.group == ArPinGroup::Pmod || f.group == ArPinGroup::Vga) {
            std::vector<std::string> ps; std::vector<int> pbs{f.port_bit};
            int rgb = f.vga_sync ? 0 : 1, lo = f.port_bit, hi = f.port_bit;
            if (!f.port.empty()) ps.push_back(f.port);
            while (j < bits.size() && bits[j].group == f.group && bits[j].pos == f.pos) {
                const auto& b = bits[j++];
                if (!b.port.empty() && std::find(ps.begin(), ps.end(), b.port) == ps.end()) ps.push_back(b.port);
                rgb += b.vga_sync ? 0 : 1; lo = std::min(lo, b.port_bit); hi = std::max(hi, b.port_bit);
                pbs.push_back(b.port_bit); run.output |= b.output; ++run.count;
            }
            run.bit_lo = lo; run.bit_hi = hi; bool contig = true;
            if (ps.size() == 1u) { std::sort(pbs.begin(), pbs.end()); for (std::size_t k = 1; k < pbs.size(); ++k) contig &= (pbs[k] == pbs[k - 1] + 1); }
            run.port = ps.empty() ? std::string{} : ps.front();
            if (f.group == ArPinGroup::Vga) run.label = ps.empty() ? pin_name(ArPinGroup::Vga, 0) : ("VGA " + std::to_string(rgb) + "-bit");
            else if (ps.empty()) run.label = pin_name(ArPinGroup::Pmod, f.pos);
            else if (ps.size() == 1u) run.label = run.count == 1 ? ar_bit_label(run.port, run.bit_lo, ptot(run.port), f.range) : (contig ? blbl() : (run.port + " \xC2\xB7 " + std::to_string(run.count) + " pins"));
            else run.label = ps[0] + ", " + ps[1] + (ps.size() > 2u ? (" +" + std::to_string(ps.size() - 2u)) : "");
            runs.push_back(std::move(run)); i = j; continue;
        }
        if (f.group == ArPinGroup::Switch || f.group == ArPinGroup::Led) {
            int dir = 0;
            while (j < bits.size()) {
                const auto& pv = bits[j - 1], &b = bits[j];
                if (b.group != f.group || b.port != f.port || b.pos != pv.pos + 1) break;
                if (!f.port.empty()) { const int d = b.port_bit - pv.port_bit; if ((d != 1 && d != -1) || (dir != 0 && d != dir)) break; dir = d; }
                run.pos_hi = b.pos; run.bit_lo = std::min(run.bit_lo, b.port_bit); run.bit_hi = std::max(run.bit_hi, b.port_bit);
                run.output |= b.output; ++run.count; ++j;
            }
        }
        run.label = run.port.empty()
            ? (run.count >= 2 ? pin_name(run.group, run.pos_hi) + "\xE2\x80\x93" + pin_name(run.group, run.pos_lo) : pin_name(run.group, run.pos_lo))
            : (run.count >= 2 ? blbl() : ar_bit_label(run.port, run.bit_lo, ptot(run.port), f.range));
        runs.push_back(std::move(run)); i = j;
    }
    return runs;
}

std::vector<ArLabelPlacement> solve_ar_labels(
    const std::vector<ArLabelRequest>& reqs, const ArRect& safe, const std::vector<ArRect>& hud, const ArLayoutParams& p) {
    std::vector<ArLabelPlacement> out(reqs.size());
    for (std::size_t i = 0; i < reqs.size(); ++i) out[i].id = reqs[i].id;
    if (reqs.empty() || safe.w() <= 1.f || safe.h() <= 1.f) return out;
    auto by0 = [](const ArLabelRequest& q) noexcept { return std::isfinite(q.span_y0) ? std::min(q.span_y0, q.ay) : q.ay; };
    auto by1 = [](const ArLabelRequest& q) noexcept { return std::isfinite(q.span_y1) ? std::max(q.span_y1, q.ay) : q.ay; };
    std::vector<ArRect> keep; keep.reserve(reqs.size());
    for (const auto& q : reqs)
        keep.push_back(q.is_bus ? ArRect{q.span_x0 - p.anchor_r, by0(q) - p.bracket_h, q.span_x1 + p.anchor_r, by1(q) + p.bracket_h}
                                : ArRect{q.ax - p.anchor_r, q.ay - p.anchor_r, q.ax + p.anchor_r, q.ay + p.anchor_r});
    std::vector<std::size_t> ord(reqs.size()); std::iota(ord.begin(), ord.end(), std::size_t{0});
    std::stable_sort(ord.begin(), ord.end(), [&](std::size_t a, std::size_t b) {
        return std::tie(reqs[a].priority, reqs[a].ax, reqs[a].id) < std::tie(reqs[b].priority, reqs[b].ax, reqs[b].id);
    });
    static constexpr std::array<std::array<int, 4>, 4> kRk{{{0,1,2,3},{1,0,3,2},{2,3,0,1},{2,3,1,0}}};
    static constexpr std::array<float, 5> kSh{0.f, -0.5f, 0.5f, -1.f, 1.f};
    struct Cand { ArRect r; ArSide side; float cost; };
    std::vector<Cand> cands; std::vector<ArRect> pl; std::size_t vis = 0u;
    for (std::size_t idx : ord) {
        if (vis >= p.max_visible) break;
        const auto& q = reqs[idx];
        if (!(q.w > 0.f) || !(q.h > 0.f) || q.w > safe.w() || q.h > safe.h() || !std::isfinite(q.ax) || !std::isfinite(q.ay)) continue;
        const float ty = q.is_bus ? by0(q) - p.bracket_h : q.ay, by = q.is_bus ? by1(q) + p.bracket_h : q.ay;
        const auto& rk = kRk[static_cast<std::size_t>(q.prefer)];
        cands.clear();
        for (int k = 0; k <= p.max_nudges; ++k) {
            const float d = k * (q.h + p.step), kc = k * 1.5f;
            for (std::size_t si = 0; si < kSh.size(); ++si) {
                const float sx = kSh[si] * q.w + (si == 0u ? 0.f : (kSh[si] < 0.f ? -p.margin : p.margin)), sc = std::fabs(kSh[si]) * 1.2f;
                const float y1 = ty - p.gap - d, y0 = by + p.gap + d;
                cands.push_back({{q.ax - q.w * 0.5f + sx, y1 - q.h, q.ax + q.w * 0.5f + sx, y1}, ArSide::Above, rk[0] * 1.2f + kc + sc});
                cands.push_back({{q.ax - q.w * 0.5f + sx, y0, q.ax + q.w * 0.5f + sx, y0 + q.h}, ArSide::Below, rk[1] * 1.2f + kc + sc});
                if (si != 0u) continue;
                const float x1 = q.span_x0 - p.gap - d, x0 = q.span_x1 + p.gap + d;
                cands.push_back({{x1 - q.w, q.ay - q.h * 0.5f, x1, q.ay + q.h * 0.5f}, ArSide::Left, rk[2] * 1.2f + kc});
                cands.push_back({{x0, q.ay - q.h * 0.5f, x0 + q.w, q.ay + q.h * 0.5f}, ArSide::Right, rk[3] * 1.2f + kc});
            }
        }
        std::stable_sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.cost < b.cost; });
        for (Cand c : cands) {
            if (c.r.x0 < safe.x0) { c.r.x1 += safe.x0 - c.r.x0; c.r.x0 = safe.x0; }
            if (c.r.x1 > safe.x1) { c.r.x0 -= c.r.x1 - safe.x1; c.r.x1 = safe.x1; }
            if (c.r.y0 < safe.y0) { c.r.y1 += safe.y0 - c.r.y0; c.r.y0 = safe.y0; }
            if (c.r.y1 > safe.y1) { c.r.y0 -= c.r.y1 - safe.y1; c.r.y1 = safe.y1; }
            if (!safe.contains(c.r) || c.r.contains_point(q.ax, q.ay)) continue;
            bool cl = false;
            for (const auto& h : hud) if (c.r.overlaps(h)) { cl = true; break; }
            for (const auto& pr : pl) if (!cl && c.r.overlaps(pr, p.margin)) { cl = true; break; }
            for (const auto& kp : keep) if (!cl && c.r.overlaps(kp)) { cl = true; break; }
            if (cl) continue;
            auto& o = out[idx]; o.visible = true; o.rect = c.r; o.side = c.side;
            if (c.side == ArSide::Above || c.side == ArSide::Below) { o.attach_x = std::clamp(q.ax, c.r.x0 + 4.f, c.r.x1 - 4.f); o.attach_y = c.side == ArSide::Above ? c.r.y1 : c.r.y0; }
            else { o.attach_x = c.side == ArSide::Left ? c.r.x1 : c.r.x0; o.attach_y = std::clamp(q.ay, c.r.y0 + 3.f, c.r.y1 - 3.f); }
            pl.push_back(c.r); ++vis; break;
        }
    }
    return out;
}

std::vector<ArMarginPlacement> solve_ar_margin_labels(
    const std::vector<ArMarginRequest>& reqs, const ArRect& safe, const ArRect& board, const std::vector<ArRect>& hud, const ArMarginParams& p) {
    std::vector<ArMarginPlacement> out(reqs.size());
    for (std::size_t i = 0; i < reqs.size(); ++i) out[i].id = reqs[i].id;
    if (reqs.empty() || safe.w() <= 1.f || safe.h() <= 1.f) return out;
    const float lx0 = safe.x0, lx1 = std::min(safe.x1, board.x0 - p.gap), rx0 = std::max(safe.x0, board.x1 + p.gap), rx1 = safe.x1;
    const bool lok = lx1 - lx0 >= p.min_gutter, rok = rx1 - rx0 >= p.min_gutter;
    if (!lok && !rok) {
        std::vector<std::size_t> all(reqs.size()); std::iota(all.begin(), all.end(), std::size_t{0});
        place_fallback(reqs, all, safe, hud, p, p.max_visible, out); return out;
    }
    const float mid = (board.x0 + board.x1) * 0.5f;
    std::vector<std::size_t> lo, ro;
    for (std::size_t i = 0; i < reqs.size(); ++i) {
        const auto& q = reqs[i];
        if (!(q.w > 0.f) || !(q.h > 0.f) || !std::isfinite(q.ax) || !std::isfinite(q.ay)) continue;
        bool wl = q.ax < mid;
        if (lok && rok && !p.interactive.empty()) {
            const int cl = crossings(q, ArSide::Left, board, p.interactive), cr = crossings(q, ArSide::Right, board, p.interactive);
            if (wl ? cr < cl : cl < cr) wl = !wl;
        }
        const bool fl = lok && fits_g(q, lx1 - lx0), fr = rok && fits_g(q, rx1 - rx0);
        if (fl != fr) wl = fl;
        ((wl && lok) || !rok ? lo : ro).push_back(i);
    }
    auto by_y = [&](std::size_t a, std::size_t b) { return std::tie(reqs[a].ay, reqs[a].priority, reqs[a].id) < std::tie(reqs[b].ay, reqs[b].priority, reqs[b].id); };
    auto run_s = [&](std::vector<std::size_t>& ord, ArSide sd, float x0, float x1, std::size_t& vis) {
        std::stable_sort(ord.begin(), ord.end(), by_y);
        auto sp = stack_gutter(reqs, ord, sd, x0, x1, safe, hud, p, out, vis);
        if (!sp.empty()) {
            for (std::size_t idx : ord) if (out[idx].visible) { out[idx].visible = false; --vis; }
            auto pri = ord; std::stable_sort(pri.begin(), pri.end(), [&](std::size_t a, std::size_t b) { return reqs[a].priority < reqs[b].priority; });
            std::vector<std::size_t> kp; float bgt = safe.h();
            for (std::size_t idx : pri) {
                const float nd = (reqs[idx].w2 > 0.f ? std::max(reqs[idx].h, reqs[idx].h2) : reqs[idx].h) + p.spacing;
                if (nd <= bgt) { kp.push_back(idx); bgt -= nd; }
            }
            std::stable_sort(kp.begin(), kp.end(), by_y);
            sp = stack_gutter(reqs, kp, sd, x0, x1, safe, hud, p, out, vis);
            for (std::size_t idx : ord) if (!out[idx].visible) sp.push_back(idx);
            std::sort(sp.begin(), sp.end()); sp.erase(std::unique(sp.begin(), sp.end()), sp.end());
        }
        return sp;
    };
    std::size_t vis = 0u;
    auto sl = lok ? run_s(lo, ArSide::Left, lx0, lx1, vis) : std::vector<std::size_t>{};
    auto sr = rok ? run_s(ro, ArSide::Right, rx0, rx1, vis) : std::vector<std::size_t>{};
    for (std::size_t i = 0; i < reqs.size(); ++i) if (out[i].visible) {
        auto& o = out[i]; const auto& q = reqs[i]; const bool lf = o.side == ArSide::Left;
        o.attach_x = lf ? o.rect.x1 + p.lead_pad : o.rect.x0 - p.lead_pad; o.attach_y = (o.rect.y0 + o.rect.y1) * 0.5f;
        const float dy = std::fabs(q.ay - o.attach_y), ex = lf ? q.ax - dy : q.ax + dy;
        o.elbow_x = lf ? std::max(ex, o.attach_x) : std::min(ex, o.attach_x); o.elbow_y = o.attach_y;
    }
    sl.insert(sl.end(), sr.begin(), sr.end());
    std::sort(sl.begin(), sl.end()); sl.erase(std::unique(sl.begin(), sl.end()), sl.end());
    if (!sl.empty() && vis < p.max_visible) {
        std::vector<ArRect> obs = hud;
        for (std::size_t i = 0; i < reqs.size(); ++i) if (out[i].visible) obs.push_back(out[i].rect);
        for (std::size_t i = 0; i < reqs.size(); ++i) {
            if (std::binary_search(sl.begin(), sl.end(), i)) continue;
            const auto& q = reqs[i]; if (!std::isfinite(q.ax) || !std::isfinite(q.ay)) continue;
            if (q.is_bus) obs.push_back({q.span_x0 - p.fallback.anchor_r, (std::isfinite(q.span_y0) ? std::min(q.span_y0, q.ay) : q.ay) - p.fallback.bracket_h,
                                         q.span_x1 + p.fallback.anchor_r, (std::isfinite(q.span_y1) ? std::max(q.span_y1, q.ay) : q.ay) + p.fallback.bracket_h});
            else obs.push_back({q.ax - p.fallback.anchor_r, q.ay - p.fallback.anchor_r, q.ax + p.fallback.anchor_r, q.ay + p.fallback.anchor_r});
        }
        place_fallback(reqs, sl, safe, std::move(obs), p, p.max_visible - vis, out);
    }
    return out;
}

// ============================================================================
// 4. PNG RGBA Writer (Zero-Dependency RFC 2083 + Atomic Publish)
// ============================================================================
namespace {
constexpr std::array<uint32_t, 256> kCrc32 = []() constexpr noexcept {
    std::array<uint32_t, 256> t{};
    for (uint32_t i = 0; i < 256u; ++i) { uint32_t c = i; for (int k = 0; k < 8; ++k) c = (c & 1u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u); t[i] = c; }
    return t;
}();
uint32_t crc32_upd(uint32_t c, const uint8_t* p, std::size_t n) noexcept { for (std::size_t i = 0; i < n; ++i) c = kCrc32[(c ^ p[i]) & 0xFFu] ^ (c >> 8u); return c; }
void push_be32(std::vector<uint8_t>& o, uint32_t v) { o.insert(o.end(), {uint8_t(v>>24), uint8_t(v>>16), uint8_t(v>>8), uint8_t(v)}); }
void png_chunk(std::vector<uint8_t>& o, const char t[4], const uint8_t* d, std::size_t n) {
    const uint8_t tg[4]{uint8_t(t[0]), uint8_t(t[1]), uint8_t(t[2]), uint8_t(t[3])};
    push_be32(o, static_cast<uint32_t>(n)); o.insert(o.end(), tg, tg + 4);
    if (n && d) o.insert(o.end(), d, d + n);
    uint32_t c = crc32_upd(0xFFFFFFFFu, tg, 4u);
    if (n && d) c = crc32_upd(c, d, n);
    push_be32(o, c ^ 0xFFFFFFFFu);
}
} // namespace

bool encode_png_rgba(uint32_t w, uint32_t h, const uint8_t* rgba, std::vector<uint8_t>& out, bool flip_y) {
    out.clear();
    if (!w || !h || !rgba || w > 16384u || h > 16384u) return false;
    const uint64_t rb64 = uint64_t(w) * 4ULL, rt64 = (rb64 + 1ULL) * h;
    if (rt64 > (512ULL << 20) || rt64 > std::numeric_limits<uint32_t>::max()) return false;
    const auto rb = static_cast<std::size_t>(rb64);
    std::vector<uint8_t> raw; raw.reserve(static_cast<std::size_t>(rt64));
    uint32_t s1 = 1u, s2 = 0u; constexpr uint32_t kM = 65521u;
    for (uint32_t y = 0; y < h; ++y) {
        const uint8_t* src = rgba + static_cast<std::size_t>(flip_y ? h - 1u - y : y) * rb;
        raw.push_back(0u); if ((s2 += s1) >= kM) s2 -= kM;
        raw.insert(raw.end(), src, src + rb);
        for (std::size_t x = 0; x < rb;) {
            const std::size_t ch = std::min<std::size_t>(rb - x, 5552u);
            for (std::size_t k = 0; k < ch; ++k) { s1 += src[x + k]; s2 += s1; }
            s1 %= kM; s2 %= kM; x += ch;
        }
    }
    constexpr std::size_t kB = 65535u;
    const uint64_t idat64 = 6ULL + raw.size() + ((raw.size() + kB - 1u) / kB) * 5ULL;
    if (idat64 > std::numeric_limits<uint32_t>::max()) return false;
    std::vector<uint8_t> z; z.reserve(static_cast<std::size_t>(idat64));
    z.insert(z.end(), {0x78u, 0x01u});
    for (std::size_t off = 0; off < raw.size();) {
        const std::size_t ln = std::min(kB, raw.size() - off);
        const auto l16 = static_cast<uint16_t>(ln), nl = static_cast<uint16_t>(~l16);
        z.insert(z.end(), {uint8_t(off + ln >= raw.size()), uint8_t(l16), uint8_t(l16 >> 8), uint8_t(nl), uint8_t(nl >> 8)});
        z.insert(z.end(), raw.begin() + static_cast<std::ptrdiff_t>(off), raw.begin() + static_cast<std::ptrdiff_t>(off + ln));
        off += ln;
    }
    push_be32(z, (s2 << 16u) | s1);
    out.reserve(57u + z.size());
    out.insert(out.end(), {0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au});
    const std::array<uint8_t, 13> ihdr{uint8_t(w>>24), uint8_t(w>>16), uint8_t(w>>8), uint8_t(w), uint8_t(h>>24), uint8_t(h>>16), uint8_t(h>>8), uint8_t(h), 8, 6, 0, 0, 0};
    png_chunk(out, "IHDR", ihdr.data(), ihdr.size()); png_chunk(out, "IDAT", z.data(), z.size()); png_chunk(out, "IEND", nullptr, 0u);
    return true;
}

bool write_png_rgba(const std::filesystem::path& path, uint32_t w, uint32_t h, const uint8_t* rgba,
                    std::string& err, bool flip_y, bool fail_exists, bool* exists_out) {
    err.clear(); if (exists_out) *exists_out = false;
    if (path.empty()) { err = "PNG output path is empty"; return false; }
    std::vector<uint8_t> bytes;
    if (!encode_png_rgba(w, h, rgba, bytes, flip_y)) { err = "invalid PNG dimensions or pixel buffer"; return false; }
    std::string tmpl;
    if (!stage_atomic_temp(path.parent_path(), ".vzlab_png_tmp_XXXXXX", bytes.data(), bytes.size(), tmpl, err, "PNG")) return false;
    if (fail_exists) {
        if (::link(tmpl.c_str(), path.c_str()) != 0) {
            const int e = errno; (void)::unlink(tmpl.c_str());
            if (exists_out && e == EEXIST) *exists_out = true;
            err = std::string("atomic no-replace PNG publish failed: ") + std::strerror(e); return false;
        }
        (void)::unlink(tmpl.c_str()); return true;
    }
    std::error_code ec; std::filesystem::rename(std::filesystem::path(tmpl), path, ec);
    if (ec) { (void)::unlink(tmpl.c_str()); err = "atomic PNG rename failed: " + ec.message(); return false; }
    return true;
}

bool write_png_rgba_unique(const std::filesystem::path& dir, const std::string& base, uint32_t w, uint32_t h,
                           const uint8_t* rgba, std::filesystem::path& out_p, std::string& err, bool flip_y, int max_att) {
    err.clear(); out_p.clear();
    if (dir.empty() || base.empty() || max_att <= 0 || base.find_first_of("/\\") != std::string::npos || base == "." || base == "..") {
        err = "invalid unique PNG output arguments"; return false;
    }
    std::vector<uint8_t> bytes;
    if (!encode_png_rgba(w, h, rgba, bytes, flip_y)) { err = "invalid PNG dimensions or pixel buffer"; return false; }
    std::string tmpl;
    if (!stage_atomic_temp(dir, ".vzlab_png_tmp_XXXXXX", bytes.data(), bytes.size(), tmpl, err, "PNG")) return false;
    for (int a = 0; a < max_att; ++a) {
        const auto cand = dir / (a == 0 ? base + ".png" : base + "_" + std::to_string(a) + ".png");
        if (::link(tmpl.c_str(), cand.c_str()) == 0) { (void)::unlink(tmpl.c_str()); out_p = cand; return true; }
        if (errno == EEXIST) continue;
        const int e = errno; (void)::unlink(tmpl.c_str());
        err = std::string("atomic unique PNG publish failed: ") + std::strerror(e); return false;
    }
    (void)::unlink(tmpl.c_str());
    err = "failed to allocate unique PNG filename after " + std::to_string(max_att) + " attempts";
    return false;
}

// ============================================================================
// 5. Studio Helpers: Analyzer Lanes, Power, Highlight, Lighting, Scope, Theme
// ============================================================================
std::vector<uint32_t> select_default_analyzer_lanes(bool demo, bool has_oled, bool has_acl, uint32_t mode) {
    std::vector<uint32_t> l{kLaneNetClk, kLaneNetSwitches, kLaneNetLeds, kLaneNetButtons};
    const bool ps = !demo && mode != 0u;
    if (has_oled || ps) l.insert(l.end(), {kLaneNetSpiSclk, kLaneNetSpiCsN, kLaneNetSpiMosi});
    if (has_acl || ps)  l.insert(l.end(), {kLaneNetI2cScl, kLaneNetI2cSda});
    return l;
}

void apply_board_power(SceneInput& in, bool on, bool done) noexcept {
    in.board_power_on = on;
    if (!on) {
        in.power_good = in.done_led = in.eth_link = in.eth_act = in.oled_active = in.has_pmod_visual = in.pmod_cards.oled_display_on = false;
        in.leds_val = in.leds_x = in.leds_z = 0u; in.led_x_mask = in.led_z_mask = in.led_fault_mask = 0u;
        in.led_duty.fill(0.f); in.pmod_cards.ssd_seg_glow.fill(0.f); in.pmod_pins.fill(ipc::PmodPinVisual{});
        return;
    }
    in.power_good = true;
    if (in.has_visual_state) in.led_duty[ipc::kBoardLedPower] = std::max(in.led_duty[ipc::kBoardLedPower], 1.f);
    if (!done) { in.done_led = false; in.led_duty[ipc::kBoardLedDone] = 0.f; }
}

namespace {
HighlightTarget mk_hl(HighlightSource s, uint32_t p0, uint32_t p1, uint32_t n0, uint32_t n1) noexcept {
    HighlightTarget t{}; t.source = s; t.part_min = uint16_t(p0); t.part_max = uint16_t(p1); t.net_min = n0; t.net_max = n1; return t;
}
} // namespace

HighlightTarget highlight_from_deck_sw(int b, HighlightSource s) noexcept {
    if (b < 0 || b > 7) return {};
    auto t = mk_hl(s, kHlPartSw0 - b, kHlPartSw0 - b, kHlNetSwitches, kHlNetSwitches); t.sw_mask = uint8_t(1u << b); return t;
}
HighlightTarget highlight_from_deck_led(int b, HighlightSource s) noexcept {
    if (b < 0 || b > 7) return {};
    auto t = mk_hl(s, kHlPartLd0 - b, kHlPartLd0 - b, kHlNetLeds, kHlNetLeds); t.led_mask = uint8_t(1u << b); return t;
}
HighlightTarget highlight_from_deck_btn(int b, HighlightSource s) noexcept {
    if (b < 0 || b > 4) return {};
    auto t = mk_hl(s, kHlPartBtnC + b, kHlPartBtnC + b, kHlNetButtons, kHlNetButtons); t.btn_mask = uint8_t(1u << b); return t;
}
HighlightTarget highlight_from_deck_pmod(int b, HighlightSource s) noexcept {
    if (b < 0 || b > 3) return {};
    auto t = mk_hl(s, kHlPartJa + b, kHlPartJa + b, kHlNetPmodBase + 8u * b, kHlNetPmodBase + 8u * b + 7u); t.pmod_mask = uint8_t(1u << b); return t;
}
HighlightTarget highlight_from_part(uint32_t id, HighlightSource s) noexcept {
    if (id >= 1u && id <= kHlPartSw0) return highlight_from_deck_sw(int(kHlPartSw0 - id), s);
    if (id >= 9u && id <= kHlPartLd0) return highlight_from_deck_led(int(kHlPartLd0 - id), s);
    if (id >= kHlPartBtnC && id <= kHlPartBtnC + 4u) return highlight_from_deck_btn(int(id - kHlPartBtnC), s);
    if (id >= kHlPartJa && id <= kHlPartJa + 3u) return highlight_from_deck_pmod(int(id - kHlPartJa), s);
    if (id == kHlPartZynq) return mk_hl(s, id, id, 0u, 0u);
    return (id == 0u || id > 0xFFFEu) ? HighlightTarget{} : mk_hl(s, id, id, 1u, 0u);
}
HighlightTarget highlight_from_net(uint32_t net, HighlightSource s) noexcept {
    if (net == kHlNetSwitches) { auto t = mk_hl(s, 1u, kHlPartSw0, net, net); t.sw_mask = 0xFFu; return t; }
    if (net == kHlNetLeds)     { auto t = mk_hl(s, 9u, kHlPartLd0, net, net); t.led_mask = 0xFFu; return t; }
    if (net == kHlNetButtons)  { auto t = mk_hl(s, kHlPartBtnC, kHlPartBtnC + 4u, net, net); t.btn_mask = 0x1Fu; return t; }
    if (net == 0u)             return mk_hl(s, kHlPartZynq, kHlPartZynq, 0u, 0u);
    if (const int bay = pmod_bay_for_net(net); bay >= 0) { auto t = mk_hl(s, kHlPartJa + bay, kHlPartJa + bay, net, net); t.pmod_mask = uint8_t(1u << bay); return t; }
    return {};
}

float smoothstep_f(float e0, float e1, float x) noexcept {
    if (!(e1 > e0)) return x >= e1 ? 1.f : 0.f;
    const float t = std::clamp((x - e0) / (e1 - e0), 0.f, 1.f);
    return t * t * (3.f - 2.f * t);
}
float top_lamp_blend(float p) noexcept { return smoothstep_f(kTopLampBlendStartDeg, kTopLampBlendEndDeg, p); }
Vec3 hero_key_light(LightingRig r) noexcept { return r == LightingRig::KeyShot ? normalized({-0.58f, 0.72f, 0.38f}) : normalized({-0.46f, 0.83f, 0.32f}); }
Vec3 key_light_direction(LightingRig r, float yaw, float pitch) noexcept {
    const Vec3 hero = hero_key_light(r); const float w = top_lamp_blend(pitch);
    if (!(w > 0.f)) return hero;
    const float yr = yaw * kDegToRad, cy = std::cos(yr), sy = std::sin(yr);
    return normalized(lerp(hero, normalized(Vec3{cy, 0, -sy} * -0.42f + Vec3{sy, 0, cy} * -0.26f + Vec3{0, 0.87f, 0}), w));
}
float quantize_deg(float d, float st) noexcept { return std::round(d / st) * st; }
Vec3 quantized_key_light_direction(LightingRig r, float y, float p) noexcept { return key_light_direction(r, quantize_deg(y), quantize_deg(p)); }

OnboardingState parse_onboarding_state(std::string_view text) {
    OnboardingState s{};
    while (!text.empty()) {
        const auto eol = text.find('\n');
        auto ln = text.substr(0u, eol); text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1u);
        if (ln.ends_with('\r')) ln.remove_suffix(1u);
        if (ln == "dismissed=1") s.quick_start_dismissed = true;
        else if (ln.size() == 7u && ln.starts_with("steps=") && ln[6] >= '0' && ln[6] <= '7') {
            for (std::size_t i = 0; i < 3u; ++i) s.quick_start_done[i] = ((unsigned(ln[6] - '0') >> i) & 1u) != 0u;
        } else if (ln == "orbited=1") s.orbited = true;
        else if (ln == "part_clicked=1") s.part_clicked = true;
    }
    return s;
}
std::string serialize_onboarding_state(const OnboardingState& s) {
    const unsigned m = (s.quick_start_done[0] ? 1u : 0u) | (s.quick_start_done[1] ? 2u : 0u) | (s.quick_start_done[2] ? 4u : 0u);
    return std::string("version=1\ndismissed=") + (s.quick_start_dismissed ? "1\n" : "0\n") + "steps=" + std::to_string(m) +
           "\norbited=" + (s.orbited ? "1\n" : "0\n") + "part_clicked=" + (s.part_clicked ? "1\n" : "0\n");
}

void push_input_marker(std::deque<InputMarker>& ring, InputMarker m) {
    ring.push_back(std::move(m)); while (ring.size() > kInputMarkerCap) ring.pop_front();
}
std::string format_effect_delta(uint64_t ps) {
    if (ps == 0u) return "0 ns (comb)";
    char b[64];
    if (ps < kMarkerPlCyclePs) { std::snprintf(b, sizeof(b), "+%llu ps (comb)", static_cast<unsigned long long>(ps)); return b; }
    const auto cyc = static_cast<unsigned long long>((ps + kMarkerPlCyclePs / 2u) / kMarkerPlCyclePs);
    if (ps % 1000u == 0u) std::snprintf(b, sizeof(b), "+%llu cyc (%llu ns)", cyc, static_cast<unsigned long long>(ps / 1000u));
    else std::snprintf(b, sizeof(b), "+%llu cyc (%.1f ns)", cyc, static_cast<double>(ps) / 1000.0);
    return b;
}

std::optional<uint64_t> demo_clock_next_edge(ipc::TriggerKind k, uint64_t after, uint64_t exp) noexcept {
    constexpr uint64_t h = kStudioCyclePs / 2u; const uint64_t nh = (after / h + 1u) * h;
    switch (k) {
    case ipc::TriggerKind::any_edge: return nh;
    case ipc::TriggerKind::rising_edge: return (nh % kStudioCyclePs) == 0u ? nh : nh + h;
    case ipc::TriggerKind::falling_edge: return (nh % kStudioCyclePs) != 0u ? nh : nh + h;
    case ipc::TriggerKind::value_eq: {
        const bool w = (exp & 1u) != 0u;
        return demo_clock_level(after + 1u) == w ? std::optional<uint64_t>(after + 1u)
                                                 : demo_clock_next_edge(w ? ipc::TriggerKind::rising_edge : ipc::TriggerKind::falling_edge, after);
    }
    default: return std::nullopt;
    }
}
std::string group_thousands(uint64_t v) {
    const std::string d = std::to_string(v); std::string o; o.reserve(d.size() + d.size() / 3u);
    for (std::size_t i = 0; i < d.size(); ++i) { if (i && (d.size() - i) % 3u == 0u) o.push_back(','); o.push_back(d[i]); }
    return o;
}
double view_fraction_at(uint64_t ps, uint64_t s, uint64_t e) noexcept {
    return (e <= s || ps <= s) ? 0.0 : (ps >= e ? 1.0 : static_cast<double>(ps - s) / static_cast<double>(e - s));
}
std::optional<uint64_t> first_sample_ps(std::span<const ipc::EventSlot> evs, uint32_t net) noexcept {
    std::optional<uint64_t> f;
    for (const auto& e : evs) if (e.net_id == net && (!f || e.time_ps < *f)) f = e.time_ps;
    return f;
}
std::vector<uint8_t> waveform_unavailable_columns(std::optional<uint64_t> first, uint64_t s, uint64_t e, uint32_t w) {
    std::vector<uint8_t> o(w, 0u);
    if (!w) return o;
    if (e <= s) e = s + 1u;
    const uint64_t sp = e - s;
    __extension__ typedef unsigned __int128 u128;
    for (uint32_t c = 0; c < w; ++c) {
        const uint64_t ce = s + static_cast<uint64_t>((static_cast<u128>(c + 1u) * sp) / w);
        o[c] = (!first || (c + 1u == w ? *first > ce : *first >= ce)) ? 1u : 0u;
    }
    return o;
}
std::vector<uint8_t> merge_unavailable_columns(const std::vector<uint8_t>& p) {
    std::vector<uint8_t> n; n.reserve((p.size() + 1u) / 2u);
    for (std::size_t i = 0; i < p.size(); i += 2u) n.push_back(i + 1u < p.size() ? static_cast<uint8_t>(p[i] & p[i + 1u]) : p[i]);
    return n;
}

void StudioSettings::note_project(std::string_view p) {
    if (p.empty() || p.size() > kMaxRecentPathBytes || p.find_first_of("\r\n") != std::string_view::npos || p.find('\0') != std::string_view::npos) return;
    std::erase(recent_projects, p); recent_projects.insert(recent_projects.begin(), std::string(p));
    if (recent_projects.size() > kMaxRecentProjects) recent_projects.resize(kMaxRecentProjects);
}
StudioSettings parse_studio_settings(std::string_view text) {
    StudioSettings s{};
    while (!text.empty()) {
        const auto eol = text.find('\n'); auto ln = text.substr(0u, eol);
        text.remove_prefix(eol == std::string_view::npos ? text.size() : eol + 1u);
        if (ln.ends_with('\r')) ln.remove_suffix(1u);
        if (ln.starts_with("text=")) {
            ln.remove_prefix(5u); int pct = 0;
            if (auto [end, ec] = std::from_chars(ln.data(), ln.data() + ln.size(), pct); ec == std::errc{} && end == ln.data() + ln.size())
                s.text_zoom = std::clamp(pct / 100.f, kMinUserZoom, kMaxUserZoom);
        } else if (ln == "theme=light") s.theme = ThemeId::PrecisionLab;
        else if (ln == "theme=dark") s.theme = ThemeId::ObsidianStudio;
        else if (ln.size() == 5u && ln.starts_with("rig=") && ln[4] >= '0' && ln[4] <= '2') s.rig = static_cast<LightingRig>(ln[4] - '0');
        else if (ln.starts_with("recent=") && ln.size() > 7u && s.recent_projects.size() < kMaxRecentProjects) {
            if (auto p = ln.substr(7u); std::find(s.recent_projects.begin(), s.recent_projects.end(), p) == s.recent_projects.end()) s.recent_projects.emplace_back(p);
        }
    }
    return s;
}
std::string serialize_studio_settings(const StudioSettings& s) {
    std::string o = "version=1\ntext=" + std::to_string(static_cast<int>(std::lround(s.text_zoom * 100.f))) + "\n"
                  + (s.theme == ThemeId::PrecisionLab ? "theme=light\n" : "theme=dark\n") + "rig=" + std::to_string(int(s.rig)) + "\n";
    for (const auto& p : s.recent_projects) if (o.size() + p.size() + 8u <= kMaxSettingsBytes) o += "recent=" + p + "\n";
    return o;
}

const ThemeTokens& theme_tokens(ThemeId id) noexcept {
    constexpr auto hx = [](uint32_t rgb, float a = 1.f) constexpr noexcept { return ColorRgba::from_hex(rgb, a); };
    static constexpr ThemeTokens kObs{
        ThemeId::ObsidianStudio, "Night Bench", true,
        hx(0x2C3946), hx(0x151C24), hx(0x1B232C), hx(0x27323E), hx(0x111820),
        hx(0xD6E6F5, .08f), hx(0xD6E6F5, .15f), hx(0xD6E6F5, .12f), hx(0xD6E6F5, .11f), hx(0xD6E6F5, .18f), hx(0x000000, .45f), 8.f, 24.f,
        hx(0xF2F5F8), hx(0xBBC6D1), hx(0x97A5B3), hx(0xEDB94F), hx(0x4FE09A), hx(0xEDB94F), hx(0x1E1604), hx(0x62CCFF), hx(0xFF9A4D), hx(0xFF7A75), hx(0x8FD2FF),
        hx(0x0D1319), hx(0xA9B5C1), hx(0x1B232C), hx(0x151C24), hx(0x1B232C), hx(0x27323E), hx(0x2B3744), hx(0x354352), hx(0x111820),
        hx(0x34414E), hx(0x4A5A6A), hx(0x97A5B3), hx(0x6B7988), hx(0x1E1604), hx(0x06180F), hx(0x1C0706),
        hx(0xEDB94F), hx(0x4FE09A), hx(0xFF7A75), hx(0x62CCFF), hx(0x8FD2FF), hx(0x40351C), hx(0xF4CB77), hx(0x2F3B47), hx(0x7E8D9B),
        hx(0x4FE09A), hx(0x25303B), hx(0x161E27), hx(0x151C24), hx(0x2C3946), ColorRgba::from_rgba(39, 50, 62, .96f), ColorRgba::from_rgba(0, 0, 0, .45f)};
    static constexpr ThemeTokens kPre{
        ThemeId::PrecisionLab, "Day Bench", false,
        hx(0xDDE4EA), hx(0xBECAD4), hx(0xF4F7F9), hx(0xFFFFFF), hx(0xE4EAEF),
        hx(0x10283C, .06f), hx(0x10283C, .12f), hx(0x10283C, .09f), hx(0x10283C, .13f), hx(0x10283C, .18f), hx(0x14161A, .12f), 6.f, 20.f,
        hx(0x131C25), hx(0x3F4E5C), hx(0x566573), hx(0x8F5E00), hx(0x08734A), hx(0x8F5E00), hx(0xFFFFFF), hx(0x0A6594), hx(0xA84300), hx(0xBC2626), hx(0x1A5FCC),
        hx(0x6F7E8B), hx(0xFFFFFF), hx(0x3F4E5C), hx(0xD3DCE3), hx(0xF4F7F9), hx(0xFFFFFF), hx(0xE8EDF1), hx(0xDCE3E9), hx(0xE4EAEF),
        hx(0xCBD5DD), hx(0xA6B4C0), hx(0x566573), hx(0x84919D), hx(0xFFFFFF), hx(0xFFFFFF), hx(0xFFFFFF),
        hx(0x8F5E00), hx(0x08734A), hx(0xBC2626), hx(0x0A6594), hx(0x1A5FCC), hx(0xF8E6BF), hx(0x6E4700), hx(0xD3DCE3), hx(0x6F7E8B),
        hx(0x08734A), hx(0xD5DDE4), hx(0xEEF2F5), hx(0xBECAD4), hx(0xDDE4EA), ColorRgba::from_rgba(255, 255, 255, .97f), ColorRgba::from_rgba(20, 22, 26, .12f)};
    return id == ThemeId::PrecisionLab ? kPre : kObs;
}
float srgb_to_linear(float c) noexcept { const float cl = std::clamp(c, 0.f, 1.f); return cl <= 0.04045f ? cl / 12.92f : std::pow((cl + 0.055f) / 1.055f, 2.4f); }
float relative_luminance(ColorRgba c) noexcept { return 0.2126f * srgb_to_linear(c.r) + 0.7152f * srgb_to_linear(c.g) + 0.0722f * srgb_to_linear(c.b); }
float contrast_ratio(ColorRgba a, ColorRgba b) noexcept { const float la = relative_luminance(a), lb = relative_luminance(b); return (std::max(la, lb) + 0.05f) / (std::min(la, lb) + 0.05f); }
std::string_view lighting_rig_name(LightingRig r) noexcept { return r == LightingRig::KeyShot ? "KeyShot" : r == LightingRig::DarkLab ? "Low-Key" : "Studio"; }

// ============================================================================
// 6. Workspace 3D JSON Streaming Serializer / Parser
// ============================================================================
namespace {
int64_t clamp_milli(float v, float lo, float hi) noexcept {
    return static_cast<int64_t>(std::llround(static_cast<double>(std::isfinite(v) ? std::clamp(v, lo, hi) : std::clamp(0.f, lo, hi)) * 1000.0));
}

struct StreamJson {
    std::string_view src; std::size_t pos{0u}; std::string err{};
    void ws() noexcept { while (pos < src.size() && (src[pos] == ' ' || src[pos] == '\t' || src[pos] == '\n' || src[pos] == '\r')) ++pos; }
    bool fail(std::string m) { err = std::move(m); return false; }

    static bool hex4(std::string_view sv, uint16_t& out) noexcept {
        if (sv.size() != 4u) return false;
        uint16_t a = 0u;
        for (char c : sv) {
            uint16_t n = (c >= '0' && c <= '9') ? uint16_t(c - '0') : (c >= 'a' && c <= 'f') ? uint16_t(10 + c - 'a') : (c >= 'A' && c <= 'F') ? uint16_t(10 + c - 'A') : 0xFFFFu;
            if (n > 15u) return false;
            a = uint16_t((a << 4u) | n);
        }
        out = a; return true;
    }
    static void push_utf8(std::string& s, uint32_t cp) {
        if (cp <= 0x7Fu) s.push_back(char(cp));
        else if (cp <= 0x7FFu) { s.push_back(char(0xC0u | (cp >> 6))); s.push_back(char(0x80u | (cp & 0x3Fu))); }
        else if (cp <= 0xFFFFu) { s.push_back(char(0xE0u | (cp >> 12))); s.push_back(char(0x80u | ((cp >> 6) & 0x3Fu))); s.push_back(char(0x80u | (cp & 0x3Fu))); }
        else { s.push_back(char(0xF0u | (cp >> 18))); s.push_back(char(0x80u | ((cp >> 12) & 0x3Fu))); s.push_back(char(0x80u | ((cp >> 6) & 0x3Fu))); s.push_back(char(0x80u | (cp & 0x3Fu))); }
    }
    bool read_string(std::string& out) {
        ws(); if (pos >= src.size() || src[pos] != '"') return fail("expected JSON string");
        ++pos; out.clear();
        while (pos < src.size()) {
            const char c = src[pos++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20u) return fail("unescaped control character");
            if (c != '\\') { out.push_back(c); continue; }
            if (pos >= src.size()) return fail("unterminated escape");
            switch (const char e = src[pos++]) {
            case '"': case '\\': case '/': out.push_back(e); break;
            case 'b': out.push_back('\b'); break; case 'f': out.push_back('\f'); break;
            case 'n': out.push_back('\n'); break; case 'r': out.push_back('\r'); break; case 't': out.push_back('\t'); break;
            case 'u': {
                uint16_t u1 = 0u; if (pos + 4u > src.size() || !hex4(src.substr(pos, 4u), u1)) return fail("invalid unicode escape");
                pos += 4u;
                if (u1 >= 0xD800u && u1 <= 0xDBFFu) {
                    uint16_t u2 = 0u;
                    if (pos + 6u > src.size() || src[pos] != '\\' || src[pos + 1] != 'u' || !hex4(src.substr(pos + 2, 4u), u2) || u2 < 0xDC00u || u2 > 0xDFFFu) return fail("invalid surrogate pair");
                    pos += 6u; push_utf8(out, 0x10000u + ((uint32_t(u1 - 0xD800u) << 10) | uint32_t(u2 - 0xDC00u)));
                } else if (u1 >= 0xDC00u && u1 <= 0xDFFFu) return fail("unpaired low surrogate");
                else push_utf8(out, u1);
                break;
            }
            default: return fail("invalid escape sequence");
            }
        }
        return fail("unterminated JSON string");
    }
    struct Num { enum K { Int, Uint, Float } kind{Int}; int64_t i{0}; uint64_t u{0}; double d{0}; };
    bool read_number(Num& out) {
        ws(); const std::size_t st = pos;
        if (pos < src.size() && src[pos] == '-') ++pos;
        if (pos >= src.size() || !std::isdigit(static_cast<unsigned char>(src[pos]))) return fail("malformed number");
        while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos;
        bool flt = false;
        if (pos < src.size() && src[pos] == '.') { flt = true; ++pos; if (pos >= src.size() || !std::isdigit(static_cast<unsigned char>(src[pos]))) return fail("malformed fraction"); while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos; }
        if (pos < src.size() && (src[pos] == 'e' || src[pos] == 'E')) { flt = true; ++pos; if (pos < src.size() && (src[pos] == '+' || src[pos] == '-')) ++pos; if (pos >= src.size() || !std::isdigit(static_cast<unsigned char>(src[pos]))) return fail("malformed exponent"); while (pos < src.size() && std::isdigit(static_cast<unsigned char>(src[pos]))) ++pos; }
        const auto tok = src.substr(st, pos - st);
        if (!flt) {
            int64_t iv = 0;
            if (auto r = std::from_chars(tok.data(), tok.data() + tok.size(), iv); r.ec == std::errc{} && r.ptr == tok.data() + tok.size()) { out = {Num::Int, iv, 0, double(iv)}; return true; }
            uint64_t uv = 0;
            if (tok[0] != '-' && std::from_chars(tok.data(), tok.data() + tok.size(), uv).ptr == tok.data() + tok.size()) { out = {Num::Uint, 0, uv, double(uv)}; return true; }
        }
        std::string buf(tok); char* end = nullptr; const double dv = std::strtod(buf.c_str(), &end);
        if (end != buf.c_str() + buf.size() || !std::isfinite(dv)) return fail("non-finite number");
        out = {Num::Float, 0, 0, dv}; return true;
    }
    bool read_bool(bool& out) {
        ws();
        if (src.substr(pos, 4u) == "true")  { pos += 4u; out = true;  return true; }
        if (src.substr(pos, 5u) == "false") { pos += 5u; out = false; return true; }
        return fail("expected boolean");
    }
    bool read_int(int64_t lo, int64_t hi, int& out, std::string_view k) {
        Num n{}; if (!read_number(n) || n.kind != Num::Int) return fail("expected integer: " + std::string(k));
        if (n.i < lo || n.i > hi) return fail("out-of-range integer: " + std::string(k));
        out = static_cast<int>(n.i); return true;
    }
    bool read_float(double sc, double lo, double hi, float& out, std::string_view k) {
        Num n{}; if (!read_number(n)) return fail("invalid number: " + std::string(k));
        const double v = n.d * sc;
        if (!std::isfinite(v) || v < lo || v > hi) return fail("out-of-range field: " + std::string(k));
        out = static_cast<float>(v); return true;
    }
    template <typename Fn> bool for_each_obj(int depth, Fn&& fn) {
        if (depth > 32) return fail("nesting depth exceeded");
        ws(); if (pos >= src.size() || src[pos] != '{') return fail("expected '{'");
        ++pos; ws(); if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
        std::string key; std::size_t pc = std::string_view::npos;
        for (;;) {
            ws(); const std::size_t ps = pos;
            if (!read_string(key)) return false;
            ws(); if (pos >= src.size() || src[pos] != ':') return fail("expected ':'");
            ++pos;
            if (!fn(key, ps, pc)) return false;
            ws(); if (pos < src.size() && src[pos] == '}') { ++pos; return true; }
            if (pos >= src.size() || src[pos] != ',') return fail("expected ',' or '}'");
            pc = pos++;
        }
    }
    bool skip_val(int depth) {
        if (depth > 32) return fail("nesting depth exceeded");
        ws(); if (pos >= src.size()) return fail("unexpected end of JSON");
        const char c = src[pos];
        if (c == '{') return for_each_obj(depth + 1, [&](const std::string&, std::size_t, std::size_t) { return skip_val(depth + 1); });
        if (c == '[') {
            ++pos; ws(); if (pos < src.size() && src[pos] == ']') { ++pos; return true; }
            for (;;) { if (!skip_val(depth + 1)) return false; ws(); if (pos < src.size() && src[pos] == ']') { ++pos; return true; } if (pos >= src.size() || src[pos] != ',') return fail("expected ',' or ']'"); ++pos; }
        }
        if (c == '"') { std::string t; return read_string(t); }
        if (c == '-' || (c >= '0' && c <= '9')) { Num n{}; return read_number(n); }
        if (c == 't' || c == 'f') { bool b{}; return read_bool(b); }
        if (src.substr(pos, 4u) == "null") { pos += 4u; return true; }
        return fail("unexpected JSON character");
    }
};

template <typename Obj, std::size_t N>
struct MilliField { std::string_view mk, fk; double lo, hi; float Obj::*ptr; uint32_t bit; };

template <typename Obj, std::size_t N>
int match_milli(StreamJson& js, const std::string& k, Obj& obj, uint32_t& seen, const std::array<MilliField<Obj, N>, N>& tbl) {
    for (const auto& f : tbl) {
        if (k == f.mk) { seen |= f.bit; return js.read_float(1e-3, f.lo, f.hi, obj.*(f.ptr), k) ? 1 : -1; }
        if (k == f.fk) { float t{}; if (!js.read_float(1.0, f.lo, f.hi, t, k)) return -1; if (!(seen & f.bit)) obj.*(f.ptr) = t; return 1; }
    }
    return 0;
}

bool parse_bench3d(StreamJson& js, Workspace3dConfig& cfg) {
    return js.for_each_obj(2, [&](const std::string& key, std::size_t, std::size_t) -> bool {
        if (key == "version") { int v = 0; return js.read_int(1, 1, v, key) ? true : js.fail("unsupported bench3d version"); }
        if (key == "camera") {
            uint32_t sm = 0u;
            static constexpr std::array<MilliField<Camera3dState, 7>, 7> kF{{
                {"target_x_um", "target_x_mm", kCamTargetMinMm, kCamTargetMaxMm, &Camera3dState::target_x_mm, 1u},
                {"target_y_um", "target_y_mm", kCamTargetMinMm, kCamTargetMaxMm, &Camera3dState::target_y_mm, 2u},
                {"target_z_um", "target_z_mm", kCamTargetMinMm, kCamTargetMaxMm, &Camera3dState::target_z_mm, 4u},
                {"yaw_mdeg", "yaw_deg", kCamYawMinDeg, kCamYawMaxDeg, &Camera3dState::yaw_deg, 8u},
                {"pitch_mdeg", "pitch_deg", kCamPitchMinDeg, kCamPitchMaxDeg, &Camera3dState::pitch_deg, 16u},
                {"distance_um", "distance_mm", kCamDistanceMinMm, kCamDistanceMaxMm, &Camera3dState::distance_mm, 32u},
                {"fov_mdeg", "fov_deg", kCamFovMinDeg, kCamFovMaxDeg, &Camera3dState::fov_deg, 64u},
            }};
            return js.for_each_obj(3, [&](const std::string& k, std::size_t, std::size_t) {
                if (int r = match_milli(js, k, cfg.camera, sm, kF); r != 0) return r > 0;
                if (k == "ortho_mode") return js.read_bool(cfg.camera.ortho_mode);
                if (k == "preset") return js.read_int(kCamPresetMin, kCamPresetMax, cfg.camera.preset, k);
                return js.skip_val(3);
            });
        }
        if (key == "layout") {
            uint32_t sm = 0u;
            static constexpr std::array<MilliField<Layout3dState, 2>, 2> kF{{
                {"bottom_px_milli", "bottom_px", 0.0, 4000.0, &Layout3dState::bottom_px, 1u},
                {"right_px_milli", "right_px", 0.0, 4000.0, &Layout3dState::right_px, 2u},
            }};
            static constexpr std::array<std::pair<std::string_view, bool Layout3dState::*>, 7> kB{{
                {"bottom_open", &Layout3dState::bottom_open}, {"right_open", &Layout3dState::right_open},
                {"full_bleed", &Layout3dState::full_bleed}, {"show_pin_overlays", &Layout3dState::show_pin_overlays},
                {"show_labels", &Layout3dState::show_labels}, {"vga_popped_out", &Layout3dState::vga_popped_out}, {"deck_open", &Layout3dState::deck_open},
            }};
            return js.for_each_obj(3, [&](const std::string& k, std::size_t, std::size_t) {
                for (const auto& [bk, bp] : kB) if (k == bk) return js.read_bool(cfg.layout.*bp);
                if (int r = match_milli(js, k, cfg.layout, sm, kF); r != 0) return r > 0;
                if (k == "theme_id") return js.read_int(0, 1, cfg.layout.theme_id, k);
                if (k == "lighting_rig") return js.read_int(0, 2, cfg.layout.lighting_rig, k);
                if (k == "workspace_mode") return js.read_int(0, 2, cfg.layout.workspace_mode, k);
                return js.skip_val(3);
            });
        }
        if (key == "probed_pmod_nets") {
            js.ws(); if (js.pos >= js.src.size() || js.src[js.pos] != '[') return js.fail("probed_pmod_nets must be array");
            ++js.pos; js.ws(); cfg.probed_pmod_nets.clear();
            if (js.pos < js.src.size() && js.src[js.pos] == ']') { ++js.pos; return true; }
            for (;;) {
                int nid = 0; if (!js.read_int(27, 58, nid, "probed_pmod_nets")) return false;
                if (const auto u = static_cast<uint32_t>(nid); std::find(cfg.probed_pmod_nets.begin(), cfg.probed_pmod_nets.end(), u) == cfg.probed_pmod_nets.end()) {
                    if (cfg.probed_pmod_nets.size() >= 16u) return js.fail("probed_pmod_nets exceeds 16");
                    cfg.probed_pmod_nets.push_back(u);
                }
                js.ws(); if (js.pos < js.src.size() && js.src[js.pos] == ']') { ++js.pos; return true; }
                if (js.pos >= js.src.size() || js.src[js.pos] != ',') return js.fail("expected ',' or ']'");
                ++js.pos;
            }
        }
        if (key == "pmod_cards") {
            uint32_t sm = 0u;
            static constexpr std::array<MilliField<PmodCards3dState, 5>, 5> kF{{
                {"acl_pitch_mdeg", "acl_pitch_deg", -90, 90, &PmodCards3dState::acl_pitch_deg, 1u},
                {"acl_roll_mdeg", "acl_roll_deg", -90, 90, &PmodCards3dState::acl_roll_deg, 2u},
                {"acl_yaw_mdeg", "acl_yaw_deg", -180, 180, &PmodCards3dState::acl_yaw_deg, 4u},
                {"acl_vib_amp_mg", "acl_vib_amp_g", 0, 16, &PmodCards3dState::acl_vib_amp_g, 8u},
                {"acl_vib_freq_mhz", "acl_vib_freq_hz", 0, 500, &PmodCards3dState::acl_vib_freq_hz, 16u},
            }};
            if (!js.for_each_obj(3, [&](const std::string& k, std::size_t, std::size_t) {
                if (k == "oled_port") { cfg.has_acl_oled_ports = true; return js.read_int(-1, 3, cfg.pmod_cards.oled_port, k); }
                if (k == "acl_port")  { cfg.has_acl_oled_ports = true; return js.read_int(-1, 3, cfg.pmod_cards.acl_port, k); }
                if (k == "ssd_port")  { cfg.has_ssd_port = true; return js.read_int(-1, 3, cfg.pmod_cards.ssd_port, k); }
                if (k == "ssd_dual_port") return js.read_int(-1, 3, cfg.pmod_cards.ssd_dual_port, k);
                if (k == "acl_free_fall") return js.read_bool(cfg.pmod_cards.acl_free_fall);
                if (k == "acl_vibration") return js.read_bool(cfg.pmod_cards.acl_vibration);
                if (int r = match_milli(js, k, cfg.pmod_cards, sm, kF); r != 0) return r > 0;
                return js.skip_val(3);
            })) return false;
            const auto& pc = cfg.pmod_cards;
            if (pc.ssd_port < 0 && pc.ssd_dual_port >= 0) return js.fail("ssd_dual_port without ssd_port");
            if (pc.ssd_dual_port >= 0 && !((pc.ssd_port == 0 && pc.ssd_dual_port == 1) || (pc.ssd_port == 2 && pc.ssd_dual_port == 3))) return js.fail("invalid dual SSD pair");
            if (pc.oled_port >= 0 && pc.acl_port == pc.oled_port) return js.fail("port collision: oled == acl");
            if (pc.ssd_port >= 0 && (pc.ssd_port == pc.oled_port || pc.ssd_port == pc.acl_port || (pc.ssd_dual_port >= 0 && (pc.ssd_dual_port == pc.oled_port || pc.ssd_dual_port == pc.acl_port))))
                return js.fail("port collision: ssd");
            return true;
        }
        return js.skip_val(2);
    });
}
} // namespace

std::string serialize_workspace3d_json(const Workspace3dConfig& cfg) {
    std::string base = bench::serialize_workspace_json(cfg.base);
    if (!cfg.has_3d_state) return base;
    const auto cl = base.rfind('}'); if (cl == std::string::npos) return base;
    std::size_t tr = cl; while (tr > 0 && (base[tr-1] == '\n' || base[tr-1] == '\r' || base[tr-1] == ' ' || base[tr-1] == '\t')) --tr;
    std::vector<uint32_t> nets;
    for (uint32_t n : cfg.probed_pmod_nets) if (n >= 27u && n <= 58u && std::find(nets.begin(), nets.end(), n) == nets.end() && nets.size() < 16u) nets.push_back(n);
    int ol = (cfg.pmod_cards.oled_port >= 0 && cfg.pmod_cards.oled_port <= 3) ? cfg.pmod_cards.oled_port : -1;
    int ac = (cfg.pmod_cards.acl_port >= 0 && cfg.pmod_cards.acl_port <= 3 && cfg.pmod_cards.acl_port != ol) ? cfg.pmod_cards.acl_port : -1;
    int ss = (cfg.pmod_cards.ssd_port >= 0 && cfg.pmod_cards.ssd_port <= 3) ? cfg.pmod_cards.ssd_port : -1;
    int sd = (ss >= 0 && ((ss == 0 && cfg.pmod_cards.ssd_dual_port == 1) || (ss == 2 && cfg.pmod_cards.ssd_dual_port == 3))) ? cfg.pmod_cards.ssd_dual_port : -1;
    if (ss >= 0 && (ss == ol || ss == ac || (sd >= 0 && (sd == ol || sd == ac)))) { ss = sd = -1; }
    auto bs = [](bool b) { return b ? "true" : "false"; };
    std::ostringstream e;
    e << ",\n  \"bench3d\": {\n    \"version\": 1,\n    \"camera\": {\n"
      << "      \"target_x_um\": " << clamp_milli(cfg.camera.target_x_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n"
      << "      \"target_y_um\": " << clamp_milli(cfg.camera.target_y_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n"
      << "      \"target_z_um\": " << clamp_milli(cfg.camera.target_z_mm, kCamTargetMinMm, kCamTargetMaxMm) << ",\n"
      << "      \"yaw_mdeg\": "    << clamp_milli(cfg.camera.yaw_deg, kCamYawMinDeg, kCamYawMaxDeg) << ",\n"
      << "      \"pitch_mdeg\": "  << clamp_milli(cfg.camera.pitch_deg, kCamPitchMinDeg, kCamPitchMaxDeg) << ",\n"
      << "      \"distance_um\": " << clamp_milli(cfg.camera.distance_mm, kCamDistanceMinMm, kCamDistanceMaxMm) << ",\n"
      << "      \"fov_mdeg\": "    << clamp_milli(cfg.camera.fov_deg, kCamFovMinDeg, kCamFovMaxDeg) << ",\n"
      << "      \"ortho_mode\": "  << bs(cfg.camera.ortho_mode) << ",\n      \"preset\": " << std::clamp(cfg.camera.preset, kCamPresetMin, kCamPresetMax) << "\n    },\n"
      << "    \"layout\": {\n      \"bottom_open\": " << bs(cfg.layout.bottom_open) << ",\n      \"right_open\": " << bs(cfg.layout.right_open)
      << ",\n      \"full_bleed\": " << bs(cfg.layout.full_bleed)
      << ",\n      \"bottom_px\": " << static_cast<int64_t>(std::llround(std::isfinite(cfg.layout.bottom_px) ? std::clamp(cfg.layout.bottom_px, 60.f, 4000.f) : 286.f))
      << ",\n      \"right_px\": "  << static_cast<int64_t>(std::llround(std::isfinite(cfg.layout.right_px) ? std::clamp(cfg.layout.right_px, 200.f, 4000.f) : 360.f))
      << ",\n      \"theme_id\": " << std::clamp(cfg.layout.theme_id, 0, 1) << ",\n      \"lighting_rig\": " << std::clamp(cfg.layout.lighting_rig, 0, 2)
      << ",\n      \"show_pin_overlays\": " << bs(cfg.layout.show_pin_overlays) << ",\n      \"show_labels\": " << bs(cfg.layout.show_labels)
      << ",\n      \"workspace_mode\": " << std::clamp(cfg.layout.workspace_mode, 0, 2) << ",\n      \"vga_popped_out\": " << bs(cfg.layout.vga_popped_out)
      << ",\n      \"deck_open\": " << bs(cfg.layout.deck_open) << "\n    },\n    \"probed_pmod_nets\": [";
    for (std::size_t i = 0; i < nets.size(); ++i) { if (i) e << ", "; e << nets[i]; }
    e << "],\n    \"pmod_cards\": {\n";
    if (cfg.has_acl_oled_ports || ol >= 0 || ac >= 0) e << "      \"oled_port\": " << ol << ",\n      \"acl_port\": " << ac << ",\n";
    if (cfg.has_ssd_port || ss >= 0) e << "      \"ssd_port\": " << ss << ",\n      \"ssd_dual_port\": " << sd << ",\n";
    e << "      \"acl_pitch_mdeg\": " << clamp_milli(cfg.pmod_cards.acl_pitch_deg, -90, 90) << ",\n"
      << "      \"acl_roll_mdeg\": "  << clamp_milli(cfg.pmod_cards.acl_roll_deg, -90, 90) << ",\n"
      << "      \"acl_yaw_mdeg\": "   << clamp_milli(cfg.pmod_cards.acl_yaw_deg, -180, 180) << ",\n"
      << "      \"acl_free_fall\": "  << bs(cfg.pmod_cards.acl_free_fall) << ",\n      \"acl_vibration\": " << bs(cfg.pmod_cards.acl_vibration) << ",\n"
      << "      \"acl_vib_amp_mg\": " << clamp_milli(cfg.pmod_cards.acl_vib_amp_g, 0, 16) << ",\n"
      << "      \"acl_vib_freq_mhz\": " << clamp_milli(cfg.pmod_cards.acl_vib_freq_hz, 0, 500) << "\n    }\n  }\n}\n";
    return base.substr(0u, tr) + e.str();
}

bool parse_workspace3d_json(std::string_view json, Workspace3dConfig& out, std::string& err) {
    err.clear(); StreamJson js{json, 0u, {}}; Workspace3dConfig tmp{};
    bool found = false; std::size_t b0 = 0u, b1 = 0u;
    const bool ok = js.for_each_obj(1, [&](const std::string& k, std::size_t ps, std::size_t pc) {
        if (k == "bench3d") {
            if (found) return js.fail("duplicate root \"bench3d\" key");
            found = tmp.has_3d_state = true;
            if (!parse_bench3d(js, tmp)) return false;
            const std::size_t pe = js.pos; js.ws();
            if (pc != std::string_view::npos) { b0 = pc; b1 = pe; }
            else if (js.pos < js.src.size() && js.src[js.pos] == ',') { b0 = ps; b1 = js.pos + 1u; }
            else { b0 = ps; b1 = pe; }
            return true;
        }
        return js.skip_val(1);
    });
    if (!ok) { err = js.err; return false; }
    js.ws(); if (js.pos < js.src.size()) { err = "unexpected trailing character"; return false; }
    std::string bjson; std::string_view bview = json;
    if (found && b1 > b0 && b1 <= json.size()) { bjson = std::string(json.substr(0u, b0)) + std::string(json.substr(b1)); bview = bjson; }
    if (!bench::parse_workspace_json(bview, tmp.base, err)) return false;
    out = std::move(tmp); return true;
}

bool save_workspace3d_file(const std::filesystem::path& path, const Workspace3dConfig& cfg, std::string& err) {
    err.clear(); if (path.empty()) { err = "workspace3d file path is empty"; return false; }
    const std::string payload = serialize_workspace3d_json(cfg);
    std::string tmpl;
    if (!stage_atomic_temp(path.parent_path(), ".vzlab_ws3d_tmp_XXXXXX", payload.data(), payload.size(), tmpl, err, "workspace3d")) return false;
    std::error_code ec; std::filesystem::rename(std::filesystem::path(tmpl), path, ec);
    if (ec) { (void)::unlink(tmpl.c_str()); err = "atomic workspace3d rename failed: " + ec.message(); return false; }
    return true;
}

bool load_workspace3d_file(const std::filesystem::path& path, Workspace3dConfig& out, std::string& err) {
    err.clear(); if (path.empty()) { err = "workspace3d file path is empty"; return false; }
    const int fd = ::open(path.c_str(), O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) { err = (errno == ENOENT ? "workspace3d file does not exist: " : "cannot open workspace3d file: ") + path.string(); return false; }
    struct G { int f; ~G() { if (f >= 0) (void)::close(f); } } g{fd};
    struct stat st{};
    if (::fstat(g.f, &st) != 0 || !S_ISREG(st.st_mode)) { err = "workspace3d path is not a regular file: " + path.string(); return false; }
    if (st.st_size < 0 || static_cast<uint64_t>(st.st_size) > kMaxWorkspace3dBytes) { err = "workspace3d file exceeds maximum size"; return false; }
    std::string content; content.reserve(static_cast<std::size_t>(st.st_size));
    std::array<char, 8192> buf{};
    for (;;) {
        const ssize_t n = ::read(g.f, buf.data(), buf.size());
        if (n < 0) { if (errno == EINTR) continue; err = "failed reading workspace3d file"; return false; }
        if (n == 0) break;
        if (content.size() + static_cast<std::size_t>(n) > kMaxWorkspace3dBytes) { err = "workspace3d file exceeds maximum size"; return false; }
        content.append(buf.data(), static_cast<std::size_t>(n));
    }
    return parse_workspace3d_json(content, out, err);
}

} // namespace vzlab::bench::d3d

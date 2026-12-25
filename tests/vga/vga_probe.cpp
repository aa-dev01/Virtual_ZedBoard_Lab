// Phase 7 M4a E2E probe: attaches to supervisor's companion VGA region (RO) and reports JSON.
#include "control/client.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"

#include <algorithm>
#include <charconv>
#include <chrono>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace {
using namespace vzlab;
using Clock = std::chrono::steady_clock;

uint64_t parse_u64(std::string_view t) {
    uint64_t v = 0;
    const auto r = std::from_chars(t.data(), t.data() + t.size(), v);
    if (t.empty() || r.ec != std::errc{} || r.ptr != t.data() + t.size()) throw ipc::Error("invalid integer: " + std::string(t));
    return v;
}
void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Attachment { ipc::VgaMapping vga; uint32_t caps{0}, vgen{0}; };

Attachment attach(control::Client& client, uint64_t timeout_ms = 2000) {
    Attachment a;
    a.vgen = ipc::visual_generation_tag(client.generation());
    std::string err;
    ipc::VisualMapping board;
    if (ipc::request_board_visual_shared_ex(client.socket(), a.vgen, board, 1000, err, &a.caps) != ipc::BoardVisualAttachOutcome::Attached)
        throw ipc::Error("board visual attach failed: " + err);
    if ((a.caps & ipc::kBoardVisualAttachCapVga) == 0u) throw ipc::Error("supervisor did not advertise VGA capability");
    const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms);
    constexpr uint32_t kAgain = static_cast<uint32_t>(-static_cast<int>(ipc::Status::again));
    for (;;) {
        const auto rem = std::chrono::ceil<std::chrono::milliseconds>(std::max(Clock::duration::zero(), deadline - Clock::now())).count();
        uint32_t st = 0u;
        const auto out = ipc::request_vga_visual_shared_ex(client.socket(), a.vgen, a.vga, static_cast<int>(std::clamp<int64_t>(rem, 1, 1000)), err, &st);
        if (out == ipc::BoardVisualAttachOutcome::Attached && a.vga) return a;
        if (out == ipc::BoardVisualAttachOutcome::Rejected && st == kAgain) {
            if (Clock::now() >= deadline) throw ipc::Error("VGA attach timed out: " + err);
            sleep_ms(5);
            continue;
        }
        throw ipc::Error("VGA attach failed: " + err);
    }
}

ipc::VgaSource wait_source(const ipc::VgaVisualRegion& r, uint64_t timeout_ms, bool any_bound, ipc::VgaSource want = ipc::VgaSource::Unbound) {
    const auto end = Clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        const auto s = ipc::get_vga_source_state(r);
        if ((any_bound ? s != ipc::VgaSource::Unbound : s == want) || Clock::now() >= end) return s;
        sleep_ms(5);
    }
}

void print_info(const ipc::VgaVisualRegion& r, const ipc::VgaFrameInfo& f, uint32_t caps, uint32_t vgen, bool have) {
    std::cout << "{\"source\":" << static_cast<unsigned>(ipc::get_vga_source_state(r))
              << ",\"signal\":" << static_cast<unsigned>(ipc::get_vga_live_signal(r))
              << ",\"have_frame\":" << (have ? "true" : "false")
              << ",\"width\":" << f.width << ",\"height\":" << f.height << ",\"rows_valid\":" << f.rows_valid
              << ",\"flags\":" << f.flags << ",\"timing_id\":" << f.timing_id << ",\"cpp_q8\":" << f.cpp_q8
              << ",\"h_total_px\":" << f.h_total_px << ",\"v_total_lines\":" << f.v_total_lines
              << ",\"h_sync_px\":" << f.h_sync_px << ",\"v_sync_lines\":" << f.v_sync_lines
              << ",\"line_clocks\":" << f.line_clocks << ",\"frame_seq\":" << f.frame_seq << ",\"sim_time_ps\":" << f.sim_time_ps
              << ",\"frames_decoded\":" << r.control.frames_decoded.load(std::memory_order_relaxed)
              << ",\"frames_dropped\":" << r.control.frames_dropped.load(std::memory_order_relaxed)
              << ",\"content_fnv1a64\":" << f.content_fnv1a64 << ",\"caps\":" << caps << ",\"generation\":" << vgen << "}";
}

uint64_t parse_timeout_only(const std::vector<std::string_view>& args, uint64_t def) {
    if (args.empty()) return def;
    if (args.size() == 2 && args[0] == "--timeout-ms") return parse_u64(args[1]);
    throw ipc::Error("accepts only --timeout-ms");
}

int capture(control::Client& client, const std::vector<std::string_view>& args) {
    uint64_t min_frames = 1, timeout_ms = 30000;
    std::string ppm;
    bool resume = true, pause = true;
    for (std::size_t i = 0; i < args.size(); ++i) {
        auto val = [&] { if (++i >= args.size()) throw ipc::Error("missing value"); return args[i]; };
        if (args[i] == "--min-frames") min_frames = parse_u64(val());
        else if (args[i] == "--timeout-ms") timeout_ms = parse_u64(val());
        else if (args[i] == "--ppm") ppm = std::string(val());
        else if (args[i] == "--no-resume") resume = false;
        else if (args[i] == "--no-pause") pause = false;
        else throw ipc::Error("unknown capture option: " + std::string(args[i]));
    }
    auto a = attach(client);
    const auto& r = *a.vga.ro();
    if (resume && client.command(ipc::Op::resume).status != ipc::Status::ok) throw ipc::Error("resume failed");
    auto buf = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels), best = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    ipc::VgaFrameInfo info{}, best_info{};
    bool have = false;
    uint64_t last_epoch = 0;
    const auto end = Clock::now() + std::chrono::milliseconds(timeout_ms);
    while (Clock::now() < end) {
        if (ipc::read_vga_frame(r, last_epoch, info, buf.get(), ipc::kVgaMaxPixels)) {
            last_epoch = info.epoch;
            if ((info.flags & ipc::kVgaFrameComplete) != 0u) {
                best_info = info; std::swap(buf, best); have = true;
                if (info.frame_seq >= min_frames) break;
            }
        }
        sleep_ms(5);
    }
    if (pause) (void)client.command(ipc::Op::pause);
    if (have && !ppm.empty()) {
        std::ofstream out(ppm, std::ios::binary);
        out << "P6\n" << best_info.width << ' ' << best_info.height << "\n255\n";
        std::vector<uint8_t> rgba(std::size_t{best_info.width} * 4u), rgb(std::size_t{best_info.width} * 3u);
        for (uint32_t y = 0; y < best_info.height; ++y) {
            ipc::vga_rgb444_to_rgba8(best.get() + std::size_t{y} * best_info.width, best_info.width, rgba.data());
            for (uint32_t x = 0; x < best_info.width; ++x)
                for (uint32_t c = 0; c < 3u; ++c) rgb[3u * x + c] = rgba[4u * x + c];
            out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        }
        if (!out) throw ipc::Error("cannot write PPM: " + ppm);
    }
    print_info(r, best_info, a.caps, a.vgen, have);
    std::cout << '\n';
    return have && best_info.frame_seq >= min_frames ? 0 : 3;
}

int info(control::Client& client, const std::vector<std::string_view>& args) {
    const uint64_t t = parse_timeout_only(args, 5000);
    auto a = attach(client);
    const auto& r = *a.vga.ro();
    (void)wait_source(r, t, true);
    ipc::VgaMapping dup; std::string err;
    const bool dup_rej = ipc::request_vga_visual_shared_ex(client.socket(), a.vgen, dup, 1000, err) == ipc::BoardVisualAttachOutcome::Rejected;
    if (client.command(ipc::Op::resume).status != ipc::Status::ok) throw ipc::Error("resume failed");
    sleep_ms(300);
    (void)client.command(ipc::Op::pause);
    std::cout << "{\"dup_rejected\":" << (dup_rej ? "true" : "false") << ",\"info\":";
    print_info(r, ipc::VgaFrameInfo{}, a.caps, a.vgen, false);
    std::cout << "}\n";
    return 0;
}

int restart_retire(const std::filesystem::path& sock, const std::vector<std::string_view>& args) {
    const uint64_t t = parse_timeout_only(args, 10000);
    control::Client first(sock);
    auto a = attach(first);
    const auto old_live = wait_source(*a.vga.ro(), t, false, ipc::VgaSource::Live);
    if (control::Client(sock).command(ipc::Op::restart, 0, 0, static_cast<int>(t)).status != ipc::Status::ok) throw ipc::Error("restart failed");
    const auto old_after = wait_source(*a.vga.ro(), t, false, ipc::VgaSource::Retired);
    control::Client second(sock);
    auto b = attach(second);
    const auto new_live = wait_source(*b.vga.ro(), t, false, ipc::VgaSource::Live);
    std::cout << "{\"old_generation\":" << a.vgen << ",\"new_generation\":" << b.vgen
              << ",\"old_source_before\":" << static_cast<unsigned>(old_live)
              << ",\"old_source_after\":" << static_cast<unsigned>(old_after)
              << ",\"new_source\":" << static_cast<unsigned>(new_live) << "}\n";
    return 0;
}
} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3) { std::cerr << "usage: vzlab-vga-probe <socket> capture|info|restart-retire [options]\n"; return 2; }
        const std::filesystem::path sock = argv[1];
        const std::string_view act = argv[2];
        std::vector<std::string_view> args(argv + 3, argv + argc);
        if (act == "restart-retire") return restart_retire(sock, args);
        control::Client client(sock);
        if (act == "capture") return capture(client, args);
        if (act == "info") return info(client, args);
        std::cerr << "unknown action: " << act << '\n';
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "vzlab-vga-probe: " << e.what() << '\n';
        return 1;
    }
}

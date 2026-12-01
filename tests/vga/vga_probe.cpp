// Phase 7 M4a E2E probe: attaches to the supervisor's companion VGA region
// (read-only) and reports decoded frames as JSON for tests/vga/test_vga_e2e.py.
//
//   vzlab-vga-probe <sock> capture --min-frames N --timeout-ms T [--ppm out.ppm] [--no-resume] [--no-pause]
//   vzlab-vga-probe <sock> info --timeout-ms T
//   vzlab-vga-probe <sock> restart-retire --timeout-ms T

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

uint64_t parse_u64(std::string_view text) {
    uint64_t v = 0;
    const auto r = std::from_chars(text.data(), text.data() + text.size(), v);
    if (text.empty() || r.ec != std::errc{} || r.ptr != text.data() + text.size()) {
        throw ipc::Error("invalid integer: " + std::string(text));
    }
    return v;
}

void sleep_ms(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }

struct Attachment {
    ipc::VgaMapping vga;
    uint32_t caps{0};
    uint32_t vgen{0};
};

Attachment attach(control::Client& client, uint64_t timeout_ms = 2000) {
    Attachment a;
    a.vgen = ipc::visual_generation_tag(client.generation());
    std::string err;
    ipc::VisualMapping board;
    const auto board_outcome =
        ipc::request_board_visual_shared_ex(client.socket(), a.vgen, board, 1000, err, &a.caps);
    if (board_outcome != ipc::BoardVisualAttachOutcome::Attached) {
        throw ipc::Error("board visual attach failed: " + err);
    }
    if ((a.caps & ipc::kBoardVisualAttachCapVga) == 0u) {
        throw ipc::Error("supervisor did not advertise the VGA capability");
    }
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    constexpr uint32_t kAgainStatus = static_cast<uint32_t>(-static_cast<int>(ipc::Status::again));
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        const auto rem_ms = std::chrono::ceil<std::chrono::milliseconds>(
                                deadline > now ? (deadline - now) : std::chrono::steady_clock::duration::zero())
                                .count();
        const int attempt_timeout_ms = static_cast<int>(std::clamp<int64_t>(rem_ms, 1, 1000));
        uint32_t reply_status = 0u;
        const auto outcome =
            ipc::request_vga_visual_shared_ex(client.socket(), a.vgen, a.vga, attempt_timeout_ms, err, &reply_status);
        if (outcome == ipc::BoardVisualAttachOutcome::Attached && a.vga) {
            return a;
        }
        if (outcome == ipc::BoardVisualAttachOutcome::Rejected && reply_status == kAgainStatus) {
            if (std::chrono::steady_clock::now() >= deadline) {
                throw ipc::Error("VGA attach timed out waiting for worker bind: " + err);
            }
            sleep_ms(5);
            continue;
        }
        throw ipc::Error("VGA attach failed: " + err);
    }
}

ipc::VgaSource wait_source(const ipc::VgaVisualRegion& r, uint64_t timeout_ms, bool want_bound,
                           ipc::VgaSource want = ipc::VgaSource::Unbound) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    for (;;) {
        const auto s = ipc::get_vga_source_state(r);
        if (want_bound ? s != ipc::VgaSource::Unbound : s == want) return s;
        if (std::chrono::steady_clock::now() >= end) return s;
        sleep_ms(5);
    }
}

void print_info(const ipc::VgaVisualRegion& r, const ipc::VgaFrameInfo& f, uint32_t caps, uint32_t vgen,
                bool have_frame) {
    std::cout << "{\"source\":" << static_cast<unsigned>(ipc::get_vga_source_state(r))
              << ",\"signal\":" << static_cast<unsigned>(ipc::get_vga_live_signal(r))
              << ",\"have_frame\":" << (have_frame ? "true" : "false")
              << ",\"width\":" << f.width << ",\"height\":" << f.height << ",\"rows_valid\":" << f.rows_valid
              << ",\"flags\":" << f.flags << ",\"timing_id\":" << f.timing_id << ",\"cpp_q8\":" << f.cpp_q8
              << ",\"h_total_px\":" << f.h_total_px << ",\"v_total_lines\":" << f.v_total_lines
              << ",\"h_sync_px\":" << f.h_sync_px << ",\"v_sync_lines\":" << f.v_sync_lines
              << ",\"line_clocks\":" << f.line_clocks << ",\"frame_seq\":" << f.frame_seq
              << ",\"sim_time_ps\":" << f.sim_time_ps
              << ",\"frames_decoded\":" << r.control.frames_decoded.load(std::memory_order_relaxed)
              << ",\"frames_dropped\":" << r.control.frames_dropped.load(std::memory_order_relaxed)
              << ",\"content_fnv1a64\":" << f.content_fnv1a64 << ",\"caps\":" << caps << ",\"generation\":" << vgen
              << "}";
}

int capture(control::Client& client, const std::vector<std::string_view>& args) {
    uint64_t min_frames = 1, timeout_ms = 30000;
    std::string ppm;
    bool resume = true, pause = true;
    for (std::size_t i = 0; i < args.size(); ++i) {
        auto value = [&]() -> std::string_view {
            if (++i >= args.size()) throw ipc::Error("missing value for " + std::string(args[i - 1]));
            return args[i];
        };
        if (args[i] == "--min-frames") min_frames = parse_u64(value());
        else if (args[i] == "--timeout-ms") timeout_ms = parse_u64(value());
        else if (args[i] == "--ppm") ppm = std::string(value());
        else if (args[i] == "--no-resume") resume = false;
        else if (args[i] == "--no-pause") pause = false;
        else throw ipc::Error("unknown capture option: " + std::string(args[i]));
    }
    auto a = attach(client);
    const auto& r = *a.vga.ro();
    if (resume) {
        const auto ack = client.command(ipc::Op::resume);
        if (ack.status != ipc::Status::ok) throw ipc::Error("resume failed");
    }
    auto buf = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    auto best = std::make_unique<uint16_t[]>(ipc::kVgaMaxPixels);
    ipc::VgaFrameInfo info{}, best_info{};
    bool have = false;
    uint64_t last_epoch = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (std::chrono::steady_clock::now() < end) {
        if (ipc::read_vga_frame(r, last_epoch, info, buf.get(), ipc::kVgaMaxPixels)) {
            last_epoch = info.epoch;
            if ((info.flags & ipc::kVgaFrameComplete) != 0u) {
                best_info = info;
                std::swap(buf, best);
                have = true;
                if (info.frame_seq >= min_frames) break;
            }
        }
        sleep_ms(5);
    }
    if (pause) (void)client.command(ipc::Op::pause);
    if (have && !ppm.empty()) {
        std::ofstream out(ppm, std::ios::binary);
        out << "P6\n" << best_info.width << ' ' << best_info.height << "\n255\n";
        std::vector<uint8_t> rgba(std::size_t{best_info.width} * 4u);
        std::vector<uint8_t> rgb(std::size_t{best_info.width} * 3u);
        for (uint32_t y = 0; y < best_info.height; ++y) {
            ipc::vga_rgb444_to_rgba8(best.get() + std::size_t{y} * best_info.width, best_info.width, rgba.data());
            for (uint32_t x = 0; x < best_info.width; ++x) {
                rgb[3u * x + 0u] = rgba[4u * x + 0u];
                rgb[3u * x + 1u] = rgba[4u * x + 1u];
                rgb[3u * x + 2u] = rgba[4u * x + 2u];
            }
            out.write(reinterpret_cast<const char*>(rgb.data()), static_cast<std::streamsize>(rgb.size()));
        }
        if (!out) throw ipc::Error("cannot write PPM: " + ppm);
    }
    print_info(r, best_info, a.caps, a.vgen, have);
    std::cout << '\n';
    return have && best_info.frame_seq >= min_frames ? 0 : 3;
}

int info(control::Client& client, const std::vector<std::string_view>& args) {
    uint64_t timeout_ms = 5000;
    if (args.size() == 2 && args[0] == "--timeout-ms") timeout_ms = parse_u64(args[1]);
    else if (!args.empty()) throw ipc::Error("info accepts only --timeout-ms");
    auto a = attach(client);
    const auto& r = *a.vga.ro();
    (void)wait_source(r, timeout_ms, true);
    // A second VGA attach on the same connection must be rejected.
    ipc::VgaMapping dup;
    std::string err;
    const bool dup_rejected = ipc::request_vga_visual_shared_ex(client.socket(), a.vgen, dup, 1000, err) ==
                              ipc::BoardVisualAttachOutcome::Rejected;
    if (client.command(ipc::Op::resume).status != ipc::Status::ok) throw ipc::Error("resume failed");
    sleep_ms(300);
    (void)client.command(ipc::Op::pause);
    std::cout << "{\"dup_rejected\":" << (dup_rejected ? "true" : "false") << ",\"info\":";
    print_info(r, ipc::VgaFrameInfo{}, a.caps, a.vgen, false);
    std::cout << "}\n";
    return 0;
}

int restart_retire(const std::filesystem::path& sock, const std::vector<std::string_view>& args) {
    uint64_t timeout_ms = 10000;
    if (args.size() == 2 && args[0] == "--timeout-ms") timeout_ms = parse_u64(args[1]);
    else if (!args.empty()) throw ipc::Error("restart-retire accepts only --timeout-ms");
    control::Client first(sock);
    auto a = attach(first);
    const auto& old_region = *a.vga.ro();
    const auto old_live = wait_source(old_region, timeout_ms, false, ipc::VgaSource::Live);
    {
        control::Client ctl(sock);
        const auto reply = ctl.command(ipc::Op::restart, 0, 0, static_cast<int>(timeout_ms));
        if (reply.status != ipc::Status::ok) throw ipc::Error("restart failed");
    }
    const auto old_after = wait_source(old_region, timeout_ms, false, ipc::VgaSource::Retired);
    control::Client second(sock);
    auto b = attach(second);
    const auto new_live = wait_source(*b.vga.ro(), timeout_ms, false, ipc::VgaSource::Live);
    std::cout << "{\"old_generation\":" << a.vgen << ",\"new_generation\":" << b.vgen
              << ",\"old_source_before\":" << static_cast<unsigned>(old_live)
              << ",\"old_source_after\":" << static_cast<unsigned>(old_after)
              << ",\"new_source\":" << static_cast<unsigned>(new_live) << "}\n";
    return 0;
}

} // namespace

int main(int argc, char** argv) {
    try {
        if (argc < 3) {
            std::cerr << "usage: vzlab-vga-probe <socket> capture|info|restart-retire [options]\n";
            return 2;
        }
        const std::filesystem::path sock = argv[1];
        const std::string_view action = argv[2];
        std::vector<std::string_view> args(argv + 3, argv + argc);
        if (action == "restart-retire") return restart_retire(sock, args);
        control::Client client(sock);
        if (action == "capture") return capture(client, args);
        if (action == "info") return info(client, args);
        std::cerr << "unknown action: " << action << '\n';
        return 2;
    } catch (const std::exception& e) {
        std::cerr << "vzlab-vga-probe: " << e.what() << '\n';
        return 1;
    }
}

#include "artifacts.hpp"
#include "cli.hpp"
#include "project_launcher.hpp"
#include "rtl_bindings.hpp"
#include "bench/3d/analyzer_lanes.hpp"
#include "bench/3d/board_model.hpp"
#include "bench/3d/board_power.hpp"
#include "bench/3d/control_client.hpp"
#include "bench/3d/deck_layout.hpp"
#include "bench/3d/display_metrics.hpp"
#include "bench/3d/highlight_bus.hpp"
#include "bench/3d/hud_layout.hpp"
#include "bench/3d/keymap.hpp"
#include "bench/3d/label_layout.hpp"
#include "bench/3d/lighting.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/onboarding.hpp"
#include "bench/3d/pmod_cards.hpp"
#include "bench/3d/png_writer.hpp"
#include "bench/3d/probe_mask_sync.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/scope_markers.hpp"
#include "bench/3d/scope_truth.hpp"
#include "bench/3d/silkscreen.hpp"
#include "bench/3d/slow_motion.hpp"
#include "bench/3d/studio_settings.hpp"
#include "bench/3d/theme.hpp"
#include "bench/3d/top_bar_plan.hpp"
#include "bench/3d/workbench_layout.hpp"
#include "bench/3d/workspace3d.hpp"
#include "bench/waveform.hpp"
#include "ipc/board_visual.hpp"
#include "ipc/transport.hpp"
#include "ipc/vga_visual.hpp"
#include "worker/pmod_card_runtime.hpp"
#include "worker/pmod_visual_bridge.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdint>
#include <cstdlib>
#include <dirent.h>
#include <fcntl.h>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <linux/memfd.h>
#include <optional>
#include <poll.h>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <systemc>
#include <thread>
#include <utility>
#include <unistd.h>
#include <vector>

namespace {

using namespace vzlab::bench::d3d;

void require(bool cond, std::string_view msg) {
    if (!cond) {
        throw std::runtime_error(std::string(msg));
    }
}

bool approx(float a, float b, float eps = 1e-3f) noexcept {
    return std::abs(a - b) <= eps;
}

void test_board_model() {
    require(approx(kBoardWidthMm, 160.0f), "board width mismatch");
    require(approx(kBoardDepthMm, 134.6f), "board depth mismatch");
    require(approx(kBoardThicknessMm, 1.6f), "board thickness mismatch");

    const PartSpec* pcb = find_part_by_id(0u);
    require(pcb != nullptr && pcb->name == "PCB" && pcb->kind == PartKind::PcbSlab, "missing PCB part");
    require(approx(pcb->center_mm.x, 0.0f) && approx(pcb->center_mm.z, 0.0f) && approx(pcb->center_mm.y, 0.8f),
            "PCB center mismatch");

    std::set<uint32_t> seen_ids;
    std::set<std::string_view> seen_names;
    int switch_count = 0;
    int led_count = 0;
    int button_count = 0;
    int pmod_count = 0;
    int mounting_count = 0;

    for (const auto& p : kBoardParts) {
        require(!p.name.empty(), "empty part name");
        require(seen_ids.insert(p.id).second, "duplicate part id");
        require(seen_names.insert(p.name).second, "duplicate part name");
        require(p.size_mm.x > 0.0f && p.size_mm.y > 0.0f && p.size_mm.z > 0.0f, "degenerate part size");
        if (p.kind == PartKind::SlideSwitch && p.interactive) {
            ++switch_count;
            require(p.signal_net_id == 16, "switch net id != 16");
            require(p.bit_index >= 0 && p.bit_index < 8, "switch bit_index out of range");
        }
        if (p.kind == PartKind::LedSmd && p.signal_net_id == 18) {
            ++led_count;
            require(p.emissive_index == p.bit_index, "LED emissive index != bit_index");
        }
        if (p.kind == PartKind::TactButton) {
            ++button_count;
        }
        if (p.kind == PartKind::PmodHeader2x6) {
            ++pmod_count;
        }
        if (p.kind == PartKind::MountingHole) {
            ++mounting_count;
        }
    }

    require(switch_count == 8, "expected 8 user slide switches");
    require(led_count == 8, "expected 8 user SMD LEDs");
    require(button_count == 9, "expected 9 tact buttons");
    require(pmod_count == 5, "expected 5 Pmod headers (JA..JE)");
    require(mounting_count == 4, "expected 4 mounting holes");

    // Verify SW7 (leftmost) -> SW0 (rightmost) ordering and pin labels
    const PartSpec* sw7 = find_part_by_name("SW7");
    const PartSpec* sw0 = find_part_by_name("SW0");
    const PartSpec* ld7 = find_part_by_name("LD7");
    const PartSpec* ld0 = find_part_by_name("LD0");
    require(sw7 && sw0 && ld7 && ld0, "missing SW/LD endpoints");
    require(sw7->center_mm.x < sw0->center_mm.x, "SW7 must be left of SW0");
    require(approx(sw7->center_mm.x, ld7->center_mm.x) && approx(sw0->center_mm.x, ld0->center_mm.x),
            "LEDs must align above switches");
    require(sw0->pin_label == "F22" && sw7->pin_label == "M15", "SW pin label mismatch");
    require(ld0->pin_label == "T22" && ld7->pin_label == "U14", "LD pin label mismatch");

    // Verify iconic Rev D peripherals exist
    for (std::string_view req_name : {"DISP1", "BTNC", "BTND", "BTNL", "BTNR", "BTNU",
                                      "PB1", "PB2", "PROG", "PS-RST", "LD12", "LD13",
                                      "JA", "JB", "JC", "JD", "JE", "J20", "SW8",
                                      "J17", "J14", "J13", "J6", "J7", "J5", "J4",
                                      "J11", "ETH_LINK", "ETH_ACT", "J9", "J10",
                                      "J2", "JP7-11", "ZYNQ", "IC25", "IC26", "J1",
                                      "JTAG", "IC6", "IC7", "IC29", "L6", "L7",
                                      "C365", "C366", "J18"}) {
        require(find_part_by_name(req_name) != nullptr, "missing required ZedBoard part");
    }

    // Verify 32 Pmod signal pin OBBs covering canonical nets 27..58
    const auto pins = pmod_pin_specs();
    require(pins.size() == 32u, "expected 32 Pmod pin specs");
    std::set<uint32_t> nets;
    for (const auto& pin : pins) {
        require(pin.net_id >= 27u && pin.net_id <= 58u, "Pmod net_id outside 27..58");
        require(nets.insert(pin.net_id).second, "duplicate Pmod net_id");
        require(pin.obb.half_extents.x > 0.5f && pin.obb.half_extents.y > 0.5f && pin.obb.half_extents.z > 0.5f,
                "degenerate Pmod pin OBB");
        const PartSpec* hdr = find_part_by_name(pin.port_name);
        require(hdr != nullptr, "Pmod pin missing parent header");
        const OBB hdr_obb = OBB::from_center_size_yaw(hdr->center_mm, hdr->size_mm, hdr->yaw_deg);
        const auto hit = intersect_ray_obb({{pin.obb.center.x, 30.0f, pin.obb.center.z}, {0.0f, -1.0f, 0.0f}}, hdr_obb);
        require(hit.has_value(), "Pmod pin OBB not aligned inside parent header");
    }
    require(nets.size() == 32u, "missing Pmod canonical nets");

    const uint64_t h1 = board_layout_hash();
    const uint64_t h2 = board_layout_hash();
    require(h1 != 0ULL && h1 == h2, "board_layout_hash must be non-zero and deterministic");
    std::cout << "PASS bench3d.board-model (parts=" << kBoardParts.size()
              << ", hash=" << std::hex << h1 << std::dec << ")\n";
}

void test_meshgen_golden() {
    const MeshData mesh = generate_zedboard_mesh();
    require(mesh.total_triangles() >= 15000u && mesh.total_triangles() < 80000u,
            "mesh triangle count out of Wave 3 bounds [15000, 80000)");
    require(!mesh.vertices.empty() && !mesh.indices.empty(), "empty mesh");
    require(mesh.indices.size() % 3u == 0u, "index buffer not divisible by 3");

    for (const auto& v : mesh.vertices) {
        require(std::isfinite(v.pos.x) && std::isfinite(v.pos.y) && std::isfinite(v.pos.z), "non-finite vertex pos");
        require(std::isfinite(v.normal.x) && std::isfinite(v.normal.y) && std::isfinite(v.normal.z), "non-finite normal");
        require(approx(length(v.normal), 1.0f, 1e-3f), "vertex normal not unit length");
    }
    for (uint32_t idx : mesh.indices) {
        require(idx < mesh.vertices.size(), "vertex index out of range");
    }

    int board_top_count = 0;
    int static_count = 0;
    int switch_count = 0;
    int button_count = 0;
    int oled_count = 0;
    int desk_count = 0;
    int led_lens_count = 0;

    for (const auto& r : mesh.ranges) {
        require(r.index_count > 0u && (r.index_count % 3u) == 0u, "invalid DrawRange index_count");
        require(r.index_offset + r.index_count <= mesh.indices.size(), "DrawRange out of bounds");
        switch (r.kind) {
        case SubmeshKind::BoardTop: ++board_top_count; break;
        case SubmeshKind::StaticParts: ++static_count; break;
        case SubmeshKind::SwitchLever: ++switch_count; break;
        case SubmeshKind::ButtonPlunger: ++button_count; break;
        case SubmeshKind::OledGlass: ++oled_count; break;
        case SubmeshKind::DeskPlane: ++desk_count; break;
        case SubmeshKind::LedLens: ++led_lens_count; break;
        }
    }

    require(board_top_count == 1, "expected 1 BoardTop range");
    require(static_count == 1, "expected 1 StaticParts range");
    require(switch_count == 9, "expected 9 SwitchLever ranges (8 user switches + SW8 power slider)");
    require(button_count == 9, "expected 9 ButtonPlunger ranges");
    require(oled_count == 1, "expected 1 OledGlass range");
    require(desk_count == 1, "expected 1 DeskPlane range");
    require(led_lens_count == 12, "expected 12 LedLens ranges");

    const MeshData mesh2 = generate_zedboard_mesh();
    const uint64_t h1 = hash_mesh(mesh);
    const uint64_t h2 = hash_mesh(mesh2);
    constexpr uint64_t kExpectedMeshHash = 0x6e840943c63e6b39ULL; // PR 3b: SW0..7 actuator contrast
    if (h1 != kExpectedMeshHash) {
        std::ostringstream os;
        os << "mesh golden hash mismatch: got 0x" << std::hex << h1 << ", expected 0x" << kExpectedMeshHash;
        require(false, os.str());
    }
    require(h1 != 0ULL && h1 == h2, "mesh generation must be deterministic");
    std::cout << "PASS bench3d.meshgen-golden (tris=" << mesh.total_triangles()
              << ", hash=" << std::hex << h1 << std::dec << ")\n";
}

void test_silkscreen_golden() {
    const PcbTextureSet tex_a = bake_pcb_textures(512u);
    const PcbTextureSet tex_b = bake_pcb_textures(512u);
    require(tex_a.width == 512u && tex_a.height == 512u, "texture dimensions mismatch");
    require(tex_a.albedo_ao_rgba.size() == 512u * 512u * 4u, "albedo_ao buffer size mismatch");
    require(tex_a.material_normal_rgba.size() == 512u * 512u * 4u, "material_normal buffer size mismatch");
    require(tex_a.albedo_ao_mips.size() == 9u && tex_a.material_normal_mips.size() == 9u,
            "expected 9 CPU box-filter mip levels (256..1) for 512^2 atlas");
    require(tex_a.albedo_ao_mips.back().width == 1u && tex_a.albedo_ao_mips.back().height == 1u,
            "last albedo mip must be 1x1");
    require(tex_a.material_normal_mips.back().width == 1u && tex_a.material_normal_mips.back().height == 1u,
            "last mat_norm mip must be 1x1");
    const uint64_t ha = tex_a.hash();
    const uint64_t hb = tex_b.hash();
    constexpr uint64_t kExpectedSilk512Hash = 0x844eab783870257dULL;
    require(ha != 0ULL && ha == hb && ha == kExpectedSilk512Hash, "bake_pcb_textures golden hash mismatch");

    // Verify presence of white silkscreen, copper/gold pads, AO darkening under Zynq, and normal map gradients
    bool saw_white = false;
    bool saw_gold = false;
    bool saw_ao_dark = false;
    bool saw_normal_slope = false;
    for (std::size_t i = 0; i < tex_a.albedo_ao_rgba.size(); i += 4u) {
        const uint8_t r = tex_a.albedo_ao_rgba[i + 0u];
        const uint8_t g = tex_a.albedo_ao_rgba[i + 1u];
        const uint8_t b = tex_a.albedo_ao_rgba[i + 2u];
        const uint8_t ao = tex_a.albedo_ao_rgba[i + 3u];
        if (r > 220u && g > 220u && b > 220u) {
            saw_white = true;
        }
        if (r > 190u && g > 150u && b < 100u && tex_a.material_normal_rgba[i + 1u] > 180u) {
            saw_gold = true;
        }
        if (ao < 140u) {
            saw_ao_dark = true;
        }
        const uint8_t nx = tex_a.material_normal_rgba[i + 2u];
        const uint8_t ny = tex_a.material_normal_rgba[i + 3u];
        if (nx != 128u || ny != 128u) {
            saw_normal_slope = true;
        }
    }
    require(saw_white, "missing white silkscreen pixels");
    require(saw_gold, "missing metallic gold pads");
    require(saw_ao_dark, "missing contact AO darkening");
    require(saw_normal_slope, "missing normal map slope variation");

    // Cache save/load & corruption rejection in unique per-process temp root with RAII cleanup
    struct TempDirGuard {
        std::filesystem::path path;
        TempDirGuard() {
            std::string tmpl = (std::filesystem::temp_directory_path() / "vzlab_bench3d_test_XXXXXX").string();
            char* created = ::mkdtemp(tmpl.data());
            require(created != nullptr, "mkdtemp failed for silkscreen cache test root");
            path = created;
        }
        ~TempDirGuard() {
            if (!path.empty()) {
                std::error_code rm_ec;
                std::filesystem::remove_all(path, rm_ec);
            }
        }
        TempDirGuard(const TempDirGuard&) = delete;
        TempDirGuard& operator=(const TempDirGuard&) = delete;
    } tmp_root;

    const auto tmp_dir = tmp_root.path / "cache";
    const auto cache_path = cache_file_path(512u, tmp_dir);
    require(save_pcb_cache(tex_a, cache_path), "save_pcb_cache failed");
    const auto loaded = load_pcb_cache(cache_path, 512u);
    require(loaded.has_value() && loaded->hash() == ha, "load_pcb_cache hash mismatch");

    // Verify save_pcb_cache + load_pcb_cache round-trips cleanly even when caller omits mip vectors
    {
        PcbTextureSet base_only{};
        base_only.width = tex_a.width;
        base_only.height = tex_a.height;
        base_only.albedo_ao_rgba = tex_a.albedo_ao_rgba;
        base_only.material_normal_rgba = tex_a.material_normal_rgba;
        require(save_pcb_cache(base_only, cache_path), "save_pcb_cache failed for base-only texture");
        const auto reloaded = load_pcb_cache(cache_path, 512u);
        require(reloaded.has_value() && reloaded->hash() == ha,
                "load_pcb_cache rejected valid base-only texture saved without precomputed mips");
    }

    // Corrupt a byte at the tail and verify cache rejects corruption and rebakes cleanly
    {
        std::fstream f(cache_path, std::ios::in | std::ios::out | std::ios::binary);
        require(f.is_open(), "failed to open cache file for corruption test");
        f.seekp(-1, std::ios::end);
        const char bad = static_cast<char>(loaded->material_normal_rgba.back() ^ 0xFFu);
        f.write(&bad, 1);
    }
    require(!load_pcb_cache(cache_path, 512u).has_value(), "corrupted cache was not rejected");

    // Verify stale VZP1 cache header is strictly rejected by VZP2 loader
    {
        struct LegacyVzp1Header {
            uint64_t magic;
            uint32_t version;
            uint32_t size;
            uint64_t layout_hash;
            uint64_t payload_hash;
            uint64_t byte_len;
        };
        const LegacyVzp1Header legacy_hdr{
            0x565A504342303031ULL,
            1u,
            512u,
            board_layout_hash(),
            ha,
            512u * 512u * 4u,
        };
        std::fstream f(cache_path, std::ios::in | std::ios::out | std::ios::binary);
        require(f.is_open(), "failed to open cache file for VZP1 rejection test");
        f.seekp(0, std::ios::beg);
        f.write(reinterpret_cast<const char*>(&legacy_hdr), sizeof(legacy_hdr));
    }
    require(!load_pcb_cache(cache_path, 512u).has_value(), "stale VZP1 cache was not rejected");

    const PcbTextureSet rebaked = load_or_bake_pcb_textures(512u, tmp_dir);
    require(rebaked.hash() == ha, "rebaked cache hash mismatch");

    // Verify group/world-writable cache files, unsafe cache directories, and symlinked cache files are rejected
    {
        const auto perm_dir = tmp_root.path / "perm_dir";
        require(::mkdir(perm_dir.c_str(), 0700) == 0, "failed to create private 0700 perm_dir");
        const auto perm_cache = cache_file_path(512u, perm_dir);
        require(save_pcb_cache(tex_a, perm_cache), "save_pcb_cache failed in private 0700 dir");
        const auto perm_loaded = load_pcb_cache(perm_cache, 512u);
        require(perm_loaded.has_value() && perm_loaded->hash() == ha,
                "load_pcb_cache failed on valid 0600 cache in 0700 dir");

        require(::chmod(perm_cache.c_str(), 0664) == 0, "failed to chmod cache file to 0664");
        require(!load_pcb_cache(perm_cache, 512u).has_value(),
                "load_pcb_cache must reject group/world-writable cache file");
        require(::chmod(perm_cache.c_str(), 0600) == 0, "failed to restore cache file mode to 0600");
        const auto restored_loaded = load_pcb_cache(perm_cache, 512u);
        require(restored_loaded.has_value() && restored_loaded->hash() == ha,
                "load_pcb_cache failed after restoring cache file mode to 0600");

        require(::chmod(perm_dir.c_str(), 0777) == 0, "failed to chmod perm_dir to 0777");
        require(!load_pcb_cache(perm_cache, 512u).has_value(),
                "load_pcb_cache must reject existing cache file in group/world-writable dir");
        require(!save_pcb_cache(tex_a, perm_cache),
                "save_pcb_cache must reject group/world-writable dir");
        require(::chmod(perm_dir.c_str(), 0700) == 0, "failed to restore perm_dir mode to 0700");

        const auto sym_dir = tmp_root.path / "sym_dir";
        require(::mkdir(sym_dir.c_str(), 0700) == 0, "failed to create private 0700 sym_dir");
        const auto sym_cache = cache_file_path(512u, sym_dir);
        std::error_code sym_ec;
        std::filesystem::create_symlink(cache_path, sym_cache, sym_ec);
        require(!sym_ec, "failed to create symlink cache fixture");
        require(!load_pcb_cache(sym_cache, 512u).has_value(),
                "load_pcb_cache must reject symlinked cache files");
    }

    // Verify cache_file_path never falls back to /tmp when XDG_CACHE_HOME and HOME are unset or relative
    {
        struct EnvGuard {
            std::optional<std::string> old_xdg;
            std::optional<std::string> old_home;
            EnvGuard() {
                if (const char* v = std::getenv("XDG_CACHE_HOME")) old_xdg = v;
                if (const char* v = std::getenv("HOME")) old_home = v;
            }
            ~EnvGuard() {
                if (old_xdg.has_value()) {
                    ::setenv("XDG_CACHE_HOME", old_xdg->c_str(), 1);
                } else {
                    ::unsetenv("XDG_CACHE_HOME");
                }
                if (old_home.has_value()) {
                    ::setenv("HOME", old_home->c_str(), 1);
                } else {
                    ::unsetenv("HOME");
                }
            }
        } env_guard;

        ::unsetenv("XDG_CACHE_HOME");
        ::unsetenv("HOME");
        require(cache_file_path(512u).empty(), "cache_file_path must return empty when XDG_CACHE_HOME and HOME are unset");
        ::setenv("XDG_CACHE_HOME", "relative/cache/dir", 1);
        require(cache_file_path(512u).empty(), "cache_file_path must reject relative XDG_CACHE_HOME");
        require(cache_file_path(512u, "relative/override").empty(), "cache_file_path must reject relative override_dir");
    }

    // Quick verification & timing of 2048 texture bake dimensions + CPU mips
    const auto t0 = std::chrono::steady_clock::now();
    const PcbTextureSet tex_2k = bake_pcb_textures(2048u);
    const auto t1 = std::chrono::steady_clock::now();
    const auto bake_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();
    require(tex_2k.width == 2048u && tex_2k.albedo_ao_rgba.size() == 2048u * 2048u * 4u,
            "2048x2048 bake dimension mismatch");
    require(tex_2k.albedo_ao_mips.size() == 11u && tex_2k.material_normal_mips.size() == 11u,
            "expected 11 CPU mip levels for 2048^2 atlas");

    std::cout << "PASS bench3d.silkscreen-golden (512 hash=" << std::hex << ha << std::dec
              << ", 2048_bake_ms=" << bake_ms << ")\n";
}

Vec2 project_to_screen(const Vec3& world, const Mat4& vp_mat, const Rect& vp) noexcept {
    const Vec3 ndc = vp_mat.transform_point(world);
    return {
        vp.x + (ndc.x * 0.5f + 0.5f) * vp.w,
        vp.y + (0.5f - ndc.y * 0.5f) * vp.h,
    };
}

void test_scene_picking() {
    BenchScene scene;
    const Rect vp{0.0f, 44.0f, 960.0f, 640.0f};
    SceneInput in{};

    // Step initial settled TopDown frame
    SceneFrame f0 = scene.step(in, vp, 0.016f, false);
    require(f0.dynamic_parts.size() == 18u, "expected 18 dynamic parts (8 switches + 9 buttons + SW8 slider)");
    require(f0.leds[kEmissivePower].intensity > 0.9f, "POWER LED should be lit when power_good=true");

    // Verify projecting EVERY interactive part center to screen and picking hits exact targets
    for (std::string_view name : {"SW0", "SW1", "SW2", "SW3", "SW4", "SW5", "SW6", "SW7",
                                  "BTNC", "BTND", "BTNL", "BTNR", "BTNU",
                                  "PB1", "PB2", "PROG", "PS-RST", "DISP1", "ZYNQ", "J1", "J11"}) {
        const PartSpec* part = find_part_by_name(name);
        require(part != nullptr, "missing test part");
        const Vec2 sp = project_to_screen(part->center_mm, f0.view_proj, vp);
        const auto hit = scene.pick(sp.x, sp.y, vp);
        require(hit.has_value(), "expected pick hit");
        require(hit->kind == PickHit::Kind::Part && hit->id == part->id, "picked wrong part");
    }

    // SW8 (PWR_SW) picks as the dedicated power switch: it is NOT one of the 8 net-16 user switches.
    {
        const PartSpec* sw8 = find_part_by_name("SW8");
        require(sw8 != nullptr && sw8->id == kPartIdPowerSwitch, "SW8 must be kPartIdPowerSwitch");
        require(sw8->kind == PartKind::SlideSwitch && !sw8->interactive && sw8->signal_net_id != 16,
                "SW8 stays non-interactive (net-16 interactive switch invariant)");
        const Vec2 sp = project_to_screen(sw8->center_mm, f0.view_proj, vp);
        const auto hit = scene.pick(sp.x, sp.y, vp);
        require(hit.has_value() && hit->kind == PickHit::Kind::Part && hit->id == kPartIdPowerSwitch,
                "SW8 pick must report kPartIdPowerSwitch");
        int interactive_switches = 0;
        for (const auto& part : kBoardParts) {
            if (part.kind == PartKind::SlideSwitch && part.interactive && part.signal_net_id == 16) {
                ++interactive_switches;
            }
        }
        require(interactive_switches == 8, "still exactly 8 interactive net-16 switches");
    }

    // Verify ALL 32 Pmod signal pins (JA..JD, nets 27..58) pick cleanly as PmodPin
    const auto pins = pmod_pin_specs();
    for (const auto& pin : pins) {
        const Vec2 pin_sp = project_to_screen(pin.obb.center, f0.view_proj, vp);
        const auto pin_hit = scene.pick(pin_sp.x, pin_sp.y, vp);
        require(pin_hit.has_value() && pin_hit->kind == PickHit::Kind::PmodPin && pin_hit->id == pin.net_id,
                "failed to pick Pmod signal pin");
    }

    // Verify off-board desk corner misses parts
    const Vec2 off_board = project_to_screen({-150.0f, 0.0f, -120.0f}, f0.view_proj, vp);
    require(!scene.pick(off_board.x, off_board.y, vp).has_value(), "off-board ray must return nullopt");

    // Verify preset smooth transition (250 ms) + switch/button spring animation + LED states
    scene.camera().apply_preset(CameraPreset::IsometricDesk, false);
    in.switches_val = 0x55u;
    in.buttons_val = 0x01u;
    in.leds_val = 0x03u;
    in.leds_x = 0x04u;
    in.leds_z = 0x08u;
    in.fault_mask_64 = (1ULL << 18u);
    in.eth_link = true;
    in.eth_act = true;

    SceneFrame anim_mid = scene.step(in, vp, 0.125f, false);
    require(anim_mid.needs_redraw, "scene should request redraw while preset & springs animate");
    require(anim_mid.leds[0].intensity > 0.9f && !anim_mid.leds[0].unknown_x && anim_mid.leds[0].fault, "LD0 state mismatch");
    require(anim_mid.leds[2].unknown_x, "LD2 should flag X state");
    require(anim_mid.leds[3].high_z, "LD3 should flag Z state");
    require(anim_mid.leds[kEmissiveEthLink].intensity > 0.9f && anim_mid.leds[kEmissiveEthAct].intensity > 0.9f,
            "Ethernet LEDs should be lit");

    // Advance enough steps for preset & springs to settle completely
    SceneFrame settled{};
    for (int i = 0; i < 40; ++i) {
        settled = scene.step(in, vp, 0.016f, false);
    }
    require(!settled.needs_redraw, "scene should stop requesting redraw once settled");
    require(approx(scene.camera().target.z, 4.0f, 0.2f), "camera did not settle at IsometricDesk target.z=4");
    require(approx(scene.camera().distance_mm, 474.0f, 0.5f), "camera did not settle at IsometricDesk dist=474");
    require(approx(scene.camera().pitch_deg, 35.0f, 0.2f), "camera did not settle at IsometricDesk pitch");
    require(approx(scene.camera().fov_deg, 27.0f, 0.2f), "camera did not settle at IsometricDesk fov");

    // Verify IPC v12 continuous 12-channel PWM LED intensities + X/Z/fault masks in BenchScene::step()
    {
        SceneInput vis_in = in;
        vis_in.has_visual_state = true;
        vis_in.leds_x = 0u;
        vis_in.leds_z = 0u;
        vis_in.fault_mask_64 = 0u;
        vis_in.led_duty = {
            0.0f, 0.25f, 0.50f, 0.75f, 1.0f, 0.0f, 0.0f, 0.80f,
            1.0f, 0.60f, 0.90f, 0.35f,
        };
        vis_in.led_x_mask = static_cast<uint16_t>(1u << 5u);
        vis_in.led_z_mask = static_cast<uint16_t>(1u << 6u);
        vis_in.led_fault_mask = static_cast<uint16_t>(1u << 1u);
        SceneFrame vis_f = scene.step(vis_in, vp, 0.016f, false);
        require(vis_f.needs_redraw, "switching to visual state must request redraw");
        require(approx(vis_f.leds[0].intensity, 0.0f, 1e-4f), "visual LD0 0% mismatch");
        require(approx(vis_f.leds[1].intensity, 0.25f, 1e-4f) && vis_f.leds[1].fault, "visual LD1 25%+fault mismatch");
        require(approx(vis_f.leds[2].intensity, 0.50f, 1e-4f), "visual LD2 50% mismatch");
        require(approx(vis_f.leds[3].intensity, 0.75f, 1e-4f), "visual LD3 75% mismatch");
        require(approx(vis_f.leds[4].intensity, 1.0f, 1e-4f), "visual LD4 100% mismatch");
        require(vis_f.leds[5].unknown_x && !vis_f.leds[5].high_z, "visual LD5 X mask mismatch");
        require(vis_f.leds[6].high_z && !vis_f.leds[6].unknown_x, "visual LD6 Z mask mismatch");
        require(approx(vis_f.leds[7].intensity, 0.80f, 1e-4f), "visual LD7 80% mismatch");
        require(approx(vis_f.leds[kEmissivePower].intensity, 1.0f, 1e-4f), "visual POWER duty mismatch");
        require(approx(vis_f.leds[kEmissiveDone].intensity, 0.60f, 1e-4f), "visual DONE duty mismatch");
        require(approx(vis_f.leds[kEmissiveEthLink].intensity, 0.90f, 1e-4f), "visual ETH_LINK duty mismatch");
        require(approx(vis_f.leds[kEmissiveEthAct].intensity, 0.35f, 1e-4f), "visual ETH_ACT duty mismatch");
        // Restore settled input so subsequent pan/settle check starts from a settled state
        (void)scene.step(in, vp, 0.016f, false);
        (void)scene.step(in, vp, 0.016f, false);
    }

    // Verify Wave M3B: 32-pin Pmod visual propagation, probed mask, and cross-highlight net mapping
    {
        SceneInput m3_in = in;
        m3_in.has_pmod_visual = true;
        m3_in.show_pin_overlays = true;
        m3_in.probed_pmod_mask = (1u << 0u) | (1u << 8u) | (1u << 24u);
        for (std::size_t i = 0u; i < 32u; ++i) {
            m3_in.pmod_pins[i].direction = (i < 16u) ? vzlab::ipc::PmodPinDir::kOutput : vzlab::ipc::PmodPinDir::kHiZ;
            m3_in.pmod_pins[i].level = (i < 8u) ? ((i & 1u) ? vzlab::ipc::PmodPinLevel::kHigh : vzlab::ipc::PmodPinLevel::kLow) : vzlab::ipc::PmodPinLevel::kZ;
            m3_in.pmod_pins[i].fault = (i == 24u) ? vzlab::ipc::PmodPinFault::kStuck1 : vzlab::ipc::PmodPinFault::kNone;
            m3_in.pmod_pins[i].activity_q8 = static_cast<uint8_t>(i * 4u);
        }

        // Pmod net 27..58 -> cross_highlight_pmod_index 0..31
        m3_in.cross_highlight_net = 27u;
        SceneFrame f_ja1 = scene.step(m3_in, vp, 0.016f, false);
        require(f_ja1.needs_redraw, "M3B pmod input change must request redraw");
        require(f_ja1.has_pmod_visual && f_ja1.show_pin_overlays, "M3B pmod overlay flags mismatch");
        require(f_ja1.probed_pmod_mask == m3_in.probed_pmod_mask, "M3B probed_pmod_mask mismatch");
        require(f_ja1.pmod_pins == m3_in.pmod_pins, "M3B pmod_pins propagation mismatch");
        require(f_ja1.cross_highlight_pmod_index.has_value() && *f_ja1.cross_highlight_pmod_index == 0u,
                "Net 27 must cross-highlight Pmod pin index 0");
        require(f_ja1.cross_highlight_part_min > f_ja1.cross_highlight_part_max,
                "Pmod pin cross-highlight must not set board part range");

        m3_in.cross_highlight_net = 58u;
        SceneFrame f_jd10 = scene.step(m3_in, vp, 0.016f, false);
        require(f_jd10.cross_highlight_pmod_index.has_value() && *f_jd10.cross_highlight_pmod_index == 31u,
                "Net 58 must cross-highlight Pmod pin index 31");

        // Board component nets -> exact kBoardParts ID ranges
        m3_in.cross_highlight_net = 16u;
        SceneFrame f_sw = scene.step(m3_in, vp, 0.016f, false);
        require(!f_sw.cross_highlight_pmod_index.has_value() &&
                f_sw.cross_highlight_part_min == 1u && f_sw.cross_highlight_part_max == 8u,
                "Net 16 must cross-highlight SW7..SW0 (1..8)");

        m3_in.cross_highlight_net = 18u;
        SceneFrame f_ld = scene.step(m3_in, vp, 0.016f, false);
        require(!f_ld.cross_highlight_pmod_index.has_value() &&
                f_ld.cross_highlight_part_min == 9u && f_ld.cross_highlight_part_max == 16u,
                "Net 18 must cross-highlight LD7..LD0 (9..16)");

        m3_in.cross_highlight_net = 17u;
        SceneFrame f_btn = scene.step(m3_in, vp, 0.016f, false);
        require(!f_btn.cross_highlight_pmod_index.has_value() &&
                f_btn.cross_highlight_part_min == 18u && f_btn.cross_highlight_part_max == 22u,
                "Net 17 must cross-highlight BTNC..BTNU (18..22)");

        m3_in.cross_highlight_net = 0u;
        SceneFrame f_clk = scene.step(m3_in, vp, 0.016f, false);
        require(!f_clk.cross_highlight_pmod_index.has_value() &&
                f_clk.cross_highlight_part_min == 50u && f_clk.cross_highlight_part_max == 50u,
                "Net 0 must cross-highlight ZYNQ heatsink (50)");

        m3_in.cross_highlight_net = 21u;
        SceneFrame f_spi = scene.step(m3_in, vp, 0.016f, false);
        require(f_spi.cross_highlight_part_min == 29u && f_spi.cross_highlight_part_max == 29u,
                "SPI net 21 must cross-highlight JB header (29)");

        m3_in.cross_highlight_net = 10u;
        SceneFrame f_i2c = scene.step(m3_in, vp, 0.016f, false);
        require(f_i2c.cross_highlight_part_min == 30u && f_i2c.cross_highlight_part_max == 30u,
                "I2C net 10 must cross-highlight JC header (30)");

        // Restore settled input
        (void)scene.step(in, vp, 0.016f, false);
        (void)scene.step(in, vp, 0.016f, false);
    }

    // Verify panning a settled camera invalidates the frame and then re-settles cleanly
    scene.camera().pan(12.0f, -8.0f);
    SceneFrame pan_f = scene.step(in, vp, 0.016f, false);
    require(pan_f.needs_redraw, "panning a settled camera must request redraw");
    SceneFrame post_pan_f = scene.step(in, vp, 0.016f, false);
    require(!post_pan_f.needs_redraw, "scene should settle immediately on the frame after pan");

    // Verify orthographic mode projection still allows picking
    scene.camera().ortho_mode = true;
    SceneFrame ortho_f = scene.step(in, vp, 0.016f, true);
    require(ortho_f.ortho_mode, "ortho_mode flag mismatch");
    const PartSpec* sw3 = find_part_by_name("SW3");
    const Vec2 sw3_sp = project_to_screen(sw3->center_mm, ortho_f.view_proj, vp);
    const auto ortho_hit = scene.pick(sw3_sp.x, sw3_sp.y, vp);
    require(ortho_hit.has_value() && ortho_hit->kind == PickHit::Kind::Part && ortho_hit->id == sw3->id,
            "picking failed in ortho mode");

    // Verify BenchScene::pick() hits attached 3D Pmod OLED (100) and tilted ACL (101) cards, and misses when detached
    {
        scene.camera().ortho_mode = false;
        scene.camera().apply_preset(CameraPreset::TopDown, true);

        SceneInput card_in = in;
        card_in.pmod_cards.oled_port = 1; // JB
        card_in.pmod_cards.acl_port = 3;  // JD
        card_in.pmod_cards.acl_pitch_deg = 28.0f;
        card_in.pmod_cards.acl_roll_deg = -22.0f;
        card_in.pmod_cards.oled_valid = true;
        card_in.pmod_cards.oled_display_on = true;

        // The 14 deg plan-view preset is authored for the framing solver (the app always fits it);
        // fit the board + both cards so every card is inside the viewport.
        require(scene.frame_board_to_viewport(vp, vp, card_in.pmod_cards, true), "plan view framing");
        SceneFrame card_f = scene.step(card_in, vp, 0.016f, true);
        require(card_f.pmod_cards.oled_port == 1 && card_f.pmod_cards.acl_port == 3,
                "SceneFrame must carry attached PmodCardsRenderState");

        const auto oled_tf = pmod_oled_card_transform(1);
        const auto acl_tf = pmod_acl_card_transform(3, 28.0f, -22.0f);
        require(oled_tf.has_value() && acl_tf.has_value(), "expected valid OLED & ACL card transforms");

        const Vec2 oled_sp = project_to_screen(oled_tf->obb.center, card_f.view_proj, vp);
        const auto oled_hit = scene.pick(oled_sp.x, oled_sp.y, vp);
        require(oled_hit.has_value() &&
                oled_hit->kind == PickHit::Kind::PmodCard &&
                oled_hit->id == kPmodCardPartIdOled &&
                oled_hit->card_part_id == kPmodCardPartIdOled &&
                oled_hit->card_port == 1,
                "BenchScene::pick() must return PmodCard hit (100) on attached OLED card");

        const Vec2 acl_sp = project_to_screen(acl_tf->obb.center, card_f.view_proj, vp);
        const auto acl_hit = scene.pick(acl_sp.x, acl_sp.y, vp);
        require(acl_hit.has_value() &&
                acl_hit->kind == PickHit::Kind::PmodCard &&
                acl_hit->id == kPmodCardPartIdAcl &&
                acl_hit->card_part_id == kPmodCardPartIdAcl &&
                acl_hit->card_port == 3,
                "BenchScene::pick() must return PmodCard hit (101) on attached tilted ACL card");

        // Detach both cards: picking those exact screen points must no longer return PmodCard
        SceneInput det_in = in;
        det_in.pmod_cards = PmodCardsRenderState{};
        (void)scene.step(det_in, vp, 0.016f, true);
        const auto oled_miss = scene.pick(oled_sp.x, oled_sp.y, vp);
        const auto acl_miss = scene.pick(acl_sp.x, acl_sp.y, vp);
        require(!oled_miss.has_value() || oled_miss->kind != PickHit::Kind::PmodCard,
                "detached OLED card point must not pick as PmodCard");
        require(!acl_miss.has_value() || acl_miss->kind != PickHit::Kind::PmodCard,
                "detached ACL card point must not pick as PmodCard");
    }

    std::cout << "PASS bench3d.scene-picking\n";
}

float safe_area_frac(const WorkbenchRects& r, float w, float h) noexcept {
    return (r.safe_viewport.w * r.safe_viewport.h) / (w * h);
}

void test_workbench_layout() {
    require(select_tier("llvmpipe (LLVM 19.1.0, 256 bits)", false) == QualityTier::Software, "llvmpipe must select Software");
    require(select_tier("Gallium 0.4 on softpipe", false) == QualityTier::Software, "softpipe must select Software");
    require(select_tier("Mesa SWRast", false) == QualityTier::Software, "swrast must select Software");
    require(select_tier("Google SwiftShader", false) == QualityTier::Software, "swiftshader must select Software");
    require(select_tier("Mesa Intel(R) Iris(R) Xe Graphics", false) == QualityTier::Gpu, "Iris Xe must select Gpu");
    require(select_tier("NVIDIA GeForce RTX 4080", true) == QualityTier::Software, "force_software must override to Software");

    // Workspace modes: names, case-insensitive parsing, int round-trip.
    require(workspace_mode_name(WorkspaceMode::Bench) == "bench" &&
            workspace_mode_name(WorkspaceMode::Scope) == "scope" &&
            workspace_mode_name(WorkspaceMode::Video) == "video", "workspace_mode_name mismatch");
    require(parse_workspace_mode("video") == WorkspaceMode::Video, "parse video");
    require(parse_workspace_mode("SCOPE") == WorkspaceMode::Scope, "parse SCOPE (case-insensitive)");
    require(parse_workspace_mode("Bench") == WorkspaceMode::Bench, "parse Bench");
    require(!parse_workspace_mode("foo").has_value() && !parse_workspace_mode("").has_value(), "invalid mode must not parse");
    require(workspace_mode_from_int(2) == WorkspaceMode::Video && workspace_mode_from_int(9) == WorkspaceMode::Bench,
            "workspace_mode_from_int must clamp unknown values to Bench");

    // Board-first defaults: Bench + Hardware Deck, every drawer closed, 48 pt top bar, docked VGA.
    {
        const WorkbenchLayoutState st{};
        require(st.mode == WorkspaceMode::Bench && !st.bottom_open && !st.right_open && st.deck_open &&
                !st.vga_popped_out, "board-first defaults: Bench + Hardware Deck with all drawers closed");
        require(approx(st.top_bar_px, 48.0f) && approx(st.deck_px, 144.0f) && approx(st.side_stage_px, 560.0f),
                "default top_bar/deck/side_stage preferences");
    }

    // Desktop 1920x1080 Bench: full-bleed board under a 48 pt bar, 144 pt Hardware Deck beneath it
    {
        WorkbenchLayoutState st{};
        const WorkbenchRects r = compute_workbench_rects(st, 1920.0f, 1080.0f, 1.0f);
        require(approx(r.top_bar.h, 48.0f), "default top_bar height should be 48px at 1.0x");
        require(approx(r.viewport.x, 0.0f) && approx(r.viewport.y, 0.0f) &&
                approx(r.viewport.w, 1920.0f) && approx(r.viewport.h, 1080.0f),
                "full_bleed viewport must span entire window");
        require(approx(r.deck.h, 144.0f, 0.5f) && approx(r.deck.w, 1920.0f, 0.5f) &&
                approx(r.deck.y + r.deck.h, 1080.0f, 0.5f),
                "Bench deck must be a 144 pt strip along the bottom edge");
        require(approx(r.safe_viewport.w, 1920.0f) && approx(r.safe_viewport.h, 1032.0f - 144.0f, 0.5f) &&
                approx(r.safe_viewport.y + r.safe_viewport.h, r.deck.y, 0.5f),
                "Bench safe_viewport must end directly above the deck");
        require(r.top_bar.contains(100.0f, 10.0f) && !r.safe_viewport.contains(100.0f, 10.0f),
                "top_bar/safe_viewport overlap");
        require(r.bottom_drawer.h == 0.0f && r.right_drawer.w == 0.0f && r.side_stage.w == 0.0f,
                "Bench must not reserve drawers or side stage");
        st.deck_open = false;
        const WorkbenchRects bare = compute_workbench_rects(st, 1920.0f, 1080.0f, 1.0f);
        require(bare.deck.h == 0.0f && approx(bare.safe_viewport.h, 1032.0f),
                "closing the deck must give the board everything below the top bar");
    }

    // Explicitly opened drawers on a wide window keep their preferred sizes
    {
        WorkbenchLayoutState st{};
        st.bottom_open = true;
        st.right_open = true;
        const WorkbenchRects r = compute_workbench_rects(st, 1920.0f, 1080.0f, 1.0f);
        require(approx(r.right_drawer.w, 360.0f, 0.5f), "right_drawer width should be 360px on wide windows");
        require(approx(r.bottom_drawer.h, 470.0f, 0.5f), "bottom_drawer height should be 470px");
        require(approx(r.bottom_drawer.x + r.bottom_drawer.w, r.right_drawer.x, 0.5f),
                "bottom_drawer must sit flush against right_drawer edge");
        require(approx(r.bottom_drawer.y + r.bottom_drawer.h, 1080.0f, 0.5f),
                "bottom_drawer must sit flush against bottom window edge");
    }

    // Drawer floors: 300 pt on wide windows, 260 pt below the 1440 pt breakpoint
    {
        WorkbenchLayoutState st{};
        st.right_open = true;
        st.right_px = 180.0f;
        const WorkbenchRects wide = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        require(wide.right_drawer.w >= 300.0f - 0.5f, "right_drawer violated 300px minimum width floor");
        const WorkbenchRects narrow = compute_workbench_rects(st, 1280.0f, 720.0f, 1.0f);
        require(approx(narrow.right_drawer.w, 260.0f, 0.5f), "proportional right_drawer floor should be 260px");
    }

    // Proportional drawers below 1440 pt: right <= 30 % width, bottom <= 60 % of the area below the bar
    for (const auto& [w, h] : {std::pair{1366.0f, 768.0f}, std::pair{1280.0f, 720.0f}, std::pair{1100.0f, 700.0f}}) {
        WorkbenchLayoutState st{};
        st.right_open = true;
        st.bottom_open = true;
        st.bottom_px = 600.0f;
        const WorkbenchRects r = compute_workbench_rects(st, w, h, 1.0f);
        require(r.right_drawer.w > 0.0f && r.right_drawer.w <= 0.30f * w + 0.5f,
                "proportional right_drawer must stay <= 30% of the window width");
        require(r.bottom_drawer.h > 0.0f && r.bottom_drawer.h <= 0.60f * (h - r.top_bar.h) + 0.5f,
                "proportional bottom_drawer must stay <= 60% of the height below the top bar");
    }

    // Viewport-area budget: bare Bench ~95 %; >= 78 % @1440x900 and >= 72 % @1280x720 with the deck
    {
        WorkbenchLayoutState st{};
        st.deck_open = false;
        require(safe_area_frac(compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f), 1440.0f, 900.0f) >= 0.94f,
                "Bench safe viewport should be ~95% at 1440x900");
        require(safe_area_frac(compute_workbench_rects(st, 1280.0f, 720.0f, 1.0f), 1280.0f, 720.0f) >= 0.93f,
                "Bench safe viewport should be ~94% at 1280x720");
        st.deck_open = true;
        st.deck_px = 144.0f;
        const WorkbenchRects r1440 = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        const WorkbenchRects r1280 = compute_workbench_rects(st, 1280.0f, 720.0f, 1.0f);
        require(approx(r1440.deck.h, 144.0f, 0.5f) && approx(r1440.deck.y + r1440.deck.h, 900.0f, 0.5f),
                "deck must sit at the bottom edge with its preferred height");
        require(!rects_overlap(r1440.deck, r1440.safe_viewport), "deck must not overlap the safe viewport");
        require(safe_area_frac(r1440, 1440.0f, 900.0f) >= 0.78f, "Bench+deck must keep >= 78% at 1440x900");
        require(safe_area_frac(r1280, 1280.0f, 720.0f) >= 0.72f, "Bench+deck must keep >= 72% at 1280x720");
        const WorkbenchRects r1024 = compute_workbench_rects(st, 1024.0f, 720.0f, 1.0f);
        require(approx(r1024.deck.h, 128.0f, 0.5f), "below 1100 pt the deck must use its 128 pt compact height");
        require(approx(compute_workbench_rects(st, 1100.0f, 900.0f, 1.0f).deck.h, 144.0f, 0.5f),
                "at 1100 pt the deck must keep its full 144 pt height");
        require(approx(compute_workbench_rects(st, 2048.0f, 1600.0f, 2.0f).deck.h, 128.0f * 2.0f, 1.0f),
                "the compact breakpoint is in logical points (1024 pt @2x stays compact)");
        const WorkbenchRects def1440 = compute_workbench_rects(WorkbenchLayoutState{}, 1440.0f, 900.0f, 1.0f);
        require(def1440.deck.h > 0.0f && safe_area_frac(def1440, 1440.0f, 900.0f) >= 0.78f,
                "default Bench (deck open) must keep >= 78% at 1440x900");
    }

    // Scope: analyzer drawer opens below the board and the deck collapses (as set_workspace_mode does)
    {
        WorkbenchLayoutState st{};
        st.mode = WorkspaceMode::Scope;
        st.bottom_open = true;
        st.deck_open = false;
        const WorkbenchRects r = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        require(r.deck.h == 0.0f, "Scope must collapse the Hardware Deck");
        require(approx(r.bottom_drawer.h, 470.0f, 0.5f), "Scope analyzer should keep 470px at 1440x900");
        require(safe_area_frac(r, 1440.0f, 900.0f) >= 0.40f, "Scope must leave the board >= 40% at 1440x900");
        require(!rects_overlap(r.bottom_drawer, r.safe_viewport), "analyzer must not overlap the safe viewport");

        // Deck re-enabled in Scope: board -> deck -> splitter -> analyzer, no overlaps.
        st.deck_open = true;
        const WorkbenchRects both = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        require(both.deck.h > 0.0f && both.bottom_drawer.h > 0.0f, "deck + analyzer must both fit at 1440x900");
        require(approx(both.deck.y, both.safe_viewport.y + both.safe_viewport.h, 0.5f) &&
                approx(both.bottom_splitter.y, both.deck.y + both.deck.h, 0.5f) &&
                approx(both.bottom_drawer.y + both.bottom_drawer.h, 900.0f, 0.5f),
                "the deck must sit directly beneath the board with the analyzer below it");
        require(!rects_overlap(both.deck, both.safe_viewport) && !rects_overlap(both.deck, both.bottom_drawer),
                "deck must not overlap the board or the analyzer");
    }

    // Video split: 560 pt side stage at 1440, scaled down on narrower windows, safe >= 40 % width, no overlap
    {
        WorkbenchLayoutState st{};
        st.mode = WorkspaceMode::Video;
        const WorkbenchRects r1440 = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        require(approx(r1440.side_stage.w, 560.0f, 0.5f), "Video side stage should be 560px at 1440");
        require(approx(r1440.side_stage.x, r1440.safe_viewport.x + r1440.safe_viewport.w, 0.5f) &&
                approx(r1440.side_stage.x + r1440.side_stage.w, 1440.0f, 0.5f),
                "side stage must sit flush right of the safe viewport");
        require(approx(r1440.side_stage.y, r1440.top_bar.h) && approx(r1440.side_stage.h, 900.0f - r1440.top_bar.h),
                "side stage must span the full height below the top bar");
        const WorkbenchRects r1280 = compute_workbench_rects(st, 1280.0f, 720.0f, 1.0f);
        require(r1280.side_stage.w < 560.0f - 1.0f && r1280.side_stage.w >= 240.0f,
                "side stage must scale down below 1440");
        for (const auto& [w, h] : {std::pair{1920.0f, 1080.0f}, std::pair{1440.0f, 900.0f},
                                   std::pair{1280.0f, 720.0f}, std::pair{1024.0f, 700.0f}, std::pair{960.0f, 620.0f}}) {
            for (const bool right : {false, true}) {
                WorkbenchLayoutState vs{};
                vs.mode = WorkspaceMode::Video;
                vs.right_open = right;
                const WorkbenchRects r = compute_workbench_rects(vs, w, h, 1.0f);
                require(r.side_stage.w > 0.0f, "Video must dock the side stage");
                require(r.safe_viewport.w >= 0.40f * w - 0.5f, "Video safe viewport must keep >= 40% of the width");
                require(!rects_overlap(r.side_stage, r.safe_viewport), "side stage must never overlap the safe viewport");
                require(!rects_overlap(r.side_stage, r.right_drawer), "side stage must not overlap the Inspector");
                require(approx(r.side_stage.h, h - r.top_bar.h, 0.5f), "Video side stage must stay full height");
                require(r.deck.h > 0.0f && !rects_overlap(r.deck, r.side_stage) &&
                        !rects_overlap(r.deck, r.safe_viewport) && !rects_overlap(r.deck, r.right_drawer),
                        "Video deck must sit under the board, left of the side stage");
                require(r.safe_viewport.x + r.safe_viewport.w + r.side_stage.w + r.right_splitter.w + r.right_drawer.w <= w + 0.5f,
                        "Video split exceeds the window width");
            }
        }
        st.vga_popped_out = true;
        const WorkbenchRects popped = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        require(popped.side_stage.w == 0.0f && approx(popped.safe_viewport.w, 1440.0f),
                "a popped-out monitor must give the side stage back to the board");
    }

    // Classic split mode (full_bleed = false)
    {
        WorkbenchLayoutState st{};
        st.full_bleed = false;
        const WorkbenchRects r = compute_workbench_rects(st, 1920.0f, 1080.0f, 1.0f);
        require(approx(r.viewport.x, r.safe_viewport.x) && approx(r.viewport.y, r.safe_viewport.y) &&
                approx(r.viewport.w, r.safe_viewport.w) && approx(r.viewport.h, r.safe_viewport.h),
                "split mode viewport must equal safe_viewport");
        require(r.top_bar.contains(100.0f, 10.0f) && !r.viewport.contains(100.0f, 10.0f),
                "top_bar/viewport overlap in split mode");
    }

    // DPI scaling verification at 1.0x, 1.5x, 2.0x
    for (float scale : {1.0f, 1.5f, 2.0f}) {
        WorkbenchLayoutState st{};
        st.bottom_open = true;
        st.right_open = true;
        const float w = 1920.0f * scale;
        const float h = 1080.0f * scale;
        const WorkbenchRects r = compute_workbench_rects(st, w, h, scale);
        require(approx(r.top_bar.h, 48.0f * scale, 0.5f), "top_bar did not scale with dpi_scale");
        require(approx(r.right_splitter.w, 5.0f * scale, 0.5f), "right_splitter did not scale with dpi_scale");
        require(approx(r.bottom_splitter.h, 5.0f * scale, 0.5f), "bottom_splitter did not scale with dpi_scale");
        require(approx(r.right_drawer.w, 360.0f * scale, 1.0f), "right_drawer did not scale with dpi_scale");
        require(approx(r.bottom_drawer.h, 470.0f * scale, 1.0f), "bottom_drawer did not scale with dpi_scale");
        require(r.safe_viewport.w >= 320.0f * scale && r.safe_viewport.h >= 220.0f * scale,
                "safe_viewport violated scaled minimum floor");
        WorkbenchLayoutState vs{};
        vs.mode = WorkspaceMode::Video;
        const WorkbenchRects v = compute_workbench_rects(vs, w, h, scale);
        require(approx(v.side_stage.w, 560.0f * scale, 1.0f), "side stage did not scale with dpi_scale");
    }

    // Temporary clamping under high DPI / small window must not clobber requested drawer preferences
    {
        WorkbenchLayoutState st{};
        st.bottom_open = true;
        st.right_open = true;
        const WorkbenchRects clamped = compute_workbench_rects(st, 1440.0f, 900.0f, 2.0f);
        require(clamped.bottom_drawer.h < 470.0f * 2.0f, "expected bottom drawer to clamp at 1440x900 @ 2x");
        require(approx(st.bottom_px, 470.0f, 1e-3f), "clamping must not overwrite requested bottom_px");
        require(approx(st.right_px, 360.0f, 1e-3f), "clamping must not overwrite requested right_px");
        const WorkbenchRects restored = compute_workbench_rects(st, 1440.0f, 900.0f, 1.0f);
        require(approx(restored.bottom_drawer.h, 470.0f, 0.5f), "restored 1x bottom_drawer height should recover 470px");
        require(approx(restored.right_drawer.w, 360.0f, 0.5f), "restored 1x right_drawer width should recover 360px");
    }

    // Small windows keep the >= 320x220 safe viewport (drawers shrink or collapse first)
    for (const auto& [w, h] : {std::pair{640.0f, 480.0f}, std::pair{400.0f, 300.0f}}) {
        for (const WorkspaceMode mode : {WorkspaceMode::Bench, WorkspaceMode::Scope, WorkspaceMode::Video}) {
            WorkbenchLayoutState st{};
            st.mode = mode;
            st.bottom_open = (mode == WorkspaceMode::Scope);
            st.right_open = true;
            const WorkbenchRects r = compute_workbench_rects(st, w, h, 1.0f);
            require(r.safe_viewport.w >= 320.0f && r.safe_viewport.h >= 220.0f, "small window violated 320x220 safe floor");
        }
    }

    // 960x620 @ 2.0x DPI: max_right (310px) < proportional floor (520px), so the right drawer collapses
    {
        WorkbenchLayoutState st{};
        st.right_open = true;
        const WorkbenchRects r = compute_workbench_rects(st, 960.0f, 620.0f, 2.0f);
        require(r.right_drawer.w == 0.0f && r.right_splitter.w == 0.0f,
                "960x620 @ 2.0x DPI must collapse right_drawer when max_right < floor");
        require(approx(r.safe_viewport.w, 960.0f, 0.5f),
                "collapsed right_drawer must give full width back to safe_viewport");
        require(approx(st.right_px, 360.0f, 1e-3f),
                "collapsing right_drawer must not overwrite requested right_px");
    }

    // Scale-aware minimum window height (enforced by the app on resizable windows): Scope always
    // shows the analyzer at its 100 pt minimum there, while 620 units at 2x would collapse it.
    {
        WorkbenchLayoutState st{};
        st.mode = WorkspaceMode::Scope;
        st.bottom_open = true;
        st.deck_open = false;
        for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f, 2.5f, 3.0f}) {
            const float min_h = std::max(620.0f, std::ceil(workbench_min_scope_height_pt() * scale));
            const float min_w = std::max(960.0f, std::ceil(top_bar_min_width() * scale));
            const WorkbenchRects r = compute_workbench_rects(st, min_w, min_h, scale);
            require(r.bottom_drawer.h >= 100.0f * scale - 0.5f && r.safe_viewport.h >= 220.0f * scale - 0.5f,
                    "Scope analyzer must stay visible at the scale-aware minimum window height");
        }
        const WorkbenchRects cramped = compute_workbench_rects(st, 960.0f, 620.0f, 2.0f);
        require(cramped.bottom_drawer.h == 0.0f, "960x620 @ 2x is below the Scope minimum (window must grow)");
    }

    // Closed drawers (and deck) give full safe area below top_bar
    {
        WorkbenchLayoutState st{};
        st.deck_open = false;
        const WorkbenchRects r = compute_workbench_rects(st, 1280.0f, 720.0f, 1.0f);
        require(approx(r.safe_viewport.w, 1280.0f) && approx(r.safe_viewport.h, 720.0f - r.top_bar.h),
                "closed drawers did not expand safe_viewport");
        require(approx(r.viewport.w, 1280.0f) && approx(r.viewport.h, 720.0f),
                "full_bleed viewport should remain full window when drawers closed");
    }

    std::cout << "PASS bench3d.workbench-layout\n";
}

bool rect_inside(const Rect& in, const Rect& outer) noexcept {
    constexpr float kEps = 0.01f;
    return in.w > 0.0f && in.h > 0.0f && in.x >= outer.x - kEps && in.y >= outer.y - kEps &&
           in.x + in.w <= outer.x + outer.w + kEps && in.y + in.h <= outer.y + outer.h + kEps;
}

void check_deck_zones(const DeckZoneRects& z, float w, float h, float scale, const std::string& tag) {
    constexpr float kEps = 0.01f;
    require(z.valid, tag + ": deck must be valid");
    const Rect deck{0.0f, 0.0f, w, h};
    std::vector<Rect> zones{z.bits, z.dpad, z.pmod_rack};
    for (std::size_t i = 0; i < zones.size(); ++i) {
        require(rect_inside(zones[i], deck), tag + ": zone overflows the deck (no scrolling allowed)");
        for (std::size_t j = i + 1u; j < zones.size(); ++j) {
            require(!rects_overlap(zones[i], zones[j]), tag + ": deck zones overlap");
        }
    }
    // Left-to-right order: bank (with its row headers) | D-pad | Pmod rack.
    require(z.bits.x + z.bits.w <= z.dpad.x + kEps && z.dpad.x + z.dpad.w <= z.pmod_rack.x + kEps,
            tag + ": deck zones out of order");

    // Four faceplate rows (lamps / bit numbers / switches / pins), stacked top-down inside the bank
    // with 2..6 pt gaps: large rows whenever the deck is tall enough, a compact set otherwise.
    const std::array<Rect, 4> rows{z.row_ld, z.row_ruler, z.row_sw, z.row_pin};
    const bool tall = h / scale >= detail_deck::kTallRowsMinH;
    const std::array<float, 4> row_h = tall ? std::array<float, 4>{22.0f, 16.0f, 40.0f, 16.0f}
                                            : std::array<float, 4>{16.0f, 14.0f, 28.0f, 14.0f};
    require(z.row_gap >= 2.0f * scale - kEps && z.row_gap <= 6.0f * scale + kEps, tag + ": row gap outside 2..6 pt");
    for (std::size_t i = 0; i < rows.size(); ++i) {
        require(rect_inside(rows[i], z.bits), tag + ": faceplate row outside the bank");
        require(std::abs(rows[i].h - row_h[i] * scale) < kEps, tag + ": faceplate row height");
        require(std::abs(rows[i].x - z.bits.x) < kEps && std::abs(rows[i].w - z.bits.w) < kEps,
                tag + ": faceplate rows span the full bank");
        if (i > 0u) {
            const float gap = rows[i].y - (rows[i - 1u].y + rows[i - 1u].h);
            require(std::abs(gap - z.row_gap) < kEps, tag + ": faceplate rows must keep one row rhythm");
        }
    }
    require(z.pad_y >= 4.0f * scale - kEps, tag + ": faceplate rows need >= 4 pt vertical padding");

    // Eight bit columns (7 6 5 4 . 3 2 1 0) with a real nibble gap; each holds its slide switch
    // and lamp with room to spare, right of the row headers.
    require(z.bit_col_w >= 20.0f * scale - kEps && z.nibble_gap >= 6.0f * scale - kEps,
            tag + ": bit columns / nibble gap below their minimums");
    require(z.switch_w >= 14.0f * scale - kEps && z.switch_w <= z.bit_col_w + kEps, tag + ": switch wider than its column");
    require(z.lamp_r >= 5.0f * scale - kEps && z.lamp_r * 2.0f <= z.bit_col_w + kEps && z.lamp_r * 2.0f <= z.row_ld.h + kEps,
            tag + ": lamp larger than its cell");
    // Row headers: bus values need the wide column, the short names 40 pt.
    const float header_min = z.readout_decimal() ? 104.0f : (z.readout_visible() ? 72.0f : 40.0f);
    require(!z.legend_visible() || z.bit_legend_w >= header_min * scale - kEps, tag + ": row header column too narrow");
    require(z.legend_visible() || !z.readout_visible(), tag + ": readouts live in the row headers");
    if (z.bit_col_w < 28.0f * scale - kEps) {
        require(z.rack == DeckRack::Overflow, tag + ": compact columns only in the narrowest tiers");
    }
    for (int i = 0; i < 8; ++i) {
        const Rect c = z.bit_column(i);
        require(rect_inside(c, z.bits), tag + ": bit column outside the bank");
        require(c.x >= z.bits.x + z.bit_legend_w - kEps, tag + ": bit column overlaps the row legend");
        if (i > 0) {
            const Rect p = z.bit_column(i - 1);
            require(c.x >= p.x + p.w - kEps, tag + ": bit columns overlap");
        }
    }
    const Rect c3 = z.bit_column(3);
    require(z.bit_column(4).x - (c3.x + c3.w) >= z.nibble_gap - kEps, tag + ": missing nibble gap between bit 4 and 3");

    // D-pad: one plus-shaped plate (3 x 3 lobes, 28..36 pt each) with a round BTNC.
    require(z.dpad_lobe >= 28.0f * scale - kEps && z.dpad_lobe <= 36.0f * scale + kEps, tag + ": D-pad lobe outside 28..36 pt");
    require(std::abs(z.dpad.w - z.dpad_lobe * 3.0f) < kEps && std::abs(z.dpad.h - z.dpad_lobe * 3.0f) < kEps,
            tag + ": D-pad plate must be three lobes square");
    require(z.dpad_center_d >= 22.0f * scale - kEps && z.dpad_center_d < z.dpad_lobe, tag + ": BTNC must fit its cell");
    // Overlap with a float tolerance (shared seams may differ by one ulp after x + w).
    const auto shrink = [](Rect r) { return Rect{r.x + kEps, r.y + kEps, r.w - 2.0f * kEps, r.h - 2.0f * kEps}; };
    const Rect centre_lobe{z.dpad.x + z.dpad_lobe, z.dpad.y + z.dpad_lobe, z.dpad_lobe, z.dpad_lobe};
    require(rect_inside(z.dpad_key(0), centre_lobe), tag + ": BTNC disc must sit inside the plate's centre square");
    for (int dir = 1; dir <= 4; ++dir) {
        const Rect k = z.dpad_key(dir);
        require(rect_inside(k, z.dpad), tag + ": D-pad lobe outside the plate");
        require(!rects_overlap(shrink(k), centre_lobe), tag + ": D-pad lobe overlaps the centre");
        for (int o = 1; o < dir; ++o) {
            require(!rects_overlap(shrink(k), z.dpad_key(o)), tag + ": D-pad lobes overlap");
        }
    }
    require(std::abs(z.dpad_key(4).x - z.dpad_key(1).x) < kEps && std::abs(z.dpad_key(2).y - z.dpad_key(3).y) < kEps &&
                z.dpad_key(4).y < z.dpad_key(1).y && z.dpad_key(2).x < z.dpad_key(3).x,
            tag + ": D-pad lobes must form a plus");
    // Hit cells: BTNC owns its whole centre cell and every seam is shared bit-exactly
    // (zero dead pixels between the centre and the four lobes at any DPI).
    {
        const Rect c = z.dpad_hit(0);
        const Rect u = z.dpad_hit(4);
        const Rect d = z.dpad_hit(1);
        const Rect l = z.dpad_hit(2);
        const Rect r = z.dpad_hit(3);
        require(std::abs(c.w - z.dpad_lobe) < kEps && std::abs(c.h - z.dpad_lobe) < kEps,
                tag + ": BTNC hit target must fill the centre cell");
        require(rect_inside(z.dpad_key(0), c), tag + ": the visible BTNC disc sits inside its hit cell");
        const auto seam = [](float a, float b) { return std::abs(a - b) <= 1e-3f; };
        require(seam(u.y + u.h, c.y) && seam(c.y + c.h, d.y) && seam(l.x + l.w, c.x) && seam(c.x + c.w, r.x),
                tag + ": D-pad hit cells must meet without dead strips");
        require(u.x == c.x && d.x == c.x && l.y == c.y && r.y == c.y && seam(u.w, c.w) && seam(l.h, c.h),
                tag + ": D-pad hit cells must align on the plus");
        for (int dir = 0; dir <= 4; ++dir) {
            require(rect_inside(z.dpad_hit(dir), z.dpad), tag + ": D-pad hit cell outside the plate");
            for (int o = 0; o < dir; ++o) {
                require(!rects_overlap(shrink(z.dpad_hit(dir)), z.dpad_hit(o)), tag + ": D-pad hit cells overlap");
            }
        }
    }

    // JA..JD: Row = one row of four bays (caption below), Grid = 2 x 2 (occupant beside the caps
    // label), Overflow = one trigger the height of the D-pad.
    if (z.rack == DeckRack::Overflow) {
        require(z.pmod_rack.w >= 28.0f * scale - kEps && std::abs(z.pmod_rack.h - z.dpad.h) < kEps,
                tag + ": Pmod overflow trigger must be a full-height control");
        require(z.bay_header(0).w == 0.0f, tag + ": overflow tier draws no header pictograms");
        return;
    }
    const float max_pitch = z.rack == DeckRack::Row ? 13.0f : 8.0f;
    require(z.pin_pitch >= 6.0f * scale - kEps && z.pin_pitch <= max_pitch * scale + kEps, tag + ": header pin pitch");
    for (int b = 0; b < 4; ++b) {
        const Rect bay = z.rack_bay(b);
        require(rect_inside(bay, z.pmod_rack), tag + ": Pmod bay outside the rack");
        if (z.rack == DeckRack::Row) {
            require(std::abs(bay.y - z.pmod_rack.y) < kEps, tag + ": Row bays must share one row");
            if (b > 0) {
                require(bay.x >= z.rack_bay(b - 1).x + z.rack_bay(b - 1).w - kEps, tag + ": Pmod bays out of order");
            }
        } else {
            // JA JB / JC JD.
            require((b < 2) == (std::abs(bay.y - z.pmod_rack.y) < kEps), tag + ": Grid rows must be JA JB / JC JD");
            require((b % 2 == 0) == (std::abs(bay.x - z.pmod_rack.x) < kEps), tag + ": Grid columns must be JA JC / JB JD");
        }
        for (int o = 0; o < b; ++o) {
            require(!rects_overlap(bay, z.rack_bay(o)), tag + ": Pmod bays overlap");
        }
        const Rect hdr = z.bay_header(b);
        require(rect_inside(hdr, bay), tag + ": 6 x 2 header outside its bay");
        require(std::abs(hdr.w - (z.pin_pitch * 6.0f + z.housing_pad * 2.0f)) < kEps &&
                    std::abs(hdr.h - (z.pin_pitch * 2.0f + z.housing_pad * 2.0f)) < kEps,
                tag + ": header housing must hold exactly 6 x 2 pins");
        require(hdr.y >= bay.y + z.bay_pad + z.bay_label_h - kEps, tag + ": header overlaps the port name");
        require(hdr.y + hdr.h + z.bay_pad <= bay.y + bay.h + kEps, tag + ": header must keep the card padding");
    }
}

void test_deck_layout() {
    // Bench-width decks at both deck heights and three UI scales: all four zones, no overflow.
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        for (const float width_pt : {960.0f, 1120.0f, 1280.0f, 1440.0f, 1920.0f}) {
            for (const float height_pt : {128.0f, 144.0f}) {
                const std::string tag = "deck " + std::to_string(static_cast<int>(width_pt)) + "x" +
                                        std::to_string(static_cast<int>(height_pt)) + " @" + std::to_string(scale);
                const DeckZoneRects z = compute_deck_zones(width_pt * scale, height_pt * scale, scale);
                check_deck_zones(z, width_pt * scale, height_pt * scale, scale, tag);
                require(z.readout_visible() && z.rack == DeckRack::Row,
                        tag + ": Bench-width decks show the bus values and all four Pmod cards");
                require(z.readout_decimal() || width_pt < 1000.0f, tag + ": 1120 pt and wider also show the decimal");
            }
        }
    }
    // The standard 144 pt deck shows every control at its full size.
    {
        const DeckZoneRects z = compute_deck_zones(1440.0f, 144.0f, 1.0f);
        require(std::abs(z.row_gap - 6.0f) < 0.01f && std::abs(z.pad_y - 16.0f) < 0.01f, "144 pt deck: 6 pt rows, 16 pt padding");
        require(std::abs(z.pin_pitch - 13.0f) < 0.01f && std::abs(z.dpad_lobe - 36.0f) < 0.01f &&
                    std::abs(z.bit_col_w - 46.0f) < 0.01f,
                "144 pt deck: full-size header pictograms, D-pad and bit columns");
    }

    // Narrow Video-split decks (board column beside the VGA side stage) degrade without
    // overflowing: the decimal goes first, then (last resort) the bus values.
    DeckReadout prev = DeckReadout::HexDec;
    for (const float width_pt : {880.0f, 782.0f, 720.0f, 640.0f, 600.0f}) {
        for (const float scale : {1.0f, 2.0f}) {
            const std::string tag = "video deck " + std::to_string(static_cast<int>(width_pt)) + " @" + std::to_string(scale);
            const DeckZoneRects z = compute_deck_zones(width_pt * scale, 128.0f * scale, scale);
            check_deck_zones(z, width_pt * scale, 128.0f * scale, scale, tag);
            require(static_cast<int>(z.readout) <= static_cast<int>(prev), tag + ": readout must degrade monotonically");
            if (scale == 2.0f) {
                prev = z.readout;
            }
        }
    }
    require(compute_deck_zones(1120.0f, 128.0f, 1.0f).readout == DeckReadout::HexDec, "1120 pt keeps the full readout");
    require(compute_deck_zones(782.0f, 128.0f, 1.0f).readout == DeckReadout::Hex, "782 pt drops the decimal first");
    require(compute_deck_zones(560.0f, 128.0f, 1.0f).readout == DeckReadout::Hidden, "560 pt shows the row names only");

    // Short (cramped-window) decks tighten the row rhythm instead of vanishing.
    for (const float height_pt : {86.0f, 96.0f, 104.0f}) {
        const std::string tag = "short deck " + std::to_string(static_cast<int>(height_pt));
        const DeckZoneRects z = compute_deck_zones(1280.0f, height_pt, 1.0f);
        check_deck_zones(z, 1280.0f, height_pt, 1.0f, tag);
    }

    // Degenerate inputs never produce a half-drawn deck.
    require(!compute_deck_zones(200.0f, 128.0f, 1.0f).valid, "too-narrow deck must be invalid");
    require(!compute_deck_zones(1440.0f, 80.0f, 1.0f).valid, "too-short deck must be invalid");
    require(!compute_deck_zones(1440.0f, 48.0f, 1.0f).valid, "too-short deck must be invalid");
    require(!compute_deck_zones(std::nanf(""), 144.0f, 1.0f).valid, "NaN deck width must be invalid");
    require(compute_deck_zones(1440.0f, 144.0f, std::nanf("")).valid, "NaN UI scale must fall back to 1.0");

    // Real workbench geometry -> deck planner: the Video split (with and without the Inspector)
    // at 960 / 1280 / 1440 and every common window, at 1x and fractional UI scales. Switches,
    // LEDs and the D-pad must survive every layout that gives the deck any room at all.
    {
        struct Case {
            const char* name;
            float win_w;
            bool right_open;
            float expect_deck_w; // logical pt, < 0 = don't check
            DeckRack expect_rack;
        };
        const std::array<Case, 3> named{{
            {"960 Video", 960.0f, false, 586.67f, DeckRack::Grid},
            {"1440 Video + Inspector", 1440.0f, true, 576.0f, DeckRack::Grid},
            {"1280 Video + Inspector", 1280.0f, true, 512.0f, DeckRack::Overflow},
        }};
        for (const Case& c : named) {
            WorkbenchLayoutState st{};
            st.mode = WorkspaceMode::Video;
            st.right_open = c.right_open;
            const WorkbenchRects wr = compute_workbench_rects(st, c.win_w, 900.0f, 1.0f);
            require(wr.deck.w > 0.0f && wr.deck.h > 0.0f, std::string(c.name) + ": the deck must be laid out");
            if (c.expect_deck_w > 0.0f) {
                require(std::abs(wr.deck.w - c.expect_deck_w) < 0.5f, std::string(c.name) + ": unexpected deck width");
            }
            const DeckZoneRects z = compute_deck_zones(wr.deck.w, wr.deck.h, 1.0f);
            check_deck_zones(z, wr.deck.w, wr.deck.h, 1.0f, c.name);
            require(z.rack == c.expect_rack, std::string(c.name) + ": unexpected Pmod rack form");
        }
        int layouts = 0;
        bool saw_grid = false;
        bool saw_overflow = false;
        for (const float scale : {1.0f, 1.25f, 4.0f / 3.0f, 1.5f, 2.0f}) {
            for (const float win_w : {960.0f, 1024.0f, 1280.0f, 1366.0f, 1440.0f, 1600.0f, 1920.0f, 2560.0f}) {
                for (const float win_h : {620.0f, 720.0f, 900.0f, 1080.0f}) {
                    for (const WorkspaceMode mode : {WorkspaceMode::Bench, WorkspaceMode::Video}) {
                        for (const bool right : {false, true}) {
                            WorkbenchLayoutState st{};
                            st.mode = mode;
                            st.right_open = right;
                            const WorkbenchRects wr = compute_workbench_rects(st, win_w, win_h, scale);
                            if (wr.deck.w <= 0.0f || wr.deck.h <= 0.0f) {
                                continue;
                            }
                            const std::string tag = std::string(workspace_mode_name(mode)) + (right ? "+insp " : " ") +
                                                    std::to_string(static_cast<int>(win_w)) + "x" +
                                                    std::to_string(static_cast<int>(win_h)) + " @" + std::to_string(scale);
                            const DeckZoneRects z = compute_deck_zones(wr.deck.w, wr.deck.h, scale);
                            if (wr.deck.h / scale < 84.0f) {
                                continue; // cramped-height decks (< D-pad) are a separate, documented case
                            }
                            check_deck_zones(z, wr.deck.w, wr.deck.h, scale, tag);
                            saw_grid = saw_grid || z.rack == DeckRack::Grid;
                            saw_overflow = saw_overflow || z.rack == DeckRack::Overflow;
                            ++layouts;
                        }
                    }
                }
            }
        }
        require(layouts > 300 && saw_grid, "workbench sweep must cover the compact Pmod rack tiers");
        (void)saw_overflow;
    }
    // Every tier down to the narrowest supported deck (the 320 pt minimum safe viewport).
    {
        DeckRack prev_rack = DeckRack::Row;
        for (float w = 900.0f; w >= 316.0f; w -= 4.0f) {
            for (const float scale : {1.0f, 1.25f, 4.0f / 3.0f, 1.5f}) {
                const std::string tag = "tier sweep " + std::to_string(static_cast<int>(w)) + " @" + std::to_string(scale);
                const DeckZoneRects z = compute_deck_zones(w * scale, 128.0f * scale, scale);
                check_deck_zones(z, w * scale, 128.0f * scale, scale, tag);
                if (scale == 1.0f) {
                    require(static_cast<int>(z.rack) <= static_cast<int>(prev_rack), tag + ": the Pmod rack must degrade monotonically");
                    prev_rack = z.rack;
                }
            }
        }
        require(compute_deck_zones(880.0f, 128.0f, 1.0f).rack == DeckRack::Row, "880 pt keeps the single-row rack");
        require(compute_deck_zones(640.0f, 128.0f, 1.0f).rack == DeckRack::Grid, "640 pt uses the 2 x 2 rack");
        require(compute_deck_zones(440.0f, 128.0f, 1.0f).rack == DeckRack::Overflow, "440 pt collapses the rack to a trigger");
        const DeckZoneRects narrow = compute_deck_zones(320.0f, 128.0f, 1.0f);
        require(narrow.valid && !narrow.legend_visible() && narrow.rack == DeckRack::Overflow,
                "320 pt keeps switches, LEDs and the D-pad (legend dropped, Pmod overflow)");
    }

    // Pmod header pins: level in the body, activity in a separate rim, faults as their own mark.
    {
        using vzlab::ipc::PmodPinVisual;
        namespace ipcns = vzlab::ipc;
        const DeckPinStyle steady_high = deck_pmod_pin_style(PmodPinVisual{1u, ipcns::PmodPinLevel::kHigh, 0u, 0u}, true);
        const DeckPinStyle falling = deck_pmod_pin_style(PmodPinVisual{1u, ipcns::PmodPinLevel::kLow, 0u, 200u}, true);
        const DeckPinStyle z_act = deck_pmod_pin_style(PmodPinVisual{0u, ipcns::PmodPinLevel::kZ, 0u, 90u}, true);
        const DeckPinStyle stuck = deck_pmod_pin_style(PmodPinVisual{1u, ipcns::PmodPinLevel::kX, ipcns::PmodPinFault::kStuckX, 0u}, true);
        require(steady_high.body == DeckPinBody::High && steady_high.rim == 0.0f && !steady_high.fault, "steady high: body only");
        require(falling.body == DeckPinBody::Low && falling.rim > 0.7f, "a newly falling pin is low with an activity rim");
        require(z_act.body == DeckPinBody::Z && z_act.rim > 0.0f, "an active Z pin stays hollow (Z) with a rim");
        require(falling.body != steady_high.body && z_act.body != steady_high.body,
                "activity must never masquerade as logic high");
        require(stuck.body == DeckPinBody::X && stuck.fault, "faults carry a distinct marker");
        require(deck_pmod_pin_style(PmodPinVisual{1u, ipcns::PmodPinLevel::kHigh, 0u, 255u}, false).body == DeckPinBody::Idle,
                "no visual state (or board powered off) = no electrical illumination");
    }

    // PIN / PORT row: bidirectional bus grouping shared with the AR grammar, bound vs unbound
    // spans, and suffix-preserving truncation.
    {
        auto bound = [](const char* port, int bit, ArRange range = ArRange::Unspecified) {
            ArPinBit b{};
            b.port = port;
            b.port_bit = bit;
            b.range = range;
            return b;
        };
        std::array<int, 8> totals{};
        totals.fill(8);
        std::array<ArPinBit, 8> desc{};
        std::array<ArPinBit, 8> asc{};
        for (int i = 0; i < 8; ++i) {
            desc[static_cast<std::size_t>(i)] = bound("sw", 7 - i, ArRange::Downto);
            asc[static_cast<std::size_t>(i)] = bound("sw", i, ArRange::To);
        }
        const auto d = deck_port_spans(desc, totals);
        require(d.size() == 1u && d[0].bound && d[0].first_col == 0 && d[0].last_col == 7 && d[0].text == "sw(7:0)" &&
                    d[0].suffix == "(7:0)",
                "descending switch bus collapses to sw(7:0)");
        const auto a = deck_port_spans(asc, totals);
        require(a.size() == 1u && a[0].text == "sw(0:7)", "ascending (to) switch bus collapses to sw(0:7)");

        std::array<ArPinBit, 8> mixed{};
        std::array<int, 8> mtot{};
        mixed[0] = bound("count", 3);
        mixed[1] = bound("count", 2);
        mixed[2] = bound("count", 1);
        mixed[4] = bound("en", 0);
        mtot[0] = mtot[1] = mtot[2] = 3;
        mtot[4] = 1;
        const auto m = deck_port_spans(mixed, mtot);
        require(m.size() == 6u, "mixed bank: one span per bound run plus one per unbound ball");
        require(m[0].bound && m[0].text == "count(3:1)" && m[0].last_col == 2, "mixed bank: count(3:1) span");
        require(!m[1].bound && m[1].first_col == 3 && m[1].text.empty(), "mixed bank: unbound balls stay unbound");
        require(m[2].bound && m[2].text == "en" && m[2].suffix.empty(), "a 1-bit port keeps its bare name");
        for (std::size_t i = 3; i < m.size(); ++i) {
            require(!m[i].bound, "mixed bank: trailing unbound balls");
        }
        // Direction changes and gaps split a run.
        std::array<ArPinBit, 8> zig{};
        zig[0] = bound("q", 0);
        zig[1] = bound("q", 1);
        zig[2] = bound("q", 0);
        std::array<int, 8> ztot{};
        ztot.fill(3);
        const auto zz = deck_port_spans(zig, ztot);
        require(zz[0].text == "q(1:0)" && zz[0].last_col == 1 && zz[1].text == "q(0)", "a direction change splits the bus");

        const auto measure = [](const std::string& txt) { return static_cast<float>(txt.size()) * 7.0f; };
        const std::string fit = fit_label_keep_suffix("really_long_port_name(7)", "(7)", 70.0f, measure);
        require(fit.size() >= 3u && fit.compare(fit.size() - 3u, 3u, "(7)") == 0 && fit.find("\xE2\x80\xA6") != std::string::npos &&
                    measure(fit) <= 70.0f,
                "truncation keeps the bit suffix visible: really\u2026(7)");
        require(fit_label_keep_suffix("sw(7:0)", "(7:0)", 200.0f, measure) == "sw(7:0)", "short labels are untouched");
        const std::string a7 = fit_label_keep_suffix("abcdefgh(7)", "(7)", 50.0f, measure);
        const std::string a6 = fit_label_keep_suffix("abcdefgh(6)", "(6)", 50.0f, measure);
        require(a7 != a6, "truncated neighbours stay distinguishable by their suffix");
    }

    // One readout format everywhere: hex . nibble-grouped binary (space, not '_') . decimal.
    {
        const DeckBusReadout a5 = format_deck_bus_readout(0xA5u, 0u, 0u);
        require(std::string(a5.hex) == "0xA5" && std::string(a5.bin) == "1010 0101" && std::string(a5.dec) == "165",
                "deck readout format: 0xA5 / 1010 0101 / 165");
        const DeckBusReadout zero = format_deck_bus_readout(0x00u, 0u, 0u);
        require(std::string(zero.hex) == "0x00" && std::string(zero.bin) == "0000 0000" && std::string(zero.dec) == "0",
                "deck readout format: zero");
        const DeckBusReadout ff = format_deck_bus_readout(0xFFu, 0u, 0u);
        require(std::string(ff.hex) == "0xFF" && std::string(ff.bin) == "1111 1111" && std::string(ff.dec) == "255",
                "deck readout format: 0xFF");
        const DeckBusReadout xz = format_deck_bus_readout(0x05u, 0x80u, 0x02u);
        require(std::string(xz.hex) == "0xXZ" && std::string(xz.bin) == "X000 01Z1" && std::string(xz.dec) == "?",
                "deck readout format: X / Z digits and an unknown decimal");
    }

    std::cout << "PASS bench3d.deck-layout\n";
}

void test_analyzer_lanes() {
    using Lanes = std::vector<uint32_t>;
    const Lanes base{0u, 16u, 18u, 17u};
    const Lanes spi{0u, 16u, 18u, 17u, 21u, 22u, 23u};
    const Lanes i2c{0u, 16u, 18u, 17u, 10u, 11u};
    const Lanes all{0u, 16u, 18u, 17u, 21u, 22u, 23u, 10u, 11u};

    require(select_default_analyzer_lanes(true, false, false, 0u) == base, "demo default must be CLK, SW, LD and BTN");
    require(select_default_analyzer_lanes(true, false, false, 1u) == base, "demo mode must ignore the session mode");
    require(select_default_analyzer_lanes(true, true, false, 0u) == spi, "Pmod OLED must add the SPI lanes");
    require(select_default_analyzer_lanes(true, false, true, 0u) == i2c, "Pmod ACL must add the I2C lanes");
    require(select_default_analyzer_lanes(true, true, true, 0u) == all, "OLED + ACL must add SPI and I2C lanes");
    require(select_default_analyzer_lanes(false, false, false, 0u) == base, "live PL-only session must not add buses");
    require(select_default_analyzer_lanes(false, true, false, 0u) == spi, "live PL session with OLED adds SPI only");
    require(select_default_analyzer_lanes(false, false, false, 2u) == all, "live PS / co-sim session adds SPI and I2C");
    require(select_default_analyzer_lanes(false, true, true, 3u) == all, "PS session + Pmods must not duplicate lanes");
    for (const bool demo : {false, true}) {
        for (const bool oled : {false, true}) {
            for (const bool acl : {false, true}) {
                for (const uint32_t mode : {0u, 1u}) {
                    const Lanes l = select_default_analyzer_lanes(demo, oled, acl, mode);
                    require(l.size() >= 4u && l[0] == 0u && l[1] == 16u && l[2] == 18u && l[3] == 17u,
                            "CLK, SW, LD and BTN must always lead the default lanes");
                    require(std::set<uint32_t>(l.begin(), l.end()).size() == l.size(), "default lanes must be unique");
                }
            }
        }
    }
    std::cout << "PASS bench3d.analyzer-lanes\n";
}

void test_top_bar_plan() {
    auto tier0 = [](const TopBarPlan& p) {
        return p.show_mark && p.show_tabs && p.show_run_pause && p.show_step && p.show_reset && p.show_clock &&
               p.show_inspector && p.show_theme && p.show_overflow;
    };
    const TopBarMetrics m{};

    // The right-zone budget: Open Project button + status + search + Inspector, Theme and ••• (3 x 32 pt icons, 4 pt gaps) + edge pad.
    {
        const TopBarPlan p = plan_top_bar(1440.0f, 1.0f, m);
        const float expected_right = m.project + m.project_gap + m.status_short + m.status_gap + m.icon_btn + m.icon_gap +
                                     3.0f * m.icon_btn + 2.0f * m.icon_gap + p.edge_pad;
        require(p.show_theme && p.show_search && !p.search_field && p.status_text && p.show_design_name,
                "1440: project name, status text, search icon and Theme");
        require(approx(p.right_w, expected_right, 0.01f), "1440: right zone must budget the Theme icon + gap");
        TopBarMetrics wider = m;
        wider.icon_btn += 10.0f;
        const TopBarPlan base1500 = plan_top_bar(1500.0f, 1.0f, m);
        const TopBarPlan wide1500 = plan_top_bar(1500.0f, 1.0f, wider);
        require(base1500.show_design_name == wide1500.show_design_name && wide1500.right_w > base1500.right_w + 39.0f,
                "icon_btn must scale all four right-zone icons (search, Inspector, Theme, •••)");
        require(p.free_w >= 0.20f * p.effective_w, "1440: at least 20% of the bar must stay free whitespace");
        require(p.tier == TopBarTier::Full && p.run_label && p.tabs_full && p.show_cycles && p.speed_text,
                "1440: Full tier keeps every readout");
        require(!p.show_wordmark, "1440: wordmark only at >= 1920");
    }
    {
        const TopBarPlan p = plan_top_bar(1920.0f, 1.0f, m);
        require(p.tier == TopBarTier::Wide && p.search_field && p.show_wordmark && p.edge_pad == m.edge_pad_wide,
                "1920: Wide tier with 220 pt search field + wordmark");
        require(p.free_w >= 0.20f * p.effective_w, "1920: comfortable whitespace");
    }
    {
        const TopBarPlan p = plan_top_bar(1280.0f, 1.0f, m);
        // The persistent "Demo · Paused" source/state text outranks the cycle readout (the cycle
        // count stays in the clock tooltip and the Inspector).
        require(p.tier == TopBarTier::Medium && !p.show_design_name && p.speed_text && p.status_text && p.show_source,
                "1280: design name goes first; source + state stay");
        require(plan_top_bar(1366.0f, 1.0f, m).show_cycles, "1366: cycle readout still fits");
    }
    {
        const TopBarPlan p = plan_top_bar(900.0f, 1.0f, m);
        require(p.tier == TopBarTier::Ultra && !p.run_label, "below 960 Run is icon-only");
    }
    // HiDPI: tiers follow the effective (logical / scale) width.
    require(plan_top_bar(3840.0f, 2.0f, m).tier == TopBarTier::Wide, "3840 @ 2x is Wide");
    require(plan_top_bar(2880.0f, 2.0f, m).tier == TopBarTier::Full, "2880 @ 2x is Full");
    require(plan_top_bar(1440.0f, 1.5f, m).tier == TopBarTier::Compact, "1440 @ 1.5x is Compact");
    require(plan_top_bar(1400.0f, 1.5f, m).tier == TopBarTier::Ultra, "1400 @ 1.5x is Ultra");

    // Zero overlap: place the zones exactly as draw_top_bar does (left flush, right flush, centre
    // clamped between them with zone_gap whitespace) and check every zone boundary.
    auto zones_overlap = [&](const TopBarPlan& p) {
        const float left_end = p.left_w;
        const float right_start = std::max(p.effective_w - p.right_w, left_end + 2.0f * m.zone_gap + p.center_w);
        const float lo = left_end + m.zone_gap;
        const float hi = right_start - m.zone_gap - p.center_w;
        const float cx = (hi >= lo) ? std::clamp((p.effective_w - p.center_w) * 0.5f, lo, hi) : lo;
        return cx < left_end + m.zone_gap - 0.01f || cx + p.center_w > right_start - m.zone_gap + 0.01f ||
               right_start + p.right_w > p.effective_w + 0.01f;
    };

    // Deterministic ladder: a later step never drops while an earlier one in its group survives.
    auto ladder_ok = [](const TopBarPlan& p) {
        // Steps 3..6 start enabled at every width: the dropped ones always form a prefix.
        const std::array<bool, 4> soft{p.show_design_name, p.show_cycles, p.speed_text, p.status_text};
        bool seen_kept = false;
        for (const bool kept : soft) {
            if (kept) {
                seen_kept = true;
            } else if (seen_kept) {
                return false;
            }
        }
        // Wide-only extras are shed before any readout.
        if (!p.show_design_name && (p.search_field || p.show_wordmark)) {
            return false;
        }
        // Overlap steps 8..9 only after every comfort step (7 may be width-forced below 960).
        if ((!p.tabs_full || !p.show_search) && p.status_text) {
            return false;
        }
        if (!p.show_search && p.tabs_full) {
            return false;
        }
        // The persistent source label is the very last thing to yield.
        if (!p.show_source && (p.show_search || p.status_text)) {
            return false;
        }
        return true;
    };

    for (const float scale : {1.0f, 1.25f, 1.5f, 2.0f}) {
        TopBarTier prev_tier = TopBarTier::Ultra;
        TopBarPlan prev{};
        bool have_prev = false;
        for (float eff = 560.0f; eff <= 2560.0f; eff += 8.0f) {
            const float w = eff * scale;
            const TopBarPlan p = plan_top_bar(w, scale, m);
            require(tier0(p), "Tier 0 control dropped");
            require(p.tier >= prev_tier, "tier must be monotonic in width");
            prev_tier = p.tier;
            require(p.fits == (p.est_total_w <= p.effective_w + 0.01f), "plan.fits must match the estimate");
            require(approx(p.free_w, p.effective_w - (p.left_w + p.center_w + p.right_w), 0.01f),
                    "free_w must be the whitespace left by the three zones");
            if (eff >= top_bar_min_width(m)) {
                require(p.fits, "top bar plan overflows the window above the minimum");
                require(!zones_overlap(p), "top bar zones overlap");
            }
            require(ladder_ok(p), "degrade ladder order violated");
            if (have_prev && p.tier == prev.tier) {
                // Within a tier, growing the window never drops an optional slot.
                require((p.show_design_name || !prev.show_design_name) && (p.show_cycles || !prev.show_cycles) &&
                            (p.speed_text || !prev.speed_text) && (p.status_text || !prev.status_text) &&
                            (p.run_label || !prev.run_label) && (p.tabs_full || !prev.tabs_full) &&
                            (p.show_search || !prev.show_search),
                        "optional slots must be monotonic in width");
            }
            prev = p;
            have_prev = true;
            // Pure function of (width, scale, metrics): Demo and Live sessions share one layout.
            const TopBarPlan again = plan_top_bar(w, scale, m);
            require(again.est_total_w == p.est_total_w && again.show_cycles == p.show_cycles &&
                        again.speed_text == p.speed_text && again.status_text == p.status_text &&
                        again.search_field == p.search_field && again.run_label == p.run_label,
                    "top bar plan must be deterministic (Demo/Live parity)");
        }
    }

    // The minimum width the app enforces on resizable windows (x ui scale): the fully degraded
    // plan fits exactly there and every Tier 0 control stays laid out.
    {
        const float min_pt = top_bar_min_width(m);
        require(min_pt > 480.0f && min_pt < 700.0f, "top bar minimum width out of the calibrated range");
        const TopBarPlan at_min = plan_top_bar(min_pt, 1.0f, m);
        require(at_min.fits && tier0(at_min) && !zones_overlap(at_min), "fully degraded plan must fit at the minimum");
        const TopBarPlan below = plan_top_bar(min_pt - 8.0f, 1.0f, m);
        require(!below.fits && tier0(below), "plan below the minimum must report !fits and keep Tier 0");
        require(!plan_top_bar(960.0f, 3.0f, m).fits, "960 units at 3x is below the minimum (window must grow)");
        require(std::ceil(min_pt * 3.0f) > 960.0f && std::ceil(min_pt * 1.4f) <= 960.0f,
                "scale-aware window minimum must only exceed 960 units above ~1.4x");
    }
    // Persistent session source label (Demo / PL / ARM / Offline) in the status text.
    {
        require(top_bar_status_text(SessionSource::Demo, "Paused", {}, false) == "Demo \xC2\xB7 Paused",
                "Demo status text");
        require(top_bar_status_text(SessionSource::Pl, "Running", "zed_top", false) == "PL \xC2\xB7 Running",
                "PL status text hides the design when asked");
        require(top_bar_status_text(SessionSource::Arm, "Paused", {}, true) == "ARM \xC2\xB7 Paused",
                "ARM status text with an empty design");
        require(top_bar_status_text(SessionSource::Offline, "Offline", "zed_demo", true) == "Offline",
                "Offline is the whole status text");
        require(top_bar_status_text(SessionSource::Demo, "Paused", "zed_demo", true) ==
                    "zed_demo \xC2\xB7 Demo \xC2\xB7 Paused",
                "design-prefixed Demo status text");
        require(top_bar_status_text(SessionSource::Pl, "Running", "zed_top", true, false) == "zed_top \xC2\xB7 PL",
                "source-only status text");
        // The source survives every comfort step: at every width where the plan fits without
        // overflow steps, the source label is shown.
        for (float eff = top_bar_min_width(m); eff <= 2600.0f; eff += 10.0f) {
            const TopBarPlan p = plan_top_bar(eff, 1.0f, m);
            if (p.show_search) {
                require(p.show_source, "source label must persist while the search icon still fits");
            }
        }
        require(plan_top_bar(960.0f, 1.0f, m).show_source && plan_top_bar(1280.0f, 1.0f, m).show_source,
                "source label at 960 and 1280 pt");
    }
    require(kTopBarHeightPt == 48.0f, "v2 top bar is 48 pt");
    std::cout << "PASS bench3d.top-bar-plan\n";
}

void test_keymap_uniqueness() {
    require(!keymap_has_duplicates(), "kStudioKeymap has duplicate (key, mods) bindings");
    for (const KeymapEntry& e : kStudioKeymap) {
        require(e.keycap != nullptr && e.keycap[0] != '\0', "keymap entry without keycap");
        require(e.label != nullptr && e.label[0] != '\0', "keymap entry without label");
        bool known_cat = false;
        for (const char* cat : kStudioKeymapCategories) {
            known_cat = known_cat || (std::string_view(cat) == e.category);
        }
        require(known_cat, "keymap entry with unknown category");
        require(e.sdl_key != keycode::kF2, "F2 is reserved for launch visibility confirmation");
        require((e.group == nullptr) == (e.group_keycap == nullptr), "group and group_keycap must be set together");
    }
    for (int a = 0; a <= static_cast<int>(ShortcutAction::ArPinLabels); ++a) {
        const auto act = static_cast<ShortcutAction>(a);
        require(shortcut_keycap(act)[0] != '\0', "every ShortcutAction needs at least one binding");
    }

    auto action_of = [](int key, uint8_t mods) {
        const KeymapEntry* e = find_shortcut(key, mods);
        require(e != nullptr, "expected binding missing");
        return e->action;
    };
    require(action_of(keycode::kSpace, ModNone) == ShortcutAction::RunPause, "Space = Run/Pause");
    require(action_of(keycode::kSpace, ModShift) == ShortcutAction::FreezeAnalyzer, "Shift+Space = freeze analyzer");
    require(action_of(keycode::kS, ModNone) == ShortcutAction::Step, "S = Step");
    require(action_of(keycode::kR, ModCtrl) == ShortcutAction::Reset, "Ctrl+R = Reset");
    require(action_of(keycode::kF1, ModNone) == ShortcutAction::Help, "F1 = Help");
    require(action_of(keycode::kSlash, ModShift) == ShortcutAction::Help, "? = Help");
    require(action_of(keycode::kK, ModCtrl) == ShortcutAction::CommandPalette, "Ctrl+K = palette");
    require(action_of(keycode::kHome, ModNone) == ShortcutAction::FitBoard, "Home = Fit");
    require(action_of(keycode::kO, ModNone) == ShortcutAction::ToggleOrtho, "O = Ortho");
    require(action_of(keycode::kI, ModNone) == ShortcutAction::ToggleInspector, "I = Inspector");
    require(action_of(keycode::kA, ModNone) == ShortcutAction::ArmTrigger, "A = Arm");
    require(action_of(keycode::kF, ModNone) == ShortcutAction::FitWaveform, "F = Fit waveform");
    require(action_of(keycode::kP, ModNone) == ShortcutAction::ArPinLabels, "P = cycle AR pin labels");
    require(keycode::kP == 0x70, "P keycode matches SDLK_P");
    require(action_of(keycode::kF3, ModNone) == ShortcutAction::TelemetryHud, "F3 = telemetry");
    require(action_of(keycode::kF9, ModNone) == ShortcutAction::RestartSession, "F9 = restart");
    require(action_of(keycode::k1, ModCtrl) == ShortcutAction::WorkspaceBench, "Ctrl+1 = Bench");
    require(action_of(keycode::k2, ModCtrl) == ShortcutAction::WorkspaceScope, "Ctrl+2 = Scope");
    require(action_of(keycode::k3, ModCtrl) == ShortcutAction::WorkspaceVideo, "Ctrl+3 = Video");
    require(action_of(keycode::k1, ModAlt) == ShortcutAction::CameraHero, "Alt+1 = Hero");
    require(action_of(keycode::k5, ModAlt) == ShortcutAction::CameraPorts, "Alt+5 = Ports");
    require(action_of(keycode::kO, ModCtrl) == ShortcutAction::OpenProject, "Ctrl+O = Open project");
    require(action_of(keycode::kF5, ModNone) == ShortcutAction::RebuildProject, "F5 = Rebuild project");
    // Text size: the '+' key works with and without Shift, on the main block and the number pad.
    for (const auto& [key, mods] : {std::pair<int, uint8_t>{keycode::kEquals, ModCtrl},
                                    std::pair<int, uint8_t>{keycode::kEquals, ModCtrl | ModShift},
                                    std::pair<int, uint8_t>{keycode::kKpPlus, ModCtrl}}) {
        require(action_of(key, mods) == ShortcutAction::TextLarger, "Ctrl++ = larger text");
    }
    require(action_of(keycode::kMinus, ModCtrl) == ShortcutAction::TextSmaller &&
                action_of(keycode::kKpMinus, ModCtrl) == ShortcutAction::TextSmaller &&
                action_of(keycode::k0, ModCtrl) == ShortcutAction::TextReset,
            "Ctrl+- / Ctrl+0 = smaller / default text");
    require(find_shortcut(keycode::kF2, ModNone) == nullptr, "F2 must stay out of the table");

    // 1..8 map to SW7..SW0 (left-to-right on the board).
    const std::array<int, 8> digit_keys{keycode::k1, keycode::k2, keycode::k3, keycode::k4,
                                        keycode::k5, keycode::k6, keycode::k7, keycode::k8};
    for (std::size_t i = 0; i < digit_keys.size(); ++i) {
        const KeymapEntry* e = find_shortcut(digit_keys[i], ModNone);
        require(e != nullptr && switch_bit_for_action(e->action) == static_cast<int>(7u - i),
                "digit keys must map 1->SW7 ... 8->SW0");
    }
    // Arrows / Enter drive the D-pad (bits: C=0, D=1, L=2, R=3, U=4).
    require(dpad_bit_for_key(keycode::kReturn) == 0 && dpad_bit_for_key(keycode::kDown) == 1 &&
            dpad_bit_for_key(keycode::kLeft) == 2 && dpad_bit_for_key(keycode::kRight) == 3 &&
            dpad_bit_for_key(keycode::kUp) == 4 && dpad_bit_for_key(keycode::kS) == -1, "D-pad key mapping");
    require(normalize_key_mods(true, false, false) == ModCtrl &&
            normalize_key_mods(false, true, true) == (ModShift | ModAlt), "normalize_key_mods");
    std::cout << "PASS bench3d.keymap-uniqueness\n";
}

void test_board_framing() {
    // Plan view: exactly top-down, narrow 14 deg FOV (~30 % less connector splay than 20 deg).
    {
        Vec3 tgt{};
        float yaw{}, pitch{}, dist{}, fov{};
        OrbitCamera::preset_params(CameraPreset::TopDown, tgt, yaw, pitch, dist, fov);
        require(approx(pitch, 90.0f) && approx(fov, 14.0f), "Top preset must be pitch 90 / fov 14");
    }
    // Preset authoring is untouched by framing (scene-picking relies on these values).
    {
        Vec3 tgt{};
        float yaw{}, pitch{}, dist{}, fov{};
        OrbitCamera::preset_params(CameraPreset::IsometricDesk, tgt, yaw, pitch, dist, fov);
        require(approx(tgt.z, 4.0f) && approx(dist, 474.0f) && approx(pitch, 35.0f) && approx(fov, 27.0f),
                "Hero preset_params must stay authored");
    }

    struct Case {
        const char* name;
        Rect full;
        Rect safe;
    };
    const std::array<Case, 5> cases{{
        {"bench 1440x900", {0.0f, 0.0f, 1440.0f, 900.0f}, {0.0f, 48.0f, 1440.0f, 852.0f}},
        {"scope 1440x900", {0.0f, 0.0f, 1440.0f, 900.0f}, {0.0f, 48.0f, 1440.0f, 561.0f}},
        {"video 1440x900", {0.0f, 0.0f, 1440.0f, 900.0f}, {0.0f, 48.0f, 880.0f, 852.0f}},
        {"bench 1280x720", {0.0f, 0.0f, 1280.0f, 720.0f}, {0.0f, 48.0f, 1280.0f, 672.0f}},
        {"video 1280x720", {0.0f, 0.0f, 1280.0f, 720.0f}, {0.0f, 48.0f, 782.0f, 672.0f}},
    }};
    for (const bool with_cards : {false, true}) {
        PmodCardsRenderState cards{};
        if (with_cards) {
            cards.oled_port = 0; // JA
            cards.ssd_port = 1;  // JB
        }
        for (const Case& c : cases) {
            for (const CameraPreset preset : {CameraPreset::IsometricDesk, CameraPreset::TopDown}) {
                BenchScene scene;
                scene.camera().apply_preset(preset, true);
                require(scene.frame_board_to_viewport(c.safe, c.full, cards, true), "framing solve failed");
                SceneInput in{};
                const SceneFrame f = scene.step(in, c.full, 0.016f, true, c.safe);
                std::array<Vec3, kBoardFramingMaxPoints> pts{};
                const std::size_t n = collect_board_framing_points(cards, pts);
                float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
                for (std::size_t i = 0; i < n; ++i) {
                    const Vec2 sp = project_to_screen(pts[i], f.view_proj, c.full);
                    x0 = std::min(x0, sp.x);
                    y0 = std::min(y0, sp.y);
                    x1 = std::max(x1, sp.x);
                    y1 = std::max(y1, sp.y);
                }
                const std::string ctx = std::string(c.name) + (with_cards ? " +cards" : "");
                require(x0 >= c.safe.x - 1.0f && x1 <= c.safe.x + c.safe.w + 1.0f &&
                        y0 >= c.safe.y - 1.0f && y1 <= c.safe.y + c.safe.h + 1.0f,
                        "framed board escapes the safe viewport: " + ctx);
                const float fill = std::max((x1 - x0) / c.safe.w, (y1 - y0) / c.safe.h);
                require(fill >= 0.82f && fill <= 0.90f, "framed board should fill ~88% (6% margins): " + ctx);
            }
        }
    }

    // No in-range distance fits (narrow FOV in a tall, thin viewport needs > 1800 mm): the solve
    // must fail and frame_points must leave the camera untouched rather than clip the board.
    {
        PmodCardsRenderState cards{};
        std::array<Vec3, kBoardFramingMaxPoints> pts{};
        const std::size_t n = collect_board_framing_points(cards, pts);
        const Rect full{0.0f, 0.0f, 400.0f, 900.0f};
        const FramingSolution sol =
            OrbitCamera::solve_framing(pts.data(), n, 0.0f, 90.0f, 10.0f, false, full, full, 0.06f, {});
        require(!sol.ok, "framing must fail when the fit needs a distance beyond 1800 mm");
        OrbitCamera cam{};
        cam.fov_deg = 10.0f;
        const OrbitCamera before = cam;
        require(!cam.frame_points(pts.data(), n, full, full, true), "frame_points must report the unbounded fit");
        require(approx(cam.distance_mm, before.distance_mm) && approx(cam.target.x, before.target.x) &&
                    approx(cam.target.z, before.target.z) && !cam.transitioning,
                "failed framing must not change the camera");
        // Every successful solve lands inside the distance bounds.
        const FramingSolution ok_sol =
            OrbitCamera::solve_framing(pts.data(), n, 0.0f, 90.0f, 27.0f, false, full, full, 0.06f, {});
        require(ok_sol.ok && ok_sol.distance_mm >= 40.0f && ok_sol.distance_mm <= 1600.0f,
                "bounded framing solve should succeed at a normal FOV");
    }
    std::cout << "PASS bench3d.board-framing\n";
}

void test_scope_truth() {
    namespace ipc = vzlab::ipc;
    using ipc::TriggerKind;
    // One clock: 100 MHz, 10 ns per cycle; Step == 1 cycle; cycles == completed periods.
    require(kStudioCyclePs == 10'000u, "studio cycle must be 10 ns");
    require(studio_cycles(0u) == 0u && studio_cycles(9'999u) == 0u && studio_cycles(10'000u) == 1u &&
                studio_cycles(1'234'567'890u) == 123'456u,
            "cycle counter must be time_ps / 10,000");

    // Analytic Demo clock: high for the first 5 ns of each period.
    require(demo_clock_level(0u) && demo_clock_level(4'999u) && !demo_clock_level(5'000u) &&
                !demo_clock_level(9'999u) && demo_clock_level(10'000u),
            "demo clock level must follow the 100 MHz square wave");
    require(demo_clock_edges_between(0u, 10'000u) == 2u, "one period has two edges");
    require(demo_clock_edges_between(0u, 1'000'000u) == 200u, "1 us of 100 MHz has 200 edges");
    require(demo_clock_edges_between(500u, 500u) == 0u && demo_clock_edges_between(9'000u, 1'000u) == 0u,
            "empty / reversed windows have no edges");
    require(demo_clock_next_edge(TriggerKind::rising_edge, 0u) == std::optional<uint64_t>(10'000u),
            "next rising edge after 0 is 10 ns");
    require(demo_clock_next_edge(TriggerKind::rising_edge, 7'000u) == std::optional<uint64_t>(10'000u),
            "next rising edge after 7 ns is 10 ns");
    require(demo_clock_next_edge(TriggerKind::falling_edge, 0u) == std::optional<uint64_t>(5'000u),
            "next falling edge after 0 is 5 ns");
    require(demo_clock_next_edge(TriggerKind::falling_edge, 5'000u) == std::optional<uint64_t>(15'000u),
            "next falling edge is strictly after the arm instant");
    require(demo_clock_next_edge(TriggerKind::any_edge, 12'000u) == std::optional<uint64_t>(15'000u),
            "next any edge after 12 ns is 15 ns");
    require(!demo_clock_next_edge(TriggerKind::has_unknown_x, 0u).has_value() &&
                !demo_clock_next_edge(TriggerKind::has_high_z, 0u).has_value() &&
                !demo_clock_next_edge(TriggerKind::none, 0u).has_value(),
            "only edge / level kinds have a next clock match");

    // Trigger mask policy.
    require(net_bus_mask(1u) == 0x1u && net_bus_mask(8u) == 0xFFu && net_bus_mask(64u) == ~0ULL, "bus masks");
    require(trigger_needs_bit_selector(TriggerKind::rising_edge, 8u) &&
                trigger_needs_bit_selector(TriggerKind::falling_edge, 5u) &&
                !trigger_needs_bit_selector(TriggerKind::rising_edge, 1u) &&
                !trigger_needs_bit_selector(TriggerKind::any_edge, 8u) &&
                !trigger_needs_bit_selector(TriggerKind::value_eq, 8u),
            "only bus Rising / Falling need a bit selector");
    require(trigger_mask_for(TriggerKind::rising_edge, 8u, 3, 0u) == 0x08u, "bus rising watches one bit");
    require(trigger_mask_for(TriggerKind::falling_edge, 8u, 42, 0u) == 0x80u, "bit selector is clamped to the bus");
    require(trigger_mask_for(TriggerKind::any_edge, 8u, 3, 0u) == 0xFFu, "Any edge watches the full bus");
    require(trigger_mask_for(TriggerKind::has_unknown_x, 5u, 0, 0u) == 0x1Fu, "X watches the full bus");
    require(trigger_mask_for(TriggerKind::has_high_z, 8u, 0, 0u) == 0xFFu, "Z watches the full bus");
    require(trigger_mask_for(TriggerKind::value_eq, 8u, 0, 0x0Fu) == 0x0Fu, "= Value keeps its explicit mask");
    require(trigger_mask_for(TriggerKind::value_eq, 8u, 0, 0x100u) == 0xFFu &&
                trigger_mask_for(TriggerKind::value_eq, 8u, 0, 0u) == 0xFFu,
            "= Value falls back to the full bus for an empty / out-of-range mask");
    require(trigger_selected_bit(0x08u) == 3 && trigger_selected_bit(0u) == 0, "selected bit");

    // Demo trigger semantics match the worker analyzer.
    const ScopeLevel lo{0x00u, 0u, 0u};
    const ScopeLevel b3{0x08u, 0u, 0u};
    const ScopeLevel xb{0x00u, 0x08u, 0u};
    require(scope_trigger_hit(TriggerKind::rising_edge, 0x08u, 0x08u, lo, true, b3), "rising hit on the selected bit");
    require(!scope_trigger_hit(TriggerKind::rising_edge, 0x08u, 0x08u, lo, false, b3), "no edge without history");
    require(!scope_trigger_hit(TriggerKind::rising_edge, 0x01u, 0x01u, lo, true, b3), "other bits do not fire");
    require(!scope_trigger_hit(TriggerKind::rising_edge, 0x08u, 0x08u, xb, true, b3), "X -> 1 is not a rising edge");
    require(scope_trigger_hit(TriggerKind::falling_edge, 0x08u, 0x08u, b3, true, lo), "falling hit");
    require(scope_trigger_hit(TriggerKind::any_edge, 0xFFu, 0xFFu, lo, true, b3), "any edge on the bus");
    require(!scope_trigger_hit(TriggerKind::any_edge, 0xFFu, 0xFFu, b3, true, b3), "no change is no edge");
    require(scope_trigger_hit(TriggerKind::value_eq, 0xFFu, 0x08u, lo, false, b3), "= value hit");
    require(!scope_trigger_hit(TriggerKind::value_eq, 0xFFu, 0x08u, lo, true, xb), "= value never matches X");
    require(scope_trigger_hit(TriggerKind::has_unknown_x, 0xFFu, 0xFFu, lo, true, xb), "X hit");
    require(!scope_trigger_hit(TriggerKind::none, 0xFFu, 0xFFu, lo, true, b3), "Off never fires");
    require(trigger_retained(500u, 500u) && trigger_retained(900u, 500u) && !trigger_retained(499u, 500u),
            "a trigger is retained only while inside the held history");

    // Waveform truth: columns before the first retained sample are unavailable (hatched), never
    // an invented level (bench/waveform.hpp keeps its legacy back-fill for older consumers).
    {
        std::vector<ipc::EventSlot> evs(2);
        evs[0].time_ps = 50'000u;
        evs[0].net_id = 7u;
        evs[0].value.bits = 1u;
        evs[1].time_ps = 80'000u;
        evs[1].net_id = 7u;
        evs[1].value.bits = 0u;
        const auto first = first_sample_ps(evs, 7u);
        require(first == std::optional<uint64_t>(50'000u), "first sample time");
        require(!first_sample_ps(evs, 9u).has_value(), "unsampled net has no first sample");
        const auto mask = waveform_unavailable_columns(first, 0u, 100'000u, 10u);
        require(mask.size() == 10u, "column count");
        for (std::size_t k = 0; k < 10u; ++k) {
            require((mask[k] != 0u) == (k < 5u), "exactly the columns before the first sample are unavailable");
        }
        const auto w = vzlab::bench::build_channel_waveform(evs, 7u, 0u, 0u, 100'000u, 10u);
        require(w.columns.size() == mask.size(), "mask is column-aligned with the waveform summary");
        const auto none = waveform_unavailable_columns(std::nullopt, 0u, 100'000u, 10u);
        require(std::all_of(none.begin(), none.end(), [](uint8_t u) { return u != 0u; }),
                "an unsampled net is unavailable everywhere");
        const auto up = merge_unavailable_columns(mask);
        const auto pyr = vzlab::bench::build_waveform_pyramid(w, 2);
        require(pyr.size() >= 2u && up.size() == pyr[1].columns.size(), "merged mask matches the pyramid level");
        require(up[0] != 0u && up[1] != 0u && up[2] == 0u, "merged column is unavailable only if both halves are");
        const auto odd = merge_unavailable_columns({1u, 1u, 1u});
        require(odd.size() == 2u && odd[1] == 1u, "odd tail column is carried");
    }

    // P0.5: completed captures keep the full 8,192-event ring; live reads are incremental.
    {
        auto shared = ipc::create_shared(ipc::generation(), 1);
        auto& r = shared.region();
        auto push = [&](uint64_t i) {
            ipc::EventSlot ev{};
            ev.time_ps = 1'000u + i * 10u;
            ev.net_id = static_cast<uint32_t>(i % 27u);
            ev.value.bits = i & 1u;
            ipc::append_analyzer_event(r, ev);
        };
        std::vector<ipc::EventSlot> out;
        ipc::AnalyzerReadCursor cur;
        for (uint64_t i = 0; i < 100u; ++i) {
            push(i);
        }
        require(ipc::read_analyzer_events_since(r, cur, out) == 100u && out.size() == 100u && cur.next_ord == 100u,
                "first incremental read returns everything");
        require(ipc::read_analyzer_events_since(r, cur, out) == 0u && out.size() == 100u,
                "no new events -> nothing appended");
        for (uint64_t i = 100; i < 10'000u; ++i) {
            push(i);
        }
        ipc::read_analyzer_events_since(r, cur, out);
        require(out.size() == ipc::analyzer_capacity, "the whole 8,192-event ring is retained");
        require(out.back().time_ps == 1'000u + 9'999u * 10u, "newest event is last");
        require(out.front().time_ps == 1'000u + (10'000u - ipc::analyzer_capacity) * 10u,
                "oldest retained event is the ring start");
        bool ordered = true;
        for (std::size_t k = 1; k < out.size(); ++k) {
            ordered = ordered && out[k - 1u].time_ps < out[k].time_ps;
        }
        require(ordered, "incremental reads keep events in order");
        std::vector<ipc::EventSlot> fresh;
        ipc::AnalyzerReadCursor fresh_cur;
        ipc::read_analyzer_events_since(r, fresh_cur, fresh);
        require(fresh.size() == ipc::analyzer_capacity && fresh.front().time_ps == out.front().time_ps,
                "a fresh reader clamps to the retained ring start");
        ipc::AnalyzerReadCursor ahead = cur;
        ahead.next_ord = cur.next_ord + 50u; // cursor went backwards (worker restart) -> reset
        std::vector<ipc::EventSlot> stale(3);
        ipc::read_analyzer_events_since(r, ahead, stale);
        require(ahead.next_ord == cur.next_ord && stale.size() == ipc::analyzer_capacity,
                "restarted ring clears and re-reads");

        // CodeRabbit #11: a ring overwrite that outruns the reader must not stitch the stale
        // prefix directly onto the surviving window.
        std::vector<ipc::EventSlot> lapped = out;
        ipc::AnalyzerReadCursor lap_cur = cur;
        for (uint64_t i = 10'000u; i < 10'000u + ipc::analyzer_capacity + 40u; ++i) {
            push(i);
        }
        ipc::read_analyzer_events_since(r, lap_cur, lapped);
        require(lapped.size() == ipc::analyzer_capacity && lapped.front().time_ps ==
                    1'000u + (10'000u + 40u) * 10u,
                "overwritten-while-unread history is dropped, not stitched");

        // A rejected (lapped) slot inside the window resets history to the contiguous suffix.
        {
            auto small = ipc::create_shared(ipc::generation(), 1);
            auto& sr = small.region();
            auto spush = [&](uint64_t i) {
                ipc::EventSlot ev{};
                ev.time_ps = 5'000u + i * 10u;
                ev.net_id = 1u;
                ev.value.bits = i & 1u;
                ipc::append_analyzer_event(sr, ev);
            };
            for (uint64_t i = 0; i < 20u; ++i) spush(i);
            std::vector<ipc::EventSlot> hist;
            ipc::AnalyzerReadCursor sc;
            ipc::read_analyzer_events_since(sr, sc, hist);
            // Simulate the writer lapping ordinal 20's slot mid-read: slot (20 % cap) is claimed by
            // ordinal 20 + cap (odd seq) while the cursor still says 21.
            spush(20u);
            auto& slot = sr.analyzer.events[20u % ipc::analyzer_capacity];
            __atomic_store_n(&slot.write_seq, 2u * (20u + ipc::analyzer_capacity) + 1u, __ATOMIC_RELEASE);
            ipc::read_analyzer_events_since(sr, sc, hist);
            require(hist.empty() && sc.next_ord == 21u && !sc.has_last,
                    "a rejected slot drops the stale prefix instead of keeping it");
        }

        // CodeRabbit #5/#10: a Clear / new worker generation that refilled the ring PAST the
        // reader's old ordinal before it polled again must still reset history.
        {
            auto gen = ipc::create_shared(ipc::generation(), 1);
            auto& gr = gen.region();
            auto gpush = [&](uint64_t i, uint64_t base) {
                ipc::EventSlot ev{};
                ev.time_ps = base + i * 10u;
                ev.sequence = i;
                ev.net_id = static_cast<uint32_t>(i % 5u);
                ipc::append_analyzer_event(gr, ev);
            };
            for (uint64_t i = 0; i < 5u; ++i) gpush(i, 1'000u);
            std::vector<ipc::EventSlot> gh;
            ipc::AnalyzerReadCursor gc;
            ipc::read_analyzer_events_since(gr, gc, gh);
            require(gh.size() == 5u && gc.next_ord == 5u, "pre-clear history read");
            ipc::clear_analyzer_events(gr); // worker-side Clear / restart
            for (uint64_t i = 0; i < 7u; ++i) gpush(i, 900'000u);
            ipc::read_analyzer_events_since(gr, gc, gh);
            require(gh.size() == 7u && gh.front().time_ps == 900'000u && gc.next_ord == 7u,
                    "refilled ring past the old ordinal resets history and keeps all new events");

            // User Clear: skip parks the reader at the present; pre-Clear events never return, new ones do.
            for (uint64_t i = 7; i < 10u; ++i) gpush(i, 900'000u);
            ipc::skip_analyzer_history(gr, gc, gh);
            require(gh.empty() && gc.next_ord == 10u, "Clear drops the cached history immediately");
            require(ipc::read_analyzer_events_since(gr, gc, gh) == 0u && gh.empty(),
                    "pre-Clear events do not reappear before the worker processes Clear");
            ipc::clear_analyzer_events(gr);
            for (uint64_t i = 0; i < 12u; ++i) gpush(i, 5'000'000u);
            ipc::read_analyzer_events_since(gr, gc, gh);
            require(gh.size() == 12u && gh.front().time_ps == 5'000'000u,
                    "after Clear only the new acquisition is read, even past the old ordinal");
        }
    }

    // CodeRabbit #7: `= Value` on the analytic FCLK0 fires when the clock reaches the level.
    {
        using ipc::TriggerKind;
        require(demo_clock_next_edge(TriggerKind::value_eq, 2'000u, 0u) == std::optional<uint64_t>(5'000u),
                "= 0 armed at 2,000 ps fires at the 5,000 ps falling edge");
        require(demo_clock_next_edge(TriggerKind::value_eq, 2'000u, 1u) == std::optional<uint64_t>(2'001u),
                "= 1 armed while high fires at once");
        require(demo_clock_next_edge(TriggerKind::value_eq, 7'000u, 1u) == std::optional<uint64_t>(10'000u),
                "= 1 armed while low fires at the next rising edge");
        require(demo_clock_next_edge(TriggerKind::value_eq, 7'000u, 0u) == std::optional<uint64_t>(7'001u),
                "= 0 armed while low fires at once");
        require(!demo_clock_next_edge(TriggerKind::has_unknown_x, 0u).has_value() &&
                    !demo_clock_next_edge(TriggerKind::none, 0u).has_value(),
                "X / Z / Off never match a clean clock");
    }

    // CodeRabbit #2: a failing qualifier never reports a hit (worker evaluate_trigger semantics).
    {
        const ScopeLevel hi{1u, 0u, 0u};
        const ScopeLevel lo{0u, 0u, 0u};
        const ScopeLevel xx{1u, 1u, 0u};
        require(scope_qualifier_pass(false, 1u, 1u, false, lo), "disabled qualifier always passes");
        require(scope_qualifier_pass(true, 1u, 1u, true, hi), "qualifier high passes");
        require(!scope_qualifier_pass(true, 1u, 1u, true, lo), "qualifier low blocks the hit");
        require(!scope_qualifier_pass(true, 1u, 1u, false, hi), "qualifier without a value blocks the hit");
        require(!scope_qualifier_pass(true, 1u, 1u, true, xx), "qualifier with X blocks the hit");
    }

    // CodeRabbit #8: the exact first-sample instant (not the coarse pyramid column) clips drawing.
    {
        // 0..160,000 ps view, first sample at 90,000 ps: the merged 16-column level marks column
        // [80,000, 100,000) available, but nothing may be drawn left of 90,000 ps.
        const double u = view_fraction_at(90'000u, 0u, 160'000u);
        require(approx(static_cast<float>(u), 0.5625f, 1e-6f), "first sample clips at its exact fraction");
        require(view_fraction_at(0u, 100u, 200u) == 0.0 && view_fraction_at(500u, 100u, 200u) == 1.0,
                "fractions clamp to the view");
        // The old column mask would have started the plateau at the 80,000 ps column start.
        require(u > 80'000.0 / 160'000.0, "exact clip starts inside the straddling column, not at its start");
    }

    std::cout << "PASS bench3d.scope-truth\n";
}


void test_theme_contrast() {
    // Verify hex parser & WCAG 2.1 luminance sanity
    const ColorRgba black = ColorRgba::from_hex_string("#000000");
    const ColorRgba white = ColorRgba::from_hex_string("#FFFFFF");
    require(approx(relative_luminance(black), 0.0f, 1e-4f), "black luminance != 0");
    require(approx(relative_luminance(white), 1.0f, 1e-4f), "white luminance != 1");
    require(approx(contrast_ratio(black, white), 21.0f, 0.05f), "black/white contrast != 21");
    {
        const ColorRgba half = composite_over(ColorRgba{1.0f, 1.0f, 1.0f, 0.5f}, black);
        require(approx(half.r, 0.5f, 1e-4f) && approx(half.a, 1.0f, 1e-4f), "composite_over must blend straight alpha");
    }

    for (ThemeId id : {ThemeId::ObsidianStudio, ThemeId::PrecisionLab}) {
        const ThemeTokens& t = theme_tokens(id);
        const std::string tn = id == ThemeId::ObsidianStudio ? "dark: " : "light: ";
        require(t.id == id, "theme token id mismatch");

        // Translucent v2 state fills are always judged composited over the chrome they sit on.
        const ColorRgba hover_bg = composite_over(t.hover, t.chrome);
        const ColorRgba pressed_bg = composite_over(t.pressed, t.chrome);
        const ColorRgba selected_bg = composite_over(t.selected, t.chrome);

        // Body text (WCAG 1.4.3 AA 4.5:1; primary AAA 7:1).
        for (const ColorRgba& s : {t.chrome, t.raised, t.well, hover_bg, selected_bg}) {
            require(contrast_ratio(t.text_primary, s) >= 7.0f, tn + "text_primary failed 7:1");
        }
        // Secondary text + ghost icons: 4.5:1 on chrome and on their hover / pressed fill.
        require(contrast_ratio(t.text_secondary, t.chrome) >= 4.5f, tn + "text_secondary failed 4.5:1 on chrome");
        require(contrast_ratio(t.text_secondary, hover_bg) >= 4.5f, tn + "text_secondary/icons failed 4.5:1 on hover");
        require(contrast_ratio(t.text_secondary, pressed_bg) >= 4.5f, tn + "text_secondary/icons failed 4.5:1 on pressed");
        require(contrast_ratio(t.text_secondary, t.raised) >= 4.5f, tn + "text_secondary failed 4.5:1 on raised");
        // Tertiary legends / hints (11 px minimum) still meet 4.5:1 on chrome and floating cards.
        require(contrast_ratio(t.text_tertiary, t.chrome) >= 4.5f, tn + "text_tertiary failed 4.5:1 on chrome");

        // WCAG 1.4.11 non-text 3:1: the selected indicator (2 px text_primary underline / dot) and the
        // keyboard focus ring on chrome and on the 3D canvas.
        require(contrast_ratio(t.text_primary, t.chrome) >= 3.0f, tn + "selected indicator failed 3:1 on chrome");
        require(contrast_ratio(t.text_primary, selected_bg) >= 3.0f, tn + "selected indicator failed 3:1 on selected");
        require(contrast_ratio(t.focus, t.chrome) >= 3.0f, tn + "focus failed 3:1 on chrome");
        require(contrast_ratio(t.focus, t.raised) >= 3.0f, tn + "focus failed 3:1 on raised");
        require(contrast_ratio(t.focus, t.canvas_center) >= 3.0f, tn + "focus failed 3:1 on canvas centre");
        require(contrast_ratio(t.focus, t.canvas_edge) >= 3.0f, tn + "focus failed 3:1 on canvas edge");

        // The one filled control: Run.
        require(contrast_ratio(t.run_text, t.run_fill) >= 4.5f, tn + "run_text failed 4.5:1 on run_fill");
        require(contrast_ratio(t.run_fill, t.chrome) >= 3.0f, tn + "run_fill failed 3:1 against chrome");

        // Semantic status text (plain text, no chips) on chrome and floating cards.
        for (const ColorRgba& c : {t.live, t.signal, t.fault, t.warn}) {
            require(contrast_ratio(c, t.chrome) >= 4.5f, tn + "semantic accent failed 4.5:1 on chrome");
            require(contrast_ratio(c, t.raised) >= 3.0f, tn + "semantic accent failed 3:1 on raised");
        }

        // Legacy aliases still consumed by the deck / scope / video / inspector panels.
        require(contrast_ratio(t.text_on_live, t.accent_live) >= 4.5f, tn + "text_on_live failed 4.5:1");
        require(contrast_ratio(t.amber_tint_text, t.amber_tint) >= 4.5f, tn + "amber_tint_text failed 4.5:1");
        require(contrast_ratio(t.text_muted, t.surface1) >= 4.5f, tn + "text_muted failed 4.5:1 on surface1");
        require(t.accent_live == t.live, tn + "legacy accent_live must alias the v2 live token");

        // Deck slide switches: position is the state, so the actuator must separate from its
        // recess (and the engraved ridge from the actuator) by >= 3:1, hovered or not.
        require(contrast_ratio(t.switch_actuator, t.switch_recess) >= 3.0f, tn + "switch actuator failed 3:1 on its recess");
        require(contrast_ratio(t.switch_actuator, composite_over(t.hover, t.switch_recess)) >= 3.0f,
                tn + "switch actuator failed 3:1 on its hovered recess");
        require(contrast_ratio(t.switch_marker, t.switch_actuator) >= 3.0f, tn + "switch position ridge failed 3:1 on the actuator");
        require(contrast_ratio(t.focus_ring, t.surface1) >= 3.0f, tn + "focus_ring failed 3:1 on surface1");

        // Wells read as recessed below floating surfaces; floating surfaces lift off the chrome.
        require(relative_luminance(t.well) < relative_luminance(t.raised), tn + "well must be recessed below raised");
        require(contrast_ratio(t.raised, t.chrome) >= 1.05f, tn + "raised indistinguishable from chrome");
        require(t.hover.a > 0.0f && t.hover.a < t.pressed.a, tn + "pressed must be a stronger tonal fill than hover");
    }

    // gl_smoke dark-desk heuristic depends on a genuinely dark Obsidian cyclorama.
    const ThemeTokens& obs = theme_tokens(ThemeId::ObsidianStudio);
    for (const ColorRgba& c : {obs.cyclorama_edge, obs.cyclorama_center}) {
        require(c.r8() < 60u && c.g8() < 65u && c.b8() < 75u, "Obsidian cyclorama must stay dark for gl-smoke dark_desk_pixels");
    }

    require(lighting_rig_name(LightingRig::Studio) == "Studio", "Studio rig name mismatch");
    require(lighting_rig_name(LightingRig::KeyShot) == "KeyShot", "KeyShot rig name mismatch");
    require(lighting_rig_name(LightingRig::DarkLab) == "Low-Key", "DarkLab rig name must be Low-Key");

    std::cout << "PASS bench3d.theme-contrast\n";
}

void test_display_metrics() {
    auto near = [](float a, float b) { return std::abs(a - b) <= 1e-5f; };
    constexpr float kC = kComfortScale; // panel text is drawn larger than one window unit per point

    // Compile-time evaluation proves the policy stays constexpr / SDL-free.
    static_assert(kC >= 1.2f, "12 pt panel text must never fall back to magnifier size");
    static_assert(derive_display_metrics(2.0f, 2.0f, 1.0f, false).ui_scale == kC,
                  "Wayland 200% HPD must not double-scale");
    static_assert(derive_display_metrics(1.5f, 1.0f, 1.0f, false).ui_scale == 1.5f * kC,
                  "X11 150% must scale logical UI by 1.5");
    static_assert(derive_display_metrics(2.0f, 2.0f, 1.0f, true) == DisplayMetrics{1.0f, 1.0f, kC},
                  "deterministic capture must be 1x at the size a user sees");

    // Wayland 200% with HIGH_PIXEL_DENSITY: framebuffer already 2x, UI must not scale again.
    {
        const DisplayMetrics m = derive_display_metrics(2.0f, 2.0f, 1.0f, false);
        require(near(m.pixel_density, 2.0f) && near(m.display_scale, 2.0f), "Wayland 200%: pd/ds passthrough");
        require(near(m.ui_scale, kC), "Wayland 200%: no double scaling");
    }
    require(near(derive_display_metrics(1.5f, 1.5f, 1.0f, false).ui_scale, kC), "Wayland 150%: no double scaling");
    require(near(derive_display_metrics(1.5f, 1.0f, 1.0f, false).ui_scale, 1.5f * kC), "X11 150%: UI scales up");
    require(near(derive_display_metrics(1.0f, 1.0f, 1.0f, false).ui_scale, kC), "100%: comfort scale only");

    // The user's text size multiplies the content scale and is clamped to [0.75, 2.0].
    require(near(derive_display_metrics(1.0f, 1.0f, 1.2f, false).ui_scale, 1.2f * kC), "text size 120% must apply");
    require(near(derive_display_metrics(1.0f, 1.0f, 5.0f, false).ui_scale, 2.0f * kC), "text size must clamp to 200%");
    require(near(derive_display_metrics(1.0f, 1.0f, 0.10f, false).ui_scale, 0.75f * kC), "text size must clamp to 75%");
    // Final ui_scale is clamped to [0.75, 3.0].
    require(near(derive_display_metrics(2.0f, 1.0f, 2.0f, false).ui_scale, 3.0f), "ui_scale must clamp to 3.0");
    require(near(derive_display_metrics(4.0f, 1.0f, 1.0f, false).ui_scale, 3.0f), "ui_scale must clamp to 3.0 (ds=4)");
    require(near(derive_display_metrics(0.25f, 1.0f, 1.0f, false).ui_scale, 0.75f), "ui_scale must clamp to 0.75");

    // Invalid inputs fall back safely (<= 0, NaN, inf).
    {
        const DisplayMetrics m = derive_display_metrics(0.0f, 0.0f, 0.0f, false);
        require(near(m.pixel_density, 1.0f) && near(m.display_scale, 1.0f) && near(m.ui_scale, kC),
                "zero inputs must fall back to 1x");
    }
    {
        // Missing display scale inherits pixel density (never double-scale).
        const DisplayMetrics m = derive_display_metrics(-1.0f, 2.0f, -3.0f, false);
        require(near(m.pixel_density, 2.0f) && near(m.display_scale, 2.0f) && near(m.ui_scale, kC),
                "invalid display scale must inherit pixel density");
    }
    {
        const float nan = std::numeric_limits<float>::quiet_NaN();
        const float inf = std::numeric_limits<float>::infinity();
        const DisplayMetrics m = derive_display_metrics(nan, inf, nan, false);
        require(std::isfinite(m.ui_scale) && near(m.ui_scale, kC) && near(m.pixel_density, 1.0f),
                "NaN/inf inputs must fall back to 1x");
    }

    // Captures never depend on the host display, only on the requested text size.
    for (float ds : {0.0f, 1.0f, 1.5f, 2.0f, 3.0f}) {
        for (float pd : {0.0f, 1.0f, 2.0f}) {
            require(derive_display_metrics(ds, pd, 1.0f, true) == DisplayMetrics{1.0f, 1.0f, kC},
                    "deterministic output must ignore the host display");
        }
    }
    require(near(derive_display_metrics(1.0f, 1.0f, 1.5f, true).ui_scale, 1.5f * kC), "--text-size applies to captures");

    // Ctrl + / Ctrl - walk a clean 10 % grid, stop at the limits and return to exactly 100 %.
    require(near(step_user_zoom(1.0f, 1), 1.1f) && near(step_user_zoom(1.1f, -1), 1.0f), "one step is 10 %");
    require(near(step_user_zoom(kMaxUserZoom, 1), kMaxUserZoom) && near(step_user_zoom(kMinUserZoom, -1), kMinUserZoom),
            "text size stops at its limits");
    require(near(step_user_zoom(kMinUserZoom, 1), 0.8f) && near(step_user_zoom(0.8f, -1), kMinUserZoom) &&
                near(step_user_zoom(0.95f, -1), 0.9f),
            "a size between two steps goes to the next one without skipping it");
    require(near(step_user_zoom(std::numeric_limits<float>::quiet_NaN(), 0), 1.0f), "NaN text size recovers to 100 %");

    std::cout << "PASS bench3d.display-metrics\n";
}

void test_studio_settings() {
    // Round trip.
    StudioSettings s{};
    s.text_zoom = 1.3f;
    s.theme = ThemeId::PrecisionLab;
    s.rig = LightingRig::DarkLab;
    s.note_project("/work/a.xpr");
    s.note_project("/work/b dir/b.xpr.zip");
    require(parse_studio_settings(serialize_studio_settings(s)) == s, "settings must survive a round trip");
    require(s.recent_projects.front() == "/work/b dir/b.xpr.zip", "the newest project comes first");

    // Reopening moves a project to the front instead of listing it twice; the list is bounded.
    s.note_project("/work/a.xpr");
    require(s.recent_projects.size() == 2u && s.recent_projects.front() == "/work/a.xpr", "recents must be unique");
    for (int i = 0; i < 20; ++i) {
        s.note_project("/work/p" + std::to_string(i));
    }
    require(s.recent_projects.size() == kMaxRecentProjects && s.recent_projects.front() == "/work/p19", "recents are bounded");
    s.note_project("evil\ntheme=light");
    s.note_project("");
    require(s.recent_projects.front() == "/work/p19", "paths that cannot be stored on one line are ignored");

    // The file never outgrows what read_private_state_file() accepts.
    StudioSettings big{};
    for (int i = 0; i < 6; ++i) {
        big.note_project("/" + std::string(1500, 'x') + std::to_string(i));
    }
    require(serialize_studio_settings(big).size() <= kMaxSettingsBytes, "settings must stay below the reader's limit");
    StudioSettings mixed;
    mixed.note_project("/short");
    mixed.note_project("/" + std::string(kMaxRecentPathBytes - 1u, 'y'));
    mixed.note_project("/" + std::string(kMaxRecentPathBytes, 'z')); // cannot be stored: ignored
    require(mixed.recent_projects.size() == 2u, "a path that can never be stored is not remembered");
    require(parse_studio_settings(serialize_studio_settings(mixed)).recent_projects.size() == 2u,
            "a long path must not push out a short one that fits");

    // Damaged or foreign files fall back to defaults line by line.
    require(parse_studio_settings("") == StudioSettings{}, "empty file = defaults");
    const StudioSettings odd = parse_studio_settings("version=9\ntext=banana\ntheme=purple\nrig=7\nfuture=1\nrecent=\ntext=900\r\n");
    require(odd.text_zoom == kMaxUserZoom && odd.theme == ThemeId::ObsidianStudio && odd.rig == LightingRig::Studio &&
                odd.recent_projects.empty(),
            "bad values are ignored, out-of-range text sizes clamped");
    std::cout << "PASS bench3d.studio-settings\n";
}

void test_project_launcher() {
    namespace fs = std::filesystem;
    using namespace vzlab::bench3d_app;
    std::string tmpl = (fs::temp_directory_path() / "vzlab_bench3d_project_XXXXXX").string();
    require(::mkdtemp(tmpl.data()) != nullptr, "mkdtemp failed for the project launcher test");
    const fs::path root(tmpl);
    struct Cleanup {
        fs::path p;
        ~Cleanup() { std::error_code ec; fs::remove_all(p, ec); }
    } cleanup{root};
    const auto touch = [](const fs::path& p, const std::string& text = "x\n") {
        fs::create_directories(p.parent_path());
        std::ofstream(p) << text;
    };

    // ---- What was dropped? ----
    std::string why;
    touch(root / "viv" / "lab.xpr");
    touch(root / "viv" / "lab.srcs" / "top.vhd");
    auto src = classify_project(root / "viv", why);
    require(src && src->vivado && src->path == root / "viv" / "lab.xpr" && src->name == "lab", "folder with one .xpr");
    src = classify_project(root / "viv" / "lab.xpr", why);
    require(src && src->vivado && src->name == "lab", ".xpr file");
    touch(root / "two" / "a.xpr");
    touch(root / "two" / "b.xpr");
    require(!classify_project(root / "two", why) && why.find("2 Vivado projects") != std::string::npos, "ambiguous folder");
    touch(root / "rtl" / "counter.v");
    touch(root / "rtl" / "pins.xdc");
    src = classify_project(root / "rtl", why);
    require(src && !src->vivado && src->xdc == root / "rtl" / "pins.xdc" && src->name == "rtl", "HDL folder finds its .xdc");
    src = classify_project(root / "rtl" / "counter.v", why);
    require(src && src->path == root / "rtl" / "counter.v" && src->xdc.filename() == "pins.xdc" && src->name == "counter",
            "a single HDL file uses the .xdc next to it");
    src = classify_project(root / "rtl" / "pins.xdc", why);
    require(src && src->path == root / "rtl", "dropping the .xdc opens its folder");
    touch(root / "rtl" / "other.xdc");
    require(classify_project(root / "rtl", why)->xdc.empty(), "several .xdc files are never guessed");
    touch(root / "docs" / "notes.txt");
    require(!classify_project(root / "docs", why) && !why.empty(), "folder without HDL");
    require(!classify_project(root / "docs" / "notes.txt", why) && !why.empty(), "unrelated file");
    require(!classify_project(root / "missing", why) && !classify_project("", why), "missing path");

    require(project_display_name("/x/tz_lib.xpr.zip") == "tz_lib" && project_display_name("/x/my.rtl/") == "my.rtl" &&
                project_display_name("/x/top.SV") == "top",
            "display names drop project suffixes only");
    require(normalize_typed_path("  '/a b/c.v' \n") == fs::path("/a b/c.v") &&
                normalize_typed_path("file:///a%20b/c.v") == fs::path("/a b/c.v"),
            "typed paths: blanks, quotes and file:// URIs");

    // ---- Launcher output ----
    LauncherOutput out = parse_launcher_output("Virtual ZedBoard Lab\nVZLAB_PROGRESS tool\n");
    require(out.step == 0 && !out.failed && !out.connected, "first step");
    out = parse_launcher_output("VZLAB_PROGRESS verilator-ast\nVZLAB_PROGRESS verilator-cc\nVZLAB_PROGRESS cxx-");
    require(out.step == 2, "steps never go back, a partial last line is harmless");
    out = parse_launcher_output("Custom RTL (pl) cached: top=x\nOwned session connected. Closing this window\n");
    require(out.step == kProjectSteps - 1 && out.connected && !out.failed, "cached build connects");
    out = parse_launcher_output("Launch failed: [stage: ghdl-analyze] a.vhd:3:1: bad\n  detail\nSession ended: x\nmore\n");
    require(out.failed && out.failure == "[stage: ghdl-analyze] a.vhd:3:1: bad\n  detail", "failure text without the epilogue");
    ProjectProblem prob = explain_project_failure(out.failure);
    require(prob.headline == "The VHDL code has an error" && prob.details.starts_with("a.vhd:3:1"), "VHDL problem in words");
    require(explain_project_failure("[stage: tool] non-ccache C++20 compiler not found").hint.find("apt install g++") !=
                std::string::npos, "a missing compiler comes with the command that installs it");
    for (const char* f : {"", "[stage: tool] GHDL binary not found", "[stage: xdc-parse] p.xdc:4: bad", "[stage: cxx-link] x",
                          "[stage: vivado] Unsupported Xilinx/AMD IP or Block Design: clk_wiz", "GUI exited before first frame",
                          "[stage: ", "anything else"}) {
        prob = explain_project_failure(f);
        require(!prob.headline.empty() && !prob.hint.empty() && !prob.details.empty(), "every failure gets a full explanation");
    }

    const std::vector<std::string> args{"--top", "t", "--gpu", "amd", "--xdc", "/p.xdc", "--software"};
    require(machine_launch_args(args) == std::vector<std::string>{"--gpu", "amd", "--software"},
            "a new project keeps machine options, not the old design's");

    // ---- Real child process: a stand-in lab.py plays success, failure and a long build ----
    const fs::path lab = root / "repo" / "scripts" / "lab.py";
    touch(lab,
          "import os,sys,time\n"
          "mode=os.path.basename(sys.argv[sys.argv.index('--rtl')+1])\n"
          "assert os.environ['VZLAB_PROGRESS']=='1' and os.getsid(0)==os.getpid()\n"
          "print('VZLAB_PROGRESS verilator-cc',flush=True)\n"
          "if mode=='bad.v':print('Launch failed: [stage: verilator-ast] bad.v:1: oops');sys.exit(1)\n"
          "if mode=='good.v':print('Owned session connected. ok',flush=True);time.sleep(0.3);sys.exit(0)\n"
          "time.sleep(20)\n");
    fs::create_directories(root / "repo" / "build" / "p");
    require(find_lab_script(root / "repo" / "build" / "p") == lab, "lab.py is found from the build directory");
    require(find_lab_script(root / "docs").empty() || find_lab_script(root / "docs") != lab, "no unrelated lab.py");
    const auto run_to_end = [&](ProjectLauncher& l, const char* file) {
        touch(root / "repo" / file);
        const auto s = classify_project(root / "repo" / file, why);
        require(s && l.start(*s, lab, root / "repo" / "build" / "p", {}, 1u), "launcher must start");
        for (int i = 0; i < 500 && l.phase() == ProjectLauncher::Phase::Working; ++i) {
            (void)l.poll();
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    };
    {
        ProjectLauncher l;
        run_to_end(l, "bad.v");
        require(l.phase() == ProjectLauncher::Phase::Failed && l.problem().headline == "The design does not compile" &&
                    l.problem().details == "bad.v:1: oops",
                "a failed build reports the compiler's message");
        run_to_end(l, "good.v");
        require(l.phase() == ProjectLauncher::Phase::Ready && l.problem().headline.empty(), "a retry can succeed");
    }
    {
        ProjectLauncher l;
        touch(root / "repo" / "slow.v");
        const auto s = classify_project(root / "repo" / "slow.v", why);
        require(l.start(*s, lab, root, {}, 1u), "slow build must start");
        require(l.phase() == ProjectLauncher::Phase::Working, "slow build is running");
        const auto t0 = std::chrono::steady_clock::now();
        l.dismiss();
        require(l.phase() == ProjectLauncher::Phase::Idle &&
                    std::chrono::steady_clock::now() - t0 < std::chrono::milliseconds(500),
                "stopping a build never blocks the window");
        require(!l.start(*s, {}, root, {}, 1u) && l.phase() == ProjectLauncher::Phase::Failed, "missing lab.py is explained");
    }
    std::cout << "PASS bench3d.project-launcher\n";
}

void test_board_visual_ipc() {
    using namespace vzlab::ipc;

    // 1. Exact ABI layout & 12-LED channel order verification
    require(sizeof(OledVisualFrame) == 520u, "OledVisualFrame size mismatch");
    require(sizeof(PmodPinVisual) == 4u, "PmodPinVisual size mismatch");
    require(sizeof(PmodSsdVisualState) == 24u, "PmodSsdVisualState size mismatch");
    require(sizeof(PmodSsdCommand) == 16u, "PmodSsdCommand size mismatch");
    require(sizeof(BoardVisualState) == 1304u, "BoardVisualState size mismatch");
    require(sizeof(BoardVisualHeader) == 64u, "BoardVisualHeader size mismatch");
    require(offsetof(BoardVisualState, oled) == 88u, "BoardVisualState oled offset mismatch");
    require(offsetof(BoardVisualState, pmod_pins) == 1128u, "BoardVisualState pmod_pins offset mismatch");
    require(offsetof(BoardVisualState, pmod_ssd) == 1280u, "BoardVisualState pmod_ssd offset mismatch");
    require(static_cast<int>(kBoardLedLd0) == static_cast<int>(kEmissiveLd0) &&
            static_cast<int>(kBoardLedLd7) == static_cast<int>(kEmissiveLd7) &&
            static_cast<int>(kBoardLedPower) == static_cast<int>(kEmissivePower) &&
            static_cast<int>(kBoardLedDone) == static_cast<int>(kEmissiveDone) &&
            static_cast<int>(kBoardLedEthLink) == static_cast<int>(kEmissiveEthLink) &&
            static_cast<int>(kBoardLedEthAct) == static_cast<int>(kEmissiveEthAct),
            "12-LED channel order must match board_model.hpp EmissiveIdx");

    // 2. Shared creation + negative validation
    VisualMapping worker_vm;
    std::string err;
    constexpr uint32_t kGen = 0x12345678u;
    require(create_board_visual_shared(kGen, kBoardVisualRoleWorker, worker_vm, err),
            "create_board_visual_shared failed: " + err);
    require(bool(worker_vm) && worker_vm.bytes == sizeof(BoardVisualRegion), "worker VisualMapping invalid");

    {
        VisualMapping mapped;
        require(map_board_visual_fd(worker_vm.fd, kGen, kBoardVisualRoleWorker, mapped, err),
                "map_board_visual_fd failed on valid fd: " + err);
        require(bool(mapped) && mapped.fd != worker_vm.fd, "map_board_visual_fd must own a dup fd");
    }

    auto expect_map_fail = [&](int fd, uint32_t g, uint32_t role, std::string_view label) {
        VisualMapping bad;
        std::string e;
        require(!map_board_visual_fd(fd, g, role, bad, e), std::string("expected rejection: ") + std::string(label));
        require(!e.empty(), std::string("expected non-empty error string: ") + std::string(label));
        require(!bool(bad), "failed map_board_visual_fd must leave VisualMapping empty");
    };

    expect_map_fail(-1, kGen, kBoardVisualRoleWorker, "invalid fd");
    expect_map_fail(worker_vm.fd, 0u, kBoardVisualRoleWorker, "zero generation");
    expect_map_fail(worker_vm.fd, kGen + 1u, kBoardVisualRoleWorker, "wrong generation");
    expect_map_fail(worker_vm.fd, kGen, kBoardVisualRoleClient, "wrong role");

    const BoardVisualHeader saved_hdr = worker_vm.region->header;
    worker_vm.region->header.magic_value = 0ULL;
    expect_map_fail(worker_vm.fd, kGen, kBoardVisualRoleWorker, "bad magic");
    worker_vm.region->header = saved_hdr;

    worker_vm.region->header.visual_version = 12u;
    expect_map_fail(worker_vm.fd, kGen, kBoardVisualRoleWorker, "wrong version");
    worker_vm.region->header = saved_hdr;

    worker_vm.region->header.slot_count = 2u;
    expect_map_fail(worker_vm.fd, kGen, kBoardVisualRoleWorker, "wrong slot_count");
    worker_vm.region->header = saved_hdr;

    worker_vm.region->header.state_bytes = 1296u;
    expect_map_fail(worker_vm.fd, kGen, kBoardVisualRoleWorker, "wrong state_bytes");
    worker_vm.region->header = saved_hdr;

    // Unsealed memfd must be rejected
    {
        Fd unsealed(memfd_create("vzlab_unsealed_test", MFD_CLOEXEC | MFD_ALLOW_SEALING));
        require(bool(unsealed) && ftruncate(unsealed.value, static_cast<off_t>(sizeof(BoardVisualRegion))) == 0,
                "failed to create unsealed memfd fixture");
        expect_map_fail(unsealed.value, kGen, kBoardVisualRoleWorker, "unsealed memfd");
    }
    // Truncated sealed memfd must be rejected
    {
        Fd trunc(memfd_create("vzlab_trunc_test", MFD_CLOEXEC | MFD_ALLOW_SEALING));
        require(bool(trunc) &&
                ftruncate(trunc.value, static_cast<off_t>(sizeof(BoardVisualRegion) - 64u)) == 0 &&
                fcntl(trunc.value, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) == 0,
                "failed to create truncated memfd fixture");
        expect_map_fail(trunc.value, kGen, kBoardVisualRoleWorker, "truncated memfd");
    }
    // Oversized sealed memfd must be rejected
    {
        Fd over(memfd_create("vzlab_over_test", MFD_CLOEXEC | MFD_ALLOW_SEALING));
        require(bool(over) &&
                ftruncate(over.value, static_cast<off_t>(sizeof(BoardVisualRegion) + 64u)) == 0 &&
                fcntl(over.value, F_ADD_SEALS, F_SEAL_GROW | F_SEAL_SHRINK | F_SEAL_SEAL) == 0,
                "failed to create oversized memfd fixture");
        expect_map_fail(over.value, kGen, kBoardVisualRoleWorker, "oversized memfd");
    }

    // 3. Payload equality & epoch stability
    BoardVisualState st{};
    require(!read_board_visual(*worker_vm.region, st), "empty region must not return a state");

    st.generation = kGen;
    st.mode = 0u;
    st.flags = kVisualFlagValid | kVisualFlagPwmActive | kVisualFlagPhyValid;
    st.sim_time_ps = 1000u;
    st.sim_cycles = 10u;
    st.led_duty_q16[0] = 32768u;
    st.phy_link_up = 1u;
    st.phy_speed_code = 2u;
    require(publish_board_visual(*worker_vm.region, st, false), "first publish must succeed");
    require(worker_vm.region->published_epoch.load(std::memory_order_acquire) == 1u, "first epoch must be 1");

    // Identical payload with advancing time/cycles must NOT bump epoch when force=false
    st.sim_time_ps = 500000u;
    st.sim_cycles = 5000u;
    require(!publish_board_visual(*worker_vm.region, st, false), "unchanged payload must not bump epoch");
    require(worker_vm.region->published_epoch.load(std::memory_order_acquire) == 1u, "epoch must stay 1");

    // force=true must bump epoch
    require(publish_board_visual(*worker_vm.region, st, true), "force publish must bump epoch");
    require(worker_vm.region->published_epoch.load(std::memory_order_acquire) == 2u, "forced epoch must be 2");

    // Changing visual payload must bump epoch
    st.led_duty_q16[3] = 65535u;
    require(publish_board_visual(*worker_vm.region, st, false), "LED duty change must bump epoch");
    require(worker_vm.region->published_epoch.load(std::memory_order_acquire) == 3u, "epoch must be 3");

    st.phy_tx_frames = 42u;
    require(publish_board_visual(*worker_vm.region, st, false), "PHY frame change must bump epoch");
    require(worker_vm.region->published_epoch.load(std::memory_order_acquire) == 4u, "epoch must be 4");

    st.oled[0].frame_seq = 1u;
    st.oled[0].gddram[17] = 0xAAu;
    require(publish_board_visual(*worker_vm.region, st, false), "OLED pixel change must bump epoch");
    require(worker_vm.region->published_epoch.load(std::memory_order_acquire) == 5u, "epoch must be 5");

    BoardVisualState read_back{};
    require(read_board_visual(*worker_vm.region, read_back), "read_board_visual failed");
    require(read_back.epoch == 5u && read_back.led_duty_q16[3] == 65535u &&
            read_back.phy_tx_frames == 42u && read_back.oled[0].gddram[17] == 0xAAu,
            "read_board_visual payload mismatch");

    // Default-zero generation normalization before payload equality check
    {
        VisualMapping zero_gen_vm;
        require(create_board_visual_shared(kGen, kBoardVisualRoleWorker, zero_gen_vm, err),
                "zero-gen visual region creation failed: " + err);
        BoardVisualState zst{};
        zst.generation = 0u;
        zst.flags = kVisualFlagValid | kVisualFlagPwmActive;
        zst.led_duty_q16[1] = 16384u;
        require(publish_board_visual(*zero_gen_vm.region, zst, false),
                "initial publish with default-zero generation must succeed");
        require(zero_gen_vm.region->published_epoch.load(std::memory_order_acquire) == 1u,
                "initial default-zero generation epoch must be 1");
        zst.sim_time_ps = 123456u;
        zst.sim_cycles = 12u;
        require(!publish_board_visual(*zero_gen_vm.region, zst, false),
                "second identical publish with generation==0 must not spuriously bump epoch");
        require(zero_gen_vm.region->published_epoch.load(std::memory_order_acquire) == 1u,
                "default-zero generation idempotence must keep epoch at 1");
        BoardVisualState zread{};
        require(read_board_visual(*zero_gen_vm.region, zread) && zread.generation == kGen && zread.epoch == 1u,
                "default-zero generation readback mismatch");

        // Premature slot publication guard: slot payload with epoch > published_epoch must be rejected
        BoardVisualState premature = zread;
        premature.epoch = 2u;
        premature.led_duty_q16[1] = 49151u;
        uint64_t words[kBoardVisualStateWords]{};
        std::memcpy(words, &premature, sizeof(BoardVisualState));
        auto& slot0 = zero_gen_vm.region->slots[0];
        const uint64_t cur_seq = slot0.seq.load(std::memory_order_relaxed);
        slot0.seq.store((cur_seq + 1u) | 1ULL, std::memory_order_release);
        for (std::size_t i = 0u; i < kBoardVisualStateWords; ++i) {
            slot0.words[i].store(words[i], std::memory_order_relaxed);
        }
        slot0.seq.store(((cur_seq + 1u) | 1ULL) + 1u, std::memory_order_release);
        BoardVisualState rej{};
        require(!read_board_visual(*zero_gen_vm.region, rej),
                "read_board_visual must reject slot whose epoch exceeds published_epoch");
        zero_gen_vm.region->published_epoch.store(2u, std::memory_order_release);
        require(read_board_visual(*zero_gen_vm.region, rej) && rej.epoch == 2u && rej.led_duty_q16[1] == 49151u,
                "read_board_visual must accept slot once published_epoch catches up");
    }

    // 4. SOCK_SEQPACKET SCM_RIGHTS attach handshake (success + error rejection)
    {
        int socks[2]{-1, -1};
        require(::socketpair(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC | SOCK_NONBLOCK, 0, socks) == 0,
                "socketpair failed for attach handshake test");
        Fd server_sock(socks[0]), client_sock(socks[1]);

        VisualMapping server_client_vm;
        require(create_board_visual_shared(kGen, kBoardVisualRoleClient, server_client_vm, err),
                "create client visual region failed: " + err);
        require(publish_board_visual(*server_client_vm.region, read_back, true), "seed client visual region failed");

        std::thread server_thr([&]() {
            pollfd p{server_sock.value, POLLIN, 0};
            if (poll(&p, 1, 2000) <= 0) return;
            BoardVisualAttachRequest req{};
            if (recv(server_sock.value, &req, sizeof(req), 0) != static_cast<ssize_t>(sizeof(req))) return;
            BoardVisualAttachReply rep{};
            rep.magic_value = kBoardVisualAttachMagic;
            rep.visual_version = kBoardVisualVersion;
            rep.generation = kGen;
            rep.status = (req.generation == kGen && req.visual_version == kBoardVisualVersion) ? 0u : 22u;
            std::string serr;
            send_board_visual_attach_reply(server_sock.value, rep, rep.status == 0u ? server_client_vm.fd : -1, serr);

            // Second request: expect stale generation rejection
            if (poll(&p, 1, 2000) <= 0) return;
            if (recv(server_sock.value, &req, sizeof(req), 0) != static_cast<ssize_t>(sizeof(req))) return;
            rep.status = 116u;
            send_board_visual_attach_reply(server_sock.value, rep, -1, serr);
        });
        struct ServerThreadGuard {
            Fd& client;
            std::thread& thr;
            ~ServerThreadGuard() {
                client = Fd{};
                if (thr.joinable()) {
                    thr.join();
                }
            }
        } server_guard{client_sock, server_thr};

        VisualMapping attached;
        require(request_board_visual_shared(client_sock.value, kGen, attached, 2000, err),
                "request_board_visual_shared failed: " + err);
        BoardVisualState attached_st{};
        require(read_board_visual(*attached.region, attached_st) && attached_st.phy_tx_frames == 42u,
                "attached visual mapping did not observe seeded state");

        VisualMapping rejected;
        require(!request_board_visual_shared(client_sock.value, kGen + 99u, rejected, 2000, err) &&
                err.find("status 116") != std::string::npos,
                "stale generation attach must be rejected with status 116: " + err);
    }

    // 5. PwmDutyAccumulator accuracy & overflow safety (huge dt_ps under UBSan)
    {
        PwmDutyAccumulator acc;
        // 4 equal slices: ch0=0%, ch1=25%, ch2=50%, ch3=75%, ch4=100%
        acc.accumulate(1000u, static_cast<uint16_t>((1u << 1u) | (1u << 2u) | (1u << 3u) | (1u << 4u)));
        acc.accumulate(1000u, static_cast<uint16_t>((1u << 2u) | (1u << 3u) | (1u << 4u)));
        acc.accumulate(1000u, static_cast<uint16_t>((1u << 3u) | (1u << 4u)));
        acc.accumulate(1000u, static_cast<uint16_t>(1u << 4u));
        const auto d = acc.compute_duty_q16();
        auto near_u16 = [](uint16_t actual, uint16_t expected) -> bool {
            const int diff = static_cast<int>(actual) - static_cast<int>(expected);
            return diff >= -1 && diff <= 1;
        };
        require(d[0] == 0u, "PWM 0% mismatch");
        require(near_u16(d[1], 16384u), "PWM 25% mismatch");
        require(near_u16(d[2], 32768u), "PWM 50% mismatch");
        require(near_u16(d[3], 49151u), "PWM 75% mismatch");
        require(d[4] == 65535u, "PWM 100% mismatch");

        // Huge dt_ps = 2^52 ps per slice (4 * 2^52 = 2^54 ps) — must not overflow uint64_t under UBSan
        acc.reset();
        constexpr uint64_t kHugeDt = (1ULL << 52u);
        acc.accumulate(kHugeDt, static_cast<uint16_t>((1u << 1u) | (1u << 2u) | (1u << 3u) | (1u << 4u)));
        acc.accumulate(kHugeDt, static_cast<uint16_t>((1u << 2u) | (1u << 3u) | (1u << 4u)));
        acc.accumulate(kHugeDt, static_cast<uint16_t>((1u << 3u) | (1u << 4u)));
        acc.accumulate(kHugeDt, static_cast<uint16_t>(1u << 4u));
        const auto huge_d = acc.compute_duty_q16();
        require(huge_d[0] == 0u, "huge PWM 0% mismatch");
        require(near_u16(huge_d[1], 16384u), "huge PWM 25% mismatch");
        require(near_u16(huge_d[2], 32768u), "huge PWM 50% mismatch");
        require(near_u16(huge_d[3], 49151u), "huge PWM 75% mismatch");
        require(huge_d[4] == 65535u, "huge PWM 100% mismatch");

        // Extreme near-UINT64_MAX accumulation guard (4 samples = 50% and 5 samples = exact 40%)
        acc.reset();
        acc.accumulate(1ULL << 62u, static_cast<uint16_t>(1u << 5u));
        acc.accumulate(1ULL << 62u, 0u);
        acc.accumulate(1ULL << 62u, static_cast<uint16_t>(1u << 5u));
        acc.accumulate(1ULL << 62u, 0u);
        const auto ext_d = acc.compute_duty_q16();
        require(near_u16(ext_d[5], 32768u), "extreme uint64 wrap-safe PWM 50% mismatch");

        acc.reset();
        acc.accumulate(1ULL << 62u, static_cast<uint16_t>(1u << 6u));
        acc.accumulate(1ULL << 62u, 0u);
        acc.accumulate(1ULL << 62u, static_cast<uint16_t>(1u << 6u));
        acc.accumulate(1ULL << 62u, 0u);
        acc.accumulate(1ULL << 62u, 0u);
        const auto ext5_d = acc.compute_duty_q16();
        require(near_u16(ext5_d[6], 26214u),
                "5-sample 2^62 ps [HIGH,LOW,HIGH,LOW,LOW] must produce exact 40% (26214), got=" +
                std::to_string(ext5_d[6]));

        // Mid-window pulse that transitions LOW -> HIGH -> LOW before window end (final level is LOW)
        acc.reset();
        acc.accumulate(2500u, 0u);
        acc.accumulate(5000u, static_cast<uint16_t>(1u << 0u));
        acc.accumulate(2500u, 0u);
        const auto pulse_d = acc.consume_window_q16(0u);
        require(near_u16(pulse_d[0], 32768u), "mid-window pulse ending LOW must produce ~50% duty, not 0%");
    }

    // 6. render_worker_disp1_oled diff-based frame_seq & SSD1306 bitmap checks
    {
        OledVisualFrame oled{};
        Disp1StatusInput in{};
        in.mode = 0u;
        in.state = 2u;
        in.cycles = 12345u;
        in.switches = 0xA5u;
        in.leds = 0x5Au;
        in.buttons = 0x15u;
        in.phy_link_up = 1u;
        in.phy_speed_code = 2u;
        in.led_duty_q16 = {0u, 16384u, 32768u, 49151u, 65535u, 8192u, 24576u, 57344u};

        require(render_worker_disp1_oled(oled, in), "initial OLED render must return true");
        require(oled.frame_seq == 1u && oled.display_on == 1u, "initial OLED frame_seq must be 1");
        for (uint32_t page = 0u; page < 4u; ++page) {
            bool any_lit = false;
            for (std::size_t x = 0u; x < 128u; ++x) {
                if (oled.gddram[page * 128u + x] != 0u) {
                    any_lit = true;
                    break;
                }
            }
            require(any_lit, "expected non-zero OLED pixels on every page");
        }
        const auto first_pixels = oled.gddram;
        require(!render_worker_disp1_oled(oled, in), "unchanged OLED render must return false");
        require(oled.frame_seq == 1u, "unchanged OLED render must not bump frame_seq");

        in.switches = 0xFFu;
        in.phy_link_up = 0u;
        require(render_worker_disp1_oled(oled, in), "changed OLED render must return true");
        require(oled.frame_seq == 2u, "changed OLED render must bump frame_seq to 2");
        require(oled.gddram != first_pixels, "changed OLED render must update gddram pixels");
    }

    // 7. Multi-threaded seqlock stress test (1 writer + 2 readers)
    {
        VisualMapping stress_vm;
        require(create_board_visual_shared(kGen, kBoardVisualRoleWorker, stress_vm, err),
                "stress visual region creation failed: " + err);
        std::atomic<bool> writer_done{false};
        std::atomic<bool> failed{false};
        std::atomic<uint64_t> total_reads{0u};

        constexpr uint32_t kIterations = 20000u;
        std::thread writer([&]() {
            BoardVisualState ws{};
            ws.generation = kGen;
            ws.flags = kVisualFlagValid | kVisualFlagPwmActive | kVisualFlagPhyValid | kVisualFlagOled0Valid | kVisualFlagPmodValid;
            for (uint32_t iter = 1u; iter <= kIterations; ++iter) {
                ws.sim_cycles = iter;
                ws.sim_time_ps = static_cast<uint64_t>(iter) * 10000ULL;
                const uint16_t tag16 = static_cast<uint16_t>(iter & 0xFFFFu);
                for (uint32_t c = 0u; c < kBoardLedCount; ++c) {
                    ws.led_duty_q16[c] = static_cast<uint16_t>(tag16 ^ static_cast<uint16_t>(c * 0x1111u));
                }
                ws.phy_tx_frames = static_cast<uint64_t>(iter) * 3ULL + 7ULL;
                ws.phy_rx_frames = static_cast<uint64_t>(iter) * 5ULL + 11ULL;
                ws.oled[0].frame_seq = iter;
                ws.oled[0].gddram[0] = static_cast<uint8_t>(iter & 0xFFu);
                ws.oled[0].gddram[511] = static_cast<uint8_t>((iter >> 8u) & 0xFFu);
                ws.pmod_pins[0].activity_q8 = static_cast<uint8_t>(iter & 0xFFu);
                ws.pmod_pins[31].activity_q8 = static_cast<uint8_t>((iter >> 8u) & 0xFFu);
                publish_board_visual(*stress_vm.region, ws, true);
            }
            writer_done.store(true, std::memory_order_release);
        });

        auto reader_fn = [&]() {
            uint64_t last_epoch = 0u;
            uint64_t local_reads = 0u;
            uint32_t post_done_fail_streak = 0u;
            BoardVisualState rs{};
            while (!writer_done.load(std::memory_order_acquire) || local_reads < 10u) {
                if (read_board_visual(*stress_vm.region, rs)) {
                    post_done_fail_streak = 0u;
                    if (rs.epoch < last_epoch || rs.generation != kGen) {
                        failed.store(true, std::memory_order_relaxed);
                        return;
                    }
                    last_epoch = rs.epoch;
                    const uint32_t iter = static_cast<uint32_t>(rs.sim_cycles);
                    const uint16_t tag16 = static_cast<uint16_t>(iter & 0xFFFFu);
                    bool consistent =
                        rs.sim_time_ps == static_cast<uint64_t>(iter) * 10000ULL &&
                        rs.phy_tx_frames == static_cast<uint64_t>(iter) * 3ULL + 7ULL &&
                        rs.phy_rx_frames == static_cast<uint64_t>(iter) * 5ULL + 11ULL &&
                        rs.oled[0].frame_seq == iter &&
                        rs.oled[0].gddram[0] == static_cast<uint8_t>(iter & 0xFFu) &&
                        rs.oled[0].gddram[511] == static_cast<uint8_t>((iter >> 8u) & 0xFFu) &&
                        rs.pmod_pins[0].activity_q8 == static_cast<uint8_t>(iter & 0xFFu) &&
                        rs.pmod_pins[31].activity_q8 == static_cast<uint8_t>((iter >> 8u) & 0xFFu);
                    for (uint32_t c = 0u; consistent && c < kBoardLedCount; ++c) {
                        if (rs.led_duty_q16[c] != static_cast<uint16_t>(tag16 ^ static_cast<uint16_t>(c * 0x1111u))) {
                            consistent = false;
                        }
                    }
                    if (!consistent) {
                        failed.store(true, std::memory_order_relaxed);
                        return;
                    }
                    ++local_reads;
                } else if (writer_done.load(std::memory_order_acquire)) {
                    if (++post_done_fail_streak > 64u) {
                        failed.store(true, std::memory_order_relaxed);
                        return;
                    }
                }
            }
            total_reads.fetch_add(local_reads, std::memory_order_relaxed);
        };

        std::thread r1(reader_fn);
        std::thread r2(reader_fn);
        writer.join();
        r1.join();
        r2.join();

        require(!failed.load(std::memory_order_acquire), "seqlock stress test detected torn or non-monotonic read");
        require(total_reads.load(std::memory_order_acquire) >= 20u, "seqlock readers did not complete expected reads");
        BoardVisualState final_st{};
        require(read_board_visual(*stress_vm.region, final_st) && final_st.epoch == kIterations,
                "final stress epoch mismatch");
    }

    // 8. VerifiedControlClient IPC v11 fallback tests:
    //    (a) older pre-M2 v11-only supervisor that drops connection on non-272-byte packet
    //    (b) v12 supervisor that cleanly rejects visual attach while keeping v11 socket alive
    {
        auto run_v11_fallback_case = [&](bool pre_m2_drop) {
            std::string tmpl = (std::filesystem::temp_directory_path() /
                ("vzlab_v11fb_" + std::to_string(::getpid()) + (pre_m2_drop ? "_drop_" : "_rej_") + "XXXXXX")).string();
            char* created = ::mkdtemp(tmpl.data());
            require(created != nullptr, "mkdtemp failed for v11 fallback test");
            const std::filesystem::path dir(created);
            struct DirCleanup {
                std::filesystem::path p;
                ~DirCleanup() {
                    std::error_code ec;
                    std::filesystem::remove_all(p, ec);
                }
            } cleanup{dir};
            const auto sock_path = dir / "ctl.sock";
            Fd listener = vzlab::ipc::listen(sock_path);

            constexpr uint64_t kFullGen = 0x1122334455667788ULL;
            std::atomic<int> accept_count{0};
            std::atomic<bool> status_handled{false};
            std::atomic<bool> client_done{false};

            std::thread mock_sup([&]() {
                const int expected_accepts = pre_m2_drop ? 2 : 1;
                for (int conn_idx = 0; conn_idx < expected_accepts; ++conn_idx) {
                    pollfd lp{listener.value, POLLIN, 0};
                    if (::poll(&lp, 1, 3000) <= 0) {
                        return;
                    }
                    Fd peer(::accept4(listener.value, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
                    if (!peer) {
                        return;
                    }
                    accept_count.fetch_add(1, std::memory_order_relaxed);
                    Shared peer_shared = create_shared(kFullGen, 2u);
                    Snapshot snap{};
                    snap.generation = kFullGen;
                    snap.serial = 1u;
                    snap.boundary = 1u;
                    snap.state = State::paused;
                    constexpr unsigned kPlWidths[signal_count]{
                        1, 1, 8, 1, 1, 1, 1, 8, 8, 8, 1, 1, 1, 8, 1, 1, 8, 5, 8, 7, 7};
                    for (std::size_t n = 0u; n < signal_count; ++n) {
                        snap.signals[n].width = kPlWidths[n];
                    }
                    publish(peer_shared.region(), snap);

                    Message hello{};
                    hello.kind = Kind::hello;
                    hello.generation = kFullGen;
                    if (!vzlab::ipc::send(peer.value, hello, {peer_shared.memory.value, peer_shared.notify.value})) {
                        return;
                    }
                    notify(peer_shared.notify.value);

                    for (;;) {
                        pollfd pp{peer.value, POLLIN, 0};
                        const int pr = ::poll(&pp, 1, 3000);
                        if (pr <= 0 || (pp.revents & (POLLERR | POLLHUP)) != 0) {
                            break;
                        }
                        if (pre_m2_drop && conn_idx == 0) {
                            // Simulate pre-M2 supervisor calling ipc::receive() which rejects any
                            // packet != sizeof(Message) and closes the peer socket.
                            char buf[sizeof(Message)]{};
                            const ssize_t n = ::recv(peer.value, buf, sizeof(buf), MSG_DONTWAIT);
                            if (n != static_cast<ssize_t>(sizeof(Message))) {
                                store(peer_shared.region().alive, 0u);
                                break; // drop socket
                            }
                        } else {
                            BoardVisualAttachRequest peek{};
                            const ssize_t peek_n = ::recv(peer.value, &peek, sizeof(peek), MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT);
                            if (peek_n == static_cast<ssize_t>(sizeof(BoardVisualAttachRequest)) &&
                                peek.magic_value == kBoardVisualAttachMagic) {
                                BoardVisualAttachRequest req{};
                                (void)::recv(peer.value, &req, sizeof(req), MSG_DONTWAIT);
                                BoardVisualAttachReply rep{};
                                rep.magic_value = kBoardVisualAttachMagic;
                                rep.visual_version = kBoardVisualVersion;
                                rep.generation = visual_generation_tag(kFullGen);
                                rep.status = static_cast<uint32_t>(-Status::invalid);
                                std::string serr;
                                (void)send_board_visual_attach_reply(peer.value, rep, -1, serr);
                                continue;
                            }
                        }

                        Message req{};
                        if (!vzlab::ipc::receive(peer.value, req)) {
                            continue;
                        }
                        if (req.op == Op::status) {
                            Message rep = req;
                            rep.kind = Kind::completed;
                            rep.status = Status::ok;
                            rep.generation = kFullGen;
                            rep.value = 1u;
                            rep.boundary = 1u;
                            (void)vzlab::ipc::send(peer.value, rep);
                            status_handled.store(true, std::memory_order_release);
                            // Keep the peer socket open until the client finishes reading the reply
                            // and closes its end (bounded wait to guarantee deterministic exit).
                            const auto close_deadline =
                                std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
                            while (!client_done.load(std::memory_order_acquire) &&
                                   std::chrono::steady_clock::now() < close_deadline) {
                                pollfd wp{peer.value, POLLIN, 0};
                                const int wr = ::poll(&wp, 1, 25);
                                if (wr > 0) {
                                    if ((wp.revents & (POLLHUP | POLLERR)) != 0) {
                                        break;
                                    }
                                    if ((wp.revents & POLLIN) != 0) {
                                        char tmp = 0;
                                        const ssize_t rn = ::recv(peer.value, &tmp, 1, MSG_PEEK | MSG_DONTWAIT);
                                        if (rn == 0 || (rn < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                                            break;
                                        }
                                    }
                                }
                            }
                            break;
                        }
                    }
                }
            });
            struct JoinGuard {
                std::atomic<bool>& done;
                std::thread& t;
                ~JoinGuard() {
                    done.store(true, std::memory_order_release);
                    if (t.joinable()) {
                        t.join();
                    }
                }
            } join_guard{client_done, mock_sup};

            VerifiedControlClient client(sock_path);
            require(!client.visual_attached(),
                    pre_m2_drop ? "pre-M2 fallback client must have visual_attached()==false"
                                : "v12 rejection client must have visual_attached()==false");
            Snapshot snap{};
            require(client.snapshot(snap) && snap.boundary == 1u && snap.serial == 1u,
                    "v11 fallback client must receive initial snapshot");

            Message status_req{};
            status_req.kind = Kind::request;
            status_req.op = Op::status;
            status_req.request_id = 77u;
            require(client.send(status_req), "v11 fallback client failed to send Op::status");

            bool got_reply = false;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
            while (std::chrono::steady_clock::now() < deadline && !got_reply) {
                pollfd cp{client.socket_fd(), POLLIN, 0};
                if (::poll(&cp, 1, 25) > 0) {
                    for (const auto& msg : client.receive()) {
                        if (msg.request_id == 77u && msg.kind == Kind::completed && msg.status == Status::ok) {
                            got_reply = true;
                            break;
                        }
                    }
                }
            }
            require(got_reply, "v11 fallback client did not receive Op::status completion");
            client_done.store(true, std::memory_order_release);
            client.close();
            mock_sup.join();

            require(status_handled.load(std::memory_order_acquire), "mock supervisor did not handle Op::status");
            const int expected_accepts = pre_m2_drop ? 2 : 1;
            require(accept_count.load(std::memory_order_relaxed) == expected_accepts,
                    "unexpected accept_count for v11 fallback case: got=" +
                    std::to_string(accept_count.load(std::memory_order_relaxed)) +
                    " expected=" + std::to_string(expected_accepts));
        };

        run_v11_fallback_case(true);
        run_v11_fallback_case(false);
    }

    // 7. Regression tests for GemNonTapTxCounter (non-TAP GEM0 TXSR counting)
    {
        // Case 1: Multi-tick TGO=1 ending in COMP=1 counts exactly once
        {
            GemNonTapTxCounter ctr{};
            uint64_t count = 0u;
            count += ctr.sample(true, false) ? 1u : 0u;
            count += ctr.sample(true, false) ? 1u : 0u;
            count += ctr.sample(false, true) ? 1u : 0u;
            require(count == 1u,
                    "GemNonTapTxCounter multi-tick TGO=1 -> COMP=1 must count 1, got=" +
                    std::to_string(count));
        }

        // Case 2: Pre-set COMP=1 when TGO rises, W1C clear mid-burst, then completion COMP=1 -> increment 1 (not 2)
        {
            GemNonTapTxCounter ctr{};
            (void)ctr.sample(false, true);
            uint64_t burst_inc = 0u;
            burst_inc += ctr.sample(true, true) ? 1u : 0u;
            burst_inc += ctr.sample(true, false) ? 1u : 0u;
            burst_inc += ctr.sample(false, true) ? 1u : 0u;
            require(burst_inc == 1u,
                    "GemNonTapTxCounter W1C clear mid-burst with pre-set COMP must increment 1, got=" +
                    std::to_string(burst_inc));
        }

        // Case 3: Sub-tick burst ((0,0) -> (0,1)) -> count 1
        {
            GemNonTapTxCounter ctr{};
            uint64_t count = 0u;
            count += ctr.sample(false, false) ? 1u : 0u;
            count += ctr.sample(false, true) ? 1u : 0u;
            require(count == 1u,
                    "GemNonTapTxCounter sub-tick burst must count 1, got=" +
                    std::to_string(count));
        }

        // Case 4: Steady COMP=1 ((0,1) -> (0,1)) -> count 0
        {
            GemNonTapTxCounter ctr{};
            (void)ctr.sample(false, true);
            uint64_t steady_inc = 0u;
            steady_inc += ctr.sample(false, true) ? 1u : 0u;
            steady_inc += ctr.sample(false, true) ? 1u : 0u;
            require(steady_inc == 0u,
                    "GemNonTapTxCounter steady COMP=1 must increment 0, got=" +
                    std::to_string(steady_inc));
        }
    }

    // 8. PmodPinVisual enum constants and PmodPinActivityTracker behavior
    {
        static_assert(PmodPinDir::kHiZ == 0u && PmodPinDir::kOutput == 1u &&
                      PmodPinDir::kOpenDrain == 2u && PmodPinDir::kConflict == 3u);
        static_assert(PmodPinLevel::kLow == 0u && PmodPinLevel::kHigh == 1u &&
                      PmodPinLevel::kX == 2u && PmodPinLevel::kZ == 3u);
        static_assert(PmodPinFault::kNone == 0u && PmodPinFault::kStuck0 == 1u &&
                      PmodPinFault::kStuck1 == 2u && PmodPinFault::kOpen == 3u &&
                      PmodPinFault::kStuckX == 4u);

        PmodPinActivityTracker tracker{};
        std::array<PmodPinVisual, kPmodPinCount> pins{};
        for (auto& p : pins) {
            p.direction = PmodPinDir::kHiZ;
            p.level = PmodPinLevel::kZ;
            p.fault = PmodPinFault::kNone;
        }
        pins[0].direction = PmodPinDir::kOutput;
        pins[0].level = PmodPinLevel::kLow;

        // First sample initializes baseline with activity_q8 == 0
        tracker.update(pins, false);
        require(pins[0].activity_q8 == 0u && pins[24].activity_q8 == 0u,
                "initial PmodPinActivityTracker sample must yield 0 activity");

        // Level change spikes activity_q8 to 255
        pins[0].level = PmodPinLevel::kHigh;
        tracker.update(pins, true);
        require(pins[0].activity_q8 == 255u && pins[24].activity_q8 == 0u,
                "level change must spike activity_q8 to 255");

        // Paused status poll (simulation_progressed == false) must freeze activity_q8 (zero epoch churn)
        tracker.update(pins, false);
        require(pins[0].activity_q8 == 255u,
                "paused update must not mutate activity_q8");

        // Fault change spikes activity_q8 even when level is unchanged
        pins[24].fault = PmodPinFault::kStuck1;
        tracker.update(pins, false);
        require(pins[24].activity_q8 == 255u,
                "fault change must spike activity_q8 to 255");

        // Advancing simulation decays smoothly to 0
        for (int step = 0; step < 12; ++step) {
            tracker.update(pins, true);
        }
        require(pins[0].activity_q8 == 0u && pins[24].activity_q8 == 0u,
                "activity_q8 must decay cleanly to 0 when simulation progresses");

        // Mid-window pulse via toggled_mask spikes activity_q8 even if final level matches baseline
        tracker.update(pins, true, 1u << 3u);
        require(pins[3].activity_q8 == 255u,
                "toggled_mask bit must spike activity_q8 to 255");
    }

    // 7. PmodVisualBridge open-drain I2C JC1/JC2 X preservation + kConflict semantics
    {
        using namespace vzlab;
        require(worker::open_drain_drive_from_logic(Logic::known(0, 1)) == Logic::known(0, 1),
                "open_drain_drive_from_logic(0) must drive strong 0");
        require(worker::open_drain_drive_from_logic(Logic::known(1, 1)) == Logic::released(1),
                "open_drain_drive_from_logic(1) must release to Z");
        require(worker::open_drain_drive_from_logic(Logic::released(1)) == Logic::released(1),
                "open_drain_drive_from_logic(Z) must release to Z");
        require(worker::open_drain_drive_from_logic(Logic::unknown(1)) == Logic::unknown(1),
                "open_drain_drive_from_logic(X) must drive X so Pull::up cannot turn unknown bus HIGH");

        ActivityGuard guard(256);
        Capture capture(false);
        Net scl_src("test_i2c_scl", 10u, 1u, Pull::up, guard, capture);
        Net sda_src("test_i2c_sda", 11u, 1u, Pull::up, guard, capture);
        const ActorId src_actor = 0x1001u;
        const DriverHandle scl_drv = scl_src.bind(src_actor, DriveMode::push_pull, Logic::released(1));
        const DriverHandle sda_drv = sda_src.bind(src_actor, DriveMode::push_pull, Logic::released(1));

        worker::PmodSourceWiring wiring{};
        wiring.i2c_scl = &scl_src;
        wiring.i2c_sda = &sda_src;
        sim::PmodMux mux(guard, capture, worker::pmod_pulls_for_wiring(wiring));
        worker::PmodVisualBridge bridge("test_i2c_pmod_bridge", mux, wiring);

        const ActorId ext_actor = 0x2002u;
        const DriverHandle ext_jc2 = mux.bind(sim::PmodHeader::JC, 2u, ext_actor, DriveMode::open_drain, Logic::released(1));

        sc_core::sc_start(1, sc_core::SC_PS);
        auto vis = bridge.sample_visual();
        require(vis[16].level == PmodPinLevel::kHigh && vis[16].direction == PmodPinDir::kOpenDrain,
                "JC1 released open-drain must pull HIGH with kOpenDrain");
        require(vis[17].level == PmodPinLevel::kHigh && vis[17].direction == PmodPinDir::kOpenDrain,
                "JC2 released open-drain must pull HIGH with kOpenDrain");

        // Upstream X on SDA and 0 on SCL -> JC2 must report kX + kConflict (not HIGH!) and JC1 kLow + kOpenDrain
        scl_src.drive(scl_drv, src_actor, Logic::known(0, 1));
        sda_src.drive(sda_drv, src_actor, Logic::unknown(1));
        sc_core::sc_start(1, sc_core::SC_PS);
        vis = bridge.sample_visual();
        require(vis[16].level == PmodPinLevel::kLow && vis[16].direction == PmodPinDir::kOpenDrain,
                "JC1 driven 0 must read kLow / kOpenDrain");
        require(vis[17].level == PmodPinLevel::kX && vis[17].direction == PmodPinDir::kConflict,
                "JC2 upstream X must preserve kX and report kConflict despite Pull::up");

        // Upstream X on SCL and 1 on SDA -> JC1 kX + kConflict, JC2 kHigh + kOpenDrain
        scl_src.drive(scl_drv, src_actor, Logic::unknown(1));
        sda_src.drive(sda_drv, src_actor, Logic::known(1, 1));
        sc_core::sc_start(1, sc_core::SC_PS);
        vis = bridge.sample_visual();
        require(vis[16].level == PmodPinLevel::kX && vis[16].direction == PmodPinDir::kConflict,
                "JC1 upstream X must preserve kX and report kConflict despite Pull::up");
        require(vis[17].level == PmodPinLevel::kHigh && vis[17].direction == PmodPinDir::kOpenDrain,
                "JC2 upstream 1 must release to Pull::up kHigh / kOpenDrain");

        // External open-drain driver pulling JC2 low while upstream SDA is 1 must pull low cleanly without contention
        mux.drive(sim::PmodHeader::JC, 2u, ext_jc2, ext_actor, Logic::known(0, 1));
        sc_core::sc_start(1, sc_core::SC_PS);
        vis = bridge.sample_visual();
        require(vis[17].level == PmodPinLevel::kLow && vis[17].direction == PmodPinDir::kOpenDrain,
                "external open-drain pull-low on JC2 while bridge releases must yield kLow / kOpenDrain without conflict");
    }

    std::cout << "PASS bench3d.board-visual-ipc (sizeof_state=" << sizeof(BoardVisualState)
              << ", sizeof_region=" << sizeof(BoardVisualRegion) << ")\n";
}

struct LiveWorkerFixture {
    struct TempDirGuard {
        std::filesystem::path path;
        explicit TempDirGuard(std::string_view prefix) {
            static std::atomic<uint32_t> dir_seq{0u};
            const uint32_t seq = dir_seq.fetch_add(1u, std::memory_order_relaxed);
            std::string tmpl = (std::filesystem::temp_directory_path() /
                (std::string(prefix) + "_" + std::to_string(::getpid()) + "_" + std::to_string(seq) + "_XXXXXX")).string();
            char* created = ::mkdtemp(tmpl.data());
            require(created != nullptr, "mkdtemp failed for live-worker test fixture");
            path = created;
        }
        ~TempDirGuard() {
            if (!path.empty()) {
                std::error_code rm_ec;
                std::filesystem::remove_all(path, rm_ec);
            }
        }
        TempDirGuard(const TempDirGuard&) = delete;
        TempDirGuard& operator=(const TempDirGuard&) = delete;
    };

    struct ProcessGuard {
        pid_t pid{-1};
        ProcessGuard() = default;
        ~ProcessGuard() { terminate(); }
        ProcessGuard(const ProcessGuard&) = delete;
        ProcessGuard& operator=(const ProcessGuard&) = delete;

        bool reap_if_exited(int& out_status) noexcept {
            if (pid <= 0) {
                return true;
            }
            const pid_t r = ::waitpid(pid, &out_status, WNOHANG);
            if (r == pid || (r < 0 && errno == ECHILD)) {
                pid = -1;
                return true;
            }
            return false;
        }

        bool wait_exit(int timeout_ms, int& out_status) {
            if (pid <= 0) {
                return true;
            }
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
            while (std::chrono::steady_clock::now() < deadline) {
                const pid_t r = ::waitpid(pid, &out_status, WNOHANG);
                if (r == pid) {
                    pid = -1;
                    return true;
                }
                if (r < 0 && errno != EINTR) {
                    pid = -1;
                    return false;
                }
                ::poll(nullptr, 0, 10);
            }
            return false;
        }

        void terminate() noexcept {
            if (pid <= 0) {
                return;
            }
            ::kill(pid, SIGTERM);
            int status = 0;
            for (int i = 0; i < 150; ++i) {
                const pid_t r = ::waitpid(pid, &status, WNOHANG);
                if (r == pid || (r < 0 && errno != EINTR)) {
                    pid = -1;
                    return;
                }
                ::poll(nullptr, 0, 10);
            }
            ::kill(pid, SIGKILL);
            while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
            pid = -1;
        }
    };

    static std::filesystem::path resolve_bin(const std::string& override_path, std::string_view name) {
        if (!override_path.empty()) {
            return std::filesystem::path(override_path);
        }
        std::error_code ec;
        const auto self = std::filesystem::read_symlink("/proc/self/exe", ec);
        require(!ec && !self.empty(), "failed to resolve /proc/self/exe");
        return self.parent_path() / name;
    }

    TempDirGuard tmp_dir;
    std::filesystem::path sock_path;
    ProcessGuard proc;
    vzlab::ipc::Fd sock;
    vzlab::ipc::Message hello{};
    vzlab::ipc::Shared shared;
    uint32_t visual_gen{0u};
    vzlab::ipc::VisualMapping visual_mapping;
    uint64_t next_req_id{1u};

    LiveWorkerFixture(
        std::string_view prefix,
        const std::string& vzlabctl_override,
        const std::string& worker_override)
        : tmp_dir(prefix)
        , sock_path(tmp_dir.path / "ctl.sock") {
        using namespace vzlab::ipc;

        const auto vzlabctl_bin = resolve_bin(vzlabctl_override, "vzlabctl");
        const auto worker_bin = resolve_bin(worker_override, "vzlab-plsim");
        require(std::filesystem::exists(vzlabctl_bin), "vzlabctl binary not found: " + vzlabctl_bin.string());
        require(std::filesystem::exists(worker_bin), "vzlab-plsim binary not found: " + worker_bin.string());

        const pid_t child = ::fork();
        require(child >= 0, "fork failed for vzlabctl");
        if (child == 0) {
            const int devnull = ::open("/dev/null", O_WRONLY);
            if (devnull >= 0) {
                ::dup2(devnull, STDOUT_FILENO);
                ::close(devnull);
            }
            std::string bin_s = vzlabctl_bin.string();
            std::string sock_s = sock_path.string();
            std::string work_s = worker_bin.string();
            std::vector<char*> args{
                bin_s.data(),
                const_cast<char*>("--socket"),
                sock_s.data(),
                const_cast<char*>("--worker"),
                work_s.data(),
                const_cast<char*>("serve"),
                nullptr,
            };
            ::execv(bin_s.c_str(), args.data());
            ::_exit(127);
        }
        proc.pid = child;

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(5000);
        std::string last_connect_err;
        while (std::chrono::steady_clock::now() < deadline) {
            try {
                sock = vzlab::ipc::connect(sock_path);
                break;
            } catch (const std::exception& e) {
                last_connect_err = e.what();
            }
            int st = 0;
            require(!proc.reap_if_exited(st),
                    "vzlabctl exited prematurely before accepting connections");
            ::poll(nullptr, 0, 10);
        }
        require(bool(sock), "timed out connecting to vzlabctl socket: " + last_connect_err);

        shared = receive_shared(sock.value, 2u, hello);
        visual_gen = visual_generation_tag(hello.generation);
        require(visual_gen != 0u, "visual_generation_tag must be non-zero");

        std::string err;
        require(request_board_visual_shared(sock.value, visual_gen, visual_mapping, 2000, err),
                "request_board_visual_shared failed: " + err);
        require(visual_mapping.region != nullptr, "visual_mapping.region must be non-null");
    }

    vzlab::ipc::Message send_msg(vzlab::ipc::Message req, int timeout_ms = 3000) {
        using namespace vzlab::ipc;
        req.kind = Kind::request;
        req.generation = hello.generation;
        req.request_id = next_req_id++;

        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (!vzlab::ipc::send(sock.value, req)) {
            require(std::chrono::steady_clock::now() < deadline, "timed out sending v11 command");
            pollfd p{sock.value, POLLOUT, 0};
            ::poll(&p, 1, 20);
        }

        for (;;) {
            const auto now = std::chrono::steady_clock::now();
            require(now < deadline, "timed out waiting for v11 command completion");
            const auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            pollfd p{sock.value, POLLIN, 0};
            int pr = 0;
            do {
                pr = ::poll(&p, 1, static_cast<int>(rem > 0 ? rem : 1));
            } while (pr < 0 && errno == EINTR);
            require(pr > 0, "poll failed waiting for v11 command reply");
            Message rep{};
            if (!vzlab::ipc::receive(sock.value, rep)) {
                continue;
            }
            require(rep.generation == hello.generation, "v11 reply generation mismatch");
            if (rep.request_id != req.request_id) {
                continue;
            }
            if (rep.kind == Kind::accepted) {
                continue;
            }
            require(rep.kind == Kind::completed, "unexpected v11 reply kind");
            return rep;
        }
    }

    vzlab::ipc::Message send_cmd(vzlab::ipc::Op op, uint64_t value = 0u, uint64_t extra = 0u, int timeout_ms = 3000) {
        vzlab::ipc::Message req{};
        req.op = op;
        req.value = value;
        req.extra = extra;
        return send_msg(req, timeout_ms);
    }

    void wait_snapshot(const vzlab::ipc::Message& rep, vzlab::ipc::Snapshot& out, std::string_view label, int timeout_ms = 3000) {
        using namespace vzlab::ipc;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            if (latest(shared.region(), hello.generation, out) &&
                out.serial >= rep.value && out.boundary >= rep.boundary) {
                return;
            }
            if (vzlab::ipc::wait(shared.notify.value, 20)) {
                vzlab::ipc::drain(shared.notify.value);
            }
        }
        require(false, std::string("timed out waiting for confirmed v11 Snapshot: ") + std::string(label));
    }

    template <typename Pred>
    void wait_visual(Pred&& pred, vzlab::ipc::BoardVisualState& out, std::string_view label, int timeout_ms = 3000) {
        using namespace vzlab::ipc;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
        while (std::chrono::steady_clock::now() < deadline) {
            BoardVisualState polled{};
            if (read_board_visual(*visual_mapping.region, polled) && pred(polled)) {
                out = polled;
                return;
            }
            ::poll(nullptr, 0, 10);
        }
        require(false, std::string("timed out waiting for BoardVisualState: ") + std::string(label));
    }

    void shutdown_cleanly() {
        using namespace vzlab::ipc;
        const Message stop_rep = send_cmd(Op::server_stop);
        require(stop_rep.status == Status::ok, "Op::server_stop failed");
        int exit_status = 0;
        require(proc.wait_exit(3000, exit_status), "vzlabctl did not exit cleanly after server_stop");
        require(WIFEXITED(exit_status) && WEXITSTATUS(exit_status) == 0,
                "vzlabctl exited with non-zero status");
        require(!std::filesystem::exists(sock_path), "vzlabctl did not clean up control socket");
    }
};

void test_ipc_v12_live_worker(
    const std::string& vzlabctl_override,
    const std::string& worker_override) {
    using namespace vzlab::ipc;

    LiveWorkerFixture fx("vzlab_vis", vzlabctl_override, worker_override);

    // Bounded poll wait until initial BoardVisualState is published by the live worker
    BoardVisualState st0{};
    fx.wait_visual(
        [](const BoardVisualState& s) { return s.epoch >= 1u; },
        st0,
        "initial BoardVisualState");

    require((st0.flags & kVisualFlagValid) != 0u, "initial BoardVisualState missing kVisualFlagValid");
    require((st0.flags & kVisualFlagPwmActive) != 0u, "initial BoardVisualState missing kVisualFlagPwmActive");
    require((st0.flags & kVisualFlagOled0Valid) != 0u, "initial BoardVisualState missing kVisualFlagOled0Valid");
    require(st0.mode == 0u, "initial BoardVisualState mode expected 0 (PL)");
    require(st0.generation == fx.visual_gen, "initial BoardVisualState generation mismatch");
    require(st0.led_duty_q16[kBoardLedPower] == 65535u, "initial kPower LED duty must be 65535");
    require(st0.led_duty_q16[kBoardLedDone] == 65535u, "initial kDone LED duty must be 65535");
    require(st0.oled[0].frame_seq >= 1u && st0.oled[0].display_on == 1u,
            "initial OLED frame_seq must be >= 1 with display_on=1");
    bool has_oled_pixels = false;
    for (uint8_t byte : st0.oled[0].gddram) {
        if (byte != 0u) {
            has_oled_pixels = true;
            break;
        }
    }
    require(has_oled_pixels, "initial OLED gddram must contain non-zero pixels");

    // Drive switches = 0xA5 and advance 4 cycles over v11 IPC
    const Message inp_rep = fx.send_cmd(Op::inputs, 0xA5u, 0u);
    require(inp_rep.status == Status::ok, "Op::inputs failed with status " + std::to_string(inp_rep.status));

    const Message adv_rep = fx.send_cmd(Op::advance, 4u, 0u);
    require(adv_rep.status == Status::ok, "Op::advance failed with status " + std::to_string(adv_rep.status));

    Snapshot snap{};
    fx.wait_snapshot(adv_rep, snap, "after advance");
    require((snap.signals[16].bits & 0xFFu) == 0xA5u, "v11 snapshot switches did not reflect 0xA5");

    BoardVisualState st1{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st0.epoch &&
                   s.sim_cycles >= snap.cycles &&
                   s.oled[0].frame_seq > st0.oled[0].frame_seq;
        },
        st1,
        "updated BoardVisualState after switches + advance");

    require(st1.led_duty_q16[kBoardLedPower] == 65535u, "post-advance kPower LED duty must remain 65535");
    require(st1.led_duty_q16[kBoardLedDone] == 65535u, "post-advance kDone LED duty must remain 65535");
    require(st1.led_duty_q16[kBoardLedEthLink] == 0u, "PL worker kEthLink LED duty must be 0");
    require(st1.led_duty_q16[kBoardLedEthAct] == 0u, "PL worker kEthAct LED duty must be 0");

    const uint8_t expected_leds = static_cast<uint8_t>(snap.signals[18].bits & 0xFFu);
    for (uint32_t bit = 0u; bit < 8u; ++bit) {
        const uint16_t expected_duty = (((expected_leds >> bit) & 1u) != 0u) ? 65535u : 0u;
        require(st1.led_duty_q16[bit] == expected_duty,
                "LD" + std::to_string(bit) + " duty mismatch: got=" + std::to_string(st1.led_duty_q16[bit]) +
                " expected=" + std::to_string(expected_duty));
    }
    require(st1.oled[0].frame_seq > st0.oled[0].frame_seq, "OLED frame_seq did not increment");
    require(st1.oled[0].gddram != st0.oled[0].gddram, "OLED gddram did not update after inputs + advance");

    // Verify idle paused Op::status does not spuriously churn epoch or OLED frame_seq
    const Message st_rep = fx.send_cmd(Op::status);
    require(st_rep.status == Status::ok, "Op::status failed");
    ::poll(nullptr, 0, 30);
    BoardVisualState st2{};
    require(read_board_visual(*fx.visual_mapping.region, st2), "read_board_visual failed after idle status");
    require(st2.epoch == st1.epoch && st2.oled[0].frame_seq == st1.oled[0].frame_seq,
            "unchanged paused status must not churn BoardVisualState epoch or OLED frame_seq");

    // Verify transition-based PWM duty integration on live PL worker:
    // buttons(1) = 1 routes address_value to leds in native_bench.vhd; advancing 4 cycles
    // toggles LD0 (period 2 cycles) and LD1 (period 4 cycles) mid-window and ends with LD0=0, LD1=0.
    const Message pwm_inp_rep = fx.send_cmd(Op::inputs, 0u, 2u);
    require(pwm_inp_rep.status == Status::ok, "PWM test Op::inputs failed");
    const Message pwm_adv_rep = fx.send_cmd(Op::advance, 4u, 0u);
    require(pwm_adv_rep.status == Status::ok, "PWM test Op::advance failed");

    Snapshot snap_pwm{};
    fx.wait_snapshot(pwm_adv_rep, snap_pwm, "after PWM advance");
    require((snap_pwm.signals[18].bits & 0x03u) == 0u,
            "expected LD0 and LD1 to end LOW after 4-cycle counter advance");

    BoardVisualState st_pwm{};
    fx.wait_visual(
        [&](const BoardVisualState& s) { return s.sim_time_ps >= snap_pwm.time_ps; },
        st_pwm,
        "after PWM advance");
    require(st_pwm.led_duty_q16[0] >= 32760u && st_pwm.led_duty_q16[0] <= 32776u,
            "live worker LD0 mid-window toggle ending LOW must report ~50% duty, got=" +
            std::to_string(st_pwm.led_duty_q16[0]));
    require(st_pwm.led_duty_q16[1] >= 32760u && st_pwm.led_duty_q16[1] <= 32776u,
            "live worker LD1 mid-window toggle ending LOW must report ~50% duty, got=" +
            std::to_string(st_pwm.led_duty_q16[1]));
    require(st_pwm.led_duty_q16[2] >= 56000u && st_pwm.led_duty_q16[2] <= 58500u,
            "live worker LD2 mid-window pulse ending LOW must report ~87.5% duty, got=" +
            std::to_string(st_pwm.led_duty_q16[2]));
    require(st_pwm.led_duty_q16[3] >= 7500u && st_pwm.led_duty_q16[3] <= 9000u,
            "live worker LD3 late-window rise ending HIGH must report ~12.5% duty, got=" +
            std::to_string(st_pwm.led_duty_q16[3]));

    // Verify unaffected LED PWM duties are preserved across fault_inject / fault_clear:
    // 1) Inject fault on unrelated net 12 (irq) -> LD0..LD3 duties remain unchanged.
    {
        FaultConfig irq_flt{};
        irq_flt.net_id = 12u;
        irq_flt.kind = FaultKind::stuck_1;
        irq_flt.bit_mask = 1u;
        const Message rep = fx.send_msg(pack_fault_inject(irq_flt));
        require(rep.status == Status::ok, "unrelated irq Op::fault_inject failed");
        BoardVisualState st_irq{};
        require(read_board_visual(*fx.visual_mapping.region, st_irq), "read_board_visual failed after irq fault_inject");
        for (uint32_t ch = 0u; ch < 4u; ++ch) {
            require(st_irq.led_duty_q16[ch] == st_pwm.led_duty_q16[ch],
                    "unrelated fault_inject must preserve LD" + std::to_string(ch) + " PWM duty");
        }
    }

    // 2) Inject stuck_1 fault on LD7 (net 18, bit 7) -> LD7 becomes 65535 and led_fault_mask=0x80,
    //    while unaffected LD0..LD3 retain their measured PWM duties.
    {
        FaultConfig ld7_flt{};
        ld7_flt.net_id = 18u;
        ld7_flt.kind = FaultKind::stuck_1;
        ld7_flt.bit_mask = 0x80u;
        const Message rep = fx.send_msg(pack_fault_inject(ld7_flt));
        require(rep.status == Status::ok, "LD7 Op::fault_inject failed");
        BoardVisualState st_ld7{};
        fx.wait_visual(
            [](const BoardVisualState& s) {
                return s.led_fault_mask == 0x80u && s.led_duty_q16[7] == 65535u;
            },
            st_ld7,
            "LD7 stuck_1 fault");
        for (uint32_t ch = 0u; ch < 4u; ++ch) {
            require(st_ld7.led_duty_q16[ch] == st_pwm.led_duty_q16[ch],
                    "LD7 fault_inject must preserve unaffected LD" + std::to_string(ch) + " PWM duty");
        }
    }

    // 3) Clear net 18 fault -> LD7 returns to 0 and led_fault_mask=0, while LD0..LD3 retain PWM duties.
    {
        const Message rep = fx.send_msg(pack_fault_clear(18u));
        require(rep.status == Status::ok, "LD7 Op::fault_clear failed");
        BoardVisualState st_clr{};
        fx.wait_visual(
            [](const BoardVisualState& s) {
                return s.led_fault_mask == 0u && s.led_duty_q16[7] == 0u;
            },
            st_clr,
            "LD7 fault_clear");
        for (uint32_t ch = 0u; ch < 4u; ++ch) {
            require(st_clr.led_duty_q16[ch] == st_pwm.led_duty_q16[ch],
                    "LD7 fault_clear must preserve unaffected LD" + std::to_string(ch) + " PWM duty");
        }
        const Message irq_clr = fx.send_msg(pack_fault_clear(12u));
        require(irq_clr.status == Status::ok, "irq Op::fault_clear failed");
    }

    // 4) Inject stuck_0 fault on LD0 (which last measured ~50% duty and ended LOW) ->
    //    LD0 must immediately refresh to 0 duty while unaffected LD1..LD3 preserve their PWM duties.
    BoardVisualState st_ld0_clr{};
    {
        FaultConfig ld0_flt{};
        ld0_flt.net_id = 18u;
        ld0_flt.kind = FaultKind::stuck_0;
        ld0_flt.bit_mask = 0x01u;
        const Message rep = fx.send_msg(pack_fault_inject(ld0_flt));
        require(rep.status == Status::ok, "LD0 stuck_0 Op::fault_inject failed");
        BoardVisualState st_ld0{};
        fx.wait_visual(
            [](const BoardVisualState& s) {
                return s.led_fault_mask == 0x01u && s.led_duty_q16[0] == 0u;
            },
            st_ld0,
            "LD0 stuck_0 fault duty refresh to 0");
        for (uint32_t ch = 1u; ch < 4u; ++ch) {
            require(st_ld0.led_duty_q16[ch] == st_pwm.led_duty_q16[ch],
                    "LD0 stuck_0 fault_inject must preserve unaffected LD" + std::to_string(ch) + " PWM duty");
        }

        const Message clr_rep = fx.send_msg(pack_fault_clear(18u));
        require(clr_rep.status == Status::ok, "LD0 Op::fault_clear failed");
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_ld0.epoch && s.led_fault_mask == 0u;
            },
            st_ld0_clr,
            "LD0 fault_clear");
        require(st_ld0_clr.led_duty_q16[0] == 0u,
                "LD0 duty must remain 0 after clearing stuck_0 while underlying LD0 is LOW");
        for (uint32_t ch = 1u; ch < 4u; ++ch) {
            require(st_ld0_clr.led_duty_q16[ch] == st_pwm.led_duty_q16[ch],
                    "LD0 fault_clear must preserve unaffected LD" + std::to_string(ch) + " PWM duty");
        }
    }

    // 5) Ordinary Op::inputs switch toggle while buttons(1)=1 keeps LD1 LOW during its 1 ps step ->
    //    LD1 must update via elapsed PWM measurement to 0 duty (NOT retain stale ~50% duty).
    {
        const Message inp_sw_rep = fx.send_cmd(Op::inputs, 0x01u, 2u);
        require(inp_sw_rep.status == Status::ok, "post-fault switch toggle Op::inputs failed");
        BoardVisualState st_inp{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_ld0_clr.epoch && s.sim_time_ps >= inp_sw_rep.time_ps;
            },
            st_inp,
            "after post-fault Op::inputs switch toggle");
        require(st_inp.led_duty_q16[0] == 0u,
                "LD0 must report 0 duty after 1 ps Op::inputs step while LOW, got=" +
                std::to_string(st_inp.led_duty_q16[0]));
        require(st_inp.led_duty_q16[1] == 0u,
                "LD1 must update via 1 ps elapsed measurement to 0 duty (not stale ~50%), got=" +
                std::to_string(st_inp.led_duty_q16[1]));
    }

    fx.shutdown_cleanly();

    std::cout << "PASS bench3d.ipc-v12-live-worker (leds=0x" << std::hex << static_cast<unsigned>(expected_leds)
              << std::dec << ", epoch=" << st1.epoch << ", oled_seq=" << st1.oled[0].frame_seq << ")\n";
}

void test_pmod_mux_live_worker(
    const std::string& vzlabctl_override,
    const std::string& worker_override) {
    using namespace vzlab::ipc;

    LiveWorkerFixture fx("vzlab_pmod", vzlabctl_override, worker_override);

    // 1. Verify initial BoardVisualState has kVisualFlagPmodValid set
    BoardVisualState st0{};
    fx.wait_visual(
        [](const BoardVisualState& s) { return s.epoch >= 1u; },
        st0,
        "initial BoardVisualState");
    require((st0.flags & kVisualFlagValid) != 0u, "initial BoardVisualState missing kVisualFlagValid");
    require((st0.flags & kVisualFlagPmodValid) != 0u, "initial BoardVisualState missing kVisualFlagPmodValid");

    // 2. Drive switches = 0xA5 + advance 4 cycles -> JA1..JA10 mirror LEDs 0..7, JD1..JD10 stay Z/HiZ/kNone
    const Message inp_rep = fx.send_cmd(Op::inputs, 0xA5u, 0u);
    require(inp_rep.status == Status::ok, "Op::inputs(0xA5) failed");
    const Message adv_rep = fx.send_cmd(Op::advance, 4u, 0u);
    require(adv_rep.status == Status::ok, "Op::advance(4) failed");

    Snapshot snap{};
    fx.wait_snapshot(adv_rep, snap, "after advance");
    const uint8_t expected_leds = static_cast<uint8_t>(snap.signals[18].bits & 0xFFu);
    require(expected_leds == 0xA5u,
            "expected LEDs == 0xA5 after switches=0xA5 + advance 4, got 0x" + std::to_string(expected_leds));

    BoardVisualState st1{};
    fx.wait_visual(
        [&](const BoardVisualState& s) { return s.epoch > st0.epoch && s.sim_time_ps >= snap.time_ps; },
        st1,
        "post-advance JA/JD Pmod state");

    for (std::size_t bit = 0u; bit < 8u; ++bit) {
        const uint8_t exp_lvl = (((expected_leds >> bit) & 1u) != 0u) ? PmodPinLevel::kHigh : PmodPinLevel::kLow;
        require(st1.pmod_pins[bit].level == exp_lvl,
                "JA pin[" + std::to_string(bit) + "] level mismatch");
        require(st1.pmod_pins[bit].direction == PmodPinDir::kOutput,
                "JA pin[" + std::to_string(bit) + "] direction must be kOutput");
        require(st1.pmod_pins[bit].fault == PmodPinFault::kNone,
                "JA pin[" + std::to_string(bit) + "] fault must be kNone");
    }
    for (std::size_t idx = 24u; idx < 32u; ++idx) {
        require(st1.pmod_pins[idx].level == PmodPinLevel::kZ,
                "JD pin[" + std::to_string(idx) + "] must be kZ");
        require(st1.pmod_pins[idx].direction == PmodPinDir::kHiZ,
                "JD pin[" + std::to_string(idx) + "] must be kHiZ");
        require(st1.pmod_pins[idx].fault == PmodPinFault::kNone,
                "JD pin[" + std::to_string(idx) + "] must have kNone fault");
    }

    // 3. Configure & Arm Analyzer for net 27 (JA1) & net 51 (JD1), inject stuck_0 on 27 and stuck_1 on 51, advance 2 cycles
    {
        const Message clr_rep = fx.send_msg(pack_analyzer_control(AnalyzerSubop::clear));
        require(clr_rep.status == Status::ok, "analyzer clear failed");

        TriggerConfig cfg{};
        cfg.kind = TriggerKind::any_edge;
        cfg.net_id = 27u; // JA1
        cfg.mask = 1ULL;
        cfg.expected = 0ULL;
        cfg.post_trigger_limit = 64u;
        cfg.pause_on_trigger = 0u;
        cfg.channel_mask = (1ULL << 27u) | (1ULL << 51u);
        const Message cfg_rep = fx.send_msg(pack_analyzer_configure(cfg));
        require(cfg_rep.status == Status::ok, "analyzer_configure failed");

        const Message flt27_rep = fx.send_msg(pack_fault_inject({27u, FaultKind::stuck_0, 1ULL}));
        require(flt27_rep.status == Status::ok, "Op::fault_inject(27, stuck_0) failed");

        const Message flt51_rep = fx.send_msg(pack_fault_inject({51u, FaultKind::stuck_1, 1ULL}));
        require(flt51_rep.status == Status::ok, "Op::fault_inject(51, stuck_1) failed");

        const Message adv2_rep = fx.send_cmd(Op::advance, 2u, 0u);
        require(adv2_rep.status == Status::ok, "Op::advance(2) after fault_inject failed");

        BoardVisualState st_flt{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.sim_time_ps >= adv2_rep.time_ps &&
                       s.pmod_pins[0].fault == PmodPinFault::kStuck0 &&
                       s.pmod_pins[24].fault == PmodPinFault::kStuck1;
            },
            st_flt,
            "faulted JA1/JD1 state");

        require(st_flt.pmod_pins[0].level == PmodPinLevel::kLow, "JA1 stuck_0 must read kLow");
        require(st_flt.pmod_pins[0].fault == PmodPinFault::kStuck0, "JA1 fault must be kStuck0");
        require(st_flt.pmod_pins[24].level == PmodPinLevel::kHigh, "JD1 stuck_1 must read kHigh");
        require(st_flt.pmod_pins[24].fault == PmodPinFault::kStuck1, "JD1 fault must be kStuck1");
        require(st_flt.pmod_pins[0].activity_q8 > 0u,
                "fault transition must raise non-zero Pmod pin activity_q8 on JA1");
        require(st_flt.pmod_pins[24].activity_q8 > 0u,
                "fault transition must raise non-zero Pmod pin activity_q8 on JD1");

        // Confirm Analyzer EventSlot ring contains events for both net 27 and net 51
        bool saw_27 = false;
        bool saw_51 = false;
        const auto ev_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
        while (std::chrono::steady_clock::now() < ev_deadline && (!saw_27 || !saw_51)) {
            std::vector<EventSlot> events;
            (void)read_analyzer_events(fx.shared.region(), events, 256u);
            for (const auto& ev : events) {
                if (ev.net_id == 27u && ev.value.bits == 0u && ev.value.x == 0u && ev.value.z == 0u) {
                    saw_27 = true;
                }
                if (ev.net_id == 51u && ev.value.bits == 1u && ev.value.x == 0u && ev.value.z == 0u) {
                    saw_51 = true;
                }
            }
            if (!saw_27 || !saw_51) {
                ::poll(nullptr, 0, 10);
            }
        }
        require(saw_27, "Analyzer EventSlot ring missing net 27 (JA1) transition event");
        require(saw_51, "Analyzer EventSlot ring missing net 51 (JD1) transition event");

        // 4. Targeted Op::fault_clear(27): JA1 restores to kHigh/kNone while JD1 stays kHigh/kStuck1
        const Message clr27_rep = fx.send_msg(pack_fault_clear(27u));
        require(clr27_rep.status == Status::ok, "Op::fault_clear(27) failed");

        BoardVisualState st_clr27{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_flt.epoch &&
                       s.pmod_pins[0].fault == PmodPinFault::kNone &&
                       s.pmod_pins[0].level == PmodPinLevel::kHigh;
            },
            st_clr27,
            "targeted fault_clear(27)");
        require(st_clr27.pmod_pins[0].level == PmodPinLevel::kHigh && st_clr27.pmod_pins[0].fault == PmodPinFault::kNone,
                "JA1 must restore to kHigh / kNone after targeted fault_clear(27)");
        require(st_clr27.pmod_pins[24].level == PmodPinLevel::kHigh && st_clr27.pmod_pins[24].fault == PmodPinFault::kStuck1,
                "JD1 must remain kHigh / kStuck1 after targeted fault_clear(27)");

        // 5. Global Op::fault_clear(0xFFFFFFFFu): JD1 clears back to kZ / kNone
        const Message clr_all_rep = fx.send_msg(pack_fault_clear(0xFFFFFFFFu));
        require(clr_all_rep.status == Status::ok, "global Op::fault_clear(0xFFFFFFFFu) failed");

        BoardVisualState st_clr_all{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_clr27.epoch &&
                       s.pmod_pins[24].fault == PmodPinFault::kNone &&
                       s.pmod_pins[24].level == PmodPinLevel::kZ;
            },
            st_clr_all,
            "global fault_clear(0xFFFFFFFFu)");
        require(st_clr_all.pmod_pins[24].level == PmodPinLevel::kZ &&
                st_clr_all.pmod_pins[24].direction == PmodPinDir::kHiZ &&
                st_clr_all.pmod_pins[24].fault == PmodPinFault::kNone,
                "JD1 must restore to kZ / kHiZ / kNone after global fault_clear");
        require(st_clr_all.pmod_pins[24].activity_q8 > 0u,
                "JD1 activity_q8 must be non-zero immediately after the global fault clear before idle decay");
    }

    // 6. Advance idle cycles until all activity_q8 decay to 0, then verify consecutive Op::status calls have 0 epoch churn
    BoardVisualState st_idle{};
    bool all_zero_activity = false;
    const auto decay_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(6000);
    for (int step = 0; step < 12 && std::chrono::steady_clock::now() < decay_deadline; ++step) {
        const Message idle_adv = fx.send_cmd(Op::advance, 1u, 0u, 1000);
        require(idle_adv.status == Status::ok, "idle Op::advance(1) failed");
        fx.wait_visual(
            [&](const BoardVisualState& s) { return s.sim_time_ps >= idle_adv.time_ps; },
            st_idle,
            "idle advance visual sync",
            1000);
        all_zero_activity = true;
        for (const auto& pin : st_idle.pmod_pins) {
            if (pin.activity_q8 != 0u) {
                all_zero_activity = false;
                break;
            }
        }
        if (all_zero_activity) {
            break;
        }
    }
    require(all_zero_activity, "Pmod pin activity_q8 did not decay to 0 while idle");

    const uint64_t stable_epoch = st_idle.epoch;
    for (int poll_idx = 0; poll_idx < 3; ++poll_idx) {
        const Message st_rep = fx.send_cmd(Op::status, 0u, 0u, 1000);
        require(st_rep.status == Status::ok, "idle Op::status failed");
        ::poll(nullptr, 0, 20);
        BoardVisualState st_poll{};
        require(read_board_visual(*fx.visual_mapping.region, st_poll), "read_board_visual failed during idle status poll");
        require(st_poll.epoch == stable_epoch,
                "consecutive idle Op::status must keep vst.epoch unchanged (expected=" +
                std::to_string(stable_epoch) + ", got=" + std::to_string(st_poll.epoch) + ")");
    }

    // 7. Clean supervisor + worker shutdown
    fx.shutdown_cleanly();

    std::cout << "PASS bench3d.pmod-mux-live-worker (leds=0x" << std::hex << static_cast<unsigned>(expected_leds)
              << std::dec << ", stable_epoch=" << stable_epoch << ")\n";
}

void test_probe_mask_sync() {
    using Act = ProbeMaskSyncAction;
    constexpr uint64_t kReq = (1ULL << 40) | (1ULL << 41);
    constexpr uint64_t kNarrow = 1ULL << 3;

    // (4) No worker status yet -> stay pending, never guess.
    {
        ProbeMaskSyncInput in{};
        in.required_mask = kReq;
        require(decide_probe_mask_sync(in) == Act::keep_pending, "no status must stay pending");
    }
    // A queued/in-flight command always keeps the sync pending.
    {
        ProbeMaskSyncInput in{};
        in.required_mask = kReq;
        in.status_seq = 7;
        in.active_mask = kReq;
        in.command_pending = true;
        require(decide_probe_mask_sync(in) == Act::keep_pending, "pending command must stay pending");
    }
    // (1) A command was acknowledged but no status poll has completed since:
    // the queue is empty but the cache may predate the command, so it must not
    // be trusted -- neither to clear (stale mask covers) nor to re-send (stale
    // mask lacks).
    {
        ProbeMaskSyncInput in{};
        in.required_mask = kReq;
        in.status_seq = 5;
        in.awaiting_status_poll = true;
        in.active_mask = kReq | kNarrow;
        require(decide_probe_mask_sync(in) == Act::keep_pending,
                "unfenced covering status after completed command must stay pending");
        in.active_mask = kNarrow;
        require(decide_probe_mask_sync(in) == Act::keep_pending,
                "unfenced missing-bits status after completed command must stay pending");
    }
    // (2) Fenced-fresh status covering the mask -> clear, also while the worker
    // is armed/capturing (a satisfied mask is a no-op).
    {
        ProbeMaskSyncInput in{};
        in.required_mask = kReq;
        in.status_seq = 6;
        in.active_mask = kReq | kNarrow;
        require(decide_probe_mask_sync(in) == Act::clear, "fresh covering status must clear");
        in.capturing_or_armed = true;
        require(decide_probe_mask_sync(in) == Act::clear, "fresh covering status must clear while armed");
        in.capturing_or_armed = false;
        in.required_mask = 0ULL;
        in.active_mask = 0ULL;
        require(decide_probe_mask_sync(in) == Act::clear, "empty requirement must clear");
    }
    // (3) Fresh status missing bits -> send a widened config built from the
    // worker's active config; the trigger settings are preserved.
    {
        ProbeMaskSyncInput in{};
        in.required_mask = kReq;
        in.status_seq = 6;
        in.active_mask = kNarrow;
        require(decide_probe_mask_sync(in) == Act::send, "fresh status missing bits must send");
        in.capturing_or_armed = true;
        require(decide_probe_mask_sync(in) == Act::keep_pending, "must not widen while armed/capturing");

        vzlab::ipc::TriggerConfig active{};
        active.kind = vzlab::ipc::TriggerKind::rising_edge;
        active.net_id = 9;
        active.mask = 0x5;
        active.expected = 0x4;
        active.post_trigger_limit = 1234;
        active.channel_mask = kNarrow;
        const vzlab::ipc::TriggerConfig widened = widen_probe_config(active, kReq);
        require(widened.channel_mask == (kNarrow | kReq), "widened channel mask mismatch");
        require(widened.kind == active.kind && widened.net_id == active.net_id &&
                    widened.mask == active.mask && widened.expected == active.expected &&
                    widened.post_trigger_limit == active.post_trigger_limit,
                "widening must preserve active trigger settings");
    }
    // Drives the same events the app does: enqueue (command_pending), status
    // poll (fence.on_status_polled), worker ack (fence.on_command_acked), queue
    // drain.  `seq`/`mask` model the cached AnalyzerStatus.
    struct Sim {
        AnalyzerStatusFence fence{};
        uint64_t seq{};
        uint64_t mask{};
        bool queued{false};
        bool armed{false};
        Act decide() const {
            ProbeMaskSyncInput in{};
            in.required_mask = kReq;
            in.status_seq = seq;
            in.active_mask = mask;
            in.command_pending = queued;
            in.awaiting_status_poll = fence.awaiting_poll;
            in.capturing_or_armed = armed;
            return decide_probe_mask_sync(in);
        }
        void poll(uint64_t new_seq, uint64_t new_mask) { // status poll that returned a status
            seq = new_seq;
            mask = new_mask;
            fence.on_status_polled();
        }
        void poll_empty() { fence.on_status_polled(); } // poll that found no ready slot
        void ack_and_drain() {
            fence.on_command_acked();
            queued = false;
        }
    };
    // (a) Intervening status publication (PR #29 review): a fault/event status
    // published after enqueue but BEFORE the configure is applied advances
    // status_seq yet still carries the old mask.  The retry that runs after the
    // queue drains but before the next status refresh must keep pending.
    {
        Sim sim{};
        sim.seq = 5;
        sim.mask = kNarrow;
        require(sim.decide() == Act::send, "(a) baseline: stale-free status missing bits sends");
        sim.queued = true; // widened configure enqueued at status_seq 5
        require(sim.decide() == Act::keep_pending, "(a) step 1: command queued");
        sim.poll(6, kNarrow); // fault/event status: seq advanced, old mask
        require(sim.decide() == Act::keep_pending, "(a) step 2: intervening status, command still queued");
        sim.ack_and_drain(); // configure applied, acked, queue drained
        require(sim.fence.awaiting_poll, "(a) ack must arm the fence");
        require(sim.decide() == Act::keep_pending,
                "(a) step 3: retry before refresh must not trust seq-6 old-mask status (no clear)");
        sim.mask = kNarrow | kReq; // even a cache that happens to cover must not clear yet
        require(sim.decide() == Act::keep_pending, "(a) step 3b: unfenced covering cache must not clear");
        sim.mask = kNarrow;
        // (b) refresh after the ack with the new mask -> clear.
        sim.poll(7, kNarrow | kReq);
        require(!sim.fence.awaiting_poll, "(b) poll after ack must satisfy the fence");
        require(sim.decide() == Act::clear, "(b) refresh after ack with new mask must clear");
    }
    // (c) refresh after the ack with the mask still missing bits -> send.
    {
        Sim sim{};
        sim.seq = 5;
        sim.mask = kNarrow;
        sim.queued = true;
        sim.poll(6, kNarrow); // intervening status
        sim.ack_and_drain();
        sim.poll(7, kNarrow); // post-ack refresh, mask still lacks probe bits
        require(sim.decide() == Act::send, "(c) refresh after ack with mask missing bits must send");
        sim.armed = true;
        require(sim.decide() == Act::keep_pending, "(c) must not widen while armed/capturing");
    }
    // (d) Liveness: the worker published the post-apply status and the app
    // consumed it just before observing the ack, and nothing else is published.
    // The poll after the ack returns no new status but still satisfies the fence
    // (poll drains all ready slots), so the sync does not stall forever.
    {
        Sim sim{};
        sim.seq = 5;
        sim.mask = kNarrow;
        sim.queued = true;
        sim.poll(6, kNarrow | kReq); // post-apply status consumed before the ack is seen
        sim.ack_and_drain();
        require(sim.decide() == Act::keep_pending, "(d) ack observed: fence armed until next poll");
        sim.poll_empty();
        require(sim.decide() == Act::clear, "(d) empty poll after ack must satisfy the fence and clear");
    }
    // (e) A new command re-arms the fence cycle: a second configure's ack must
    // distrust the cache again even though an earlier fence was satisfied.
    {
        Sim sim{};
        sim.seq = 8;
        sim.mask = kNarrow | kReq;
        require(sim.decide() == Act::clear, "(e) baseline clear");
        sim.queued = true;
        sim.ack_and_drain();
        require(sim.decide() == Act::keep_pending, "(e) second ack re-arms the fence");
        sim.fence.reset(); // session reset
        require(!sim.fence.awaiting_poll, "(e) reset clears the fence");
    }
    std::cout << "probe-mask-sync: OK\n";
}

void test_onboarding_state() {
    namespace fs = std::filesystem;
    using vzlab::bench3d_app::onboarding_state_path;
    using vzlab::bench3d_app::read_private_state_file;
    using vzlab::bench3d_app::write_private_state_file;

    std::string tmpl = (fs::temp_directory_path() / "vzlab_bench3d_onboard_XXXXXX").string();
    char* created = ::mkdtemp(tmpl.data());
    require(created != nullptr, "mkdtemp failed for onboarding state test root");
    const fs::path root(created);

    // Restore HOME / XDG_STATE_HOME afterwards (all cases may share one process).
    struct EnvRestore {
        std::optional<std::string> home;
        std::optional<std::string> xdg;
        ~EnvRestore() {
            if (home) ::setenv("HOME", home->c_str(), 1); else ::unsetenv("HOME");
            if (xdg) ::setenv("XDG_STATE_HOME", xdg->c_str(), 1); else ::unsetenv("XDG_STATE_HOME");
        }
    } restore{};
    if (const char* h = std::getenv("HOME")) restore.home = h;
    if (const char* x = std::getenv("XDG_STATE_HOME")) restore.xdg = x;

    // Path resolution: absolute XDG_STATE_HOME, else absolute HOME, else no persistence (never /tmp).
    ::setenv("XDG_STATE_HOME", (root / "xdg").c_str(), 1);
    ::setenv("HOME", (root / "home").c_str(), 1);
    require(onboarding_state_path() == root / "xdg" / "vzlab" / "onboarding.state", "XDG_STATE_HOME must win");
    ::setenv("XDG_STATE_HOME", "relative/state", 1);
    require(onboarding_state_path() == root / "home" / ".local" / "state" / "vzlab" / "onboarding.state",
            "a relative XDG_STATE_HOME must fall back to $HOME/.local/state");
    ::unsetenv("XDG_STATE_HOME");
    require(onboarding_state_path() == root / "home" / ".local" / "state" / "vzlab" / "onboarding.state",
            "missing XDG_STATE_HOME must fall back to $HOME/.local/state");
    ::setenv("HOME", "not/absolute", 1);
    require(onboarding_state_path().empty(), "no absolute base must disable persistence");

    // Atomic private write: 0700 parent, 0600 file, round trip, no temp leftovers.
    const fs::path dir = root / "xdg" / "vzlab";
    const fs::path state = dir / "onboarding.state";
    const std::string body1 = "version=1\ndismissed=0\nsteps=1\n";
    const std::string body2 = "version=1\ndismissed=1\nsteps=7\n";
    require(write_private_state_file(state, body1), "write_private_state_file failed");
    struct stat st{};
    require(::lstat(dir.c_str(), &st) == 0 && S_ISDIR(st.st_mode) && (st.st_mode & 0777u) == 0700u,
            "state directory must be 0700");
    require(::lstat(state.c_str(), &st) == 0 && S_ISREG(st.st_mode) && (st.st_mode & 0777u) == 0600u,
            "state file must be a 0600 regular file");
    require(read_private_state_file(state) == std::optional<std::string>(body1), "state round trip mismatch");
    require(write_private_state_file(state, body2) && read_private_state_file(state) == std::optional<std::string>(body2),
            "state overwrite round trip mismatch");
    std::size_t entries = 0u;
    for (const auto& e : fs::directory_iterator(dir)) {
        (void)e;
        ++entries;
    }
    require(entries == 1u, "atomic write must not leave temp files behind");

    // Unsafe targets are rejected: symlink (and never followed on write), FIFO (without
    // blocking), oversized file, relative paths.
    const fs::path victim = root / "victim.txt";
    {
        std::ofstream(victim) << "keep";
    }
    const fs::path link = dir / "link.state";
    require(::symlink(victim.c_str(), link.c_str()) == 0, "symlink() failed");
    require(!read_private_state_file(link).has_value(), "symlinked state file must be rejected");
    require(write_private_state_file(link, body1), "writing over a symlink must replace the link itself");
    {
        std::ifstream in(victim);
        std::string kept;
        std::getline(in, kept);
        require(kept == "keep", "state writes must never follow a symlink");
    }
    const fs::path fifo = dir / "fifo.state";
    require(::mkfifo(fifo.c_str(), 0600) == 0, "mkfifo() failed");
    require(!read_private_state_file(fifo).has_value(), "a FIFO must be rejected without blocking");
    const fs::path big = dir / "big.state";
    {
        std::ofstream(big) << std::string(5000u, 'x');
    }
    require(!read_private_state_file(big).has_value(), "oversized state file must be rejected");
    require(!write_private_state_file(state, std::string(5000u, 'x')), "oversized state write must be refused");
    require(!read_private_state_file("relative.state").has_value() && !write_private_state_file("relative.state", body1),
            "relative state paths must be refused");

    // Viewport hint: dismissed permanently only after BOTH the first orbit and the first part click.
    {
        OnboardingState s{};
        require(!s.viewport_hint_dismissed(), "fresh state must show the viewport hint");
        require(s.note_orbit() && !s.note_orbit(), "note_orbit must report a change exactly once");
        require(!s.viewport_hint_dismissed(), "an orbit alone must not dismiss the hint");
        require(s.note_part_click() && !s.note_part_click(), "note_part_click must report a change exactly once");
        require(s.viewport_hint_dismissed(), "first orbit + first part click must dismiss the hint");
        OnboardingState click_only{};
        click_only.note_part_click();
        require(!click_only.viewport_hint_dismissed(), "a part click alone must not dismiss the hint");

        // Persisted round trip (with the quick-start fields) survives a restart.
        s.quick_start_dismissed = true;
        s.quick_start_done = {true, false, true};
        const std::string body = serialize_onboarding_state(s);
        require(body.rfind("version=1\n", 0) == 0u, "serialized state must lead with version=1");
        const OnboardingState back = parse_onboarding_state(body);
        require(back.orbited && back.part_clicked && back.viewport_hint_dismissed() && back.quick_start_dismissed &&
                    back.quick_start_done == s.quick_start_done,
                "onboarding state round trip mismatch");
        require(write_private_state_file(state, body) &&
                    parse_onboarding_state(read_private_state_file(state).value_or("")).viewport_hint_dismissed(),
                "persisted hint dismissal must survive a reload");

        // Legacy files (pre-v2: no orbit/click keys), CRLF endings and unknown keys.
        const OnboardingState legacy = parse_onboarding_state("version=1\r\ndismissed=1\r\nsteps=7\r\nfuture=9\r\n");
        require(legacy.quick_start_dismissed && legacy.quick_start_done == std::array<bool, 3>{true, true, true} &&
                    !legacy.orbited && !legacy.part_clicked,
                "legacy onboarding file must parse with the hint still pending");
        const OnboardingState half = parse_onboarding_state("orbited=1\n");
        require(half.orbited && !half.part_clicked && !half.viewport_hint_dismissed(), "partial hint progress must persist");
        require(!parse_onboarding_state("").viewport_hint_dismissed(), "empty file shows the hint");
    }

    std::error_code ec;
    fs::remove_all(root, ec);
    std::cout << "PASS bench3d.onboarding-state\n";
}

void test_png_writer() {
    auto read_be32 = [](const std::vector<uint8_t>& b, std::size_t off) -> uint32_t {
        return (static_cast<uint32_t>(b[off]) << 24u) |
               (static_cast<uint32_t>(b[off + 1u]) << 16u) |
               (static_cast<uint32_t>(b[off + 2u]) << 8u) |
               static_cast<uint32_t>(b[off + 3u]);
    };
    auto read_le16 = [](const std::vector<uint8_t>& b, std::size_t off) -> uint16_t {
        return static_cast<uint16_t>(static_cast<uint16_t>(b[off]) |
                                     (static_cast<uint16_t>(b[off + 1u]) << 8u));
    };
    auto crc32_ref = [](const uint8_t* p, std::size_t n) -> uint32_t {
        uint32_t c = 0xFFFFFFFFu;
        for (std::size_t i = 0u; i < n; ++i) {
            c ^= p[i];
            for (int k = 0; k < 8; ++k) {
                c = ((c & 1u) != 0u) ? (0xEDB88320u ^ (c >> 1u)) : (c >> 1u);
            }
        }
        return c ^ 0xFFFFFFFFu;
    };
    auto adler32_ref = [](const std::vector<uint8_t>& d) -> uint32_t {
        uint32_t s1 = 1u;
        uint32_t s2 = 0u;
        for (uint8_t v : d) {
            s1 = (s1 + v) % 65521u;
            s2 = (s2 + s1) % 65521u;
        }
        return (s2 << 16u) | s1;
    };
    auto verify_png = [&](const std::vector<uint8_t>& png,
                          uint32_t exp_w,
                          uint32_t exp_h,
                          std::vector<uint8_t>& out_raw_filtered,
                          std::size_t& out_block_count) {
        static constexpr std::array<uint8_t, 8> kSig{
            0x89u, 0x50u, 0x4Eu, 0x47u, 0x0Du, 0x0Au, 0x1Au, 0x0Au};
        require(png.size() >= 8u + 25u + 12u + 12u, "PNG buffer too small");
        for (std::size_t i = 0u; i < 8u; ++i) {
            require(png[i] == kSig[i], "PNG signature mismatch");
        }
        std::size_t pos = 8u;
        std::size_t chunk_index = 0u;
        bool saw_ihdr = false;
        bool saw_idat = false;
        bool idat_closed = false;
        bool saw_iend = false;
        std::vector<uint8_t> idat_payload;
        while (pos < png.size()) {
            require(!saw_iend, "PNG chunk found after IEND");
            require(pos + 12u <= png.size(), "truncated PNG chunk header");
            const uint32_t len = read_be32(png, pos);
            require(pos + 12u + static_cast<std::size_t>(len) <= png.size(), "truncated PNG chunk payload");
            const std::string_view type(reinterpret_cast<const char*>(png.data() + pos + 4u), 4u);
            const uint32_t got_crc = read_be32(png, pos + 8u + static_cast<std::size_t>(len));
            const uint32_t exp_crc = crc32_ref(png.data() + pos + 4u, 4u + static_cast<std::size_t>(len));
            require(got_crc == exp_crc, "PNG chunk CRC-32 mismatch for " + std::string(type));
            if (type == "IHDR") {
                require(chunk_index == 0u && !saw_ihdr, "IHDR must be the first and unique PNG chunk");
                require(len == 13u, "IHDR length must be 13");
                require(read_be32(png, pos + 8u) == exp_w, "IHDR width mismatch");
                require(read_be32(png, pos + 12u) == exp_h, "IHDR height mismatch");
                require(png[pos + 16u] == 8u && png[pos + 17u] == 6u &&
                        png[pos + 18u] == 0u && png[pos + 19u] == 0u && png[pos + 20u] == 0u,
                        "IHDR RGBA8 fields mismatch");
                saw_ihdr = true;
            } else {
                require(saw_ihdr, "IHDR must precede all other PNG chunks");
                if (type == "IDAT") {
                    require(!idat_closed, "IDAT chunks must be strictly consecutive");
                    saw_idat = true;
                    idat_payload.insert(
                        idat_payload.end(),
                        png.begin() + static_cast<std::ptrdiff_t>(pos + 8u),
                        png.begin() + static_cast<std::ptrdiff_t>(pos + 8u + len));
                } else {
                    if (saw_idat) {
                        idat_closed = true;
                    }
                    if (type == "IEND") {
                        require(len == 0u, "IEND length must be 0");
                        saw_iend = true;
                    }
                }
            }
            pos += 12u + static_cast<std::size_t>(len);
            ++chunk_index;
            if (saw_iend) {
                require(pos == png.size(), "trailing bytes or chunks after IEND");
            }
        }
        require(saw_ihdr && saw_idat && saw_iend && !idat_payload.empty(), "missing IHDR/IDAT/IEND");
        require(idat_payload.size() >= 6u, "zlib stream too short");
        const uint32_t cmf = idat_payload[0];
        const uint32_t flg = idat_payload[1];
        require((cmf & 0x0Fu) == 8u, "zlib CM must be 8 (deflate)");
        require(((cmf * 256u + flg) % 31u) == 0u, "zlib FCHECK invalid");

        out_raw_filtered.clear();
        out_block_count = 0u;
        std::size_t zpos = 2u;
        const std::size_t zend = idat_payload.size() - 4u;
        bool bfinal = false;
        while (!bfinal) {
            require(zpos + 5u <= zend, "truncated stored deflate block header");
            const uint8_t hdr = idat_payload[zpos++];
            bfinal = (hdr & 1u) != 0u;
            require((hdr & 0x06u) == 0u, "expected stored deflate block (BTYPE=00)");
            const uint16_t blen = read_le16(idat_payload, zpos);
            const uint16_t bnlen = read_le16(idat_payload, zpos + 2u);
            zpos += 4u;
            require(static_cast<uint16_t>(blen ^ bnlen) == 0xFFFFu, "deflate LEN/NLEN mismatch");
            require(zpos + blen <= zend, "deflate block exceeds IDAT bounds");
            out_raw_filtered.insert(
                out_raw_filtered.end(),
                idat_payload.begin() + static_cast<std::ptrdiff_t>(zpos),
                idat_payload.begin() + static_cast<std::ptrdiff_t>(zpos + blen));
            zpos += blen;
            ++out_block_count;
        }
        require(zpos == zend, "trailing bytes before zlib Adler-32 trailer");
        const uint32_t got_adler = read_be32(idat_payload, zend);
        const uint32_t exp_adler = adler32_ref(out_raw_filtered);
        require(got_adler == exp_adler, "zlib Adler-32 checksum mismatch");
        require(out_raw_filtered.size() == static_cast<std::size_t>(exp_h) * (1u + static_cast<std::size_t>(exp_w) * 4u),
                "decompressed scanline byte count mismatch");
    };

    // 1. Small 4x3 image with flip_y = false and flip_y = true
    constexpr uint32_t kW = 4u;
    constexpr uint32_t kH = 3u;
    std::vector<uint8_t> pixels(kW * kH * 4u);
    for (uint32_t y = 0u; y < kH; ++y) {
        for (uint32_t x = 0u; x < kW; ++x) {
            const std::size_t idx = (y * kW + x) * 4u;
            pixels[idx + 0u] = static_cast<uint8_t>(y * 80u + x * 10u);
            pixels[idx + 1u] = static_cast<uint8_t>(255u - y * 60u);
            pixels[idx + 2u] = static_cast<uint8_t>(x * 50u + 7u);
            pixels[idx + 3u] = 255u;
        }
    }

    std::vector<uint8_t> png_normal;
    require(encode_png_rgba(kW, kH, pixels.data(), png_normal, false), "encode_png_rgba(normal) failed");
    std::vector<uint8_t> raw_normal;
    std::size_t blocks_normal = 0u;
    verify_png(png_normal, kW, kH, raw_normal, blocks_normal);
    require(blocks_normal == 1u, "small PNG should use 1 deflate block");
    for (uint32_t y = 0u; y < kH; ++y) {
        const std::size_t row_off = y * (1u + kW * 4u);
        require(raw_normal[row_off] == 0u, "scanline filter byte must be 0");
        for (std::size_t b = 0u; b < kW * 4u; ++b) {
            require(raw_normal[row_off + 1u + b] == pixels[y * kW * 4u + b], "normal pixel mismatch");
        }
    }

    std::vector<uint8_t> png_flip;
    require(encode_png_rgba(kW, kH, pixels.data(), png_flip, true), "encode_png_rgba(flip_y) failed");
    std::vector<uint8_t> raw_flip;
    std::size_t blocks_flip = 0u;
    verify_png(png_flip, kW, kH, raw_flip, blocks_flip);
    for (uint32_t y = 0u; y < kH; ++y) {
        const std::size_t row_off = y * (1u + kW * 4u);
        const uint32_t src_y = kH - 1u - y;
        require(raw_flip[row_off] == 0u, "flipped scanline filter byte must be 0");
        for (std::size_t b = 0u; b < kW * 4u; ++b) {
            require(raw_flip[row_off + 1u + b] == pixels[src_y * kW * 4u + b], "flip_y pixel order mismatch");
        }
    }

    // 2. Multi-block (> 65535 bytes) image: 200x100 => 80100 filtered bytes => 2 stored deflate blocks
    constexpr uint32_t kBigW = 200u;
    constexpr uint32_t kBigH = 100u;
    std::vector<uint8_t> big_px(kBigW * kBigH * 4u);
    for (std::size_t i = 0u; i < big_px.size(); ++i) {
        big_px[i] = static_cast<uint8_t>((i * 37u + 13u) & 0xFFu);
    }
    std::vector<uint8_t> big_png;
    require(encode_png_rgba(kBigW, kBigH, big_px.data(), big_png, false), "multi-block encode_png_rgba failed");
    std::vector<uint8_t> big_raw;
    std::size_t big_blocks = 0u;
    verify_png(big_png, kBigW, kBigH, big_raw, big_blocks);
    require(big_blocks == 2u, "expected 2 stored deflate blocks for 80100-byte payload");

    // 3. Atomic disk write + readback verification
    std::string tmpl = (std::filesystem::temp_directory_path() / "vzlab_png_test_XXXXXX").string();
    char* created = ::mkdtemp(tmpl.data());
    require(created != nullptr, "mkdtemp failed for png_writer test");
    const std::filesystem::path tmp_dir(created);
    struct DirCleanup {
        std::filesystem::path dir;
        ~DirCleanup() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } cleanup{tmp_dir};

    const auto png_path = tmp_dir / "nested" / "capture.png";
    std::string err;
    require(write_png_rgba(png_path, kBigW, kBigH, big_px.data(), err, false),
            "write_png_rgba failed: " + err);
    require(std::filesystem::exists(png_path), "written PNG file does not exist");
    struct stat png_st{};
    require(::lstat(png_path.c_str(), &png_st) == 0 && S_ISREG(png_st.st_mode),
            "written PNG must be a regular file");
    require((png_st.st_mode & 0777u) == 0600u,
            "written PNG must have exclusive 0600 permissions");
    for (const auto& entry : std::filesystem::directory_iterator(png_path.parent_path())) {
        require(entry.path().filename().string().rfind(".vzlab_png_tmp_", 0u) != 0u,
                "leaked temporary PNG file found: " + entry.path().string());
    }
    std::ifstream ifs(png_path, std::ios::binary);
    std::vector<uint8_t> file_bytes((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    require(file_bytes == big_png, "written PNG file bytes do not match encode_png_rgba");

    // 3b. Atomic no-replace (fail_if_exists=true) vs overwrite (fail_if_exists=false)
    {
        const auto nr_path = tmp_dir / "nested" / "noreplace.png";
        bool already_exists = true;
        require(write_png_rgba(nr_path, kBigW, kBigH, big_px.data(), err, false, true, &already_exists),
                "no-replace write to fresh path failed: " + err);
        require(!already_exists, "fresh no-replace write must set already_exists=false");

        already_exists = false;
        require(!write_png_rgba(nr_path, kW, kH, pixels.data(), err, false, true, &already_exists),
                "no-replace write to existing path must fail");
        require(already_exists && !err.empty(),
                "no-replace collision must set already_exists=true and non-empty error");
        std::ifstream nr_ifs(nr_path, std::ios::binary);
        std::vector<uint8_t> nr_bytes((std::istreambuf_iterator<char>(nr_ifs)), std::istreambuf_iterator<char>());
        require(nr_bytes == big_png, "no-replace collision must preserve original PNG bytes");
        for (const auto& entry : std::filesystem::directory_iterator(nr_path.parent_path())) {
            require(entry.path().filename().string().rfind(".vzlab_png_tmp_", 0u) != 0u,
                    "leaked temporary PNG file after no-replace collision: " + entry.path().string());
        }

        already_exists = true;
        require(write_png_rgba(nr_path, kW, kH, pixels.data(), err, false, false, &already_exists),
                "overwrite write_png_rgba failed: " + err);
        require(!already_exists, "overwrite write must reset already_exists=false");
        std::ifstream ov_ifs(nr_path, std::ios::binary);
        std::vector<uint8_t> ov_bytes((std::istreambuf_iterator<char>(ov_ifs)), std::istreambuf_iterator<char>());
        require(ov_bytes == png_normal, "overwrite write_png_rgba did not replace PNG bytes");
    }

    // 3b2. Single-encode unique filename publish (write_png_rgba_unique)
    {
        const std::filesystem::path uniq_dir = tmp_dir / "unique";
        std::filesystem::path p0, p1, p2, p3;
        require(write_png_rgba_unique(uniq_dir, "shot", kBigW, kBigH, big_px.data(), p0, err, false, 10),
                "write_png_rgba_unique 1st call failed: " + err);
        require(p0 == uniq_dir / "shot.png", "expected shot.png, got " + p0.string());

        require(write_png_rgba_unique(uniq_dir, "shot", kW, kH, pixels.data(), p1, err, false, 10),
                "write_png_rgba_unique 2nd call failed: " + err);
        require(p1 == uniq_dir / "shot_1.png", "expected shot_1.png, got " + p1.string());

        require(write_png_rgba_unique(uniq_dir, "shot", kW, kH, pixels.data(), p2, err, true, 10),
                "write_png_rgba_unique 3rd call failed: " + err);
        require(p2 == uniq_dir / "shot_2.png", "expected shot_2.png, got " + p2.string());

        auto check_file = [](const std::filesystem::path& p, const std::vector<uint8_t>& expected) {
            struct stat st{};
            require(::lstat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode),
                    "unique PNG missing or not regular: " + p.string());
            require((st.st_mode & 0777) == 0600,
                    "unique PNG permissions must be 0600: " + p.string());
            std::ifstream ifs(p, std::ios::binary);
            std::vector<uint8_t> got((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            require(got == expected, "unique PNG bytes mismatch for " + p.string());
        };
        check_file(p0, big_png);
        check_file(p1, png_normal);
        check_file(p2, png_flip);

        // Exhausting max_attempts=3 must fail cleanly and clean up its staged temp file
        require(!write_png_rgba_unique(uniq_dir, "shot", kW, kH, pixels.data(), p3, err, false, 3) && !err.empty(),
                "write_png_rgba_unique must fail when max_attempts exhausted");
        require(p3.empty(), "failed write_png_rgba_unique must leave out_path empty");
        require(!write_png_rgba_unique(uniq_dir, "../escape", kW, kH, pixels.data(), p3, err, false, 3),
                "write_png_rgba_unique must reject path traversal in base_name");
        for (const auto& entry : std::filesystem::directory_iterator(uniq_dir)) {
            require(entry.path().filename().string().rfind(".vzlab_png_tmp_", 0u) != 0u,
                    "leaked temporary PNG file in unique dir: " + entry.path().string());
        }
    }

    // 3c. Negative PNG chunk-order verifier checks (swapped IHDR/IDAT, trailing chunk after IEND, split IDAT)
    {
        auto append_be32 = [](std::vector<uint8_t>& dst, uint32_t v) {
            dst.push_back(static_cast<uint8_t>((v >> 24u) & 0xFFu));
            dst.push_back(static_cast<uint8_t>((v >> 16u) & 0xFFu));
            dst.push_back(static_cast<uint8_t>((v >> 8u) & 0xFFu));
            dst.push_back(static_cast<uint8_t>(v & 0xFFu));
        };
        auto make_chunk = [&](const char tag[4], const std::vector<uint8_t>& body) {
            std::vector<uint8_t> c;
            c.reserve(12u + body.size());
            append_be32(c, static_cast<uint32_t>(body.size()));
            for (std::size_t i = 0; i < 4u; ++i) {
                c.push_back(static_cast<uint8_t>(tag[i]));
            }
            c.insert(c.end(), body.begin(), body.end());
            const uint32_t crc = crc32_ref(c.data() + 4u, 4u + body.size());
            append_be32(c, crc);
            return c;
        };
        const std::size_t ihdr_off = 8u;
        const std::size_t ihdr_sz = 12u + static_cast<std::size_t>(read_be32(png_normal, ihdr_off));
        const std::size_t idat_off = ihdr_off + ihdr_sz;
        const std::size_t idat_sz = 12u + static_cast<std::size_t>(read_be32(png_normal, idat_off));
        const std::size_t iend_off = idat_off + idat_sz;
        const std::size_t iend_sz = 12u + static_cast<std::size_t>(read_be32(png_normal, iend_off));
        require(iend_off + iend_sz == png_normal.size(), "unexpected chunk layout in png_normal");

        auto expect_verify_reject = [&](const std::vector<uint8_t>& bad_png, std::string_view label) {
            bool threw = false;
            std::vector<uint8_t> tmp_raw;
            std::size_t tmp_blocks = 0u;
            try {
                verify_png(bad_png, kW, kH, tmp_raw, tmp_blocks);
            } catch (const std::exception&) {
                threw = true;
            }
            require(threw, "verify_png failed to reject: " + std::string(label));
        };

        // Swapped IHDR and IDAT
        std::vector<uint8_t> swapped(png_normal.begin(), png_normal.begin() + 8);
        swapped.insert(swapped.end(), png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off),
                       png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off + idat_sz));
        swapped.insert(swapped.end(), png_normal.begin() + static_cast<std::ptrdiff_t>(ihdr_off),
                       png_normal.begin() + static_cast<std::ptrdiff_t>(ihdr_off + ihdr_sz));
        swapped.insert(swapped.end(), png_normal.begin() + static_cast<std::ptrdiff_t>(iend_off),
                       png_normal.end());
        expect_verify_reject(swapped, "swapped IHDR/IDAT chunks");

        // Trailing chunk after IEND
        std::vector<uint8_t> trailing = png_normal;
        const auto extra_chunk = make_chunk("tEXt", {'k', 0u, 'v'});
        trailing.insert(trailing.end(), extra_chunk.begin(), extra_chunk.end());
        expect_verify_reject(trailing, "trailing chunk after IEND");

        // Non-consecutive IDAT chunks (IDAT -> tEXt -> IDAT)
        const std::size_t idat_payload_len = static_cast<std::size_t>(read_be32(png_normal, idat_off));
        const std::size_t mid = idat_payload_len / 2u;
        const std::vector<uint8_t> idat_part1(
            png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off + 8u),
            png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off + 8u + mid));
        const std::vector<uint8_t> idat_part2(
            png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off + 8u + mid),
            png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off + 8u + idat_payload_len));
        std::vector<uint8_t> split_idat(png_normal.begin(), png_normal.begin() + static_cast<std::ptrdiff_t>(idat_off));
        const auto c1 = make_chunk("IDAT", idat_part1);
        const auto c2 = make_chunk("IDAT", idat_part2);
        split_idat.insert(split_idat.end(), c1.begin(), c1.end());
        split_idat.insert(split_idat.end(), extra_chunk.begin(), extra_chunk.end());
        split_idat.insert(split_idat.end(), c2.begin(), c2.end());
        split_idat.insert(split_idat.end(), png_normal.begin() + static_cast<std::ptrdiff_t>(iend_off), png_normal.end());
        expect_verify_reject(split_idat, "non-consecutive IDAT chunks");
    }

    // 4. Invalid inputs rejected cleanly (and leave no leaked temp files)
    std::vector<uint8_t> dummy;
    require(!encode_png_rgba(0u, 10u, pixels.data(), dummy), "width=0 must fail");
    require(!encode_png_rgba(10u, 0u, pixels.data(), dummy), "height=0 must fail");
    require(!encode_png_rgba(4u, 3u, nullptr, dummy), "rgba=nullptr must fail");
    require(!encode_png_rgba(20000u, 20000u, pixels.data(), dummy), "oversized dimensions must fail");
    require(!write_png_rgba({}, kW, kH, pixels.data(), err), "empty path must fail");
    require(!write_png_rgba(tmp_dir / "nested" / "bad.png", 0u, kH, pixels.data(), err),
            "write_png_rgba with width=0 must fail");
    require(!std::filesystem::exists(tmp_dir / "nested" / "bad.png"),
            "failed write_png_rgba must not create output file");

    std::cout << "PASS bench3d.png-writer (multi_block_bytes=" << big_png.size()
              << ", blocks=" << big_blocks << ")\n";
}

void test_workspace3d() {
    // 1. Legacy v1 JSON (from sealed bench::serialize_workspace_json) loads cleanly with has_3d_state=false
    vzlab::bench::WorkspaceConfig legacy{};
    legacy.profile = "pl";
    legacy.switches = 0x5Au;
    legacy.buttons = 0x05u;
    legacy.analyzer_armed = true;
    legacy.trigger.kind = vzlab::ipc::TriggerKind::rising_edge;
    legacy.trigger.net_id = 18u;
    legacy.faults.push_back({27u, vzlab::ipc::FaultKind::stuck_1, 1ULL});
    const std::string legacy_json = vzlab::bench::serialize_workspace_json(legacy);

    Workspace3dConfig parsed_legacy{};
    std::string err;
    require(parse_workspace3d_json(legacy_json, parsed_legacy, err),
            "parse_workspace3d_json failed on legacy v1 JSON: " + err);
    require(!parsed_legacy.has_3d_state, "legacy v1 JSON must have has_3d_state=false");
    require(parsed_legacy.base.switches == 0x5Au && parsed_legacy.base.buttons == 0x05u &&
            parsed_legacy.base.analyzer_armed && parsed_legacy.base.faults.size() == 1u &&
            parsed_legacy.base.faults[0].net_id == 27u,
            "legacy base fields mismatch");

    // 2. Full 3D workspace round-trip (camera + layout + probed_pmod_nets + OLED/ACL cards)
    Workspace3dConfig cfg{};
    cfg.base = legacy;
    cfg.has_3d_state = true;
    cfg.camera = {12.5f, 3.25f, -8.75f, 32.5f, 41.25f, 385.5f, 28.5f, true, 2};
    cfg.layout = {false, true, false, 240.0f, 340.0f, 1, 2, false, true, 2, true, true};
    cfg.probed_pmod_nets = {27u, 35u, 43u, 58u, 35u}; // includes duplicate 35 to test dedupe
    cfg.pmod_cards = {1, 3, 22.5f, -18.75f, 45.0f, true, true, 0.75f, 24.5f, 0, -1};

    const std::string json_3d = serialize_workspace3d_json(cfg);

    // 2a. Sealed bench::parse_workspace_json MUST still parse base fields cleanly!
    vzlab::bench::WorkspaceConfig base_only{};
    require(vzlab::bench::parse_workspace_json(json_3d, base_only, err),
            "sealed bench::parse_workspace_json rejected 3D workspace JSON: " + err);
    require(base_only.switches == 0x5Au && base_only.buttons == 0x05u &&
            base_only.trigger.net_id == 18u && base_only.faults.size() == 1u,
            "sealed bench::parse_workspace_json base field mismatch");

    // 2b. Full parse_workspace3d_json round-trip
    Workspace3dConfig rt{};
    require(parse_workspace3d_json(json_3d, rt, err),
            "parse_workspace3d_json round-trip failed: " + err);
    require(rt.has_3d_state, "round-trip must preserve has_3d_state=true");
    require(approx(rt.camera.target_x_mm, 12.5f, 1e-2f) &&
            approx(rt.camera.target_y_mm, 3.25f, 1e-2f) &&
            approx(rt.camera.target_z_mm, -8.75f, 1e-2f) &&
            approx(rt.camera.yaw_deg, 32.5f, 1e-2f) &&
            approx(rt.camera.pitch_deg, 41.25f, 1e-2f) &&
            approx(rt.camera.distance_mm, 385.5f, 1e-2f) &&
            approx(rt.camera.fov_deg, 28.5f, 1e-2f) &&
            rt.camera.ortho_mode && rt.camera.preset == 2,
            "camera round-trip mismatch");
    require(!rt.layout.bottom_open && rt.layout.right_open && !rt.layout.full_bleed &&
            approx(rt.layout.bottom_px, 240.0f, 1.0f) &&
            approx(rt.layout.right_px, 340.0f, 1.0f) &&
            rt.layout.theme_id == 1 && rt.layout.lighting_rig == 2 &&
            !rt.layout.show_pin_overlays && rt.layout.show_labels,
            "layout round-trip mismatch");
    require(rt.layout.workspace_mode == 2 && rt.layout.vga_popped_out && rt.layout.deck_open,
            "workspace_mode / vga_popped_out / deck_open round-trip mismatch");
    {
        // deck_open is a plain bool; a closed deck survives the round trip and an older JSON
        // without the key keeps the deck open.
        Workspace3dConfig closed = cfg;
        closed.layout.deck_open = false;
        const std::string closed_json = serialize_workspace3d_json(closed);
        require(closed_json.find("\"deck_open\": false") != std::string::npos, "deck_open must serialize as a bool");
        Workspace3dConfig closed_rt{};
        require(parse_workspace3d_json(closed_json, closed_rt, err) && !closed_rt.layout.deck_open,
                "deck_open=false round-trip mismatch");
        std::string no_deck = json_3d;
        const std::string drop_deck = ",\n      \"deck_open\": true";
        const std::size_t pd = no_deck.find(drop_deck);
        require(pd != std::string::npos, "deck_open line not found");
        no_deck.erase(pd, drop_deck.size());
        Workspace3dConfig no_deck_rt{};
        require(parse_workspace3d_json(no_deck, no_deck_rt, err) && no_deck_rt.layout.deck_open,
                "missing deck_open must keep the deck open: " + err);
    }
    {
        // New layout keys are ints/bools only (the sealed parser rejects decimal floats) and
        // older 3D workspaces without them keep the Bench / docked defaults.
        require(json_3d.find("\"workspace_mode\": 2,") != std::string::npos &&
                json_3d.find("\"vga_popped_out\": true") != std::string::npos,
                "workspace_mode / vga_popped_out must serialize as int / bool");
        std::string older = json_3d;
        const std::string drop_mode = "      \"workspace_mode\": 2,\n";
        const std::string drop_pop = ",\n      \"vga_popped_out\": true";
        const std::size_t pm = older.find(drop_mode);
        require(pm != std::string::npos, "workspace_mode line not found");
        older.erase(pm, drop_mode.size());
        const std::size_t pp = older.find(drop_pop);
        require(pp != std::string::npos, "vga_popped_out line not found");
        older.erase(pp, drop_pop.size());
        Workspace3dConfig older_rt{};
        require(parse_workspace3d_json(older, older_rt, err), "pre-workspace-mode 3D JSON must still parse: " + err);
        require(older_rt.layout.workspace_mode == 0 && !older_rt.layout.vga_popped_out && older_rt.layout.show_labels,
                "missing workspace keys must keep Bench / docked defaults");
        cfg.layout.workspace_mode = 7;
        const std::string clamped_json = serialize_workspace3d_json(cfg);
        require(clamped_json.find("\"workspace_mode\": 2,") != std::string::npos &&
                    clamped_json.find("\"workspace_mode\": 7") == std::string::npos,
                "serializer must write the clamped workspace_mode (7 -> 2)");
        Workspace3dConfig clamped_rt{};
        require(parse_workspace3d_json(clamped_json, clamped_rt, err) && clamped_rt.layout.workspace_mode == 2,
                "out-of-range workspace_mode must clamp on save");
        cfg.layout.workspace_mode = 2;
    }
    require(rt.probed_pmod_nets == std::vector<uint32_t>({27u, 35u, 43u, 58u}),
            "probed_pmod_nets dedupe/round-trip mismatch");
    require(rt.pmod_cards.oled_port == 1 && rt.pmod_cards.acl_port == 3 &&
            rt.pmod_cards.ssd_port == 0 && rt.pmod_cards.ssd_dual_port == -1 &&
            approx(rt.pmod_cards.acl_pitch_deg, 22.5f, 1e-2f) &&
            approx(rt.pmod_cards.acl_roll_deg, -18.75f, 1e-2f) &&
            approx(rt.pmod_cards.acl_yaw_deg, 45.0f, 1e-2f) &&
            rt.pmod_cards.acl_free_fall && rt.pmod_cards.acl_vibration &&
            approx(rt.pmod_cards.acl_vib_amp_g, 0.75f, 1e-2f) &&
            approx(rt.pmod_cards.acl_vib_freq_hz, 24.5f, 1e-2f),
            "pmod_cards round-trip mismatch");

    // 2b-dual. Dual-header JA+JB SSD workspace round-trip
    {
        Workspace3dConfig dual_cfg = cfg;
        dual_cfg.pmod_cards.oled_port = 2;
        dual_cfg.pmod_cards.acl_port = 3;
        dual_cfg.pmod_cards.ssd_port = 0;
        dual_cfg.pmod_cards.ssd_dual_port = 1;
        Workspace3dConfig dual_rt{};
        require(parse_workspace3d_json(serialize_workspace3d_json(dual_cfg), dual_rt, err),
                "dual SSD workspace round-trip failed: " + err);
        require(dual_rt.pmod_cards.ssd_port == 0 && dual_rt.pmod_cards.ssd_dual_port == 1 &&
                dual_rt.pmod_cards.oled_port == 2 && dual_rt.pmod_cards.acl_port == 3,
                "dual SSD workspace round-trip values mismatch");
    }

    // 2b-ssd-only. Single-header SSD with detached OLED/ACL (-1 == -1 must NOT collide!)
    {
        Workspace3dConfig ssd_only{};
        ssd_only.has_3d_state = true;
        ssd_only.pmod_cards.oled_port = -1;
        ssd_only.pmod_cards.acl_port = -1;
        ssd_only.pmod_cards.ssd_port = 0;
        ssd_only.pmod_cards.ssd_dual_port = -1;
        Workspace3dConfig ssd_rt{};
        require(parse_workspace3d_json(serialize_workspace3d_json(ssd_only), ssd_rt, err),
                "SSD-only workspace round-trip failed: " + err);
        require(ssd_rt.has_ssd_port &&
                ssd_rt.pmod_cards.ssd_port == 0 &&
                ssd_rt.pmod_cards.ssd_dual_port == -1 &&
                ssd_rt.pmod_cards.oled_port == -1 &&
                ssd_rt.pmod_cards.acl_port == -1,
                "SSD-only workspace round-trip values mismatch");
    }

    // 2b-unassigned-vs-detach. Never-assigned SSD omits "ssd_port" (no detach intent on
    // reload), while explicit detach persists "ssd_port": -1 with has_ssd_port == true.
    {
        Workspace3dConfig unassigned{};
        unassigned.has_3d_state = true;
        unassigned.has_ssd_port = false;
        unassigned.has_acl_oled_ports = false;
        const std::string ua_json = serialize_workspace3d_json(unassigned);
        require(ua_json.find("\"ssd_port\"") == std::string::npos &&
                ua_json.find("\"ssd_dual_port\"") == std::string::npos &&
                ua_json.find("\"oled_port\"") == std::string::npos &&
                ua_json.find("\"acl_port\"") == std::string::npos,
                "unassigned Pmod cards must omit port keys");
        Workspace3dConfig ua_rt{};
        require(parse_workspace3d_json(ua_json, ua_rt, err),
                "unassigned SSD workspace round-trip failed: " + err);
        require(!ua_rt.has_ssd_port && !ua_rt.has_acl_oled_ports &&
                ua_rt.pmod_cards.ssd_port == -1 && ua_rt.pmod_cards.oled_port == -1,
                "unassigned SSD must reload with has_ssd_port == false");

        Workspace3dConfig detached = unassigned;
        detached.has_ssd_port = true;
        detached.has_acl_oled_ports = true;
        const std::string det_json = serialize_workspace3d_json(detached);
        require(det_json.find("\"ssd_port\": -1") != std::string::npos &&
                det_json.find("\"oled_port\": -1") != std::string::npos,
                "explicit detach must persist -1 port keys");
        Workspace3dConfig det_rt{};
        require(parse_workspace3d_json(det_json, det_rt, err),
                "explicit-detach SSD workspace round-trip failed: " + err);
        require(det_rt.has_ssd_port && det_rt.pmod_cards.ssd_port == -1 &&
                det_rt.has_acl_oled_ports && det_rt.pmod_cards.oled_port == -1,
                "explicit SSD detach must reload with has_ssd_port == true, ssd_port == -1");
    }

    // 2b-live-match. Live SSD telemetry must match BOTH primary and secondary ports.
    {
        vzlab::ipc::PmodSsdVisualState lv{};
        lv.port = 0u;
        lv.dual_port = vzlab::ipc::kPmodPortDetached;
        require(!pmod_ssd_live_ports_match(0, 1, lv),
                "JA+JB configured vs JA+Detached telemetry must not match");
        require(pmod_ssd_live_ports_match(0, -1, lv),
                "JA single-header configured vs JA+Detached telemetry must match");
        lv.dual_port = 1u;
        require(pmod_ssd_live_ports_match(0, 1, lv),
                "JA+JB configured vs JA+JB telemetry must match");
        require(!pmod_ssd_live_ports_match(0, -1, lv),
                "JA single-header configured vs JA+JB telemetry must not match");
        require(!pmod_ssd_live_ports_match(-1, -1, lv),
                "detached SSD must never match live telemetry");
    }

    // 2c. Hand-edited float syntax inside bench3d also parses cleanly
    const std::string hand_float_json = R"JSON({
      "schema_version": 1,
      "profile": "pl",
      "switches": 12,
      "bench3d": {
        "version": 1,
        "camera": { "yaw_deg": 26.5, "pitch_deg": 35.25, "distance_mm": 474.5 },
        "pmod_cards": { "oled_port": 0, "acl_port": 2, "acl_pitch_deg": -15.5, "acl_roll_deg": 10.25 }
      }
    })JSON";
    Workspace3dConfig hand{};
    require(parse_workspace3d_json(hand_float_json, hand, err),
            "hand-edited float bench3d JSON failed: " + err);
    require(hand.has_3d_state && !hand.has_ssd_port && hand.base.switches == 12u &&
            approx(hand.camera.yaw_deg, 26.5f, 1e-3f) &&
            approx(hand.pmod_cards.acl_pitch_deg, -15.5f, 1e-3f),
            "hand-edited float values mismatch");

    // 2d. Atomic save/load file round-trip
    std::string tmpl = (std::filesystem::temp_directory_path() / "vzlab_ws3d_test_XXXXXX").string();
    char* created = ::mkdtemp(tmpl.data());
    require(created != nullptr, "mkdtemp failed for workspace3d test");
    const std::filesystem::path ws_path = std::filesystem::path(created) / "session.vzlab.json";
    struct WsCleanup {
        std::filesystem::path dir;
        ~WsCleanup() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } cleanup{std::filesystem::path(created)};
    require(save_workspace3d_file(ws_path, cfg, err), "save_workspace3d_file failed: " + err);
    struct stat ws_st{};
    require(::lstat(ws_path.c_str(), &ws_st) == 0 && S_ISREG(ws_st.st_mode),
            "saved workspace3d file must be a regular file");
    require((ws_st.st_mode & 0777u) == 0600u,
            "saved workspace3d file must have exclusive 0600 permissions");
    Workspace3dConfig loaded{};
    require(load_workspace3d_file(ws_path, loaded, err), "load_workspace3d_file failed: " + err);
    require(loaded.has_3d_state && loaded.pmod_cards.acl_port == 3 && loaded.pmod_cards.oled_port == 1,
            "file round-trip mismatch");

    // 3. Negative validation checks
    auto expect_reject = [&](std::string_view bad_json, std::string_view label) {
        Workspace3dConfig bad_out{};
        std::string bad_err;
        require(!parse_workspace3d_json(bad_json, bad_out, bad_err) && !bad_err.empty(),
                "expected rejection for: " + std::string(label));
    };

    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":2,"acl_port":2}}})",
                  "port collision oled==acl");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":0,"ssd_port":0}}})",
                  "port collision oled==ssd");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"acl_port":1,"ssd_port":0,"ssd_dual_port":1}}})",
                  "port collision acl==ssd_dual");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"ssd_port":0,"ssd_dual_port":2}}})",
                  "invalid dual SSD pair JA+JC");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"ssd_port":-1,"ssd_dual_port":1}}})",
                  "ssd_dual_port without ssd_port");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":4}}})",
                  "oled_port out of range");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"oled_port":18446744073709551615}}})",
                  "oled_port UINT64_MAX must not wrap to -1");
    expect_reject(R"({"schema_version":1,"bench3d":{"version":1},"bench3d":{"version":1}})",
                  "duplicate root bench3d key");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"acl_pitch_deg":95.0}}})",
                  "acl_pitch_deg > 90");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"pitch_deg":120.0}}})",
                  "camera pitch_deg > 90");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"distance_mm":1e309}}})",
                  "overflow/Inf float");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"yaw_deg":"NaN"}}})",
                  "NaN string for numeric field");
    expect_reject(R"({"schema_version":1,"bench3d":{"probed_pmod_nets":[26]}})",
                  "probed net < 27");
    expect_reject(R"({"schema_version":1,"bench3d":{"probed_pmod_nets":[59]}})",
                  "probed net > 58");
    expect_reject(R"({"schema_version":1,"bench3d":{"probed_pmod_nets":[27,28,29,30,31,32,33,34,35,36,37,38,39,40,41,42,43]}})",
                  "probed_pmod_nets > 16");

    // 3b. Unicode escape & surrogate pair decoding + malformed escape/control rejection
    {
        // Escaped key "\u0061cl_port": 2 restores ACL on JC (port 2), and valid UTF-16 surrogate pair decodes cleanly
        const std::string esc_json =
            "{\"schema_version\":1,\"profile\":\"pl\",\"bench3d\":{"
            "\"note\":\"\\uD83D\\uDE80\","
            "\"pmod_cards\":{\"\\u0061cl_port\":2,\"oled_port\":0}"
            "}}";
        Workspace3dConfig esc_out{};
        std::string esc_err;
        require(parse_workspace3d_json(esc_json, esc_out, esc_err),
                "escaped key / UTF-16 surrogate pair JSON must parse: " + esc_err);
        require(esc_out.has_3d_state && esc_out.pmod_cards.acl_port == 2 && esc_out.pmod_cards.oled_port == 0,
                "escaped key \\u0061cl_port failed to restore acl_port=2");
    }
    expect_reject(R"({"schema_version":1,"bench3d":{"note":"\uD83D"}})",
                  "unpaired high surrogate");
    expect_reject(R"({"schema_version":1,"bench3d":{"note":"\uD83D\u0041"}})",
                  "high surrogate followed by non-low surrogate");
    expect_reject(R"({"schema_version":1,"bench3d":{"note":"\uDC00"}})",
                  "unpaired low surrogate");
    expect_reject(R"({"schema_version":1,"bench3d":{"note":"\u00GG"}})",
                  "invalid hex digits in unicode escape");
    expect_reject(R"({"schema_version":1,"bench3d":{"pmod_cards":{"acl\_port":2}}})",
                  "invalid escape sequence acl\\_port");
    expect_reject("{\"schema_version\":1,\"bench3d\":{\"note\":\"bad\x01" "ctrl\"}}",
                  "unescaped control character in JSON string");

    // 3c. Unified camera range boundary round-trips + out-of-range rejection
    {
        Workspace3dConfig min_cfg{};
        min_cfg.has_3d_state = true;
        min_cfg.camera = {kCamTargetMinMm, kCamTargetMinMm, kCamTargetMinMm,
                          kCamYawMinDeg, kCamPitchMinDeg, kCamDistanceMinMm,
                          kCamFovMinDeg, false, kCamPresetMin};
        Workspace3dConfig min_rt{};
        require(parse_workspace3d_json(serialize_workspace3d_json(min_cfg), min_rt, err),
                "camera min boundary round-trip failed: " + err);
        require(approx(min_rt.camera.target_x_mm, kCamTargetMinMm, 1e-2f) &&
                approx(min_rt.camera.yaw_deg, kCamYawMinDeg, 1e-2f) &&
                approx(min_rt.camera.pitch_deg, kCamPitchMinDeg, 1e-2f) &&
                approx(min_rt.camera.distance_mm, kCamDistanceMinMm, 1e-2f) &&
                approx(min_rt.camera.fov_deg, kCamFovMinDeg, 1e-2f) &&
                min_rt.camera.preset == kCamPresetMin,
                "camera min boundary values mismatch");

        Workspace3dConfig max_cfg{};
        max_cfg.has_3d_state = true;
        max_cfg.camera = {kCamTargetMaxMm, kCamTargetMaxMm, kCamTargetMaxMm,
                          kCamYawMaxDeg, kCamPitchMaxDeg, kCamDistanceMaxMm,
                          kCamFovMaxDeg, true, kCamPresetMax};
        Workspace3dConfig max_rt{};
        require(parse_workspace3d_json(serialize_workspace3d_json(max_cfg), max_rt, err),
                "camera max boundary round-trip failed: " + err);
        require(approx(max_rt.camera.target_x_mm, kCamTargetMaxMm, 1e-2f) &&
                approx(max_rt.camera.yaw_deg, kCamYawMaxDeg, 1e-2f) &&
                approx(max_rt.camera.pitch_deg, kCamPitchMaxDeg, 1e-2f) &&
                approx(max_rt.camera.distance_mm, kCamDistanceMaxMm, 1e-2f) &&
                approx(max_rt.camera.fov_deg, kCamFovMaxDeg, 1e-2f) &&
                max_rt.camera.preset == kCamPresetMax,
                "camera max boundary values mismatch");
    }
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"target_x_mm":750.0}}})",
                  "camera target_x_mm > 500");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"target_z_mm":-750.0}}})",
                  "camera target_z_mm < -500");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"pitch_deg":4.9}}})",
                  "camera pitch_deg < 5.0");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"distance_mm":29.0}}})",
                  "camera distance_mm < 30.0");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"distance_mm":2001.0}}})",
                  "camera distance_mm > 2000.0");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"fov_deg":9.9}}})",
                  "camera fov_deg < 10.0");
    expect_reject(R"({"schema_version":1,"bench3d":{"camera":{"fov_deg":90.1}}})",
                  "camera fov_deg > 90.0");

    // 3d. File loader hardening: non-blocking FIFO rejection, ELOOP symlink loop, >1 MiB size cap
    {
        const auto fifo_path = cleanup.dir / "nonreg.fifo";
        require(::mkfifo(fifo_path.c_str(), 0600) == 0, "mkfifo failed for workspace3d FIFO test");
        Workspace3dConfig bad_out{};
        std::string bad_err;
        require(!load_workspace3d_file(fifo_path, bad_out, bad_err) && !bad_err.empty(),
                "load_workspace3d_file must reject FIFO without blocking");

        const auto loop_a = cleanup.dir / "loop_a.json";
        const auto loop_b = cleanup.dir / "loop_b.json";
        require(::symlink("loop_b.json", loop_a.c_str()) == 0 &&
                ::symlink("loop_a.json", loop_b.c_str()) == 0,
                "symlink setup failed for ELOOP test");
        bad_err.clear();
        require(!load_workspace3d_file(loop_a, bad_out, bad_err) && !bad_err.empty(),
                "load_workspace3d_file must return false without throwing on ELOOP symlink loop");

        const auto big_path = cleanup.dir / "oversized.json";
        const std::string valid_json = serialize_workspace3d_json(cfg);
        require(valid_json.size() < kMaxWorkspace3dBytes, "valid workspace3d fixture must be below size cap");
        {
            std::ofstream ofs(big_path, std::ios::binary | std::ios::trunc);
            require(ofs.is_open(), "failed to create unpadded valid workspace3d test file");
            ofs.write(valid_json.data(), static_cast<std::streamsize>(valid_json.size()));
            require(bool(ofs), "failed writing unpadded valid workspace3d test file");
        }
        Workspace3dConfig valid_out{};
        bad_err.clear();
        require(load_workspace3d_file(big_path, valid_out, bad_err),
                "unpadded valid workspace3d file must load cleanly: " + bad_err);
        require(valid_out.has_3d_state && valid_out.pmod_cards.acl_port == 3,
                "unpadded valid workspace3d round-trip mismatch");

        {
            std::ofstream ofs(big_path, std::ios::binary | std::ios::trunc);
            require(ofs.is_open(), "failed to create oversized workspace3d test file");
            ofs.write(valid_json.data(), static_cast<std::streamsize>(valid_json.size()));
            const std::size_t target_size = kMaxWorkspace3dBytes + 128u;
            const std::size_t pad_needed = target_size - valid_json.size();
            const std::string pad(pad_needed, ' ');
            ofs.write(pad.data(), static_cast<std::streamsize>(pad.size()));
            require(bool(ofs), "failed writing padded oversized workspace3d test file");
        }
        bad_err.clear();
        require(!load_workspace3d_file(big_path, bad_out, bad_err) &&
                bad_err.find("exceeds maximum") != std::string::npos,
                "load_workspace3d_file must reject padded valid JSON > kMaxWorkspace3dBytes with size diagnostic, got: " + bad_err);
    }

    std::cout << "PASS bench3d.workspace3d\n";
}

void test_pmod_cards_geometry() {
    // 1. Validate OLED and ACL procedural meshes
    const PmodCardMesh oled_mesh = generate_pmod_oled_card_mesh();
    const PmodCardMesh acl_mesh = generate_pmod_acl_card_mesh();

    auto validate_card_mesh = [](const PmodCardMesh& m, uint16_t expected_pid, bool expect_glass) {
        require(!m.vertices.empty() && !m.indices.empty(), "empty Pmod card mesh");
        require((m.indices.size() % 3u) == 0u, "card indices not divisible by 3");
        require(m.body.index_count > 0u && (m.body.index_count % 3u) == 0u, "invalid body DrawRange");
        require(m.body.index_offset + m.body.index_count <= m.indices.size(), "body DrawRange OOB");
        require(m.body.owner_part_id == expected_pid, "body owner_part_id mismatch");
        for (uint32_t idx : m.indices) {
            require(idx < m.vertices.size(), "card index out of bounds");
        }
        if (expect_glass) {
            require(m.glass.kind == SubmeshKind::OledGlass && m.glass.index_count == 6u,
                    "OLED glass DrawRange must be a 2-triangle quad (6 indices)");
            require(m.glass.index_offset + m.glass.index_count <= m.indices.size(), "glass DrawRange OOB");
            require(m.glass.owner_part_id == expected_pid, "glass owner_part_id mismatch");
            float min_u = 1e9f, max_u = -1e9f, min_v = 1e9f, max_v = -1e9f;
            for (uint32_t i = 0u; i < m.glass.index_count; ++i) {
                const uint32_t vidx = m.indices[m.glass.index_offset + i];
                require(vidx < m.vertices.size(), "OLED glass index out of bounds");
                const Vertex& v = m.vertices[vidx];
                min_u = std::min(min_u, v.uv.x);
                max_u = std::max(max_u, v.uv.x);
                min_v = std::min(min_v, v.uv.y);
                max_v = std::max(max_v, v.uv.y);
            }
            require(approx(min_u, 0.0f) && approx(max_u, 1.0f) &&
                    approx(min_v, 0.0f) && approx(max_v, 1.0f),
                    "OLED glass quad UVs must span exact [0..1]");
        } else {
            require(m.glass.index_count == 0u, "ACL card must not have glass indices");
        }
        for (const auto& v : m.vertices) {
            require(std::isfinite(v.pos.x) && std::isfinite(v.pos.y) && std::isfinite(v.pos.z),
                    "non-finite card vertex position");
            require(approx(length(v.normal), 1.0f, 1e-3f), "card vertex normal not unit length");
            require(v.part_id == expected_pid, "card vertex part_id mismatch");
        }
    };

    validate_card_mesh(oled_mesh, kPmodCardPartIdOled, true);
    validate_card_mesh(acl_mesh, kPmodCardPartIdAcl, false);

    // 1b. Validate Pmod SSD procedural mesh (body + 14 segment DrawRanges)
    const PmodSsdCardMesh ssd_mesh = generate_pmod_ssd_card_mesh();
    require(!ssd_mesh.vertices.empty() && !ssd_mesh.indices.empty(), "empty SSD card mesh");
    require((ssd_mesh.indices.size() % 3u) == 0u, "SSD indices not divisible by 3");
    require(ssd_mesh.body.index_count > 0u && ssd_mesh.body.owner_part_id == kPmodCardPartIdSsd,
            "invalid SSD body DrawRange");
    for (std::size_t i = 0u; i < 14u; ++i) {
        const auto& sr = ssd_mesh.seg_ranges[i];
        require(sr.kind == SubmeshKind::LedLens && sr.index_count > 0u &&
                (sr.index_count % 3u) == 0u && sr.owner_part_id == kPmodCardPartIdSsd &&
                sr.index_offset + sr.index_count <= ssd_mesh.indices.size(),
                "invalid SSD segment DrawRange");
    }
    for (const auto& v : ssd_mesh.vertices) {
        require(std::isfinite(v.pos.x) && std::isfinite(v.pos.y) && std::isfinite(v.pos.z),
                "non-finite SSD vertex");
        require(approx(length(v.normal), 1.0f, 1e-3f), "SSD vertex normal not unit");
        require(v.part_id == kPmodCardPartIdSsd, "SSD vertex part_id mismatch");
    }

    // 2. Verify exact mount positions & outward directions on all 4 headers JA..JD
    require(!pmod_card_mount(-1).has_value() && !pmod_card_mount(4).has_value(),
            "invalid port indices must return nullopt");
    for (int port = 0; port < 4; ++port) {
        const auto m = pmod_card_mount(port);
        require(m.has_value(), "missing mount for port " + std::to_string(port));
        require(m->header_part_id == static_cast<uint32_t>(28 + port), "header_part_id mismatch");
        require(approx(m->origin_mm.y, 4.35f, 1e-3f), "mount y must match receptacle center 4.35 mm");
        if (port <= 1) {
            // JA/JB along bottom edge -> outward +Z
            require(approx(m->outward_dir.x, 0.0f) && approx(m->outward_dir.z, 1.0f),
                    "JA/JB outward_dir must be +Z");
        } else {
            // JC/JD along left edge (yaw=-90) -> outward -X
            require(approx(m->outward_dir.x, -1.0f) && approx(m->outward_dir.z, 0.0f),
                    "JC/JD outward_dir must be -X");
        }
        const auto otf = pmod_oled_card_transform(port);
        const auto atf = pmod_acl_card_transform(port, 30.0f, -20.0f);
        require(otf.has_value() && atf.has_value(), "card transforms must succeed for port");
        require(approx(length(otf->obb.axis_x), 1.0f) && approx(length(otf->obb.axis_y), 1.0f) &&
                approx(length(otf->obb.axis_z), 1.0f), "OLED OBB axes not unit");
        require(approx(dot(atf->obb.axis_x, atf->obb.axis_y), 0.0f) &&
                approx(dot(atf->obb.axis_y, atf->obb.axis_z), 0.0f) &&
                approx(dot(atf->obb.axis_x, atf->obb.axis_z), 0.0f),
                "tilted ACL OBB axes not orthogonal");
    }

    // 3. Ray-vs-OBB picking for plugged-in OLED (JB=1) and tilted ACL (JD=3)
    const auto oled_jb = pmod_oled_card_transform(1);
    const auto acl_jd = pmod_acl_card_transform(3, 35.0f, -25.0f);
    require(oled_jb.has_value() && acl_jd.has_value(), "transforms required");

    PmodCardHit hit{};
    // Top-down ray aimed straight at OLED center
    require(pick_pmod_cards({oled_jb->obb.center.x, 80.0f, oled_jb->obb.center.z},
                            {0.0f, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "expected ray hit on Pmod OLED card");
    require(hit.part_id == kPmodCardPartIdOled && hit.port == 1u && hit.t_hit > 0.0f,
            "OLED ray hit fields mismatch");

    // Top-down ray aimed straight at tilted ACL center
    require(pick_pmod_cards({acl_jd->obb.center.x, 80.0f, acl_jd->obb.center.z},
                            {0.0f, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "expected ray hit on tilted Pmod ACL card");
    require(hit.part_id == kPmodCardPartIdAcl && hit.port == 3u && hit.t_hit > 0.0f,
            "tilted ACL ray hit fields mismatch");

    // Verify off-card ray misses cleanly
    require(!pick_pmod_cards({0.0f, 80.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "board-center ray should miss Pmod cards");

    // 3a. Ray-vs-OBB picking for Pmod SSD on JA=0
    if (const auto ssd_ja = pmod_ssd_card_transform(0)) {
        require(pick_pmod_cards({ssd_ja->obb.center.x, 80.0f, ssd_ja->obb.center.z},
                                {0.0f, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit, 0),
                "expected ray hit on Pmod SSD card");
        require(hit.part_id == kPmodCardPartIdSsd && hit.port == 0u && hit.t_hit > 0.0f,
                "SSD ray hit fields mismatch");
    } else {
        require(false, "pmod_ssd_card_transform(0) failed");
    }

    // 3b. OLED dual-OBB tight picking: empty space beside narrow connector misses; connector & PCB hit
    for (int test_port : {1, 2}) {
        const auto otf = pmod_oled_card_transform(test_port);
        require(otf.has_value(), "OLED transform required for dual-OBB check");
        const Vec3 empty_pos = otf->model.transform_point({16.0f, 0.0f, 1.0f});
        const Vec3 empty_neg = otf->model.transform_point({-16.0f, 0.0f, 1.0f});
        const Vec3 conn_pt = otf->model.transform_point({0.0f, 0.0f, 1.25f});
        const Vec3 body_pt = otf->model.transform_point({16.0f, 0.0f, 12.5f});

        require(!pick_pmod_cards({empty_pos.x, 80.0f, empty_pos.z}, {0.0f, -1.0f, 0.0f}, test_port, -1, 0.0f, 0.0f, hit),
                "ray at OLED card-local (+16, 1) empty space beside connector must miss");
        require(!pick_pmod_cards({empty_neg.x, 80.0f, empty_neg.z}, {0.0f, -1.0f, 0.0f}, test_port, -1, 0.0f, 0.0f, hit),
                "ray at OLED card-local (-16, 1) empty space beside connector must miss");

        require(pick_pmod_cards({conn_pt.x, 80.0f, conn_pt.z}, {0.0f, -1.0f, 0.0f}, test_port, -1, 0.0f, 0.0f, hit),
                "ray at OLED card-local (0, 1.25) connector must hit");
        require(hit.part_id == kPmodCardPartIdOled && hit.port == static_cast<uint8_t>(test_port),
                "OLED connector hit metadata mismatch");

        require(pick_pmod_cards({body_pt.x, 80.0f, body_pt.z}, {0.0f, -1.0f, 0.0f}, test_port, -1, 0.0f, 0.0f, hit),
                "ray at OLED card-local (16, 12.5) PCB body must hit");
        require(hit.part_id == kPmodCardPartIdOled && hit.port == static_cast<uint8_t>(test_port),
                "OLED PCB body hit metadata mismatch");
    }

    // Verify NaN/Inf ray origin/direction are rejected cleanly
    const float qnan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    require(!pick_pmod_cards({qnan, 80.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "NaN ray_origin must return false");
    require(!pick_pmod_cards({0.0f, 80.0f, 0.0f}, {qnan, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "NaN ray_dir must return false");
    require(!pick_pmod_cards({inf, 80.0f, 0.0f}, {0.0f, -1.0f, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "Inf ray_origin must return false");
    require(!pick_pmod_cards({0.0f, 80.0f, 0.0f}, {0.0f, -inf, 0.0f}, 1, 3, 35.0f, -25.0f, hit),
            "Inf ray_dir must return false");

    // 4. Drag delta helper clamping & NaN safety
    float pitch = 0.0f;
    float roll = 0.0f;
    apply_acl_drag_delta(1000.0f, -1000.0f, pitch, roll);
    require(approx(pitch, 85.0f) && approx(roll, 85.0f), "drag must clamp to +85 deg");
    apply_acl_drag_delta(-2000.0f, 2000.0f, pitch, roll);
    require(approx(pitch, -85.0f) && approx(roll, -85.0f), "drag must clamp to -85 deg");
    apply_acl_drag_delta(std::numeric_limits<float>::quiet_NaN(), 10.0f, pitch, roll);
    require(approx(pitch, -85.0f) && approx(roll, -85.0f), "NaN drag must be ignored");

    // 5. Verify golden ZedBoard mesh (SW8 power-slider split) & silkscreen hashes
    constexpr uint64_t kExpectedMeshHash = 0x6e840943c63e6b39ULL; // PR 3b: SW0..7 actuator contrast
    constexpr uint64_t kExpectedSilk512Hash = 0x844eab783870257dULL;
    require(hash_mesh(generate_zedboard_mesh()) == kExpectedMeshHash,
            "golden ZedBoard mesh hash regressed");
    require(bake_pcb_textures(512u).hash() == kExpectedSilk512Hash,
            "golden ZedBoard silkscreen hash regressed");

    // 6. PmodCardCommandTracker rollback / last-accepted-state & visual-fallback regression tests
    {
        PmodCardCommandTracker tracker;
        const PmodCardTrackedState detached{};

        // Move ACL to JA (-1, 0) with custom kinematics -> transient Status::again, then accepted
        const PmodCardTrackedState st_ja{
            -1, 0, 12.5f, -7.25f, 45.0f, false, true, 1.75f, 32.5f,
        };
        tracker.mark_edited();
        tracker.record_enqueued(st_ja);
        auto res = tracker.on_reply(false, true, false, false, detached); // transient Status::again
        require(!res.should_rollback && !res.request_resync && tracker.pending_count() == 1u &&
                !tracker.last_accepted_state().has_value(),
                "transient again reply must keep entry queued without mutating accepted state");
        res = tracker.on_reply(true, false, false, false, detached);
        require(!res.should_rollback && tracker.empty() &&
                tracker.last_accepted_state().has_value() &&
                *tracker.last_accepted_state() == st_ja,
                "accepted JA move must record full PmodCardTrackedState");

        // Move ACL to JB (-1, 1) with distinct kinematics (incl. free_fall=true) -> accepted
        const PmodCardTrackedState st_jb{
            0, 1, -18.0f, 24.5f, -90.0f, true, false, 0.85f, 60.0f,
        };
        tracker.mark_edited();
        tracker.record_enqueued(st_jb);
        res = tracker.on_reply(true, false, false, false, st_ja);
        require(!res.should_rollback && tracker.empty() &&
                tracker.last_accepted_state().has_value() &&
                *tracker.last_accepted_state() == st_jb,
                "accepted JB move must update last_accepted_state to full JB state");

        // Immediately submit combined port + kinematics edit -> rejected while visual fallback lags at stale JA
        const PmodCardTrackedState st_jc_rejected{
            3, 2, 55.0f, -40.0f, 135.0f, false, true, 3.25f, 88.0f,
        };
        tracker.mark_edited();
        tracker.record_enqueued(st_jc_rejected);
        res = tracker.on_reply(false, false, false, false, st_ja);
        require(res.should_rollback && !res.request_resync &&
                res.restore_state == st_jb &&
                res.restore_state.oled_port == 0 && res.restore_state.acl_port == 1 &&
                approx(res.restore_state.acl_pitch_deg, -18.0f) &&
                approx(res.restore_state.acl_roll_deg, 24.5f) &&
                approx(res.restore_state.acl_yaw_deg, -90.0f) &&
                res.restore_state.acl_free_fall == true &&
                res.restore_state.acl_vibration == false &&
                approx(res.restore_state.acl_vib_amp_g, 0.85f) &&
                approx(res.restore_state.acl_vib_freq_hz, 60.0f),
                "rejected combined command must restore full last accepted JB ports & kinematics, not stale visual JA");

        // Older rejection while a newer local edit exists (not yet queued) -> preserve edit & request resync
        tracker.mark_edited();
        tracker.record_enqueued(st_jc_rejected);
        tracker.mark_edited(); // newer edit not yet queued
        res = tracker.on_reply(false, false, false, false, st_ja);
        require(!res.should_rollback && res.request_resync,
                "older rejection with newer unqueued edit must preserve edit and request resync");

        // Older rejection while newer local edit IS already queued -> no rollback, no redundant resync
        const PmodCardTrackedState st_jd{
            -1, 3, 5.0f, -5.0f, 0.0f, false, false, 0.25f, 12.0f,
        };
        tracker.mark_edited();
        tracker.record_enqueued(st_jc_rejected);
        tracker.mark_edited();
        tracker.record_enqueued(st_jd);
        res = tracker.on_reply(false, false, false, false, st_ja);
        require(!res.should_rollback && !res.request_resync && tracker.pending_count() == 1u,
                "older rejection with newer queued edit must neither roll back nor flag resync");
        (void)tracker.on_reply(true, false, false, false, st_ja);

        // Rejection while pending_sync is already true -> no rollback
        tracker.mark_edited();
        tracker.record_enqueued(PmodCardTrackedState{0, 3});
        res = tracker.on_reply(false, false, true, true, st_ja);
        require(!res.should_rollback && !res.request_resync,
                "rejection while pending_sync is active must not roll back");

        // First-ever rejection after reset() (no last_accepted_state) with visual packet validation
        tracker.reset();
        require(tracker.empty() && !tracker.last_accepted_state().has_value(),
                "reset() must clear queued entries and last_accepted_state");

        // 6a. Legacy zero-filled visual packet (neither kVisualFlagOled1Valid nor kVisualFlagPmodAclValid) -> detached (-1, -1)
        {
            vzlab::ipc::BoardVisualState unvalidated_zero{};
            unvalidated_zero.flags = vzlab::ipc::kVisualFlagValid; // both OLED1 and ACL flags intentionally unset
            unvalidated_zero.pmod_acl.oled_port = 0u;
            unvalidated_zero.pmod_acl.acl_port = 0u;
            unvalidated_zero.pmod_acl.pitch_cdeg = 2500;
            const PmodCardTrackedState fb_zero = pmod_card_visual_fallback(true, unvalidated_zero);
            require(fb_zero == detached,
                    "legacy zero-filled visual packet must decode to detached default state");
            tracker.mark_edited();
            tracker.record_enqueued(PmodCardTrackedState{1, 2});
            res = tracker.on_reply(false, false, false, false, fb_zero);
            require(res.should_rollback && !res.request_resync &&
                    res.restore_state == detached &&
                    res.restore_state.oled_port == -1 && res.restore_state.acl_port == -1,
                    "first-ever rejection with legacy zero-filled visual packet must roll back to (-1, -1)");

            // Distinct ports with both OLED1 and ACL flags clear must also decode to detached (-1, -1)
            vzlab::ipc::BoardVisualState unvalidated_distinct{};
            unvalidated_distinct.flags = vzlab::ipc::kVisualFlagValid;
            unvalidated_distinct.pmod_acl.oled_port = 0u;
            unvalidated_distinct.pmod_acl.acl_port = 1u;
            require(pmod_card_visual_fallback(true, unvalidated_distinct) == detached,
                    "visual packet with neither OLED1 nor ACL validity flag must decode to detached (-1, -1)");
        }

        // 6b. OLED-only visual packet (kVisualFlagOled1Valid set, kVisualFlagPmodAclValid clear) -> preserves oled_port, default ACL kinematics
        {
            vzlab::ipc::BoardVisualState oled_only_vis{};
            oled_only_vis.flags = vzlab::ipc::kVisualFlagValid | vzlab::ipc::kVisualFlagOled1Valid;
            oled_only_vis.pmod_acl.oled_port = 1u;
            oled_only_vis.pmod_acl.acl_port = 0u; // unvalidated ACL port must be ignored
            oled_only_vis.pmod_acl.pitch_cdeg = 3200;
            oled_only_vis.pmod_acl.roll_cdeg = -1500;
            oled_only_vis.pmod_acl.yaw_cdeg = 9000;
            oled_only_vis.pmod_acl.flags =
                vzlab::ipc::kPmodAclVisualFreeFall | vzlab::ipc::kPmodAclVisualVibration;
            const PmodCardTrackedState fb_oled_only = pmod_card_visual_fallback(true, oled_only_vis);
            PmodCardTrackedState expected_oled_only{};
            expected_oled_only.oled_port = 1;
            expected_oled_only.acl_port = -1;
            require(fb_oled_only == expected_oled_only,
                    "OLED-only visual packet must restore oled_port=1, acl_port=-1, and default ACL kinematics");
            tracker.mark_edited();
            tracker.record_enqueued(PmodCardTrackedState{2, 3});
            res = tracker.on_reply(false, false, false, false, fb_oled_only);
            require(res.should_rollback && !res.request_resync &&
                    res.restore_state == expected_oled_only &&
                    res.restore_state.oled_port == 1 && res.restore_state.acl_port == -1 &&
                    approx(res.restore_state.acl_pitch_deg, 0.0f) &&
                    approx(res.restore_state.acl_roll_deg, 0.0f) &&
                    approx(res.restore_state.acl_yaw_deg, 0.0f) &&
                    !res.restore_state.acl_free_fall && !res.restore_state.acl_vibration &&
                    approx(res.restore_state.acl_vib_amp_g, 0.25f) &&
                    approx(res.restore_state.acl_vib_freq_hz, 12.0f),
                    "first-ever rejection on OLED-only visual packet must restore oled_port=1 and detached default ACL");
        }

        // 6c. Colliding equal ports with both kVisualFlagOled1Valid and kVisualFlagPmodAclValid set -> must restore detached (-1, -1)
        {
            vzlab::ipc::BoardVisualState colliding_vis{};
            colliding_vis.flags = vzlab::ipc::kVisualFlagValid |
                                  vzlab::ipc::kVisualFlagOled1Valid |
                                  vzlab::ipc::kVisualFlagPmodAclValid;
            colliding_vis.pmod_acl.oled_port = 2u;
            colliding_vis.pmod_acl.acl_port = 2u;
            colliding_vis.pmod_acl.pitch_cdeg = 1500;
            const PmodCardTrackedState fb_colliding = pmod_card_visual_fallback(true, colliding_vis);
            require(fb_colliding == detached,
                    "visual packet with colliding equal ports must decode to detached default state");
            tracker.mark_edited();
            tracker.record_enqueued(PmodCardTrackedState{1, 2});
            res = tracker.on_reply(false, false, false, false, fb_colliding);
            require(res.should_rollback && res.restore_state == detached &&
                    res.restore_state.oled_port == -1 && res.restore_state.acl_port == -1,
                    "first-ever rejection with colliding visual ports must roll back to (-1, -1)");
        }

        // 6d. Validated distinct visual packet (both flags set) -> restores valid ports & kinematics
        {
            vzlab::ipc::BoardVisualState valid_vis{};
            valid_vis.flags = vzlab::ipc::kVisualFlagValid |
                              vzlab::ipc::kVisualFlagOled1Valid |
                              vzlab::ipc::kVisualFlagPmodAclValid;
            valid_vis.pmod_acl.oled_port = 0u;
            valid_vis.pmod_acl.acl_port = 3u;
            valid_vis.pmod_acl.pitch_cdeg = 1525;
            valid_vis.pmod_acl.roll_cdeg = -2250;
            valid_vis.pmod_acl.yaw_cdeg = 4500;
            valid_vis.pmod_acl.flags =
                vzlab::ipc::kPmodAclVisualFreeFall | vzlab::ipc::kPmodAclVisualVibration;
            const PmodCardTrackedState fb_valid = pmod_card_visual_fallback(true, valid_vis);
            tracker.mark_edited();
            tracker.record_enqueued(PmodCardTrackedState{1, 2});
            res = tracker.on_reply(false, false, false, false, fb_valid);
            require(res.should_rollback && !res.request_resync &&
                    res.restore_state.oled_port == 0 && res.restore_state.acl_port == 3 &&
                    approx(res.restore_state.acl_pitch_deg, 15.25f) &&
                    approx(res.restore_state.acl_roll_deg, -22.50f) &&
                    approx(res.restore_state.acl_yaw_deg, 45.0f) &&
                    res.restore_state.acl_free_fall == true &&
                    res.restore_state.acl_vibration == true,
                    "first-ever rejection with validated distinct visual packet must restore ports and kinematics");

            // ACL-only packet (kVisualFlagPmodAclValid set, kVisualFlagOled1Valid clear) -> ignores unvalidated oled_port
            vzlab::ipc::BoardVisualState acl_only_vis = valid_vis;
            acl_only_vis.flags = vzlab::ipc::kVisualFlagValid | vzlab::ipc::kVisualFlagPmodAclValid;
            const PmodCardTrackedState fb_acl_only = pmod_card_visual_fallback(true, acl_only_vis);
            require(fb_acl_only.oled_port == -1 && fb_acl_only.acl_port == 3 &&
                    approx(fb_acl_only.acl_pitch_deg, 15.25f) &&
                    approx(fb_acl_only.acl_roll_deg, -22.50f) &&
                    approx(fb_acl_only.acl_yaw_deg, 45.0f) &&
                    fb_acl_only.acl_free_fall == true &&
                    fb_acl_only.acl_vibration == true,
                    "ACL-only visual packet must ignore unvalidated oled_port while preserving ACL port and kinematics");

            // 6e. No visual state (has_visual_state=false) -> falls back to detached (-1, -1)
            const PmodCardTrackedState fb_none = pmod_card_visual_fallback(false, valid_vis);
            require(fb_none == detached,
                    "has_visual_state=false must decode to detached default state");
            tracker.mark_edited();
            tracker.record_enqueued(PmodCardTrackedState{1, 2});
            res = tracker.on_reply(false, false, false, false, fb_none);
            require(res.should_rollback && res.restore_state == detached &&
                    res.restore_state.oled_port == -1 && res.restore_state.acl_port == -1,
                    "first-ever rejection with no visual state must fall back to (-1, -1)");
        }

        // 6f. Shared normalize_pmod_card_state() clamping, port bounds/collision, and NaN/Inf defaults
        {
            PmodCardTrackedState hi{};
            hi.oled_port = 9;
            hi.acl_port = 2;
            hi.acl_pitch_deg = 120.0f;
            hi.acl_roll_deg = -140.0f;
            hi.acl_yaw_deg = 270.0f;
            hi.acl_free_fall = true;
            hi.acl_vibration = true;
            hi.acl_vib_amp_g = 32.0f;
            hi.acl_vib_freq_hz = 999.0f;
            const PmodCardTrackedState norm_hi = normalize_pmod_card_state(hi);
            require(norm_hi.oled_port == -1 && norm_hi.acl_port == 2 &&
                    approx(norm_hi.acl_pitch_deg, 85.0f) &&
                    approx(norm_hi.acl_roll_deg, -85.0f) &&
                    approx(norm_hi.acl_yaw_deg, 180.0f) &&
                    norm_hi.acl_free_fall == true &&
                    norm_hi.acl_vibration == true &&
                    approx(norm_hi.acl_vib_amp_g, 16.0f) &&
                    approx(norm_hi.acl_vib_freq_hz, 500.0f),
                    "normalize_pmod_card_state must clamp upper bounds and detach out-of-range ports");

            PmodCardTrackedState lo{};
            lo.oled_port = 1;
            lo.acl_port = 1; // colliding with oled_port -> acl_port detaches
            lo.acl_pitch_deg = -90.0f;
            lo.acl_roll_deg = 90.0f;
            lo.acl_yaw_deg = -270.0f;
            lo.acl_vib_amp_g = -2.0f;
            lo.acl_vib_freq_hz = -10.0f;
            const PmodCardTrackedState norm_lo = normalize_pmod_card_state(lo);
            require(norm_lo.oled_port == 1 && norm_lo.acl_port == -1 &&
                    approx(norm_lo.acl_pitch_deg, -85.0f) &&
                    approx(norm_lo.acl_roll_deg, 85.0f) &&
                    approx(norm_lo.acl_yaw_deg, -180.0f) &&
                    approx(norm_lo.acl_vib_amp_g, 0.0f) &&
                    approx(norm_lo.acl_vib_freq_hz, 0.0f),
                    "normalize_pmod_card_state must clamp lower bounds and resolve port collisions");

            PmodCardTrackedState nonfinite{};
            nonfinite.oled_port = -5;
            nonfinite.acl_port = 4;
            nonfinite.acl_pitch_deg = qnan;
            nonfinite.acl_roll_deg = inf;
            nonfinite.acl_yaw_deg = -inf;
            nonfinite.acl_free_fall = false;
            nonfinite.acl_vibration = true;
            nonfinite.acl_vib_amp_g = qnan;
            nonfinite.acl_vib_freq_hz = inf;
            const PmodCardTrackedState norm_nf = normalize_pmod_card_state(nonfinite);
            require(norm_nf.oled_port == -1 && norm_nf.acl_port == -1 &&
                    approx(norm_nf.acl_pitch_deg, 0.0f) &&
                    approx(norm_nf.acl_roll_deg, 0.0f) &&
                    approx(norm_nf.acl_yaw_deg, 0.0f) &&
                    norm_nf.acl_free_fall == false &&
                    norm_nf.acl_vibration == true &&
                    approx(norm_nf.acl_vib_amp_g, 0.25f) &&
                    approx(norm_nf.acl_vib_freq_hz, 12.0f),
                    "normalize_pmod_card_state must replace NaN/Inf fields with canonical defaults");

            // Idempotence and visual-fallback parity: out-of-range cdeg clamps to identical bounds
            vzlab::ipc::BoardVisualState clamped_vis{};
            clamped_vis.flags = vzlab::ipc::kVisualFlagValid |
                                vzlab::ipc::kVisualFlagOled1Valid |
                                vzlab::ipc::kVisualFlagPmodAclValid;
            clamped_vis.pmod_acl.oled_port = 0u;
            clamped_vis.pmod_acl.acl_port = 3u;
            clamped_vis.pmod_acl.pitch_cdeg = 9000;
            clamped_vis.pmod_acl.roll_cdeg = -9000;
            clamped_vis.pmod_acl.yaw_cdeg = 18000;
            const PmodCardTrackedState fb_clamped = pmod_card_visual_fallback(true, clamped_vis);
            require(fb_clamped == normalize_pmod_card_state(fb_clamped) &&
                    approx(fb_clamped.acl_pitch_deg, 85.0f) &&
                    approx(fb_clamped.acl_roll_deg, -85.0f) &&
                    approx(fb_clamped.acl_yaw_deg, 180.0f),
                    "pmod_card_visual_fallback must produce identically normalized bounds to enqueue/rollback");
        }

        // 6g. Scoped PmodCardCommandTracker: accepted ACL/OLED never commits unaccepted SSD;
        // domain-scoped rollback/resync isolation between ACL/OLED and SSD.
        {
            PmodCardCommandTracker scoped_tr;
            PmodCardTrackedState combined{};
            combined.oled_port = 0;
            combined.acl_port = 3;
            combined.ssd_port = 1;
            combined.ssd_dual_port = -1;
            scoped_tr.mark_edited();
            scoped_tr.record_enqueued(combined, PmodCardCmdScope::acl_oled);
            scoped_tr.record_enqueued(combined, PmodCardCmdScope::ssd);

            PmodCardTrackedState vis_empty{};
            PmodCardRejectionResult r_acc = scoped_tr.on_reply(true, false, false, false, vis_empty);
            require(!r_acc.should_rollback && scoped_tr.last_accepted_state().has_value() &&
                    scoped_tr.last_accepted_state()->oled_port == 0 &&
                    scoped_tr.last_accepted_state()->acl_port == 3 &&
                    scoped_tr.last_accepted_state()->ssd_port == -1 &&
                    scoped_tr.last_accepted_state()->ssd_dual_port == -1,
                    "accepted ACL/OLED must not commit queued SSD assignment");

            PmodCardRejectionResult r_rej = scoped_tr.on_reply(false, false, false, false, vis_empty);
            require(r_rej.should_rollback &&
                    r_rej.rollback_ssd &&
                    !r_rej.rollback_acl_oled &&
                    r_rej.restore_state.oled_port == 0 &&
                    r_rej.restore_state.acl_port == 3 &&
                    r_rej.restore_state.ssd_port == -1 &&
                    r_rej.restore_state.ssd_dual_port == -1,
                    "rejected SSD must restore prior accepted SSD while preserving accepted ACL/OLED");

            // Case B: ACL/OLED rejected first while SSD is still queued -> rolls back ACL/OLED immediately
            // without being suppressed by queued SSD, then SSD accept commits SSD alongside prior OLED.
            PmodCardCommandTracker scoped_tr2;
            PmodCardTrackedState vis_prev{};
            vis_prev.oled_port = 2;
            PmodCardTrackedState next_both{};
            next_both.oled_port = 0;
            next_both.ssd_port = 1;
            scoped_tr2.mark_edited();
            scoped_tr2.record_enqueued(next_both, PmodCardCmdScope::acl_oled);
            scoped_tr2.record_enqueued(next_both, PmodCardCmdScope::ssd);

            PmodCardRejectionResult r1 = scoped_tr2.on_reply(false, false, false, false, vis_prev);
            require(r1.should_rollback &&
                    r1.rollback_acl_oled &&
                    !r1.rollback_ssd &&
                    r1.restore_state.oled_port == 2,
                    "rejected ACL/OLED must roll back ACL/OLED immediately despite queued SSD-only command");
            PmodCardRejectionResult r2 = scoped_tr2.on_reply(true, false, false, false, vis_prev);
            require(!r2.should_rollback &&
                    scoped_tr2.last_accepted_state().has_value() &&
                    scoped_tr2.last_accepted_state()->oled_port == 2 &&
                    scoped_tr2.last_accepted_state()->ssd_port == 1,
                    "after ACL/OLED rollback + SSD accept, SSD must commit alongside previous OLED");
        }

        // 6h. Domain-scoped rollback & resync isolation regression tests (Findings 1 & 4)
        {
            // Case 1: Rejected SSD with acl_oled_pending_sync=true AND queued acl_oled-only command
            // at current rev must roll back SSD and NOT be suppressed by ACL/OLED state.
            PmodCardCommandTracker tr;
            PmodCardTrackedState ssd_prev{};
            ssd_prev.ssd_port = 0;
            PmodCardTrackedState ssd_bad{};
            ssd_bad.ssd_port = 1;
            PmodCardTrackedState oled_new{};
            oled_new.oled_port = 2;
            oled_new.ssd_port = 1;

            tr.mark_edited(PmodCardCmdScope::ssd);
            tr.record_enqueued(ssd_bad, PmodCardCmdScope::ssd);
            tr.mark_edited(PmodCardCmdScope::acl_oled);
            tr.record_enqueued(oled_new, PmodCardCmdScope::acl_oled);

            const PmodCardRejectionResult r_ssd = tr.on_reply(false, false, true, false, ssd_prev);
            require(r_ssd.should_rollback &&
                    r_ssd.rollback_ssd &&
                    !r_ssd.rollback_acl_oled &&
                    !r_ssd.resync_ssd &&
                    !r_ssd.resync_acl_oled &&
                    r_ssd.restore_state.ssd_port == 0,
                    "rejected SSD must roll back SSD despite acl_oled_pending_sync and queued ACL/OLED");

            // Case 2: Symmetrically, rejected ACL/OLED with ssd_pending_sync=true AND queued ssd-only
            // command at current rev must roll back ACL/OLED and NOT be suppressed by SSD state.
            PmodCardCommandTracker tr_sym;
            PmodCardTrackedState acl_prev{};
            acl_prev.oled_port = 3;
            PmodCardTrackedState acl_bad{};
            acl_bad.oled_port = 0;
            PmodCardTrackedState ssd_new{};
            ssd_new.oled_port = 0;
            ssd_new.ssd_port = 1;

            tr_sym.mark_edited(PmodCardCmdScope::acl_oled);
            tr_sym.record_enqueued(acl_bad, PmodCardCmdScope::acl_oled);
            tr_sym.mark_edited(PmodCardCmdScope::ssd);
            tr_sym.record_enqueued(ssd_new, PmodCardCmdScope::ssd);

            const PmodCardRejectionResult r_acl = tr_sym.on_reply(false, false, false, true, acl_prev);
            require(r_acl.should_rollback &&
                    r_acl.rollback_acl_oled &&
                    !r_acl.rollback_ssd &&
                    !r_acl.resync_acl_oled &&
                    !r_acl.resync_ssd &&
                    r_acl.restore_state.oled_port == 3,
                    "rejected ACL/OLED must roll back ACL/OLED despite ssd_pending_sync and queued SSD");

            // Case 3: Rejected SSD with newer unqueued SSD edit while an ACL/OLED command is at
            // queued_.back() must request SSD resync only (not suppressed by queued_.back()).
            PmodCardCommandTracker tr_resync;
            tr_resync.mark_edited(PmodCardCmdScope::ssd);
            tr_resync.record_enqueued(ssd_bad, PmodCardCmdScope::ssd);
            tr_resync.mark_edited(PmodCardCmdScope::ssd);      // newer SSD edit (unqueued)
            tr_resync.mark_edited(PmodCardCmdScope::acl_oled); // ACL/OLED edit queued at back
            tr_resync.record_enqueued(oled_new, PmodCardCmdScope::acl_oled);

            const PmodCardRejectionResult r_resync_ssd = tr_resync.on_reply(false, false, false, false, ssd_prev);
            require(!r_resync_ssd.should_rollback &&
                    r_resync_ssd.request_resync &&
                    r_resync_ssd.resync_ssd &&
                    !r_resync_ssd.resync_acl_oled,
                    "rejected SSD with newer unqueued SSD edit must request SSD resync even if ACL/OLED is at queued_.back()");

            // Case 4: Symmetrically, rejected ACL/OLED with newer unqueued ACL/OLED edit while SSD is
            // at queued_.back() must request ACL/OLED resync only.
            PmodCardCommandTracker tr_resync_acl;
            tr_resync_acl.mark_edited(PmodCardCmdScope::acl_oled);
            tr_resync_acl.record_enqueued(acl_bad, PmodCardCmdScope::acl_oled);
            tr_resync_acl.mark_edited(PmodCardCmdScope::acl_oled); // newer ACL/OLED edit (unqueued)
            tr_resync_acl.mark_edited(PmodCardCmdScope::ssd);
            tr_resync_acl.record_enqueued(ssd_new, PmodCardCmdScope::ssd);

            const PmodCardRejectionResult r_resync_acl = tr_resync_acl.on_reply(false, false, false, false, acl_prev);
            require(!r_resync_acl.should_rollback &&
                    r_resync_acl.request_resync &&
                    r_resync_acl.resync_acl_oled &&
                    !r_resync_acl.resync_ssd,
                    "rejected ACL/OLED with newer unqueued ACL/OLED edit must request ACL/OLED resync even if SSD is at queued_.back()");

            // Case 5: Rejected SSD while another SSD command at same rev is still queued waits for
            // remaining SSD command to drain, ignoring interleaved ACL/OLED completion.
            PmodCardCommandTracker tr_drain;
            tr_drain.mark_edited(PmodCardCmdScope::ssd);
            tr_drain.record_enqueued(ssd_bad, PmodCardCmdScope::ssd);
            tr_drain.record_enqueued(oled_new, PmodCardCmdScope::acl_oled);
            tr_drain.record_enqueued(ssd_bad, PmodCardCmdScope::ssd);

            const PmodCardRejectionResult r_d1 = tr_drain.on_reply(false, false, false, false, ssd_prev);
            require(!r_d1.should_rollback, "pending same-rev SSD in queue must defer SSD rollback");
            const PmodCardRejectionResult r_d2 = tr_drain.on_reply(true, false, false, false, ssd_prev);
            require(!r_d2.should_rollback, "interleaved ACL/OLED completion must not prematurely trigger SSD rollback");
            const PmodCardRejectionResult r_d3 = tr_drain.on_reply(false, false, false, false, ssd_prev);
            require(r_d3.should_rollback && r_d3.rollback_ssd && !r_d3.rollback_acl_oled &&
                    r_d3.restore_state.ssd_port == 0,
                    "draining final same-rev SSD command must trigger SSD rollback");
        }

        // 6i. Offline SSD detach intent & collision-free reconnect sync planning (Findings 2 & 3)
        {
            // Untouched default detached config must not send unsolicited SSD detach
            const PmodCardTrackedState untouched{};
            const PmodCardSyncPlan p_untouched = plan_pmod_card_reconnect_sync(untouched, false);
            require(!p_untouched.pending_acl_oled && !p_untouched.pending_ssd &&
                    !p_untouched.pending_ssd_pre_detach,
                    "untouched default config must not schedule any sync or unsolicited SSD detach");
            require(next_pmod_card_flush_step(
                        p_untouched.pending_acl_oled,
                        p_untouched.pending_ssd,
                        p_untouched.pending_ssd_pre_detach,
                        untouched.ssd_port) == PmodCardFlushStep::none,
                    "untouched default config must flush nothing");

            // Attached OLED with untouched detached SSD must not send unsolicited SSD detach
            PmodCardTrackedState oled_only{};
            oled_only.oled_port = 0;
            const PmodCardSyncPlan p_oled_only = plan_pmod_card_reconnect_sync(oled_only, false);
            require(p_oled_only.pending_acl_oled && !p_oled_only.pending_ssd &&
                    !p_oled_only.pending_ssd_pre_detach,
                    "attached OLED with untouched SSD must not schedule SSD detach");
            require(next_pmod_card_flush_step(
                        p_oled_only.pending_acl_oled,
                        p_oled_only.pending_ssd,
                        p_oled_only.pending_ssd_pre_detach,
                        oled_only.ssd_port) == PmodCardFlushStep::acl_oled,
                    "attached OLED with untouched SSD must only flush ACL/OLED");

            // Explicit offline SSD detach (ssd_port=-1, ssd_explicit_detach_intent=true) survives reconnect
            const PmodCardSyncPlan p_exp_det = plan_pmod_card_reconnect_sync(untouched, true);
            require(!p_exp_det.pending_acl_oled && p_exp_det.pending_ssd &&
                    !p_exp_det.pending_ssd_pre_detach,
                    "explicit offline SSD detach intent must schedule SSD sync on reconnect");
            require(next_pmod_card_flush_step(
                        p_exp_det.pending_acl_oled,
                        p_exp_det.pending_ssd,
                        p_exp_det.pending_ssd_pre_detach,
                        untouched.ssd_port) == PmodCardFlushStep::ssd_detach,
                    "explicit offline SSD detach must flush ssd_detach");

            // Explicit offline SSD detach with OLED=JA must flush SSD detach BEFORE ACL/OLED
            PmodCardTrackedState det_with_oled{};
            det_with_oled.oled_port = 0;
            det_with_oled.ssd_port = -1;
            const PmodCardSyncPlan p_det_oled = plan_pmod_card_reconnect_sync(det_with_oled, true);
            require(p_det_oled.pending_acl_oled && p_det_oled.pending_ssd &&
                    !p_det_oled.pending_ssd_pre_detach,
                    "explicit SSD detach + OLED=JA must schedule both without extra pre-detach");
            require(next_pmod_card_flush_step(
                        p_det_oled.pending_acl_oled,
                        p_det_oled.pending_ssd,
                        p_det_oled.pending_ssd_pre_detach,
                        det_with_oled.ssd_port) == PmodCardFlushStep::ssd_detach,
                    "explicit SSD detach must flush BEFORE ACL/OLED on reconnect");
            require(next_pmod_card_flush_step(
                        p_det_oled.pending_acl_oled,
                        false,
                        false,
                        det_with_oled.ssd_port) == PmodCardFlushStep::acl_oled,
                    "ACL/OLED must flush after explicit SSD detach completes");

            // Reconnect with OLED=JA, SSD=JB must order SSD pre-detach -> ACL/OLED -> SSD attach
            PmodCardTrackedState swap_cfg{};
            swap_cfg.oled_port = 0;
            swap_cfg.ssd_port = 1;
            PmodCardSyncPlan p_swap = plan_pmod_card_reconnect_sync(swap_cfg, false);
            require(p_swap.pending_acl_oled && p_swap.pending_ssd && p_swap.pending_ssd_pre_detach,
                    "reconnect with OLED=JA and SSD=JB must enable SSD pre-detach");
            require(next_pmod_card_flush_step(
                        p_swap.pending_acl_oled, p_swap.pending_ssd, p_swap.pending_ssd_pre_detach,
                        swap_cfg.ssd_port) == PmodCardFlushStep::ssd_pre_detach,
                    "step 1 on reconnect swap must be ssd_pre_detach");
            p_swap.pending_ssd_pre_detach = false;
            require(next_pmod_card_flush_step(
                        p_swap.pending_acl_oled, p_swap.pending_ssd, p_swap.pending_ssd_pre_detach,
                        swap_cfg.ssd_port) == PmodCardFlushStep::acl_oled,
                    "step 2 on reconnect swap must be acl_oled");
            p_swap.pending_acl_oled = false;
            require(next_pmod_card_flush_step(
                        p_swap.pending_acl_oled, p_swap.pending_ssd, p_swap.pending_ssd_pre_detach,
                        swap_cfg.ssd_port) == PmodCardFlushStep::ssd_attach,
                    "step 3 on reconnect swap must be ssd_attach");
            p_swap.pending_ssd = false;
            require(next_pmod_card_flush_step(
                        p_swap.pending_acl_oled, p_swap.pending_ssd, p_swap.pending_ssd_pre_detach,
                        swap_cfg.ssd_port) == PmodCardFlushStep::none,
                    "step 4 after reconnect swap must be none");

            // Earlier detach A ack must report an earlier ssd_rev than newer detach B
            PmodCardCommandTracker tr_det_rev;
            PmodCardTrackedState st_det{};
            PmodCardTrackedState st_att{};
            st_att.ssd_port = 1;
            tr_det_rev.mark_edited(PmodCardCmdScope::ssd);
            const uint64_t rev_a = tr_det_rev.ssd_rev();
            tr_det_rev.record_enqueued(st_det, PmodCardCmdScope::ssd);
            tr_det_rev.mark_edited(PmodCardCmdScope::ssd);
            tr_det_rev.record_enqueued(st_att, PmodCardCmdScope::ssd);
            tr_det_rev.mark_edited(PmodCardCmdScope::ssd);
            const uint64_t rev_b = tr_det_rev.ssd_rev();
            tr_det_rev.record_enqueued(st_det, PmodCardCmdScope::ssd);

            const PmodCardRejectionResult ack_a = tr_det_rev.on_reply(true, false, false, false, st_det);
            require(ack_a.acked_ssd && ack_a.acked_ssd_detached && ack_a.more_ssd_queued &&
                    ack_a.acked_ssd_rev == rev_a && ack_a.acked_ssd_rev < rev_b,
                    "earlier detach A ack must not match newer detach B revision");
            const PmodCardRejectionResult ack_att = tr_det_rev.on_reply(true, false, false, false, st_det);
            require(ack_att.acked_ssd && !ack_att.acked_ssd_detached && ack_att.more_ssd_queued,
                    "attach ack must not report detached");
            const PmodCardRejectionResult ack_b = tr_det_rev.on_reply(true, false, false, false, st_det);
            require(ack_b.acked_ssd && ack_b.acked_ssd_detached && !ack_b.more_ssd_queued &&
                    ack_b.acked_ssd_rev == rev_b,
                    "detach B ack must match detach B revision");

            // Explicit ACL/OLED release intent with SSD attach reusing JA must order acl_oled -> ssd_attach
            PmodCardTrackedState release_oled_attach_ssd{};
            release_oled_attach_ssd.ssd_port = 0;
            PmodCardSyncPlan p_rel_oled =
                plan_pmod_card_reconnect_sync(release_oled_attach_ssd, false, true);
            require(p_rel_oled.pending_acl_oled && p_rel_oled.pending_ssd &&
                    p_rel_oled.pending_ssd_pre_detach,
                    "explicit ACL/OLED release + SSD attach must schedule ACL/OLED release");
            require(next_pmod_card_flush_step(
                        p_rel_oled.pending_acl_oled, p_rel_oled.pending_ssd,
                        p_rel_oled.pending_ssd_pre_detach,
                        release_oled_attach_ssd.ssd_port) == PmodCardFlushStep::ssd_pre_detach,
                    "step 1 with explicit ACL/OLED release + SSD=JA must flush ssd_pre_detach");
            p_rel_oled.pending_ssd_pre_detach = false;
            require(next_pmod_card_flush_step(
                        p_rel_oled.pending_acl_oled, p_rel_oled.pending_ssd,
                        p_rel_oled.pending_ssd_pre_detach,
                        release_oled_attach_ssd.ssd_port) == PmodCardFlushStep::acl_oled,
                    "step 2 with explicit ACL/OLED release + SSD=JA must release ACL/OLED before ssd_attach");
            p_rel_oled.pending_acl_oled = false;
            require(next_pmod_card_flush_step(
                        p_rel_oled.pending_acl_oled, p_rel_oled.pending_ssd,
                        p_rel_oled.pending_ssd_pre_detach,
                        release_oled_attach_ssd.ssd_port) == PmodCardFlushStep::ssd_attach,
                    "step 3 after ACL/OLED release must attach SSD");
        }
    }

    std::cout << "PASS bench3d.pmod-cards-geometry (oled_tris=" << (oled_mesh.indices.size() / 3u)
              << ", acl_tris=" << (acl_mesh.indices.size() / 3u) << ")\n";
}

void test_pmod_cards_live_worker(
    const std::string& vzlabctl_override,
    const std::string& worker_override) {
    using namespace vzlab::ipc;

    // 0. Quick pack/unpack unit validation on PmodAclCommand
    {
        PmodAclCommand ok_cmd{};
        ok_cmd.acl_port = 3u;
        ok_cmd.oled_port = 1u;
        ok_cmd.flags = kPmodAclCmdKeepKinematics;
        ok_cmd.pitch_mdeg = 45000;
        ok_cmd.roll_mdeg = -30000;
        PmodAclCommand decoded{};
        require(unpack_pmod_acl_set(pack_pmod_acl_set(ok_cmd), decoded), "valid PmodAclCommand must unpack");
        require(decoded.acl_port == 3u && decoded.oled_port == 1u &&
                decoded.flags == kPmodAclCmdKeepKinematics &&
                decoded.pitch_mdeg == 45000 && decoded.roll_mdeg == -30000,
                "unpacked PmodAclCommand mismatch");

        PmodAclCommand bad = ok_cmd;
        bad.acl_port = 1u; // collides with oled_port=1
        require(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), decoded), "port collision must fail unpack");

        bad = ok_cmd;
        bad.pitch_mdeg = 95000;
        require(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), decoded), "pitch > 90000 must fail unpack");

        bad = ok_cmd;
        bad.flags = 1u << 12u;
        require(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), decoded), "unknown flags must fail unpack");

        bad = ok_cmd;
        bad.version = 99u;
        require(!unpack_pmod_acl_set(pack_pmod_acl_set(bad), decoded), "bad version must fail unpack");

        // 0b. Pack/unpack unit validation on PmodSsdCommand
        PmodSsdCommand ssd_ok{};
        ssd_ok.port = 0u;
        ssd_ok.dual_port = 1u;
        PmodSsdCommand ssd_dec{};
        require(unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_ok), ssd_dec) &&
                ssd_dec.port == 0u && ssd_dec.dual_port == 1u,
                "valid dual PmodSsdCommand must unpack");
        PmodSsdCommand ssd_single{};
        ssd_single.port = 2u;
        ssd_single.dual_port = kPmodPortDetached;
        require(unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_single), ssd_dec) &&
                ssd_dec.port == 2u && ssd_dec.dual_port == kPmodPortDetached,
                "valid single PmodSsdCommand must unpack");
        PmodSsdCommand ssd_det{};
        require(unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_det), ssd_dec) &&
                ssd_dec.port == kPmodPortDetached && ssd_dec.dual_port == kPmodPortDetached,
                "valid detached PmodSsdCommand must unpack");

        PmodSsdCommand ssd_bad = ssd_ok;
        ssd_bad.dual_port = 2u; // invalid JA+JC pair
        require(!unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_bad), ssd_dec), "JA+JC must fail unpack");
        ssd_bad = ssd_ok;
        ssd_bad.port = kPmodPortDetached; // dual_port=1 with detached port
        require(!unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_bad), ssd_dec), "detached+dual must fail unpack");
        ssd_bad = ssd_ok;
        ssd_bad.flags = 1u;
        require(!unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_bad), ssd_dec), "unknown SSD flags must fail unpack");
        ssd_bad = ssd_ok;
        ssd_bad.reserved[3] = 1u;
        require(!unpack_pmod_ssd_set(pack_pmod_ssd_set(ssd_bad), ssd_dec), "non-zero SSD reserved must fail unpack");
    }

    LiveWorkerFixture fx("vzlab_pcard", vzlabctl_override, worker_override);

    // 1. Initial BoardVisualState has both cards detached
    BoardVisualState st0{};
    fx.wait_visual([](const BoardVisualState& s) { return s.epoch >= 1u; }, st0, "initial state");
    require((st0.flags & kVisualFlagPmodAclValid) == 0u, "initial kVisualFlagPmodAclValid must be 0");
    require((st0.flags & kVisualFlagOled1Valid) == 0u, "initial kVisualFlagOled1Valid must be 0");
    require(st0.pmod_acl.acl_port == kPmodPortDetached && st0.pmod_acl.oled_port == kPmodPortDetached,
            "initial card ports must be kPmodPortDetached");

    // 1b. OLED-only attach (acl_port=detached, oled_port=1) publishes kVisualFlagOled1Valid & pmod_acl.oled_port==1
    {
        PmodAclCommand oled_only{};
        oled_only.acl_port = kPmodPortDetached;
        oled_only.oled_port = 1u;
        const Message rep = fx.send_msg(pack_pmod_acl_set(oled_only));
        require(rep.status == Status::ok, "OLED-only attach failed");
    }

    BoardVisualState st_oled_only{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st0.epoch &&
                   (s.flags & kVisualFlagOled1Valid) != 0u &&
                   (s.flags & kVisualFlagPmodAclValid) == 0u &&
                   s.pmod_acl.oled_port == 1u &&
                   s.pmod_acl.acl_port == kPmodPortDetached;
        },
        st_oled_only,
        "OLED-only attach state");

    // 2. Attach ACL on JD (port 3) and OLED on JB (port 1)
    {
        PmodAclCommand attach{};
        attach.acl_port = 3u;
        attach.oled_port = 1u;
        const Message rep = fx.send_msg(pack_pmod_acl_set(attach));
        require(rep.status == Status::ok,
                "attach kOpPmodAclSet failed: status=" + std::to_string(rep.status) +
                " diag=" + std::string(rep.diagnostic));
    }

    BoardVisualState st_att{};
    fx.wait_visual(
        [](const BoardVisualState& s) {
            return (s.flags & kVisualFlagPmodAclValid) != 0u &&
                   (s.flags & kVisualFlagOled1Valid) != 0u &&
                   s.pmod_acl.acl_port == 3u &&
                   s.pmod_acl.oled_port == 1u;
        },
        st_att,
        "attached ACL(JD) + OLED(JB)");
    require(st_att.pmod_acl.raw_x == 0 && st_att.pmod_acl.raw_y == 0 && st_att.pmod_acl.raw_z == 256,
            "level ACL expected raw (0, 0, 256), got (" +
            std::to_string(st_att.pmod_acl.raw_x) + "," +
            std::to_string(st_att.pmod_acl.raw_y) + "," +
            std::to_string(st_att.pmod_acl.raw_z) + ")");
    require(st_att.pmod_acl.sample_count >= 1u, "attached ACL sample_count must be >= 1");

    // 3. Tilt ACL: pitch = +45 deg, roll = -30 deg, yaw = +15 deg
    {
        PmodAclCommand tilt{};
        tilt.pitch_mdeg = 45000;
        tilt.roll_mdeg = -30000;
        tilt.yaw_mdeg = 15000;
        const Message rep = fx.send_msg(pack_pmod_acl_set(tilt));
        require(rep.status == Status::ok, "tilt kOpPmodAclSet failed");
    }

    BoardVisualState st_tilt{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st_att.epoch &&
                   s.pmod_acl.sample_count > st_att.pmod_acl.sample_count &&
                   s.pmod_acl.pitch_cdeg == 4500;
        },
        st_tilt,
        "tilted ACL state");
    require(st_tilt.pmod_acl.pitch_cdeg == 4500 &&
            st_tilt.pmod_acl.roll_cdeg == -3000 &&
            st_tilt.pmod_acl.yaw_cdeg == 1500,
            "tilted ACL centidegrees mismatch");
    // Expected: ax = -sin(45) = -0.7071 -> -181; ay = cos(45)*sin(-30) = -0.3536 -> -91; az = cos(45)*cos(-30) = +0.6124 -> +157
    require(st_tilt.pmod_acl.raw_x >= -184 && st_tilt.pmod_acl.raw_x <= -178,
            "tilted raw_x mismatch: " + std::to_string(st_tilt.pmod_acl.raw_x));
    require(st_tilt.pmod_acl.raw_y >= -94 && st_tilt.pmod_acl.raw_y <= -88,
            "tilted raw_y mismatch: " + std::to_string(st_tilt.pmod_acl.raw_y));
    require(st_tilt.pmod_acl.raw_z >= 154 && st_tilt.pmod_acl.raw_z <= 160,
            "tilted raw_z mismatch: " + std::to_string(st_tilt.pmod_acl.raw_z));

    // 3b. Updating oled_port with acl_port=unchanged + kPmodAclCmdKeepKinematics preserves ACL pitch/roll!
    {
        PmodAclCommand move_oled{};
        move_oled.flags = kPmodAclCmdKeepKinematics;
        move_oled.acl_port = kPmodPortUnchanged;
        move_oled.oled_port = 2u; // JC
        // Intentionally leave pitch_mdeg/roll_mdeg at 0 to verify they are NOT overwritten
        const Message rep = fx.send_msg(pack_pmod_acl_set(move_oled));
        require(rep.status == Status::ok, "kPmodAclCmdKeepKinematics OLED move failed");
    }

    BoardVisualState st_keep_kin{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st_tilt.epoch &&
                   s.pmod_acl.oled_port == 2u &&
                   s.pmod_acl.acl_port == 3u;
        },
        st_keep_kin,
        "keep-kinematics OLED move");
    require(st_keep_kin.pmod_acl.pitch_cdeg == 4500 &&
            st_keep_kin.pmod_acl.roll_cdeg == -3000 &&
            st_keep_kin.pmod_acl.yaw_cdeg == 1500,
            "kPmodAclCmdKeepKinematics failed to preserve ACL tilt");

    // Move OLED back to JB (port 1) for collision test below
    {
        PmodAclCommand restore_oled{};
        restore_oled.flags = kPmodAclCmdKeepKinematics;
        restore_oled.acl_port = kPmodPortUnchanged;
        restore_oled.oled_port = 1u;
        const Message rep = fx.send_msg(pack_pmod_acl_set(restore_oled));
        require(rep.status == Status::ok, "restore OLED to JB failed");
    }
    BoardVisualState st_restored{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st_keep_kin.epoch && s.pmod_acl.oled_port == 1u;
        },
        st_restored,
        "restored OLED on JB");

    // 4. Enable free-fall -> raw_x/y/z drop to 0 and kPmodAclVisualFreeFall set
    {
        PmodAclCommand ff{};
        ff.flags = kPmodAclCmdFreeFall;
        ff.pitch_mdeg = 45000;
        ff.roll_mdeg = -30000;
        const Message rep = fx.send_msg(pack_pmod_acl_set(ff));
        require(rep.status == Status::ok, "free-fall kOpPmodAclSet failed");
    }

    BoardVisualState st_ff{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st_tilt.epoch &&
                   s.pmod_acl.sample_count > st_tilt.pmod_acl.sample_count &&
                   (s.pmod_acl.flags & kPmodAclVisualFreeFall) != 0u;
        },
        st_ff,
        "free-fall ACL state");
    require(st_ff.pmod_acl.raw_x == 0 && st_ff.pmod_acl.raw_y == 0 && st_ff.pmod_acl.raw_z == 0,
            "free-fall must drive raw_x/y/z to 0");

    // 5. Trigger shock impulse (+4g along Z for 40 ms) -> saturates raw_z to +511 (10-bit +/-2g full-scale)
    {
        PmodAclCommand shock{};
        shock.flags = kPmodAclCmdShock;
        shock.shock_mg = 4000;
        shock.shock_dur_ms = 40u;
        const Message rep = fx.send_msg(pack_pmod_acl_set(shock));
        require(rep.status == Status::ok, "shock kOpPmodAclSet failed");
    }

    BoardVisualState st_shock{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st_ff.epoch &&
                   s.pmod_acl.sample_count > st_ff.pmod_acl.sample_count &&
                   (s.pmod_acl.flags & kPmodAclVisualShock) != 0u;
        },
        st_shock,
        "shock impulse ACL state");
    require(st_shock.pmod_acl.raw_z == 511,
            "4g shock impulse expected saturated raw_z=511, got " +
            std::to_string(st_shock.pmod_acl.raw_z));

    // 5b. Verify 40 ms shock remains active across short sub-ms simulation advances (e.g., 5 x 200 ns = 1 us)
    BoardVisualState st_shock_after = st_shock;
    for (int step_i = 0; step_i < 5; ++step_i) {
        const uint64_t prev_sim_time_ps = st_shock_after.sim_time_ps;
        Message adv{};
        adv.op = Op::advance;
        adv.value = 20u; // 20 cycles = 200 ns << 40 ms
        const Message adv_rep = fx.send_msg(adv);
        require(adv_rep.status == Status::ok, "sub-ms advance during shock failed");
        Snapshot adv_snap{};
        fx.wait_snapshot(adv_rep, adv_snap, "sub-ms advance during shock snapshot");
        BoardVisualState polled{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.sim_time_ps >= adv_snap.time_ps && s.sim_time_ps > prev_sim_time_ps;
            },
            polled,
            "sub-ms advance shock persistence");
        st_shock_after = polled;
        require((st_shock_after.pmod_acl.flags & kPmodAclVisualShock) != 0u,
                "40 ms shock must stay active across short sub-ms advances");
        require(st_shock_after.pmod_acl.raw_z == 511,
                "40 ms shock raw_z must stay saturated during sub-ms advances");
    }

    // 6. Port-collision check: moving ACL onto port 1 (where OLED is already attached) -> Status::invalid
    {
        PmodAclCommand collide{};
        collide.acl_port = 1u;
        collide.oled_port = kPmodPortUnchanged;
        const Message rep = fx.send_msg(pack_pmod_acl_set(collide));
        require(rep.status == Status::invalid,
                "port collision must return Status::invalid, got " + std::to_string(rep.status));
        require(rep.diagnostic[0] != '\0', "port collision must return descriptive diagnostic");
    }

    // 7. Detach both cards -> clears both flags and restores kPmodPortDetached
    {
        PmodAclCommand detach{};
        detach.acl_port = kPmodPortDetached;
        detach.oled_port = kPmodPortDetached;
        const Message rep = fx.send_msg(pack_pmod_acl_set(detach));
        require(rep.status == Status::ok, "detach kOpPmodAclSet failed");
    }

    BoardVisualState st_det{};
    fx.wait_visual(
        [&](const BoardVisualState& s) {
            return s.epoch > st_shock.epoch &&
                   (s.flags & kVisualFlagPmodAclValid) == 0u &&
                   (s.flags & kVisualFlagOled1Valid) == 0u &&
                   s.pmod_acl.acl_port == kPmodPortDetached &&
                   s.pmod_acl.oled_port == kPmodPortDetached;
        },
        st_det,
        "detached cards");

    // 8. Live worker Pmod SSD attach (JA single -> JC+JD dual -> collision check -> detach)
    {
        PmodSsdCommand ssd_ja{};
        ssd_ja.port = 0u;
        ssd_ja.dual_port = kPmodPortDetached;
        const Message rep = fx.send_msg(pack_pmod_ssd_set(ssd_ja));
        require(rep.status == Status::ok, "live SSD attach JA failed");

        BoardVisualState st_ssd{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_det.epoch &&
                       (s.flags & kVisualFlagPmodSsdValid) != 0u &&
                       s.pmod_ssd.port == 0u &&
                       s.pmod_ssd.dual_port == kPmodPortDetached;
            },
            st_ssd,
            "SSD attach JA");

        PmodAclCommand collide_ssd{};
        collide_ssd.acl_port = 0u;
        collide_ssd.oled_port = kPmodPortDetached;
        const Message rep_col = fx.send_msg(pack_pmod_acl_set(collide_ssd));
        require(rep_col.status == Status::invalid, "ACL colliding with attached SSD must fail");

        PmodSsdCommand ssd_dual{};
        ssd_dual.port = 2u;
        ssd_dual.dual_port = 3u;
        const Message rep_dual = fx.send_msg(pack_pmod_ssd_set(ssd_dual));
        require(rep_dual.status == Status::ok, "live SSD attach JC+JD failed");

        BoardVisualState st_ssd_dual{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_ssd.epoch &&
                       (s.flags & kVisualFlagPmodSsdValid) != 0u &&
                       s.pmod_ssd.port == 2u &&
                       s.pmod_ssd.dual_port == 3u;
            },
            st_ssd_dual,
            "SSD attach JC+JD");

        PmodSsdCommand ssd_det{};
        const Message rep_det = fx.send_msg(pack_pmod_ssd_set(ssd_det));
        require(rep_det.status == Status::ok, "live SSD detach failed");

        BoardVisualState st_ssd_det{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_ssd_dual.epoch &&
                       (s.flags & kVisualFlagPmodSsdValid) == 0u &&
                       s.pmod_ssd.port == kPmodPortDetached;
            },
            st_ssd_det,
            "SSD detach");

        // 9. Collision-free reconnect sync sequences against live worker holding SSD on JA:
        // 9a. Worker holds SSD=JA, client reconnects with OLED=JA, SSD=JB -> SSD pre-detach -> OLED=JA -> SSD=JB
        const Message rep_ja2 = fx.send_msg(pack_pmod_ssd_set(ssd_ja));
        require(rep_ja2.status == Status::ok, "re-attach SSD JA failed");
        BoardVisualState st_ja2{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_ssd_det.epoch &&
                       (s.flags & kVisualFlagPmodSsdValid) != 0u &&
                       s.pmod_ssd.port == 0u;
            },
            st_ja2,
            "SSD re-attach JA");

        auto run_reconnect_plan = [&](const PmodCardTrackedState& target, bool explicit_detach) {
            PmodCardSyncPlan plan = plan_pmod_card_reconnect_sync(target, explicit_detach);
            for (int iter = 0; iter < 4; ++iter) {
                const PmodCardFlushStep step = next_pmod_card_flush_step(
                    plan.pending_acl_oled, plan.pending_ssd, plan.pending_ssd_pre_detach, target.ssd_port);
                if (step == PmodCardFlushStep::none) {
                    break;
                }
                if (step == PmodCardFlushStep::ssd_pre_detach) {
                    const Message rep = fx.send_msg(pack_pmod_ssd_set(PmodSsdCommand{}));
                    require(rep.status == Status::ok, "reconnect ssd_pre_detach failed");
                    plan.pending_ssd_pre_detach = false;
                } else if (step == PmodCardFlushStep::ssd_detach || step == PmodCardFlushStep::ssd_attach) {
                    PmodSsdCommand cmd{};
                    cmd.port = (target.ssd_port >= 0 && target.ssd_port <= 3)
                        ? static_cast<uint8_t>(target.ssd_port)
                        : kPmodPortDetached;
                    cmd.dual_port = (target.ssd_port >= 0 && target.ssd_dual_port >= 0 && target.ssd_dual_port <= 3)
                        ? static_cast<uint8_t>(target.ssd_dual_port)
                        : kPmodPortDetached;
                    const Message rep = fx.send_msg(pack_pmod_ssd_set(cmd));
                    require(rep.status == Status::ok, "reconnect ssd command failed");
                    plan.pending_ssd = false;
                } else if (step == PmodCardFlushStep::acl_oled) {
                    PmodAclCommand cmd{};
                    cmd.acl_port = (target.acl_port >= 0 && target.acl_port <= 3)
                        ? static_cast<uint8_t>(target.acl_port)
                        : kPmodPortDetached;
                    cmd.oled_port = (target.oled_port >= 0 && target.oled_port <= 3)
                        ? static_cast<uint8_t>(target.oled_port)
                        : kPmodPortDetached;
                    const Message rep = fx.send_msg(pack_pmod_acl_set(cmd));
                    require(rep.status == Status::ok, "reconnect acl_oled command failed");
                    plan.pending_acl_oled = false;
                }
            }
            require(!plan.pending_acl_oled && !plan.pending_ssd && !plan.pending_ssd_pre_detach,
                    "reconnect plan did not drain cleanly");
        };

        PmodCardTrackedState swap_target{};
        swap_target.oled_port = 0; // JA (collides with worker's current SSD on JA)
        swap_target.ssd_port = 1;  // JB
        run_reconnect_plan(swap_target, false);

        BoardVisualState st_swap{};
        fx.wait_visual(
            [&](const BoardVisualState& s) {
                return s.epoch > st_ja2.epoch &&
                       (s.flags & kVisualFlagOled1Valid) != 0u &&
                       (s.flags & kVisualFlagPmodSsdValid) != 0u &&
                       s.pmod_acl.oled_port == 0u &&
                       s.pmod_ssd.port == 1u;
            },
            st_swap,
            "reconnect swap OLED=JA SSD=JB");

        // 9b. Worker holds SSD=JA, client explicitly detached SSD before reconnect while wanting OLED=JA
        {
            PmodAclCommand detach_cards{};
            detach_cards.acl_port = kPmodPortDetached;
            detach_cards.oled_port = kPmodPortDetached;
            require(fx.send_msg(pack_pmod_acl_set(detach_cards)).status == Status::ok, "detach OLED failed");
            require(fx.send_msg(pack_pmod_ssd_set(ssd_ja)).status == Status::ok, "attach SSD JA failed");
            BoardVisualState st_reset{};
            fx.wait_visual(
                [&](const BoardVisualState& s) {
                    return s.epoch > st_swap.epoch &&
                           (s.flags & kVisualFlagOled1Valid) == 0u &&
                           (s.flags & kVisualFlagPmodSsdValid) != 0u &&
                           s.pmod_ssd.port == 0u;
                },
                st_reset,
                "reset worker to SSD=JA");

            PmodCardTrackedState det_oled_target{};
            det_oled_target.oled_port = 0; // JA
            det_oled_target.ssd_port = -1; // explicitly detached
            run_reconnect_plan(det_oled_target, true);

            BoardVisualState st_det_oled{};
            fx.wait_visual(
                [&](const BoardVisualState& s) {
                    return s.epoch > st_reset.epoch &&
                           (s.flags & kVisualFlagOled1Valid) != 0u &&
                           (s.flags & kVisualFlagPmodSsdValid) == 0u &&
                           s.pmod_acl.oled_port == 0u &&
                           s.pmod_ssd.port == kPmodPortDetached;
                },
                st_det_oled,
                "reconnect explicit SSD detach + OLED=JA");
        }
    }

    fx.shutdown_cleanly();

    std::cout << "PASS bench3d.pmod-cards-live-worker (tilt_raw="
              << st_tilt.pmod_acl.raw_x << "," << st_tilt.pmod_acl.raw_y << "," << st_tilt.pmod_acl.raw_z
              << ", shock_z=" << st_shock.pmod_acl.raw_z
              << ", samples=" << st_shock.pmod_acl.sample_count << ")\n";
}

void test_pmod_card_runtime() {
    using namespace vzlab;
    using namespace vzlab::ipc;

    struct EnvRestoreGuard {
        const char* name;
        bool had_old{false};
        std::string old_val;
        explicit EnvRestoreGuard(const char* n) : name(n) {
            if (const char* v = std::getenv(name); v != nullptr) {
                had_old = true;
                old_val = v;
            }
        }
        ~EnvRestoreGuard() {
            if (had_old) {
                ::setenv(name, old_val.c_str(), 1);
            } else {
                ::unsetenv(name);
            }
        }
    };

    ActivityGuard guard(256);
    Capture capture(false);
    worker::PmodSourceWiring wiring{};
    sim::PmodMux mux(guard, capture, worker::pmod_pulls_for_wiring(wiring));

    worker::PmodCardRuntime rt;
    std::string err;

    // 1. Attach ACL on JD (port 3), level orientation -> immediate zero-dt telemetry sample
    {
        PmodAclCommand cmd{};
        cmd.acl_port = 3u;
        cmd.oled_port = kPmodPortDetached;
        require(rt.apply_command(cmd, err), "attach ACL on JD failed: " + err);
        BoardVisualState vst{};
        rt.populate_visual(vst);
        require((vst.flags & kVisualFlagPmodAclValid) != 0u &&
                (vst.flags & kVisualFlagOled1Valid) == 0u &&
                vst.pmod_acl.acl_port == 3u &&
                vst.pmod_acl.oled_port == kPmodPortDetached,
                "initial ACL attach visual metadata mismatch");
        require(vst.pmod_acl.raw_x == 0 && vst.pmod_acl.raw_y == 0 && vst.pmod_acl.raw_z == 256,
                "level ACL expected raw (0,0,256)");
        require(vst.pmod_acl.sample_count == 1u, "initial ACL sample_count must be 1");
    }

    // 2. Verify immediate dt_s==0.0 telemetry refresh does NOT advance plugin sim_time_s / vibration phase
    {
        PmodAclCommand vib{};
        vib.acl_port = kPmodPortUnchanged;
        vib.oled_port = kPmodPortUnchanged;
        vib.flags = kPmodAclCmdVibration;
        vib.vib_amp_mg = 1000;     // 1.0 g
        vib.vib_freq_mhz = 25000;  // 25 Hz => sin(2*pi*25*0.01) = +1.0 g at t=10 ms, 0.0 g at t=0 ms
        for (int i = 0; i < 5; ++i) {
            require(rt.apply_command(vib, err), "vibration refresh failed: " + err);
            BoardVisualState vst{};
            rt.populate_visual(vst);
            require(vst.pmod_acl.raw_z == 256,
                    "dt_s==0.0 refresh must not advance vibration sim_time_s (expected raw_z=256, got " +
                    std::to_string(vst.pmod_acl.raw_z) + ")");
        }
        // Now advance real sim_time_ps by 10 ms (1 sample at dt_s = 0.01 s) -> sin(pi/2)=+1 => raw_z=511 (+2g)
        const uint64_t t_base = 1'000'000ULL;
        rt.step(mux, t_base);
        rt.step(mux, t_base + 10'000'000'000ULL);
        BoardVisualState vst{};
        rt.populate_visual(vst);
        require(vst.pmod_acl.raw_z == 511,
                "after 10 ms real step at 25 Hz 1g vibration expected saturated raw_z=511, got " +
                std::to_string(vst.pmod_acl.raw_z));
    }

    // 3. Controlled-timestamp 40 ms shock persistence across sub-ms & multi-ms steps, then post-40 ms expiry
    {
        PmodAclCommand shock{};
        shock.acl_port = kPmodPortUnchanged;
        shock.oled_port = kPmodPortUnchanged;
        shock.flags = kPmodAclCmdShock;
        shock.shock_mg = 4000;
        shock.shock_dur_ms = 40u;
        require(rt.apply_command(shock, err), "40 ms shock apply failed: " + err);

        const uint64_t t0 = 50'000'000'000ULL; // 50 ms anchor
        for (uint64_t dt_ps : {
                 0ULL,
                 200'000ULL,         // +200 ns
                 500'000ULL,         // +500 ns
                 1'000'000ULL,       // +1 us
                 10'000'000'000ULL,  // +10 ms
                 20'000'000'000ULL,  // +20 ms
                 39'000'000'000ULL   // +39 ms (< 40 ms)
             }) {
            rt.step(mux, t0 + dt_ps);
            BoardVisualState vst{};
            rt.populate_visual(vst);
            require((vst.pmod_acl.flags & kPmodAclVisualShock) != 0u,
                    "40 ms shock cleared early at dt_ps=" + std::to_string(dt_ps));
            require(vst.pmod_acl.raw_z == 511,
                    "40 ms shock raw_z dropped early at dt_ps=" + std::to_string(dt_ps));
        }

        // Step past 40 ms boundary -> shock MUST expire and restore baseline 1g raw_z=256
        rt.step(mux, t0 + 40'500'000'000ULL);
        BoardVisualState vst_exp{};
        rt.populate_visual(vst_exp);
        require((vst_exp.pmod_acl.flags & kPmodAclVisualShock) == 0u,
                "40 ms shock must clear after 40.5 ms");
        require(vst_exp.pmod_acl.raw_z == 256,
                "post-shock baseline raw_z must restore to 256, got " +
                std::to_string(vst_exp.pmod_acl.raw_z));
    }

    // 3b. Sub-10ms shock expiry (samples_run == 0 branch triggers immediate zero-dt baseline refresh)
    {
        PmodAclCommand short_shock{};
        short_shock.acl_port = kPmodPortUnchanged;
        short_shock.oled_port = kPmodPortUnchanged;
        short_shock.flags = kPmodAclCmdShock;
        short_shock.shock_mg = 4000;
        short_shock.shock_dur_ms = 5u;
        require(rt.apply_command(short_shock, err), "5 ms shock apply failed: " + err);

        const uint64_t t1 = 100'000'000'000ULL;
        rt.step(mux, t1);
        rt.step(mux, t1 + 2'000'000'000ULL); // +2 ms < 5 ms
        BoardVisualState vst_mid{};
        rt.populate_visual(vst_mid);
        require((vst_mid.pmod_acl.flags & kPmodAclVisualShock) != 0u && vst_mid.pmod_acl.raw_z == 511,
                "5 ms shock must remain active at +2 ms");

        rt.step(mux, t1 + 6'000'000'000ULL); // +6 ms > 5 ms, still < 10 ms sample period!
        BoardVisualState vst_done{};
        rt.populate_visual(vst_done);
        require((vst_done.pmod_acl.flags & kPmodAclVisualShock) == 0u && vst_done.pmod_acl.raw_z == 256,
                "5 ms shock must clear and refresh baseline raw_z=256 even when samples_run==0");
    }

    // 4. Failed plugin load during reconfiguration must NOT mutate or half-start active ACL card
    {
        PmodAclCommand tilt{};
        tilt.acl_port = 3u;
        tilt.oled_port = kPmodPortDetached;
        tilt.pitch_mdeg = 30000;
        tilt.roll_mdeg = -15000;
        require(rt.apply_command(tilt, err), "baseline tilt before failed OLED load failed: " + err);

        std::string tmpl = (std::filesystem::temp_directory_path() / "vzlab_empty_plug_XXXXXX").string();
        char* created = ::mkdtemp(tmpl.data());
        require(created != nullptr, "mkdtemp failed for empty plugin dir");
        const std::filesystem::path empty_dir(created);
        struct EmptyDirCleanup {
            std::filesystem::path dir;
            ~EmptyDirCleanup() {
                std::error_code ec;
                std::filesystem::remove_all(dir, ec);
            }
        } dir_cleanup{empty_dir};

        {
            EnvRestoreGuard env_guard("VZLAB_PMOD_PLUGIN_DIR");
            ::setenv("VZLAB_PMOD_PLUGIN_DIR", empty_dir.c_str(), 1);

            // Attempt to move ACL to port 2 AND load missing OLED plugin on port 1 -> must fail cleanly
            PmodAclCommand fail_reconf{};
            fail_reconf.acl_port = 2u;
            fail_reconf.oled_port = 1u;
            fail_reconf.pitch_mdeg = 0;
            fail_reconf.roll_mdeg = 0;
            require(!rt.apply_command(fail_reconf, err) && !err.empty(),
                    "missing OLED plugin load must fail apply_command");

            // Prior ACL on port 3 with pitch=30, roll=-15 must remain intact and live
            require(rt.acl_port() == 3u && rt.oled_port() == kPmodPortDetached,
                    "failed OLED load must preserve prior acl_port=3 and detached oled_port");
            BoardVisualState vst{};
            rt.populate_visual(vst);
            require((vst.flags & kVisualFlagPmodAclValid) != 0u &&
                    (vst.flags & kVisualFlagOled1Valid) == 0u &&
                    vst.pmod_acl.acl_port == 3u &&
                    vst.pmod_acl.oled_port == kPmodPortDetached &&
                    vst.pmod_acl.pitch_cdeg == 3000 &&
                    vst.pmod_acl.roll_cdeg == -1500,
                    "failed reconfiguration corrupted prior active ACL state");

            // Fresh runtime with missing plugin dir must stay cleanly detached (never half-started)
            worker::PmodCardRuntime bad_rt;
            PmodAclCommand bad_att{};
            bad_att.acl_port = 2u;
            bad_att.oled_port = kPmodPortDetached;
            require(!bad_rt.apply_command(bad_att, err) && !err.empty(),
                    "fresh runtime with missing plugin must reject attach");
            require(bad_rt.acl_port() == kPmodPortDetached && bad_rt.oled_port() == kPmodPortDetached,
                    "failed initial attach must leave ports detached");
            BoardVisualState bad_vst{};
            bad_rt.populate_visual(bad_vst);
            require((bad_vst.flags & (kVisualFlagPmodAclValid | kVisualFlagOled1Valid)) == 0u &&
                    bad_vst.pmod_acl.acl_port == kPmodPortDetached &&
                    bad_vst.pmod_acl.oled_port == kPmodPortDetached,
                    "failed initial attach must not publish active visual flags");
            bad_rt.step(mux, 1'000'000ULL);
        }

        // With env restored, attaching OLED on port 1 succeeds and port collision leaves both cards intact
        PmodAclCommand ok_oled{};
        ok_oled.flags = kPmodAclCmdKeepKinematics;
        ok_oled.acl_port = kPmodPortUnchanged;
        ok_oled.oled_port = 1u;
        require(rt.apply_command(ok_oled, err), "attach OLED on JB after env restore failed: " + err);

        PmodAclCommand collide{};
        collide.acl_port = 1u;
        collide.oled_port = kPmodPortUnchanged;
        require(!rt.apply_command(collide, err) && !err.empty(),
                "port collision must fail apply_command");
        BoardVisualState vst_both{};
        rt.populate_visual(vst_both);
        require((vst_both.flags & kVisualFlagPmodAclValid) != 0u &&
                (vst_both.flags & kVisualFlagOled1Valid) != 0u &&
                vst_both.pmod_acl.acl_port == 3u &&
                vst_both.pmod_acl.oled_port == 1u &&
                vst_both.pmod_acl.pitch_cdeg == 3000 &&
                vst_both.pmod_acl.roll_cdeg == -1500,
                "port collision failure must preserve both attached cards");

        // 5. Pmod SSD runtime: dual JA+JB rejected because OLED is on JB(1), single JA(0) accepted, POV + timer decay
        PmodSsdCommand ssd_bad_dual{};
        ssd_bad_dual.port = 0u;
        ssd_bad_dual.dual_port = 1u; // JB occupied by OLED
        require(!rt.apply_ssd_command(ssd_bad_dual, err) && !err.empty(),
                "dual JA+JB SSD must collide with OLED on JB");

        PmodSsdCommand ssd_ja{};
        ssd_ja.port = 0u;
        ssd_ja.dual_port = kPmodPortDetached;
        require(rt.apply_ssd_command(ssd_ja, err), "attach SSD on JA failed: " + err);

        // Drive JA pins via PmodMux (0..6 = AA..AG, 7 = CAT) for POV mux test
        std::array<DriverHandle, 8> ssd_drv{};
        for (std::size_t i = 0u; i < 8u; ++i) {
            ssd_drv[i] = mux.bind(sim::PmodHeader::JA, i < 4u ? (i + 1u) : (i + 3u), 99u,
                                  DriveMode::push_pull, Logic::known(0u));
        }
        auto drive_ja_ssd = [&](uint8_t mask, uint8_t cat, uint64_t t_ps) {
            uint32_t changed = 0u;
            for (std::size_t i = 0u; i < 7u; ++i) {
                mux.drive(sim::PmodHeader::JA, i < 4u ? (i + 1u) : (i + 3u), ssd_drv[i], 99u,
                          Logic::known(((mask >> i) & 1u) != 0u ? 1u : 0u));
                changed |= (1u << i);
            }
            mux.drive(sim::PmodHeader::JA, 10u, ssd_drv[7], 99u, Logic::known(cat ? 1u : 0u));
            changed |= (1u << 7u);
            sc_core::sc_start(sc_core::SC_ZERO_TIME);
            rt.on_pmod_pins_changed(mux, t_ps, changed);
        };

        uint64_t t_ssd = 200'000'000'000ULL;
        for (int cyc = 0; cyc < 10; ++cyc) {
            drive_ja_ssd(0x3Fu, 0u, t_ssd); // Digit 0 = '0'
            t_ssd += 500'000'000ULL;        // 500 us
            drive_ja_ssd(0x06u, 1u, t_ssd); // Digit 1 = '1'
            t_ssd += 500'000'000ULL;
        }
        rt.step(mux, t_ssd);
        BoardVisualState vst_ssd{};
        rt.populate_visual(vst_ssd);
        require((vst_ssd.flags & kVisualFlagPmodSsdValid) != 0u &&
                (vst_ssd.pmod_ssd.flags & kPmodSsdVisualValid) != 0u &&
                (vst_ssd.pmod_ssd.flags & kPmodSsdVisualMuxActive) != 0u &&
                vst_ssd.pmod_ssd.digit_seg_mask[0] == 0x3Fu &&
                vst_ssd.pmod_ssd.digit_seg_mask[1] == 0x06u &&
                vst_ssd.pmod_ssd.seg_glow_q8[0] >= 230u &&
                vst_ssd.pmod_ssd.seg_glow_q8[6] == 0u &&
                vst_ssd.pmod_ssd.seg_glow_q8[7 + 1] >= 230u &&
                vst_ssd.pmod_ssd.seg_glow_q8[7 + 0] == 0u,
                "PmodCardRuntime SSD POV mux visual state mismatch");

        // Turn off all segments and step 220 ms -> timer-pumped decay must reach 0
        drive_ja_ssd(0x00u, 0u, t_ssd);
        t_ssd += 220'000'000'000ULL;
        rt.step(mux, t_ssd);
        rt.populate_visual(vst_ssd);
        for (uint8_t g : vst_ssd.pmod_ssd.seg_glow_q8) {
            require(g == 0u, "SSD segments must decay to 0 after 220 ms off");
        }
    }

    std::cout << "PASS bench3d.pmod-card-runtime\n";
}

void test_cli() {
    auto parse_vec = [](const std::vector<std::string>& args) {
        std::vector<std::string> storage;
        storage.emplace_back("vzlab-bench-3d");
        for (const std::string& a : args) {
            storage.emplace_back(a);
        }
        std::vector<char*> argv;
        argv.reserve(storage.size());
        for (auto& s : storage) {
            argv.push_back(s.data());
        }
        return vzlab::bench3d_app::parse_cli(static_cast<int>(argv.size()), argv.data());
    };

    const auto ortho_only = parse_vec({"--preset", "ortho"});
    require(ortho_only.initial_ortho, "--preset ortho must enable initial_ortho");
    require(ortho_only.initial_preset == CameraPreset::TopDown,
            "--preset ortho must select TopDown preset");
    require(!ortho_only.initial_acl_tilt_explicit,
            "initial_acl_tilt_explicit must default to false");

    const auto hero_after_ortho = parse_vec({"--preset", "ortho", "--preset", "hero"});
    require(!hero_after_ortho.initial_ortho,
            "--preset ortho --preset hero must clear initial_ortho");
    require(hero_after_ortho.initial_preset == CameraPreset::IsometricDesk,
            "--preset hero must select IsometricDesk");

    for (const char* p : {"top", "io", "pmod", "ports", "0", "1", "2", "3", "4"}) {
        const auto reset_ortho = parse_vec({"--preset", "ortho", "--preset", p});
        require(!reset_ortho.initial_ortho,
                std::string("--preset ortho --preset ") + p + " must clear initial_ortho");
    }

    const auto explicit_zero_tilt = parse_vec({"--acl-tilt", "0,0"});
    require(explicit_zero_tilt.initial_acl_tilt_explicit,
            "--acl-tilt 0,0 must mark initial_acl_tilt_explicit");

    const auto ssd_single = parse_vec({"--pmod-ssd", "jb"});
    require(ssd_single.initial_pmod_ssd_port == 1 && ssd_single.initial_pmod_ssd_dual_port == -1,
            "--pmod-ssd jb must select single JB");
    const auto ssd_dual = parse_vec({"--pmod-ssd", "JC+jd"});
    require(ssd_dual.initial_pmod_ssd_port == 2 && ssd_dual.initial_pmod_ssd_dual_port == 3,
            "--pmod-ssd JC+jd must select dual JC+JD");

    const auto default_opts = parse_vec({});
    require(!default_opts.vga_monitor, "vga_monitor must default to false");
    const auto with_vga = parse_vec({"--vga-monitor"});
    require(with_vga.vga_monitor, "--vga-monitor must enable vga_monitor");
    require(with_vga.initial_workspace == WorkspaceMode::Bench && !with_vga.workspace_explicit,
            "--vga-monitor alone must leave the workspace implicit (the app then selects Video)");

    // --workspace bench|scope|video (case-insensitive) vs. --workspace PATH.json
    require(default_opts.initial_workspace == WorkspaceMode::Bench && !default_opts.workspace_explicit &&
                default_opts.workspace_preload.empty(),
            "workspace must default to implicit Bench");
    const auto ws_video = parse_vec({"--workspace", "video"});
    require(ws_video.initial_workspace == WorkspaceMode::Video && ws_video.workspace_explicit &&
                ws_video.workspace_preload.empty(),
            "--workspace video must select Video explicitly");
    const auto ws_scope = parse_vec({"--workspace", "Scope"});
    require(ws_scope.initial_workspace == WorkspaceMode::Scope && ws_scope.workspace_explicit,
            "--workspace Scope must select Scope");
    const auto ws_bench_vga = parse_vec({"--vga-monitor", "--workspace", "bench"});
    require(ws_bench_vga.vga_monitor && ws_bench_vga.initial_workspace == WorkspaceMode::Bench &&
                ws_bench_vga.workspace_explicit,
            "--vga-monitor --workspace bench must keep an explicit Bench (floating monitor)");
    const auto ws_path = parse_vec({"--workspace", "./lab.json"});
    require(ws_path.workspace_preload == std::filesystem::path("./lab.json") && !ws_path.workspace_explicit,
            "--workspace ./lab.json must preload a workspace file");
    const auto ws_both = parse_vec({"--workspace", "scope", "--workspace", "saved/lab.json"});
    require(ws_both.initial_workspace == WorkspaceMode::Scope && ws_both.workspace_explicit &&
                ws_both.workspace_preload == std::filesystem::path("saved/lab.json"),
            "--workspace mode and --workspace path must combine");
    for (const char* bad : {"foo", "vidoe", "-x", ""}) {
        bool threw = false;
        try {
            (void)parse_vec({"--workspace", bad});
        } catch (const vzlab::bench3d_app::CliUsageError&) {
            threw = true;
        }
        require(threw, std::string("--workspace '") + bad + "' must be rejected");
    }
    {
        bool threw = false;
        try {
            (void)parse_vec({"--workspace"});
        } catch (const vzlab::bench3d_app::CliUsageError&) {
            threw = true;
        }
        require(threw, "--workspace without an operand must be rejected");
    }

    require(parse_vec({}).rtl_bindings_path.empty(), "--rtl-bindings must default to empty");
    const auto rb = parse_vec({"--rtl-bindings", "./cache/bindings.tsv", "--demo"});
    require(rb.rtl_bindings_path == std::filesystem::path("./cache/bindings.tsv") && rb.demo_mode,
            "--rtl-bindings PATH must be captured");
    for (const char* bad : {"", "-x", "--demo"}) {
        bool threw = false;
        try {
            (void)parse_vec({"--rtl-bindings", bad});
        } catch (const vzlab::bench3d_app::CliUsageError&) {
            threw = true;
        }
        require(threw, std::string("--rtl-bindings '") + bad + "' must be rejected");
    }
    {
        bool threw = false;
        try {
            (void)parse_vec({"--rtl-bindings"});
        } catch (const vzlab::bench3d_app::CliUsageError&) {
            threw = true;
        }
        require(threw, "--rtl-bindings without an operand must be rejected");
    }

    // Text size, start panel and the project hand-over from scripts/lab.py.
    {
        const auto o = parse_vec({"--text-size", "130", "--show", "help", "--project", "/p/top.v", "--project-arg", "--top",
                                  "--project-arg", "top", "--open", "/p/next.xpr"});
        require(o.text_zoom == 1.3f && o.open_panel == "help" && o.project_path == "/p/top.v" &&
                    o.open_project == "/p/next.xpr" && o.project_args == std::vector<std::string>{"--top", "top"},
                "--text-size / --show / --project / --project-arg / --open");
        require(parse_vec({}).text_zoom == 0.0f, "without --text-size the saved preference applies");
    }
    for (const auto& bad : std::vector<std::vector<std::string>>{
             {"--text-size"}, {"--text-size", "74"}, {"--text-size", "201"}, {"--text-size", "1.5"}, {"--text-size", "big"},
             {"--show"}, {"--show", "everything"}, {"--project"}, {"--project", ""}, {"--open", ""}, {"--project-arg"}}) {
        bool threw = false;
        try {
            (void)parse_vec(bad);
        } catch (const vzlab::bench3d_app::CliUsageError&) {
            threw = true;
        }
        require(threw, bad.front() + " must reject a missing or invalid value");
    }

    std::cout << "PASS bench3d.cli\n";
}

// ---- Slice 4: live XDC pin labels, slow motion, highlight bus, scope markers ----

std::string ar_labels_of(const std::vector<ArBusRun>& runs) {
    std::string out;
    for (const ArBusRun& r : runs) {
        if (!out.empty()) {
            out += " | ";
        }
        out += r.label;
    }
    return out;
}

void test_ar_label_layout() {
    // 1. Bus inference: led[5:0] on LD5..LD0 collapses; en/dir stay single; gaps split.
    {
        std::vector<ArPinBit> bits;
        for (int b = 0; b < 6; ++b) {
            bits.push_back({ArPinGroup::Led, b, "led", b, true, false});
        }
        bits.push_back({ArPinGroup::Switch, 0, "en", 0, false, false});
        bits.push_back({ArPinGroup::Switch, 1, "dir", 0, false, false});
        bits.push_back({ArPinGroup::Button, 0, "reset", 0, false, false});
        bits.push_back({ArPinGroup::Clock, 0, "clk", 0, false, false});
        const auto runs = infer_ar_bus_runs(bits);
        require(runs.size() == 5u, "bus inference: expected 5 labels, got " + ar_labels_of(runs));
        const ArBusRun* led = nullptr;
        for (const ArBusRun& r : runs) {
            if (r.group == ArPinGroup::Led) {
                led = &r;
            }
        }
        require(led != nullptr && led->label == "led(5:0)" && led->is_bus() && led->count == 6 &&
                    led->pos_lo == 0 && led->pos_hi == 5 && led->output,
                "led[5:0] must collapse to led(5:0): " + ar_labels_of(runs));
        require(ar_labels_of(runs) == "en | dir | led(5:0) | reset | clk",
                "single-bit ports keep bare names: " + ar_labels_of(runs));
    }
    {
        // Gap (LD2 unbound) splits the bus; reversed wiring still collapses; mixed ports split.
        std::vector<ArPinBit> bits{
            {ArPinGroup::Led, 0, "q", 0, true, false}, {ArPinGroup::Led, 1, "q", 1, true, false},
            {ArPinGroup::Led, 3, "q", 3, true, false}, {ArPinGroup::Led, 4, "q", 4, true, false},
            {ArPinGroup::Switch, 0, "s", 3, false, false}, {ArPinGroup::Switch, 1, "s", 2, false, false},
            {ArPinGroup::Switch, 2, "s", 1, false, false}, {ArPinGroup::Switch, 3, "s", 0, false, false},
            {ArPinGroup::Switch, 4, "mode", 0, false, false}, {ArPinGroup::Switch, 5, "go", 0, false, false},
        };
        const auto runs = infer_ar_bus_runs(bits);
        require(ar_labels_of(runs) == "s(3:0) | mode | go | q(1:0) | q(4:3)",
                "gaps / reversed / mixed ports: " + ar_labels_of(runs));
    }
    {
        // "All" mode: unbound pins collapse per group; Pmod / VGA aggregate per connector.
        std::vector<ArPinBit> bits;
        for (int b = 0; b < 8; ++b) {
            bits.push_back({ArPinGroup::Switch, b, "", 0, false, false});
            bits.push_back({ArPinGroup::Led, b, "", 0, true, false});
        }
        for (int b = 0; b < 4; ++b) {
            bits.push_back({ArPinGroup::Pmod, 1, "jb", b, false, false});
        }
        bits.push_back({ArPinGroup::Pmod, 0, "", 0, false, false});
        for (int b = 0; b < 12; ++b) {
            bits.push_back({ArPinGroup::Vga, 0, "rgb", b, true, false});
        }
        bits.push_back({ArPinGroup::Vga, 0, "hs", 0, true, true});
        const auto runs = infer_ar_bus_runs(bits);
        require(ar_labels_of(runs) == "SW7\xE2\x80\x93SW0 | LD7\xE2\x80\x93LD0 | JA | jb(3:0) | VGA 12-bit",
                "All-mode grouping: " + ar_labels_of(runs));
    }

    // 2. Placement on the real projected board: dense 8 SW + 8 LD + D-pad, every pin its own
    //    port, at 1440x900 and 1280x720 (Hero + Top), against Bench-workspace HUD rects.
    struct Case {
        const char* name;
        Rect full;
        Rect safe;
        CameraPreset preset;
    };
    const std::array<Case, 4> cases{{
        {"hero 1440x900", {0.0f, 0.0f, 1440.0f, 900.0f}, {0.0f, 48.0f, 1440.0f, 852.0f}, CameraPreset::IsometricDesk},
        {"hero 1280x720", {0.0f, 0.0f, 1280.0f, 720.0f}, {0.0f, 48.0f, 1280.0f, 672.0f}, CameraPreset::IsometricDesk},
        {"top 1440x900", {0.0f, 0.0f, 1440.0f, 900.0f}, {0.0f, 48.0f, 1440.0f, 852.0f}, CameraPreset::TopDown},
        {"top 1280x720", {0.0f, 0.0f, 1280.0f, 720.0f}, {0.0f, 48.0f, 1280.0f, 672.0f}, CameraPreset::TopDown},
    }};
    const std::array<const char*, 8> sw_ports{"en", "dir", "load", "clear", "mode", "speed", "hold", "test"};
    const std::array<const char*, 8> ld_ports{"q0", "q1", "q2", "q3", "q4", "q5", "busy", "done"};
    const std::array<const char*, 5> btn_ports{"reset", "down", "left", "right", "up"};
    for (const Case& c : cases) {
        BenchScene scene;
        scene.camera().apply_preset(c.preset, true);
        PmodCardsRenderState cards{};
        require(scene.frame_board_to_viewport(c.safe, c.full, cards, true), "framing solve failed");
        SceneInput in{};
        const SceneFrame f = scene.step(in, c.full, 0.016f, true, c.safe);
        auto anchor = [&](uint32_t part_id) {
            const PartSpec* part = find_part_by_id(part_id);
            require(part != nullptr, "unknown part");
            const Vec3 top{part->center_mm.x, part->center_mm.y + part->size_mm.y * 0.5f, part->center_mm.z};
            return project_to_screen(top, f.view_proj, c.full);
        };
        std::vector<ArLabelRequest> reqs;
        auto add = [&](ArPinGroup g, int pos, const char* port, ArSide prefer) {
            const Vec2 a = anchor(ar_part_for(g, pos));
            const char* ball = vzlab::bench3d_app::zedboard_ball_for(g, pos);
            const std::string text = std::string(port) + " \xC2\xB7 " +
                (g == ArPinGroup::Button ? std::string("BTN") : (g == ArPinGroup::Switch ? "SW" : "LD") + std::to_string(pos)) +
                " " + ball;
            ArLabelRequest q{};
            q.id = static_cast<uint32_t>(reqs.size());
            q.ax = a.x;
            q.ay = a.y;
            q.span_x0 = q.span_x1 = a.x;
            q.w = 16.0f + 6.6f * static_cast<float>(text.size()); // ~12 px UI font + pill padding
            q.h = 20.0f;
            q.prefer = prefer;
            q.priority = g == ArPinGroup::Button ? 0 : 1;
            reqs.push_back(q);
        };
        for (int b = 0; b < 8; ++b) {
            add(ArPinGroup::Switch, b, sw_ports[static_cast<std::size_t>(b)], ArSide::Below);
            add(ArPinGroup::Led, b, ld_ports[static_cast<std::size_t>(b)], ArSide::Above);
        }
        const std::array<ArSide, 5> dpad_side{ArSide::Right, ArSide::Below, ArSide::Left, ArSide::Right, ArSide::Above};
        for (int b = 0; b < 5; ++b) {
            add(ArPinGroup::Button, b, btn_ports[static_cast<std::size_t>(b)], dpad_side[static_cast<std::size_t>(b)]);
        }
        const ArRect safe{c.safe.x + 8.0f, c.safe.y + 8.0f, c.safe.x + c.safe.w - 8.0f, c.safe.y + c.safe.h - 8.0f};
        // Camera dock (bottom-left), hint chip (bottom-centre) and launch chip (top-left).
        const std::vector<ArRect> hud{
            {c.safe.x + 12.0f, c.safe.y + c.safe.h - 52.0f, c.safe.x + 300.0f, c.safe.y + c.safe.h - 12.0f},
            {c.full.w * 0.5f - 170.0f, c.safe.y + c.safe.h - 44.0f, c.full.w * 0.5f + 170.0f, c.safe.y + c.safe.h - 12.0f},
            {c.safe.x + 12.0f, c.safe.y + 12.0f, c.safe.x + 260.0f, c.safe.y + 40.0f},
        };
        const auto placed = solve_ar_labels(reqs, safe, hud);
        require(placed.size() == reqs.size(), "solver must return one placement per request");
        std::size_t visible = 0;
        for (std::size_t i = 0; i < placed.size(); ++i) {
            const ArLabelPlacement& a = placed[i];
            if (!a.visible) {
                continue;
            }
            ++visible;
            const std::string ctx = std::string(c.name) + " label " + std::to_string(i);
            require(safe.contains(a.rect), "label escapes the safe viewport: " + ctx);
            require(std::fabs(a.rect.w() - reqs[i].w) < 0.01f && std::fabs(a.rect.h() - reqs[i].h) < 0.01f,
                    "labels must never be shrunk: " + ctx);
            for (const ArRect& h : hud) {
                require(!a.rect.overlaps(h), "label collides with a HUD rect: " + ctx);
            }
            for (std::size_t j = 0; j < placed.size(); ++j) {
                if (j != i && placed[j].visible) {
                    require(!a.rect.overlaps(placed[j].rect), "labels overlap: " + ctx + " vs " + std::to_string(j));
                }
                require(!a.rect.contains_point(reqs[j].ax, reqs[j].ay), "label covers an anchor dot: " + ctx);
            }
        }
        require(visible >= 18u, std::string(c.name) + ": too few labels placed (" + std::to_string(visible) + "/21)");
        // Deterministic: identical inputs give identical placements.
        const auto again = solve_ar_labels(reqs, safe, hud);
        for (std::size_t i = 0; i < placed.size(); ++i) {
            require(again[i].visible == placed[i].visible && again[i].rect.x0 == placed[i].rect.x0 &&
                        again[i].rect.y0 == placed[i].rect.y0,
                    "solver must be deterministic");
        }
    }

    // 3. Visible-label cap and degenerate inputs.
    {
        std::vector<ArLabelRequest> many;
        for (uint32_t i = 0; i < 40u; ++i) {
            ArLabelRequest q{};
            q.id = i;
            q.ax = 40.0f + 60.0f * static_cast<float>(i % 20u);
            q.ay = 200.0f + 300.0f * static_cast<float>(i / 20u);
            q.span_x0 = q.span_x1 = q.ax;
            q.w = 40.0f;
            q.h = 18.0f;
            many.push_back(q);
        }
        const auto out = solve_ar_labels(many, {0.0f, 0.0f, 1400.0f, 800.0f}, {});
        const auto n = std::count_if(out.begin(), out.end(), [](const ArLabelPlacement& a) { return a.visible; });
        require(n == 24, "at most 24 AR labels may be visible");
        const auto empty_p = solve_ar_labels(many, {0.0f, 0.0f, 0.0f, 0.0f}, {});
        require(empty_p.size() == many.size() &&
                    std::none_of(empty_p.begin(), empty_p.end(), [](const ArLabelPlacement& a) { return a.visible; }),
                "empty safe rect hides all");
    }

    // 3. Datasheet margin callouts: gutters strictly outside the board bbox, sorted by anchor y,
    //    >= 4 pt apart, HUD-free, inside the safe rect; greedy fallback when a gutter is < 120 pt.
    {
        const ArRect safe{0.0f, 48.0f, 1440.0f, 852.0f};
        const ArRect board{420.0f, 200.0f, 1020.0f, 700.0f};
        const std::vector<ArRect> hud{{0.0f, 780.0f, 1440.0f, 852.0f}, {1360.0f, 64.0f, 1424.0f, 128.0f}};
        std::vector<ArMarginRequest> reqs;
        for (uint32_t i = 0; i < 16u; ++i) {
            ArMarginRequest q{};
            q.id = i;
            q.ax = (i % 2u == 0u) ? 460.0f + 10.0f * static_cast<float>(i) : 980.0f - 10.0f * static_cast<float>(i);
            q.ay = 660.0f - 28.0f * static_cast<float>(i); // deliberately reverse-sorted input
            q.w = 96.0f;
            q.h = 26.0f;
            q.priority = static_cast<int>(i);
            q.part = {q.ax - 6.0f, q.ay - 6.0f, q.ax + 6.0f, q.ay + 6.0f};
            reqs.push_back(q);
        }
        const ArMarginParams mp{};
        const auto out = solve_ar_margin_labels(reqs, safe, board, hud, mp);
        require(out.size() == reqs.size(), "margin solve must return one placement per request");
        // Leaders avoid interactive parts: an anchor just left of the board centre whose leftward
        // run would cross a switch takes the right gutter when that side is clear.
        {
            ArMarginRequest q{};
            q.id = 0;
            q.ax = 700.0f;
            q.ay = 400.0f;
            q.span_x0 = q.span_x1 = q.ax;
            q.w = 80.0f;
            q.h = 20.0f;
            q.part = {q.ax - 6.0f, q.ay - 6.0f, q.ax + 6.0f, q.ay + 6.0f};
            ArMarginParams cp{};
            const auto plain = solve_ar_margin_labels({q}, safe, board, {}, cp);
            require(plain[0].visible && plain[0].margin && plain[0].side == ArSide::Left,
                    "without interactive parts the nearer (left) gutter wins");
            cp.interactive = {{500.0f, 380.0f, 540.0f, 420.0f}, {q.ax - 6.0f, q.ay - 6.0f, q.ax + 6.0f, q.ay + 6.0f}};
            const auto avoid = solve_ar_margin_labels({q}, safe, board, {}, cp);
            require(avoid[0].visible && avoid[0].margin && avoid[0].side == ArSide::Right,
                    "a leader crossing an interactive part must switch to the clear gutter");
            cp.interactive.push_back({800.0f, 390.0f, 840.0f, 410.0f});
            const auto tie = solve_ar_margin_labels({q}, safe, board, {}, cp);
            require(tie[0].side == ArSide::Left, "equal crossings keep the nearer gutter");
        }

        for (const ArSide side : {ArSide::Left, ArSide::Right}) {
            std::vector<std::pair<float, ArRect>> col; // (anchor y, rect)
            for (std::size_t i = 0; i < out.size(); ++i) {
                const ArMarginPlacement& o = out[i];
                if (!o.visible || o.side != side) {
                    continue;
                }
                require(o.margin, "a 420 pt gutter must place margin callouts, not the fallback");
                require(safe.contains(o.rect), "margin callout leaves the safe rect");
                require(side == ArSide::Left ? o.rect.x1 <= board.x0 - mp.gap + 0.01f
                                             : o.rect.x0 >= board.x1 + mp.gap - 0.01f,
                        "margin callout must sit in the gutter outside the board bbox");
                require(side == ArSide::Left ? reqs[i].ax < 0.5f * (board.x0 + board.x1)
                                             : reqs[i].ax >= 0.5f * (board.x0 + board.x1),
                        "callout must use the gutter on its anchor's side");
                for (const ArRect& h : hud) {
                    require(!o.rect.overlaps(h), "margin callout overlaps a HUD rect");
                }
                require(std::isfinite(o.elbow_x) && std::isfinite(o.attach_x), "leader geometry must be finite");
                col.emplace_back(reqs[i].ay, o.rect);
            }
            require(col.size() >= 6u, "each gutter must hold its labels");
            std::sort(col.begin(), col.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
            for (std::size_t k = 1; k < col.size(); ++k) {
                require(col[k].second.y0 >= col[k - 1].second.y1 + mp.spacing - 0.01f,
                        "margin callouts must stack in anchor-y order with >= 4 pt spacing");
            }
        }
        const auto vis = std::count_if(out.begin(), out.end(), [](const ArMarginPlacement& a) { return a.visible; });
        require(vis == 16, "every request fits the 1440x900 gutters");

        // Overflow keeps the highest-priority (lowest value) labels.
        std::vector<ArMarginRequest> crowd;
        for (uint32_t i = 0; i < 40u; ++i) {
            ArMarginRequest q{};
            q.id = i;
            q.ax = 500.0f;
            q.ay = 300.0f + static_cast<float>(i);
            q.w = 96.0f;
            q.h = 26.0f;
            q.priority = static_cast<int>(i);
            crowd.push_back(q);
        }
        const auto crowd_out = solve_ar_margin_labels(crowd, safe, board, {}, mp);
        const auto crowd_vis =
            std::count_if(crowd_out.begin(), crowd_out.end(), [](const ArMarginPlacement& a) { return a.visible; });
        require(crowd_vis > 0 && crowd_vis < 40, "a single overfull gutter must hide some labels");
        require(crowd_out[0].visible, "the top-priority label must survive gutter overflow");

        // Narrow gutters (< 120 pt on both sides): greedy fallback that never covers a part bbox.
        const ArRect tight_board{100.0f, 120.0f, 1340.0f, 780.0f};
        std::vector<ArMarginRequest> fb;
        for (uint32_t i = 0; i < 6u; ++i) {
            ArMarginRequest q{};
            q.id = i;
            q.ax = 300.0f + 150.0f * static_cast<float>(i);
            q.ay = 450.0f;
            q.span_x0 = q.span_x1 = q.ax;
            q.w = 80.0f;
            q.h = 22.0f;
            q.part = {q.ax - 30.0f, q.ay - 30.0f, q.ax + 30.0f, q.ay + 30.0f};
            fb.push_back(q);
        }
        const auto fb_out = solve_ar_margin_labels(fb, safe, tight_board, {}, mp);
        bool any_fb = false;
        for (const ArMarginPlacement& o : fb_out) {
            if (!o.visible) {
                continue;
            }
            any_fb = true;
            require(!o.margin, "gutters < 120 pt must use the greedy fallback");
            require(safe.contains(o.rect), "fallback label leaves the safe rect");
            for (const ArMarginRequest& q : fb) {
                require(!o.rect.overlaps(q.part), "fallback label covers a part bounding box");
            }
        }
        require(any_fb, "fallback must still place labels");

        // A label wider than its (usable, 130 pt) gutter must land via the greedy fallback --
        // never silently dropped -- while narrow neighbours keep their gutter slots, and the
        // fallback pill avoids the HUD, the placed gutter labels and every anchor / part box.
        {
            const ArRect narrow_board{150.0f, 200.0f, 1290.0f, 700.0f};
            const std::vector<ArRect> wide_hud{{600.0f, 60.0f, 700.0f, 100.0f}};
            std::vector<ArMarginRequest> wr;
            ArMarginRequest narrow{};
            narrow.id = 0;
            narrow.ax = 300.0f;
            narrow.ay = 300.0f;
            narrow.span_x0 = narrow.span_x1 = narrow.ax;
            narrow.w = 90.0f;
            narrow.h = 22.0f;
            narrow.part = {narrow.ax - 8.0f, narrow.ay - 8.0f, narrow.ax + 8.0f, narrow.ay + 8.0f};
            wr.push_back(narrow);
            ArMarginRequest wide{};
            wide.id = 1;
            wide.ax = 320.0f;
            wide.ay = 450.0f;
            wide.span_x0 = wide.span_x1 = wide.ax;
            wide.w = 220.0f; // wider than the 130 pt gutter
            wide.h = 22.0f;
            wide.prefer = ArSide::Above;
            wide.part = {wide.ax - 20.0f, wide.ay - 20.0f, wide.ax + 20.0f, wide.ay + 20.0f};
            wr.push_back(wide);
            const auto wo = solve_ar_margin_labels(wr, safe, narrow_board, wide_hud, mp);
            require(wo.size() == 2u, "wide-label solve returns one placement per request");
            require(wo[0].visible && wo[0].margin, "a narrow label still uses the 130 pt gutter");
            require(wo[1].visible, "a label wider than its gutter must be placed by the fallback, not dropped");
            require(!wo[1].margin, "a gutter-overflow label is a fallback pill (margin = false)");
            require(safe.contains(wo[1].rect), "fallback pill leaves the safe rect");
            require(!wo[1].rect.overlaps(wide_hud[0]), "fallback pill overlaps a HUD rect");
            require(!wo[1].rect.overlaps(wo[0].rect), "fallback pill overlaps a placed gutter label");
            require(!wo[1].rect.overlaps(wr[0].part) && !wo[1].rect.overlaps(wr[1].part),
                    "fallback pill covers an anchor's part box");
            require(!wo[1].rect.contains_point(wr[0].ax, wr[0].ay) && !wo[1].rect.contains_point(wr[1].ax, wr[1].ay),
                    "fallback pill covers an anchor dot");
        }

        // Visual QA: a callout wider than its ~185 pt gutter wraps to two tidy lines in the gutter
        // (and a label that only fits the other gutter goes there) instead of dropping onto the board.
        {
            const ArRect wrap_board{200.0f, 200.0f, 1240.0f, 700.0f};
            std::vector<ArMarginRequest> wr;
            for (uint32_t k = 0; k < 3u; ++k) {
                ArMarginRequest q{};
                q.id = k;
                q.ax = (k == 1u ? 900.0f : 400.0f);
                q.ay = 300.0f + 90.0f * static_cast<float>(k);
                q.span_x0 = q.span_x1 = q.ax;
                q.w = 230.0f; // led(2:0)  LD2-LD0 . 0b101 on one line: wider than 185 pt
                q.h = 18.0f;
                q.w2 = 120.0f;
                q.h2 = 34.0f;
                q.part = {q.ax - 8.0f, q.ay - 8.0f, q.ax + 8.0f, q.ay + 8.0f};
                wr.push_back(q);
            }
            const ArRect wsafe{16.0f, 12.0f, 1424.0f, 888.0f}; // gutters: 16..180 and 1260..1424 (164 pt)
            const auto wo = solve_ar_margin_labels(wr, wsafe, wrap_board, {}, mp);
            for (std::size_t k = 0; k < wo.size(); ++k) {
                require(wo[k].visible && wo[k].margin && wo[k].wrapped,
                        "an over-wide callout wraps into the gutter (margin = true, wrapped = true)");
                require(!wo[k].rect.overlaps(wrap_board), "a wrapped callout never lands on the board");
                require(approx(wo[k].rect.w(), 120.0f, 0.01f) && approx(wo[k].rect.h(), 34.0f, 0.01f),
                        "a wrapped callout uses its two-line size");
            }
            // Single-line labels that fit are never wrapped.
            wr[0].w = 100.0f;
            const auto wo1 = solve_ar_margin_labels(wr, wsafe, wrap_board, {}, mp);
            require(wo1[0].margin && !wo1[0].wrapped && approx(wo1[0].rect.w(), 100.0f, 0.01f),
                    "a label that fits the gutter stays on one line");
            // A label that fits only the right gutter goes there although its anchor is on the left.
            ArRect lop_board{150.0f, 200.0f, 1000.0f, 700.0f}; // left gutter 134 pt, right 424 pt
            ArMarginRequest lopsided{};
            lopsided.id = 0;
            lopsided.ax = 300.0f;
            lopsided.ay = 400.0f;
            lopsided.span_x0 = lopsided.span_x1 = lopsided.ax;
            lopsided.w = 200.0f;
            lopsided.h = 18.0f;
            lopsided.part = {292.0f, 392.0f, 308.0f, 408.0f};
            ArMarginParams narrow_left = mp;
            narrow_left.min_gutter = 100.0f;
            const auto lo = solve_ar_margin_labels({lopsided}, wsafe, lop_board, {}, narrow_left);
            require(lo[0].visible && lo[0].margin && lo[0].side == ArSide::Right,
                    "a label that only fits the wider gutter uses it instead of the board fallback");
        }

        // Degenerate safe rect hides everything.
        const auto none = solve_ar_margin_labels(reqs, {0.0f, 0.0f, 0.0f, 0.0f}, board, {}, mp);
        require(none.size() == reqs.size() &&
                    std::none_of(none.begin(), none.end(), [](const ArMarginPlacement& a) { return a.visible; }),
                "empty safe rect hides every margin callout");
    }
    std::cout << "PASS bench3d.ar-label-layout\n";
}

void test_rtl_bindings() {
    using vzlab::bench3d_app::RtlBindings;
    using vzlab::bench3d_app::load_rtl_bindings;
    const std::string good =
        "# vzlab-rtl-bindings v1 top=counter_top\n"
        "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n"
        "Y9\tclk\t0\tclk\t0\tINPUT\t0\n"
        "P16\tbuttons\t0\treset\t0\tINPUT\t0\n"
        "F22\tswitches\t0\ten\t0\tINPUT\t0\n"
        "G22\tswitches\t1\tdir\t0\tINPUT\t0\n"
        "T22\tleds\t0\tled\t0\tOUTPUT\t0\n"
        "T21\tleds\t1\tled\t1\tOUTPUT\t0\n"
        "U22\tleds\t2\tled\t2\tOUTPUT\t0\n"
        "-\tleds\t3\tled\t3\tOUTPUT\t0\n"              // convention-bound: ball filled in
        "W12\tpmod\t8\tjb_in\t0\tINPUT\t0\n"
        "-\treset_n\t0\trst_n\t0\tINPUT\t0\n"          // no board pin: kept, never drawn
        "F22\tleds\t0\tbogus\t0\tOUTPUT\t0\n"          // ball / signal disagree
        "H22\tswitches\t2\tx\t0\tOUTPUT\t0\n"          // switch driven as output
        "U21\tleds\t3\tdup\t0\tOUTPUT\t0\n"            // LD3 already bound
        "ZZ9\tbogus\t0\tq\t0\tOUTPUT\t0\n"             // unknown ball + signal
        "T18\tbuttons\t4\tup\tx\tINPUT\t0\n"           // non-numeric port_bit
        "T18\tbuttons\t4\tup\t0\tINPUT\t0\textra\n"    // too many fields
        "V22\tleds\t4\tled\t4\tOUTPUT\n"               // too few fields
        "\n";
    RtlBindings rb;
    std::string err;
    const std::string declared =
        "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n"
        "# range\tsw\tto\n# range\thigh\tdownto\n# range\tsparse\tto\n"
        "-\tswitches\t0\tsw\t0\tINPUT\t0\n-\tswitches\t1\tsw\t1\tINPUT\t0\n"
        "-\tswitches\t2\thigh\t15\tINPUT\t0\n-\tswitches\t3\thigh\t14\tINPUT\t0\n"
        "-\tswitches\t4\thigh\t8\tINPUT\t0\n-\tswitches\t5\tsparse\t0\tINPUT\t0\n";
    require(RtlBindings::parse(declared, rb, err) && rb.size() == 6u, "declared vector rows");
    require(rb.bit_label(*rb.switch_bit(0)) == "sw(0)" && rb.bit_label(*rb.switch_bit(2)) == "high(15)" &&
                rb.bit_label(*rb.switch_bit(5)) == "sparse(0)", "declared indices including singleton bit zero");
    require(ar_labels_of(infer_ar_bus_runs(rb.pin_bits(false))) ==
                "sw(0:1) | high(15:14) | high(8) | sparse(0)", "range direction and sparse labels");
    require(rb.unbound_inputs().empty() && rb.dead_clock().empty(), "no notes = every input has a pin");
    require(RtlBindings::parse("ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n"
                               "# unbound\tclk_x\n# unbound\tmode[1]\n# unbound\t\n# deadclock\tclk_x\n"
                               "-\tleds\t0\tled\t0\tOUTPUT\t0\n",
                               rb, err) &&
                rb.unbound_inputs() == std::vector<std::string>{"clk_x", "mode[1]"} && rb.dead_clock() == "clk_x",
            "inputs without a pin are reported to the user");
    require(RtlBindings::parse(good, rb, err), "parse failed: " + err);
    require(rb.top_module() == "counter_top", "top module from the comment header");
    require(rb.size() == 10u && rb.skipped_rows() == 7u,
            "row accounting: kept " + std::to_string(rb.size()) + " skipped " + std::to_string(rb.skipped_rows()));
    require(rb.switch_bit(0) != nullptr && rb.switch_bit(0)->port == "en" && rb.switch_bit(0)->part_id == 8u &&
                rb.switch_bit(0)->ball == "F22",
            "SW0 -> en, PartId 8");
    require(rb.switch_bit(1) != nullptr && rb.switch_bit(1)->part_id == 7u, "SW1 -> PartId 7");
    require(rb.button_bit(0) != nullptr && rb.button_bit(0)->port == "reset" && rb.button_bit(0)->part_id == 18u,
            "BTNC -> reset, PartId 18");
    require(rb.led_bit(3) != nullptr && rb.led_bit(3)->ball == "U21" && rb.led_bit(3)->part_id == 13u,
            "convention-bound LD3 gets its canonical ball U21");
    require(rb.clock() != nullptr && rb.clock()->ball == "Y9" && rb.clock()->part_id == 50u, "GCLK on Y9");
    require(rb.pmod_bay_count(1) == 1u && rb.pmod_bay_count(0) == 0u && !rb.has_vga(), "Pmod / VGA getters");
    require(rb.board_pin_count() == 9u, "reset_n has no board pin");
    require(rb.bit_label(*rb.switch_bit(0)) == "en" && rb.bit_label(*rb.led_bit(2)) == "led(2)",
            "bit labels");
    const auto runs = infer_ar_bus_runs(rb.pin_bits(false));
    require(ar_labels_of(runs) == "en | dir | led(3:0) | reset | jb_in | clk",
            "bound-mode runs: " + ar_labels_of(runs));
    const auto all_runs = infer_ar_bus_runs(rb.pin_bits(true));
    require(ar_labels_of(all_runs) ==
                "en | dir | SW7\xE2\x80\x93SW2 | led(3:0) | LD7\xE2\x80\x93LD4 | reset | BTND | BTNL | BTNR | BTNU | "
                "JA | jb_in | JC | JD | J10 VGA | clk",
            "all-mode runs: " + ar_labels_of(all_runs));

    // Ball-only fallback: unknown signal name, known ball.
    {
        RtlBindings fb;
        require(RtlBindings::parse("ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\r\n"
                                   "M15\tsw_custom\t9\tmode\t0\tINPUT\t0\r\n",
                                   fb, err),
                "CRLF parse");
        require(fb.switch_bit(7) != nullptr && fb.switch_bit(7)->port == "mode" && fb.switch_bit(7)->part_id == 1u,
                "ball fallback resolves M15 -> SW7");
    }
    require(!RtlBindings::parse("# only a comment\n", rb, err) && rb.empty(), "missing header is an error");
    require(!RtlBindings::parse("ball,signal\nF22,switches\n", rb, err), "wrong header is an error");

    // Loader: regular file OK; symlink, FIFO, directory and > 64 KiB are refused.
    std::string tmpl = (std::filesystem::temp_directory_path() / "vzlab_rtl_bindings_XXXXXX").string();
    char* created = ::mkdtemp(tmpl.data());
    require(created != nullptr, "mkdtemp failed for rtl-bindings test");
    const std::filesystem::path dir{created};
    const std::filesystem::path file = dir / "bindings.tsv";
    {
        std::ofstream(file) << good;
    }
    require(load_rtl_bindings(file, rb, err) && rb.size() == 10u, "load regular file: " + err);
    std::filesystem::create_symlink(file, dir / "link.tsv");
    require(!load_rtl_bindings(dir / "link.tsv", rb, err) && rb.empty(), "symlink must be refused");
    require(::mkfifo((dir / "fifo.tsv").c_str(), 0600) == 0, "mkfifo");
    require(!load_rtl_bindings(dir / "fifo.tsv", rb, err) && err == "not a regular file", "FIFO must be refused: " + err);
    require(!load_rtl_bindings(dir, rb, err), "directory must be refused");
    {
        std::ofstream big(dir / "big.tsv");
        big << "ball\tsignal\tindex\tport_orig\tport_bit\tdirection\tinverted\n";
        big << std::string(vzlab::bench3d_app::kRtlBindingsMaxBytes, '#');
    }
    require(!load_rtl_bindings(dir / "big.tsv", rb, err), "> 64 KiB must be refused");
    require(!load_rtl_bindings(dir / "missing.tsv", rb, err), "missing file must fail");
    std::filesystem::remove_all(dir);
    std::cout << "PASS bench3d.rtl-bindings\n";
}

void test_highlight_bus() {
    for (int b = 0; b < 8; ++b) {
        const HighlightTarget sw = highlight_from_deck_sw(b);
        require(sw.source == HighlightSource::Deck && sw.lights_part(static_cast<uint32_t>(8 - b)) &&
                    sw.part_min == sw.part_max && sw.lights_net(16u) && !sw.lights_net(18u) && sw.lights_sw(b) &&
                    !sw.lights_led(b),
                "SW bit <-> PartId 8-bit <-> net 16");
        require(highlight_from_part(static_cast<uint32_t>(8 - b)) == highlight_from_deck_sw(b, HighlightSource::Board3d),
                "3D switch part maps back to the same deck column");
        const HighlightTarget ld = highlight_from_deck_led(b);
        require(ld.lights_part(static_cast<uint32_t>(16 - b)) && ld.lights_net(18u) && ld.lights_led(b),
                "LD bit <-> PartId 16-bit <-> net 18");
        require(highlight_from_part(static_cast<uint32_t>(16 - b)) == highlight_from_deck_led(b, HighlightSource::Board3d),
                "3D LED part maps back to the same lamp");
    }
    for (int b = 0; b < 5; ++b) {
        const HighlightTarget bt = highlight_from_deck_btn(b);
        require(bt.lights_part(static_cast<uint32_t>(18 + b)) && bt.lights_net(17u) && bt.lights_btn(b),
                "BTN bit <-> PartId 18+bit <-> net 17");
    }
    for (int bay = 0; bay < 4; ++bay) {
        const HighlightTarget pm = highlight_from_deck_pmod(bay);
        const uint32_t n0 = 27u + 8u * static_cast<uint32_t>(bay);
        require(pm.lights_part(static_cast<uint32_t>(28 + bay)) && pm.net_min == n0 && pm.net_max == n0 + 7u &&
                    pm.lights_pmod_bay(bay),
                "Pmod bay <-> PartId 28+bay <-> nets 27+8*bay..34+8*bay");
        for (uint32_t n = n0; n <= n0 + 7u; ++n) {
            const HighlightTarget a = highlight_from_net(n);
            require(a.source == HighlightSource::Analyzer && a.lights_part(static_cast<uint32_t>(28 + bay)) &&
                        a.lights_pmod_bay(bay),
                    "Pmod pin net lights its bay");
        }
    }
    const HighlightTarget sw_lane = highlight_from_net(16u);
    require(sw_lane.part_min == 1u && sw_lane.part_max == 8u && sw_lane.sw_mask == 0xFFu, "net 16 lights SW7..SW0");
    const HighlightTarget ld_lane = highlight_from_net(18u);
    require(ld_lane.part_min == 9u && ld_lane.part_max == 16u && ld_lane.led_mask == 0xFFu, "net 18 lights LD7..LD0");
    const HighlightTarget bt_lane = highlight_from_net(17u);
    require(bt_lane.part_min == 18u && bt_lane.part_max == 22u && bt_lane.btn_mask == 0x1Fu, "net 17 lights the D-pad");
    require(highlight_from_net(0u).lights_part(50u), "clk lane lights the Zynq");
    require(highlight_from_net(22u).lights_pmod_bay(1) && highlight_from_net(11u).lights_pmod_bay(2),
            "SPI -> JB, I2C -> JC");
    const HighlightTarget jb = highlight_from_deck_pmod(1);
    const HighlightTarget jc = highlight_from_deck_pmod(2);
    require(jb.lights_net(35u) && jb.lights_net(21u) && jb.lights_net(25u) && !jb.lights_net(20u) && !jb.lights_net(11u),
            "JB highlights physical pins + SPI nets only");
    require(jc.lights_net(43u) && jc.lights_net(10u) && jc.lights_net(11u) && jc.lights_net(26u) && !jc.lights_net(21u),
            "JC highlights physical pins + I2C nets only");
    require(!highlight_from_net(21u).lights_net(22u), "Analyzer SPI lane highlights only its own net");
    require(!highlight_from_net(5u).valid() && !highlight_from_deck_sw(8).valid() && !highlight_from_deck_btn(-1).valid() &&
                !highlight_from_part(0u).valid(),
            "out-of-range inputs give an empty target");
    const HighlightTarget oled = highlight_from_part(17u);
    require(oled.has_parts() && !oled.has_nets() && oled.lights_part(17u), "non-I/O parts highlight part-only");

    // BenchScene prefers the explicit part range over cross_highlight_net.
    {
        BenchScene scene;
        const Rect full{0.0f, 0.0f, 1280.0f, 720.0f};
        SceneInput in{};
        in.cross_highlight_net = 18u;
        SceneFrame f = scene.step(in, full, 0.016f, true, full);
        require(f.cross_highlight_part_min == 9u && f.cross_highlight_part_max == 16u, "net 18 still lights LD7..LD0");
        in.cross_highlight_part_min = 3u;
        in.cross_highlight_part_max = 3u;
        f = scene.step(in, full, 0.016f, true, full);
        require(f.cross_highlight_part_min == 3u && f.cross_highlight_part_max == 3u,
                "explicit part range wins over cross_highlight_net");
        in = SceneInput{};
        in.cross_highlight_part_min = 28u;
        in.cross_highlight_part_max = 28u;
        f = scene.step(in, full, 0.016f, true, full);
        require(f.cross_highlight_part_min == 28u && f.cross_highlight_part_max == 28u, "part range without a net");
        in = SceneInput{};
        f = scene.step(in, full, 0.016f, true, full);
        require(f.cross_highlight_part_min > f.cross_highlight_part_max, "no highlight by default");
    }
    std::cout << "PASS bench3d.highlight-bus\n";
}

void test_slow_motion() {
    require(kSpeedMenuOrder.size() == 6u && kSpeedMenuOrder[0] == SpeedMode::Slow0_5Hz &&
                kSpeedMenuOrder[4] == SpeedMode::RealTime1x && kSpeedMenuOrder[5] == SpeedMode::MaxSpeed,
            "speed menu order");
    require(std::string_view(speed_mode_menu_label(SpeedMode::Slow0_5Hz)).find("Watch Counter") != std::string_view::npos,
            "0.5 Hz menu label");
    require(!is_slow_motion(SpeedMode::RealTime1x) && !is_slow_motion(SpeedMode::MaxSpeed) &&
                is_slow_motion(SpeedMode::Slow100Hz),
            "RT / Turbo are not slow motion");

    SlowMotionClock clk;
    require(!clk.active() && clk.take(false) == 0u, "inactive by default");
    require(clk.set_mode(SpeedMode::Slow0_5Hz) && !clk.set_mode(SpeedMode::Slow0_5Hz), "set_mode reports changes");
    // 0.5 Hz: one cycle every two seconds; fractions carry across ticks.
    clk.accumulate(0.75);
    require(clk.take(false) == 0u && std::fabs(clk.pending_cycles() - 0.375) < 1e-9, "0.5 Hz: 0.75 s is 0.375 cycle");
    clk.accumulate(0.75);
    require(clk.take(false) == 0u, "0.5 Hz: 1.5 s still < 1 cycle");
    clk.accumulate(0.5);
    require(clk.take(false) == 1u && clk.pending_cycles() < 1e-9, "0.5 Hz: exactly one cycle after 2 s");
    uint32_t total = 0;
    for (int i = 0; i < 600; ++i) { // 10 s at 60 fps
        clk.accumulate(1.0 / 60.0);
        total += clk.take(false);
    }
    require(total == 5u, "0.5 Hz over 10 s = 5 cycles, got " + std::to_string(total));

    // 100 Hz: a long stall is clamped (dt <= 2 s) and dispatched in <= 256-cycle chunks.
    require(clk.set_mode(SpeedMode::Slow100Hz) && clk.pending_cycles() == 0.0, "mode switch resets the backlog");
    clk.accumulate(30.0);
    require(clk.pending_cycles() <= 200.0 + 1e-9, "dt is clamped to 2 s");
    clk.accumulate(1.0);
    clk.accumulate(1.0);
    clk.accumulate(1.0);
    const uint32_t first = clk.take(false);
    require(first == kSlowMotionMaxCyclesPerDispatch, "100 Hz dispatch clamps to 256");
    require(clk.take(false) <= 256u, "every dispatch <= 256");

    // Queue busy: nothing dispatched, nothing dropped.
    clk.reset();
    clk.accumulate(0.05); // 5 cycles
    require(clk.take(true) == 0u && std::fabs(clk.pending_cycles() - 5.0) < 1e-9, "busy queue keeps cycles pending");
    clk.accumulate(0.03);
    const uint32_t got = clk.take(false);
    require(got == 8u, "cycles accumulated while busy are dispatched later: " + std::to_string(got));
    clk.refund(got);
    require(std::fabs(clk.pending_cycles() - 8.0) < 1e-9, "refund restores undispatched cycles");
    require(clk.take(false) == 8u, "refunded cycles dispatch next");

    // Backlog cap and leaving slow motion.
    for (int i = 0; i < 100; ++i) {
        clk.accumulate(2.0);
    }
    require(clk.pending_cycles() <= kSlowMotionMaxBacklog + 1e-9, "backlog is bounded");
    require(clk.set_mode(SpeedMode::MaxSpeed) && !clk.active() && clk.pending_cycles() == 0.0 && clk.take(false) == 0u,
            "Turbo stops dispatching and drops the backlog");
    clk.accumulate(5.0);
    clk.refund(3u);
    require(clk.pending_cycles() == 0.0, "inactive clock never accumulates");
    require(slow_motion_hz(SpeedMode::Slow2Hz) == 2.0 && slow_motion_hz(SpeedMode::Slow10Hz) == 10.0 &&
                slow_motion_hz(SpeedMode::RealTime1x) == 0.0,
            "slow_motion_hz");
    std::cout << "PASS bench3d.slow-motion\n";
}

void test_input_markers() {
    std::deque<InputMarker> ring;
    for (uint64_t i = 0; i < 40u; ++i) {
        push_input_marker(ring, {i * 1000u, "SW0 \xE2\x86\x91", 16u});
    }
    require(ring.size() == kInputMarkerCap && ring.front().time_ps == 8000u && ring.back().time_ps == 39000u,
            "marker ring keeps the newest 32");
    require(format_effect_delta(0u) == "0 ns (comb)", "comb delta");
    require(format_effect_delta(800u) == "+800 ps (comb)", "sub-cycle delta");
    require(format_effect_delta(30'000u) == "+3 cyc (30 ns)", "3-cycle delta");
    require(format_effect_delta(12'500u) == "+1 cyc (12.5 ns)", "non-integer ns delta");

    auto ev = [](uint64_t t, uint32_t net, uint64_t bits) {
        vzlab::ipc::EventSlot e{};
        e.time_ps = t;
        e.net_id = net;
        e.value.bits = bits;
        e.value.width = 8u;
        return e;
    };
    const std::vector<vzlab::ipc::EventSlot> events{
        ev(0u, 18u, 0x00u), ev(0u, 16u, 0x00u), ev(50'000u, 16u, 0x01u), ev(50'000u, 18u, 0x00u),
        ev(80'000u, 18u, 0x01u), ev(200'000u, 16u, 0x00u), ev(200'000u, 18u, 0x00u),
    };
    const auto d1 = first_net_change_at_or_after(events, 18u, 50'000u);
    require(d1.has_value() && *d1 == 80'000u, "LED change 3 cycles after SW0");
    const auto d2 = first_net_change_at_or_after(events, 18u, 200'000u);
    require(d2.has_value() && *d2 == 200'000u, "same-timestamp LED change is combinational");
    require(!first_net_change_at_or_after(events, 18u, 50'000u, 70'000u).has_value(), "limit bounds the search");
    require(!first_net_change_at_or_after(events, 18u, 0u).has_value(), "no prior value -> no delta");
    require(!first_net_change_at_or_after(events, 18u, 300'000u).has_value(), "no later change");
    std::cout << "PASS bench3d.input-markers\n";
}

enum class MockVgaMode {
    NoCap,
    TimeoutThenLateReply,
    RejectInvalid,
    AgainThenAttach,
};

std::size_t count_open_fds() {
    DIR* dir = ::opendir("/proc/self/fd");
    require(dir != nullptr, "opendir(/proc/self/fd) failed");
    std::size_t count = 0u;
    while (const dirent* ent = ::readdir(dir)) {
        if (ent->d_name[0] != '.') {
            ++count;
        }
    }
    ::closedir(dir);
    return count;
}

void run_mock_vga_sup_case(MockVgaMode mode) {
    using namespace vzlab::ipc;

    std::string tmpl = (std::filesystem::temp_directory_path() /
        ("vzlab_vga_cli_" + std::to_string(::getpid()) + "_" +
         std::to_string(static_cast<int>(mode)) + "_XXXXXX")).string();
    char* created = ::mkdtemp(tmpl.data());
    require(created != nullptr, "mkdtemp failed for VGA attach test");
    const std::filesystem::path dir(created);
    struct DirCleanup {
        std::filesystem::path p;
        ~DirCleanup() {
            std::error_code ec;
            std::filesystem::remove_all(p, ec);
        }
    } cleanup{dir};
    const auto sock_path = dir / "ctl.sock";
    Fd listener = vzlab::ipc::listen(sock_path);

    constexpr uint64_t kFullGen = 0x2233445566778899ULL;
    const uint32_t kVisualGen = visual_generation_tag(kFullGen);

    std::string err;
    VisualMapping server_client_vm;
    require(create_board_visual_shared(kVisualGen, kBoardVisualRoleClient, server_client_vm, err),
            "create_board_visual_shared failed: " + err);
    BoardVisualState init_vis{};
    init_vis.epoch = 1u;
    require(publish_board_visual(*server_client_vm.region, init_vis, true),
            "publish_board_visual failed");

    VgaMapping vga_vm;
    Fd vga_ro_fd;
    if (mode == MockVgaMode::TimeoutThenLateReply || mode == MockVgaMode::AgainThenAttach) {
        require(create_vga_visual_shared(kVisualGen, vga_vm, err),
                "create_vga_visual_shared failed: " + err);
        set_vga_source_state(*vga_vm.rw(), VgaSource::Live);
        require(seal_vga_visual_future_write(vga_vm.fd, err),
                "seal_vga_visual_future_write failed: " + err);
        require(reopen_vga_fd_readonly(vga_vm.fd, vga_ro_fd, err),
                "reopen_vga_fd_readonly failed: " + err);
    }

    std::atomic<int> accept_count{0};
    std::atomic<int> vga_req_count{0};
    std::atomic<int64_t> vga_req_steady_ns{0};
    std::atomic<bool> status_handled{false};
    std::atomic<bool> late_reply_ready{false};
    std::atomic<bool> client_done{false};

    std::thread mock_sup([&]() {
        pollfd lp{listener.value, POLLIN, 0};
        if (::poll(&lp, 1, 3000) <= 0) {
            return;
        }
        Fd peer(::accept4(listener.value, nullptr, nullptr, SOCK_CLOEXEC | SOCK_NONBLOCK));
        if (!peer) {
            return;
        }
        accept_count.fetch_add(1, std::memory_order_relaxed);

        Shared peer_shared = create_shared(kFullGen, 2u);
        Snapshot snap{};
        snap.generation = kFullGen;
        snap.serial = 1u;
        snap.boundary = 1u;
        snap.state = State::paused;
        constexpr unsigned kPlWidths[signal_count]{
            1, 1, 8, 1, 1, 1, 1, 8, 8, 8, 1, 1, 1, 8, 1, 1, 8, 5, 8, 7, 7};
        for (std::size_t n = 0u; n < signal_count; ++n) {
            snap.signals[n].width = kPlWidths[n];
        }
        publish(peer_shared.region(), snap);

        Message hello{};
        hello.kind = Kind::hello;
        hello.generation = kFullGen;
        if (!vzlab::ipc::send(peer.value, hello, {peer_shared.memory.value, peer_shared.notify.value})) {
            return;
        }
        notify(peer_shared.notify.value);

        for (;;) {
            pollfd pp{peer.value, POLLIN, 0};
            const int pr = ::poll(&pp, 1, 3000);
            if (pr <= 0 || (pp.revents & (POLLERR | POLLHUP)) != 0) {
                break;
            }

            BoardVisualAttachRequest bpeek{};
            const ssize_t peek_n = ::recv(peer.value, &bpeek, sizeof(bpeek), MSG_PEEK | MSG_TRUNC | MSG_DONTWAIT);
            if (peek_n == static_cast<ssize_t>(sizeof(BoardVisualAttachRequest)) &&
                bpeek.magic_value == kBoardVisualAttachMagic) {
                BoardVisualAttachRequest breq{};
                (void)::recv(peer.value, &breq, sizeof(breq), MSG_DONTWAIT);
                BoardVisualAttachReply brep{};
                brep.magic_value = kBoardVisualAttachMagic;
                brep.visual_version = kBoardVisualVersion;
                brep.generation = kVisualGen;
                brep.status = 0u;
                brep.reserved = (mode == MockVgaMode::NoCap) ? 0u : kBoardVisualAttachCapVga;
                std::string serr;
                (void)send_board_visual_attach_reply(peer.value, brep, server_client_vm.fd, serr);
                continue;
            }
            if (peek_n == static_cast<ssize_t>(sizeof(VgaVisualAttachRequest)) &&
                bpeek.magic_value == kVgaAttachMagic) {
                VgaVisualAttachRequest vreq{};
                (void)::recv(peer.value, &vreq, sizeof(vreq), MSG_DONTWAIT);
                const int n_req = vga_req_count.fetch_add(1, std::memory_order_relaxed) + 1;
                if (mode == MockVgaMode::TimeoutThenLateReply) {
                    const int64_t expected_zero = 0;
                    const int64_t now_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                        std::chrono::steady_clock::now().time_since_epoch()).count();
                    int64_t prev = expected_zero;
                    (void)vga_req_steady_ns.compare_exchange_strong(prev, now_ns, std::memory_order_release);
                    // Intentionally ignore so client hits 250 ms timeout.
                    continue;
                }
                VgaVisualAttachReply vrep{};
                vrep.magic_value = kVgaAttachMagic;
                vrep.version = kVgaVisualVersion;
                vrep.generation = kVisualGen;
                std::string serr;
                if (mode == MockVgaMode::RejectInvalid) {
                    vrep.status = static_cast<uint32_t>(-static_cast<int>(Status::invalid));
                    (void)send_vga_visual_attach_reply(peer.value, vrep, -1, serr);
                } else if (mode == MockVgaMode::AgainThenAttach) {
                    if (n_req == 1) {
                        vrep.status = static_cast<uint32_t>(-static_cast<int>(Status::again));
                        (void)send_vga_visual_attach_reply(peer.value, vrep, -1, serr);
                    } else {
                        vrep.status = 0u;
                        (void)send_vga_visual_attach_reply(peer.value, vrep, vga_ro_fd.value, serr);
                    }
                }
                continue;
            }

            Message req{};
            if (!vzlab::ipc::receive(peer.value, req)) {
                continue;
            }
            if (req.op == Op::status) {
                if (mode == MockVgaMode::TimeoutThenLateReply) {
                    VgaVisualAttachReply late_rep{};
                    late_rep.magic_value = kVgaAttachMagic;
                    late_rep.version = kVgaVisualVersion;
                    late_rep.generation = kVisualGen;
                    late_rep.status = 0u;
                    std::string serr;
                    (void)send_vga_visual_attach_reply(peer.value, late_rep, vga_ro_fd.value, serr);
                    vga_ro_fd = Fd{};
                }
                Message rep = req;
                rep.kind = Kind::completed;
                rep.status = Status::ok;
                rep.generation = kFullGen;
                rep.value = 1u;
                rep.boundary = 1u;
                (void)vzlab::ipc::send(peer.value, rep);
                status_handled.store(true, std::memory_order_release);
                late_reply_ready.store(true, std::memory_order_release);

                const auto close_deadline =
                    std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
                while (!client_done.load(std::memory_order_acquire) &&
                       std::chrono::steady_clock::now() < close_deadline) {
                    pollfd wp{peer.value, POLLIN, 0};
                    const int wr = ::poll(&wp, 1, 25);
                    if (wr > 0) {
                        if ((wp.revents & (POLLHUP | POLLERR)) != 0) {
                            break;
                        }
                        if ((wp.revents & POLLIN) != 0) {
                            char tmp = 0;
                            const ssize_t rn = ::recv(peer.value, &tmp, 1, MSG_PEEK | MSG_DONTWAIT);
                            if (rn == 0 || (rn < 0 && errno != EAGAIN && errno != EWOULDBLOCK && errno != EINTR)) {
                                break;
                            }
                        }
                    }
                }
                break;
            }
        }
    });

    struct JoinGuard {
        std::atomic<bool>& done;
        std::thread& t;
        ~JoinGuard() {
            done.store(true, std::memory_order_release);
            if (t.joinable()) {
                t.join();
            }
        }
    } join_guard{client_done, mock_sup};

    const auto t0 = std::chrono::steady_clock::now();
    VerifiedControlClient client(sock_path);
    const auto t1 = std::chrono::steady_clock::now();
    const auto ctor_ms = std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count();

    require(client.visual_attached(), "expected visual_attached() == true");
    if (mode == MockVgaMode::AgainThenAttach) {
        require(client.vga_attached() && client.vga_region() != nullptr,
                "expected vga_attached() == true after Status::again retry");
        require(vga_req_count.load(std::memory_order_relaxed) == 2,
                "expected exactly 2 VGA attach requests for Status::again retry");
    } else {
        require(!client.vga_attached() && client.vga_region() == nullptr,
                "expected vga_attached() == false");
        if (mode == MockVgaMode::NoCap) {
            require(vga_req_count.load(std::memory_order_relaxed) == 0,
                    "vga-caps-gating must send 0 VGA attach requests");
        } else if (mode == MockVgaMode::TimeoutThenLateReply) {
            const int64_t req_ns = vga_req_steady_ns.load(std::memory_order_acquire);
            require(req_ns != 0, "mock supervisor did not observe VgaVisualAttachRequest");
            const int64_t t1_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(
                t1.time_since_epoch()).count();
            const int64_t vga_ms = (t1_ns - req_ns) / 1'000'000LL;
            require(vga_ms >= 230 && vga_ms < 350,
                    "vga-attach-timeout VGA wait out of bounds: " + std::to_string(vga_ms) + " ms");
            require(ctor_ms < 1500,
                    "vga-attach-timeout outer ctor deadline exceeded: " + std::to_string(ctor_ms) + " ms");
        }
    }

    Message status_req{};
    status_req.kind = Kind::request;
    status_req.op = Op::status;
    status_req.request_id = 88u;
    require(client.send(status_req), "failed to send Op::status");

    if (mode == MockVgaMode::TimeoutThenLateReply) {
        const auto wait_deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
        while (!late_reply_ready.load(std::memory_order_acquire) &&
               std::chrono::steady_clock::now() < wait_deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        require(late_reply_ready.load(std::memory_order_acquire),
                "mock supervisor did not emit late reply in time");
    }

    const std::size_t fds_before = count_open_fds();
    bool got_reply = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(2000);
    while (std::chrono::steady_clock::now() < deadline && !got_reply) {
        pollfd cp{client.socket_fd(), POLLIN, 0};
        if (::poll(&cp, 1, 25) > 0) {
            for (const auto& msg : client.receive()) {
                if (msg.request_id == 88u && msg.kind == Kind::completed && msg.status == Status::ok) {
                    got_reply = true;
                    break;
                }
            }
        }
    }
    const std::size_t fds_after = count_open_fds();

    require(got_reply, "client did not receive Op::status completion");
    if (mode == MockVgaMode::TimeoutThenLateReply) {
        require(fds_after == fds_before,
                "drain_late_visual_attach_replies leaked an fd: before=" +
                std::to_string(fds_before) + " after=" + std::to_string(fds_after));
    }

    client_done.store(true, std::memory_order_release);
    client.close();
    mock_sup.join();

    require(status_handled.load(std::memory_order_acquire), "mock supervisor did not handle Op::status");
    require(accept_count.load(std::memory_order_relaxed) == 1,
            "expected accept_count == 1, got " + std::to_string(accept_count.load(std::memory_order_relaxed)));
}

void test_vga_caps_gating() {
    run_mock_vga_sup_case(MockVgaMode::NoCap);
    std::cout << "PASS bench3d.vga-caps-gating\n";
}

void test_vga_attach_timeout() {
    run_mock_vga_sup_case(MockVgaMode::TimeoutThenLateReply);
    std::cout << "PASS bench3d.vga-attach-timeout\n";
}

void test_vga_attach_rejected() {
    run_mock_vga_sup_case(MockVgaMode::RejectInvalid);
    run_mock_vga_sup_case(MockVgaMode::AgainThenAttach);
    std::cout << "PASS bench3d.vga-attach-rejected\n";
}

// ---- Slice A: camera zoom / pan, plan-view lighting, board power, HUD z-order -------------------

Vec2 camera_project(const OrbitCamera& cam, const Vec3& world, const Rect& vp) {
    Mat4 view{}, proj{};
    Vec3 eye{};
    cam.compute_matrices(vp.w / vp.h, view, proj, eye);
    return project_to_screen(world, proj * view, vp);
}

void settle_camera(OrbitCamera& cam, float seconds = 2.0f) {
    for (float t = 0.0f; t < seconds; t += 0.016f) {
        cam.step(0.016f);
    }
}

void test_camera_zoom() {
    const Rect vp{0.0f, 44.0f, 1440.0f, 856.0f};

    // ~15 % per notch, logarithmic: Hero (474 mm) -> I/O close-up (135 mm) in ~7.7 notches.
    {
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::IsometricDesk, true);
        cam.zoom(1.0f, nullptr, true);
        require(approx(cam.distance_mm, 474.0f * 0.85f, 0.05f), "one wheel notch must zoom in by 15 %");
        cam.zoom(-1.0f, nullptr, true);
        require(approx(cam.distance_mm, 474.0f, 0.05f), "zoom out must invert zoom in exactly");
        cam.zoom(7.7f, nullptr, true);
        require(approx(cam.distance_mm, 135.0f, 2.0f), "Hero -> I/O close-up must take ~7.7 notches");
        require(!cam.zoom_tracking && !cam.zoom_has_pivot, "instant zoom leaves no pending animation");
    }

    // A pivot-less notch must drop the previous notch's pivot (and keep accumulating the goal).
    {
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::IsometricDesk, true);
        const Vec3 pivot{10.0f, 0.0f, 10.0f};
        cam.zoom(1.0f, &pivot, false);
        require(cam.zoom_has_pivot, "a pivoted notch records its pivot");
        const float goal_after_first = cam.zoom_goal_mm;
        cam.zoom(1.0f, nullptr, false);
        require(!cam.zoom_has_pivot, "a pivot-less notch must clear the stale pivot");
        require(cam.zoom_goal_mm < goal_after_first, "the zoom goal still accumulates across notches");
    }

    // Smoothing: a notch eases toward its goal and settles; notches accumulate on the goal.
    {
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::IsometricDesk, true);
        cam.zoom(1.0f);
        cam.zoom(1.0f);
        require(cam.zoom_tracking && approx(cam.zoom_goal_mm, 474.0f * 0.85f * 0.85f, 0.05f),
                "queued notches accumulate on the goal distance");
        cam.step(0.016f);
        require(cam.distance_mm < 474.0f && cam.distance_mm > cam.zoom_goal_mm, "zoom eases toward its goal");
        settle_camera(cam);
        require(approx(cam.distance_mm, 474.0f * 0.85f * 0.85f, 0.05f) && !cam.zoom_tracking,
                "zoom settles exactly on the goal");
    }

    // Clamps [40, 1600] mm, instant and smoothed.
    {
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::IsometricDesk, true);
        cam.zoom(500.0f, nullptr, true);
        require(approx(cam.distance_mm, 40.0f, 1e-3f), "zoom-in clamps at 40 mm");
        cam.zoom(-500.0f, nullptr, true);
        require(approx(cam.distance_mm, 1600.0f, 1e-3f), "zoom-out clamps at 1600 mm");
        cam.zoom(500.0f);
        settle_camera(cam, 3.0f);
        require(approx(cam.distance_mm, 40.0f, 0.01f), "smoothed zoom-in clamps at 40 mm");
        require(OrbitCamera::kMinDistanceMm == 40.0f && OrbitCamera::kMaxDistanceMm == 1600.0f,
                "camera zoom range constants");
        // solve_framing and the zoom clamp share one range, so a framed shot never snaps inward.
        std::array<Vec3, kBoardFramingMaxPoints> pts{};
        const std::size_t n = collect_board_framing_points(PmodCardsRenderState{}, pts);
        for (const float w : {600.0f, 1440.0f, 2400.0f}) {
            const Rect full{0.0f, 0.0f, w, 800.0f};
            const FramingSolution sol =
                OrbitCamera::solve_framing(pts.data(), n, 26.0f, 35.0f, 27.0f, false, full, full);
            require(!sol.ok || (sol.distance_mm >= 40.0f && sol.distance_mm <= 1600.0f),
                    "framing solutions stay inside the zoom range");
        }
    }

    // The point under the cursor stays put on screen, in perspective AND ortho, for both the
    // smoothed and the instant path.
    for (const bool ortho : {false, true}) {
        for (const bool instant : {false, true}) {
            OrbitCamera cam{};
            cam.apply_preset(CameraPreset::IsometricDesk, true);
            cam.ortho_mode = ortho;
            const Vec3 pivot{38.0f, kBoardThicknessMm, -22.0f};
            const Vec2 before = camera_project(cam, pivot, vp);
            cam.zoom(4.0f, &pivot, instant);
            settle_camera(cam);
            const Vec2 after = camera_project(cam, pivot, vp);
            require(cam.distance_mm < 474.0f * 0.6f, "pivot zoom must actually zoom");
            require(std::abs(after.x - before.x) < 0.1f && std::abs(after.y - before.y) < 0.1f,
                    ortho ? "ortho cursor-pivot zoom must keep the cursor point fixed"
                          : "perspective cursor-pivot zoom must keep the cursor point fixed");
            // Zooming back out about the same pivot is also screen-invariant.
            cam.zoom(-4.0f, &pivot, instant);
            settle_camera(cam);
            const Vec2 back = camera_project(cam, pivot, vp);
            require(std::abs(back.x - before.x) < 0.1f && std::abs(back.y - before.y) < 0.1f,
                    "cursor-pivot zoom-out must keep the cursor point fixed");
        }
    }

    // Cursor pivot: pick hit when over a part, otherwise the PCB plane (y = 1.6 mm).
    {
        BenchScene scene;
        scene.camera().apply_preset(CameraPreset::IsometricDesk, true);
        SceneInput in{};
        const SceneFrame f = scene.step(in, vp, 0.0f, true);
        const PartSpec* sw3 = find_part_by_name("SW3");
        const Vec2 sp = project_to_screen(sw3->center_mm, f.view_proj, vp);
        const auto hit_pivot = scene.cursor_pivot(sp.x, sp.y, vp);
        require(hit_pivot.has_value() && std::abs(hit_pivot->x - sw3->center_mm.x) < 8.0f,
                "cursor pivot over a part is the pick hit");
        const Vec2 pcb_sp = project_to_screen({-60.0f, kBoardThicknessMm, 10.0f}, f.view_proj, vp);
        const auto pcb_pivot = scene.cursor_pivot(pcb_sp.x, pcb_sp.y, vp);
        require(pcb_pivot.has_value(), "cursor pivot over bare PCB exists");
        const Vec2 desk_sp = project_to_screen({-150.0f, 0.0f, -120.0f}, f.view_proj, vp);
        const auto desk_pivot = scene.cursor_pivot(desk_sp.x, desk_sp.y, vp);
        require(desk_pivot.has_value() && approx(desk_pivot->y, kBoardThicknessMm, 1e-2f),
                "cursor pivot off the board falls back to the PCB plane y = 1.6");
        require(!scene.cursor_pivot(vp.x - 10.0f, vp.y - 10.0f, vp).has_value(),
                "cursor outside the viewport has no pivot");
    }

    // Grab-hand pan: dragging the cursor moves the board with it ~1:1 (right -> right, DOWN -> down).
    for (const bool ortho : {false, true}) {
        for (const CameraPreset preset : {CameraPreset::TopDown, CameraPreset::IsometricDesk}) {
            OrbitCamera cam{};
            cam.apply_preset(preset, true);
            cam.ortho_mode = ortho;
            const Vec3 p{10.0f, kBoardThicknessMm, 6.0f};
            const Vec2 s0 = camera_project(cam, p, vp);
            cam.pan_screen(0.0f, 30.0f, vp.h); // drag DOWN by 30 px
            const Vec2 s1 = camera_project(cam, p, vp);
            require(s1.y > s0.y + 20.0f && s1.y < s0.y + 40.0f && std::abs(s1.x - s0.x) < 1.0f,
                    "dragging down must move the board down ~1:1 (inverted-Y pan fixed)");
            cam.pan_screen(30.0f, 0.0f, vp.h); // drag RIGHT by 30 px
            const Vec2 s2 = camera_project(cam, p, vp);
            require(s2.x > s1.x + 20.0f && s2.x < s1.x + 40.0f && std::abs(s2.y - s1.y) < 1.0f,
                    "dragging right must move the board right ~1:1");
        }
    }
    {
        // Exact in the plan ortho view.
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::TopDown, true);
        cam.ortho_mode = true;
        const Vec3 p{10.0f, kBoardThicknessMm, 6.0f};
        const Vec2 s0 = camera_project(cam, p, vp);
        cam.pan_screen(-12.0f, 18.0f, vp.h);
        const Vec2 s1 = camera_project(cam, p, vp);
        require(std::abs((s1.x - s0.x) - (-12.0f)) < 0.5f && std::abs((s1.y - s0.y) - 18.0f) < 0.5f,
                "plan-view pan is exactly 1:1 with the cursor");
    }

    // Render-on-demand: camera motion started AFTER a frame's step (wheel / orbit / pan) must keep
    // the scene asking for frames so SDL never sleeps 100 ms from idle.
    {
        BenchScene scene;
        SceneInput in{};
        auto settle_scene = [&] {
            for (int i = 0; i < 600 && scene.wants_redraw(); ++i) {
                (void)scene.step(in, vp, 0.016f, false);
            }
        };
        settle_scene();
        require(!scene.wants_redraw(), "idle scene must not want a redraw");
        scene.camera().zoom(1.0f);
        require(scene.wants_redraw(), "zoom must request redraw");
        settle_scene();
        require(!scene.wants_redraw(), "scene settles after zoom");
        scene.camera().orbit(2.0f, 1.0f);
        require(scene.wants_redraw(), "orbit must request redraw");
        settle_scene();
        require(!scene.wants_redraw(), "scene settles after orbit glide");
        scene.camera().pan(5.0f, 5.0f);
        require(scene.wants_redraw(), "pan must request redraw");
        settle_scene();
        require(!scene.wants_redraw(), "scene settles after pan");
        scene.camera().apply_preset(CameraPreset::PmodEdge, false);
        require(scene.wants_redraw(), "preset transition must request redraw");
        settle_scene();
        require(!scene.wants_redraw(), "scene settles after preset transition");
    }

    // Singularity-free basis: exactly top-down keeps the yaw and a fixed "north" (screen-up = -Z at yaw 0).
    {
        for (const float yaw : {0.0f, 90.0f, 180.0f, 270.0f, 33.0f}) {
            Vec3 right{}, up{}, fwd{};
            OrbitCamera::view_basis(yaw, 90.0f, right, up, fwd);
            require(approx(length(right), 1.0f, 1e-4f) && approx(length(up), 1.0f, 1e-4f) &&
                        approx(length(fwd), 1.0f, 1e-4f),
                    "basis vectors must be unit length at pitch 90");
            require(std::abs(dot(right, up)) < 1e-4f && std::abs(dot(right, fwd)) < 1e-4f &&
                        std::abs(dot(up, fwd)) < 1e-4f,
                    "basis must be orthogonal at pitch 90");
            OrbitCamera cam{};
            cam.apply_preset(CameraPreset::TopDown, true);
            cam.yaw_deg = yaw;
            const Vec2 c = camera_project(cam, cam.target, vp);
            const Vec2 r = camera_project(cam, cam.target + right * 10.0f, vp);
            const Vec2 u = camera_project(cam, cam.target + up * 10.0f, vp);
            require(r.x > c.x + 1.0f && u.y < c.y - 1.0f, "view basis maps right -> screen right, up -> screen up");
        }
        Vec3 right{}, up{}, fwd{};
        OrbitCamera::view_basis(0.0f, 90.0f, right, up, fwd);
        require(approx(up.z, -1.0f, 1e-4f), "plan view keeps the connector edge (-Z) at the screen top");
    }

    // Plan-view yaw magnet and slowed horizontal drag.
    {
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::TopDown, true);
        cam.yaw_deg = 5.0f;
        cam.orbit(10.0f, 0.0f);
        require(approx(cam.yaw_deg, 10.0f, 1e-3f), "horizontal drag is halved in the plan view");
        cam.yaw_deg = 94.0f;
        require(cam.release_orbit() && cam.yaw_magnet_active, "yaw within 8 deg of a cardinal engages the magnet");
        settle_camera(cam, 0.3f);
        require(approx(cam.yaw_deg, 90.0f, 1e-3f) && !cam.yaw_magnet_active, "magnet settles on the cardinal yaw");
        cam.yaw_deg = 20.0f;
        require(!cam.release_orbit(), "yaw outside the capture band is left alone");
        OrbitCamera hero{};
        hero.apply_preset(CameraPreset::IsometricDesk, true);
        hero.yaw_deg = 3.0f;
        require(!hero.release_orbit(), "no yaw magnet in the Hero view");
        const float y0 = hero.yaw_deg;
        hero.orbit(10.0f, 0.0f);
        require(approx(hero.yaw_deg - y0, 10.0f, 1e-3f), "full-speed horizontal drag below 80 deg pitch");
    }
    // Cursor-anchored zoom-out extrapolates away from the pivot: the target must stay inside the pan bounds.
    {
        OrbitCamera cam{};
        cam.apply_preset(CameraPreset::TopDown, true);
        cam.target = {OrbitCamera::kPanLimitX - 1.0f, cam.target.y, OrbitCamera::kPanLimitZ - 1.0f};
        const Vec3 pivot{-OrbitCamera::kPanLimitX, kBoardThicknessMm, -OrbitCamera::kPanLimitZ};
        for (int i = 0; i < 12; ++i) {
            cam.zoom(-4.0f, &pivot, true);
            settle_camera(cam);
            require(std::abs(cam.target.x) <= OrbitCamera::kPanLimitX + 1e-3f &&
                        std::abs(cam.target.z) <= OrbitCamera::kPanLimitZ + 1e-3f,
                    "cursor-anchored zoom-out must keep the target within the pan limits");
        }
    }
    std::cout << "PASS bench3d.camera-zoom\n";
}

void test_top_lighting() {
    // Hero is bit-identical to the legacy world-fixed key (blend weight 0).
    require(top_lamp_blend(35.0f) == 0.0f && top_lamp_blend(62.0f) == 0.0f, "no blend below 62 deg");
    require(top_lamp_blend(84.0f) == 1.0f && top_lamp_blend(90.0f) == 1.0f, "full blend from 84 deg");
    require(top_lamp_blend(73.0f) > 0.0f && top_lamp_blend(73.0f) < 1.0f, "smooth blend between 62 and 84 deg");
    float prev = -1.0f;
    for (float p = 30.0f; p <= 90.0f; p += 1.0f) {
        const float w = top_lamp_blend(p);
        require(w >= prev, "blend weight must be monotonic in pitch");
        prev = w;
    }
    for (const float yaw : {0.0f, 26.0f, 90.0f, 180.0f, 270.0f}) {
        const Vec3 studio_legacy = normalized({-0.46f, 0.83f, 0.32f});
        const Vec3 keyshot_legacy = normalized({-0.58f, 0.72f, 0.38f});
        const Vec3 s = key_light_direction(LightingRig::Studio, yaw, 35.0f);
        const Vec3 k = key_light_direction(LightingRig::KeyShot, yaw, 35.0f);
        require(s.x == studio_legacy.x && s.y == studio_legacy.y && s.z == studio_legacy.z,
                "Studio Hero key light must be bit-identical to the legacy direction");
        require(k.x == keyshot_legacy.x && k.y == keyshot_legacy.y && k.z == keyshot_legacy.z,
                "KeyShot Hero key light must be bit-identical to the legacy direction");
    }

    // Plan view: the lamp sits at the screen's upper-left at ANY yaw, ~60 deg above the board.
    for (const LightingRig rig : {LightingRig::Studio, LightingRig::KeyShot, LightingRig::DarkLab}) {
        for (const float yaw : {0.0f, 90.0f, 180.0f, 270.0f, 45.0f}) {
            const Vec3 l = key_light_direction(rig, yaw, 90.0f);
            Vec3 right{}, up{}, fwd{};
            OrbitCamera::view_basis(yaw, 90.0f, right, up, fwd);
            const float sx = dot(l, right); // screen x of the direction TO the light (+ = right)
            const float sy = dot(l, up);    // screen y (+ = up)
            require(sx < -0.3f, "plan-view light must come from screen left");
            require(sy > 0.1f, "plan-view light must come from screen top (shadows fall down)");
            require(l.y > 0.8f && l.y < 0.95f, "plan-view light elevation ~60 deg");
            require(approx(length(l), 1.0f, 1e-4f), "light direction is unit length");
        }
    }
    // Quantisation: sub-quarter-degree camera noise never changes the light (no shadow re-render);
    // outside the blend band the light is constant for every yaw (no per-yaw re-render in Hero).
    {
        const Vec3 a = quantized_key_light_direction(LightingRig::Studio, 10.01f, 90.0f);
        const Vec3 b = quantized_key_light_direction(LightingRig::Studio, 10.05f, 90.0f);
        const Vec3 c = quantized_key_light_direction(LightingRig::Studio, 10.30f, 90.0f);
        require(a.x == b.x && a.y == b.y && a.z == b.z, "0.25 deg quantisation absorbs tiny yaw changes");
        require(!(a.x == c.x && a.z == c.z), "a visible yaw step changes the plan-view light");
        const Vec3 h0 = quantized_key_light_direction(LightingRig::Studio, 0.0f, 35.0f);
        const Vec3 h1 = quantized_key_light_direction(LightingRig::Studio, 123.0f, 35.0f);
        require(h0.x == h1.x && h0.y == h1.y && h0.z == h1.z, "Hero light is yaw-independent");
    }
    std::cout << "PASS bench3d.top-lighting\n";
}

void test_board_power() {
    SceneInput lit{};
    lit.leds_val = 0xFFu;
    lit.leds_x = 0x01u;
    lit.leds_z = 0x02u;
    lit.power_good = true;
    lit.done_led = true;
    lit.eth_link = true;
    lit.eth_act = true;
    lit.oled_active = true;
    lit.has_visual_state = true;
    lit.led_duty.fill(1.0f);
    lit.led_x_mask = 0x0Fu;
    lit.led_z_mask = 0x30u;
    lit.led_fault_mask = 0x40u;
    lit.pmod_cards.oled_valid = true;
    lit.pmod_cards.oled_display_on = true;
    lit.pmod_cards.ssd_seg_glow.fill(1.0f);
    lit.switches_val = 0xA5u;
    lit.has_pmod_visual = true;
    lit.pmod_pins[3] = vzlab::ipc::PmodPinVisual{1u, vzlab::ipc::PmodPinLevel::kHigh, 0u, 200u};
    lit.pmod_pins[17] = vzlab::ipc::PmodPinVisual{1u, vzlab::ipc::PmodPinLevel::kX, vzlab::ipc::PmodPinFault::kStuckX, 0u};

    SceneInput off = lit;
    apply_board_power(off, false, true);
    require(!off.has_pmod_visual, "power off: Pmod header electrical state is suppressed");
    for (const auto& pin : off.pmod_pins) {
        require(pin == vzlab::ipc::PmodPinVisual{}, "power off: no Pmod pin level, activity or fault illumination");
    }
    require(!off.board_power_on && !off.power_good && !off.done_led, "power off: LD13 and LD12 are dark");
    require(off.leds_val == 0u && off.leds_x == 0u && off.leds_z == 0u, "power off: user LEDs are dark");
    require(!off.eth_link && !off.eth_act, "power off: Ethernet LEDs are dark");
    require(!off.oled_active && !off.pmod_cards.oled_display_on, "power off: OLED is blank");
    for (const float d : off.led_duty) {
        require(d == 0.0f, "power off: every LED duty is zero");
    }
    require(off.led_x_mask == 0u && off.led_z_mask == 0u && off.led_fault_mask == 0u, "power off: X/Z/fault cleared");
    for (const float g : off.pmod_cards.ssd_seg_glow) {
        require(g == 0.0f, "power off: SSD segments dark");
    }
    require(off.switches_val == 0xA5u, "slide switches stay movable while powered off");
    require(!vga_signal_visible(false, true) && vga_signal_visible(true, true) && !vga_signal_visible(true, false),
            "VGA shows 'No signal' while powered off");
    require(std::string_view(board_power_status_label(false)) == "Powered off", "status text");

    // Power on: LD13 lights immediately; LD12 DONE follows once the boot delay elapsed.
    SceneInput booting = lit;
    booting.power_good = false;
    booting.led_duty[vzlab::ipc::kBoardLedPower] = 0.0f;
    apply_board_power(booting, true, false);
    require(booting.board_power_on && booting.power_good && booting.led_duty[vzlab::ipc::kBoardLedPower] >= 1.0f,
            "power on restores LD13 at once");
    require(!booting.done_led && booting.led_duty[vzlab::ipc::kBoardLedDone] == 0.0f, "DONE stays dark during boot");
    SceneInput done = lit;
    apply_board_power(done, true, true);
    require(done.has_pmod_visual && done.pmod_pins[3].level == vzlab::ipc::PmodPinLevel::kHigh,
            "power on keeps the Pmod header electrical state");
    require(done.power_good && done.done_led && done.led_duty[vzlab::ipc::kBoardLedDone] == 1.0f,
            "DONE lit once the boot delay elapsed");

    // 600 ms DONE delay (instant in deterministic captures).
    BoardBootSequence boot;
    require(boot.done_ready() && !boot.active(), "settled board has DONE up");
    boot.begin(false);
    require(!boot.done_ready() && boot.active(), "boot starts with DONE low");
    boot.step(0.30f);
    require(!boot.done_ready(), "DONE still low at 300 ms");
    boot.step(0.29f);
    require(!boot.done_ready(), "DONE still low at 590 ms");
    boot.step(0.02f);
    require(boot.done_ready() && !boot.active(), "DONE rises at 600 ms");
    boot.begin(true);
    require(boot.done_ready(), "deterministic boot is instant");
    boot.begin(false);
    boot.step(5.0f);
    require(boot.done_ready(), "large dt clamps");

    // The scene reflects it: LD13 / LD12 emissive state and the SW8 slider (ON left, OFF right).
    {
        BenchScene scene;
        const Rect vp{0.0f, 44.0f, 960.0f, 640.0f};
        const PartSpec* sw8 = find_part_by_id(kPartIdPowerSwitch);
        require(sw8 != nullptr, "SW8 part");
        auto slider_x = [&](const SceneFrame& f) {
            for (const auto& dp : f.dynamic_parts) {
                if (dp.part_id == kPartIdPowerSwitch) {
                    return dp.model.at(0, 3);
                }
            }
            throw std::runtime_error("SW8 slider dynamic part missing");
        };
        SceneInput in{};
        in.done_led = true;
        SceneFrame f{};
        for (int i = 0; i < 60; ++i) {
            f = scene.step(in, vp, 0.016f, false);
        }
        require(approx(slider_x(f), sw8->center_mm.x - 1.65f, 0.05f), "SW8 slider rests left when ON");
        require(f.leds[kEmissivePower].intensity > 0.9f && f.leds[kEmissiveDone].intensity > 0.9f, "LD13 + LD12 lit");
        SceneInput off_in = in;
        apply_board_power(off_in, false, true);
        for (int i = 0; i < 90; ++i) {
            f = scene.step(off_in, vp, 0.016f, false);
        }
        require(approx(slider_x(f), sw8->center_mm.x + 1.65f, 0.05f), "SW8 slider slides right (3.3 mm) when OFF");
        require(f.leds[kEmissivePower].intensity == 0.0f && f.leds[kEmissiveDone].intensity == 0.0f,
                "LD13 + LD12 dark when powered off");
        for (int i = 0; i < 90; ++i) {
            f = scene.step(in, vp, 0.016f, false);
        }
        require(approx(slider_x(f), sw8->center_mm.x - 1.65f, 0.05f), "SW8 slider returns left when switched back ON");
    }
    std::cout << "PASS bench3d.board-power\n";
}

void test_overlay_zorder() {
    const HudRect safe = HudRect::from_size(0.0f, 44.0f, 1440.0f, 856.0f);
    for (const HudRect& safe_rect : {safe, HudRect::from_size(0.0f, 44.0f, 880.0f, 676.0f)}) {
        HudRegionAllocator alloc(safe_rect, 10.0f);
        // Fixed HUD: camera dock bottom-left, toast + hint bottom-right, telemetry top-right.
        const HudRect dock = HudRect::from_size(safe_rect.x0 + 12.0f, safe_rect.y1 - 52.0f, 470.0f, 40.0f);
        const HudRect toast = HudRect::from_size(safe_rect.x1 - 340.0f, safe_rect.y1 - 52.0f, 326.0f, 36.0f);
        const HudRect hint = HudRect::from_size(safe_rect.x1 - 540.0f, safe_rect.y1 - 96.0f, 526.0f, 28.0f);
        const HudRect telem = HudRect::from_size(safe_rect.x1 - 420.0f, safe_rect.y0 + 12.0f, 406.0f, 28.0f);
        for (const HudRect& r : {dock, toast, hint, telem, HudRect{}}) {
            alloc.reserve(r);
        }
        require(alloc.reserved().size() == 4u, "empty rects are never reserved");

        const float card_w = 280.0f;
        const float card_h = 96.0f;
        int placed = 0;
        int total = 0;
        for (float ay = safe_rect.y0; ay <= safe_rect.y1; ay += 37.0f) {
            for (float ax = safe_rect.x0; ax <= safe_rect.x1; ax += 53.0f) {
                for (const float jitter : {0.0f, 9.0f, -14.0f}) {
                    const HudPoint anchor{ax, ay};
                    const HudPoint cursor{ax + jitter, ay + jitter * 0.5f};
                    ++total;
                    const auto card = alloc.place_card(card_w, card_h, anchor, cursor);
                    if (!card.has_value()) {
                        continue;
                    }
                    ++placed;
                    require(!alloc.overlaps_reserved(*card), "hover card must not overlap any reserved HUD rect");
                    for (const HudRect& r : {dock, toast, hint, telem}) {
                        require(!card->overlaps(r), "hover card overlaps a fixed HUD element");
                    }
                    require(card->x0 >= safe_rect.x0 && card->x1 <= safe_rect.x1 &&
                                card->y0 >= safe_rect.y0 && card->y1 <= safe_rect.y1,
                            "hover card must stay inside the safe viewport");
                    require(approx(card->width(), card_w, 1e-3f) && approx(card->height(), card_h, 1e-3f),
                            "placed card keeps its size");
                    require(!card->contains(cursor.x, cursor.y), "hover card must not cover the cursor");
                    require(!card->contains(anchor.x, anchor.y), "hover card must not cover its own anchor");
                }
            }
        }
        require(placed * 100 >= total * 95, "the hover card must find room almost everywhere");
    }
    {
        // A card larger than the free area is dropped rather than overlapping something.
        HudRegionAllocator tiny(HudRect::from_size(0.0f, 0.0f, 100.0f, 80.0f), 10.0f);
        require(!tiny.place_card(300.0f, 90.0f, {50.0f, 40.0f}, {50.0f, 40.0f}).has_value(),
                "oversized card is dropped");
        require(!tiny.place_card(0.0f, 0.0f, {50.0f, 40.0f}, {50.0f, 40.0f}).has_value(), "empty card is dropped");
    }
    {
        // The card moves out of the way when a toast appears where it would have gone.
        HudRegionAllocator a(HudRect::from_size(0.0f, 0.0f, 800.0f, 600.0f), 10.0f);
        const auto free_card = a.place_card(200.0f, 80.0f, {300.0f, 300.0f}, {300.0f, 300.0f});
        require(free_card.has_value(), "free placement");
        a.reserve(*free_card);
        const auto moved = a.place_card(200.0f, 80.0f, {300.0f, 300.0f}, {300.0f, 300.0f});
        require(moved.has_value() && !moved->overlaps(*free_card), "second card avoids the reserved rect");
    }
    std::cout << "PASS bench3d.overlay-zorder\n";
}

} // namespace

int sc_main(int argc, char** argv) {
    try {
        std::string selected_case;
        std::string vzlabctl_path;
        std::string worker_path;
        for (int i = 1; i < argc; ++i) {
            const std::string_view arg = argv[i];
            if (arg == "--case" && i + 1 < argc) {
                selected_case = argv[++i];
            } else if (arg == "--vzlabctl" && i + 1 < argc) {
                vzlabctl_path = argv[++i];
            } else if (arg == "--worker" && i + 1 < argc) {
                worker_path = argv[++i];
            } else {
                selected_case = argv[i];
            }
        }

        if (selected_case == "--board-visual-ipc") {
            selected_case = "board-visual-ipc";
        }
        if (selected_case.empty() || selected_case == "board-model") {
            test_board_model();
        }
        if (selected_case.empty() || selected_case == "meshgen-golden") {
            test_meshgen_golden();
        }
        if (selected_case.empty() || selected_case == "silkscreen-golden") {
            test_silkscreen_golden();
        }
        if (selected_case.empty() || selected_case == "scene-picking") {
            test_scene_picking();
        }
        if (selected_case.empty() || selected_case == "workbench-layout") {
            test_workbench_layout();
        }
        if (selected_case.empty() || selected_case == "deck-layout") {
            test_deck_layout();
        }
        if (selected_case.empty() || selected_case == "analyzer-lanes") {
            test_analyzer_lanes();
        }
        if (selected_case.empty() || selected_case == "theme-contrast") {
            test_theme_contrast();
        }
        if (selected_case.empty() || selected_case == "scope-truth") {
            test_scope_truth();
        }
        if (selected_case.empty() || selected_case == "display-metrics") {
            test_display_metrics();
        }
        if (selected_case.empty() || selected_case == "studio-settings") {
            test_studio_settings();
        }
        if (selected_case.empty() || selected_case == "project-launcher") {
            test_project_launcher();
        }
        if (selected_case.empty() || selected_case == "board-visual-ipc") {
            test_board_visual_ipc();
        }
        if (selected_case.empty() || selected_case == "probe-mask-sync") {
            test_probe_mask_sync();
        }
        if (selected_case.empty() || selected_case == "png-writer") {
            test_png_writer();
        }
        if (selected_case.empty() || selected_case == "onboarding-state") {
            test_onboarding_state();
        }
        if (selected_case.empty() || selected_case == "workspace3d") {
            test_workspace3d();
        }
        if (selected_case.empty() || selected_case == "pmod-cards-geometry") {
            test_pmod_cards_geometry();
        }
        if (selected_case.empty() || selected_case == "ipc-v12-live-worker") {
            test_ipc_v12_live_worker(vzlabctl_path, worker_path);
        }
        if (selected_case.empty() || selected_case == "pmod-mux-live-worker") {
            test_pmod_mux_live_worker(vzlabctl_path, worker_path);
        }
        if (selected_case.empty() || selected_case == "pmod-card-runtime") {
            test_pmod_card_runtime();
        }
        if (selected_case.empty() || selected_case == "pmod-cards-live-worker") {
            test_pmod_cards_live_worker(vzlabctl_path, worker_path);
        }
        if (selected_case.empty() || selected_case == "cli") {
            test_cli();
        }
        if (selected_case.empty() || selected_case == "top-bar-plan") {
            test_top_bar_plan();
        }
        if (selected_case.empty() || selected_case == "keymap-uniqueness") {
            test_keymap_uniqueness();
        }
        if (selected_case.empty() || selected_case == "board-framing") {
            test_board_framing();
        }
        if (selected_case.empty() || selected_case == "vga-caps-gating") {
            test_vga_caps_gating();
        }
        if (selected_case.empty() || selected_case == "vga-attach-timeout") {
            test_vga_attach_timeout();
        }
        if (selected_case.empty() || selected_case == "vga-attach-rejected") {
            test_vga_attach_rejected();
        }
        if (selected_case.empty() || selected_case == "ar-label-layout") {
            test_ar_label_layout();
        }
        if (selected_case.empty() || selected_case == "rtl-bindings") {
            test_rtl_bindings();
        }
        if (selected_case.empty() || selected_case == "highlight-bus") {
            test_highlight_bus();
        }
        if (selected_case.empty() || selected_case == "slow-motion") {
            test_slow_motion();
        }
        if (selected_case.empty() || selected_case == "input-markers") {
            test_input_markers();
        }
        if (selected_case.empty() || selected_case == "camera-zoom") {
            test_camera_zoom();
        }
        if (selected_case.empty() || selected_case == "top-lighting") {
            test_top_lighting();
        }
        if (selected_case.empty() || selected_case == "board-power") {
            test_board_power();
        }
        if (selected_case.empty() || selected_case == "overlay-zorder") {
            test_overlay_zorder();
        }
        if (!selected_case.empty() &&
            selected_case != "board-model" &&
            selected_case != "meshgen-golden" &&
            selected_case != "silkscreen-golden" &&
            selected_case != "scene-picking" &&
            selected_case != "workbench-layout" &&
            selected_case != "deck-layout" &&
            selected_case != "analyzer-lanes" &&
            selected_case != "theme-contrast" &&
            selected_case != "scope-truth" &&
            selected_case != "display-metrics" &&
            selected_case != "studio-settings" &&
            selected_case != "project-launcher" &&
            selected_case != "board-visual-ipc" &&
            selected_case != "probe-mask-sync" &&
            selected_case != "png-writer" &&
            selected_case != "onboarding-state" &&
            selected_case != "workspace3d" &&
            selected_case != "pmod-cards-geometry" &&
            selected_case != "ipc-v12-live-worker" &&
            selected_case != "pmod-mux-live-worker" &&
            selected_case != "pmod-card-runtime" &&
            selected_case != "pmod-cards-live-worker" &&
            selected_case != "cli" &&
            selected_case != "top-bar-plan" &&
            selected_case != "keymap-uniqueness" &&
            selected_case != "board-framing" &&
            selected_case != "vga-caps-gating" &&
            selected_case != "vga-attach-timeout" &&
            selected_case != "vga-attach-rejected" &&
            selected_case != "ar-label-layout" &&
            selected_case != "rtl-bindings" &&
            selected_case != "highlight-bus" &&
            selected_case != "slow-motion" &&
            selected_case != "input-markers" &&
            selected_case != "camera-zoom" &&
            selected_case != "top-lighting" &&
            selected_case != "board-power" &&
            selected_case != "overlay-zorder") {
            std::cerr << "Unknown test case: " << selected_case << "\n";
            return 2;
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "FAIL: " << ex.what() << "\n";
        return 1;
    }
}

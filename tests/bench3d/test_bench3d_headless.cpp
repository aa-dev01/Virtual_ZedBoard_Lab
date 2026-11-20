#include "bench/3d/board_model.hpp"
#include "bench/3d/math.hpp"
#include "bench/3d/meshgen.hpp"
#include "bench/3d/scene.hpp"
#include "bench/3d/silkscreen.hpp"
#include "bench/3d/workbench_layout.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>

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
                                      "J2", "JP7-11", "ZYNQ", "IC25", "IC26", "J1"}) {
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
    require(mesh.total_triangles() > 500u && mesh.total_triangles() < 100000u,
            "mesh triangle count out of bounds");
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
        }
    }

    require(board_top_count == 1, "expected 1 BoardTop range");
    require(static_count == 1, "expected 1 StaticParts range");
    require(switch_count == 8, "expected 8 SwitchLever ranges");
    require(button_count == 9, "expected 9 ButtonPlunger ranges");
    require(oled_count == 1, "expected 1 OledGlass range");
    require(desk_count == 1, "expected 1 DeskPlane range");

    const MeshData mesh2 = generate_zedboard_mesh();
    const uint64_t h1 = hash_mesh(mesh);
    const uint64_t h2 = hash_mesh(mesh2);
    require(h1 != 0ULL && h1 == h2, "mesh hash not deterministic");
    std::cout << "PASS bench3d.meshgen-golden (tris=" << mesh.total_triangles()
              << ", hash=" << std::hex << h1 << std::dec << ")\n";
}

void test_silkscreen_golden() {
    const PcbTextureSet tex_a = bake_pcb_textures(512u);
    const PcbTextureSet tex_b = bake_pcb_textures(512u);
    require(tex_a.width == 512u && tex_a.height == 512u, "texture dimensions mismatch");
    require(tex_a.albedo_ao_rgba.size() == 512u * 512u * 4u, "albedo_ao buffer size mismatch");
    require(tex_a.material_normal_rgba.size() == 512u * 512u * 4u, "material_normal buffer size mismatch");
    const uint64_t ha = tex_a.hash();
    const uint64_t hb = tex_b.hash();
    require(ha != 0ULL && ha == hb, "bake_pcb_textures must be deterministic");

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

    // Cache save/load & corruption rejection in isolated temp dir
    const auto tmp_dir = std::filesystem::temp_directory_path() / "vzlab_bench3d_test_cache";
    std::error_code ec;
    std::filesystem::remove_all(tmp_dir, ec);
    const auto cache_path = cache_file_path(512u, tmp_dir);
    require(save_pcb_cache(tex_a, cache_path), "save_pcb_cache failed");
    const auto loaded = load_pcb_cache(cache_path, 512u);
    require(loaded.has_value() && loaded->hash() == ha, "load_pcb_cache hash mismatch");

    // Corrupt a byte at the tail and verify cache rejects corruption and rebakes cleanly
    {
        std::fstream f(cache_path, std::ios::in | std::ios::out | std::ios::binary);
        require(f.is_open(), "failed to open cache file for corruption test");
        f.seekp(-1, std::ios::end);
        const char bad = static_cast<char>(loaded->material_normal_rgba.back() ^ 0xFFu);
        f.write(&bad, 1);
    }
    require(!load_pcb_cache(cache_path, 512u).has_value(), "corrupted cache was not rejected");
    const PcbTextureSet rebaked = load_or_bake_pcb_textures(512u, tmp_dir);
    require(rebaked.hash() == ha, "rebaked cache hash mismatch");
    std::filesystem::remove_all(tmp_dir, ec);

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

    // Quick verification of default 2048 texture bake dimensions
    const PcbTextureSet tex_2k = bake_pcb_textures(2048u);
    require(tex_2k.width == 2048u && tex_2k.albedo_ao_rgba.size() == 2048u * 2048u * 4u,
            "2048x2048 bake dimension mismatch");

    std::cout << "PASS bench3d.silkscreen-golden (512 hash=" << std::hex << ha << std::dec << ")\n";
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
    require(f0.dynamic_parts.size() == 17u, "expected 17 dynamic parts (8 switches + 9 buttons)");
    require(f0.leds[kEmissivePower].intensity > 0.9f, "POWER LED should be lit when power_good=true");

    // Verify projecting part centers to screen and picking hits exact targets
    for (std::string_view name : {"SW0", "SW7", "BTNC", "DISP1", "ZYNQ"}) {
        const PartSpec* part = find_part_by_name(name);
        require(part != nullptr, "missing test part");
        const Vec2 sp = project_to_screen(part->center_mm, f0.view_proj, vp);
        const auto hit = scene.pick(sp.x, sp.y, vp);
        require(hit.has_value(), "expected pick hit");
        require(hit->kind == PickHit::Kind::Part && hit->id == part->id, "picked wrong part");
    }

    // Verify Pmod pin 1 of JA (net_id 27) picks as PmodPin
    const auto pins = pmod_pin_specs();
    const Vec2 pin_sp = project_to_screen(pins[0].obb.center, f0.view_proj, vp);
    const auto pin_hit = scene.pick(pin_sp.x, pin_sp.y, vp);
    require(pin_hit.has_value() && pin_hit->kind == PickHit::Kind::PmodPin && pin_hit->id == 27u,
            "failed to pick JA pin 1 (net 27)");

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
    require(approx(scene.camera().pitch_deg, 40.0f, 0.2f), "camera did not settle at IsometricDesk pitch");

    // Verify orthographic mode projection still allows picking
    scene.camera().ortho_mode = true;
    SceneFrame ortho_f = scene.step(in, vp, 0.016f, true);
    require(ortho_f.ortho_mode, "ortho_mode flag mismatch");
    const PartSpec* sw3 = find_part_by_name("SW3");
    const Vec2 sw3_sp = project_to_screen(sw3->center_mm, ortho_f.view_proj, vp);
    const auto ortho_hit = scene.pick(sw3_sp.x, sw3_sp.y, vp);
    require(ortho_hit.has_value() && ortho_hit->kind == PickHit::Kind::Part && ortho_hit->id == sw3->id,
            "picking failed in ortho mode");

    std::cout << "PASS bench3d.scene-picking\n";
}

void test_workbench_layout() {
    require(select_tier("llvmpipe (LLVM 19.1.0, 256 bits)", false) == QualityTier::Software, "llvmpipe must select Software");
    require(select_tier("Gallium 0.4 on softpipe", false) == QualityTier::Software, "softpipe must select Software");
    require(select_tier("Mesa SWRast", false) == QualityTier::Software, "swrast must select Software");
    require(select_tier("Google SwiftShader", false) == QualityTier::Software, "swiftshader must select Software");
    require(select_tier("Mesa Intel(R) Iris(R) Xe Graphics", false) == QualityTier::Gpu, "Iris Xe must select Gpu");
    require(select_tier("NVIDIA GeForce RTX 4080", true) == QualityTier::Software, "force_software must override to Software");

    // Desktop 1920x1080
    {
        WorkbenchLayoutState st{};
        const WorkbenchRects r = compute_workbench_rects(st, 1920.0f, 1080.0f, 1.0f);
        require(r.viewport.w >= 320.0f && r.viewport.h >= 220.0f, "1080p viewport too small");
        require(r.top_bar.contains(100.0f, 10.0f) && !r.viewport.contains(100.0f, 10.0f), "top_bar/viewport overlap");
        require(r.right_drawer.w > 200.0f && r.bottom_drawer.h > 150.0f, "drawers collapsed on 1080p");
    }

    // Small 640x480 must still preserve >= 320x220 logical viewport
    {
        WorkbenchLayoutState st{};
        const WorkbenchRects r = compute_workbench_rects(st, 640.0f, 480.0f, 1.0f);
        require(r.viewport.w >= 320.0f && r.viewport.h >= 220.0f, "640x480 viewport violated 320x220 floor");
    }

    // Very small 400x300 collapses drawers cleanly to protect 320x220 viewport
    {
        WorkbenchLayoutState st{};
        const WorkbenchRects r = compute_workbench_rects(st, 400.0f, 300.0f, 1.0f);
        require(r.viewport.w >= 320.0f && r.viewport.h >= 220.0f, "400x300 viewport violated 320x220 floor");
    }

    // Closed drawers give full area to viewport
    {
        WorkbenchLayoutState st{};
        st.bottom_open = false;
        st.right_open = false;
        const WorkbenchRects r = compute_workbench_rects(st, 1280.0f, 720.0f, 1.0f);
        require(approx(r.viewport.w, 1280.0f) && approx(r.viewport.h, 720.0f - r.top_bar.h),
                "closed drawers did not expand viewport");
        require(r.bottom_drawer.h == 0.0f && r.right_drawer.w == 0.0f, "closed drawers must be zero-sized");
    }

    std::cout << "PASS bench3d.workbench-layout\n";
}

} // namespace

int main(int argc, char** argv) {
    try {
        std::string selected_case;
        for (int i = 1; i < argc; ++i) {
            if (std::string_view(argv[i]) == "--case" && i + 1 < argc) {
                selected_case = argv[++i];
            } else {
                selected_case = argv[i];
            }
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
        if (!selected_case.empty() &&
            selected_case != "board-model" &&
            selected_case != "meshgen-golden" &&
            selected_case != "silkscreen-golden" &&
            selected_case != "scene-picking" &&
            selected_case != "workbench-layout") {
            std::cerr << "Unknown test case: " << selected_case << "\n";
            return 2;
        }
        return 0;
    } catch (const std::exception& ex) {
        std::cerr << "FAIL: " << ex.what() << "\n";
        return 1;
    }
}

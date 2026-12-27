#pragma once

// Canonical Keymap v2 (SDL/ImGui-free). Keycodes mirror SDL3 and are static_assert'ed in app.

#include <array>
#include <cstddef>
#include <cstdint>

namespace vzlab::bench::d3d {

namespace keycode {
inline constexpr int kReturn = 0x0d, kSpace = 0x20, kMinus = 0x2d, kSlash = 0x2f;
inline constexpr int k0 = 0x30, k1 = 0x31, k2 = 0x32, k3 = 0x33, k4 = 0x34, k5 = 0x35, k6 = 0x36, k7 = 0x37, k8 = 0x38;
inline constexpr int kEquals = 0x3d, kA = 0x61, kF = 0x66, kI = 0x69, kK = 0x6b, kO = 0x6f, kP = 0x70, kR = 0x72, kS = 0x73;
inline constexpr int kF1 = 0x4000003a, kF2 = 0x4000003b, kF3 = 0x4000003c, kF5 = 0x4000003e, kF9 = 0x40000042;
inline constexpr int kHome = 0x4000004a, kRight = 0x4000004f, kLeft = 0x40000050, kDown = 0x40000051, kUp = 0x40000052;
inline constexpr int kKpMinus = 0x40000056, kKpPlus = 0x40000057;
} // namespace keycode

enum KeyMod : uint8_t { ModNone = 0u, ModCtrl = 1u << 0u, ModShift = 1u << 1u, ModAlt = 1u << 2u };

enum class ShortcutAction : uint8_t {
    Help, RunPause, FreezeAnalyzer, Step, Reset, RestartSession,
    ToggleSw7, ToggleSw6, ToggleSw5, ToggleSw4, ToggleSw3, ToggleSw2, ToggleSw1, ToggleSw0,
    PressBtnU, PressBtnL, PressBtnC, PressBtnR, PressBtnD,
    WorkspaceBench, WorkspaceScope, WorkspaceVideo,
    CameraHero, CameraTop, CameraIo, CameraPmod, CameraPorts, FitBoard, ToggleOrtho,
    ToggleInspector, CommandPalette, TelemetryHud,
    ArmTrigger, FitWaveform, ZoomIn, ZoomOut,
    OpenProject, RebuildProject, TextLarger, TextSmaller, TextReset,
    ArPinLabels, // last: tests iterate 0..ArPinLabels
};

struct KeymapEntry {
    ShortcutAction action;
    int sdl_key;
    uint8_t mods;
    const char* keycap;
    const char* label;
    const char* category;
    const char* group{nullptr};
    const char* group_keycap{nullptr};
};

inline constexpr const char* kCatSimulation = "Simulation";
inline constexpr const char* kCatBoard = "Board I/O";
inline constexpr const char* kCatWorkspaces = "Workspaces";
inline constexpr const char* kCatCamera = "Camera";
inline constexpr const char* kCatPanels = "Panels and text";
inline constexpr const char* kCatAnalyzer = "Logic analyzer";

#define VZLAB_KM_SW(a, k, c, sw) KeymapEntry{ShortcutAction::a, k, ModNone, c, "Toggle " sw, kCatBoard, "Toggle switches SW7 \xE2\x80\xA6 SW0", "1 \xE2\x80\xA6 8"}
#define VZLAB_KM_BTN(a, k, c, b) KeymapEntry{ShortcutAction::a, k, ModNone, c, "Hold " b, kCatBoard, "Hold a push button", "\xE2\x86\x91 \xE2\x86\x90 Enter \xE2\x86\x92 \xE2\x86\x93"}
#define VZLAB_KM_ZM(a, k, m, c, l) KeymapEntry{ShortcutAction::a, k, m, c, l, kCatCamera, "Zoom in or out", "= \xE2\x80\xA6 -"}
#define VZLAB_KM_TX(a, k, m, c, l) KeymapEntry{ShortcutAction::a, k, m, c, l, kCatPanels, "Larger or smaller text", "Ctrl += / -"}

inline constexpr std::array kStudioKeymap{
    KeymapEntry{ShortcutAction::OpenProject, keycode::kO, ModCtrl, "Ctrl+O", "Open a project", kCatSimulation},
    KeymapEntry{ShortcutAction::RebuildProject, keycode::kF5, ModNone, "F5", "Rebuild the open project", kCatSimulation},
    KeymapEntry{ShortcutAction::RunPause, keycode::kSpace, ModNone, "Space", "Run or pause", kCatSimulation},
    KeymapEntry{ShortcutAction::Step, keycode::kS, ModNone, "S", "Step one clock cycle", kCatSimulation},
    KeymapEntry{ShortcutAction::Reset, keycode::kR, ModCtrl, "Ctrl+R", "Reset board", kCatSimulation},
    KeymapEntry{ShortcutAction::RestartSession, keycode::kF9, ModNone, "F9", "Restart live session", kCatSimulation},
    VZLAB_KM_SW(ToggleSw7, keycode::k1, "1", "SW7"), VZLAB_KM_SW(ToggleSw6, keycode::k2, "2", "SW6"),
    VZLAB_KM_SW(ToggleSw5, keycode::k3, "3", "SW5"), VZLAB_KM_SW(ToggleSw4, keycode::k4, "4", "SW4"),
    VZLAB_KM_SW(ToggleSw3, keycode::k5, "5", "SW3"), VZLAB_KM_SW(ToggleSw2, keycode::k6, "6", "SW2"),
    VZLAB_KM_SW(ToggleSw1, keycode::k7, "7", "SW1"), VZLAB_KM_SW(ToggleSw0, keycode::k8, "8", "SW0"),
    VZLAB_KM_BTN(PressBtnU, keycode::kUp, "\xE2\x86\x91", "BTNU"), VZLAB_KM_BTN(PressBtnL, keycode::kLeft, "\xE2\x86\x90", "BTNL"),
    VZLAB_KM_BTN(PressBtnC, keycode::kReturn, "Enter", "BTNC"), VZLAB_KM_BTN(PressBtnR, keycode::kRight, "\xE2\x86\x92", "BTNR"),
    VZLAB_KM_BTN(PressBtnD, keycode::kDown, "\xE2\x86\x93", "BTND"),
    KeymapEntry{ShortcutAction::WorkspaceBench, keycode::k1, ModCtrl, "Ctrl+1", "Bench \xC2\xB7 board only", kCatWorkspaces},
    KeymapEntry{ShortcutAction::WorkspaceScope, keycode::k2, ModCtrl, "Ctrl+2", "Scope \xC2\xB7 board + logic analyzer", kCatWorkspaces},
    KeymapEntry{ShortcutAction::WorkspaceVideo, keycode::k3, ModCtrl, "Ctrl+3", "Video \xC2\xB7 board + VGA monitor", kCatWorkspaces},
    KeymapEntry{ShortcutAction::FitBoard, keycode::kHome, ModNone, "Home", "Fit board in view", kCatCamera},
    KeymapEntry{ShortcutAction::CameraHero, keycode::k1, ModAlt, "Alt+1", "Three-quarter view", kCatCamera},
    KeymapEntry{ShortcutAction::CameraTop, keycode::k2, ModAlt, "Alt+2", "Top view", kCatCamera},
    KeymapEntry{ShortcutAction::CameraIo, keycode::k3, ModAlt, "Alt+3", "Switches and OLED", kCatCamera},
    KeymapEntry{ShortcutAction::CameraPmod, keycode::k4, ModAlt, "Alt+4", "Pmod headers", kCatCamera},
    KeymapEntry{ShortcutAction::CameraPorts, keycode::k5, ModAlt, "Alt+5", "Ports edge", kCatCamera},
    KeymapEntry{ShortcutAction::ToggleOrtho, keycode::kO, ModNone, "O", "Perspective on/off", kCatCamera},
    VZLAB_KM_ZM(ZoomIn, keycode::kEquals, ModNone, "=", "Zoom in"),
    VZLAB_KM_ZM(ZoomIn, keycode::kEquals, ModShift, "+", "Zoom in"),
    VZLAB_KM_ZM(ZoomIn, keycode::kKpPlus, ModNone, "Num +", "Zoom in"),
    VZLAB_KM_ZM(ZoomOut, keycode::kMinus, ModNone, "-", "Zoom out"),
    VZLAB_KM_ZM(ZoomOut, keycode::kKpMinus, ModNone, "Num -", "Zoom out"),
    KeymapEntry{ShortcutAction::Help, keycode::kF1, ModNone, "F1", "Keyboard shortcuts", kCatPanels},
    KeymapEntry{ShortcutAction::Help, keycode::kSlash, ModShift, "?", "Keyboard shortcuts", kCatPanels},
    KeymapEntry{ShortcutAction::CommandPalette, keycode::kK, ModCtrl, "Ctrl+K", "Command palette", kCatPanels},
    KeymapEntry{ShortcutAction::ToggleInspector, keycode::kI, ModNone, "I", "Show or hide the Inspector", kCatPanels},
    KeymapEntry{ShortcutAction::TelemetryHud, keycode::kF3, ModNone, "F3", "Frame rate and render details", kCatPanels},
    KeymapEntry{ShortcutAction::ArPinLabels, keycode::kP, ModNone, "P", "Pin labels: off, bound, all", kCatPanels},
    VZLAB_KM_TX(TextLarger, keycode::kEquals, ModCtrl, "Ctrl+=", "Larger text"),
    VZLAB_KM_TX(TextLarger, keycode::kEquals, ModCtrl | ModShift, "Ctrl++", "Larger text"),
    VZLAB_KM_TX(TextLarger, keycode::kKpPlus, ModCtrl, "Ctrl+Num +", "Larger text"),
    VZLAB_KM_TX(TextSmaller, keycode::kMinus, ModCtrl, "Ctrl+-", "Smaller text"),
    VZLAB_KM_TX(TextSmaller, keycode::kKpMinus, ModCtrl, "Ctrl+Num -", "Smaller text"),
    KeymapEntry{ShortcutAction::TextReset, keycode::k0, ModCtrl, "Ctrl+0", "Default text size", kCatPanels},
    KeymapEntry{ShortcutAction::FreezeAnalyzer, keycode::kSpace, ModShift, "Shift+Space", "Freeze or resume capture", kCatAnalyzer},
    KeymapEntry{ShortcutAction::ArmTrigger, keycode::kA, ModNone, "A", "Arm or disarm the trigger", kCatAnalyzer},
    KeymapEntry{ShortcutAction::FitWaveform, keycode::kF, ModNone, "F", "Fit waveform", kCatAnalyzer},
};

#undef VZLAB_KM_SW
#undef VZLAB_KM_BTN
#undef VZLAB_KM_ZM
#undef VZLAB_KM_TX

inline constexpr std::array<const char*, 6> kStudioKeymapCategories{
    kCatSimulation, kCatBoard, kCatWorkspaces, kCatCamera, kCatPanels, kCatAnalyzer};

inline constexpr uint8_t normalize_key_mods(bool ctrl, bool shift, bool alt) noexcept {
    return static_cast<uint8_t>((ctrl ? ModCtrl : ModNone) | (shift ? ModShift : ModNone) | (alt ? ModAlt : ModNone));
}
inline constexpr const KeymapEntry* find_shortcut(int sdl_key, uint8_t mods) noexcept {
    for (const KeymapEntry& e : kStudioKeymap) if (e.sdl_key == sdl_key && e.mods == mods) return &e;
    return nullptr;
}
inline constexpr bool keymap_has_duplicates() noexcept {
    for (std::size_t i = 0; i < kStudioKeymap.size(); ++i)
        for (std::size_t j = i + 1u; j < kStudioKeymap.size(); ++j)
            if (kStudioKeymap[i].sdl_key == kStudioKeymap[j].sdl_key && kStudioKeymap[i].mods == kStudioKeymap[j].mods) return true;
    return false;
}
inline constexpr const char* shortcut_keycap(ShortcutAction a) noexcept {
    for (const KeymapEntry& e : kStudioKeymap) if (e.action == a) return e.keycap;
    return "";
}
inline constexpr int switch_bit_for_action(ShortcutAction a) noexcept {
    const int f = static_cast<int>(ShortcutAction::ToggleSw7), l = static_cast<int>(ShortcutAction::ToggleSw0), v = static_cast<int>(a);
    return (v >= f && v <= l) ? (7 - (v - f)) : -1;
}
inline constexpr int dpad_bit_for_action(ShortcutAction a) noexcept {
    switch (a) {
    case ShortcutAction::PressBtnC: return 0; case ShortcutAction::PressBtnD: return 1;
    case ShortcutAction::PressBtnL: return 2; case ShortcutAction::PressBtnR: return 3;
    case ShortcutAction::PressBtnU: return 4; default: return -1;
    }
}
inline constexpr int dpad_bit_for_key(int sdl_key) noexcept {
    for (const KeymapEntry& e : kStudioKeymap)
        if (e.sdl_key == sdl_key) if (const int bit = dpad_bit_for_action(e.action); bit >= 0) return bit;
    return -1;
}

static_assert(!keymap_has_duplicates(), "kStudioKeymap must not bind the same (key, mods) twice");
static_assert(switch_bit_for_action(ShortcutAction::ToggleSw7) == 7 && switch_bit_for_action(ShortcutAction::ToggleSw0) == 0);

} // namespace vzlab::bench::d3d

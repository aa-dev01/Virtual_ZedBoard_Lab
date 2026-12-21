#pragma once

// Canonical Keymap v2 for the Virtual ZedBoard Studio (SDL/ImGui-free so it can be unit
// tested headlessly). Key codes mirror SDL3 SDL_Keycode values and are static_assert'ed
// against <SDL3/SDL_keycode.h> in the app. Every (key, mods) pair is unique.

#include <array>
#include <cstddef>
#include <cstdint>

namespace vzlab::bench::d3d {

namespace keycode {
inline constexpr int kReturn = 0x0000000d;
inline constexpr int kSpace = 0x00000020;
inline constexpr int kMinus = 0x0000002d;
inline constexpr int kSlash = 0x0000002f;
inline constexpr int k0 = 0x00000030;
inline constexpr int k1 = 0x00000031;
inline constexpr int k2 = 0x00000032;
inline constexpr int k3 = 0x00000033;
inline constexpr int k4 = 0x00000034;
inline constexpr int k5 = 0x00000035;
inline constexpr int k6 = 0x00000036;
inline constexpr int k7 = 0x00000037;
inline constexpr int k8 = 0x00000038;
inline constexpr int kEquals = 0x0000003d;
inline constexpr int kA = 0x00000061;
inline constexpr int kF = 0x00000066;
inline constexpr int kI = 0x00000069;
inline constexpr int kK = 0x0000006b;
inline constexpr int kO = 0x0000006f;
inline constexpr int kP = 0x00000070;
inline constexpr int kR = 0x00000072;
inline constexpr int kS = 0x00000073;
inline constexpr int kF1 = 0x4000003a;
inline constexpr int kF2 = 0x4000003b;
inline constexpr int kF3 = 0x4000003c;
inline constexpr int kF5 = 0x4000003e;
inline constexpr int kF9 = 0x40000042;
inline constexpr int kHome = 0x4000004a;
inline constexpr int kKpMinus = 0x40000056;
inline constexpr int kKpPlus = 0x40000057;
inline constexpr int kRight = 0x4000004f;
inline constexpr int kLeft = 0x40000050;
inline constexpr int kDown = 0x40000051;
inline constexpr int kUp = 0x40000052;
} // namespace keycode

enum KeyMod : uint8_t {
    ModNone = 0u,
    ModCtrl = 1u << 0u,
    ModShift = 1u << 1u,
    ModAlt = 1u << 2u,
};

enum class ShortcutAction : uint8_t {
    Help,
    RunPause,
    FreezeAnalyzer,
    Step,
    Reset,
    RestartSession,
    ToggleSw7,
    ToggleSw6,
    ToggleSw5,
    ToggleSw4,
    ToggleSw3,
    ToggleSw2,
    ToggleSw1,
    ToggleSw0,
    PressBtnU,
    PressBtnL,
    PressBtnC,
    PressBtnR,
    PressBtnD,
    WorkspaceBench,
    WorkspaceScope,
    WorkspaceVideo,
    CameraHero,
    CameraTop,
    CameraIo,
    CameraPmod,
    CameraPorts,
    FitBoard,
    ToggleOrtho,
    ToggleInspector,
    CommandPalette,
    TelemetryHud,
    ArmTrigger,
    FitWaveform,
    ZoomIn,
    ZoomOut,
    OpenProject,
    RebuildProject,
    TextLarger,
    TextSmaller,
    TextReset,
    ArPinLabels, // last: tests iterate 0..ArPinLabels
};

struct KeymapEntry {
    ShortcutAction action;
    int sdl_key;
    uint8_t mods;
    const char* keycap;
    const char* label;
    const char* category;
    // Entries sharing a group collapse into one Help row (e.g. "1 … 8  Toggle SW7 … SW0").
    const char* group{nullptr};
    const char* group_keycap{nullptr};
};

inline constexpr const char* kCatSimulation = "Simulation";
inline constexpr const char* kCatBoard = "Board I/O";
inline constexpr const char* kCatWorkspaces = "Workspaces";
inline constexpr const char* kCatCamera = "Camera";
inline constexpr const char* kCatPanels = "Panels and text";
inline constexpr const char* kCatAnalyzer = "Logic analyzer";

#define VZLAB_KM_SW(act, key, cap, sw)                                                          \
    KeymapEntry{ShortcutAction::act, key, ModNone, cap, "Toggle " sw, kCatBoard,                \
                "Toggle switches SW7 \xE2\x80\xA6 SW0", "1 \xE2\x80\xA6 8"}

inline constexpr std::array kStudioKeymap{
    // Simulation
    KeymapEntry{ShortcutAction::OpenProject, keycode::kO, ModCtrl, "Ctrl+O", "Open a project", kCatSimulation},
    KeymapEntry{ShortcutAction::RebuildProject, keycode::kF5, ModNone, "F5", "Rebuild the open project", kCatSimulation},
    KeymapEntry{ShortcutAction::RunPause, keycode::kSpace, ModNone, "Space", "Run or pause", kCatSimulation},
    KeymapEntry{ShortcutAction::Step, keycode::kS, ModNone, "S", "Step one clock cycle", kCatSimulation},
    KeymapEntry{ShortcutAction::Reset, keycode::kR, ModCtrl, "Ctrl+R", "Reset board", kCatSimulation},
    KeymapEntry{ShortcutAction::RestartSession, keycode::kF9, ModNone, "F9", "Restart live session", kCatSimulation},
    // Board I/O (1 = leftmost switch SW7 ... 8 = rightmost SW0)
    VZLAB_KM_SW(ToggleSw7, keycode::k1, "1", "SW7"),
    VZLAB_KM_SW(ToggleSw6, keycode::k2, "2", "SW6"),
    VZLAB_KM_SW(ToggleSw5, keycode::k3, "3", "SW5"),
    VZLAB_KM_SW(ToggleSw4, keycode::k4, "4", "SW4"),
    VZLAB_KM_SW(ToggleSw3, keycode::k5, "5", "SW3"),
    VZLAB_KM_SW(ToggleSw2, keycode::k6, "6", "SW2"),
    VZLAB_KM_SW(ToggleSw1, keycode::k7, "7", "SW1"),
    VZLAB_KM_SW(ToggleSw0, keycode::k8, "8", "SW0"),
    KeymapEntry{ShortcutAction::PressBtnU, keycode::kUp, ModNone, "\xE2\x86\x91", "Hold BTNU", kCatBoard,
                "Hold a push button", "\xE2\x86\x91 \xE2\x86\x90 Enter \xE2\x86\x92 \xE2\x86\x93"},
    KeymapEntry{ShortcutAction::PressBtnL, keycode::kLeft, ModNone, "\xE2\x86\x90", "Hold BTNL", kCatBoard,
                "Hold a push button", "\xE2\x86\x91 \xE2\x86\x90 Enter \xE2\x86\x92 \xE2\x86\x93"},
    KeymapEntry{ShortcutAction::PressBtnC, keycode::kReturn, ModNone, "Enter", "Hold BTNC", kCatBoard,
                "Hold a push button", "\xE2\x86\x91 \xE2\x86\x90 Enter \xE2\x86\x92 \xE2\x86\x93"},
    KeymapEntry{ShortcutAction::PressBtnR, keycode::kRight, ModNone, "\xE2\x86\x92", "Hold BTNR", kCatBoard,
                "Hold a push button", "\xE2\x86\x91 \xE2\x86\x90 Enter \xE2\x86\x92 \xE2\x86\x93"},
    KeymapEntry{ShortcutAction::PressBtnD, keycode::kDown, ModNone, "\xE2\x86\x93", "Hold BTND", kCatBoard,
                "Hold a push button", "\xE2\x86\x91 \xE2\x86\x90 Enter \xE2\x86\x92 \xE2\x86\x93"},
    // Workspaces
    KeymapEntry{ShortcutAction::WorkspaceBench, keycode::k1, ModCtrl, "Ctrl+1", "Bench \xC2\xB7 board only", kCatWorkspaces},
    KeymapEntry{ShortcutAction::WorkspaceScope, keycode::k2, ModCtrl, "Ctrl+2", "Scope \xC2\xB7 board + logic analyzer", kCatWorkspaces},
    KeymapEntry{ShortcutAction::WorkspaceVideo, keycode::k3, ModCtrl, "Ctrl+3", "Video \xC2\xB7 board + VGA monitor", kCatWorkspaces},
    // Camera
    KeymapEntry{ShortcutAction::FitBoard, keycode::kHome, ModNone, "Home", "Fit board in view", kCatCamera},
    KeymapEntry{ShortcutAction::CameraHero, keycode::k1, ModAlt, "Alt+1", "Three-quarter view", kCatCamera},
    KeymapEntry{ShortcutAction::CameraTop, keycode::k2, ModAlt, "Alt+2", "Top view", kCatCamera},
    KeymapEntry{ShortcutAction::CameraIo, keycode::k3, ModAlt, "Alt+3", "Switches and OLED", kCatCamera},
    KeymapEntry{ShortcutAction::CameraPmod, keycode::k4, ModAlt, "Alt+4", "Pmod headers", kCatCamera},
    KeymapEntry{ShortcutAction::CameraPorts, keycode::k5, ModAlt, "Alt+5", "Ports edge", kCatCamera},
    KeymapEntry{ShortcutAction::ToggleOrtho, keycode::kO, ModNone, "O", "Perspective on/off", kCatCamera},
    // Keyboard zoom: two wheel notches about the viewport centre ('+' is Shift+'=' on most layouts).
    KeymapEntry{ShortcutAction::ZoomIn, keycode::kEquals, ModNone, "=", "Zoom in", kCatCamera,
                "Zoom in or out", "= \xE2\x80\xA6 -"},
    KeymapEntry{ShortcutAction::ZoomIn, keycode::kEquals, ModShift, "+", "Zoom in", kCatCamera,
                "Zoom in or out", "= \xE2\x80\xA6 -"},
    KeymapEntry{ShortcutAction::ZoomIn, keycode::kKpPlus, ModNone, "Num +", "Zoom in", kCatCamera,
                "Zoom in or out", "= \xE2\x80\xA6 -"},
    KeymapEntry{ShortcutAction::ZoomOut, keycode::kMinus, ModNone, "-", "Zoom out", kCatCamera,
                "Zoom in or out", "= \xE2\x80\xA6 -"},
    KeymapEntry{ShortcutAction::ZoomOut, keycode::kKpMinus, ModNone, "Num -", "Zoom out", kCatCamera,
                "Zoom in or out", "= \xE2\x80\xA6 -"},
    // Panels & tools
    KeymapEntry{ShortcutAction::Help, keycode::kF1, ModNone, "F1", "Keyboard shortcuts", kCatPanels},
    KeymapEntry{ShortcutAction::Help, keycode::kSlash, ModShift, "?", "Keyboard shortcuts", kCatPanels},
    KeymapEntry{ShortcutAction::CommandPalette, keycode::kK, ModCtrl, "Ctrl+K", "Command palette", kCatPanels},
    KeymapEntry{ShortcutAction::ToggleInspector, keycode::kI, ModNone, "I", "Show or hide the Inspector", kCatPanels},
    KeymapEntry{ShortcutAction::TelemetryHud, keycode::kF3, ModNone, "F3", "Frame rate and render details", kCatPanels},
    KeymapEntry{ShortcutAction::ArPinLabels, keycode::kP, ModNone, "P", "Pin labels: off, bound, all", kCatPanels},
    KeymapEntry{ShortcutAction::TextLarger, keycode::kEquals, ModCtrl, "Ctrl+=", "Larger text", kCatPanels,
                "Larger or smaller text", "Ctrl += / -"},
    KeymapEntry{ShortcutAction::TextLarger, keycode::kEquals, ModCtrl | ModShift, "Ctrl++", "Larger text", kCatPanels,
                "Larger or smaller text", "Ctrl += / -"},
    KeymapEntry{ShortcutAction::TextLarger, keycode::kKpPlus, ModCtrl, "Ctrl+Num +", "Larger text", kCatPanels,
                "Larger or smaller text", "Ctrl += / -"},
    KeymapEntry{ShortcutAction::TextSmaller, keycode::kMinus, ModCtrl, "Ctrl+-", "Smaller text", kCatPanels,
                "Larger or smaller text", "Ctrl += / -"},
    KeymapEntry{ShortcutAction::TextSmaller, keycode::kKpMinus, ModCtrl, "Ctrl+Num -", "Smaller text", kCatPanels,
                "Larger or smaller text", "Ctrl += / -"},
    KeymapEntry{ShortcutAction::TextReset, keycode::k0, ModCtrl, "Ctrl+0", "Default text size", kCatPanels},
    // Logic analyzer
    KeymapEntry{ShortcutAction::FreezeAnalyzer, keycode::kSpace, ModShift, "Shift+Space", "Freeze or resume capture", kCatAnalyzer},
    KeymapEntry{ShortcutAction::ArmTrigger, keycode::kA, ModNone, "A", "Arm or disarm the trigger", kCatAnalyzer},
    KeymapEntry{ShortcutAction::FitWaveform, keycode::kF, ModNone, "F", "Fit waveform", kCatAnalyzer},
};

#undef VZLAB_KM_SW

inline constexpr std::array<const char*, 6> kStudioKeymapCategories{
    kCatSimulation, kCatBoard, kCatWorkspaces, kCatCamera, kCatPanels, kCatAnalyzer,
};

inline constexpr uint8_t normalize_key_mods(bool ctrl, bool shift, bool alt) noexcept {
    return static_cast<uint8_t>(
        (ctrl ? static_cast<unsigned>(ModCtrl) : 0u) |
        (shift ? static_cast<unsigned>(ModShift) : 0u) |
        (alt ? static_cast<unsigned>(ModAlt) : 0u));
}

inline constexpr const KeymapEntry* find_shortcut(int sdl_key, uint8_t mods) noexcept {
    for (const KeymapEntry& e : kStudioKeymap) {
        if (e.sdl_key == sdl_key && e.mods == mods) {
            return &e;
        }
    }
    return nullptr;
}

inline constexpr bool keymap_has_duplicates() noexcept {
    for (std::size_t i = 0; i < kStudioKeymap.size(); ++i) {
        for (std::size_t j = i + 1u; j < kStudioKeymap.size(); ++j) {
            if (kStudioKeymap[i].sdl_key == kStudioKeymap[j].sdl_key &&
                kStudioKeymap[i].mods == kStudioKeymap[j].mods) {
                return true;
            }
        }
    }
    return false;
}

inline constexpr const char* shortcut_keycap(ShortcutAction a) noexcept {
    for (const KeymapEntry& e : kStudioKeymap) {
        if (e.action == a) {
            return e.keycap;
        }
    }
    return "";
}

// ToggleSw7 -> 7 ... ToggleSw0 -> 0; -1 for non-switch actions.
inline constexpr int switch_bit_for_action(ShortcutAction a) noexcept {
    const int first = static_cast<int>(ShortcutAction::ToggleSw7);
    const int last = static_cast<int>(ShortcutAction::ToggleSw0);
    const int v = static_cast<int>(a);
    return (v >= first && v <= last) ? (7 - (v - first)) : -1;
}

// Momentary D-pad bit (0=BTNC, 1=BTND, 2=BTNL, 3=BTNR, 4=BTNU); -1 otherwise.
inline constexpr int dpad_bit_for_action(ShortcutAction a) noexcept {
    switch (a) {
    case ShortcutAction::PressBtnC:
        return 0;
    case ShortcutAction::PressBtnD:
        return 1;
    case ShortcutAction::PressBtnL:
        return 2;
    case ShortcutAction::PressBtnR:
        return 3;
    case ShortcutAction::PressBtnU:
        return 4;
    default:
        return -1;
    }
}

// Momentary D-pad lookup by key alone (key-up must release regardless of held modifiers).
inline constexpr int dpad_bit_for_key(int sdl_key) noexcept {
    for (const KeymapEntry& e : kStudioKeymap) {
        if (e.sdl_key == sdl_key) {
            const int bit = dpad_bit_for_action(e.action);
            if (bit >= 0) {
                return bit;
            }
        }
    }
    return -1;
}

static_assert(!keymap_has_duplicates(), "kStudioKeymap must not bind the same (key, mods) twice");
static_assert(switch_bit_for_action(ShortcutAction::ToggleSw7) == 7 &&
              switch_bit_for_action(ShortcutAction::ToggleSw0) == 0,
              "switch actions must map left-to-right SW7..SW0");

} // namespace vzlab::bench::d3d

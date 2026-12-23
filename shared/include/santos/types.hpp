#pragma once

#include <windows.h>
#include <dxgiformat.h>
#include <cstdint>
#include <string>
#include <vector>

namespace santos {

enum class SessionState : uint8_t {
    NoSignal = 0,
    Booting,        // Disguised loading: BIOS/OS boot anim + VRAM trim + VDD mount + shell launch
    ActivePc,       // Live zero-copy blit + input forwarding
    ShuttingDown    // Shutdown anim + layout.json save + VDD unmount + streaming pre-warm
};

inline const char* ToString(SessionState state) noexcept {
    switch (state) {
        case SessionState::NoSignal:     return "NO_SIGNAL";
        case SessionState::Booting:      return "BOOTING";
        case SessionState::ActivePc:     return "ACTIVE_PC";
        case SessionState::ShuttingDown: return "SHUTTING_DOWN";
        default:                         return "NO_SIGNAL";
    }
}

inline SessionState SessionStateFromString(const std::string& s) noexcept {
    if (s == "BOOTING")       return SessionState::Booting;
    if (s == "ACTIVE_PC")     return SessionState::ActivePc;
    if (s == "SHUTTING_DOWN") return SessionState::ShuttingDown;
    return SessionState::NoSignal;
}

enum class InputChannel : uint8_t {
    None = 0,
    Hdmi1Console,   // Future LibretroSource expansion
    Hdmi2Pc         // Default DesktopDuplicationSource
};

inline const char* ToString(InputChannel ch) noexcept {
    switch (ch) {
        case InputChannel::Hdmi1Console: return "HDMI_1_CONSOLE";
        case InputChannel::Hdmi2Pc:      return "HDMI_2_PC";
        default:                         return "NONE";
    }
}

inline InputChannel InputChannelFromString(const std::string& s) noexcept {
    if (s == "HDMI_1_CONSOLE") return InputChannel::Hdmi1Console;
    if (s == "HDMI_2_PC")      return InputChannel::Hdmi2Pc;
    return InputChannel::None;
}

struct RuntimeConfig {
    bool     rcasEnabled                = true;
    float    rcasSharpness              = 0.55f;   // 0.0 (soft) .. 1.0 (sharp)
    bool     hdrOutput                  = false;   // false: sRGB, true: HDR10 (Rec.2020 + ST.2084)
    float    hdrPaperWhiteNits          = 203.0f;
    bool     vramTrimEnabled            = true;
    uint32_t targetWidth                = 1920;
    uint32_t targetHeight               = 1080;
    uint32_t targetHz                   = 60;
    uint32_t webPort                    = 28500;
    bool        allowSingleMonitorFallback = true;
    bool        lockCursorOnFallback       = false;
    bool        requireVirtualDisplay      = false;
    bool        coverTaskbar               = true;
    std::string wallpaperPath;
    std::string preferredMonitorName;      // Empty = auto (prefer virtual monitor)
    std::string uiLanguage = "auto";       // "auto" (GTA/OS) or en/fr/de/it/es/pt-BR/pl/ru/ko/zh-TW/ja/es-MX/zh-CN
};

struct DisplayTargetInfo {
    bool        isVirtual   = false;
    bool        isFallback  = false;
    LUID        adapterLuid = {};
    uint32_t    outputIndex = 0;
    RECT        desktopRect = {};
    float       dpiScale    = 1.0f;
    std::string monitorName;
};

struct PointerOverlayState {
    bool                 visible       = false;
    int32_t              x             = 0;
    int32_t              y             = 0;
    uint32_t             width         = 0;
    uint32_t             height        = 0;
    uint32_t             pitch         = 0;
    uint32_t             shapeType     = 0;   // DXGI_OUTDUPL_POINTER_SHAPE_TYPE
    uint64_t             shapeRevision = 0;
    std::vector<uint8_t> shapeBytes;
};

struct SessionTelemetry {
    SessionState state             = SessionState::NoSignal;
    InputChannel channel           = InputChannel::Hdmi2Pc;
    float        fps               = 0.0f;
    float        captureMs         = 0.0f;
    bool         isVirtualDisplay  = false;
    bool         isFallbackDisplay = false;
    float        vramUsageMb       = 0.0f;
    float        vramBudgetMb      = 0.0f;
};

struct SourceInputEvent {
    enum class Kind : uint8_t {
        MouseMove,
        MouseButton,
        Key,
        GamepadState
    };

    Kind     kind     = Kind::GamepadState;
    int32_t  x        = 0;
    int32_t  y        = 0;
    uint32_t buttons  = 0;
    uint32_t vkCode   = 0;
    bool     pressed  = false;
    uint16_t padBtns  = 0;
    uint8_t  leftTrig = 0;
    uint8_t  rightTrig = 0;
    int16_t  thumbLX  = 0;
    int16_t  thumbLY  = 0;
    int16_t  thumbRX  = 0;
    int16_t  thumbRY  = 0;
};

} // namespace santos

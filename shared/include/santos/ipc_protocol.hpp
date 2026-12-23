#pragma once

#include "santos/types.hpp"

#include <windows.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <string>
#include <vector>

namespace santos {

inline constexpr wchar_t  kIpcPipeName[]     = L"\\\\.\\pipe\\SantosDesk_IPC";
inline constexpr uint32_t kIpcProtocolVersion = 1;
inline constexpr uint32_t kIpcMaxFrameBytes   = 65536;

enum class IpcMessageType : uint8_t {
    Unknown = 0,
    RegisterClient,
    MountDisplayRequest,
    MountDisplayResponse,
    UnmountDisplayRequest,
    UnmountDisplayResponse,
    StateChanged,
    PowerOffRequested,
    ConfigUpdated,
    Heartbeat,
    EmergencyRelease
};

inline const char* ToString(IpcMessageType type) noexcept {
    switch (type) {
        case IpcMessageType::RegisterClient:         return "RegisterClient";
        case IpcMessageType::MountDisplayRequest:    return "MountDisplayRequest";
        case IpcMessageType::MountDisplayResponse:   return "MountDisplayResponse";
        case IpcMessageType::UnmountDisplayRequest:  return "UnmountDisplayRequest";
        case IpcMessageType::UnmountDisplayResponse: return "UnmountDisplayResponse";
        case IpcMessageType::StateChanged:           return "StateChanged";
        case IpcMessageType::PowerOffRequested:      return "PowerOffRequested";
        case IpcMessageType::ConfigUpdated:          return "ConfigUpdated";
        case IpcMessageType::Heartbeat:              return "Heartbeat";
        case IpcMessageType::EmergencyRelease:       return "EmergencyRelease";
        default:                                     return "Unknown";
    }
}

inline IpcMessageType IpcMessageTypeFromString(const std::string& s) noexcept {
    if (s == "RegisterClient")         return IpcMessageType::RegisterClient;
    if (s == "MountDisplayRequest")    return IpcMessageType::MountDisplayRequest;
    if (s == "MountDisplayResponse")   return IpcMessageType::MountDisplayResponse;
    if (s == "UnmountDisplayRequest")  return IpcMessageType::UnmountDisplayRequest;
    if (s == "UnmountDisplayResponse") return IpcMessageType::UnmountDisplayResponse;
    if (s == "StateChanged")           return IpcMessageType::StateChanged;
    if (s == "PowerOffRequested")      return IpcMessageType::PowerOffRequested;
    if (s == "ConfigUpdated")          return IpcMessageType::ConfigUpdated;
    if (s == "Heartbeat")              return IpcMessageType::Heartbeat;
    if (s == "EmergencyRelease")       return IpcMessageType::EmergencyRelease;
    return IpcMessageType::Unknown;
}

inline void to_json(nlohmann::json& j, const RuntimeConfig& c) {
    j = nlohmann::json{
        {"rcasEnabled", c.rcasEnabled},
        {"rcasSharpness", c.rcasSharpness},
        {"hdrOutput", c.hdrOutput},
        {"hdrPaperWhiteNits", c.hdrPaperWhiteNits},
        {"vramTrimEnabled", c.vramTrimEnabled},
        {"targetWidth", c.targetWidth},
        {"targetHeight", c.targetHeight},
        {"targetHz", c.targetHz},
        {"webPort", c.webPort},
        {"allowSingleMonitorFallback", c.allowSingleMonitorFallback},
        {"lockCursorOnFallback", c.lockCursorOnFallback},
        {"requireVirtualDisplay", c.requireVirtualDisplay},
        {"coverTaskbar", c.coverTaskbar},
        {"wallpaperPath", c.wallpaperPath},
        {"preferredMonitorName", c.preferredMonitorName},
        {"uiLanguage", c.uiLanguage}
    };
}

inline void from_json(const nlohmann::json& j, RuntimeConfig& c) {
    if (j.contains("rcasEnabled"))                c.rcasEnabled = j.at("rcasEnabled").get<bool>();
    if (j.contains("rcasSharpness"))              c.rcasSharpness = j.at("rcasSharpness").get<float>();
    if (j.contains("hdrOutput"))                  c.hdrOutput = j.at("hdrOutput").get<bool>();
    if (j.contains("hdrPaperWhiteNits"))          c.hdrPaperWhiteNits = j.at("hdrPaperWhiteNits").get<float>();
    if (j.contains("vramTrimEnabled"))            c.vramTrimEnabled = j.at("vramTrimEnabled").get<bool>();
    if (j.contains("targetWidth"))                c.targetWidth = j.at("targetWidth").get<uint32_t>();
    if (j.contains("targetHeight"))               c.targetHeight = j.at("targetHeight").get<uint32_t>();
    if (j.contains("targetHz"))                   c.targetHz = j.at("targetHz").get<uint32_t>();
    if (j.contains("webPort"))                    c.webPort = j.at("webPort").get<uint32_t>();
    if (j.contains("allowSingleMonitorFallback")) c.allowSingleMonitorFallback = j.at("allowSingleMonitorFallback").get<bool>();
    if (j.contains("lockCursorOnFallback"))       c.lockCursorOnFallback = j.at("lockCursorOnFallback").get<bool>();
    if (j.contains("requireVirtualDisplay"))      c.requireVirtualDisplay = j.at("requireVirtualDisplay").get<bool>();
    if (j.contains("coverTaskbar"))               c.coverTaskbar = j.at("coverTaskbar").get<bool>();
    if (j.contains("wallpaperPath"))              c.wallpaperPath = j.at("wallpaperPath").get<std::string>();
    if (j.contains("preferredMonitorName"))       c.preferredMonitorName = j.at("preferredMonitorName").get<std::string>();
    if (j.contains("uiLanguage"))                 c.uiLanguage = j.at("uiLanguage").get<std::string>();

    if (c.rcasSharpness < 0.0f) c.rcasSharpness = 0.0f;
    if (c.rcasSharpness > 1.0f) c.rcasSharpness = 1.0f;
    if (c.hdrPaperWhiteNits < 80.0f) c.hdrPaperWhiteNits = 80.0f;
    if (c.hdrPaperWhiteNits > 1000.0f) c.hdrPaperWhiteNits = 1000.0f;
}

inline void to_json(nlohmann::json& j, const DisplayTargetInfo& d) {
    j = nlohmann::json{
        {"isVirtual", d.isVirtual},
        {"isFallback", d.isFallback},
        {"adapterLuidLow", static_cast<uint32_t>(d.adapterLuid.LowPart)},
        {"adapterLuidHigh", static_cast<int32_t>(d.adapterLuid.HighPart)},
        {"outputIndex", d.outputIndex},
        {"desktopRect", {
            {"l", d.desktopRect.left},
            {"t", d.desktopRect.top},
            {"r", d.desktopRect.right},
            {"b", d.desktopRect.bottom}
        }},
        {"dpiScale", d.dpiScale},
        {"monitorName", d.monitorName}
    };
}

inline void from_json(const nlohmann::json& j, DisplayTargetInfo& d) {
    d.isVirtual = j.value("isVirtual", false);
    d.isFallback = j.value("isFallback", false);
    d.adapterLuid.LowPart = j.value("adapterLuidLow", 0u);
    d.adapterLuid.HighPart = j.value("adapterLuidHigh", 0);
    d.outputIndex = j.value("outputIndex", 0u);
    if (j.contains("desktopRect") && j.at("desktopRect").is_object()) {
        const auto& r = j.at("desktopRect");
        d.desktopRect.left = r.value("l", 0L);
        d.desktopRect.top = r.value("t", 0L);
        d.desktopRect.right = r.value("r", 0L);
        d.desktopRect.bottom = r.value("b", 0L);
    }
    d.dpiScale = j.value("dpiScale", 1.0f);
    d.monitorName = j.value("monitorName", std::string{});
}

inline void to_json(nlohmann::json& j, const SessionTelemetry& t) {
    j = nlohmann::json{
        {"state", ToString(t.state)},
        {"channel", ToString(t.channel)},
        {"fps", t.fps},
        {"captureMs", t.captureMs},
        {"isVirtualDisplay", t.isVirtualDisplay},
        {"isFallbackDisplay", t.isFallbackDisplay},
        {"vramUsageMb", t.vramUsageMb},
        {"vramBudgetMb", t.vramBudgetMb}
    };
}

inline void from_json(const nlohmann::json& j, SessionTelemetry& t) {
    t.state = SessionStateFromString(j.value("state", std::string("NO_SIGNAL")));
    t.channel = InputChannelFromString(j.value("channel", std::string("HDMI_2_PC")));
    t.fps = j.value("fps", 0.0f);
    t.captureMs = j.value("captureMs", 0.0f);
    t.isVirtualDisplay = j.value("isVirtualDisplay", false);
    t.isFallbackDisplay = j.value("isFallbackDisplay", false);
    t.vramUsageMb = j.value("vramUsageMb", 0.0f);
    t.vramBudgetMb = j.value("vramBudgetMb", 0.0f);
}

struct IpcEnvelope {
    uint32_t       version = kIpcProtocolVersion;
    IpcMessageType type    = IpcMessageType::Unknown;
    uint64_t       seq     = 0;
    nlohmann::json payload = nlohmann::json::object();
};

inline void to_json(nlohmann::json& j, const IpcEnvelope& env) {
    j = nlohmann::json{
        {"version", env.version},
        {"type", ToString(env.type)},
        {"seq", env.seq},
        {"payload", env.payload}
    };
}

inline void from_json(const nlohmann::json& j, IpcEnvelope& env) {
    env.version = j.value("version", kIpcProtocolVersion);
    env.type = IpcMessageTypeFromString(j.value("type", std::string{}));
    env.seq = j.value("seq", uint64_t{0});
    if (j.contains("payload")) {
        env.payload = j.at("payload");
    } else {
        env.payload = nlohmann::json::object();
    }
}

namespace ipc_detail {

inline bool WriteExact(HANDLE pipe, const void* data, DWORD totalBytes) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ev == nullptr) {
        return false;
    }
    const uint8_t* ptr = static_cast<const uint8_t*>(data);
    DWORD writtenTotal = 0;
    bool ok = true;
    while (writtenTotal < totalBytes) {
        ResetEvent(ev);
        OVERLAPPED ov{};
        ov.hEvent = ev;
        DWORD written = 0;
        const BOOL started = WriteFile(pipe, ptr + writtenTotal, totalBytes - writtenTotal, &written, &ov);
        if (!started) {
            const DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) {
                ok = false;
                break;
            }
            if (!GetOverlappedResult(pipe, &ov, &written, TRUE)) {
                ok = false;
                break;
            }
        }
        if (written == 0) {
            ok = false;
            break;
        }
        writtenTotal += written;
    }
    CloseHandle(ev);
    return ok;
}

inline bool ReadExact(HANDLE pipe, void* data, DWORD totalBytes) {
    HANDLE ev = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (ev == nullptr) {
        return false;
    }
    uint8_t* ptr = static_cast<uint8_t*>(data);
    DWORD readTotal = 0;
    bool ok = true;
    while (readTotal < totalBytes) {
        ResetEvent(ev);
        OVERLAPPED ov{};
        ov.hEvent = ev;
        DWORD bytesRead = 0;
        const BOOL started = ReadFile(pipe, ptr + readTotal, totalBytes - readTotal, &bytesRead, &ov);
        if (!started) {
            const DWORD err = GetLastError();
            if (err != ERROR_IO_PENDING) {
                ok = false;
                break;
            }
            if (!GetOverlappedResult(pipe, &ov, &bytesRead, TRUE)) {
                ok = false;
                break;
            }
        }
        if (bytesRead == 0) {
            ok = false;
            break;
        }
        readTotal += bytesRead;
    }
    CloseHandle(ev);
    return ok;
}

} // namespace ipc_detail

inline bool WriteFramedMessage(HANDLE pipe, const IpcEnvelope& env) {
    if (pipe == INVALID_HANDLE_VALUE || pipe == nullptr) {
        return false;
    }
    nlohmann::json j = env;
    const std::string body = j.dump();
    if (body.size() > kIpcMaxFrameBytes) {
        return false;
    }
    const uint32_t len = static_cast<uint32_t>(body.size());
    if (!ipc_detail::WriteExact(pipe, &len, sizeof(len))) {
        return false;
    }
    if (len > 0 && !ipc_detail::WriteExact(pipe, body.data(), len)) {
        return false;
    }
    return true;
}

inline bool ReadFramedMessage(HANDLE pipe, IpcEnvelope& out) {
    if (pipe == INVALID_HANDLE_VALUE || pipe == nullptr) {
        return false;
    }
    uint32_t len = 0;
    if (!ipc_detail::ReadExact(pipe, &len, sizeof(len))) {
        return false;
    }
    if (len == 0 || len > kIpcMaxFrameBytes) {
        return false;
    }
    std::string body(len, '\0');
    if (!ipc_detail::ReadExact(pipe, body.data(), len)) {
        return false;
    }
    try {
        const nlohmann::json j = nlohmann::json::parse(body);
        out = j.get<IpcEnvelope>();
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace santos

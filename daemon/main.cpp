#include "desktop_layer/desktop_shell_window.hpp"
#include "ipc_server.hpp"
#include "santos/ipc_protocol.hpp"
#include "santos/logger.hpp"
#include "vdd/monitor_enumerator.hpp"
#include "vdd/mtt_vdd_controller.hpp"
#include "watchdog/process_watchdog.hpp"
#include "web_server/local_config_server.hpp"

#include <windows.h>
#include <objbase.h>
#include <shlobj.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <mutex>

namespace {

constexpr UINT kMsgDaemonShutdown = WM_APP + 100;
constexpr UINT kMsgShowShell      = WM_APP + 101;
constexpr UINT kMsgHideShell      = WM_APP + 102;

DWORD gMainThreadId = 0;

BOOL WINAPI ConsoleCtrlHandler(DWORD ctrlType) {
    if (ctrlType == CTRL_C_EVENT || ctrlType == CTRL_CLOSE_EVENT || ctrlType == CTRL_BREAK_EVENT) {
        if (gMainThreadId != 0) {
            PostThreadMessageW(gMainThreadId, kMsgDaemonShutdown, 0, 0);
        }
        return TRUE;
    }
    return FALSE;
}

std::filesystem::path GetConfigPath() {
    PWSTR localAppData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
        std::filesystem::path dir = std::filesystem::path(localAppData) / L"SantosDesk";
        CoTaskMemFree(localAppData);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return dir / L"config.json";
    }
    return L"config.json";
}

santos::RuntimeConfig LoadConfig() {
    santos::RuntimeConfig cfg;
    const auto path = GetConfigPath();
    std::ifstream ifs(path);
    if (!ifs.is_open()) return cfg;
    try {
        nlohmann::json j;
        ifs >> j;
        santos::from_json(j, cfg);
    } catch (...) {
        SANTOS_LOG_WARN("[Daemon] Failed to load config.json; using defaults");
    }
    return cfg;
}

void SaveConfig(const santos::RuntimeConfig& cfg) {
    const auto path = GetConfigPath();
    std::ofstream ofs(path, std::ios::out | std::ios::trunc);
    if (ofs.is_open()) {
        nlohmann::json j = cfg;
        ofs << j.dump(2);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    gMainThreadId = GetCurrentThreadId();
    SetConsoleCtrlHandler(ConsoleCtrlHandler, TRUE);

    santos::Logger::Instance().InitializeFileLog("daemon");
    SANTOS_LOG_INFO("=== SantosDesk.Daemon starting ===");

    santos::RuntimeConfig config = LoadConfig();

    santos::daemon::MttVddController vdd;
    santos::daemon::ProcessWatchdog watchdog;
    santos::daemon::DesktopShellWindow shell;
    santos::daemon::LocalConfigServer webServer;
    santos::daemon::IpcServer ipc;

    std::mutex shellRectMutex;
    RECT pendingShellRect{};
    std::atomic<uint64_t> serverSeq{1000};

    auto performUnmountAndCleanup = [&](bool saveLayout) {
        if (saveLayout && gMainThreadId != 0) {
            PostThreadMessageW(gMainThreadId, kMsgHideShell, 0, 0);
        }
        ClipCursor(nullptr);
        std::string unmountErr;
        vdd.Unmount(unmountErr);
        webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
    };

    shell.Initialize([&]() {
        santos::IpcEnvelope env{};
        env.type = santos::IpcMessageType::PowerOffRequested;
        env.seq = serverSeq.fetch_add(1);
        env.payload = {{"reason", "desktop_icon"}};
        if (!ipc.SendToClient(env)) {
            SANTOS_LOG_INFO("[Daemon] No IPC client connected; hiding shell locally.");
            performUnmountAndCleanup(true);
        }
    });

    watchdog.Start([&](const std::string& reason) {
        SANTOS_LOG_WARN("[Daemon] Watchdog recovery triggered: %s", reason.c_str());
        performUnmountAndCleanup(true);
    });

    webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
    webServer.Start(
        config.webPort,
        config,
        [&](const santos::RuntimeConfig& updated) {
            SaveConfig(updated);
            santos::IpcEnvelope env{};
            env.type = santos::IpcMessageType::ConfigUpdated;
            env.seq = serverSeq.fetch_add(1);
            env.payload = updated;
            ipc.SendToClient(env);
        },
        [&](const std::string& action) {
            if (action == "power_off") {
                santos::IpcEnvelope env{};
                env.type = santos::IpcMessageType::PowerOffRequested;
                env.seq = serverSeq.fetch_add(1);
                env.payload = {{"reason", "web_ui"}};
                ipc.SendToClient(env);
            } else if (action == "emergency_release") {
                ClipCursor(nullptr);
                santos::IpcEnvelope env{};
                env.type = santos::IpcMessageType::EmergencyRelease;
                env.seq = serverSeq.fetch_add(1);
                env.payload = {{"reason", "web_ui"}};
                ipc.SendToClient(env);
            }
        });

    ipc.Start(
        [&](const santos::IpcEnvelope& env) {
            switch (env.type) {
                case santos::IpcMessageType::RegisterClient: {
                    const DWORD pid = env.payload.value("pid", 0u);
                    const std::string procName = env.payload.value("processName", std::string("unknown"));
                    watchdog.RegisterTarget(pid, procName);
                    // Push current persisted config to newly connected client
                    santos::IpcEnvelope cfgEnv{};
                    cfgEnv.type = santos::IpcMessageType::ConfigUpdated;
                    cfgEnv.seq = serverSeq.fetch_add(1);
                    cfgEnv.payload = webServer.GetConfig();
                    ipc.SendToClient(cfgEnv);
                    break;
                }
                case santos::IpcMessageType::MountDisplayRequest: {
                    const uint32_t w = env.payload.value("width", 1920u);
                    const uint32_t h = env.payload.value("height", 1080u);
                    const uint32_t hz = env.payload.value("refreshHz", 60u);
                    const bool allowFallback = env.payload.value("allowFallback", true);

                    std::string vddErr;
                    const bool vddMounted = vdd.Mount(w, h, hz, vddErr);
                    if (vddMounted) {
                        Sleep(450); // Allow Windows display topology to settle
                    }
                    webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());

                    santos::DisplayTargetInfo target{};
                    std::string enumErr;
                    const bool ok = santos::daemon::MonitorEnumerator::ResolveTargetDisplay(
                        vddMounted, allowFallback, target, enumErr);

                    santos::IpcEnvelope resp{};
                    resp.type = santos::IpcMessageType::MountDisplayResponse;
                    resp.seq = env.seq;
                    if (ok) {
                        {
                            std::lock_guard<std::mutex> lock(shellRectMutex);
                            pendingShellRect = target.desktopRect;
                        }
                        PostThreadMessageW(gMainThreadId, kMsgShowShell, 0, 0);
                        resp.payload = target;
                        resp.payload["ok"] = true;
                        resp.payload["error"] = vddErr;
                    } else {
                        resp.payload = {{"ok", false}, {"error", enumErr.empty() ? vddErr : enumErr}};
                    }
                    ipc.SendToClient(resp);
                    break;
                }
                case santos::IpcMessageType::UnmountDisplayRequest: {
                    const bool saveLayout = env.payload.value("saveLayout", true);
                    performUnmountAndCleanup(saveLayout);
                    santos::IpcEnvelope resp{};
                    resp.type = santos::IpcMessageType::UnmountDisplayResponse;
                    resp.seq = env.seq;
                    resp.payload = {{"ok", true}};
                    ipc.SendToClient(resp);
                    break;
                }
                case santos::IpcMessageType::StateChanged: {
                    santos::SessionTelemetry tel{};
                    try {
                        tel = env.payload.get<santos::SessionTelemetry>();
                        webServer.UpdateTelemetry(tel);
                    } catch (...) {}
                    break;
                }
                case santos::IpcMessageType::Heartbeat: {
                    santos::IpcEnvelope ack{};
                    ack.type = santos::IpcMessageType::Heartbeat;
                    ack.seq = env.seq;
                    ack.payload = {{"timestampMs", static_cast<uint64_t>(GetTickCount64())}};
                    ipc.SendToClient(ack);
                    break;
                }
                default:
                    break;
            }
        },
        [&]() {
            watchdog.NotifyClientDisconnected();
        });

    // Main Win32 message loop for DesktopShellWindow + clean shutdown signals
    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd == nullptr) {
            if (msg.message == kMsgDaemonShutdown) {
                break;
            }
            if (msg.message == kMsgShowShell) {
                RECT rc{};
                {
                    std::lock_guard<std::mutex> lock(shellRectMutex);
                    rc = pendingShellRect;
                }
                shell.ShowOnRect(rc);
                continue;
            }
            if (msg.message == kMsgHideShell) {
                shell.Hide();
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    SANTOS_LOG_INFO("=== SantosDesk.Daemon shutting down ===");
    ipc.Stop();
    watchdog.Stop();
    webServer.Stop();
    shell.Shutdown();
    ClipCursor(nullptr);
    std::string unmountErr;
    vdd.Unmount(unmountErr);

    CoUninitialize();
    return 0;
}

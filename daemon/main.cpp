#include "desktop_layer/desktop_shell_window.hpp"
#include "ipc_server.hpp"
#include "santos/i18n.hpp"
#include "santos/ipc_protocol.hpp"
#include "santos/logger.hpp"
#include "vdd/monitor_enumerator.hpp"
#include "vdd/mtt_vdd_controller.hpp"
#include "watchdog/process_watchdog.hpp"
#include "web_server/local_config_server.hpp"

#include <windows.h>
#include <objbase.h>
#include <shellapi.h>
#include <shlobj.h>

#include <atomic>
#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>

namespace {

constexpr UINT kMsgDaemonShutdown  = WM_APP + 100;
constexpr UINT kMsgShowShell       = WM_APP + 101;
constexpr UINT kMsgHideShell       = WM_APP + 102;
constexpr UINT kMsgTrayIcon        = WM_APP + 103;
constexpr UINT kMsgApplyConfig     = WM_APP + 104;
constexpr UINT kMsgBrowseWallpaper = WM_APP + 105;
constexpr UINT kMsgActivateShell   = WM_APP + 106;

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    if (len <= 0) return {};
    std::string s(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                        s.data(), len, nullptr, nullptr);
    return s;
}

std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                                        nullptr, 0);
    if (len <= 0) return {};
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()),
                        w.data(), len);
    return w;
}

constexpr UINT kTrayCmdOpenWeb    = 2001;
constexpr UINT kTrayCmdOpenFolder = 2002;
constexpr UINT kTrayCmdHideShell  = 2003;
constexpr UINT kTrayCmdExit       = 2004;

constexpr wchar_t kTrayWindowClass[] = L"SantosDesk_TrayWindowClass";

DWORD gMainThreadId = 0;

struct TrayContext {
    uint32_t                                 webPort = 28500;
    std::function<santos::i18n::UiLanguage()> getLanguage;
    std::function<void()>                    onOpenFolder;
    std::function<void()>                    onHideAndRelease;
    std::function<void()>                    onQuit;
};

void OpenWebUi(uint32_t port) {
    const std::wstring url = L"http://localhost:" + std::to_wstring(port);
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* ctx = reinterpret_cast<TrayContext*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        ctx = static_cast<TrayContext*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(ctx));
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    if (msg == kMsgTrayIcon && ctx) {
        if (lParam == WM_LBUTTONDBLCLK) {
            OpenWebUi(ctx->webPort);
            return 0;
        }
        if (lParam == WM_RBUTTONUP || lParam == WM_CONTEXTMENU) {
            POINT pt{};
            GetCursorPos(&pt);
            HMENU menu = CreatePopupMenu();
            if (menu) {
                const auto lang = ctx->getLanguage ? ctx->getLanguage() : santos::i18n::DetectSystemLanguage();
                const auto& tr = santos::i18n::Strings(lang);
                const std::wstring openWebLabel =
                    santos::i18n::Utf8ToWide(tr.trayOpenWebPrefix) + std::to_wstring(ctx->webPort) + L")";
                AppendMenuW(menu, MF_STRING, kTrayCmdOpenWeb, openWebLabel.c_str());
                AppendMenuW(menu, MF_STRING, kTrayCmdOpenFolder, santos::i18n::Utf8ToWide(tr.trayOpenFolder).c_str());
                AppendMenuW(menu, MF_STRING, kTrayCmdHideShell, santos::i18n::Utf8ToWide(tr.trayHideShell).c_str());
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, kTrayCmdExit, santos::i18n::Utf8ToWide(tr.trayExit).c_str());

                SetForegroundWindow(hwnd);
                const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
                PostMessageW(hwnd, WM_NULL, 0, 0);
                DestroyMenu(menu);

                switch (cmd) {
                    case kTrayCmdOpenWeb:
                        OpenWebUi(ctx->webPort);
                        break;
                    case kTrayCmdOpenFolder:
                        if (ctx->onOpenFolder) ctx->onOpenFolder();
                        break;
                    case kTrayCmdHideShell:
                        if (ctx->onHideAndRelease) ctx->onHideAndRelease();
                        break;
                    case kTrayCmdExit:
                        if (ctx->onQuit) ctx->onQuit();
                        break;
                    default:
                        break;
                }
            }
            return 0;
        }
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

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
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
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
    std::mutex pendingConfigMutex;
    santos::RuntimeConfig pendingConfig = config;
    std::atomic<uint64_t> serverSeq{1000};
    std::atomic<santos::SessionState> lastClientState{santos::SessionState::NoSignal};
    std::atomic<DWORD> registeredClientPid{0};

    auto allowGameForeground = [&]() {
        const DWORD pid = registeredClientPid.load();
        if (pid != 0) {
            AllowSetForegroundWindow(pid);
        }
    };

    auto performUnmountAndCleanup = [&](bool saveLayout) {
        allowGameForeground();
        if (gMainThreadId != 0) {
            PostThreadMessageW(gMainThreadId, kMsgHideShell, saveLayout ? 1 : 0, 0);
        }
        ClipCursor(nullptr);
        std::string unmountErr;
        vdd.Unmount(unmountErr);
        webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
        webServer.UpdateDisplays(santos::daemon::MonitorEnumerator::EnumerateOutputs());
    };

    shell.Initialize(
        [&]() {
            allowGameForeground();
            santos::IpcEnvelope env{};
            env.type = santos::IpcMessageType::PowerOffRequested;
            env.seq = serverSeq.fetch_add(1);
            env.payload = {{"reason", "desktop_icon"}};
            const bool sent = ipc.SendToClient(env);
            if (!sent || lastClientState.load() == santos::SessionState::NoSignal) {
                SANTOS_LOG_INFO("[Daemon] Shell power-off triggered (sent=%d, state=%s); hiding shell locally.",
                                sent ? 1 : 0, santos::ToString(lastClientState.load()));
                performUnmountAndCleanup(true);
            }
        },
        [&](const std::wstring& newWallpaperPath) {
            santos::RuntimeConfig cur = webServer.GetConfig();
            cur.wallpaperPath = WideToUtf8(newWallpaperPath);
            webServer.UpdateConfig(cur);
            SaveConfig(cur);
            santos::IpcEnvelope env{};
            env.type = santos::IpcMessageType::ConfigUpdated;
            env.seq = serverSeq.fetch_add(1);
            env.payload = cur;
            ipc.SendToClient(env);
        });

    shell.SetCoverTaskbar(config.coverTaskbar);
    shell.SetLanguage(santos::i18n::ResolveLanguage(config.uiLanguage));
    if (!config.wallpaperPath.empty()) {
        shell.SetWallpaperPath(Utf8ToWide(config.wallpaperPath), false);
    } else if (!shell.GetWallpaperPath().empty()) {
        config.wallpaperPath = WideToUtf8(shell.GetWallpaperPath());
    }

    // System tray icon for easy access, status tooltip, and clean shutdown
    TrayContext trayCtx{};
    trayCtx.webPort = config.webPort;
    trayCtx.getLanguage = [&]() {
        return santos::i18n::ResolveLanguage(webServer.GetConfig().uiLanguage);
    };
    trayCtx.onOpenFolder = [&]() {
        shell.OpenDesktopFolder();
    };
    trayCtx.onHideAndRelease = [&]() {
        performUnmountAndCleanup(true);
    };
    trayCtx.onQuit = [&]() {
        if (gMainThreadId != 0) {
            PostThreadMessageW(gMainThreadId, kMsgDaemonShutdown, 0, 0);
        }
    };

    WNDCLASSEXW trayWc{};
    trayWc.cbSize = sizeof(trayWc);
    trayWc.lpfnWndProc = TrayWndProc;
    trayWc.hInstance = GetModuleHandleW(nullptr);
    trayWc.lpszClassName = kTrayWindowClass;
    RegisterClassExW(&trayWc);

    HWND trayHwnd = CreateWindowExW(
        0, kTrayWindowClass, L"SantosDesk Daemon Tray", 0,
        0, 0, 0, 0, HWND_MESSAGE, nullptr, trayWc.hInstance, &trayCtx);

    NOTIFYICONDATAW nid{};
    if (trayHwnd) {
        nid.cbSize = sizeof(nid);
        nid.hWnd = trayHwnd;
        nid.uID = 1;
        nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
        nid.uCallbackMessage = kMsgTrayIcon;
        nid.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wcscpy_s(nid.szTip, L"SantosDesk Daemon (http://localhost:28500)");
        Shell_NotifyIconW(NIM_ADD, &nid);
    }

    watchdog.Start([&](const std::string& reason) {
        SANTOS_LOG_WARN("[Daemon] Watchdog recovery triggered: %s", reason.c_str());
        performUnmountAndCleanup(true);
    });

    webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
    webServer.UpdateDisplays(santos::daemon::MonitorEnumerator::EnumerateOutputs());
    webServer.Start(
        config.webPort,
        config,
        [&](const santos::RuntimeConfig& updated) {
            SaveConfig(updated);
            {
                std::lock_guard<std::mutex> lock(pendingConfigMutex);
                pendingConfig = updated;
            }
            if (gMainThreadId != 0) {
                PostThreadMessageW(gMainThreadId, kMsgApplyConfig, 0, 0);
            }
            santos::IpcEnvelope env{};
            env.type = santos::IpcMessageType::ConfigUpdated;
            env.seq = serverSeq.fetch_add(1);
            env.payload = updated;
            ipc.SendToClient(env);
        },
        [&](const std::string& action) {
            if (action == "power_off") {
                allowGameForeground();
                santos::IpcEnvelope env{};
                env.type = santos::IpcMessageType::PowerOffRequested;
                env.seq = serverSeq.fetch_add(1);
                env.payload = {{"reason", "web_ui"}};
                const bool sent = ipc.SendToClient(env);
                if (!sent || lastClientState.load() == santos::SessionState::NoSignal) {
                    performUnmountAndCleanup(true);
                }
            } else if (action == "emergency_release") {
                ClipCursor(nullptr);
                santos::IpcEnvelope env{};
                env.type = santos::IpcMessageType::EmergencyRelease;
                env.seq = serverSeq.fetch_add(1);
                env.payload = {{"reason", "web_ui"}};
                ipc.SendToClient(env);
            } else if (action == "browse_wallpaper") {
                if (gMainThreadId != 0) {
                    PostThreadMessageW(gMainThreadId, kMsgBrowseWallpaper, 0, 0);
                }
            } else if (action == "refresh_displays") {
                webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
                webServer.UpdateDisplays(santos::daemon::MonitorEnumerator::EnumerateOutputs());
            } else if (action == "quit_daemon") {
                SANTOS_LOG_INFO("[Daemon] Quit requested via Web UI");
                if (gMainThreadId != 0) {
                    PostThreadMessageW(gMainThreadId, kMsgDaemonShutdown, 0, 0);
                }
            }
        });

    ipc.Start(
        [&](const santos::IpcEnvelope& env) {
            switch (env.type) {
                case santos::IpcMessageType::RegisterClient: {
                    const DWORD pid = env.payload.value("pid", 0u);
                    const std::string procName = env.payload.value("processName", std::string("unknown"));
                    registeredClientPid.store(pid);
                    shell.SetExcludedProcessId(pid);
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
                    const bool requireVirtual = env.payload.value(
                        "requireVirtualDisplay", webServer.GetConfig().requireVirtualDisplay);

                    std::string vddErr;
                    const bool vddMounted = vdd.Mount(w, h, hz, vddErr);
                    if (vddMounted) {
                        // Poll Windows display topology until virtual output appears (max ~1.5s)
                        for (int attempt = 0; attempt < 10; ++attempt) {
                            const auto outputs = santos::daemon::MonitorEnumerator::EnumerateOutputs();
                            bool foundVirtual = false;
                            for (const auto& o : outputs) {
                                if (o.isVirtual) {
                                    foundVirtual = true;
                                    break;
                                }
                            }
                            if (foundVirtual) break;
                            Sleep(150);
                        }
                    }
                    webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
                    webServer.UpdateDisplays(santos::daemon::MonitorEnumerator::EnumerateOutputs());

                    santos::DisplayTargetInfo target{};
                    std::string enumErr;
                    const std::string preferredMon = webServer.GetConfig().preferredMonitorName;
                    const bool ok = santos::daemon::MonitorEnumerator::ResolveTargetDisplay(
                        true,
                        allowFallback && !requireVirtual,
                        requireVirtual,
                        target,
                        enumErr,
                        preferredMon);

                    if (!ok && vddMounted) {
                        std::string dummyErr;
                        vdd.Unmount(dummyErr);
                        webServer.UpdateVddStatus(vdd.IsDriverInstalled(), vdd.IsMounted());
                        webServer.UpdateDisplays(santos::daemon::MonitorEnumerator::EnumerateOutputs());
                    }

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
                        const auto prevState = lastClientState.exchange(tel.state);
                        webServer.UpdateTelemetry(tel);
                        const bool forceActivate = env.payload.value("activateShell", false);
                        if (tel.state == santos::SessionState::ActivePc &&
                            (prevState != santos::SessionState::ActivePc || forceActivate) &&
                            gMainThreadId != 0) {
                            PostThreadMessageW(gMainThreadId, kMsgActivateShell, 0, 0);
                        }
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
            lastClientState.store(santos::SessionState::NoSignal);
            registeredClientPid.store(0);
            shell.SetExcludedProcessId(0);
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
                shell.Hide(msg.wParam != 0);
                continue;
            }
            if (msg.message == kMsgApplyConfig) {
                santos::RuntimeConfig updated;
                {
                    std::lock_guard<std::mutex> lock(pendingConfigMutex);
                    updated = pendingConfig;
                }
                if (shell.GetCoverTaskbar() != updated.coverTaskbar) {
                    shell.SetCoverTaskbar(updated.coverTaskbar);
                }
                const auto nextLang = santos::i18n::ResolveLanguage(updated.uiLanguage);
                if (shell.GetLanguage() != nextLang) {
                    shell.SetLanguage(nextLang);
                }
                const std::wstring wpW = Utf8ToWide(updated.wallpaperPath);
                if (shell.GetWallpaperPath() != wpW) {
                    shell.SetWallpaperPath(wpW, false);
                }
                continue;
            }
            if (msg.message == kMsgBrowseWallpaper) {
                shell.ChooseWallpaperDialog();
                continue;
            }
            if (msg.message == kMsgActivateShell) {
                shell.ActivateForInput();
                continue;
            }
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    SANTOS_LOG_INFO("=== SantosDesk.Daemon shutting down ===");
    if (trayHwnd) {
        Shell_NotifyIconW(NIM_DELETE, &nid);
        DestroyWindow(trayHwnd);
        trayHwnd = nullptr;
    }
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

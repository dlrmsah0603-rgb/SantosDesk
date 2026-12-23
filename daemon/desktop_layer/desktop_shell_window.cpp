#include "desktop_layer/desktop_shell_window.hpp"
#include "santos/logger.hpp"

#include <nlohmann/json.hpp>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <windowsx.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <unordered_set>

using Microsoft::WRL::ComPtr;

namespace santos::daemon {

namespace {

constexpr wchar_t kShellWindowClass[] = L"SantosDesk_DesktopShellClass";
constexpr wchar_t kPowerOffKey[]      = L"__SANTOSDESK_POWER_OFF__";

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

std::wstring ToLowerW(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(towlower(ch));
    });
    return s;
}

bool CreateShortcutLnk(const std::filesystem::path& targetPath,
                       const std::filesystem::path& lnkPath) {
    ComPtr<IShellLinkW> shellLink;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(shellLink.GetAddressOf())))) {
        return false;
    }

    if (FAILED(shellLink->SetPath(targetPath.c_str()))) {
        return false;
    }

    std::error_code ec;
    if (!std::filesystem::is_directory(targetPath, ec)) {
        const auto parent = targetPath.parent_path();
        if (!parent.empty()) {
            shellLink->SetWorkingDirectory(parent.c_str());
        }
    }

    ComPtr<IPersistFile> persistFile;
    if (FAILED(shellLink.As(&persistFile))) {
        return false;
    }
    return SUCCEEDED(persistFile->Save(lnkPath.c_str(), TRUE));
}

bool IsIgnoredShellWindow(HWND hwnd, HWND excludeHwnd) {
    if (!hwnd || hwnd == excludeHwnd || !IsWindowVisible(hwnd)) {
        return true;
    }
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0) {
        return true;
    }
    wchar_t cls[128] = {};
    if (GetClassNameW(hwnd, cls, 128) > 0) {
        const std::wstring c = cls;
        if (c == L"Progman" || c == L"WorkerW" ||
            c == L"Shell_TrayWnd" || c == L"Shell_SecondaryTrayWnd" ||
            c == L"MultitaskingViewFrame" || c == L"TaskSwitcherWnd" ||
            c == L"TaskListThumbnailWnd" || c == L"XamlExplorerHostIslandWindow" ||
            c == L"Windows.UI.Core.CoreWindow" || c == L"NotifyIconOverflowWindow" ||
            c == L"TopLevelWindowForOverflowXamlIsland" || c == L"ForegroundStaging") {
            return true;
        }
    }
    RECT rc{};
    if (!GetWindowRect(hwnd, &rc)) {
        return true;
    }
    if ((rc.right - rc.left) < 120 || (rc.bottom - rc.top) < 80) {
        return true;
    }
    return false;
}

std::unordered_set<HWND> SnapshotVisibleTopLevelWindows(HWND excludeHwnd) {
    struct EnumCtx {
        HWND excludeHwnd;
        std::unordered_set<HWND>* set;
    };
    std::unordered_set<HWND> result;
    EnumCtx ctx{excludeHwnd, &result};
    EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
        auto* c = reinterpret_cast<EnumCtx*>(lParam);
        if (!IsIgnoredShellWindow(hwnd, c->excludeHwnd)) {
            c->set->insert(hwnd);
        }
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));
    return result;
}

DesktopShellWindow* gActiveShellForWinEvent = nullptr;

bool MoveWindowIntoRectIfOutside(HWND h, const RECT& targetRect, bool bringToFront) {
    if (!h || !IsWindow(h) || !IsWindowVisible(h) || IsIconic(h)) return false;
    RECT wr{};
    if (!GetWindowRect(h, &wr)) return false;
    const int curW = wr.right - wr.left;
    const int curH = wr.bottom - wr.top;
    if (curW < 100 || curH < 60) return false;

    const int cx = (wr.left + wr.right) / 2;
    const int cy = (wr.top + wr.bottom) / 2;
    const bool insideTarget =
        cx >= targetRect.left && cx < targetRect.right &&
        cy >= targetRect.top && cy < targetRect.bottom;
    if (insideTarget) return false;

    const bool wasZoomed = IsZoomed(h) != FALSE;
    if (wasZoomed) {
        ShowWindow(h, SW_RESTORE);
        GetWindowRect(h, &wr);
    }
    const int targetW = targetRect.right - targetRect.left;
    const int targetH = targetRect.bottom - targetRect.top;
    const LONG_PTR style = GetWindowLongPtrW(h, GWL_STYLE);
    const bool isBorderlessPopup = ((style & WS_POPUP) != 0) && ((style & WS_CAPTION) == 0);
    const int availW = isBorderlessPopup ? targetW : std::max<int>(480, targetW - 48);
    const int availH = isBorderlessPopup ? targetH : std::max<int>(360, targetH - 80);
    const int wNow = std::max<int>(1, wr.right - wr.left);
    const int hNow = std::max<int>(1, wr.bottom - wr.top);
    const int winW = std::min(wNow, availW);
    const int winH = std::min(hNow, availH);
    const int dstX = targetRect.left + (targetW - winW) / 2;
    const int dstY = targetRect.top + (isBorderlessPopup ? 0 : std::max<int>(16, (targetH - winH) / 2));
    SetWindowPos(h, HWND_TOP, dstX, dstY, winW, winH, SWP_SHOWWINDOW | SWP_NOOWNERZORDER);
    if (wasZoomed) {
        ShowWindow(h, SW_MAXIMIZE);
    }
    if (bringToFront) {
        SetForegroundWindow(h);
    }
    return true;
}

void ScheduleMoveNewWindowToRect(std::unordered_set<HWND> beforeWindows,
                                 DWORD launchedPid,
                                 RECT targetRect,
                                 HWND shellHwnd) {
    std::thread([before = std::move(beforeWindows), launchedPid, targetRect, shellHwnd]() mutable {
        std::unordered_set<HWND> moved;
        // Track up to 12 seconds so launchers/splash screens followed by a main window are all caught.
        for (int attempt = 0; attempt < 120; ++attempt) {
            Sleep(100);

            struct SearchCtx {
                const std::unordered_set<HWND>* before;
                const std::unordered_set<HWND>* moved;
                DWORD launchedPid;
                HWND shellHwnd;
                std::vector<HWND> matches;
            };

            SearchCtx ctx{&before, &moved, launchedPid, shellHwnd, {}};
            EnumWindows([](HWND hwnd, LPARAM lParam) -> BOOL {
                auto* c = reinterpret_cast<SearchCtx*>(lParam);
                if (IsIgnoredShellWindow(hwnd, c->shellHwnd)) return TRUE;
                if (c->before->find(hwnd) != c->before->end()) return TRUE;
                if (c->moved->find(hwnd) != c->moved->end()) return TRUE;

                DWORD pid = 0;
                GetWindowThreadProcessId(hwnd, &pid);
                const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
                wchar_t cls[128] = {};
                GetClassNameW(hwnd, cls, 128);
                const std::wstring className = cls;

                const bool pidMatch = (c->launchedPid != 0 && pid == c->launchedPid);
                const bool looksApp = (className == L"CabinetWClass") ||
                                      ((style & (WS_CAPTION | WS_THICKFRAME)) != 0) ||
                                      ((style & WS_POPUP) != 0);
                if (pidMatch || looksApp) {
                    c->matches.push_back(hwnd);
                }
                return TRUE;
            }, reinterpret_cast<LPARAM>(&ctx));

            for (HWND h : ctx.matches) {
                if (MoveWindowIntoRectIfOutside(h, targetRect, true)) {
                    moved.insert(h);
                } else {
                    before.insert(h);
                }
            }
        }
    }).detach();
}

void SeedReadmeShortcutIfEmpty(const std::filesystem::path& folder) {
    std::error_code ec;
    auto it = std::filesystem::directory_iterator(folder, ec);
    if (ec || it == std::filesystem::directory_iterator{}) {
        const auto readmePath = folder / L"Welcome_SantosDesk.txt";
        std::ofstream ofs(readmePath, std::ios::out | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << "SantosDesk Isolated Desktop Folder\n"
                << "----------------------------------\n"
                << "Files & shortcuts placed in this folder appear exclusively\n"
                << "on the in-game virtual TV desktop (%USERPROFILE%\\SantosDesk_Desktop).\n"
                << "Your primary Windows Desktop folder is never modified.\n";
        }
    }
}

} // namespace

DesktopShellWindow::DesktopShellWindow() {
    watcherStopEvent_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

DesktopShellWindow::~DesktopShellWindow() {
    Shutdown();
    if (watcherStopEvent_) {
        CloseHandle(watcherStopEvent_);
        watcherStopEvent_ = nullptr;
    }
}

bool DesktopShellWindow::Initialize(PowerOffCallback onPowerOff,
                                    WallpaperChangedCallback onWallpaperChanged) {
    onPowerOff_ = std::move(onPowerOff);
    onWallpaperChanged_ = std::move(onWallpaperChanged);

    // 1. Resolve isolated desktop folder (%USERPROFILE%\SantosDesk_Desktop)
    PWSTR profileDir = nullptr;
    if (FAILED(SHGetKnownFolderPath(FOLDERID_Profile, 0, nullptr, &profileDir))) {
        SANTOS_LOG_ERR("[Shell] Failed to locate FOLDERID_Profile");
        return false;
    }
    desktopFolder_ = std::filesystem::path(profileDir) / L"SantosDesk_Desktop";
    CoTaskMemFree(profileDir);

    std::error_code ec;
    std::filesystem::create_directories(desktopFolder_, ec);
    SeedReadmeShortcutIfEmpty(desktopFolder_);

    // 2. Resolve layout.json under %LOCALAPPDATA%\SantosDesk\layout.json
    PWSTR localAppData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData))) {
        auto configDir = std::filesystem::path(localAppData) / L"SantosDesk";
        CoTaskMemFree(localAppData);
        std::filesystem::create_directories(configDir, ec);
        layoutJsonPath_ = configDir / L"layout.json";
    } else {
        layoutJsonPath_ = desktopFolder_ / L".santosdesk_layout.json";
    }

    // 3. Create Direct2D / DirectWrite / WIC factories
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, d2dFactory_.GetAddressOf()))) {
        SANTOS_LOG_ERR("[Shell] D2D1CreateFactory failed");
        return false;
    }
    if (FAILED(DWriteCreateFactory(
            DWRITE_FACTORY_TYPE_SHARED,
            __uuidof(IDWriteFactory),
            reinterpret_cast<IUnknown**>(dwriteFactory_.GetAddressOf())))) {
        SANTOS_LOG_ERR("[Shell] DWriteCreateFactory failed");
        return false;
    }
    dwriteFactory_->CreateTextFormat(
        L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        12.5f, L"", labelFormat_.GetAddressOf());
    if (labelFormat_) {
        labelFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        labelFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_NEAR);
        labelFormat_->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);
    }

    dwriteFactory_->CreateTextFormat(
        L"Segoe UI", nullptr,
        DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
        18.0f, L"", watermarkFormat_.GetAddressOf());
    if (watermarkFormat_) {
        watermarkFormat_->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
        watermarkFormat_->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_FAR);
    }

    if (FAILED(CoCreateInstance(
            CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
            IID_PPV_ARGS(wicFactory_.GetAddressOf())))) {
        SANTOS_LOG_ERR("[Shell] CoCreateInstance(CLSID_WICImagingFactory) failed");
        return false;
    }

    // 4. Register window class & create hidden HWND_BOTTOM popup window
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_DBLCLKS | CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = &DesktopShellWindow::StaticWndProc;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = kShellWindowClass;
    RegisterClassExW(&wc);

    hwnd_ = CreateWindowExW(
        WS_EX_TOOLWINDOW,
        kShellWindowClass,
        L"SantosDesk Isolated Desktop",
        WS_POPUP,
        0, 0, 1280, 720,
        nullptr, nullptr, wc.hInstance, this);

    if (!hwnd_) {
        SANTOS_LOG_ERR("[Shell] CreateWindowExW failed, err=%lu", GetLastError());
        return false;
    }

    LoadLayout();
    if (!desktopIconsImported_) {
        ImportWindowsDesktopIcons();
        desktopIconsImported_ = true;
        SaveLayout();
    }
    StartFolderWatcher();
    SANTOS_LOG_INFO("[Shell] Initialized isolated desktop folder: %s",
                    WideToUtf8(desktopFolder_.wstring()).c_str());
    return true;
}

void DesktopShellWindow::Shutdown() {
    StopWindowEnforcer();
    StopFolderWatcher();
    if (hwnd_) {
        SaveLayout();
        DiscardRenderTarget();
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    visible_.store(false);
    items_.clear();
    // Release COM factories before CoUninitialize() runs in Daemon's wWinMain
    wallpaperBitmap_.Reset();
    renderTarget_.Reset();
    labelFormat_.Reset();
    watermarkFormat_.Reset();
    dwriteFactory_.Reset();
    d2dFactory_.Reset();
    wicFactory_.Reset();
}

RECT DesktopShellWindow::ResolveBoundsForPolicy(const RECT& monitorRect, bool coverTaskbar) {
    if (coverTaskbar) {
        return monitorRect;
    }
    HMONITOR hMon = MonitorFromRect(&monitorRect, MONITOR_DEFAULTTONEAREST);
    if (hMon) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hMon, &mi) &&
            mi.rcWork.right > mi.rcWork.left &&
            mi.rcWork.bottom > mi.rcWork.top) {
            return mi.rcWork;
        }
    }
    return monitorRect;
}

bool DesktopShellWindow::ShowOnRect(const RECT& desktopRect) {
    if (!hwnd_) return false;
    monitorRect_ = desktopRect;
    currentRect_ = ResolveBoundsForPolicy(monitorRect_, coverTaskbar_);
    const int w = std::max<int>(320, currentRect_.right - currentRect_.left);
    const int h = std::max<int>(240, currentRect_.bottom - currentRect_.top);

    SetWindowPos(hwnd_, HWND_BOTTOM, currentRect_.left, currentRect_.top, w, h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    visible_.store(true);
    StartWindowEnforcer();

    DiscardRenderTarget();
    CreateRenderTarget();
    LoadWallpaper();
    ReloadItems();
    InvalidateRect(hwnd_, nullptr, FALSE);
    SANTOS_LOG_INFO("[Shell] Displayed at (%ld,%ld) %dx%d [HWND_BOTTOM, coverTaskbar=%d]",
                    currentRect_.left, currentRect_.top, w, h, coverTaskbar_ ? 1 : 0);
    return true;
}

void DesktopShellWindow::SetCoverTaskbar(bool cover) {
    coverTaskbar_ = cover;
    if (!hwnd_ || !visible_.load()) return;
    if (monitorRect_.right <= monitorRect_.left || monitorRect_.bottom <= monitorRect_.top) return;

    currentRect_ = ResolveBoundsForPolicy(monitorRect_, coverTaskbar_);
    const int w = std::max<int>(320, currentRect_.right - currentRect_.left);
    const int h = std::max<int>(240, currentRect_.bottom - currentRect_.top);
    SetWindowPos(hwnd_, HWND_BOTTOM, currentRect_.left, currentRect_.top, w, h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    InvalidateRect(hwnd_, nullptr, FALSE);
    SANTOS_LOG_INFO("[Shell] Taskbar policy updated -> (%ld,%ld) %dx%d [coverTaskbar=%d]",
                    currentRect_.left, currentRect_.top, w, h, coverTaskbar_ ? 1 : 0);
}

void DesktopShellWindow::SetLanguage(santos::i18n::UiLanguage lang) {
    if (uiLanguage_ == lang) return;
    uiLanguage_ = lang;
    const std::wstring powerLabel = santos::i18n::Utf8ToWide(santos::i18n::Strings(uiLanguage_).shellPowerOffIcon);
    for (auto& item : items_) {
        if (item.isPowerOff) {
            item.displayName = powerLabel;
            break;
        }
    }
    if (hwnd_ && visible_.load()) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
}

void DesktopShellWindow::SetWallpaperPath(const std::wstring& path, bool notifyCallback) {
    wallpaperPath_ = path;
    LoadWallpaper();
    SaveLayout();
    if (hwnd_ && visible_.load()) {
        InvalidateRect(hwnd_, nullptr, FALSE);
    }
    if (notifyCallback && onWallpaperChanged_) {
        onWallpaperChanged_(wallpaperPath_);
    }
}

bool DesktopShellWindow::ChooseWallpaperDialog() {
    ComPtr<IFileOpenDialog> dialog;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                IID_PPV_ARGS(dialog.GetAddressOf())))) {
        SANTOS_LOG_WARN("[Shell] CoCreateInstance(CLSID_FileOpenDialog) failed");
        return false;
    }

    DWORD opts = 0;
    if (SUCCEEDED(dialog->GetOptions(&opts))) {
        dialog->SetOptions(opts | FOS_FILEMUSTEXIST | FOS_PATHMUSTEXIST);
    }

    const COMDLG_FILTERSPEC filters[] = {
        {L"Image Files (*.png;*.jpg;*.jpeg;*.bmp;*.webp)", L"*.png;*.jpg;*.jpeg;*.bmp;*.webp"},
        {L"All Files (*.*)", L"*.*"}
    };
    dialog->SetFileTypes(ARRAYSIZE(filters), filters);
    const std::wstring dlgTitle = santos::i18n::Utf8ToWide(santos::i18n::Strings(uiLanguage_).shellWallpaperTitle);
    dialog->SetTitle(dlgTitle.c_str());

    const HRESULT hr = dialog->Show(nullptr);
    if (FAILED(hr)) {
        return false;
    }

    ComPtr<IShellItem> item;
    if (FAILED(dialog->GetResult(item.GetAddressOf())) || !item) {
        return false;
    }

    PWSTR filePath = nullptr;
    if (FAILED(item->GetDisplayName(SIGDN_FILESYSPATH, &filePath)) || !filePath) {
        return false;
    }
    std::wstring chosen = filePath;
    CoTaskMemFree(filePath);

    SANTOS_LOG_INFO("[Shell] Wallpaper selected: %s", WideToUtf8(chosen).c_str());
    SetWallpaperPath(chosen, true);
    return true;
}

int DesktopShellWindow::DeleteSelectedItems() {
    if (desktopFolder_.empty() || selectedIndices_.empty()) return 0;

    std::error_code ec;
    const std::wstring normDesktop = ToLowerW(std::filesystem::weakly_canonical(desktopFolder_, ec).wstring());
    if (normDesktop.empty()) return 0;

    std::vector<std::wstring> pathsToDelete;
    std::vector<std::wstring> keysToErase;
    for (int idx : selectedIndices_) {
        if (idx < 0 || idx >= static_cast<int>(items_.size())) continue;
        const auto& item = items_[static_cast<size_t>(idx)];
        if (item.isPowerOff || item.fullPath.empty()) continue;

        const std::wstring normParent = ToLowerW(
            std::filesystem::weakly_canonical(item.fullPath.parent_path(), ec).wstring());
        if (normParent != normDesktop) {
            SANTOS_LOG_WARN("[Shell] Refusing to delete path outside isolated desktop: %s",
                            WideToUtf8(item.fullPath.wstring()).c_str());
            continue;
        }
        pathsToDelete.push_back(item.fullPath.wstring());
        keysToErase.push_back(item.key);
    }

    if (pathsToDelete.empty()) return 0;

    // SHFileOperationW requires a double-null-terminated string list
    std::wstring multiSz;
    for (const auto& p : pathsToDelete) {
        multiSz += p;
        multiSz.push_back(L'\0');
    }
    multiSz.push_back(L'\0');

    SHFILEOPSTRUCTW op{};
    op.hwnd = hwnd_;
    op.wFunc = FO_DELETE;
    op.pFrom = multiSz.c_str();
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_NOERRORUI | FOF_SILENT;

    const int rc = SHFileOperationW(&op);
    if (rc != 0 || op.fAnyOperationsAborted) {
        SANTOS_LOG_WARN("[Shell] SHFileOperationW(FO_DELETE) returned %d (aborted=%d)",
                        rc, op.fAnyOperationsAborted ? 1 : 0);
        return 0;
    }

    for (const auto& key : keysToErase) {
        savedPositions_.erase(key);
    }
    SaveLayout();
    ReloadItems();
    if (hwnd_) InvalidateRect(hwnd_, nullptr, FALSE);
    SANTOS_LOG_INFO("[Shell] Moved %zu selected item(s) to Recycle Bin", pathsToDelete.size());
    return static_cast<int>(pathsToDelete.size());
}

void DesktopShellWindow::Hide(bool saveLayout) {
    StopWindowEnforcer();
    if (!hwnd_) return;
    if (saveLayout) {
        SaveLayout();
    }
    ShowWindow(hwnd_, SW_HIDE);
    visible_.store(false);
}

void DesktopShellWindow::ActivateForInput() {
    if (!hwnd_ || !visible_.load()) return;
    // Take OS foreground away from the game so DirectInput8 / OS mouse capture releases,
    // while WM_WINDOWPOSCHANGING keeps this shell at HWND_BOTTOM.
    SetForegroundWindow(hwnd_);
    SetActiveWindow(hwnd_);
    if (monitorRect_.right > monitorRect_.left && monitorRect_.bottom > monitorRect_.top) {
        POINT curPt{};
        if (GetCursorPos(&curPt)) {
            const bool inside =
                curPt.x >= monitorRect_.left && curPt.x < monitorRect_.right &&
                curPt.y >= monitorRect_.top  && curPt.y < monitorRect_.bottom;
            if (!inside) {
                SetCursorPos((monitorRect_.left + monitorRect_.right) / 2,
                             (monitorRect_.top + monitorRect_.bottom) / 2);
            }
        }
        ClipCursor(&monitorRect_);
    }
    SANTOS_LOG_INFO("[Shell] Activated virtual desktop foreground for input handoff");
}

void DesktopShellWindow::StartWindowEnforcer() {
    StopWindowEnforcer();
    baselineWindows_ = SnapshotVisibleTopLevelWindows(hwnd_);
    enforcedWindows_.clear();
    savedBaselinePlacements_.clear();
    gActiveShellForWinEvent = this;
    winEventShowHook_ = SetWinEventHook(
        EVENT_OBJECT_SHOW, EVENT_OBJECT_SHOW,
        nullptr, &DesktopShellWindow::WinEventProc,
        0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    winEventFgHook_ = SetWinEventHook(
        EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND,
        nullptr, &DesktopShellWindow::WinEventProc,
        0, 0, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    SANTOS_LOG_INFO("[Shell] Active window enforcer started (baseline=%zu, excludedPid=%lu)",
                    baselineWindows_.size(), excludedGamePid_.load());
}

void DesktopShellWindow::StopWindowEnforcer() {
    if (winEventShowHook_) {
        UnhookWinEvent(winEventShowHook_);
        winEventShowHook_ = nullptr;
    }
    if (winEventFgHook_) {
        UnhookWinEvent(winEventFgHook_);
        winEventFgHook_ = nullptr;
    }
    if (gActiveShellForWinEvent == this) {
        gActiveShellForWinEvent = nullptr;
    }
    // Restore pre-existing windows that were pulled onto the virtual monitor back to their original monitor/bounds.
    for (const auto& [h, origWp] : savedBaselinePlacements_) {
        if (!IsWindow(h) || !IsWindowVisible(h)) continue;
        WINDOWPLACEMENT wp = origWp;
        if (wp.showCmd == SW_SHOWNORMAL) {
            wp.showCmd = SW_SHOWNOACTIVATE;
        }
        SetWindowPlacement(h, &wp);
    }
    if (!savedBaselinePlacements_.empty()) {
        SANTOS_LOG_INFO("[Shell] Restored %zu pre-existing window(s) to original monitor",
                        savedBaselinePlacements_.size());
    }
    savedBaselinePlacements_.clear();
    baselineWindows_.clear();
    enforcedWindows_.clear();
}

void CALLBACK DesktopShellWindow::WinEventProc(HWINEVENTHOOK,
                                               DWORD event,
                                               HWND hwnd,
                                               LONG idObject,
                                               LONG idChild,
                                               DWORD,
                                               DWORD) {
    if (idObject != OBJID_WINDOW || idChild != CHILDID_SELF || !hwnd) {
        return;
    }
    DesktopShellWindow* self = gActiveShellForWinEvent;
    if (self) {
        self->HandleWindowEvent(event, hwnd);
    }
}

void DesktopShellWindow::HandleWindowEvent(DWORD event, HWND hwnd) {
    if (!visible_.load() || !hwnd || hwnd == hwnd_ || !IsWindow(hwnd)) return;
    if (currentRect_.right <= currentRect_.left || currentRect_.bottom <= currentRect_.top) return;
    const bool isForeground = (event == EVENT_SYSTEM_FOREGROUND);
    const bool isBaseline = (baselineWindows_.find(hwnd) != baselineWindows_.end());
    // Background show events from pre-existing windows stay on their original monitor;
    // explicitly focusing an already-open window pulls it onto the virtual monitor.
    if (!isForeground) {
        if (isBaseline) return;
        if (enforcedWindows_.find(hwnd) != enforcedWindows_.end()) return;
    }
    if (IsIgnoredShellWindow(hwnd, hwnd_)) return;

    // Skip child windows or transient tool windows
    if (GetAncestor(hwnd, GA_ROOT) != hwnd) return;
    const LONG_PTR exStyle = GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
    if ((exStyle & WS_EX_TOOLWINDOW) != 0) return;
    const LONG_PTR style = GetWindowLongPtrW(hwnd, GWL_STYLE);
    if (GetWindow(hwnd, GW_OWNER) != nullptr && (style & WS_CAPTION) == 0) return;

    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    const DWORD excludedPid = excludedGamePid_.load();
    if (pid == 0 || pid == GetCurrentProcessId() || (excludedPid != 0 && pid == excludedPid)) {
        return;
    }

    WINDOWPLACEMENT beforeWp{};
    beforeWp.length = sizeof(WINDOWPLACEMENT);
    const bool needSaveOriginal = isBaseline && (savedBaselinePlacements_.find(hwnd) == savedBaselinePlacements_.end());
    const bool gotBeforeWp = needSaveOriginal && (GetWindowPlacement(hwnd, &beforeWp) != FALSE);

    if (MoveWindowIntoRectIfOutside(hwnd, currentRect_, false)) {
        if (gotBeforeWp) {
            savedBaselinePlacements_[hwnd] = beforeWp;
        }
        enforcedWindows_.insert(hwnd);
        wchar_t title[128] = {};
        GetWindowTextW(hwnd, title, 128);
        SANTOS_LOG_INFO("[Shell] Relocated %s window '%s' (pid=%lu) to virtual monitor",
                        isBaseline ? "focused existing" : "new",
                        WideToUtf8(title).c_str(), pid);
    }
}

void DesktopShellWindow::SaveLayout() {
    if (layoutJsonPath_.empty()) return;

    for (const auto& item : items_) {
        savedPositions_[item.key] = item.position;
    }

    nlohmann::json j;
    j["wallpaperPath"] = WideToUtf8(wallpaperPath_);
    j["desktopIconsImported"] = desktopIconsImported_;
    nlohmann::json positions = nlohmann::json::object();
    for (const auto& [key, pt] : savedPositions_) {
        positions[WideToUtf8(key)] = {{"x", pt.x}, {"y", pt.y}};
    }
    j["icons"] = std::move(positions);

    std::ofstream ofs(layoutJsonPath_, std::ios::out | std::ios::trunc);
    if (ofs.is_open()) {
        ofs << j.dump(2);
    }
}

void DesktopShellWindow::LoadLayout() {
    savedPositions_.clear();
    wallpaperPath_.clear();
    desktopIconsImported_ = false;

    if (layoutJsonPath_.empty()) return;
    std::ifstream ifs(layoutJsonPath_);
    if (!ifs.is_open()) return;

    try {
        nlohmann::json j;
        ifs >> j;
        wallpaperPath_ = Utf8ToWide(j.value("wallpaperPath", std::string{}));
        desktopIconsImported_ = j.value("desktopIconsImported", false);
        if (j.contains("icons") && j.at("icons").is_object()) {
            for (const auto& [k, v] : j.at("icons").items()) {
                POINT pt{v.value("x", 24), v.value("y", 24)};
                savedPositions_[Utf8ToWide(k)] = pt;
            }
        }
    } catch (...) {
        SANTOS_LOG_WARN("[Shell] Failed to parse layout.json; starting with default layout");
    }
}

int DesktopShellWindow::ImportWindowsDesktopIcons() {
    if (desktopFolder_.empty()) return 0;

    std::error_code ec;
    std::filesystem::create_directories(desktopFolder_, ec);

    const KNOWNFOLDERID sources[] = {FOLDERID_Desktop, FOLDERID_PublicDesktop};
    int importedCount = 0;

    for (const auto& folderId : sources) {
        PWSTR rawPath = nullptr;
        if (FAILED(SHGetKnownFolderPath(folderId, 0, nullptr, &rawPath)) || !rawPath) {
            continue;
        }
        std::filesystem::path srcDir(rawPath);
        CoTaskMemFree(rawPath);

        const bool isUserDesktop = (folderId == FOLDERID_Desktop);
        if (!std::filesystem::exists(srcDir, ec)) continue;

        for (const auto& entry : std::filesystem::directory_iterator(srcDir, ec)) {
            if (ec) {
                ec.clear();
                continue;
            }
            const auto& srcPath = entry.path();
            if (srcPath == desktopFolder_) continue;

            const std::wstring filename = srcPath.filename().wstring();
            if (filename.empty() || filename[0] == L'.') continue;
            if (ToLowerW(filename) == L"desktop.ini") continue;

            const DWORD attrs = GetFileAttributesW(srcPath.c_str());
            if (attrs != INVALID_FILE_ATTRIBUTES &&
                (attrs & (FILE_ATTRIBUTE_HIDDEN | FILE_ATTRIBUTE_SYSTEM)) != 0) {
                continue;
            }

            const std::wstring ext = ToLowerW(srcPath.extension().wstring());
            if (ext == L".lnk" || ext == L".url" || ext == L".appref-ms") {
                const auto dstPath = desktopFolder_ / filename;
                if (!std::filesystem::exists(dstPath, ec)) {
                    std::error_code copyEc;
                    if (std::filesystem::copy_file(
                            srcPath, dstPath,
                            std::filesystem::copy_options::skip_existing, copyEc)) {
                        ++importedCount;
                    }
                }
            } else if (isUserDesktop) {
                const auto lnkPath = desktopFolder_ / (filename + L".lnk");
                if (!std::filesystem::exists(lnkPath, ec)) {
                    if (CreateShortcutLnk(srcPath, lnkPath)) {
                        ++importedCount;
                    }
                }
            }
        }
    }

    SANTOS_LOG_INFO("[Shell] Imported %d desktop items from Windows Desktop", importedCount);
    return importedCount;
}

bool DesktopShellWindow::CreateRenderTarget() {
    if (renderTarget_ || !hwnd_ || !d2dFactory_) return renderTarget_ != nullptr;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const UINT32 pxW = static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left));
    const UINT32 pxH = static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top));
    const D2D1_SIZE_U size = D2D1::SizeU(pxW, pxH);

    UINT dpi = GetDpiForWindow(hwnd_);
    if (dpi == 0) dpi = 96;
    dpiScale_ = std::max(0.5f, static_cast<float>(dpi) / 96.0f);

    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(),
        static_cast<float>(dpi),
        static_cast<float>(dpi));

    const HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
        props,
        D2D1::HwndRenderTargetProperties(hwnd_, size),
        renderTarget_.GetAddressOf());
    if (SUCCEEDED(hr) && renderTarget_) {
        renderTarget_->SetDpi(static_cast<float>(dpi), static_cast<float>(dpi));
        SANTOS_LOG_INFO("[Shell] RenderTarget created %ux%u px (DPI=%u, scale=%.2f)",
                        pxW, pxH, dpi, dpiScale_);
    }
    return SUCCEEDED(hr);
}

void DesktopShellWindow::DiscardRenderTarget() {
    for (auto& item : items_) {
        item.iconBitmap.Reset();
    }
    wallpaperBitmap_.Reset();
    renderTarget_.Reset();
}

void DesktopShellWindow::LoadWallpaper() {
    wallpaperBitmap_.Reset();
    if (wallpaperPath_.empty() || !wicFactory_ || !renderTarget_) return;

    std::error_code ec;
    if (!std::filesystem::exists(wallpaperPath_, ec)) return;

    ComPtr<IWICBitmapDecoder> decoder;
    if (FAILED(wicFactory_->CreateDecoderFromFilename(
            wallpaperPath_.c_str(), nullptr, GENERIC_READ,
            WICDecodeMetadataCacheOnLoad, decoder.GetAddressOf()))) {
        return;
    }
    ComPtr<IWICBitmapFrameDecode> frame;
    if (FAILED(decoder->GetFrame(0, frame.GetAddressOf()))) return;

    ComPtr<IWICFormatConverter> converter;
    if (FAILED(wicFactory_->CreateFormatConverter(converter.GetAddressOf()))) return;

    if (FAILED(converter->Initialize(
            frame.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return;
    }
    renderTarget_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, wallpaperBitmap_.GetAddressOf());
}

ComPtr<ID2D1Bitmap> DesktopShellWindow::CreateBitmapFromIcon(HICON hIcon) {
    if (!hIcon || !wicFactory_ || !renderTarget_) return nullptr;

    ComPtr<IWICBitmap> wicBmp;
    if (FAILED(wicFactory_->CreateBitmapFromHICON(hIcon, wicBmp.GetAddressOf()))) {
        return nullptr;
    }
    ComPtr<IWICFormatConverter> converter;
    if (FAILED(wicFactory_->CreateFormatConverter(converter.GetAddressOf()))) {
        return nullptr;
    }
    if (FAILED(converter->Initialize(
            wicBmp.Get(), GUID_WICPixelFormat32bppPBGRA,
            WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
        return nullptr;
    }
    ComPtr<ID2D1Bitmap> d2dBmp;
    renderTarget_->CreateBitmapFromWicBitmap(converter.Get(), nullptr, d2dBmp.GetAddressOf());
    return d2dBmp;
}

POINT DesktopShellWindow::ClientPxToDip(int px, int py) const {
    const float scale = std::max(0.5f, dpiScale_);
    return POINT{
        static_cast<LONG>(std::lround(static_cast<float>(px) / scale)),
        static_cast<LONG>(std::lround(static_cast<float>(py) / scale))
    };
}

SIZE DesktopShellWindow::GetClientDipSize() const {
    RECT rc{};
    if (hwnd_) GetClientRect(hwnd_, &rc);
    const float scale = std::max(0.5f, dpiScale_);
    return SIZE{
        static_cast<LONG>(std::lround(static_cast<float>(std::max<LONG>(1, rc.right - rc.left)) / scale)),
        static_cast<LONG>(std::lround(static_cast<float>(std::max<LONG>(1, rc.bottom - rc.top)) / scale))
    };
}

POINT DesktopShellWindow::SnapToGrid(POINT pt) const {
    const int marginX = 24;
    const int marginY = 24;
    int col = std::max<int>(0, (static_cast<int>(pt.x) - marginX + kGridX / 2) / kGridX);
    int row = std::max<int>(0, (static_cast<int>(pt.y) - marginY + kGridY / 2) / kGridY);

    const SIZE dipSz = GetClientDipSize();
    const int maxCol = std::max(0, (static_cast<int>(dipSz.cx) - marginX - kCellW) / kGridX);
    const int maxRow = std::max(0, (static_cast<int>(dipSz.cy) - marginY - kCellH) / kGridY);
    col = std::min(col, maxCol);
    row = std::min(row, maxRow);

    return POINT{marginX + col * kGridX, marginY + row * kGridY};
}

void DesktopShellWindow::ReloadItems() {
    items_.clear();
    selectedIndices_.clear();
    dragging_ = false;
    dragIndex_ = -1;
    dragInitialPositions_.clear();
    marqueeSelecting_ = false;
    marqueeBaseSelection_.clear();

    const SIZE dipSz = GetClientDipSize();
    const int maxRows = std::max(1, (static_cast<int>(dipSz.cy) - 48) / kGridY);
    const int maxCols = std::max(1, (static_cast<int>(dipSz.cx) - 48) / kGridX);

    auto isInBounds = [&](POINT pt) -> bool {
        return pt.x >= 0 && pt.y >= 0 &&
               (pt.x + kCellW) <= dipSz.cx &&
               (pt.y + kCellH) <= dipSz.cy;
    };

    std::vector<POINT> occupied;
    occupied.reserve(savedPositions_.size() + 16);
    for (const auto& [k, pt] : savedPositions_) {
        (void)k;
        if (isInBounds(pt)) {
            occupied.push_back(pt);
        }
    }

    auto isOccupied = [&](POINT candidate) -> bool {
        for (const auto& o : occupied) {
            if (std::abs(o.x - candidate.x) < (kGridX / 2) &&
                std::abs(o.y - candidate.y) < (kGridY / 2)) {
                return true;
            }
        }
        return false;
    };

    int autoIndex = 0;
    auto nextAutoPos = [&]() -> POINT {
        const int totalCells = maxRows * maxCols;
        for (int tries = 0; tries < totalCells + 64; ++tries) {
            const int col = (autoIndex / maxRows) % std::max(1, maxCols);
            const int row = autoIndex % maxRows;
            ++autoIndex;
            const POINT candidate{24 + col * kGridX, 24 + row * kGridY};
            if (!isOccupied(candidate)) {
                occupied.push_back(candidate);
                return candidate;
            }
        }
        const POINT fallback{24, 24};
        occupied.push_back(fallback);
        return fallback;
    };

    // Always pin built-in power-off icon first to prevent OS shutdown misclicks
    DesktopIconItem powerOff{};
    powerOff.key = kPowerOffKey;
    powerOff.displayName = santos::i18n::Utf8ToWide(santos::i18n::Strings(uiLanguage_).shellPowerOffIcon);
    powerOff.isPowerOff = true;
    auto posIt = savedPositions_.find(powerOff.key);
    powerOff.position = (posIt != savedPositions_.end() && isInBounds(posIt->second))
        ? posIt->second : nextAutoPos();
    items_.push_back(std::move(powerOff));

    // Enumerate only %USERPROFILE%\SantosDesk_Desktop
    std::error_code ec;
    for (const auto& entry : std::filesystem::directory_iterator(desktopFolder_, ec)) {
        if (ec) break;
        const auto name = entry.path().filename().wstring();
        if (name.empty() || name[0] == L'.') continue;

        DesktopIconItem item{};
        item.key = name;
        item.fullPath = entry.path();
        item.displayName = entry.path().stem().wstring();
        if (entry.is_directory(ec)) {
            item.displayName = name;
        }

        auto savedIt = savedPositions_.find(item.key);
        item.position = (savedIt != savedPositions_.end() && isInBounds(savedIt->second))
            ? savedIt->second : nextAutoPos();

        SHFILEINFOW sfi{};
        if (SHGetFileInfoW(item.fullPath.c_str(), 0, &sfi, sizeof(sfi),
                           SHGFI_ICON | SHGFI_LARGEICON) && sfi.hIcon) {
            item.iconBitmap = CreateBitmapFromIcon(sfi.hIcon);
            DestroyIcon(sfi.hIcon);
        }
        items_.push_back(std::move(item));
    }
}

void DesktopShellWindow::Render() {
    if (!hwnd_ || !CreateRenderTarget()) return;

    renderTarget_->BeginDraw();
    const D2D1_SIZE_F sz = renderTarget_->GetSize();

    // Background: WIC wallpaper (aspect-fill center-crop) or sleek dark slate gradient
    if (wallpaperBitmap_) {
        const D2D1_SIZE_F bmpSz = wallpaperBitmap_->GetSize();
        D2D1_RECT_F srcRect = D2D1::RectF(0.0f, 0.0f, bmpSz.width, bmpSz.height);
        if (bmpSz.width > 0.0f && bmpSz.height > 0.0f && sz.width > 0.0f && sz.height > 0.0f) {
            const float dstAspect = sz.width / sz.height;
            const float srcAspect = bmpSz.width / bmpSz.height;
            if (srcAspect > dstAspect) {
                const float cropW = bmpSz.height * dstAspect;
                const float offsetX = (bmpSz.width - cropW) * 0.5f;
                srcRect = D2D1::RectF(offsetX, 0.0f, offsetX + cropW, bmpSz.height);
            } else {
                const float cropH = bmpSz.width / dstAspect;
                const float offsetY = (bmpSz.height - cropH) * 0.5f;
                srcRect = D2D1::RectF(0.0f, offsetY, bmpSz.width, offsetY + cropH);
            }
        }
        renderTarget_->DrawBitmap(
            wallpaperBitmap_.Get(), D2D1::RectF(0.0f, 0.0f, sz.width, sz.height),
            1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR, srcRect);
    } else {
        D2D1_GRADIENT_STOP stops[2]{};
        stops[0] = {0.0f, D2D1::ColorF(0x0F172A)};
        stops[1] = {1.0f, D2D1::ColorF(0x1E293B)};
        ComPtr<ID2D1GradientStopCollection> stopColl;
        if (SUCCEEDED(renderTarget_->CreateGradientStopCollection(stops, 2, stopColl.GetAddressOf()))) {
            ComPtr<ID2D1LinearGradientBrush> gradBrush;
            if (SUCCEEDED(renderTarget_->CreateLinearGradientBrush(
                    D2D1::LinearGradientBrushProperties(D2D1::Point2F(0, 0), D2D1::Point2F(sz.width, sz.height)),
                    stopColl.Get(), gradBrush.GetAddressOf()))) {
                renderTarget_->FillRectangle(D2D1::RectF(0, 0, sz.width, sz.height), gradBrush.Get());
            }
        } else {
            renderTarget_->Clear(D2D1::ColorF(0x0F172A));
        }
    }

    ComPtr<ID2D1SolidColorBrush> textBrush;
    ComPtr<ID2D1SolidColorBrush> shadowBrush;
    ComPtr<ID2D1SolidColorBrush> selBrush;
    ComPtr<ID2D1SolidColorBrush> selBorderBrush;
    ComPtr<ID2D1SolidColorBrush> powerBgBrush;
    ComPtr<ID2D1SolidColorBrush> powerFgBrush;
    ComPtr<ID2D1SolidColorBrush> wmBrush;

    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.96f), textBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 0.65f), shadowBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(0.22f, 0.56f, 0.98f, 0.28f), selBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(0.38f, 0.70f, 1.0f, 0.85f), selBorderBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(0.86f, 0.19f, 0.24f, 0.92f), powerBgBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.98f), powerFgBrush.GetAddressOf());
    renderTarget_->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.22f), wmBrush.GetAddressOf());

    // Render icons
    for (size_t i = 0; i < items_.size(); ++i) {
        const auto& item = items_[i];
        const float x = static_cast<float>(item.position.x);
        const float y = static_cast<float>(item.position.y);
        const D2D1_RECT_F cell = D2D1::RectF(x, y, x + kCellW, y + kCellH);

        if (selectedIndices_.find(static_cast<int>(i)) != selectedIndices_.end()) {
            const D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(cell, 8.0f, 8.0f);
            renderTarget_->FillRoundedRectangle(rr, selBrush.Get());
            renderTarget_->DrawRoundedRectangle(rr, selBorderBrush.Get(), 1.5f);
        }

        const float iconX = x + (kCellW - kIconSize) * 0.5f;
        const float iconY = y + 8.0f;

        if (item.isPowerOff) {
            // Custom vector power button glyph
            const float cx = iconX + kIconSize * 0.5f;
            const float cy = iconY + kIconSize * 0.5f;
            const D2D1_ELLIPSE outer = D2D1::Ellipse(D2D1::Point2F(cx, cy), 22.0f, 22.0f);
            renderTarget_->FillEllipse(outer, powerBgBrush.Get());

            const D2D1_ELLIPSE inner = D2D1::Ellipse(D2D1::Point2F(cx, cy), 11.0f, 11.0f);
            renderTarget_->DrawEllipse(inner, powerFgBrush.Get(), 2.8f);
            renderTarget_->DrawLine(
                D2D1::Point2F(cx, cy - 15.0f),
                D2D1::Point2F(cx, cy - 3.0f),
                powerFgBrush.Get(), 3.0f);
        } else if (item.iconBitmap) {
            renderTarget_->DrawBitmap(
                item.iconBitmap.Get(),
                D2D1::RectF(iconX, iconY, iconX + kIconSize, iconY + kIconSize));
        } else {
            const D2D1_ROUNDED_RECT box = D2D1::RoundedRect(
                D2D1::RectF(iconX, iconY, iconX + kIconSize, iconY + kIconSize), 6.0f, 6.0f);
            renderTarget_->FillRoundedRectangle(box, selBrush.Get());
            renderTarget_->DrawRoundedRectangle(box, selBorderBrush.Get(), 1.0f);
        }

        if (labelFormat_) {
            const D2D1_RECT_F textShadowRc = D2D1::RectF(x + 3.0f, y + 61.0f, x + kCellW - 1.0f, y + kCellH + 2.0f);
            const D2D1_RECT_F textRc = D2D1::RectF(x + 2.0f, y + 60.0f, x + kCellW - 2.0f, y + kCellH);
            renderTarget_->DrawText(item.displayName.c_str(),
                                    static_cast<UINT32>(item.displayName.size()),
                                    labelFormat_.Get(), textShadowRc, shadowBrush.Get());
            renderTarget_->DrawText(item.displayName.c_str(),
                                    static_cast<UINT32>(item.displayName.size()),
                                    labelFormat_.Get(), textRc, textBrush.Get());
        }
    }

    // Rubberband marquee selection rectangle
    if (marqueeSelecting_) {
        const float left   = static_cast<float>(std::min(marqueeStartDip_.x, marqueeCurrentDip_.x));
        const float top    = static_cast<float>(std::min(marqueeStartDip_.y, marqueeCurrentDip_.y));
        const float right  = static_cast<float>(std::max(marqueeStartDip_.x, marqueeCurrentDip_.x));
        const float bottom = static_cast<float>(std::max(marqueeStartDip_.y, marqueeCurrentDip_.y));
        const D2D1_RECT_F marq = D2D1::RectF(left, top, right, bottom);
        renderTarget_->FillRectangle(marq, selBrush.Get());
        renderTarget_->DrawRectangle(marq, selBorderBrush.Get(), 1.2f);
    }

    // Subtle bottom-right watermark
    if (watermarkFormat_) {
        const std::wstring wm = santos::i18n::Utf8ToWide(santos::i18n::Strings(uiLanguage_).shellWatermark);
        renderTarget_->DrawText(
            wm.c_str(), static_cast<UINT32>(wm.size()), watermarkFormat_.Get(),
            D2D1::RectF(sz.width - 480.0f, sz.height - 44.0f, sz.width - 20.0f, sz.height - 14.0f),
            wmBrush.Get());
    }

    const HRESULT hr = renderTarget_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        DiscardRenderTarget();
    }
}

int DesktopShellWindow::HitTestItem(int x, int y) const {
    for (int i = static_cast<int>(items_.size()) - 1; i >= 0; --i) {
        const auto& p = items_[i].position;
        if (x >= p.x && x <= p.x + kCellW && y >= p.y && y <= p.y + kCellH) {
            return i;
        }
    }
    return -1;
}

void DesktopShellWindow::LaunchAndPlaceOnMonitor(const std::wstring& file,
                                                 const std::wstring& params,
                                                 const std::wstring& verb) {
    const bool relocate =
        visible_.load() &&
        currentRect_.right > currentRect_.left &&
        currentRect_.bottom > currentRect_.top;

    std::unordered_set<HWND> beforeWindows;
    if (relocate) {
        beforeWindows = SnapshotVisibleTopLevelWindows(hwnd_);
    }

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = verb.empty() ? L"open" : verb.c_str();
    sei.lpFile = file.c_str();
    sei.lpParameters = params.empty() ? nullptr : params.c_str();
    sei.nShow = SW_SHOWNORMAL;

    if (!ShellExecuteExW(&sei)) {
        SANTOS_LOG_WARN("[Shell] ShellExecuteExW failed for %s (err=%lu)",
                        WideToUtf8(file).c_str(), GetLastError());
        return;
    }

    DWORD launchedPid = 0;
    if (sei.hProcess) {
        launchedPid = GetProcessId(sei.hProcess);
        CloseHandle(sei.hProcess);
    }

    if (relocate) {
        ScheduleMoveNewWindowToRect(std::move(beforeWindows), launchedPid, currentRect_, hwnd_);
    }
}

void DesktopShellWindow::OpenDesktopFolder() {
    if (desktopFolder_.empty()) return;
    const std::wstring params = L"/n,\"" + desktopFolder_.wstring() + L"\"";
    LaunchAndPlaceOnMonitor(L"explorer.exe", params, L"open");
}

void DesktopShellWindow::LaunchItem(const DesktopIconItem& item) {
    if (item.isPowerOff) {
        SANTOS_LOG_INFO("[Shell] Power Off icon triggered -> returning to game");
        if (onPowerOff_) {
            onPowerOff_();
        }
        return;
    }

    LaunchAndPlaceOnMonitor(item.fullPath.wstring(), L"", L"open");
}

LRESULT CALLBACK DesktopShellWindow::StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    DesktopShellWindow* self = nullptr;
    if (msg == WM_NCCREATE) {
        const auto* cs = reinterpret_cast<const CREATESTRUCTW*>(lParam);
        self = static_cast<DesktopShellWindow*>(cs->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
    } else {
        self = reinterpret_cast<DesktopShellWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    }

    if (self) {
        return self->WndProc(hwnd, msg, wParam, lParam);
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

LRESULT DesktopShellWindow::WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_WINDOWPOSCHANGING: {
            // Keep isolated desktop shell strictly at the bottom of Z-order
            auto* wp = reinterpret_cast<WINDOWPOS*>(lParam);
            if (wp) {
                wp->hwndInsertAfter = HWND_BOTTOM;
            }
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            BeginPaint(hwnd, &ps);
            Render();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_SIZE:
            if (renderTarget_) {
                renderTarget_->Resize(D2D1::SizeU(LOWORD(lParam), HIWORD(lParam)));
            }
            return 0;
        case WM_DPICHANGED: {
            const UINT newDpi = HIWORD(wParam);
            if (newDpi > 0) {
                dpiScale_ = std::max(0.5f, static_cast<float>(newDpi) / 96.0f);
                if (renderTarget_) {
                    renderTarget_->SetDpi(static_cast<float>(newDpi), static_cast<float>(newDpi));
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDOWN: {
            // Do not call SetForegroundWindow() on HWND_BOTTOM shell:
            // stealing foreground releases the game's ClipCursor and surfaces Shell_SecondaryTrayWnd.
            const POINT dip = ClientPxToDip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            const int hit = HitTestItem(dip.x, dip.y);

            if (hit >= 0) {
                if (ctrlDown) {
                    if (selectedIndices_.count(hit) > 0) {
                        selectedIndices_.erase(hit);
                    } else {
                        selectedIndices_.insert(hit);
                    }
                } else if (selectedIndices_.count(hit) == 0) {
                    selectedIndices_.clear();
                    selectedIndices_.insert(hit);
                }

                if (selectedIndices_.count(hit) > 0) {
                    dragIndex_ = hit;
                    dragging_ = true;
                    dragStartPt_ = dip;
                    dragInitialPositions_.clear();
                    dragInitialPositions_.reserve(selectedIndices_.size());
                    for (int idx : selectedIndices_) {
                        if (idx >= 0 && idx < static_cast<int>(items_.size())) {
                            dragInitialPositions_.emplace_back(idx, items_[static_cast<size_t>(idx)].position);
                        }
                    }
                    SetCapture(hwnd);
                }
            } else {
                if (!ctrlDown) {
                    selectedIndices_.clear();
                }
                marqueeSelecting_ = true;
                marqueeStartDip_ = dip;
                marqueeCurrentDip_ = dip;
                marqueeBaseSelection_ = selectedIndices_;
                SetCapture(hwnd);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            const POINT dip = ClientPxToDip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            if (dragging_) {
                const int dx = dip.x - dragStartPt_.x;
                const int dy = dip.y - dragStartPt_.y;
                for (const auto& [idx, startPos] : dragInitialPositions_) {
                    if (idx >= 0 && idx < static_cast<int>(items_.size())) {
                        items_[static_cast<size_t>(idx)].position = {startPos.x + dx, startPos.y + dy};
                    }
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (marqueeSelecting_) {
                marqueeCurrentDip_ = dip;
                const int ml = std::min(marqueeStartDip_.x, marqueeCurrentDip_.x);
                const int mt = std::min(marqueeStartDip_.y, marqueeCurrentDip_.y);
                const int mr = std::max(marqueeStartDip_.x, marqueeCurrentDip_.x);
                const int mb = std::max(marqueeStartDip_.y, marqueeCurrentDip_.y);

                selectedIndices_ = marqueeBaseSelection_;
                for (size_t i = 0; i < items_.size(); ++i) {
                    const auto& p = items_[i].position;
                    const bool overlaps =
                        (p.x < mr) && (p.x + kCellW > ml) &&
                        (p.y < mb) && (p.y + kCellH > mt);
                    if (overlaps) {
                        selectedIndices_.insert(static_cast<int>(i));
                    }
                }
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            const POINT dip = ClientPxToDip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            const bool ctrlDown = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
            if (dragging_) {
                ReleaseCapture();
                const int dx = std::abs(dip.x - dragStartPt_.x);
                const int dy = std::abs(dip.y - dragStartPt_.y);
                if (dx > 6 || dy > 6) {
                    for (const auto& [idx, startPos] : dragInitialPositions_) {
                        (void)startPos;
                        if (idx >= 0 && idx < static_cast<int>(items_.size())) {
                            auto& item = items_[static_cast<size_t>(idx)];
                            item.position = SnapToGrid(item.position);
                        }
                    }
                    SaveLayout();
                } else if (!ctrlDown && selectedIndices_.size() > 1 && dragIndex_ >= 0) {
                    selectedIndices_.clear();
                    selectedIndices_.insert(dragIndex_);
                }
                dragging_ = false;
                dragIndex_ = -1;
                dragInitialPositions_.clear();
                InvalidateRect(hwnd, nullptr, FALSE);
            } else if (marqueeSelecting_) {
                ReleaseCapture();
                marqueeSelecting_ = false;
                marqueeBaseSelection_.clear();
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            dragging_ = false;
            dragIndex_ = -1;
            dragInitialPositions_.clear();
            marqueeSelecting_ = false;
            marqueeBaseSelection_.clear();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDBLCLK: {
            const POINT dip = ClientPxToDip(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
            const int hit = HitTestItem(dip.x, dip.y);
            if (hit >= 0) {
                LaunchItem(items_[static_cast<size_t>(hit)]);
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                if (!selectedIndices_.empty()) {
                    selectedIndices_.clear();
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }
            if (wParam == VK_DELETE) {
                DeleteSelectedItems();
                return 0;
            }
            if (wParam == 'A' && ((GetKeyState(VK_CONTROL) & 0x8000) != 0)) {
                selectedIndices_.clear();
                for (size_t i = 0; i < items_.size(); ++i) {
                    selectedIndices_.insert(static_cast<int>(i));
                }
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        case WM_RBUTTONUP: {
            const POINT clientPx{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const POINT dip = ClientPxToDip(clientPx.x, clientPx.y);
            const int hit = HitTestItem(dip.x, dip.y);
            if (hit >= 0 && selectedIndices_.count(hit) == 0) {
                selectedIndices_.clear();
                selectedIndices_.insert(hit);
                InvalidateRect(hwnd, nullptr, FALSE);
            }

            int deletableCount = 0;
            for (int idx : selectedIndices_) {
                if (idx >= 0 && idx < static_cast<int>(items_.size()) &&
                    !items_[static_cast<size_t>(idx)].isPowerOff) {
                    ++deletableCount;
                }
            }

            POINT pt = clientPx;
            ClientToScreen(hwnd, &pt);
            HMENU menu = CreatePopupMenu();
            if (menu) {
                const auto& tr = santos::i18n::Strings(uiLanguage_);
                AppendMenuW(menu, MF_STRING, 1, santos::i18n::Utf8ToWide(tr.shellMenuPowerOff).c_str());
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                if (deletableCount > 0) {
                    const std::wstring delBase = santos::i18n::Utf8ToWide(tr.shellMenuDelete);
                    const std::wstring delLabel = (deletableCount > 1)
                        ? (delBase + L" (" + std::to_wstring(deletableCount) + L")")
                        : delBase;
                    AppendMenuW(menu, MF_STRING, 5, delLabel.c_str());
                    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                }
                AppendMenuW(menu, MF_STRING, 2, santos::i18n::Utf8ToWide(tr.shellMenuOpenFolder).c_str());
                AppendMenuW(menu, MF_STRING, 6, santos::i18n::Utf8ToWide(tr.shellMenuChangeWallpaper).c_str());
                if (!wallpaperPath_.empty()) {
                    AppendMenuW(menu, MF_STRING, 7, santos::i18n::Utf8ToWide(tr.shellMenuResetWallpaper).c_str());
                }
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 3, santos::i18n::Utf8ToWide(tr.shellMenuImportIcons).c_str());
                AppendMenuW(menu, MF_STRING, 4, santos::i18n::Utf8ToWide(tr.shellMenuRefreshIcons).c_str());
                SetForegroundWindow(hwnd);
                const UINT cmd = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
                PostMessageW(hwnd, WM_NULL, 0, 0);
                DestroyMenu(menu);
                if (cmd == 1) {
                    if (onPowerOff_) onPowerOff_();
                } else if (cmd == 2) {
                    OpenDesktopFolder();
                } else if (cmd == 3) {
                    ImportWindowsDesktopIcons();
                    ReloadItems();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (cmd == 4) {
                    ReloadItems();
                    InvalidateRect(hwnd, nullptr, FALSE);
                } else if (cmd == 5) {
                    DeleteSelectedItems();
                } else if (cmd == 6) {
                    ChooseWallpaperDialog();
                } else if (cmd == 7) {
                    SetWallpaperPath(L"", true);
                }
            }
            return 0;
        }
        case kMsgReloadDesktop:
            ReloadItems();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

void DesktopShellWindow::StartFolderWatcher() {
    if (watcherRunning_.exchange(true)) return;
    ResetEvent(watcherStopEvent_);
    watcherThread_ = std::thread(&DesktopShellWindow::WatcherThreadMain, this);
}

void DesktopShellWindow::StopFolderWatcher() {
    if (!watcherRunning_.exchange(false)) return;
    if (watcherStopEvent_) SetEvent(watcherStopEvent_);
    if (watcherThread_.joinable()) watcherThread_.join();
}

void DesktopShellWindow::WatcherThreadMain() {
    HANDLE dirHandle = CreateFileW(
        desktopFolder_.c_str(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr);
    if (dirHandle == INVALID_HANDLE_VALUE) {
        return;
    }

    HANDLE ioEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    alignas(DWORD) BYTE buffer[4096];

    while (watcherRunning_.load()) {
        OVERLAPPED ov{};
        ov.hEvent = ioEvent;
        ResetEvent(ioEvent);

        DWORD bytesReturned = 0;
        const BOOL started = ReadDirectoryChangesW(
            dirHandle, buffer, sizeof(buffer), FALSE,
            FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
            &bytesReturned, &ov, nullptr);
        if (!started) break;

        HANDLE waits[2] = {watcherStopEvent_, ioEvent};
        const DWORD res = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
        if (res == WAIT_OBJECT_0) {
            CancelIo(dirHandle);
            break;
        }
        if (res == WAIT_OBJECT_0 + 1) {
            if (hwnd_ && visible_.load()) {
                PostMessageW(hwnd_, kMsgReloadDesktop, 0, 0);
            }
        }
    }

    if (ioEvent) CloseHandle(ioEvent);
    CloseHandle(dirHandle);
}

} // namespace santos::daemon

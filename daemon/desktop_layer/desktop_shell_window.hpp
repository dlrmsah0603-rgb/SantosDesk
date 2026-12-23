#pragma once

#include "santos/i18n.hpp"

#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wincodec.h>
#include <wrl/client.h>

#include <atomic>
#include <filesystem>
#include <functional>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace santos::daemon {

// Dedicated HWND_BOTTOM desktop shell bound strictly to %USERPROFILE%\SantosDesk_Desktop.
// Never reads or modifies the user's real Windows Desktop folder.
class DesktopShellWindow {
public:
    using PowerOffCallback         = std::function<void()>;
    using WallpaperChangedCallback = std::function<void(const std::wstring& newPath)>;

    DesktopShellWindow();
    ~DesktopShellWindow();

    DesktopShellWindow(const DesktopShellWindow&) = delete;
    DesktopShellWindow& operator=(const DesktopShellWindow&) = delete;

    bool Initialize(PowerOffCallback onPowerOff,
                    WallpaperChangedCallback onWallpaperChanged = nullptr);
    void Shutdown();

    bool ShowOnRect(const RECT& desktopRect);
    void Hide(bool saveLayout = true);
    bool IsVisible() const noexcept { return visible_.load(); }

    void SetCoverTaskbar(bool cover);
    bool GetCoverTaskbar() const noexcept { return coverTaskbar_; }
    void SetLanguage(santos::i18n::UiLanguage lang);
    santos::i18n::UiLanguage GetLanguage() const noexcept { return uiLanguage_; }
    void SetExcludedProcessId(DWORD pid) noexcept { excludedGamePid_.store(pid); }
    void ActivateForInput();

    void SetWallpaperPath(const std::wstring& path, bool notifyCallback = false);
    const std::wstring& GetWallpaperPath() const noexcept { return wallpaperPath_; }
    bool ChooseWallpaperDialog();

    int  DeleteSelectedItems();
    void SaveLayout();
    void LoadLayout();
    void OpenDesktopFolder();
    int  ImportWindowsDesktopIcons();
    const std::filesystem::path& GetDesktopFolder() const noexcept { return desktopFolder_; }

private:
    struct DesktopIconItem {
        std::wstring key;               // unique filename or "__POWER_OFF__"
        std::wstring displayName;
        std::filesystem::path fullPath;
        bool         isPowerOff = false;
        POINT        position   = {24, 24};
        Microsoft::WRL::ComPtr<ID2D1Bitmap> iconBitmap;
    };

    static LRESULT CALLBACK StaticWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    bool CreateRenderTarget();
    void DiscardRenderTarget();
    void Render();
    void ReloadItems();
    void LoadWallpaper();
    Microsoft::WRL::ComPtr<ID2D1Bitmap> CreateBitmapFromIcon(HICON hIcon);
    int  HitTestItem(int x, int y) const;
    void LaunchItem(const DesktopIconItem& item);
    void LaunchAndPlaceOnMonitor(const std::wstring& file,
                                 const std::wstring& params,
                                 const std::wstring& verb);
    POINT SnapToGrid(POINT pt) const;
    POINT ClientPxToDip(int px, int py) const;
    SIZE  GetClientDipSize() const;
    static RECT ResolveBoundsForPolicy(const RECT& monitorRect, bool coverTaskbar);

    void StartFolderWatcher();
    void StopFolderWatcher();
    void WatcherThreadMain();

    void StartWindowEnforcer();
    void StopWindowEnforcer();
    static void CALLBACK WinEventProc(HWINEVENTHOOK hWinEventHook, DWORD event, HWND hwnd,
                                      LONG idObject, LONG idChild, DWORD idEventThread, DWORD dwmsEventTime);
    void HandleWindowEvent(DWORD event, HWND hwnd);

    static constexpr UINT kMsgReloadDesktop = WM_APP + 1;
    static constexpr int  kGridX            = 104;
    static constexpr int  kGridY            = 108;
    static constexpr int  kIconSize         = 48;
    static constexpr int  kCellW            = 92;
    static constexpr int  kCellH            = 96;

    HWND                     hwnd_          = nullptr;
    std::atomic<bool>        visible_{false};
    RECT                     monitorRect_   = {};
    RECT                     currentRect_   = {};
    bool                     coverTaskbar_  = true;
    santos::i18n::UiLanguage uiLanguage_    = santos::i18n::DetectSystemLanguage();
    float                    dpiScale_      = 1.0f;
    bool                     desktopIconsImported_ = false;
    PowerOffCallback         onPowerOff_;
    WallpaperChangedCallback onWallpaperChanged_;

    std::filesystem::path desktopFolder_;
    std::filesystem::path layoutJsonPath_;
    std::wstring          wallpaperPath_;

    std::unordered_map<std::wstring, POINT> savedPositions_;
    std::vector<DesktopIconItem>            items_;
    std::unordered_set<int>                 selectedIndices_;
    int                                     dragIndex_ = -1;
    bool                                    dragging_  = false;
    POINT                                   dragStartPt_ = {};
    std::vector<std::pair<int, POINT>>      dragInitialPositions_;
    bool                                    marqueeSelecting_ = false;
    POINT                                   marqueeStartDip_  = {};
    POINT                                   marqueeCurrentDip_ = {};
    std::unordered_set<int>                 marqueeBaseSelection_;

    Microsoft::WRL::ComPtr<ID2D1Factory>          d2dFactory_;
    Microsoft::WRL::ComPtr<IDWriteFactory>        dwriteFactory_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>     labelFormat_;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>     watermarkFormat_;
    Microsoft::WRL::ComPtr<IWICImagingFactory>    wicFactory_;
    Microsoft::WRL::ComPtr<ID2D1HwndRenderTarget> renderTarget_;
    Microsoft::WRL::ComPtr<ID2D1Bitmap>           wallpaperBitmap_;

    std::atomic<bool> watcherRunning_{false};
    HANDLE            watcherStopEvent_ = nullptr;
    std::thread       watcherThread_;

    std::atomic<DWORD>       excludedGamePid_{0};
    HWINEVENTHOOK            winEventShowHook_ = nullptr;
    HWINEVENTHOOK            winEventFgHook_   = nullptr;
    std::unordered_set<HWND> baselineWindows_;
    std::unordered_set<HWND> enforcedWindows_;
    std::unordered_map<HWND, WINDOWPLACEMENT> savedBaselinePlacements_;
};

} // namespace santos::daemon

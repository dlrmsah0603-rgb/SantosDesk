#pragma once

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
#include <vector>

namespace santos::daemon {

// Dedicated HWND_BOTTOM desktop shell bound strictly to %USERPROFILE%\SantosDesk_Desktop.
// Never reads or modifies the user's real Windows Desktop folder.
class DesktopShellWindow {
public:
    using PowerOffCallback = std::function<void()>;

    DesktopShellWindow();
    ~DesktopShellWindow();

    DesktopShellWindow(const DesktopShellWindow&) = delete;
    DesktopShellWindow& operator=(const DesktopShellWindow&) = delete;

    bool Initialize(PowerOffCallback onPowerOff);
    void Shutdown();

    bool ShowOnRect(const RECT& desktopRect);
    void Hide(bool saveLayout = true);
    bool IsVisible() const noexcept { return visible_.load(); }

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

    void StartFolderWatcher();
    void StopFolderWatcher();
    void WatcherThreadMain();

    static constexpr UINT kMsgReloadDesktop = WM_APP + 1;
    static constexpr int  kGridX            = 104;
    static constexpr int  kGridY            = 108;
    static constexpr int  kIconSize         = 48;
    static constexpr int  kCellW            = 92;
    static constexpr int  kCellH            = 96;

    HWND             hwnd_          = nullptr;
    std::atomic<bool> visible_{false};
    RECT             currentRect_   = {};
    float            dpiScale_      = 1.0f;
    bool             desktopIconsImported_ = false;
    PowerOffCallback onPowerOff_;

    std::filesystem::path desktopFolder_;
    std::filesystem::path layoutJsonPath_;
    std::wstring          wallpaperPath_;

    std::unordered_map<std::wstring, POINT> savedPositions_;
    std::vector<DesktopIconItem>            items_;
    int   selectedIndex_ = -1;
    int   dragIndex_     = -1;
    bool  dragging_      = false;
    POINT dragOffset_    = {};
    POINT dragStartPt_   = {};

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
};

} // namespace santos::daemon

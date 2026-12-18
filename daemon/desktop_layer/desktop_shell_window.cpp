#include "desktop_layer/desktop_shell_window.hpp"
#include "santos/logger.hpp"

#include <nlohmann/json.hpp>
#include <shellapi.h>
#include <shlobj.h>
#include <windowsx.h>

#include <algorithm>
#include <fstream>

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

bool DesktopShellWindow::Initialize(PowerOffCallback onPowerOff) {
    onPowerOff_ = std::move(onPowerOff);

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
        WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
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
    StartFolderWatcher();
    SANTOS_LOG_INFO("[Shell] Initialized isolated desktop folder: %s",
                    WideToUtf8(desktopFolder_.wstring()).c_str());
    return true;
}

void DesktopShellWindow::Shutdown() {
    StopFolderWatcher();
    if (hwnd_) {
        SaveLayout();
        DiscardRenderTarget();
        DestroyWindow(hwnd_);
        hwnd_ = nullptr;
    }
    visible_.store(false);
    items_.clear();
}

bool DesktopShellWindow::ShowOnRect(const RECT& desktopRect) {
    if (!hwnd_) return false;
    currentRect_ = desktopRect;
    const int w = std::max<int>(320, desktopRect.right - desktopRect.left);
    const int h = std::max<int>(240, desktopRect.bottom - desktopRect.top);

    SetWindowPos(hwnd_, HWND_BOTTOM, desktopRect.left, desktopRect.top, w, h,
                 SWP_NOACTIVATE | SWP_SHOWWINDOW);
    visible_.store(true);

    DiscardRenderTarget();
    CreateRenderTarget();
    LoadWallpaper();
    ReloadItems();
    InvalidateRect(hwnd_, nullptr, FALSE);
    SANTOS_LOG_INFO("[Shell] Displayed at (%ld,%ld) %dx%d [HWND_BOTTOM]",
                    desktopRect.left, desktopRect.top, w, h);
    return true;
}

void DesktopShellWindow::Hide() {
    if (!hwnd_) return;
    SaveLayout();
    ShowWindow(hwnd_, SW_HIDE);
    visible_.store(false);
}

void DesktopShellWindow::SaveLayout() {
    if (layoutJsonPath_.empty()) return;

    for (const auto& item : items_) {
        savedPositions_[item.key] = item.position;
    }

    nlohmann::json j;
    j["wallpaperPath"] = WideToUtf8(wallpaperPath_);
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

    if (layoutJsonPath_.empty()) return;
    std::ifstream ifs(layoutJsonPath_);
    if (!ifs.is_open()) return;

    try {
        nlohmann::json j;
        ifs >> j;
        wallpaperPath_ = Utf8ToWide(j.value("wallpaperPath", std::string{}));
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

bool DesktopShellWindow::CreateRenderTarget() {
    if (renderTarget_ || !hwnd_ || !d2dFactory_) return renderTarget_ != nullptr;

    RECT rc{};
    GetClientRect(hwnd_, &rc);
    const D2D1_SIZE_U size = D2D1::SizeU(
        static_cast<UINT32>(std::max<LONG>(1, rc.right - rc.left)),
        static_cast<UINT32>(std::max<LONG>(1, rc.bottom - rc.top)));

    const HRESULT hr = d2dFactory_->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(),
        D2D1::HwndRenderTargetProperties(hwnd_, size),
        renderTarget_.GetAddressOf());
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

POINT DesktopShellWindow::SnapToGrid(POINT pt) const {
    const int marginX = 24;
    const int marginY = 24;
    int col = std::max<int>(0, (static_cast<int>(pt.x) - marginX + kGridX / 2) / kGridX);
    int row = std::max<int>(0, (static_cast<int>(pt.y) - marginY + kGridY / 2) / kGridY);

    RECT rc{};
    if (hwnd_) GetClientRect(hwnd_, &rc);
    const int maxCol = std::max(0, (static_cast<int>(rc.right) - marginX - kCellW) / kGridX);
    const int maxRow = std::max(0, (static_cast<int>(rc.bottom) - marginY - kCellH) / kGridY);
    col = std::min(col, maxCol);
    row = std::min(row, maxRow);

    return POINT{marginX + col * kGridX, marginY + row * kGridY};
}

void DesktopShellWindow::ReloadItems() {
    items_.clear();
    selectedIndex_ = -1;

    RECT rc{};
    if (hwnd_) GetClientRect(hwnd_, &rc);
    const int maxRows = std::max(1, (static_cast<int>(rc.bottom) - 48) / kGridY);

    int autoIndex = 0;
    auto nextAutoPos = [&]() -> POINT {
        const int col = autoIndex / maxRows;
        const int row = autoIndex % maxRows;
        ++autoIndex;
        return POINT{24 + col * kGridX, 24 + row * kGridY};
    };

    // Always pin built-in "⏻ PC 끄기 (게임 복귀)" icon first to prevent OS shutdown misclicks
    DesktopIconItem powerOff{};
    powerOff.key = kPowerOffKey;
    powerOff.displayName = L"⏻ PC 끄기\n(게임 복귀)";
    powerOff.isPowerOff = true;
    auto posIt = savedPositions_.find(powerOff.key);
    powerOff.position = (posIt != savedPositions_.end()) ? posIt->second : nextAutoPos();
    if (posIt != savedPositions_.end()) ++autoIndex;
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
        item.position = (savedIt != savedPositions_.end()) ? savedIt->second : nextAutoPos();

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

    // Background: WIC wallpaper or sleek dark slate gradient
    if (wallpaperBitmap_) {
        renderTarget_->DrawBitmap(
            wallpaperBitmap_.Get(), D2D1::RectF(0, 0, sz.width, sz.height),
            1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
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

        if (static_cast<int>(i) == selectedIndex_) {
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

    // Subtle bottom-right watermark
    if (watermarkFormat_) {
        const wchar_t wm[] = L"SantosDesk  •  Isolated Virtual Desktop";
        renderTarget_->DrawText(
            wm, static_cast<UINT32>(wcslen(wm)), watermarkFormat_.Get(),
            D2D1::RectF(sz.width - 420.0f, sz.height - 44.0f, sz.width - 20.0f, sz.height - 14.0f),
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

void DesktopShellWindow::LaunchItem(const DesktopIconItem& item) {
    if (item.isPowerOff) {
        SANTOS_LOG_INFO("[Shell] Power Off icon triggered -> returning to game");
        if (onPowerOff_) {
            onPowerOff_();
        }
        return;
    }

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = item.fullPath.c_str();
    sei.nShow = SW_SHOWNORMAL;
    if (!ShellExecuteExW(&sei)) {
        SANTOS_LOG_WARN("[Shell] ShellExecuteExW failed for %s (err=%lu)",
                        WideToUtf8(item.fullPath.wstring()).c_str(), GetLastError());
    }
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
        case WM_LBUTTONDOWN: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const int hit = HitTestItem(x, y);
            selectedIndex_ = hit;
            if (hit >= 0) {
                dragIndex_ = hit;
                dragging_ = true;
                dragStartPt_ = {x, y};
                dragOffset_ = {x - items_[hit].position.x, y - items_[hit].position.y};
                SetCapture(hwnd);
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOUSEMOVE: {
            if (dragging_ && dragIndex_ >= 0 && dragIndex_ < static_cast<int>(items_.size())) {
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                items_[dragIndex_].position = {x - dragOffset_.x, y - dragOffset_.y};
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP: {
            if (dragging_ && dragIndex_ >= 0 && dragIndex_ < static_cast<int>(items_.size())) {
                ReleaseCapture();
                const int x = GET_X_LPARAM(lParam);
                const int y = GET_Y_LPARAM(lParam);
                const int dx = std::abs(x - dragStartPt_.x);
                const int dy = std::abs(y - dragStartPt_.y);
                if (dx > 6 || dy > 6) {
                    items_[dragIndex_].position = SnapToGrid(items_[dragIndex_].position);
                    SaveLayout();
                }
                dragging_ = false;
                dragIndex_ = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            const int x = GET_X_LPARAM(lParam);
            const int y = GET_Y_LPARAM(lParam);
            const int hit = HitTestItem(x, y);
            if (hit >= 0) {
                LaunchItem(items_[hit]);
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

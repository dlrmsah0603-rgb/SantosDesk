#include "vdd/monitor_enumerator.hpp"
#include "santos/logger.hpp"

#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace santos::daemon {

namespace {

using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);

float QueryMonitorDpiScale(HMONITOR hMon) {
    static GetDpiForMonitorFn fn = []() -> GetDpiForMonitorFn {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        if (!shcore) return nullptr;
        return reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
    }();

    if (fn && hMon) {
        UINT dpiX = 96;
        UINT dpiY = 96;
        // MDT_EFFECTIVE_DPI == 0
        if (SUCCEEDED(fn(hMon, 0, &dpiX, &dpiY)) && dpiX > 0) {
            return static_cast<float>(dpiX) / 96.0f;
        }
    }
    const UINT sysDpi = GetDpiForSystem();
    return sysDpi > 0 ? static_cast<float>(sysDpi) / 96.0f : 1.0f;
}

std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                         nullptr, 0, nullptr, nullptr);
    if (size <= 0) return {};
    std::string out(static_cast<size_t>(size), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                        out.data(), size, nullptr, nullptr);
    return out;
}

bool LooksVirtualMonitorName(const std::wstring& deviceName) {
    DISPLAY_DEVICEW dd{};
    dd.cb = sizeof(dd);
    if (EnumDisplayDevicesW(deviceName.c_str(), 0, &dd, 0)) {
        std::wstring s = dd.DeviceString;
        std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
            return static_cast<wchar_t>(towlower(ch));
        });
        if (s.find(L"virtual") != std::wstring::npos ||
            s.find(L"mtt") != std::wstring::npos ||
            s.find(L"vdd") != std::wstring::npos ||
            s.find(L"idd") != std::wstring::npos) {
            return true;
        }
    }
    // Also inspect adapter description for the GDI device name
    DISPLAY_DEVICEW adapter{};
    adapter.cb = sizeof(adapter);
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &adapter, 0); ++i) {
        if (deviceName == adapter.DeviceName) {
            std::wstring s = adapter.DeviceString;
            std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
                return static_cast<wchar_t>(towlower(ch));
            });
            if (s.find(L"virtual") != std::wstring::npos ||
                s.find(L"mtt") != std::wstring::npos ||
                s.find(L"vdd") != std::wstring::npos ||
                s.find(L"idd") != std::wstring::npos) {
                return true;
            }
            break;
        }
    }
    return false;
}

} // namespace

std::vector<DisplayTargetInfo> MonitorEnumerator::EnumerateOutputs() {
    std::vector<DisplayTargetInfo> list;

    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        SANTOS_LOG_ERR("[Monitor] CreateDXGIFactory1 failed");
        return list;
    }

    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        DXGI_ADAPTER_DESC1 ad{};
        adapter->GetDesc1(&ad);

        ComPtr<IDXGIOutput> output;
        for (UINT o = 0; adapter->EnumOutputs(o, &output) != DXGI_ERROR_NOT_FOUND; ++o) {
            DXGI_OUTPUT_DESC od{};
            if (SUCCEEDED(output->GetDesc(&od)) && od.AttachedToDesktop) {
                DisplayTargetInfo info{};
                info.adapterLuid = ad.AdapterLuid;
                info.outputIndex = o;
                info.desktopRect = od.DesktopCoordinates;
                info.dpiScale = QueryMonitorDpiScale(od.Monitor);
                info.isVirtual = LooksVirtualMonitorName(od.DeviceName);
                info.monitorName = WideToUtf8(od.DeviceName);

                MONITORINFO mi{};
                mi.cbSize = sizeof(mi);
                const bool isPrimary =
                    GetMonitorInfoW(od.Monitor, &mi) && ((mi.dwFlags & MONITORINFOF_PRIMARY) != 0);
                info.isFallback = !info.isVirtual && isPrimary;

                list.push_back(std::move(info));
            }
            output.Reset();
        }
        adapter.Reset();
    }

    return list;
}

bool MonitorEnumerator::ResolveTargetDisplay(bool preferVirtual,
                                             bool allowFallback,
                                             bool requireVirtual,
                                             DisplayTargetInfo& outTarget,
                                             std::string& outError,
                                             const std::string& preferredMonitorName) {
    const auto outputs = EnumerateOutputs();
    if (outputs.empty()) {
        outError = "No desktop-attached DXGI outputs found.";
        return false;
    }

    // 0) Explicitly chosen monitor from Daemon UI
    if (!preferredMonitorName.empty()) {
        for (const auto& o : outputs) {
            if (o.monitorName == preferredMonitorName) {
                if (requireVirtual && !o.isVirtual) {
                    outError = "Selected monitor (" + preferredMonitorName + ") is not a virtual display while requireVirtualDisplay is enabled.";
                    return false;
                }
                outTarget = o;
                SANTOS_LOG_INFO("[Monitor] Selected user-preferred monitor: %s (virtual=%d)",
                                o.monitorName.c_str(), o.isVirtual ? 1 : 0);
                return true;
            }
        }
        SANTOS_LOG_WARN("[Monitor] Preferred monitor '%s' not found; falling back to auto selection.",
                        preferredMonitorName.c_str());
    }

    // 1) Virtual monitor
    if (preferVirtual || requireVirtual) {
        for (const auto& o : outputs) {
            if (o.isVirtual) {
                outTarget = o;
                outTarget.isFallback = false;
                return true;
            }
        }
    }

    if (requireVirtual) {
        outError = "Virtual display (MttVDD) is required, but no active virtual display output was found.";
        return false;
    }

    // 2) Secondary physical monitor (non-primary)
    for (const auto& o : outputs) {
        MONITORINFO mi{};
        mi.cbSize = sizeof(mi);
        HMONITOR hMon = MonitorFromPoint(
            POINT{o.desktopRect.left + 1, o.desktopRect.top + 1},
            MONITOR_DEFAULTTONULL);
        const bool isPrimary =
            hMon && GetMonitorInfoW(hMon, &mi) && ((mi.dwFlags & MONITORINFOF_PRIMARY) != 0);
        if (!isPrimary) {
            outTarget = o;
            outTarget.isFallback = true;
            return true;
        }
    }

    // 3) Single-monitor primary fallback
    if (allowFallback) {
        outTarget = outputs.front();
        outTarget.isFallback = true;
        return true;
    }

    outError = "No virtual or secondary monitor available (fallback disabled).";
    return false;
}

} // namespace santos::daemon

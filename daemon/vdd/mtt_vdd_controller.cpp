#include "vdd/mtt_vdd_controller.hpp"
#include "santos/logger.hpp"

#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devguid.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <vector>

namespace santos::daemon {

namespace {

std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(towlower(ch));
    });
    return s;
}

bool MatchesVddToken(const std::wstring& value) {
    const std::wstring lower = ToLower(value);
    return lower.find(L"mttvdd") != std::wstring::npos ||
           lower.find(L"virtual display driver") != std::wstring::npos ||
           lower.find(L"virtualdisplaydriver") != std::wstring::npos ||
           lower.find(L"iddsampledriver") != std::wstring::npos;
}

bool ReadDeviceStringProperty(HDEVINFO devInfo, SP_DEVINFO_DATA& devData, DWORD prop, std::wstring& out) {
    DWORD dataType = 0;
    DWORD requiredBytes = 0;
    SetupDiGetDeviceRegistryPropertyW(devInfo, &devData, prop, &dataType, nullptr, 0, &requiredBytes);
    if (requiredBytes == 0) {
        return false;
    }
    std::vector<wchar_t> buf((requiredBytes / sizeof(wchar_t)) + 2, L'\0');
    if (!SetupDiGetDeviceRegistryPropertyW(
            devInfo, &devData, prop, &dataType,
            reinterpret_cast<PBYTE>(buf.data()), requiredBytes, nullptr)) {
        return false;
    }
    // Convert REG_MULTI_SZ separators to spaces so substring matching works across all IDs
    if (dataType == REG_MULTI_SZ) {
        const size_t chars = requiredBytes / sizeof(wchar_t);
        for (size_t i = 0; i + 1 < chars; ++i) {
            if (buf[i] == L'\0') buf[i] = L' ';
        }
    }
    out.assign(buf.data());
    return true;
}

} // namespace

MttVddController::MttVddController() {
    cachedInstalled_ = IsDriverInstalled();
}

bool MttVddController::FindVddDeviceInstance(std::wstring& outInstanceId, bool& outIsEnabled) const {
    outInstanceId.clear();
    outIsEnabled = false;

    HDEVINFO devInfo = SetupDiGetClassDevsW(
        &GUID_DEVCLASS_DISPLAY, nullptr, nullptr, DIGCF_PRESENT);
    if (devInfo == INVALID_HANDLE_VALUE) {
        // Retry without DIGCF_PRESENT to discover disabled/non-started devices too
        devInfo = SetupDiGetClassDevsW(&GUID_DEVCLASS_DISPLAY, nullptr, nullptr, 0);
        if (devInfo == INVALID_HANDLE_VALUE) {
            return false;
        }
    }

    bool found = false;
    SP_DEVINFO_DATA devData{};
    devData.cbSize = sizeof(devData);

    for (DWORD index = 0; SetupDiEnumDeviceInfo(devInfo, index, &devData); ++index) {
        std::wstring hwId;
        std::wstring desc;
        std::wstring friendly;

        ReadDeviceStringProperty(devInfo, devData, SPDRP_HARDWAREID, hwId);
        ReadDeviceStringProperty(devInfo, devData, SPDRP_DEVICEDESC, desc);
        ReadDeviceStringProperty(devInfo, devData, SPDRP_FRIENDLYNAME, friendly);

        if (MatchesVddToken(hwId) || MatchesVddToken(desc) || MatchesVddToken(friendly)) {
            wchar_t instanceBuf[MAX_DEVICE_ID_LEN] = {};
            if (CM_Get_Device_IDW(devData.DevInst, instanceBuf, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS) {
                outInstanceId = instanceBuf;
                ULONG status = 0;
                ULONG problem = 0;
                if (CM_Get_DevNode_Status(&status, &problem, devData.DevInst, 0) == CR_SUCCESS) {
                    outIsEnabled = (problem != CM_PROB_DISABLED) && ((status & DN_HAS_PROBLEM) == 0);
                }
                found = true;
                break;
            }
        }
    }

    SetupDiDestroyDeviceInfoList(devInfo);
    return found;
}

bool MttVddController::IsDriverInstalled() const {
    std::wstring instanceId;
    bool isEnabled = false;
    cachedInstalled_ = FindVddDeviceInstance(instanceId, isEnabled);
    return cachedInstalled_;
}

bool MttVddController::IsMounted() const {
    std::wstring instanceId;
    bool isEnabled = false;
    if (!FindVddDeviceInstance(instanceId, isEnabled)) {
        return false;
    }
    return isEnabled;
}

bool MttVddController::WriteModeConfigIfPresent(uint32_t width, uint32_t height, uint32_t refreshHz) const {
    // Standard MttVDD configuration directory (if installed)
    const std::filesystem::path vddDir = L"C:\\VirtualDisplayDriver";
    std::error_code ec;
    if (!std::filesystem::exists(vddDir, ec)) {
        return false;
    }

    // Write lightweight fixed-mode option.txt when present
    const std::filesystem::path optionTxt = vddDir / L"option.txt";
    if (std::filesystem::exists(optionTxt, ec)) {
        std::ofstream ofs(optionTxt, std::ios::out | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << "1\n";
            ofs << width << "," << height << "," << refreshHz << "\n";
            SANTOS_LOG_INFO("[VDD] Updated option.txt -> %ux%u@%uHz", width, height, refreshHz);
            return true;
        }
    }

    // Newer MttVDD releases use vdd_settings.xml; log diagnostics without overwriting custom XML
    const std::filesystem::path settingsXml = vddDir / L"vdd_settings.xml";
    if (std::filesystem::exists(settingsXml, ec)) {
        SANTOS_LOG_INFO("[VDD] Detected vdd_settings.xml (XML config mode); keeping existing XML for %ux%u@%uHz.",
                        width, height, refreshHz);
        return false;
    }
    return false;
}

bool MttVddController::Mount(uint32_t width, uint32_t height, uint32_t refreshHz, std::string& outError) {
    std::wstring instanceId;
    bool isEnabled = false;
    if (!FindVddDeviceInstance(instanceId, isEnabled)) {
        outError = "MttVDD driver is not installed on this system (falling back to physical monitor).";
        SANTOS_LOG_WARN("[VDD] %s", outError.c_str());
        return false;
    }

    WriteModeConfigIfPresent(width, height, refreshHz);

    if (isEnabled) {
        SANTOS_LOG_INFO("[VDD] Virtual display is already enabled.");
        return true;
    }

    DEVINST devInst = 0;
    CONFIGRET cr = CM_Locate_DevNodeW(&devInst, instanceId.data(), CM_LOCATE_DEVNODE_NORMAL);
    if (cr != CR_SUCCESS) {
        cr = CM_Locate_DevNodeW(&devInst, instanceId.data(), CM_LOCATE_DEVNODE_PHANTOM);
    }
    if (cr != CR_SUCCESS) {
        outError = "CM_Locate_DevNodeW failed (CR=" + std::to_string(cr) + ")";
        return false;
    }

    cr = CM_Enable_DevNode(devInst, 0);
    if (cr != CR_SUCCESS) {
        outError = "CM_Enable_DevNode failed (CR=" + std::to_string(cr) +
                   "). Run SantosDesk.Daemon elevated or enable MttVDD manually.";
        SANTOS_LOG_WARN("[VDD] %s", outError.c_str());
        return false;
    }

    mountedByUs_ = true;
    SANTOS_LOG_INFO("[VDD] Mounted virtual display %ux%u@%uHz", width, height, refreshHz);
    return true;
}

bool MttVddController::Unmount(std::string& outError) {
    if (!mountedByUs_) {
        // Do not disable a virtual monitor that the user had pre-enabled outside SantosDesk
        return true;
    }

    std::wstring instanceId;
    bool isEnabled = false;
    if (!FindVddDeviceInstance(instanceId, isEnabled)) {
        mountedByUs_ = false;
        return true;
    }
    if (!isEnabled) {
        mountedByUs_ = false;
        return true;
    }

    DEVINST devInst = 0;
    CONFIGRET cr = CM_Locate_DevNodeW(&devInst, instanceId.data(), CM_LOCATE_DEVNODE_NORMAL);
    if (cr != CR_SUCCESS) {
        outError = "CM_Locate_DevNodeW failed during unmount (CR=" + std::to_string(cr) + ")";
        return false;
    }

    cr = CM_Disable_DevNode(devInst, 0);
    if (cr != CR_SUCCESS) {
        outError = "CM_Disable_DevNode failed (CR=" + std::to_string(cr) + ")";
        SANTOS_LOG_WARN("[VDD] %s", outError.c_str());
        return false;
    }

    mountedByUs_ = false;
    SANTOS_LOG_INFO("[VDD] Unmounted virtual display.");
    return true;
}

} // namespace santos::daemon

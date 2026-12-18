#include "anticheat_guard.hpp"

#include <windows.h>
#include <tlhelp32.h>

#include <algorithm>

namespace santos::gta5e {

namespace {

std::wstring ToLower(std::wstring s) {
    std::transform(s.begin(), s.end(), s.begin(), [](wchar_t ch) {
        return static_cast<wchar_t>(towlower(ch));
    });
    return s;
}

} // namespace

bool AntiCheatGuard::HasNoBattlEyeArg() {
    const wchar_t* cmd = GetCommandLineW();
    if (!cmd) return false;
    const std::wstring lower = ToLower(cmd);
    return lower.find(L"-nobattleye") != std::wstring::npos;
}

bool AntiCheatGuard::IsBattlEyeModuleOrProcessPresent(std::string& outDetail) {
    // 1. Check loaded modules in current process
    const wchar_t* forbiddenModules[] = {
        L"BEClient_x64.dll",
        L"BEClient2.dll",
        L"BEService_x64.dll"
    };
    for (const wchar_t* mod : forbiddenModules) {
        if (GetModuleHandleW(mod) != nullptr) {
            outDetail = "Loaded anti-cheat module detected in process";
            return true;
        }
    }

    // 2. Check running processes
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe{};
        pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                const std::wstring name = ToLower(pe.szExeFile);
                if (name == L"beservice.exe" || name == L"gta5_enhanced_be.exe") {
                    outDetail = "Running BattlEye process detected";
                    CloseHandle(snap);
                    return true;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    return false;
}

bool AntiCheatGuard::IsOnlineSessionActive() {
    // TODO(Phase2-RE): Bind online-session state via PatternScanner in GTA5_Enhanced.exe.
    // Do NOT hardcode or fabricate memory offsets or script hashes.
    return false;
}

bool AntiCheatGuard::ShouldAbortAndUnload(std::string& outReason) {
    if (!HasNoBattlEyeArg()) {
        outReason = "Missing -nobattleye launch argument (single-player offline only).";
        return true;
    }

    std::string beDetail;
    if (IsBattlEyeModuleOrProcessPresent(beDetail)) {
        outReason = beDetail;
        return true;
    }

    if (IsOnlineSessionActive()) {
        outReason = "GTA Online session detected; aborting mod execution.";
        return true;
    }

    return false;
}

} // namespace santos::gta5e

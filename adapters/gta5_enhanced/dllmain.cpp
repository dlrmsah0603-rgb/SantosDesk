#include "anticheat_guard.hpp"
#include "dx12_hook.hpp"
#include "scripthook_bridge.hpp"
#include "santos/logger.hpp"

#include <windows.h>

#include <string>

namespace {

HMODULE gModule = nullptr;

DWORD WINAPI BootstrapThread(LPVOID) {
    santos::Logger::Instance().InitializeFileLog("gta5e_adapter");
    SANTOS_LOG_INFO("=== SantosDesk.Adapter.GTA5E (.asi) loaded ===");

    std::string abortReason;
    if (santos::gta5e::AntiCheatGuard::ShouldAbortAndUnload(abortReason)) {
        SANTOS_LOG_WARN("[GTA5E Guard] Aborting and unloading: %s", abortReason.c_str());
        FreeLibraryAndExitThread(gModule, 0);
        return 0;
    }

    if (!santos::gta5e::Dx12Hook::Install()) {
        SANTOS_LOG_ERR("[GTA5E] Dx12Hook::Install failed -> unloading");
        FreeLibraryAndExitThread(gModule, 0);
        return 0;
    }

    santos::gta5e::ScriptHookBridge::Instance().Initialize(gModule);
    return 0;
}

} // namespace

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        gModule = hModule;
        DisableThreadLibraryCalls(hModule);
        HANDLE thread = CreateThread(nullptr, 0, &BootstrapThread, nullptr, 0, nullptr);
        if (thread) {
            CloseHandle(thread);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        santos::gta5e::ScriptHookBridge::Instance().Shutdown(gModule);
        santos::gta5e::Dx12Hook::Uninstall();
    }
    return TRUE;
}

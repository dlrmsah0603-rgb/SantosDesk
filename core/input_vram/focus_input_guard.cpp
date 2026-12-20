#include "santos/core/focus_input_guard.hpp"
#include "santos/logger.hpp"

#include <MinHook.h>
#include <xinput.h>

#include <cstring>

namespace santos::core {

namespace {

using XInputGetStateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);

FocusAndInputGuard* gActiveGuard = nullptr;
XInputGetStateFn    gOrigXInputGetState = nullptr;

// Helper to avoid calling non-initialized MinHook multiple times across modules
bool EnsureMinHookInit() {
    const MH_STATUS st = MH_Initialize();
    return st == MH_OK || st == MH_ERROR_ALREADY_INITIALIZED;
}

} // namespace

FocusAndInputGuard::FocusAndInputGuard() = default;

FocusAndInputGuard::~FocusAndInputGuard() {
    Uninstall();
}

bool FocusAndInputGuard::Install(HWND gameWindow,
                                 Callback onPauseRequested,
                                 Callback onShutdownRequested,
                                 Callback onEmergencyRelease) {
    Uninstall();
    if (!gameWindow || !IsWindow(gameWindow)) {
        return false;
    }

    gameWindow_ = gameWindow;
    onPauseRequested_ = std::move(onPauseRequested);
    onShutdownRequested_ = std::move(onShutdownRequested);
    onEmergencyRelease_ = std::move(onEmergencyRelease);
    gActiveGuard = this;

    // Subclass WndProc for Always Focused patch & input shielding
    SetLastError(0);
    const LONG_PTR prev = SetWindowLongPtrW(
        gameWindow_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&FocusAndInputGuard::SubclassWndProc));
    if (prev == 0 && GetLastError() != 0) {
        SANTOS_LOG_ERR("[InputGuard] SetWindowLongPtrW(GWLP_WNDPROC) failed, err=%lu", GetLastError());
        gActiveGuard = nullptr;
        return false;
    }
    originalWndProc_ = reinterpret_cast<WNDPROC>(prev);

    // Hook XInputGetState via MinHook (xinput1_4.dll / xinput1_3.dll / xinput9_1_0.dll)
    if (EnsureMinHookInit()) {
        const wchar_t* candidates[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};
        for (const wchar_t* dllName : candidates) {
            HMODULE mod = GetModuleHandleW(dllName);
            if (!mod) mod = LoadLibraryW(dllName);
            if (!mod) continue;
            void* proc = reinterpret_cast<void*>(GetProcAddress(mod, "XInputGetState"));
            if (!proc) continue;
            if (MH_CreateHook(proc, reinterpret_cast<void*>(&FocusAndInputGuard::HookedXInputGetState),
                              reinterpret_cast<void**>(&gOrigXInputGetState)) == MH_OK) {
                if (MH_EnableHook(proc) == MH_OK) {
                    xinputHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked XInputGetState in %ls", dllName);
                    break;
                }
            }
        }
    }

    installed_.store(true);
    SANTOS_LOG_INFO("[InputGuard] Installed Always-Focused + Input Guard on HWND=%p", gameWindow_);
    return true;
}

void FocusAndInputGuard::Uninstall() {
    ForceReleaseCursor();

    if (xinputHooked_.exchange(false)) {
        const wchar_t* candidates[] = {L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll"};
        for (const wchar_t* dllName : candidates) {
            HMODULE mod = GetModuleHandleW(dllName);
            if (!mod) continue;
            void* proc = reinterpret_cast<void*>(GetProcAddress(mod, "XInputGetState"));
            if (proc) {
                MH_DisableHook(proc);
                MH_RemoveHook(proc);
            }
        }
        gOrigXInputGetState = nullptr;
    }

    if (gameWindow_ && originalWndProc_ && IsWindow(gameWindow_)) {
        SetWindowLongPtrW(gameWindow_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(originalWndProc_));
    }

    gameWindow_ = nullptr;
    originalWndProc_ = nullptr;
    installed_.store(false);
    if (gActiveGuard == this) {
        gActiveGuard = nullptr;
    }
}

void FocusAndInputGuard::SetActivePcCapture(bool captureEnabled,
                                            const RECT& clipRect,
                                            bool applyClipCursor) {
    capturingInput_.store(captureEnabled);
    const bool validRect = (clipRect.right > clipRect.left && clipRect.bottom > clipRect.top);
    const bool doClip = captureEnabled && applyClipCursor && validRect;
    activeClipRect_ = doClip ? clipRect : RECT{};
    clipCursorApplied_.store(doClip);
    if (doClip) {
        ClipCursor(&activeClipRect_);
    } else {
        ClipCursor(nullptr);
    }
}

void FocusAndInputGuard::MaintainClipCursor() {
    if (!capturingInput_.load() || !clipCursorApplied_.load()) {
        return;
    }
    if (activeClipRect_.right <= activeClipRect_.left ||
        activeClipRect_.bottom <= activeClipRect_.top) {
        return;
    }
    RECT currentClip{};
    if (!GetClipCursor(&currentClip) ||
        currentClip.left != activeClipRect_.left ||
        currentClip.top != activeClipRect_.top ||
        currentClip.right != activeClipRect_.right ||
        currentClip.bottom != activeClipRect_.bottom) {
        ClipCursor(&activeClipRect_);
    }
}

void FocusAndInputGuard::ForceReleaseCursor() {
    capturingInput_.store(false);
    clipCursorApplied_.store(false);
    activeClipRect_ = {};
    ClipCursor(nullptr);
}

void FocusAndInputGuard::PollHotkeys() {
    const bool ctrl  = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt   = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    const bool f8    = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    const bool down  = ctrl && alt && f8;

    if (down && !emergencyDownPrev_) {
        SANTOS_LOG_WARN("[InputGuard] Emergency escape (Ctrl+Alt+F8) triggered!");
        ForceReleaseCursor();
        if (onEmergencyRelease_) {
            onEmergencyRelease_();
        }
    }
    emergencyDownPrev_ = down;
}

void FocusAndInputGuard::HandleGamepadCombo(WORD buttons) {
    const WORD comboMask = XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_BACK;
    const bool comboNow = (buttons & comboMask) == comboMask;
    const bool quickShutdown = (buttons & (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_START))
                               == (XINPUT_GAMEPAD_LEFT_SHOULDER | XINPUT_GAMEPAD_RIGHT_SHOULDER | XINPUT_GAMEPAD_START);

    const ULONGLONG now = GetTickCount64();

    if (quickShutdown && !shutdownFired_) {
        shutdownFired_ = true;
        comboHeld_ = false;
        ForceReleaseCursor();
        if (onShutdownRequested_) onShutdownRequested_();
        return;
    }

    if (comboNow) {
        if (!comboHeld_) {
            comboHeld_ = true;
            comboDownTick_ = now;
            shutdownFired_ = false;
        } else if (!shutdownFired_ && (now - comboDownTick_) >= 1500) {
            // Stage 2: hold >= 1.5s -> full PC shutdown
            shutdownFired_ = true;
            ForceReleaseCursor();
            if (onShutdownRequested_) onShutdownRequested_();
        }
    } else if (comboHeld_) {
        const ULONGLONG heldMs = now - comboDownTick_;
        comboHeld_ = false;
        if (!shutdownFired_ && heldMs < 1200) {
            // Stage 1: short tap -> pause PC input capture & return cursor to game
            ForceReleaseCursor();
            if (onPauseRequested_) onPauseRequested_();
        }
        shutdownFired_ = false;
    }
}

LRESULT CALLBACK FocusAndInputGuard::SubclassWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    FocusAndInputGuard* self = gActiveGuard;
    if (!self || !self->originalWndProc_) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    // Always Focused patch: ignore focus loss while active PC session is running
    if (self->capturingInput_.load()) {
        switch (msg) {
            case WM_KILLFOCUS:
                return 0;
            case WM_ACTIVATEAPP:
                if (wParam == FALSE) return 0;
                break;
            case WM_ACTIVATE:
                if (LOWORD(wParam) == WA_INACTIVE) return 0;
                break;
            case WM_KEYDOWN:
            case WM_KEYUP:
            case WM_CHAR:
            case WM_LBUTTONDOWN:
            case WM_LBUTTONUP:
            case WM_RBUTTONDOWN:
            case WM_RBUTTONUP:
            case WM_MBUTTONDOWN:
            case WM_MBUTTONUP:
            case WM_MOUSEWHEEL:
                // Only swallow mouse/keyboard messages when cursor is actually clipped to the virtual monitor
                // so TestHost's ImGui controls remain clickable on non-clipped fallback monitors.
                if (self->clipCursorApplied_.load()) {
                    return 0;
                }
                break;
            default:
                break;
        }
    }

    return CallWindowProcW(self->originalWndProc_, hwnd, msg, wParam, lParam);
}

DWORD WINAPI FocusAndInputGuard::HookedXInputGetState(DWORD dwUserIndex, void* pState) {
    if (!gOrigXInputGetState) {
        return ERROR_DEVICE_NOT_CONNECTED;
    }
    auto* xstate = static_cast<XINPUT_STATE*>(pState);
    const DWORD res = gOrigXInputGetState(dwUserIndex, xstate);

    FocusAndInputGuard* self = gActiveGuard;
    if (self && res == ERROR_SUCCESS && xstate && self->capturingInput_.load()) {
        self->HandleGamepadCombo(xstate->Gamepad.wButtons);
        // Zero gamepad output so the game ignores controller input while PC is active
        std::memset(&xstate->Gamepad, 0, sizeof(XINPUT_GAMEPAD));
    }
    return res;
}

} // namespace santos::core

#include "santos/core/focus_input_guard.hpp"
#include "santos/logger.hpp"

#include <MinHook.h>
#include <xinput.h>

#include <cstring>

namespace santos::core {

namespace {

using XInputGetStateFn       = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using SetCursorPosFn         = BOOL(WINAPI*)(int, int);
using SetPhysicalCursorPosFn = BOOL(WINAPI*)(int, int);
using ClipCursorFn           = BOOL(WINAPI*)(const RECT*);
using GetRawInputDataFn      = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
using GetRawInputBufferFn    = UINT(WINAPI*)(PRAWINPUT, PUINT, UINT);

FocusAndInputGuard*    gActiveGuard               = nullptr;
XInputGetStateFn       gOrigXInputGetState        = nullptr;
SetCursorPosFn         gOrigSetCursorPos          = nullptr;
void*                  gSetCursorPosTarget        = nullptr;
SetPhysicalCursorPosFn gOrigSetPhysicalCursorPos  = nullptr;
void*                  gSetPhysicalCursorPosTarget= nullptr;
SetCursorPosFn         gOrigNtUserSetCursorPos    = nullptr;
void*                  gNtUserSetCursorPosTarget  = nullptr;
ClipCursorFn           gOrigClipCursor            = nullptr;
void*                  gClipCursorTarget          = nullptr;
GetRawInputDataFn      gOrigGetRawInputData       = nullptr;
void*                  gGetRawInputDataTarget     = nullptr;
GetRawInputBufferFn    gOrigGetRawInputBuffer     = nullptr;
void*                  gGetRawInputBufferTarget   = nullptr;

std::atomic<bool> gLoggedBlockSetCursorPos{false};
std::atomic<bool> gLoggedBlockSetPhysicalCursorPos{false};
std::atomic<bool> gLoggedBlockNtSetCursorPos{false};
std::atomic<bool> gLoggedBlockClipCursor{false};
std::atomic<bool> gLoggedBlockRawInput{false};
std::atomic<bool> gLoggedBlockRawInputBuffer{false};

thread_local bool gBypassCursorHooks = false;

struct ScopedBypassCursorHooks {
    bool prev;
    ScopedBypassCursorHooks() : prev(gBypassCursorHooks) { gBypassCursorHooks = true; }
    ~ScopedBypassCursorHooks() { gBypassCursorHooks = prev; }
};

bool RectsEqual(const RECT& a, const RECT& b) noexcept {
    return a.left == b.left && a.top == b.top && a.right == b.right && a.bottom == b.bottom;
}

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

        HMODULE user32 = GetModuleHandleW(L"user32.dll");
        if (user32) {
            void* proc = reinterpret_cast<void*>(GetProcAddress(user32, "SetCursorPos"));
            if (proc && MH_CreateHook(proc, reinterpret_cast<void*>(&FocusAndInputGuard::HookedSetCursorPos),
                                      reinterpret_cast<void**>(&gOrigSetCursorPos)) == MH_OK) {
                if (MH_EnableHook(proc) == MH_OK) {
                    gSetCursorPosTarget = proc;
                    setCursorPosHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked user32!SetCursorPos");
                }
            }

            void* physProc = reinterpret_cast<void*>(GetProcAddress(user32, "SetPhysicalCursorPos"));
            if (physProc && MH_CreateHook(physProc,
                                          reinterpret_cast<void*>(&FocusAndInputGuard::HookedSetPhysicalCursorPos),
                                          reinterpret_cast<void**>(&gOrigSetPhysicalCursorPos)) == MH_OK) {
                if (MH_EnableHook(physProc) == MH_OK) {
                    gSetPhysicalCursorPosTarget = physProc;
                    setPhysicalCursorPosHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked user32!SetPhysicalCursorPos");
                }
            }

            void* clipProc = reinterpret_cast<void*>(GetProcAddress(user32, "ClipCursor"));
            if (clipProc && MH_CreateHook(clipProc,
                                          reinterpret_cast<void*>(&FocusAndInputGuard::HookedClipCursor),
                                          reinterpret_cast<void**>(&gOrigClipCursor)) == MH_OK) {
                if (MH_EnableHook(clipProc) == MH_OK) {
                    gClipCursorTarget = clipProc;
                    clipCursorHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked user32!ClipCursor");
                }
            }

            void* rawDataProc = reinterpret_cast<void*>(GetProcAddress(user32, "GetRawInputData"));
            if (rawDataProc && MH_CreateHook(rawDataProc,
                                             reinterpret_cast<void*>(&FocusAndInputGuard::HookedGetRawInputData),
                                             reinterpret_cast<void**>(&gOrigGetRawInputData)) == MH_OK) {
                if (MH_EnableHook(rawDataProc) == MH_OK) {
                    gGetRawInputDataTarget = rawDataProc;
                    getRawInputDataHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked user32!GetRawInputData");
                }
            }

            void* rawBufProc = reinterpret_cast<void*>(GetProcAddress(user32, "GetRawInputBuffer"));
            if (rawBufProc && MH_CreateHook(rawBufProc,
                                            reinterpret_cast<void*>(&FocusAndInputGuard::HookedGetRawInputBuffer),
                                            reinterpret_cast<void**>(&gOrigGetRawInputBuffer)) == MH_OK) {
                if (MH_EnableHook(rawBufProc) == MH_OK) {
                    gGetRawInputBufferTarget = rawBufProc;
                    getRawInputBufferHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked user32!GetRawInputBuffer");
                }
            }
        }

        HMODULE win32u = GetModuleHandleW(L"win32u.dll");
        if (win32u) {
            void* ntPosProc = reinterpret_cast<void*>(GetProcAddress(win32u, "NtUserSetCursorPos"));
            if (ntPosProc && MH_CreateHook(ntPosProc,
                                           reinterpret_cast<void*>(&FocusAndInputGuard::HookedNtUserSetCursorPos),
                                           reinterpret_cast<void**>(&gOrigNtUserSetCursorPos)) == MH_OK) {
                if (MH_EnableHook(ntPosProc) == MH_OK) {
                    gNtUserSetCursorPosTarget = ntPosProc;
                    ntSetCursorPosHooked_.store(true);
                    SANTOS_LOG_INFO("[InputGuard] Hooked win32u!NtUserSetCursorPos");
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

    if (setCursorPosHooked_.exchange(false) && gSetCursorPosTarget) {
        MH_DisableHook(gSetCursorPosTarget);
        MH_RemoveHook(gSetCursorPosTarget);
        gSetCursorPosTarget = nullptr;
        gOrigSetCursorPos = nullptr;
    }

    if (setPhysicalCursorPosHooked_.exchange(false) && gSetPhysicalCursorPosTarget) {
        MH_DisableHook(gSetPhysicalCursorPosTarget);
        MH_RemoveHook(gSetPhysicalCursorPosTarget);
        gSetPhysicalCursorPosTarget = nullptr;
        gOrigSetPhysicalCursorPos = nullptr;
    }

    if (ntSetCursorPosHooked_.exchange(false) && gNtUserSetCursorPosTarget) {
        MH_DisableHook(gNtUserSetCursorPosTarget);
        MH_RemoveHook(gNtUserSetCursorPosTarget);
        gNtUserSetCursorPosTarget = nullptr;
        gOrigNtUserSetCursorPos = nullptr;
    }

    if (clipCursorHooked_.exchange(false) && gClipCursorTarget) {
        MH_DisableHook(gClipCursorTarget);
        MH_RemoveHook(gClipCursorTarget);
        gClipCursorTarget = nullptr;
        gOrigClipCursor = nullptr;
    }

    if (getRawInputDataHooked_.exchange(false) && gGetRawInputDataTarget) {
        MH_DisableHook(gGetRawInputDataTarget);
        MH_RemoveHook(gGetRawInputDataTarget);
        gGetRawInputDataTarget = nullptr;
        gOrigGetRawInputData = nullptr;
    }

    if (getRawInputBufferHooked_.exchange(false) && gGetRawInputBufferTarget) {
        MH_DisableHook(gGetRawInputBufferTarget);
        MH_RemoveHook(gGetRawInputBufferTarget);
        gGetRawInputBufferTarget = nullptr;
        gOrigGetRawInputBuffer = nullptr;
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
    ScopedBypassCursorHooks bypass;
    if (doClip) {
        gLoggedBlockSetCursorPos.store(false);
        gLoggedBlockSetPhysicalCursorPos.store(false);
        gLoggedBlockNtSetCursorPos.store(false);
        gLoggedBlockClipCursor.store(false);
        gLoggedBlockRawInput.store(false);
        gLoggedBlockRawInputBuffer.store(false);

        POINT curPt{};
        if (GetCursorPos(&curPt)) {
            const bool inside =
                curPt.x >= activeClipRect_.left && curPt.x < activeClipRect_.right &&
                curPt.y >= activeClipRect_.top  && curPt.y < activeClipRect_.bottom;
            if (!inside) {
                const int cx = (activeClipRect_.left + activeClipRect_.right) / 2;
                const int cy = (activeClipRect_.top + activeClipRect_.bottom) / 2;
                if (gOrigSetCursorPos) {
                    gOrigSetCursorPos(cx, cy);
                } else {
                    SetCursorPos(cx, cy);
                }
            }
            SANTOS_LOG_INFO("[InputGuard] ActivePC clip=(%ld,%ld)-(%ld,%ld) cursor_was=(%ld,%ld)",
                            activeClipRect_.left, activeClipRect_.top,
                            activeClipRect_.right, activeClipRect_.bottom,
                            curPt.x, curPt.y);
        }
        if (gOrigClipCursor) {
            gOrigClipCursor(&activeClipRect_);
        } else {
            ClipCursor(&activeClipRect_);
        }
    } else {
        if (gOrigClipCursor) {
            gOrigClipCursor(nullptr);
        } else {
            ClipCursor(nullptr);
        }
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
    if (!GetClipCursor(&currentClip) || !RectsEqual(currentClip, activeClipRect_)) {
        ScopedBypassCursorHooks bypass;
        if (gOrigClipCursor) {
            gOrigClipCursor(&activeClipRect_);
        } else {
            ClipCursor(&activeClipRect_);
        }
    }
}

void FocusAndInputGuard::ForceReleaseCursor() {
    capturingInput_.store(false);
    clipCursorApplied_.store(false);
    activeClipRect_ = {};
    ScopedBypassCursorHooks bypass;
    if (gOrigClipCursor) {
        gOrigClipCursor(nullptr);
    } else {
        ClipCursor(nullptr);
    }
}

void FocusAndInputGuard::RestoreGameFocus() {
    if (!gameWindow_ || !IsWindow(gameWindow_)) {
        return;
    }
    if (IsIconic(gameWindow_)) {
        ShowWindow(gameWindow_, SW_RESTORE);
    }

    const HWND fg = GetForegroundWindow();
    if (fg != gameWindow_) {
        const DWORD curTid = GetCurrentThreadId();
        const DWORD fgTid  = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
        const bool attached = (fgTid != 0 && fgTid != curTid) && AttachThreadInput(curTid, fgTid, TRUE);
        BringWindowToTop(gameWindow_);
        SetForegroundWindow(gameWindow_);
        if (attached) {
            AttachThreadInput(curTid, fgTid, FALSE);
        }
    }

    // Move cursor back onto the center of the GTA game window so it isn't left stranded on the virtual monitor.
    RECT gameRect{};
    if (GetWindowRect(gameWindow_, &gameRect) &&
        gameRect.right > gameRect.left && gameRect.bottom > gameRect.top) {
        const int cx = (gameRect.left + gameRect.right) / 2;
        const int cy = (gameRect.top + gameRect.bottom) / 2;
        ScopedBypassCursorHooks bypass;
        if (gOrigSetCursorPos) {
            gOrigSetCursorPos(cx, cy);
        } else {
            SetCursorPos(cx, cy);
        }
        SANTOS_LOG_INFO("[InputGuard] Restored cursor to GTA window center (%d, %d)", cx, cy);
    }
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
            case WM_INPUT:
            case WM_MOUSEMOVE:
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

BOOL WINAPI FocusAndInputGuard::HookedSetCursorPos(int x, int y) {
    FocusAndInputGuard* self = gActiveGuard;
    if (!gBypassCursorHooks && self && self->capturingInput_.load() && self->clipCursorApplied_.load()) {
        if (!gLoggedBlockSetCursorPos.exchange(true)) {
            SANTOS_LOG_INFO("[InputGuard] Blocked game SetCursorPos(%d, %d)", x, y);
        }
        return TRUE;
    }
    if (!gOrigSetCursorPos) {
        return FALSE;
    }
    return gOrigSetCursorPos(x, y);
}

BOOL WINAPI FocusAndInputGuard::HookedSetPhysicalCursorPos(int x, int y) {
    FocusAndInputGuard* self = gActiveGuard;
    if (!gBypassCursorHooks && self && self->capturingInput_.load() && self->clipCursorApplied_.load()) {
        if (!gLoggedBlockSetPhysicalCursorPos.exchange(true)) {
            SANTOS_LOG_INFO("[InputGuard] Blocked game SetPhysicalCursorPos(%d, %d)", x, y);
        }
        return TRUE;
    }
    if (!gOrigSetPhysicalCursorPos) {
        return FALSE;
    }
    return gOrigSetPhysicalCursorPos(x, y);
}

BOOL WINAPI FocusAndInputGuard::HookedNtUserSetCursorPos(int x, int y) {
    FocusAndInputGuard* self = gActiveGuard;
    if (!gBypassCursorHooks && self && self->capturingInput_.load() && self->clipCursorApplied_.load()) {
        if (!gLoggedBlockNtSetCursorPos.exchange(true)) {
            SANTOS_LOG_INFO("[InputGuard] Blocked game NtUserSetCursorPos(%d, %d)", x, y);
        }
        return TRUE;
    }
    if (!gOrigNtUserSetCursorPos) {
        return FALSE;
    }
    return gOrigNtUserSetCursorPos(x, y);
}

BOOL WINAPI FocusAndInputGuard::HookedClipCursor(const RECT* lpRect) {
    FocusAndInputGuard* self = gActiveGuard;
    if (!gBypassCursorHooks && self && self->capturingInput_.load() && self->clipCursorApplied_.load()) {
        if (!lpRect || !RectsEqual(*lpRect, self->activeClipRect_)) {
            if (!gLoggedBlockClipCursor.exchange(true)) {
                if (lpRect) {
                    SANTOS_LOG_INFO("[InputGuard] Blocked game ClipCursor(%ld,%ld)-(%ld,%ld)",
                                    lpRect->left, lpRect->top, lpRect->right, lpRect->bottom);
                } else {
                    SANTOS_LOG_INFO("[InputGuard] Blocked game ClipCursor(nullptr)");
                }
            }
            return TRUE;
        }
    }
    if (!gOrigClipCursor) {
        return FALSE;
    }
    return gOrigClipCursor(lpRect);
}

UINT WINAPI FocusAndInputGuard::HookedGetRawInputData(HRAWINPUT hRawInput,
                                                      UINT uiCommand,
                                                      LPVOID pData,
                                                      PUINT pcbSize,
                                                      UINT cbSizeHeader) {
    if (!gOrigGetRawInputData) {
        return static_cast<UINT>(-1);
    }
    const UINT res = gOrigGetRawInputData(hRawInput, uiCommand, pData, pcbSize, cbSizeHeader);
    FocusAndInputGuard* self = gActiveGuard;
    if (res != static_cast<UINT>(-1) && pData != nullptr && uiCommand == RID_INPUT &&
        self && self->capturingInput_.load() && self->clipCursorApplied_.load()) {
        auto* raw = static_cast<RAWINPUT*>(pData);
        if (raw->header.dwType == RIM_TYPEMOUSE) {
            raw->data.mouse.lLastX = 0;
            raw->data.mouse.lLastY = 0;
            raw->data.mouse.usButtonFlags = 0;
            raw->data.mouse.usButtonData = 0;
            if (!gLoggedBlockRawInput.exchange(true)) {
                SANTOS_LOG_INFO("[InputGuard] Suppressed game GetRawInputData mouse payload");
            }
        } else if (raw->header.dwType == RIM_TYPEKEYBOARD) {
            raw->data.keyboard.VKey = 0;
            raw->data.keyboard.MakeCode = 0;
            raw->data.keyboard.Flags = 0;
            raw->data.keyboard.Message = 0;
        }
    }
    return res;
}

UINT WINAPI FocusAndInputGuard::HookedGetRawInputBuffer(PRAWINPUT pData,
                                                        PUINT pcbSize,
                                                        UINT cbSizeHeader) {
    FocusAndInputGuard* self = gActiveGuard;
    if (self && self->capturingInput_.load() && self->clipCursorApplied_.load()) {
        if (!gLoggedBlockRawInputBuffer.exchange(true)) {
            SANTOS_LOG_INFO("[InputGuard] Suppressed game GetRawInputBuffer");
        }
        if (pData == nullptr && pcbSize != nullptr) {
            *pcbSize = 0;
        }
        return 0;
    }
    if (!gOrigGetRawInputBuffer) {
        return static_cast<UINT>(-1);
    }
    return gOrigGetRawInputBuffer(pData, pcbSize, cbSizeHeader);
}

} // namespace santos::core

#pragma once

#include <windows.h>

#include <atomic>
#include <functional>

namespace santos::core {

// Manages:
//   - Always Focused WndProc patch (ignores WM_KILLFOCUS / WM_ACTIVATEAPP(FALSE))
//   - Cursor confinement (ClipCursor to virtual desktop monitor)
//   - MinHook XInputGetState block + 2-stage gamepad combo (tap = pause, hold 1.5s = full shutdown)
//   - Emergency escape hotkey (Ctrl + Alt + F8)
class FocusAndInputGuard {
public:
    using Callback = std::function<void()>;

    FocusAndInputGuard();
    ~FocusAndInputGuard();

    FocusAndInputGuard(const FocusAndInputGuard&) = delete;
    FocusAndInputGuard& operator=(const FocusAndInputGuard&) = delete;

    bool Install(HWND gameWindow,
                 Callback onPauseRequested,
                 Callback onShutdownRequested,
                 Callback onEmergencyRelease);
    void Uninstall();

    void SetActivePcCapture(bool captureEnabled, const RECT& clipRect, bool applyClipCursor);
    bool IsCapturingInput() const noexcept { return capturingInput_.load(); }
    void MaintainClipCursor();
    void ForceReleaseCursor();
    void RestoreGameFocus();

    // Must be called periodically from main loop to poll Ctrl+Alt+F8 hotkey.
    void PollHotkeys();

private:
    static LRESULT CALLBACK SubclassWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    static DWORD WINAPI HookedXInputGetState(DWORD dwUserIndex, void* pState);
    static BOOL  WINAPI HookedSetCursorPos(int x, int y);
    static BOOL  WINAPI HookedSetPhysicalCursorPos(int x, int y);
    static BOOL  WINAPI HookedNtUserSetCursorPos(int x, int y);
    static BOOL  WINAPI HookedClipCursor(const RECT* lpRect);
    static UINT  WINAPI HookedGetRawInputData(HRAWINPUT hRawInput, UINT uiCommand, LPVOID pData, PUINT pcbSize, UINT cbSizeHeader);
    static UINT  WINAPI HookedGetRawInputBuffer(PRAWINPUT pData, PUINT pcbSize, UINT cbSizeHeader);

    void HandleGamepadCombo(WORD buttons);

    HWND              gameWindow_      = nullptr;
    WNDPROC           originalWndProc_ = nullptr;
    std::atomic<bool> installed_{false};
    std::atomic<bool> capturingInput_{false};
    std::atomic<bool> clipCursorApplied_{false};
    RECT              activeClipRect_{};
    std::atomic<bool> xinputHooked_{false};
    std::atomic<bool> setCursorPosHooked_{false};
    std::atomic<bool> setPhysicalCursorPosHooked_{false};
    std::atomic<bool> ntSetCursorPosHooked_{false};
    std::atomic<bool> clipCursorHooked_{false};
    std::atomic<bool> getRawInputDataHooked_{false};
    std::atomic<bool> getRawInputBufferHooked_{false};
    bool              emergencyDownPrev_ = false;

    bool      comboHeld_      = false;
    ULONGLONG comboDownTick_  = 0;
    bool      shutdownFired_  = false;

    Callback onPauseRequested_;
    Callback onShutdownRequested_;
    Callback onEmergencyRelease_;
};

} // namespace santos::core

#pragma once

#include "santos/types.hpp"

#include <windows.h>

#include <atomic>
#include <cstdint>
#include <mutex>

namespace santos::gta5e {

struct RpSnapshot {
    bool     scriptHookLoaded   = false;
    bool     onlineSession      = false;
    bool     isIndoors          = false;
    int      tvChannel          = -1;
    bool     isSeatedWatchingTv = false;
    bool     hdmiPcSelected     = false;
    bool     bypassRpCheck      = false;
    bool     tvScreenRegistered = false;
    int      tvScreenRenderId   = 0;
    bool     streamingThrottled = false;
    bool     prewarmActive      = false;
    uint64_t tvScreenDrawTickMs = 0;
};

// Dynamic runtime bridge to ScriptHookV.dll (no compile-time SDK .lib dependency).
// All native calls run strictly inside ScriptMain(); DX12 threads exchange state via atomics/snapshot.
class ScriptHookBridge {
public:
    static ScriptHookBridge& Instance();

    ScriptHookBridge(const ScriptHookBridge&) = delete;
    ScriptHookBridge& operator=(const ScriptHookBridge&) = delete;

    bool Initialize(HMODULE asiModule);
    void Shutdown(HMODULE asiModule);

    bool IsLoaded() const noexcept { return loaded_.load(); }
    bool IsOnlineSessionActive() const noexcept { return onlineSession_.load(); }
    bool IsOnPcChannel() const noexcept;

    void SetSessionState(SessionState state);
    void SetSkipOriginalTvPass(bool skip);
    void SetThrottleStreaming(bool throttle);
    void RequestPrewarmStreaming();
    void SetBypassRpCheck(bool bypass);
    void ToggleHdmiPcChannel();
    void RequestProbeTvScreen();
    bool ConsumePendingPowerOn();

    RpSnapshot GetSnapshot() const;

private:
    ScriptHookBridge() = default;
    ~ScriptHookBridge() = default;

    static void ScriptMain();
    void TickScript();

    void RestoreTvVolumeIfMuted();
    void RestoreTvChannelIfPaused();
    void AcquireLockedCamera();
    void ReleaseLockedCamera();
    void ApplyStreamingBudgetIfChanged(bool reduce);
    void ShowHelpText(const char* text) const;

    using ScriptRegisterFn   = void(*)(HMODULE, void(*)());
    using ScriptUnregisterFn = void(*)(HMODULE);
    using ScriptWaitFn       = void(*)(DWORD);
    using NativeInitFn       = void(*)(UINT64);
    using NativePush64Fn     = void(*)(UINT64);
    using NativeCallFn       = UINT64*(*)();

    ScriptRegisterFn   fnScriptRegister_   = nullptr;
    ScriptUnregisterFn fnScriptUnregister_ = nullptr;
    ScriptWaitFn       fnScriptWait_       = nullptr;
    NativeInitFn       fnNativeInit_       = nullptr;
    NativePush64Fn     fnNativePush64_     = nullptr;
    NativeCallFn       fnNativeCall_       = nullptr;

    std::atomic<bool> loaded_{false};
    std::atomic<bool> registered_{false};
    std::atomic<bool> shuttingDown_{false};

    std::atomic<bool> onlineSession_{false};
    std::atomic<bool> bypassRpCheck_{false};
    std::atomic<bool> seatedWatchingTv_{false};
    std::atomic<bool> hdmiPcSelected_{false};
    std::atomic<bool> pendingToggleHdmi_{false};
    std::atomic<bool> pendingPowerOn_{false};
    std::atomic<bool> skipOriginalTvPass_{false};
    std::atomic<bool> probeTvScreenRequested_{false};
    std::atomic<bool> throttleStreaming_{false};
    std::atomic<bool> prewarmRequested_{false};
    std::atomic<SessionState> sessionState_{SessionState::NoSignal};

    // Script-thread-only state
    bool     hKeyPrev_           = false;
    bool     tvMutedByUs_        = false;
    float    savedTvVolume_      = 0.0f;
    bool     tvPausedByUs_       = false;
    int      savedTvChannel_     = -1;
    bool     tvPowerOffSent_     = false;
    int      lockedCamHandle_    = 0;
    bool     pedHiddenByUs_      = false;
    int      hiddenPedHandle_    = 0;
    int      lastHelpMode_       = 0;
    uint64_t lastHelpTickMs_     = 0;
    bool     budgetReducedByUs_  = false;
    bool     prewarmActive_      = false;
    uint64_t prewarmStartTickMs_ = 0;

    mutable std::mutex snapshotMutex_;
    RpSnapshot         snapshot_{};
};

} // namespace santos::gta5e

#pragma once

#include "santos/core/desktop_duplication_source.hpp"
#include "santos/core/focus_input_guard.hpp"
#include "santos/core/ipc_client.hpp"
#include "santos/core/libretro_source.hpp"
#include "santos/core/tv_blit_renderer.hpp"
#include "santos/igame_adapter.hpp"
#include "santos/types.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>

namespace santos::core {

// Owns the Disguised Loading state machine:
//   NO_SIGNAL -> BOOTING (2.5s) -> ACTIVE_PC -> SHUTTING_DOWN (1.8s) -> NO_SIGNAL
// Coordinates Layer 1 IPC, Layer 2 Zero-Copy Capture/Renderer/InputGuard, and Layer 3 IGameAdapter.
class SessionController {
public:
    SessionController() = default;
    ~SessionController();

    SessionController(const SessionController&) = delete;
    SessionController& operator=(const SessionController&) = delete;

    bool Initialize(ID3D12Device* d3d12Device, IDXGIAdapter* adapter, IGameAdapter* gameAdapter);
    void Shutdown();

    // Per-frame tick (CPU side): updates state machine, hotkeys, capture, telemetry.
    void Tick(float deltaSec);

    // Must be called before executing the command list containing Render().
    void PreExecuteSync(ID3D12CommandQueue* cmdQueue);

    // Renders current TV state (NoSignal/Booting/ActivePc/ShuttingDown) into adapter's TV FBO.
    void Render(ID3D12GraphicsCommandList* cmdList);
    // Clears adapter's active TV FBO to solid black (TV powered off).
    void RenderBlackout(ID3D12GraphicsCommandList* cmdList);

    // User/UI actions
    void RequestPowerOn();
    void RequestPowerOff();
    void TogglePower();
    void SetInputCapturePaused(bool paused);
    bool TryConnectDaemon();
    bool ConsumeForceExitToFreeRoam() { return pendingForceExitToFreeRoam_.exchange(false); }

    SessionState     GetState() const noexcept { return state_.load(); }
    InputChannel     GetChannel() const noexcept { return channel_; }
    bool             IsDaemonConnected() const noexcept { return ipc_.IsConnected(); }
    bool             IsInputCaptured() const noexcept { return inputGuard_.IsCapturingInput(); }
    bool             IsInputCapturePaused() const noexcept { return inputPausedByUser_; }
    RuntimeConfig    GetConfig() const;
    void             SetConfig(const RuntimeConfig& cfg);
    SessionTelemetry GetTelemetry() const;
    const DisplayTargetInfo& GetCurrentDisplayTarget() const noexcept { return displayTarget_; }

private:
    void TransitionTo(SessionState newState);
    void StartBootWorker();
    void StartShutdownWorker();
    void HandleDaemonPush(const IpcEnvelope& env);
    void PublishTelemetryIfDue(float deltaSec);
    bool ResolveLocalFallbackDisplay(DisplayTargetInfo& outTarget) const;

    ID3D12Device* d3d12Device_ = nullptr; // non-owning
    IGameAdapter* gameAdapter_ = nullptr; // non-owning

    TvBlitRenderer           renderer_;
    DesktopDuplicationSource desktopSource_;
    LibretroSource           libretroSource_; // HDMI 1 / Console stub
    FocusAndInputGuard       inputGuard_;
    IpcClient                ipc_;

    std::atomic<SessionState> state_{SessionState::NoSignal};
    InputChannel              channel_ = InputChannel::Hdmi2Pc;
    float                     stateElapsedSec_ = 0.0f;
    float                     totalTimeSec_    = 0.0f;
    float                     telemetryTimer_  = 0.0f;
    float                     fpsAccumTime_    = 0.0f;
    uint32_t                  fpsAccumFrames_  = 0;
    float                     currentFps_      = 0.0f;

    std::atomic<bool> bootWorkerDone_{false};
    std::atomic<bool> bootWorkerOk_{false};
    std::atomic<bool> shutdownWorkerDone_{false};
    std::atomic<bool> f8DownPrev_{false};
    std::atomic<bool> altF8DownPrev_{false};
    std::atomic<bool> pendingPowerOff_{false};
    std::atomic<bool> pendingEmergencyRelease_{false};
    std::atomic<bool> pendingForceExitToFreeRoam_{false};
    bool              inputPausedByUser_ = false;
    std::thread       transitionThread_;

    mutable std::mutex configMutex_;
    RuntimeConfig      config_{};
    DisplayTargetInfo  displayTarget_{};
    SessionTelemetry   telemetry_{};
};

} // namespace santos::core

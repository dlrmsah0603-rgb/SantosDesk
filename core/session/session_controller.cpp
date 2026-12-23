#include "santos/core/session_controller.hpp"
#include "santos/core/vram_manager.hpp"
#include "santos/logger.hpp"

#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>

using Microsoft::WRL::ComPtr;

namespace santos::core {

namespace {
constexpr float kBootAnimDurationSec     = 2.5f;
constexpr float kShutdownAnimDurationSec = 1.8f;
} // namespace

SessionController::~SessionController() {
    Shutdown();
}

bool SessionController::Initialize(ID3D12Device* d3d12Device,
                                   IDXGIAdapter* adapter,
                                   IGameAdapter* gameAdapter) {
    Shutdown();
    if (!d3d12Device || !gameAdapter) {
        return false;
    }

    d3d12Device_ = d3d12Device;
    gameAdapter_ = gameAdapter;

    if (!renderer_.Initialize(d3d12Device_, adapter)) {
        return false;
    }

    inputGuard_.Install(
        gameAdapter_->GetGameWindow(),
        [this]() {
            SANTOS_LOG_INFO("[Session] Gamepad Stage-1 pause -> releasing cursor to game");
            SetInputCapturePaused(true);
        },
        [this]() {
            SANTOS_LOG_INFO("[Session] Gamepad Stage-2 hold -> shutting down virtual PC");
            RequestPowerOff();
        },
        [this]() {
            SANTOS_LOG_WARN("[Session] Emergency escape (Ctrl+Alt+F8) -> force power off to free-roam");
            pendingForceExitToFreeRoam_.store(true);
            inputGuard_.ForceReleaseCursor();
            inputGuard_.RestoreGameFocus();
            RequestPowerOff();
        });

    TryConnectDaemon();
    TransitionTo(SessionState::NoSignal);
    return true;
}

void SessionController::Shutdown() {
    if (transitionThread_.joinable()) {
        transitionThread_.join();
    }

    inputGuard_.Uninstall();
    desktopSource_.Shutdown();
    libretroSource_.Shutdown();

    if (ipc_.IsConnected()) {
        IpcEnvelope resp{};
        ipc_.SendAndWait(IpcMessageType::UnmountDisplayRequest, {{"saveLayout", true}}, resp, 1500);
        ipc_.Disconnect();
    }

    if (gameAdapter_) {
        gameAdapter_->SetSkipOriginalTvPass(false);
        gameAdapter_->ThrottleWorldStreaming(false);
    }

    renderer_.Shutdown();
    d3d12Device_ = nullptr;
    gameAdapter_ = nullptr;
}

bool SessionController::TryConnectDaemon() {
    if (ipc_.IsConnected()) return true;
    const char* adapterId = gameAdapter_ ? gameAdapter_->GetAdapterId() : "unknown";
    return ipc_.Connect(adapterId, [this](const IpcEnvelope& env) {
        HandleDaemonPush(env);
    });
}

void SessionController::HandleDaemonPush(const IpcEnvelope& env) {
    switch (env.type) {
        case IpcMessageType::PowerOffRequested:
            SANTOS_LOG_INFO("[Session] Received PowerOffRequested from Daemon");
            if (state_.load() == SessionState::NoSignal) {
                ipc_.SendFireAndForget(IpcMessageType::UnmountDisplayRequest, {{"saveLayout", true}});
            } else {
                pendingPowerOff_.store(true);
            }
            break;
        case IpcMessageType::ConfigUpdated:
            try {
                RuntimeConfig updated;
                {
                    std::lock_guard<std::mutex> lock(configMutex_);
                    updated = config_;
                }
                santos::from_json(env.payload, updated);
                SetConfig(updated);
                SANTOS_LOG_INFO("[Session] Live config updated (RCAS=%d %.2f, HDR=%d, Trim=%d)",
                                updated.rcasEnabled ? 1 : 0, updated.rcasSharpness,
                                updated.hdrOutput ? 1 : 0, updated.vramTrimEnabled ? 1 : 0);
            } catch (...) {}
            break;
        case IpcMessageType::EmergencyRelease:
            pendingEmergencyRelease_.store(true);
            break;
        default:
            break;
    }
}

void SessionController::TransitionTo(SessionState newState) {
    const SessionState prevState = state_.exchange(newState);
    stateElapsedSec_ = 0.0f;

    if (gameAdapter_) {
        const bool skipOrig = (newState != SessionState::NoSignal);
        gameAdapter_->SetSkipOriginalTvPass(skipOrig);
    }

    if (newState == SessionState::ActivePc) {
        inputPausedByUser_ = false;
        const RuntimeConfig cfg = GetConfig();
        const bool shouldClip = !displayTarget_.isFallback || cfg.lockCursorOnFallback;
        // Allow SantosDesk.Daemon to take foreground so the game releases OS/DirectInput mouse lock.
        AllowSetForegroundWindow(ASFW_ANY);
        inputGuard_.SetActivePcCapture(true, displayTarget_.desktopRect, shouldClip);
    } else {
        renderer_.ClearBoundSource();
        inputGuard_.SetActivePcCapture(false, {}, false);
        if (newState == SessionState::NoSignal) {
            inputPausedByUser_ = false;
            if (prevState == SessionState::ShuttingDown) {
                inputGuard_.RestoreGameFocus();
            }
        }
    }

    SANTOS_LOG_INFO("[Session] State -> %s", ToString(newState));
    telemetry_.state = newState;
    ipc_.SendFireAndForget(IpcMessageType::StateChanged, telemetry_);
}

void SessionController::RequestPowerOn() {
    if (state_.load() != SessionState::NoSignal) return;
    if (gameAdapter_ && !gameAdapter_->IsOnPcChannel()) {
        SANTOS_LOG_INFO("[Session] Ignored power-on: not on HDMI 2 / PC channel");
        return;
    }

    TransitionTo(SessionState::Booting);

    // Disguised loading: throttle world streaming & trim VRAM during boot animation
    if (gameAdapter_) {
        gameAdapter_->ThrottleWorldStreaming(true);
    }

    StartBootWorker();
}

void SessionController::RequestPowerOff() {
    const SessionState cur = state_.load();
    if (cur == SessionState::NoSignal || cur == SessionState::ShuttingDown) {
        return;
    }

    // If shutting down while already in free-roam (Alt+F8), keep free-roam instead of snapping back to standby.
    if (cur == SessionState::ActivePc && inputPausedByUser_) {
        pendingForceExitToFreeRoam_.store(true);
    }

    TransitionTo(SessionState::ShuttingDown);

    // Immediately restore open-world streaming, release cursor, and bring game back to foreground
    inputGuard_.ForceReleaseCursor();
    inputGuard_.RestoreGameFocus();
    if (gameAdapter_) {
        gameAdapter_->PrewarmWorldStreaming();
        gameAdapter_->ThrottleWorldStreaming(false);
    }

    StartShutdownWorker();
}

void SessionController::TogglePower() {
    if (state_.load() == SessionState::NoSignal) {
        RequestPowerOn();
    } else if (state_.load() == SessionState::ActivePc) {
        RequestPowerOff();
    }
}

void SessionController::SetInputCapturePaused(bool paused) {
    const bool prevPaused = inputPausedByUser_;
    inputPausedByUser_ = paused;
    if (state_.load() == SessionState::ActivePc) {
        const RuntimeConfig cfg = GetConfig();
        if (paused) {
            inputGuard_.SetActivePcCapture(false, {}, false);
            inputGuard_.ForceReleaseCursor();
            inputGuard_.RestoreGameFocus();
            if (!prevPaused) {
                SANTOS_LOG_INFO("[Session] Entered free-roam mode (screen remains active; press E near TV to resume)");
            }
        } else {
            const bool shouldClip = !displayTarget_.isFallback || cfg.lockCursorOnFallback;
            AllowSetForegroundWindow(ASFW_ANY);
            inputGuard_.SetActivePcCapture(true, displayTarget_.desktopRect, shouldClip);
            if (ipc_.IsConnected()) {
                nlohmann::json payload = telemetry_;
                payload["activateShell"] = true;
                ipc_.SendFireAndForget(IpcMessageType::StateChanged, payload);
            }
            if (prevPaused) {
                SANTOS_LOG_INFO("[Session] Resumed virtual PC control from free-roam mode");
            }
        }
    } else {
        inputGuard_.ForceReleaseCursor();
    }
}

bool SessionController::ResolveLocalFallbackDisplay(DisplayTargetInfo& outTarget) const {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
        return false;
    }
    ComPtr<IDXGIAdapter1> adapter;
    if (FAILED(factory->EnumAdapters1(0, adapter.GetAddressOf()))) {
        return false;
    }
    DXGI_ADAPTER_DESC1 ad{};
    adapter->GetDesc1(&ad);

    // Prefer secondary output if present
    ComPtr<IDXGIOutput> output;
    UINT chosenIdx = 0;
    for (UINT o = 0; adapter->EnumOutputs(o, output.GetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++o) {
        DXGI_OUTPUT_DESC od{};
        if (SUCCEEDED(output->GetDesc(&od)) && od.AttachedToDesktop) {
            outTarget.adapterLuid = ad.AdapterLuid;
            outTarget.outputIndex = o;
            outTarget.desktopRect = od.DesktopCoordinates;
            outTarget.isVirtual = false;
            outTarget.isFallback = true;
            chosenIdx = o;
            if (o > 0) return true;
        }
        output.Reset();
    }
    return outTarget.desktopRect.right > outTarget.desktopRect.left;
}

void SessionController::StartBootWorker() {
    if (transitionThread_.joinable()) {
        transitionThread_.join();
    }
    bootWorkerDone_.store(false);
    bootWorkerOk_.store(false);

    const RuntimeConfig cfg = GetConfig();
    transitionThread_ = std::thread([this, cfg]() {
        bool targetResolved = false;
        DisplayTargetInfo target{};

        if (ipc_.IsConnected() || TryConnectDaemon()) {
            IpcEnvelope resp{};
            const bool ok = ipc_.SendAndWait(
                IpcMessageType::MountDisplayRequest,
                {
                    {"width", cfg.targetWidth},
                    {"height", cfg.targetHeight},
                    {"refreshHz", cfg.targetHz},
                    {"allowFallback", cfg.allowSingleMonitorFallback},
                    {"requireVirtualDisplay", cfg.requireVirtualDisplay}
                },
                resp, 6000);

            if (ok && resp.payload.value("ok", false)) {
                target = resp.payload.get<DisplayTargetInfo>();
                targetResolved = true;
            } else if (ok) {
                const std::string err = resp.payload.value("error", std::string{});
                SANTOS_LOG_ERR("[Session] MountDisplayRequest rejected by Daemon: %s", err.c_str());
            }
        }

        if (!targetResolved) {
            if (cfg.requireVirtualDisplay) {
                SANTOS_LOG_ERR("[Session] requireVirtualDisplay is enabled; refusing physical monitor fallback.");
            } else {
                SANTOS_LOG_WARN("[Session] Daemon unavailable or mount failed; using local display fallback.");
                targetResolved = ResolveLocalFallbackDisplay(target);
            }
        }

        bool srcOk = false;
        if (targetResolved && d3d12Device_) {
            displayTarget_ = target;
            srcOk = desktopSource_.Initialize(d3d12Device_, displayTarget_);
            if (srcOk && cfg.vramTrimEnabled) {
                VramManager::TrimVram(desktopSource_.GetD3D11Device());
            }
        }

        bootWorkerOk_.store(srcOk);
        bootWorkerDone_.store(true);
    });
}

void SessionController::StartShutdownWorker() {
    if (transitionThread_.joinable()) {
        transitionThread_.join();
    }
    shutdownWorkerDone_.store(false);

    transitionThread_ = std::thread([this]() {
        // Give in-flight DX12 command lists time to retire after leaving ActivePc and clearing SRV slot 0
        Sleep(150);
        desktopSource_.Shutdown();

        if (ipc_.IsConnected()) {
            IpcEnvelope resp{};
            ipc_.SendAndWait(
                IpcMessageType::UnmountDisplayRequest,
                {{"saveLayout", true}},
                resp, 4000);
        }
        shutdownWorkerDone_.store(true);
    });
}

void SessionController::Tick(float deltaSec) {
    totalTimeSec_ += deltaSec;
    stateElapsedSec_ += deltaSec;

    // 0. Dispatch cross-thread IPC push actions safely on main thread
    if (pendingEmergencyRelease_.exchange(false)) {
        SetInputCapturePaused(true);
    }
    if (pendingPowerOff_.exchange(false)) {
        RequestPowerOff();
    }

    // 1. Always poll emergency escape (Ctrl+Alt+F8) and keep cursor confined if ActivePc
    inputGuard_.PollHotkeys();
    inputGuard_.MaintainClipCursor();

    // 2. Ctrl+F8 -> toggle power; Alt+F8 (while ActivePc) -> enter free-roam (screen stays ON, return via E)
    const bool ctrl   = (GetAsyncKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool alt    = (GetAsyncKeyState(VK_MENU) & 0x8000) != 0;
    const bool f8Raw  = (GetAsyncKeyState(VK_F8) & 0x8000) != 0;
    const bool ctrlF8 = ctrl && !alt && f8Raw;
    if (ctrlF8 && !f8DownPrev_.exchange(true)) {
        TogglePower();
    } else if (!ctrlF8) {
        f8DownPrev_.store(false);
    }

    const bool altF8 = !ctrl && alt && f8Raw;
    if (altF8 && !altF8DownPrev_.exchange(true)) {
        if (state_.load() == SessionState::ActivePc && !inputPausedByUser_) {
            SetInputCapturePaused(true);
        }
    } else if (!altF8) {
        altF8DownPrev_.store(false);
    }

    // 3. Drive state machine
    const SessionState cur = state_.load();
    if (cur == SessionState::Booting) {
        if (stateElapsedSec_ >= kBootAnimDurationSec && bootWorkerDone_.load()) {
            if (bootWorkerOk_.load()) {
                TransitionTo(SessionState::ActivePc);
            } else {
                SANTOS_LOG_ERR("[Session] Boot failed; returning to NO_SIGNAL");
                if (gameAdapter_) gameAdapter_->ThrottleWorldStreaming(false);
                if (ipc_.IsConnected()) {
                    ipc_.SendFireAndForget(IpcMessageType::UnmountDisplayRequest, {{"saveLayout", false}});
                }
                TransitionTo(SessionState::NoSignal);
            }
        }
    } else if (cur == SessionState::ActivePc) {
        if (desktopSource_.UpdateFrame(0)) {
            ++fpsAccumFrames_;
        }
        fpsAccumTime_ += deltaSec;
        if (fpsAccumTime_ >= 0.5f) {
            currentFps_ = static_cast<float>(fpsAccumFrames_) / fpsAccumTime_;
            fpsAccumFrames_ = 0;
            fpsAccumTime_ = 0.0f;
        }
    } else if (cur == SessionState::ShuttingDown) {
        if (stateElapsedSec_ >= kShutdownAnimDurationSec && shutdownWorkerDone_.load()) {
            TransitionTo(SessionState::NoSignal);
        }
    }

    PublishTelemetryIfDue(deltaSec);
}

void SessionController::PreExecuteSync(ID3D12CommandQueue* cmdQueue) {
    if (state_.load() == SessionState::ActivePc) {
        const SharedTextureView view = desktopSource_.GetSourceTexture();
        renderer_.PreExecuteSync(cmdQueue, view);
    }
}

void SessionController::Render(ID3D12GraphicsCommandList* cmdList) {
    if (!gameAdapter_ || !cmdList) return;

    TvRenderTargetDesc tvDesc{};
    if (!gameAdapter_->GetActiveTvRenderTarget(tvDesc)) {
        return;
    }

    const SessionState cur = state_.load();
    float progress = 0.0f;
    if (cur == SessionState::Booting) {
        progress = std::clamp(stateElapsedSec_ / kBootAnimDurationSec, 0.0f, 1.0f);
    } else if (cur == SessionState::ShuttingDown) {
        progress = std::clamp(stateElapsedSec_ / kShutdownAnimDurationSec, 0.0f, 1.0f);
    }

    const RuntimeConfig cfg = GetConfig();
    if (cur == SessionState::ActivePc) {
        const SharedTextureView view = desktopSource_.GetSourceTexture();
        renderer_.RenderToTvFbo(
            cmdList, tvDesc, cur, progress, totalTimeSec_, cfg,
            &view, &desktopSource_.GetPointerState());
    } else {
        renderer_.RenderToTvFbo(
            cmdList, tvDesc, cur, progress, totalTimeSec_, cfg, nullptr, nullptr);
    }

    gameAdapter_->RenderTurnOnPromptUI(cmdList, cur);
}

void SessionController::RenderBlackout(ID3D12GraphicsCommandList* cmdList) {
    if (!gameAdapter_ || !cmdList) return;

    TvRenderTargetDesc tvDesc{};
    if (!gameAdapter_->GetActiveTvRenderTarget(tvDesc)) {
        return;
    }

    renderer_.ClearTvFboBlack(cmdList, tvDesc);
}

void SessionController::PublishTelemetryIfDue(float deltaSec) {
    telemetryTimer_ += deltaSec;
    if (telemetryTimer_ < 0.5f) return;
    telemetryTimer_ = 0.0f;

    float usedMb = 0.0f;
    float budgetMb = 0.0f;
    VramManager::QueryLocalVramMb(displayTarget_.adapterLuid, usedMb, budgetMb);

    {
        std::lock_guard<std::mutex> lock(configMutex_);
        telemetry_.state = state_.load();
        telemetry_.channel = channel_;
        telemetry_.fps = (telemetry_.state == SessionState::ActivePc) ? currentFps_ : 0.0f;
        telemetry_.captureMs = desktopSource_.GetLastCaptureMs();
        telemetry_.isVirtualDisplay = displayTarget_.isVirtual;
        telemetry_.isFallbackDisplay = displayTarget_.isFallback;
        telemetry_.vramUsageMb = usedMb;
        telemetry_.vramBudgetMb = budgetMb;
    }

    if (ipc_.IsConnected()) {
        ipc_.SendFireAndForget(IpcMessageType::StateChanged, telemetry_);
    }
}

RuntimeConfig SessionController::GetConfig() const {
    std::lock_guard<std::mutex> lock(configMutex_);
    return config_;
}

void SessionController::SetConfig(const RuntimeConfig& cfg) {
    std::lock_guard<std::mutex> lock(configMutex_);
    config_ = cfg;
}

SessionTelemetry SessionController::GetTelemetry() const {
    std::lock_guard<std::mutex> lock(configMutex_);
    return telemetry_;
}

} // namespace santos::core

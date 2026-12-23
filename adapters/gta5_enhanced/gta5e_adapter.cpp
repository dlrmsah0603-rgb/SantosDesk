#include "gta5e_adapter.hpp"
#include "dx12_rt_tracker.hpp"
#include "scripthook_bridge.hpp"
#include "santos/logger.hpp"
#include "santos/pattern_scanner.hpp"

namespace santos::gta5e {

void Gta5EnhancedAdapter::Initialize(HWND gameWindow) {
    gameWindow_ = gameWindow;
    patternsResolved_.store(ResolvePatterns());
}

void Gta5EnhancedAdapter::Shutdown() {
    ClearInterceptedTvTarget();
    skipOriginalTvPass_.store(false);
    gameWindow_ = nullptr;
}

bool Gta5EnhancedAdapter::ResolvePatterns() {
    // TODO(Phase2-RE): Supply verified IDA byte signatures from GTA5_Enhanced.exe dump.
    // Intentionally left empty to guarantee zero fabricated offsets or RAGE hashes.
    constexpr const char* kTvRenderPassPattern     = "";
    constexpr const char* kStreamingBudgetPattern  = "";
    constexpr const char* kActiveChannelPattern    = "";

    HMODULE gameMod = GetModuleHandleW(nullptr);
    if (kTvRenderPassPattern[0] != '\0') {
        tvRenderPassFn_ = PatternScanner::FindPattern(gameMod, kTvRenderPassPattern);
    }
    if (kStreamingBudgetPattern[0] != '\0') {
        streamingBudgetFn_ = PatternScanner::FindPattern(gameMod, kStreamingBudgetPattern);
    }
    if (kActiveChannelPattern[0] != '\0') {
        activeChannelState_ = PatternScanner::FindPattern(gameMod, kActiveChannelPattern);
    }

    const bool ok = (tvRenderPassFn_ != nullptr);
    if (!ok) {
        SANTOS_LOG_INFO("[GTA5E] Running hybrid ScriptHookV + DX12 RT Tracker mode (no hardcoded offsets).");
    }
    return ok;
}

void Gta5EnhancedAdapter::SetInterceptedTvTarget(const TvRenderTargetDesc& desc) {
    std::lock_guard<std::mutex> lock(targetMutex_);
    activeTvTarget_ = desc;
}

void Gta5EnhancedAdapter::ClearInterceptedTvTarget() {
    std::lock_guard<std::mutex> lock(targetMutex_);
    activeTvTarget_ = {};
}

bool Gta5EnhancedAdapter::GetActiveTvRenderTarget(TvRenderTargetDesc& outDesc) {
    {
        std::lock_guard<std::mutex> lock(targetMutex_);
        if (activeTvTarget_.resource && activeTvTarget_.width > 0 && activeTvTarget_.height > 0) {
            outDesc = activeTvTarget_;
            return true;
        }
    }
    return Dx12RtTracker::Instance().ResolveActiveTvTarget(outDesc);
}

void Gta5EnhancedAdapter::SetSkipOriginalTvPass(bool skip) {
    skipOriginalTvPass_.store(skip);
    ScriptHookBridge::Instance().SetSkipOriginalTvPass(skip);
}

bool Gta5EnhancedAdapter::IsOnPcChannel() const {
    return ScriptHookBridge::Instance().IsOnPcChannel();
}

bool Gta5EnhancedAdapter::ShouldRenderTvFbo(SessionState state) const noexcept {
    return (state != SessionState::NoSignal) || ScriptHookBridge::Instance().IsHdmiStandbyActive();
}

void Gta5EnhancedAdapter::RenderTurnOnPromptUI(ID3D12GraphicsCommandList*,
                                               SessionState) {
    // Native help prompts are displayed safely on the ScriptHookV fiber (ScriptHookBridge).
}

void Gta5EnhancedAdapter::ThrottleWorldStreaming(bool throttle) {
    ScriptHookBridge::Instance().SetThrottleStreaming(throttle);
}

void Gta5EnhancedAdapter::PrewarmWorldStreaming() {
    ScriptHookBridge::Instance().RequestPrewarmStreaming();
}

} // namespace santos::gta5e

#include "gta5e_adapter.hpp"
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
        SANTOS_LOG_INFO("[GTA5E] PatternScanner placeholders pending Phase 2 RE; adapter running in stub mode.");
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
    std::lock_guard<std::mutex> lock(targetMutex_);
    if (!activeTvTarget_.resource || activeTvTarget_.width == 0 || activeTvTarget_.height == 0) {
        // TODO(Phase2-RE): Automatically capture indoor TV FBO from intercepted RAGE render target pass.
        return false;
    }
    outDesc = activeTvTarget_;
    return true;
}

void Gta5EnhancedAdapter::SetSkipOriginalTvPass(bool skip) {
    skipOriginalTvPass_.store(skip);
    // TODO(Phase2-RE): Gate original indoor TV broadcast draw pass using tvRenderPassFn_ detour.
}

bool Gta5EnhancedAdapter::IsOnPcChannel() const {
    if (!activeChannelState_) {
        // TODO(Phase2-RE): Read player proximity & selected TV channel ("HDMI 2 / PC").
        return false;
    }
    return false;
}

void Gta5EnhancedAdapter::RenderTurnOnPromptUI(ID3D12GraphicsCommandList*,
                                               SessionState currentState) {
    if (currentState == SessionState::NoSignal && IsOnPcChannel()) {
        // TODO(Phase2-RE): Draw native HUD / minimal ImGui prompt ("[E / F8] 컴퓨터 켜기").
    }
}

void Gta5EnhancedAdapter::ThrottleWorldStreaming(bool throttle) {
    if (!streamingBudgetFn_) {
        SANTOS_LOG_DBG("[GTA5E] ThrottleWorldStreaming(%d) stub (pending Phase 2 RE)", throttle ? 1 : 0);
        return;
    }
    // TODO(Phase2-RE): Adjust RAGE streaming budget while player is in ACTIVE_PC state.
}

void Gta5EnhancedAdapter::PrewarmWorldStreaming() {
    if (!streamingBudgetFn_) {
        SANTOS_LOG_DBG("[GTA5E] PrewarmWorldStreaming() stub (pending Phase 2 RE)");
        return;
    }
    // TODO(Phase2-RE): Trigger open-world streaming pre-warm during SHUTTING_DOWN animation.
}

} // namespace santos::gta5e

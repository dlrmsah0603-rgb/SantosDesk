#include "testhost_adapter.hpp"
#include "santos/logger.hpp"

namespace santos::testhost {

bool TestHostGameAdapter::GetActiveTvRenderTarget(TvRenderTargetDesc& outDesc) {
    if (!tvTarget_.resource || tvTarget_.width == 0 || tvTarget_.height == 0) {
        return false;
    }
    outDesc = tvTarget_;
    return true;
}

void TestHostGameAdapter::SetSkipOriginalTvPass(bool skip) {
    skipOriginalTvPass_ = skip;
}

void TestHostGameAdapter::RenderTurnOnPromptUI(ID3D12GraphicsCommandList*,
                                               SessionState currentState) {
    showTurnOnPrompt_ = (onPcChannel_ && currentState == SessionState::NoSignal);
}

void TestHostGameAdapter::ThrottleWorldStreaming(bool throttle) {
    streamingThrottled_ = throttle;
    if (throttle) {
        prewarmedRecently_ = false;
        SANTOS_LOG_INFO("[TestHostAdapter] Simulated world streaming -> THROTTLED");
    } else {
        SANTOS_LOG_INFO("[TestHostAdapter] Simulated world streaming -> NORMAL");
    }
}

void TestHostGameAdapter::PrewarmWorldStreaming() {
    prewarmedRecently_ = true;
    SANTOS_LOG_INFO("[TestHostAdapter] Simulated world streaming -> PRE-WARM triggered");
}

const char* TestHostGameAdapter::GetStreamingStatusText() const noexcept {
    if (streamingThrottled_) return "Throttled (Active PC)";
    if (prewarmedRecently_)  return "Pre-warmed (Ready for World)";
    return "Normal";
}

} // namespace santos::testhost

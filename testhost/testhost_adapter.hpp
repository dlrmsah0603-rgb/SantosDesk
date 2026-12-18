#pragma once

#include "santos/igame_adapter.hpp"

#include <string>

namespace santos::testhost {

class TestHostGameAdapter final : public IGameAdapter {
public:
    explicit TestHostGameAdapter(HWND hwnd) : hwnd_(hwnd) {}

    const char* GetAdapterId() const noexcept override { return "SantosDesk.TestHost"; }
    HWND        GetGameWindow() const noexcept override { return hwnd_; }

    bool GetActiveTvRenderTarget(TvRenderTargetDesc& outDesc) override;
    void SetSkipOriginalTvPass(bool skip) override;
    bool IsOnPcChannel() const override { return onPcChannel_; }
    void RenderTurnOnPromptUI(ID3D12GraphicsCommandList* cmdList,
                              SessionState currentState) override;
    void ThrottleWorldStreaming(bool throttle) override;
    void PrewarmWorldStreaming() override;

    // TestHost helpers
    void SetTvTarget(const TvRenderTargetDesc& desc) { tvTarget_ = desc; }
    void SetOnPcChannel(bool on) { onPcChannel_ = on; }
    bool ShouldSkipOriginalTvPass() const noexcept { return skipOriginalTvPass_; }
    const char* GetStreamingStatusText() const noexcept;
    bool ShouldShowTurnOnPrompt() const noexcept { return showTurnOnPrompt_; }

private:
    HWND               hwnd_               = nullptr;
    TvRenderTargetDesc tvTarget_{};
    bool               onPcChannel_        = true;
    bool               skipOriginalTvPass_ = false;
    bool               streamingThrottled_ = false;
    bool               prewarmedRecently_  = false;
    bool               showTurnOnPrompt_   = false;
};

} // namespace santos::testhost

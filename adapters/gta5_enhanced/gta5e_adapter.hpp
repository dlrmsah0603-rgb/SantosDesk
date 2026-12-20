#pragma once

#include "santos/igame_adapter.hpp"

#include <atomic>
#include <mutex>

namespace santos::gta5e {

// Layer 3 swappable IGameAdapter implementation for GTA V Enhanced (DX12).
// All engine-specific addresses/hooks remain explicit TODO(Phase2-RE) stubs resolved via PatternScanner.
class Gta5EnhancedAdapter final : public IGameAdapter {
public:
    Gta5EnhancedAdapter() = default;
    ~Gta5EnhancedAdapter() override = default;

    void Initialize(HWND gameWindow);
    void Shutdown();

    const char* GetAdapterId() const noexcept override { return "SantosDesk.Adapter.GTA5E"; }
    HWND        GetGameWindow() const noexcept override { return gameWindow_; }

    bool GetActiveTvRenderTarget(TvRenderTargetDesc& outDesc) override;
    void SetSkipOriginalTvPass(bool skip) override;
    bool IsOnPcChannel() const override;
    void RenderTurnOnPromptUI(ID3D12GraphicsCommandList* cmdList,
                              SessionState currentState) override;
    void ThrottleWorldStreaming(bool throttle) override;
    void PrewarmWorldStreaming() override;

    // Hook bridge for Phase 3 hybrid RT tracker / RE hook.
    void SetInterceptedTvTarget(const TvRenderTargetDesc& desc);
    void ClearInterceptedTvTarget();
    bool ShouldSkipOriginalTvPass() const noexcept { return skipOriginalTvPass_.load(); }
    bool ShouldRenderTvFbo(SessionState state) const noexcept;

private:
    bool ResolvePatterns();

    HWND               gameWindow_ = nullptr;
    std::mutex         targetMutex_;
    TvRenderTargetDesc activeTvTarget_{};

    std::atomic<bool>  skipOriginalTvPass_{false};
    std::atomic<bool>  patternsResolved_{false};

    // TODO(Phase2-RE): Populate via PatternScanner after reversing GTA5_Enhanced.exe
    void* tvRenderPassFn_       = nullptr;
    void* streamingBudgetFn_    = nullptr;
    void* activeChannelState_   = nullptr;
};

} // namespace santos::gta5e

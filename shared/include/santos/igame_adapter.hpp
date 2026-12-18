#pragma once

#include "santos/types.hpp"

#include <d3d12.h>
#include <cstdint>

namespace santos {

struct TvRenderTargetDesc {
    ID3D12Resource*             resource     = nullptr;
    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle    = {};
    D3D12_RESOURCE_STATES       currentState = D3D12_RESOURCE_STATE_COMMON;
    uint32_t                    width        = 0;
    uint32_t                    height       = 0;
    DXGI_FORMAT                 format       = DXGI_FORMAT_R8G8B8A8_UNORM;
};

class IGameAdapter {
public:
    virtual ~IGameAdapter() = default;

    virtual const char* GetAdapterId() const noexcept = 0;
    virtual HWND        GetGameWindow() const noexcept = 0;

    // Retrieves the currently active indoor TV FBO and its tracked DX12 resource state.
    virtual bool GetActiveTvRenderTarget(TvRenderTargetDesc& outDesc) = 0;

    // Toggles skipping the game's original TV broadcast render pass.
    virtual void SetSkipOriginalTvPass(bool skip) = 0;

    // Returns true when player is tuned to the HDMI 2 / PC channel in front of the TV.
    virtual bool IsOnPcChannel() const = 0;

    // Draws minimal in-game prompt ("[E / F8] 컴퓨터 켜기") when appropriate.
    virtual void RenderTurnOnPromptUI(ID3D12GraphicsCommandList* cmdList,
                                      SessionState currentState) = 0;

    // Controls open-world streaming budget (throttled in ActivePc, pre-warmed on exit).
    virtual void ThrottleWorldStreaming(bool throttle) = 0;
    virtual void PrewarmWorldStreaming() = 0;
};

} // namespace santos

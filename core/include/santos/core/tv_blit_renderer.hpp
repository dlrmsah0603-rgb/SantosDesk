#pragma once

#include "santos/igame_adapter.hpp"
#include "santos/ivideo_source.hpp"
#include "santos/types.hpp"

#include <d3d12.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <cstdint>
#include <vector>

namespace D3D12MA {
class Allocator;
class Allocation;
}

namespace santos::core {

// DX12 fullscreen quad blit renderer with:
//   - D3D12MA resource allocation (upload buffers & cursor texture)
//   - Offline-compiled SM 6.0 HLSL shaders (Linear downscale + FSR RCAS + HDR10/sRGB + Cursor)
//   - Disguised loading boot / shutdown / no-signal animation shader
//   - Strict D3D12_RESOURCE_STATES barrier tracking & restoration (RT-pipeline safe)
class TvBlitRenderer {
public:
    TvBlitRenderer() = default;
    ~TvBlitRenderer();

    TvBlitRenderer(const TvBlitRenderer&) = delete;
    TvBlitRenderer& operator=(const TvBlitRenderer&) = delete;

    bool Initialize(ID3D12Device* device, IDXGIAdapter* adapter);
    void Shutdown();
    void ClearBoundSource();

    // Synchronizes the game/host CommandQueue with the cross-API D3D11.4->D3D12 shared fence.
    void PreExecuteSync(ID3D12CommandQueue* cmdQueue, const SharedTextureView& view);

    // Renders either the live desktop texture or boot/shutdown/no-signal animation into TV FBO.
    void RenderToTvFbo(ID3D12GraphicsCommandList* cmdList,
                       const TvRenderTargetDesc& target,
                       SessionState state,
                       float stateProgress,
                       float timeSec,
                       const RuntimeConfig& config,
                       const SharedTextureView* sourceView,
                       const PointerOverlayState* pointerState);

    // Clears the TV FBO to solid black (used when turning TV completely off).
    void ClearTvFboBlack(ID3D12GraphicsCommandList* cmdList,
                         const TvRenderTargetDesc& target);

private:
    bool CreateRootSignature();
    bool EnsurePipelinesForFormat(DXGI_FORMAT rtvFormat);
    bool CreateDescriptorHeaps();
    bool CreateDummyTexture();
    void UpdateSourceSrvIfNeeded(const SharedTextureView& view);
    void UpdateCursorTextureIfNeeded(ID3D12GraphicsCommandList* cmdList, const PointerOverlayState& pointer);

    ID3D12Device*       device_     = nullptr; // non-owning
    D3D12MA::Allocator* allocator_  = nullptr;

    Microsoft::WRL::ComPtr<ID3D12RootSignature>  rootSig_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState>  blitPso_;
    Microsoft::WRL::ComPtr<ID3D12PipelineState>  animPso_;
    DXGI_FORMAT                                  psoFormat_ = DXGI_FORMAT_UNKNOWN;

    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> srvHeap_; // slot 0: source, slot 1: cursor
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> rtvHeap_; // rotating fallback RTVs for multi-target FBOs
    UINT                                         srvIncSize_ = 0;
    UINT                                         rtvIncSize_ = 0;
    UINT                                         rtvSlot_    = 0;

    // Dummy 1x1 transparent fallback texture (keeps SRV slots always valid)
    Microsoft::WRL::ComPtr<ID3D12Resource> dummyTex_;
    D3D12MA::Allocation*                   dummyTexAlloc_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12Resource> dummyUpload_;
    D3D12MA::Allocation*                   dummyUploadAlloc_ = nullptr;
    bool                                   dummyInitialized_ = false;

    // Dynamic cursor RGBA8 texture
    Microsoft::WRL::ComPtr<ID3D12Resource> cursorTex_;
    D3D12MA::Allocation*                   cursorTexAlloc_ = nullptr;
    Microsoft::WRL::ComPtr<ID3D12Resource> cursorUpload_;
    D3D12MA::Allocation*                   cursorUploadAlloc_ = nullptr;
    uint32_t                               cursorTexW_ = 0;
    uint32_t                               cursorTexH_ = 0;
    uint64_t                               uploadedCursorRev_ = 0;
    std::vector<uint8_t>                   cursorRgbaScratch_;

    ID3D12Resource* boundSourceResource_ = nullptr;
    DXGI_FORMAT     boundSourceFormat_   = DXGI_FORMAT_UNKNOWN;
};

} // namespace santos::core

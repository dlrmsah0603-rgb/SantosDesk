#pragma once

#include "santos/types.hpp"

#include <d3d12.h>
#include <cstdint>

namespace santos {

struct SharedTextureView {
    ID3D12Resource* resource      = nullptr;   // DX12 shared texture (non-owning)
    ID3D12Fence*    fence         = nullptr;   // Cross-API D3D11.4 <-> D3D12 fence (non-owning)
    uint64_t        fenceValue    = 0;         // CommandQueue::Wait target before sampling
    uint32_t        width         = 0;         // Raw scanout texture width
    uint32_t        height        = 0;         // Raw scanout texture height
    uint32_t        desktopWidth  = 0;         // Logical desktop width (after rotation)
    uint32_t        desktopHeight = 0;         // Logical desktop height (after rotation)
    uint32_t        rotation      = 1;         // DXGI_MODE_ROTATION (1=Id, 2=90, 3=180, 4=270)
    DXGI_FORMAT     format        = DXGI_FORMAT_B8G8R8A8_UNORM;
};

class IVideoSource {
public:
    virtual ~IVideoSource() = default;

    virtual InputChannel GetChannel() const noexcept = 0;
    virtual const char*  GetDisplayName() const noexcept = 0;

    virtual bool Initialize(ID3D12Device* d3d12Device,
                            const DisplayTargetInfo& targetInfo) = 0;
    virtual void Shutdown() = 0;

    // Captures latest frame into shared texture. Returns true if a new frame was produced.
    virtual bool UpdateFrame(uint32_t timeoutMs) = 0;

    // Zero-copy shared texture view and cross-API fence for DX12 blit renderer.
    virtual SharedTextureView GetSourceTexture() const = 0;

    // Latest OS pointer overlay state (desktop source populates, console source leaves invisible).
    virtual const PointerOverlayState& GetPointerState() const = 0;

    // Input forwarding hook for virtualized sources (e.g., Libretro console input).
    virtual void ProcessInput(const SourceInputEvent& input) = 0;
};

} // namespace santos

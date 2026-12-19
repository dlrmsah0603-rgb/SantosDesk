#pragma once

#include "santos/ivideo_source.hpp"

#include <d3d11_4.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <atomic>
#include <mutex>

namespace santos::core {

// Zero-copy HDMI 2 / PC capture source:
// Independent D3D11.4 device (same adapter LUID) + IDXGIOutputDuplication
// + NT Shared Texture + shared ID3D11Fence <-> ID3D12Fence.
class DesktopDuplicationSource final : public IVideoSource {
public:
    DesktopDuplicationSource() = default;
    ~DesktopDuplicationSource() override;

    InputChannel GetChannel() const noexcept override { return InputChannel::Hdmi2Pc; }
    const char*  GetDisplayName() const noexcept override { return "HDMI 2 / PC (Desktop Duplication)"; }

    bool Initialize(ID3D12Device* d3d12Device,
                    const DisplayTargetInfo& targetInfo) override;
    void Shutdown() override;

    bool UpdateFrame(uint32_t timeoutMs) override;
    SharedTextureView GetSourceTexture() const override;
    const PointerOverlayState& GetPointerState() const override { return pointerState_; }
    void ProcessInput(const SourceInputEvent& input) override;

    ID3D11Device* GetD3D11Device() const noexcept { return d3d11Device_.Get(); }
    float GetLastCaptureMs() const noexcept { return lastCaptureMs_.load(); }
    bool  IsInitialized() const noexcept { return initialized_.load(); }

private:
    bool CreateD3D11DeviceAndDuplication(const DisplayTargetInfo& targetInfo);
    bool RecreateDuplication();
    bool CreateSharedResources(ID3D12Device* d3d12Device, uint32_t width, uint32_t height, DXGI_FORMAT format);
    bool RecreateSharedTextureOnly(uint32_t width, uint32_t height, DXGI_FORMAT format);
    void UpdatePointerInfo(const DXGI_OUTDUPL_FRAME_INFO& frameInfo);

    ID3D12Device* d3d12Device_ = nullptr; // non-owning
    DisplayTargetInfo targetInfo_{};

    Microsoft::WRL::ComPtr<ID3D11Device>           d3d11Device_;
    Microsoft::WRL::ComPtr<ID3D11Device5>          d3d11Device5_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext>    d3d11Context_;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext4>   d3d11Context4_;
    Microsoft::WRL::ComPtr<IDXGIOutput1>           dxgiOutput1_;
    Microsoft::WRL::ComPtr<IDXGIOutputDuplication> duplication_;

    Microsoft::WRL::ComPtr<ID3D11Texture2D> sharedTexD3D11_;
    Microsoft::WRL::ComPtr<ID3D12Resource>  sharedTexD3D12_;

    Microsoft::WRL::ComPtr<ID3D12Fence>     sharedFenceD3D12_;
    Microsoft::WRL::ComPtr<ID3D11Fence>     sharedFenceD3D11_;
    uint64_t                                fenceValue_ = 0;

    uint32_t            width_            = 0;
    uint32_t            height_           = 0;
    uint32_t            desktopWidth_     = 0;
    uint32_t            desktopHeight_    = 0;
    uint32_t            rotation_         = DXGI_MODE_ROTATION_IDENTITY;
    bool                hasCapturedFrame_ = false;
    DXGI_FORMAT         format_           = DXGI_FORMAT_B8G8R8A8_UNORM;
    PointerOverlayState pointerState_{};
    uint64_t            shapeRevision_ = 0;

    std::atomic<bool>   initialized_{false};
    std::atomic<float>  lastCaptureMs_{0.0f};
    mutable std::mutex  mutex_;
};

} // namespace santos::core

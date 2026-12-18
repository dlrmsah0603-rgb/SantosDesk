#pragma once

#include "santos/ivideo_source.hpp"

namespace santos::core {

// Future HDMI 1 / Console emulator video source stub (Libretro core hosting).
class LibretroSource final : public IVideoSource {
public:
    LibretroSource() = default;
    ~LibretroSource() override = default;

    InputChannel GetChannel() const noexcept override { return InputChannel::Hdmi1Console; }
    const char*  GetDisplayName() const noexcept override { return "HDMI 1 / Console (Libretro Stub)"; }

    bool Initialize(ID3D12Device* d3d12Device,
                    const DisplayTargetInfo& targetInfo) override;
    void Shutdown() override;
    bool UpdateFrame(uint32_t timeoutMs) override;
    SharedTextureView GetSourceTexture() const override;
    const PointerOverlayState& GetPointerState() const override { return pointerState_; }
    void ProcessInput(const SourceInputEvent& input) override;

private:
    PointerOverlayState pointerState_{};
};

} // namespace santos::core

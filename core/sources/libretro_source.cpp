#include "santos/core/libretro_source.hpp"

namespace santos::core {

bool LibretroSource::Initialize(ID3D12Device*, const DisplayTargetInfo&) {
    // TODO(Future-Libretro): Load libretro core DLL and create shared DX12 framebuffer texture.
    return false;
}

void LibretroSource::Shutdown() {
    // TODO(Future-Libretro): Unload libretro core and release video/audio buffers.
}

bool LibretroSource::UpdateFrame(uint32_t) {
    // TODO(Future-Libretro): Step retro_run() and signal shared fence.
    return false;
}

SharedTextureView LibretroSource::GetSourceTexture() const {
    return SharedTextureView{};
}

void LibretroSource::ProcessInput(const SourceInputEvent&) {
    // TODO(Future-Libretro): Map SourceInputEvent gamepad snapshot to RETRO_DEVICE_JOYPAD.
}

} // namespace santos::core

#pragma once

#include <d3d12.h>
#include <dxgi1_4.h>

namespace santos::gta5e {

// Hooks IDXGISwapChain3::Present (vtable 8) and ID3D12CommandQueue::ExecuteCommandLists (vtable 10)
// via MinHook using a temporary dummy DX12 device/swapchain to discover vtable addresses safely.
class Dx12Hook {
public:
    static bool Install();
    static void Uninstall();
};

} // namespace santos::gta5e

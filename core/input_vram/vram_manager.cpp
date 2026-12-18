#include "santos/core/vram_manager.hpp"
#include "santos/logger.hpp"

#include <wrl/client.h>

using Microsoft::WRL::ComPtr;

namespace santos::core {

void VramManager::TrimVram(ID3D11Device* d3d11Device) {
    if (!d3d11Device) return;

    ComPtr<IDXGIDevice3> dxgiDevice3;
    if (SUCCEEDED(d3d11Device->QueryInterface(IID_PPV_ARGS(dxgiDevice3.GetAddressOf())))) {
        dxgiDevice3->Trim();
        SANTOS_LOG_INFO("[VRAM] Called IDXGIDevice3::Trim()");
    }
}

bool VramManager::QueryLocalVramMb(LUID adapterLuid, float& outUsageMb, float& outBudgetMb) {
    outUsageMb = 0.0f;
    outBudgetMb = 0.0f;

    ComPtr<IDXGIFactory4> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
        return false;
    }

    ComPtr<IDXGIAdapter3> adapter3;
    if (adapterLuid.LowPart != 0 || adapterLuid.HighPart != 0) {
        if (FAILED(factory->EnumAdapterByLuid(adapterLuid, IID_PPV_ARGS(adapter3.GetAddressOf())))) {
            adapter3.Reset();
        }
    }
    if (!adapter3) {
        ComPtr<IDXGIAdapter1> adapter1;
        if (SUCCEEDED(factory->EnumAdapters1(0, adapter1.GetAddressOf()))) {
            adapter1.As(&adapter3);
        }
    }
    if (!adapter3) return false;

    DXGI_QUERY_VIDEO_MEMORY_INFO info{};
    if (FAILED(adapter3->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info))) {
        return false;
    }

    constexpr float kBytesPerMb = 1024.0f * 1024.0f;
    outUsageMb = static_cast<float>(info.CurrentUsage) / kBytesPerMb;
    outBudgetMb = static_cast<float>(info.Budget) / kBytesPerMb;
    return true;
}

} // namespace santos::core

#pragma once

#include "santos/types.hpp"

#include <windows.h>
#include <d3d11.h>
#include <dxgi1_4.h>

namespace santos::core {

class VramManager {
public:
    // Requests driver trim of unused staging/residency allocations on the D3D11 capture device.
    static void TrimVram(ID3D11Device* d3d11Device);

    // Queries local GPU VRAM usage and budget (MB) for the adapter matching adapterLuid.
    static bool QueryLocalVramMb(LUID adapterLuid, float& outUsageMb, float& outBudgetMb);
};

} // namespace santos::core

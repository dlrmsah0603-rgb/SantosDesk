#pragma once

#include "santos/core/session_controller.hpp"
#include "testhost_adapter.hpp"

#include <d3d12.h>
#include <wrl/client.h>

namespace santos::testhost {

class DebugHud {
public:
    DebugHud() = default;
    ~DebugHud();

    bool Initialize(HWND hwnd, ID3D12Device* device, DXGI_FORMAT rtvFormat, UINT framesInFlight);
    void Shutdown();

    bool HandleWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
    void BeginFrame();
    void BuildUi(core::SessionController& controller, TestHostGameAdapter& adapter);
    void Render(ID3D12GraphicsCommandList* cmdList);

private:
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap> imguiSrvHeap_;
    bool    initialized_          = false;
    uint8_t loadedFontGroup_      = 0xFF;
    int     pendingFontLang_      = -1;
};

} // namespace santos::testhost

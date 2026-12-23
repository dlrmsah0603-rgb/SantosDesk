#pragma once

#include "dx12_rt_tracker.hpp"
#include "gta5e_adapter.hpp"
#include "santos/core/session_controller.hpp"
#include "santos/i18n.hpp"

#include <d3d12.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <atomic>
#include <vector>

namespace santos::gta5e {

// Optional in-game ImGui overlay toggled via F9 (off by default).
// Lets users inspect live offscreen DX12 render targets, lock/save a TV FBO profile,
// monitor ScriptHookV RP state, and toggle debug RP bypass.
class Dx12Inspector {
public:
    Dx12Inspector() = default;
    ~Dx12Inspector();

    Dx12Inspector(const Dx12Inspector&) = delete;
    Dx12Inspector& operator=(const Dx12Inspector&) = delete;

    bool Initialize(HWND gameWindow, ID3D12Device* device, IDXGISwapChain* swapChain);
    void Shutdown();

    void PollToggleHotkey();
    bool IsVisible() const noexcept { return visible_.load(); }
    bool IsProbeAll512Enabled() const noexcept { return probeAll512_.load(); }

    void OnBeforeResizeBuffers();
    void EnsureBackBuffers(IDXGISwapChain* swapChain);
    std::vector<ID3D12Resource*> GetBackBufferPointers() const;

    void RenderIfVisible(IDXGISwapChain* swapChain,
                         ID3D12GraphicsCommandList* cmdList,
                         core::SessionController& session,
                         Gta5EnhancedAdapter& adapter,
                         Dx12RtTracker& tracker);

private:
    static LRESULT CALLBACK SubclassWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);

    HWND              gameWindow_      = nullptr;
    WNDPROC           originalWndProc_ = nullptr;
    ID3D12Device*     device_          = nullptr;
    bool              initialized_     = false;
    std::atomic<bool> visible_{false};
    std::atomic<bool> probeAll512_{false};
    bool              f9Prev_          = false;
    uint8_t           loadedFontGroup_ = 0xFF;

    DXGI_FORMAT       backBufferFormat_ = DXGI_FORMAT_R8G8B8A8_UNORM;
    UINT              bufferCount_      = 0;
    UINT              rtvDescriptorSize_= 0;

    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>         srvHeap_;
    Microsoft::WRL::ComPtr<ID3D12DescriptorHeap>         rtvHeap_;
    std::vector<Microsoft::WRL::ComPtr<ID3D12Resource>>  backBuffers_;
};

} // namespace santos::gta5e

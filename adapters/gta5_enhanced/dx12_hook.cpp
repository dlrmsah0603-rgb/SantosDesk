#include "dx12_hook.hpp"
#include "anticheat_guard.hpp"
#include "gta5e_adapter.hpp"
#include "santos/core/session_controller.hpp"
#include "santos/logger.hpp"

#include <MinHook.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <mutex>

using Microsoft::WRL::ComPtr;

namespace santos::gta5e {

namespace {

using PresentFn             = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ExecuteCommandListsFn = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);

constexpr size_t kSwapChainPresentIndex       = 8;
constexpr size_t kCommandQueueExecuteIndex    = 10;

PresentFn             gOrigPresent             = nullptr;
ExecuteCommandListsFn gOrigExecuteCommandLists = nullptr;
void*                 gPresentTarget           = nullptr;
void*                 gExecuteTarget           = nullptr;

std::mutex                          gInitMutex;
std::atomic<bool>                   gInstalled{false};
std::atomic<bool>                   gSessionReady{false};
ComPtr<ID3D12CommandQueue>          gGameCommandQueue;
ComPtr<ID3D12Device>                gGameDevice;
ComPtr<ID3D12CommandAllocator>      gBlitAllocator;
ComPtr<ID3D12GraphicsCommandList>   gBlitCmdList;
ComPtr<ID3D12Fence>                 gSyncFence;
HANDLE                              gSyncEvent = nullptr;
uint64_t                            gSyncFenceVal = 0;

Gta5EnhancedAdapter                 gAdapter;
core::SessionController             gSession;
std::chrono::high_resolution_clock::time_point gLastFrameTime;

void WaitAuxFence() {
    if (!gGameCommandQueue || !gSyncFence || !gSyncEvent) return;
    const uint64_t val = ++gSyncFenceVal;
    gGameCommandQueue->Signal(gSyncFence.Get(), val);
    gSyncFence->SetEventOnCompletion(val, gSyncEvent);
    WaitForSingleObject(gSyncEvent, 2000);
}

void EnsureAuxPipeline(IDXGISwapChain* swapChain) {
    if (gSessionReady.load() || !gGameCommandQueue) return;
    std::lock_guard<std::mutex> lock(gInitMutex);
    if (gSessionReady.load()) return;

    DXGI_SWAP_CHAIN_DESC sd{};
    if (FAILED(swapChain->GetDesc(&sd))) return;

    if (FAILED(gGameCommandQueue->GetDevice(IID_PPV_ARGS(gGameDevice.GetAddressOf())))) return;

    if (FAILED(gGameDevice->CreateCommandAllocator(
            D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(gBlitAllocator.GetAddressOf())))) {
        return;
    }
    if (FAILED(gGameDevice->CreateCommandList(
            0, D3D12_COMMAND_LIST_TYPE_DIRECT, gBlitAllocator.Get(), nullptr,
            IID_PPV_ARGS(gBlitCmdList.GetAddressOf())))) {
        return;
    }
    gBlitCmdList->Close();

    gGameDevice->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(gSyncFence.GetAddressOf()));
    gSyncEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    gAdapter.Initialize(sd.OutputWindow);
    if (gSession.Initialize(gGameDevice.Get(), nullptr, &gAdapter)) {
        gLastFrameTime = std::chrono::high_resolution_clock::now();
        gSessionReady.store(true);
        SANTOS_LOG_INFO("[GTA5E Hook] SessionController attached to live DX12 device & queue.");
    }
}

void STDMETHODCALLTYPE HookedExecuteCommandLists(ID3D12CommandQueue* queue,
                                                 UINT numLists,
                                                 ID3D12CommandList* const* lists) {
    if (!gGameCommandQueue && queue && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        gGameCommandQueue = queue;
    }
    gOrigExecuteCommandLists(queue, numLists, lists);
}

HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    // Safety guard: never run if an online session starts mid-play
    if (AntiCheatGuard::IsOnlineSessionActive()) {
        SANTOS_LOG_WARN("[GTA5E Hook] Online session detected during Present -> shutting down session");
        if (gSessionReady.exchange(false)) {
            WaitAuxFence();
            gSession.Shutdown();
            gAdapter.Shutdown();
        }
        return gOrigPresent(swapChain, syncInterval, flags);
    }

    EnsureAuxPipeline(swapChain);

    if (gSessionReady.load() && gGameCommandQueue && gBlitAllocator && gBlitCmdList) {
        const auto now = std::chrono::high_resolution_clock::now();
        const float dt = std::chrono::duration<float>(now - gLastFrameTime).count();
        gLastFrameTime = now;

        gSession.Tick(dt);

        // Execute TV FBO Blit only when an indoor TV FBO has been bound by Phase 2 RE hook.
        TvRenderTargetDesc tvDesc{};
        if (gAdapter.GetActiveTvRenderTarget(tvDesc)) {
            if (SUCCEEDED(gBlitAllocator->Reset()) &&
                SUCCEEDED(gBlitCmdList->Reset(gBlitAllocator.Get(), nullptr))) {
                gSession.Render(gBlitCmdList.Get());
                gBlitCmdList->Close();
                gSession.PreExecuteSync(gGameCommandQueue.Get());
                ID3D12CommandList* list[] = {gBlitCmdList.Get()};
                gOrigExecuteCommandLists(gGameCommandQueue.Get(), 1, list);
                WaitAuxFence();
            }
        }
    }

    return gOrigPresent(swapChain, syncInterval, flags);
}

bool AcquireVTableTargets(void*& outPresent, void*& outExecute) {
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = L"SantosDesk_DummyDX12";
    RegisterClassExW(&wc);

    HWND dummyWnd = CreateWindowExW(0, wc.lpszClassName, L"", WS_OVERLAPPEDWINDOW,
                                    0, 0, 16, 16, nullptr, nullptr, wc.hInstance, nullptr);
    if (!dummyWnd) return false;

    bool ok = false;
    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<IDXGISwapChain1> sc1;

    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))) &&
        SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())))) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (SUCCEEDED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(queue.GetAddressOf())))) {
            DXGI_SWAP_CHAIN_DESC1 sd{};
            sd.BufferCount = 2;
            sd.Width = 16;
            sd.Height = 16;
            sd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
            sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
            sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
            sd.SampleDesc.Count = 1;
            if (SUCCEEDED(factory->CreateSwapChainForHwnd(
                    queue.Get(), dummyWnd, &sd, nullptr, nullptr, sc1.GetAddressOf()))) {
                void** scVtable = *reinterpret_cast<void***>(sc1.Get());
                void** qVtable  = *reinterpret_cast<void***>(queue.Get());
                outPresent = scVtable[kSwapChainPresentIndex];
                outExecute = qVtable[kCommandQueueExecuteIndex];
                ok = (outPresent != nullptr && outExecute != nullptr);
            }
        }
    }

    DestroyWindow(dummyWnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return ok;
}

} // namespace

bool Dx12Hook::Install() {
    if (gInstalled.load()) return true;

    if (!AcquireVTableTargets(gPresentTarget, gExecuteTarget)) {
        SANTOS_LOG_ERR("[GTA5E Hook] Failed to acquire DX12 vtable targets");
        return false;
    }

    const MH_STATUS mhInit = MH_Initialize();
    if (mhInit != MH_OK && mhInit != MH_ERROR_ALREADY_INITIALIZED) {
        SANTOS_LOG_ERR("[GTA5E Hook] MH_Initialize failed: %d", static_cast<int>(mhInit));
        return false;
    }

    if (MH_CreateHook(gExecuteTarget, reinterpret_cast<void*>(&HookedExecuteCommandLists),
                      reinterpret_cast<void**>(&gOrigExecuteCommandLists)) != MH_OK ||
        MH_CreateHook(gPresentTarget, reinterpret_cast<void*>(&HookedPresent),
                      reinterpret_cast<void**>(&gOrigPresent)) != MH_OK) {
        SANTOS_LOG_ERR("[GTA5E Hook] MH_CreateHook failed");
        return false;
    }

    if (MH_EnableHook(gExecuteTarget) != MH_OK || MH_EnableHook(gPresentTarget) != MH_OK) {
        SANTOS_LOG_ERR("[GTA5E Hook] MH_EnableHook failed");
        return false;
    }

    gInstalled.store(true);
    SANTOS_LOG_INFO("[GTA5E Hook] Installed Present & ExecuteCommandLists hooks.");
    return true;
}

void Dx12Hook::Uninstall() {
    if (gInstalled.exchange(false)) {
        if (gPresentTarget) {
            MH_DisableHook(gPresentTarget);
            MH_RemoveHook(gPresentTarget);
            gPresentTarget = nullptr;
        }
        if (gExecuteTarget) {
            MH_DisableHook(gExecuteTarget);
            MH_RemoveHook(gExecuteTarget);
            gExecuteTarget = nullptr;
        }
    }

    if (gSessionReady.exchange(false)) {
        WaitAuxFence();
        gSession.Shutdown();
        gAdapter.Shutdown();
    }

    gBlitCmdList.Reset();
    gBlitAllocator.Reset();
    gSyncFence.Reset();
    gGameDevice.Reset();
    gGameCommandQueue.Reset();
    if (gSyncEvent) {
        CloseHandle(gSyncEvent);
        gSyncEvent = nullptr;
    }
}

} // namespace santos::gta5e

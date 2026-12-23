#include "dx12_hook.hpp"
#include "anticheat_guard.hpp"
#include "dx12_inspector.hpp"
#include "dx12_rt_tracker.hpp"
#include "gta5e_adapter.hpp"
#include "scripthook_bridge.hpp"
#include "santos/core/session_controller.hpp"
#include "santos/i18n.hpp"
#include "santos/logger.hpp"

#include <MinHook.h>
#include <wrl/client.h>

#include <atomic>
#include <chrono>
#include <mutex>

using Microsoft::WRL::ComPtr;

namespace santos::gta5e {

namespace {

using PresentFn               = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT);
using ResizeBuffersFn         = HRESULT(STDMETHODCALLTYPE*)(IDXGISwapChain*, UINT, UINT, UINT, DXGI_FORMAT, UINT);
using ExecuteCommandListsFn   = void(STDMETHODCALLTYPE*)(ID3D12CommandQueue*, UINT, ID3D12CommandList* const*);
using CreateRtvFn             = void(STDMETHODCALLTYPE*)(ID3D12Device*, ID3D12Resource*, const D3D12_RENDER_TARGET_VIEW_DESC*, D3D12_CPU_DESCRIPTOR_HANDLE);
using ResourceBarrierFn       = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_RESOURCE_BARRIER*);
using OMSetRenderTargetsFn    = void(STDMETHODCALLTYPE*)(ID3D12GraphicsCommandList*, UINT, const D3D12_CPU_DESCRIPTOR_HANDLE*, BOOL, const D3D12_CPU_DESCRIPTOR_HANDLE*);

// Verified against Windows SDK 10.0.26100.0\um\d3d12.h
constexpr size_t kSwapChainPresentIndex          = 8;
constexpr size_t kSwapChainResizeBuffersIndex    = 13;
constexpr size_t kCommandQueueExecuteIndex       = 10;
constexpr size_t kDeviceCreateRtvIndex           = 20;
constexpr size_t kCmdListResourceBarrierIndex    = 26;
constexpr size_t kCmdListOMSetRenderTargetsIndex = 46;

struct HookTargets {
    void* present          = nullptr;
    void* resizeBuffers    = nullptr;
    void* executeCmdLists  = nullptr;
    void* createRtv        = nullptr;
    void* resourceBarrier  = nullptr;
    void* omSetRtvs        = nullptr;
};

HookTargets            gTargets{};
PresentFn              gOrigPresent            = nullptr;
ResizeBuffersFn        gOrigResizeBuffers      = nullptr;
ExecuteCommandListsFn  gOrigExecuteCmdLists    = nullptr;
CreateRtvFn            gOrigCreateRtv          = nullptr;
ResourceBarrierFn      gOrigResourceBarrier    = nullptr;
OMSetRenderTargetsFn   gOrigOMSetRenderTargets = nullptr;

std::mutex                        gInitMutex;
std::atomic<bool>                 gInstalled{false};
std::atomic<bool>                 gSessionReady{false};
IDXGISwapChain*                   gPrimarySwapChain = nullptr;
ComPtr<ID3D12CommandQueue>        gGameCommandQueue;
ComPtr<ID3D12Device>              gGameDevice;
ComPtr<ID3D12CommandAllocator>    gBlitAllocator;
ComPtr<ID3D12GraphicsCommandList> gBlitCmdList;
ComPtr<ID3D12Fence>               gSyncFence;
HANDLE                            gSyncEvent    = nullptr;
uint64_t                          gSyncFenceVal = 0;

Gta5EnhancedAdapter               gAdapter;
core::SessionController           gSession;
Dx12Inspector                     gInspector;
std::chrono::high_resolution_clock::time_point gLastFrameTime;

void WaitAuxFence() {
    if (!gGameCommandQueue || !gSyncFence || !gSyncEvent) return;
    const uint64_t val = ++gSyncFenceVal;
    gGameCommandQueue->Signal(gSyncFence.Get(), val);
    gSyncFence->SetEventOnCompletion(val, gSyncEvent);
    WaitForSingleObject(gSyncEvent, 2000);
}

void EnsureAuxPipeline(IDXGISwapChain* swapChain) {
    if (gSessionReady.load() || !gGameCommandQueue || !swapChain) return;
    std::lock_guard<std::mutex> lock(gInitMutex);
    if (gSessionReady.load()) return;

    DXGI_SWAP_CHAIN_DESC sd{};
    if (FAILED(swapChain->GetDesc(&sd))) return;
    // Ignore tiny helper/overlay swapchains
    if (sd.BufferDesc.Width < 640 || sd.BufferDesc.Height < 360) return;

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

    Dx12RtTracker::Instance().Initialize();
    gAdapter.Initialize(sd.OutputWindow);
    if (gSession.Initialize(gGameDevice.Get(), nullptr, &gAdapter)) {
        // Initialize F9 inspector AFTER SessionController so WndProc restores in LIFO order.
        gInspector.Initialize(sd.OutputWindow, gGameDevice.Get(), swapChain);
        Dx12RtTracker::Instance().SetBackBuffers(gInspector.GetBackBufferPointers());
        gPrimarySwapChain = swapChain;
        gLastFrameTime = std::chrono::high_resolution_clock::now();
        gSessionReady.store(true);
        SANTOS_LOG_INFO("[GTA5E Hook] Hybrid SessionController + RT Tracker + F9 Inspector attached.");
    }
}

void STDMETHODCALLTYPE HookedExecuteCommandLists(ID3D12CommandQueue* queue,
                                                 UINT numLists,
                                                 ID3D12CommandList* const* lists) {
    if (!gGameCommandQueue && queue && queue->GetDesc().Type == D3D12_COMMAND_LIST_TYPE_DIRECT) {
        gGameCommandQueue = queue;
    }
    gOrigExecuteCmdLists(queue, numLists, lists);
}

void STDMETHODCALLTYPE HookedCreateRenderTargetView(ID3D12Device* device,
                                                    ID3D12Resource* resource,
                                                    const D3D12_RENDER_TARGET_VIEW_DESC* desc,
                                                    D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    gOrigCreateRtv(device, resource, desc, handle);
    Dx12RtTracker::Instance().OnCreateRenderTargetView(resource, desc, handle);
}

void STDMETHODCALLTYPE HookedResourceBarrier(ID3D12GraphicsCommandList* cmdList,
                                             UINT numBarriers,
                                             const D3D12_RESOURCE_BARRIER* barriers) {
    Dx12RtTracker::Instance().OnResourceBarrier(numBarriers, barriers);
    gOrigResourceBarrier(cmdList, numBarriers, barriers);
}

void STDMETHODCALLTYPE HookedOMSetRenderTargets(ID3D12GraphicsCommandList* cmdList,
                                                UINT numRtvs,
                                                const D3D12_CPU_DESCRIPTOR_HANDLE* rtvDescriptors,
                                                BOOL singleHandle,
                                                const D3D12_CPU_DESCRIPTOR_HANDLE* dsvDescriptor) {
    if (!singleHandle) {
        Dx12RtTracker::Instance().OnOMSetRenderTargets(numRtvs, rtvDescriptors);
    }
    gOrigOMSetRenderTargets(cmdList, numRtvs, rtvDescriptors, singleHandle, dsvDescriptor);
}

HRESULT STDMETHODCALLTYPE HookedResizeBuffers(IDXGISwapChain* swapChain,
                                              UINT bufferCount,
                                              UINT width,
                                              UINT height,
                                              DXGI_FORMAT format,
                                              UINT swapChainFlags) {
    if (gSessionReady.load() && swapChain == gPrimarySwapChain) {
        WaitAuxFence();
        gInspector.OnBeforeResizeBuffers();
        Dx12RtTracker::Instance().OnResizeBuffers();
    }
    return gOrigResizeBuffers(swapChain, bufferCount, width, height, format, swapChainFlags);
}

HRESULT STDMETHODCALLTYPE HookedPresent(IDXGISwapChain* swapChain, UINT syncInterval, UINT flags) {
    // Safety guard: never run if an online session starts mid-play
    if (AntiCheatGuard::IsOnlineSessionActive()) {
        if (gSessionReady.exchange(false)) {
            SANTOS_LOG_WARN("[GTA5E Hook] Online session detected during Present -> shutting down session");
            WaitAuxFence();
            gInspector.Shutdown();
            gSession.Shutdown();
            gAdapter.Shutdown();
            Dx12RtTracker::Instance().Shutdown();
            gPrimarySwapChain = nullptr;
        }
        return gOrigPresent(swapChain, syncInterval, flags);
    }

    EnsureAuxPipeline(swapChain);

    if (gSessionReady.load() && swapChain == gPrimarySwapChain &&
        gGameCommandQueue && gBlitAllocator && gBlitCmdList) {
        const auto now = std::chrono::high_resolution_clock::now();
        const float dt = std::chrono::duration<float>(now - gLastFrameTime).count();
        gLastFrameTime = now;

        gInspector.EnsureBackBuffers(swapChain);
        Dx12RtTracker::Instance().SetBackBuffers(gInspector.GetBackBufferPointers());

        auto& shv = ScriptHookBridge::Instance();
        shv.SetSessionState(gSession.GetState());
        if (shv.ConsumePendingPowerOn()) {
            gSession.RequestPowerOn();
        }
        if (shv.ConsumePendingResumePcControl()) {
            if (gSession.GetState() == SessionState::ActivePc && gSession.IsInputCapturePaused()) {
                gSession.SetInputCapturePaused(false);
            }
        }

        gSession.Tick(dt);
        const std::string& cfgLang = gSession.GetConfig().uiLanguage;
        shv.SetUiLanguageOverride((cfgLang.empty() || cfgLang == "auto")
                                      ? -1
                                      : static_cast<int>(santos::i18n::FromCode(cfgLang)));
        if (gSession.ConsumeForceExitToFreeRoam()) {
            shv.ForceExitStandby();
        }
        shv.SetFreeRoamMode(gSession.GetState() == SessionState::ActivePc && gSession.IsInputCapturePaused());
        gInspector.PollToggleHotkey();
        const bool inspectorVisible = gInspector.IsVisible();
        static bool gPausedForInspector = false;
        if (gSession.GetState() == SessionState::ActivePc) {
            if (inspectorVisible && !gPausedForInspector) {
                gSession.SetInputCapturePaused(true);
                gPausedForInspector = true;
            } else if (!inspectorVisible && gPausedForInspector) {
                gSession.SetInputCapturePaused(false);
                gPausedForInspector = false;
            }
        } else {
            gPausedForInspector = false;
        }

        const bool probeAll512 = gInspector.IsProbeAll512Enabled();
        const bool hasManualLock = (Dx12RtTracker::Instance().GetLockedResource() != nullptr);
        const bool wantsTv = gAdapter.ShouldRenderTvFbo(gSession.GetState()) ||
                             (inspectorVisible && (hasManualLock || probeAll512));

        // When turning TV/PC completely off (not switching back to live GTA TV), clear TV FBO to solid black
        // for several frames using both live candidates and the last rendered TV target(s) so no frozen frame remains.
        static bool gPrevWantsTv = false;
        static int  gBlankTvFramesRemaining = 0;
        static std::vector<TvRenderTargetDesc> gLastTvTargets;
        if (gPrevWantsTv && !wantsTv && !shv.IsReopeningGtaTv()) {
            gBlankTvFramesRemaining = 12;
        } else if (wantsTv) {
            gBlankTvFramesRemaining = 0;
        }
        gPrevWantsTv = wantsTv;
        const bool blankTvNow = !wantsTv && (gBlankTvFramesRemaining > 0);

        auto tvTargets = (wantsTv || blankTvNow)
            ? Dx12RtTracker::Instance().ResolveMatchingTvTargets(probeAll512)
            : std::vector<TvRenderTargetDesc>{};
        if (blankTvNow && !gLastTvTargets.empty()) {
            for (const auto& prev : gLastTvTargets) {
                bool dup = false;
                for (const auto& cur : tvTargets) {
                    if (cur.resource == prev.resource) {
                        dup = true;
                        break;
                    }
                }
                if (!dup && prev.resource) {
                    tvTargets.push_back(prev);
                }
            }
        }
        const bool drawTv = wantsTv && !tvTargets.empty();
        const bool clearTvBlack = blankTvNow && !tvTargets.empty();
        const bool drawInspector = inspectorVisible;

        if (drawTv || clearTvBlack || drawInspector) {
            Dx12RtTracker::ScopedInternalRtvGuard guard;
            if (SUCCEEDED(gBlitAllocator->Reset()) &&
                SUCCEEDED(gBlitCmdList->Reset(gBlitAllocator.Get(), nullptr))) {
                if (drawTv) {
                    gLastTvTargets = tvTargets;
                    static uint64_t gLastLogTickMs = 0;
                    static size_t   gLastLogCount  = 0;
                    const uint64_t nowMs = GetTickCount64();
                    if (tvTargets.size() != gLastLogCount || (nowMs - gLastLogTickMs) >= 3000) {
                        gLastLogCount  = tvTargets.size();
                        gLastLogTickMs = nowMs;
                        const auto& t0 = tvTargets.front();
                        SANTOS_LOG_INFO("[GTA5E Hook] Rendering %zu TV FBO target(s) (first=%ux%u fmt=%s state=%s, probeAll512=%d)",
                                        tvTargets.size(),
                                        t0.width, t0.height,
                                        Dx12RtTracker::FormatToShortName(t0.format),
                                        Dx12RtTracker::ResourceStateToShortName(t0.currentState),
                                        probeAll512 ? 1 : 0);
                    }
                    for (const auto& t : tvTargets) {
                        gAdapter.SetInterceptedTvTarget(t);
                        gSession.Render(gBlitCmdList.Get());
                    }
                    gAdapter.ClearInterceptedTvTarget();
                } else if (clearTvBlack) {
                    for (const auto& t : tvTargets) {
                        gAdapter.SetInterceptedTvTarget(t);
                        gSession.RenderBlackout(gBlitCmdList.Get());
                    }
                    gAdapter.ClearInterceptedTvTarget();
                    --gBlankTvFramesRemaining;
                    if (gBlankTvFramesRemaining == 0) {
                        gLastTvTargets.clear();
                    }
                }
                if (drawInspector) {
                    gInspector.RenderIfVisible(
                        swapChain, gBlitCmdList.Get(), gSession, gAdapter, Dx12RtTracker::Instance());
                }
                gBlitCmdList->Close();
                if (drawTv) {
                    gSession.PreExecuteSync(gGameCommandQueue.Get());
                }
                ID3D12CommandList* list[] = {gBlitCmdList.Get()};
                gOrigExecuteCmdLists(gGameCommandQueue.Get(), 1, list);
                WaitAuxFence();
            }
        } else if (blankTvNow) {
            --gBlankTvFramesRemaining;
            if (gBlankTvFramesRemaining == 0) {
                gLastTvTargets.clear();
            }
        }

        const RpSnapshot rp = shv.GetSnapshot();
        const bool tvHintActive = rp.tvScreenDrawTickMs > 0 &&
                                  (GetTickCount64() - rp.tvScreenDrawTickMs) < 500;
        const bool keepTvCandidatesAlive = (gSession.GetState() != SessionState::NoSignal) ||
                                           shv.IsHdmiStandbyActive() ||
                                           (gBlankTvFramesRemaining > 0);
        Dx12RtTracker::Instance().OnEndFrame(tvHintActive, keepTvCandidatesAlive);
    }

    return gOrigPresent(swapChain, syncInterval, flags);
}

bool AcquireVTableTargets(HookTargets& out) {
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
    ComPtr<ID3D12CommandAllocator> alloc;
    ComPtr<ID3D12GraphicsCommandList> cmdList;
    ComPtr<IDXGISwapChain1> sc1;

    if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf()))) &&
        SUCCEEDED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(device.GetAddressOf())))) {
        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (SUCCEEDED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(queue.GetAddressOf()))) &&
            SUCCEEDED(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(alloc.GetAddressOf()))) &&
            SUCCEEDED(device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, alloc.Get(), nullptr, IID_PPV_ARGS(cmdList.GetAddressOf())))) {
            cmdList->Close();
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
                void** scVtable  = *reinterpret_cast<void***>(sc1.Get());
                void** qVtable   = *reinterpret_cast<void***>(queue.Get());
                void** devVtable = *reinterpret_cast<void***>(device.Get());
                void** clVtable  = *reinterpret_cast<void***>(cmdList.Get());

                out.present         = scVtable[kSwapChainPresentIndex];
                out.resizeBuffers   = scVtable[kSwapChainResizeBuffersIndex];
                out.executeCmdLists = qVtable[kCommandQueueExecuteIndex];
                out.createRtv       = devVtable[kDeviceCreateRtvIndex];
                out.resourceBarrier = clVtable[kCmdListResourceBarrierIndex];
                out.omSetRtvs       = clVtable[kCmdListOMSetRenderTargetsIndex];

                ok = out.present && out.resizeBuffers && out.executeCmdLists &&
                     out.createRtv && out.resourceBarrier && out.omSetRtvs;
            }
        }
    }

    DestroyWindow(dummyWnd);
    UnregisterClassW(wc.lpszClassName, wc.hInstance);
    return ok;
}

template <typename Fn>
bool CreateAndEnable(void* target, void* detour, Fn* orig) {
    return MH_CreateHook(target, detour, reinterpret_cast<void**>(orig)) == MH_OK &&
           MH_EnableHook(target) == MH_OK;
}

void DisableAndRemove(void*& target) {
    if (target) {
        MH_DisableHook(target);
        MH_RemoveHook(target);
        target = nullptr;
    }
}

} // namespace

bool Dx12Hook::Install() {
    if (gInstalled.load()) return true;

    if (!AcquireVTableTargets(gTargets)) {
        SANTOS_LOG_ERR("[GTA5E Hook] Failed to acquire DX12 vtable targets");
        return false;
    }

    const MH_STATUS mhInit = MH_Initialize();
    if (mhInit != MH_OK && mhInit != MH_ERROR_ALREADY_INITIALIZED) {
        SANTOS_LOG_ERR("[GTA5E Hook] MH_Initialize failed: %d", static_cast<int>(mhInit));
        return false;
    }

    const bool ok =
        CreateAndEnable(gTargets.executeCmdLists, reinterpret_cast<void*>(&HookedExecuteCommandLists), &gOrigExecuteCmdLists) &&
        CreateAndEnable(gTargets.createRtv,       reinterpret_cast<void*>(&HookedCreateRenderTargetView), &gOrigCreateRtv) &&
        CreateAndEnable(gTargets.resourceBarrier, reinterpret_cast<void*>(&HookedResourceBarrier), &gOrigResourceBarrier) &&
        CreateAndEnable(gTargets.omSetRtvs,       reinterpret_cast<void*>(&HookedOMSetRenderTargets), &gOrigOMSetRenderTargets) &&
        CreateAndEnable(gTargets.resizeBuffers,   reinterpret_cast<void*>(&HookedResizeBuffers), &gOrigResizeBuffers) &&
        CreateAndEnable(gTargets.present,         reinterpret_cast<void*>(&HookedPresent), &gOrigPresent);

    if (!ok) {
        SANTOS_LOG_ERR("[GTA5E Hook] Failed to create/enable one or more DX12 hooks");
        DisableAndRemove(gTargets.present);
        DisableAndRemove(gTargets.resizeBuffers);
        DisableAndRemove(gTargets.omSetRtvs);
        DisableAndRemove(gTargets.resourceBarrier);
        DisableAndRemove(gTargets.createRtv);
        DisableAndRemove(gTargets.executeCmdLists);
        return false;
    }

    gInstalled.store(true);
    SANTOS_LOG_INFO("[GTA5E Hook] Installed 6 DX12 hooks (Present, ResizeBuffers, ExecuteCmdLists, CreateRTV, Barrier, OMSetRTVs).");
    return true;
}

void Dx12Hook::Uninstall() {
    if (gInstalled.exchange(false)) {
        DisableAndRemove(gTargets.present);
        DisableAndRemove(gTargets.resizeBuffers);
        DisableAndRemove(gTargets.omSetRtvs);
        DisableAndRemove(gTargets.resourceBarrier);
        DisableAndRemove(gTargets.createRtv);
        DisableAndRemove(gTargets.executeCmdLists);
    }

    if (gSessionReady.exchange(false)) {
        WaitAuxFence();
        // LIFO teardown: Inspector restores WndProc before SessionController removes its hook.
        gInspector.Shutdown();
        gSession.Shutdown();
        gAdapter.Shutdown();
        Dx12RtTracker::Instance().Shutdown();
    }

    gPrimarySwapChain = nullptr;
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

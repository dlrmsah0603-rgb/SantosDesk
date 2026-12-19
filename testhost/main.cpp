#include "debug_hud.hpp"
#include "testhost_adapter.hpp"
#include "santos/core/session_controller.hpp"
#include "santos/logger.hpp"

#include <windows.h>
#include <d3d12.h>
#include <d3dcompiler.h>
#include <dxgi1_4.h>
#include <wrl/client.h>

#include <algorithm>
#include <chrono>
#include <memory>

#pragma comment(lib, "d3dcompiler.lib")

using Microsoft::WRL::ComPtr;

namespace {

constexpr UINT kFrameCount = 2;
constexpr UINT kTvWidth    = 1280;
constexpr UINT kTvHeight   = 720;

// Simple inline HLSL for rendering the offscreen 1280x720 TV FBO onto a centered bezel quad
constexpr char kTvDisplayShader[] = R"HLSL(
Texture2D<float4> gTvTex : register(t0);
SamplerState gSamp : register(s0);

struct VSOut {
    float4 pos : SV_Position;
    float2 uv  : TEXCOORD0;
};

VSOut VSMain(uint id : SV_VertexID) {
    static const float2 corners[6] = {
        float2(-0.56f,  0.58f), float2( 0.86f,  0.58f), float2(-0.56f, -0.58f),
        float2(-0.56f, -0.58f), float2( 0.86f,  0.58f), float2( 0.86f, -0.58f)
    };
    static const float2 uvs[6] = {
        float2(0.0f, 0.0f), float2(1.0f, 0.0f), float2(0.0f, 1.0f),
        float2(0.0f, 1.0f), float2(1.0f, 0.0f), float2(1.0f, 1.0f)
    };
    VSOut o;
    o.pos = float4(corners[id], 0.0f, 1.0f);
    o.uv  = uvs[id];
    return o;
}

float4 PSMain(VSOut i) : SV_Target {
    return gTvTex.SampleLevel(gSamp, i.uv, 0);
}
)HLSL";

struct TestHostApp {
    HWND hwnd = nullptr;
    UINT width = 1600;
    UINT height = 900;

    ComPtr<IDXGIFactory4>        factory;
    ComPtr<IDXGIAdapter1>        adapter;
    ComPtr<ID3D12Device>         device;
    ComPtr<ID3D12CommandQueue>   cmdQueue;
    ComPtr<IDXGISwapChain3>      swapChain;
    ComPtr<ID3D12DescriptorHeap> rtvHeap;
    UINT                         rtvIncSize = 0;
    ComPtr<ID3D12Resource>       backBuffers[kFrameCount];
    ComPtr<ID3D12CommandAllocator> cmdAllocs[kFrameCount];
    ComPtr<ID3D12GraphicsCommandList> cmdList;

    ComPtr<ID3D12Fence> fence;
    HANDLE              fenceEvent = nullptr;
    UINT64              fenceValues[kFrameCount]{};
    UINT                frameIndex = 0;

    // Offscreen 1280x720 Virtual TV FBO
    ComPtr<ID3D12Resource>       tvFbo;
    ComPtr<ID3D12DescriptorHeap> tvRtvHeap;
    ComPtr<ID3D12DescriptorHeap> tvSrvHeap;

    // Main-viewport TV quad pipeline
    ComPtr<ID3D12RootSignature> tvRootSig;
    ComPtr<ID3D12PipelineState> tvPso;

    std::unique_ptr<santos::testhost::TestHostGameAdapter> gameAdapter;
    santos::core::SessionController session;
    santos::testhost::DebugHud hud;
    bool running = true;

    void WaitForGpu() {
        if (!cmdQueue || !fence || !fenceEvent) return;
        const UINT64 val = ++fenceValues[frameIndex];
        cmdQueue->Signal(fence.Get(), val);
        fence->SetEventOnCompletion(val, fenceEvent);
        WaitForSingleObject(fenceEvent, INFINITE);
    }

    void MoveToNextFrame() {
        const UINT64 currentVal = fenceValues[frameIndex];
        cmdQueue->Signal(fence.Get(), currentVal);
        frameIndex = swapChain->GetCurrentBackBufferIndex();
        if (fence->GetCompletedValue() < fenceValues[frameIndex]) {
            fence->SetEventOnCompletion(fenceValues[frameIndex], fenceEvent);
            WaitForSingleObject(fenceEvent, INFINITE);
        }
        fenceValues[frameIndex] = currentVal + 1;
    }

    void ReleaseBackBuffers() {
        for (auto& bb : backBuffers) bb.Reset();
    }

    void CreateBackBufferRtvs() {
        D3D12_CPU_DESCRIPTOR_HANDLE h = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        for (UINT i = 0; i < kFrameCount; ++i) {
            swapChain->GetBuffer(i, IID_PPV_ARGS(backBuffers[i].GetAddressOf()));
            device->CreateRenderTargetView(backBuffers[i].Get(), nullptr, h);
            h.ptr += rtvIncSize;
        }
    }

    bool CreateTvResources() {
        D3D12_HEAP_PROPERTIES heap{};
        heap.Type = D3D12_HEAP_TYPE_DEFAULT;

        D3D12_RESOURCE_DESC desc{};
        desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        desc.Width = kTvWidth;
        desc.Height = kTvHeight;
        desc.DepthOrArraySize = 1;
        desc.MipLevels = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Flags = D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET;

        D3D12_CLEAR_VALUE cv{};
        cv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        cv.Color[0] = 0.02f;
        cv.Color[1] = 0.03f;
        cv.Color[2] = 0.07f;
        cv.Color[3] = 1.0f;

        if (FAILED(device->CreateCommittedResource(
                &heap, D3D12_HEAP_FLAG_NONE, &desc,
                D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, &cv,
                IID_PPV_ARGS(tvFbo.GetAddressOf())))) {
            return false;
        }

        D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
        rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvDesc.NumDescriptors = 1;
        device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(tvRtvHeap.GetAddressOf()));
        device->CreateRenderTargetView(tvFbo.Get(), nullptr, tvRtvHeap->GetCPUDescriptorHandleForHeapStart());

        D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
        srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
        srvDesc.NumDescriptors = 1;
        srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
        device->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(tvSrvHeap.GetAddressOf()));
        device->CreateShaderResourceView(tvFbo.Get(), nullptr, tvSrvHeap->GetCPUDescriptorHandleForHeapStart());

        // Build simple root sig + PSO to draw the TV FBO on main viewport
        D3D12_DESCRIPTOR_RANGE range{};
        range.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
        range.NumDescriptors = 1;
        range.BaseShaderRegister = 0;

        D3D12_ROOT_PARAMETER param{};
        param.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
        param.DescriptorTable.NumDescriptorRanges = 1;
        param.DescriptorTable.pDescriptorRanges = &range;
        param.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_STATIC_SAMPLER_DESC samp{};
        samp.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
        samp.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
        samp.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

        D3D12_ROOT_SIGNATURE_DESC rsDesc{};
        rsDesc.NumParameters = 1;
        rsDesc.pParameters = &param;
        rsDesc.NumStaticSamplers = 1;
        rsDesc.pStaticSamplers = &samp;
        rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

        ComPtr<ID3DBlob> sigBlob, errBlob;
        if (FAILED(D3D12SerializeRootSignature(&rsDesc, D3D_ROOT_SIGNATURE_VERSION_1,
                                               sigBlob.GetAddressOf(), errBlob.GetAddressOf()))) {
            return false;
        }
        if (FAILED(device->CreateRootSignature(0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
                                               IID_PPV_ARGS(tvRootSig.GetAddressOf())))) {
            return false;
        }

        ComPtr<ID3DBlob> vsBlob, psBlob;
        if (FAILED(D3DCompile(kTvDisplayShader, sizeof(kTvDisplayShader) - 1, nullptr, nullptr, nullptr,
                              "VSMain", "vs_5_0", 0, 0, vsBlob.GetAddressOf(), errBlob.GetAddressOf()))) {
            return false;
        }
        if (FAILED(D3DCompile(kTvDisplayShader, sizeof(kTvDisplayShader) - 1, nullptr, nullptr, nullptr,
                              "PSMain", "ps_5_0", 0, 0, psBlob.GetAddressOf(), errBlob.GetAddressOf()))) {
            return false;
        }

        D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
        pso.pRootSignature = tvRootSig.Get();
        pso.VS = {vsBlob->GetBufferPointer(), vsBlob->GetBufferSize()};
        pso.PS = {psBlob->GetBufferPointer(), psBlob->GetBufferSize()};
        pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
        pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
        pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
        pso.SampleMask = UINT_MAX;
        pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
        pso.NumRenderTargets = 1;
        pso.RTVFormats[0] = DXGI_FORMAT_R8G8B8A8_UNORM;
        pso.SampleDesc.Count = 1;
        return SUCCEEDED(device->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(tvPso.GetAddressOf())));
    }

    bool InitDx12() {
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) return false;

        // Pick first hardware adapter
        for (UINT i = 0; factory->EnumAdapters1(i, adapter.GetAddressOf()) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 ad{};
            adapter->GetDesc1(&ad);
            if ((ad.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) == 0 &&
                SUCCEEDED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_12_0, IID_PPV_ARGS(device.GetAddressOf())))) {
                break;
            }
            adapter.Reset();
        }
        if (!device) return false;

        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        if (FAILED(device->CreateCommandQueue(&qd, IID_PPV_ARGS(cmdQueue.GetAddressOf())))) return false;

        DXGI_SWAP_CHAIN_DESC1 scd{};
        scd.BufferCount = kFrameCount;
        scd.Width = width;
        scd.Height = height;
        scd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        scd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        scd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
        scd.SampleDesc.Count = 1;

        ComPtr<IDXGISwapChain1> sc1;
        if (FAILED(factory->CreateSwapChainForHwnd(cmdQueue.Get(), hwnd, &scd, nullptr, nullptr, sc1.GetAddressOf()))) {
            return false;
        }
        sc1.As(&swapChain);
        frameIndex = swapChain->GetCurrentBackBufferIndex();

        D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
        rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
        rtvDesc.NumDescriptors = kFrameCount;
        device->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(rtvHeap.GetAddressOf()));
        rtvIncSize = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
        CreateBackBufferRtvs();

        for (UINT i = 0; i < kFrameCount; ++i) {
            device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(cmdAllocs[i].GetAddressOf()));
        }
        device->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, cmdAllocs[0].Get(), nullptr,
                                  IID_PPV_ARGS(cmdList.GetAddressOf()));
        cmdList->Close();

        device->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(fence.GetAddressOf()));
        fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        fenceValues[frameIndex] = 1;

        return CreateTvResources();
    }

    void OnResize(UINT newW, UINT newH) {
        if (!swapChain || newW == 0 || newH == 0) return;
        WaitForGpu();
        ReleaseBackBuffers();
        swapChain->ResizeBuffers(kFrameCount, newW, newH, DXGI_FORMAT_R8G8B8A8_UNORM, 0);
        width = newW;
        height = newH;
        frameIndex = swapChain->GetCurrentBackBufferIndex();
        CreateBackBufferRtvs();
    }

    void RenderFrame(float deltaSec) {
        session.Tick(deltaSec);

        cmdAllocs[frameIndex]->Reset();
        cmdList->Reset(cmdAllocs[frameIndex].Get(), nullptr);

        // 1. Render SantosDesk Core into offscreen 1280x720 TV FBO
        session.Render(cmdList.Get());

        // 2. Render main viewport ("living room" background + virtual TV quad + ImGui HUD)
        D3D12_RESOURCE_BARRIER toRt{};
        toRt.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        toRt.Transition.pResource = backBuffers[frameIndex].Get();
        toRt.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        toRt.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        toRt.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &toRt);

        D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += static_cast<SIZE_T>(frameIndex) * rtvIncSize;

        const float clearColor[4] = {0.06f, 0.08f, 0.12f, 1.0f};
        cmdList->ClearRenderTargetView(rtv, clearColor, 0, nullptr);
        cmdList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

        D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(width), static_cast<float>(height), 0.0f, 1.0f};
        D3D12_RECT sc{0, 0, static_cast<LONG>(width), static_cast<LONG>(height)};
        cmdList->RSSetViewports(1, &vp);
        cmdList->RSSetScissorRects(1, &sc);

        ID3D12DescriptorHeap* tvHeaps[] = {tvSrvHeap.Get()};
        cmdList->SetDescriptorHeaps(1, tvHeaps);
        cmdList->SetGraphicsRootSignature(tvRootSig.Get());
        cmdList->SetGraphicsRootDescriptorTable(0, tvSrvHeap->GetGPUDescriptorHandleForHeapStart());
        cmdList->SetPipelineState(tvPso.Get());
        cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        cmdList->DrawInstanced(6, 1, 0, 0);

        hud.BeginFrame();
        hud.BuildUi(session, *gameAdapter);
        hud.Render(cmdList.Get());

        D3D12_RESOURCE_BARRIER toPresent = toRt;
        toPresent.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        toPresent.Transition.StateAfter = D3D12_RESOURCE_STATE_PRESENT;
        cmdList->ResourceBarrier(1, &toPresent);

        cmdList->Close();

        // Sync cross-API shared fence before submitting command list
        session.PreExecuteSync(cmdQueue.Get());

        ID3D12CommandList* lists[] = {cmdList.Get()};
        cmdQueue->ExecuteCommandLists(1, lists);
        swapChain->Present(1, 0);
        MoveToNextFrame();
    }
};

TestHostApp* gApp = nullptr;

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (gApp && gApp->hud.HandleWndProc(hwnd, msg, wParam, lParam)) {
        return 1;
    }
    switch (msg) {
        case WM_SIZE:
            if (gApp && wParam != SIZE_MINIMIZED) {
                gApp->OnResize(LOWORD(lParam), HIWORD(lParam));
            }
            return 0;
        case WM_DESTROY:
            if (gApp) gApp->running = false;
            PostQuitMessage(0);
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    santos::Logger::Instance().InitializeFileLog("testhost");
    SANTOS_LOG_INFO("=== SantosDesk.TestHost starting ===");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_CLASSDC;
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.lpszClassName = L"SantosDesk_TestHostClass";
    RegisterClassExW(&wc);

    TestHostApp app;
    gApp = &app;

    RECT wr{0, 0, static_cast<LONG>(app.width), static_cast<LONG>(app.height)};
    AdjustWindowRect(&wr, WS_OVERLAPPEDWINDOW, FALSE);
    app.hwnd = CreateWindowExW(
        0, wc.lpszClassName,
        L"SantosDesk TestHost — Virtual TV FBO (DX12)",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        wr.right - wr.left, wr.bottom - wr.top,
        nullptr, nullptr, hInst, nullptr);
    if (!app.hwnd) return 1;

    if (!app.InitDx12()) {
        SANTOS_LOG_ERR("[TestHost] Failed to initialize DX12");
        return 2;
    }

    app.gameAdapter = std::make_unique<santos::testhost::TestHostGameAdapter>(app.hwnd);
    santos::TvRenderTargetDesc tvDesc{};
    tvDesc.resource = app.tvFbo.Get();
    tvDesc.rtvHandle = app.tvRtvHeap->GetCPUDescriptorHandleForHeapStart();
    tvDesc.currentState = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    tvDesc.width = kTvWidth;
    tvDesc.height = kTvHeight;
    tvDesc.format = DXGI_FORMAT_R8G8B8A8_UNORM;
    app.gameAdapter->SetTvTarget(tvDesc);

    app.hud.Initialize(app.hwnd, app.device.Get(), DXGI_FORMAT_R8G8B8A8_UNORM, kFrameCount);
    app.session.Initialize(app.device.Get(), app.adapter.Get(), app.gameAdapter.get());

    ShowWindow(app.hwnd, nCmdShow);
    UpdateWindow(app.hwnd);

    auto prevTime = std::chrono::high_resolution_clock::now();
    MSG msg{};
    while (app.running) {
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        if (!app.running) break;

        const auto now = std::chrono::high_resolution_clock::now();
        const float dt = std::clamp(
            std::chrono::duration<float>(now - prevTime).count(), 0.0001f, 0.1f);
        prevTime = now;

        app.RenderFrame(dt);
    }

    app.WaitForGpu();
    app.session.Shutdown();
    app.hud.Shutdown();
    if (app.fenceEvent) CloseHandle(app.fenceEvent);
    gApp = nullptr;

    SANTOS_LOG_INFO("=== SantosDesk.TestHost exited ===");
    return 0;
}

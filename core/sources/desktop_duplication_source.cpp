#include "santos/core/desktop_duplication_source.hpp"
#include "santos/logger.hpp"

#include <chrono>
#include <vector>

using Microsoft::WRL::ComPtr;

namespace santos::core {

DesktopDuplicationSource::~DesktopDuplicationSource() {
    Shutdown();
}

bool DesktopDuplicationSource::Initialize(ID3D12Device* d3d12Device,
                                          const DisplayTargetInfo& targetInfo) {
    Shutdown();
    if (!d3d12Device) return false;

    d3d12Device_ = d3d12Device;
    targetInfo_ = targetInfo;

    if (!CreateD3D11DeviceAndDuplication(targetInfo)) {
        Shutdown();
        return false;
    }

    DXGI_OUTDUPL_DESC dd{};
    duplication_->GetDesc(&dd);
    const uint32_t w = dd.ModeDesc.Width > 0 ? dd.ModeDesc.Width : 1920;
    const uint32_t h = dd.ModeDesc.Height > 0 ? dd.ModeDesc.Height : 1080;
    const DXGI_FORMAT fmt = dd.ModeDesc.Format != DXGI_FORMAT_UNKNOWN
        ? dd.ModeDesc.Format
        : DXGI_FORMAT_B8G8R8A8_UNORM;

    if (!CreateSharedResources(d3d12Device, w, h, fmt)) {
        Shutdown();
        return false;
    }

    initialized_.store(true);
    SANTOS_LOG_INFO("[DupSource] Initialized zero-copy bridge %ux%u fmt=%u (virtual=%d fallback=%d)",
                    w, h, static_cast<unsigned>(fmt), targetInfo.isVirtual ? 1 : 0, targetInfo.isFallback ? 1 : 0);
    return true;
}

void DesktopDuplicationSource::Shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    initialized_.store(false);

    duplication_.Reset();
    dxgiOutput1_.Reset();
    sharedFenceD3D11_.Reset();
    sharedFenceD3D12_.Reset();
    sharedTexD3D11_.Reset();
    sharedTexD3D12_.Reset();
    d3d11Context4_.Reset();
    d3d11Context_.Reset();
    d3d11Device5_.Reset();
    d3d11Device_.Reset();
    d3d12Device_ = nullptr;
    fenceValue_ = 0;
    width_ = 0;
    height_ = 0;
    pointerState_ = {};
}

bool DesktopDuplicationSource::CreateD3D11DeviceAndDuplication(const DisplayTargetInfo& targetInfo) {
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory)))) {
        SANTOS_LOG_ERR("[DupSource] CreateDXGIFactory1 failed");
        return false;
    }

    ComPtr<IDXGIAdapter1> matchedAdapter;
    ComPtr<IDXGIOutput> matchedOutput;

    // Match exact adapter LUID first
    ComPtr<IDXGIAdapter1> adapter;
    for (UINT a = 0; factory->EnumAdapters1(a, &adapter) != DXGI_ERROR_NOT_FOUND; ++a) {
        DXGI_ADAPTER_DESC1 desc{};
        adapter->GetDesc1(&desc);
        const bool luidMatch =
            (desc.AdapterLuid.LowPart == targetInfo.adapterLuid.LowPart) &&
            (desc.AdapterLuid.HighPart == targetInfo.adapterLuid.HighPart);
        if (luidMatch) {
            matchedAdapter = adapter;
            if (FAILED(adapter->EnumOutputs(targetInfo.outputIndex, &matchedOutput))) {
                adapter->EnumOutputs(0, &matchedOutput);
            }
            break;
        }
        adapter.Reset();
    }

    // Fallback to first adapter with an attached output
    if (!matchedAdapter || !matchedOutput) {
        factory->EnumAdapters1(0, &matchedAdapter);
        if (matchedAdapter) {
            matchedAdapter->EnumOutputs(0, &matchedOutput);
        }
    }

    if (!matchedAdapter || !matchedOutput) {
        SANTOS_LOG_ERR("[DupSource] No matching DXGI adapter/output found");
        return false;
    }

    const D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_1,
        D3D_FEATURE_LEVEL_11_0
    };
    D3D_FEATURE_LEVEL chosen = D3D_FEATURE_LEVEL_11_0;
    const UINT flags = D3D11_CREATE_DEVICE_BGRA_SUPPORT;

    HRESULT hr = D3D11CreateDevice(
        matchedAdapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, flags,
        featureLevels, static_cast<UINT>(_countof(featureLevels)),
        D3D11_SDK_VERSION,
        d3d11Device_.GetAddressOf(), &chosen, d3d11Context_.GetAddressOf());
    if (FAILED(hr)) {
        SANTOS_LOG_ERR("[DupSource] D3D11CreateDevice failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    if (FAILED(d3d11Device_.As(&d3d11Device5_)) || FAILED(d3d11Context_.As(&d3d11Context4_))) {
        SANTOS_LOG_ERR("[DupSource] Failed to query ID3D11Device5 / ID3D11DeviceContext4 (Win10/11 required)");
        return false;
    }

    if (FAILED(matchedOutput.As(&dxgiOutput1_))) {
        SANTOS_LOG_ERR("[DupSource] Failed to query IDXGIOutput1");
        return false;
    }

    return RecreateDuplication();
}

bool DesktopDuplicationSource::RecreateDuplication() {
    duplication_.Reset();
    if (!dxgiOutput1_ || !d3d11Device_) return false;

    const HRESULT hr = dxgiOutput1_->DuplicateOutput(d3d11Device_.Get(), duplication_.GetAddressOf());
    if (FAILED(hr)) {
        SANTOS_LOG_WARN("[DupSource] DuplicateOutput failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }
    return true;
}

bool DesktopDuplicationSource::CreateSharedResources(ID3D12Device* d3d12Device,
                                                     uint32_t width,
                                                     uint32_t height,
                                                     DXGI_FORMAT format) {
    width_ = width;
    height_ = height;
    format_ = format;

    // 1. D3D11 shared texture with NT handle (NO keyed mutex when synchronizing with shared Fence!)
    D3D11_TEXTURE2D_DESC td{};
    td.Width = width;
    td.Height = height;
    td.MipLevels = 1;
    td.ArraySize = 1;
    td.Format = format;
    td.SampleDesc.Count = 1;
    td.Usage = D3D11_USAGE_DEFAULT;
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = D3D11_RESOURCE_MISC_SHARED | D3D11_RESOURCE_MISC_SHARED_NTHANDLE;

    HRESULT hr = d3d11Device_->CreateTexture2D(&td, nullptr, sharedTexD3D11_.GetAddressOf());
    if (FAILED(hr)) {
        SANTOS_LOG_ERR("[DupSource] CreateTexture2D(shared) failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    ComPtr<IDXGIResource1> dxgiRes;
    if (FAILED(sharedTexD3D11_.As(&dxgiRes))) {
        return false;
    }

    HANDLE texHandle = nullptr;
    hr = dxgiRes->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ, nullptr, &texHandle);
    if (FAILED(hr) || !texHandle) {
        SANTOS_LOG_ERR("[DupSource] CreateSharedHandle(tex) failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    hr = d3d12Device->OpenSharedHandle(texHandle, IID_PPV_ARGS(sharedTexD3D12_.GetAddressOf()));
    CloseHandle(texHandle);
    if (FAILED(hr)) {
        SANTOS_LOG_ERR("[DupSource] DX12 OpenSharedHandle(tex) failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    // 2. Shared DX12 <-> D3D11.4 Fence
    hr = d3d12Device->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(sharedFenceD3D12_.GetAddressOf()));
    if (FAILED(hr)) {
        SANTOS_LOG_ERR("[DupSource] DX12 CreateFence(SHARED) failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    HANDLE fenceHandle = nullptr;
    hr = d3d12Device->CreateSharedHandle(sharedFenceD3D12_.Get(), nullptr, GENERIC_ALL, nullptr, &fenceHandle);
    if (FAILED(hr) || !fenceHandle) {
        SANTOS_LOG_ERR("[DupSource] DX12 CreateSharedHandle(fence) failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    hr = d3d11Device5_->OpenSharedFence(fenceHandle, IID_PPV_ARGS(sharedFenceD3D11_.GetAddressOf()));
    CloseHandle(fenceHandle);
    if (FAILED(hr)) {
        SANTOS_LOG_ERR("[DupSource] D3D11.4 OpenSharedFence failed: 0x%08X", static_cast<unsigned>(hr));
        return false;
    }

    fenceValue_ = 0;
    return true;
}

void DesktopDuplicationSource::UpdatePointerInfo(const DXGI_OUTDUPL_FRAME_INFO& frameInfo) {
    if (frameInfo.LastMouseUpdateTime.QuadPart > 0) {
        pointerState_.visible = frameInfo.PointerPosition.Visible != FALSE;
        pointerState_.x = frameInfo.PointerPosition.Position.x;
        pointerState_.y = frameInfo.PointerPosition.Position.y;
    }

    if (frameInfo.PointerShapeBufferSize > 0 && duplication_) {
        std::vector<uint8_t> buf(frameInfo.PointerShapeBufferSize);
        UINT required = 0;
        DXGI_OUTDUPL_POINTER_SHAPE_INFO shapeInfo{};
        const HRESULT hr = duplication_->GetFramePointerShape(
            frameInfo.PointerShapeBufferSize, buf.data(), &required, &shapeInfo);
        if (SUCCEEDED(hr)) {
            pointerState_.width = shapeInfo.Width;
            pointerState_.height = shapeInfo.Height;
            pointerState_.pitch = shapeInfo.Pitch;
            pointerState_.shapeType = shapeInfo.Type;
            pointerState_.shapeBytes = std::move(buf);
            pointerState_.shapeRevision = ++shapeRevision_;
        }
    }
}

bool DesktopDuplicationSource::UpdateFrame(uint32_t timeoutMs) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (!initialized_.load() || !sharedTexD3D11_ || !sharedFenceD3D11_) {
        return false;
    }
    if (!duplication_) {
        if (!RecreateDuplication()) {
            return false;
        }
    }

    const auto t0 = std::chrono::high_resolution_clock::now();

    ComPtr<IDXGIResource> desktopRes;
    DXGI_OUTDUPL_FRAME_INFO frameInfo{};
    const HRESULT hr = duplication_->AcquireNextFrame(timeoutMs, &frameInfo, desktopRes.GetAddressOf());

    if (hr == DXGI_ERROR_WAIT_TIMEOUT) {
        return false;
    }
    if (hr == DXGI_ERROR_ACCESS_LOST || hr == DXGI_ERROR_INVALID_CALL) {
        SANTOS_LOG_WARN("[DupSource] Duplication access lost (0x%08X); recreating...", static_cast<unsigned>(hr));
        RecreateDuplication();
        return false;
    }
    if (FAILED(hr)) {
        return false;
    }

    UpdatePointerInfo(frameInfo);

    bool produced = false;
    if (desktopRes) {
        ComPtr<ID3D11Texture2D> desktopTex;
        if (SUCCEEDED(desktopRes.As(&desktopTex))) {
            d3d11Context_->CopyResource(sharedTexD3D11_.Get(), desktopTex.Get());
            const uint64_t nextVal = ++fenceValue_;
            d3d11Context4_->Signal(sharedFenceD3D11_.Get(), nextVal);
            d3d11Context_->Flush();
            produced = true;
        }
    }

    duplication_->ReleaseFrame();

    const auto t1 = std::chrono::high_resolution_clock::now();
    const float ms = std::chrono::duration<float, std::milli>(t1 - t0).count();
    lastCaptureMs_.store(ms);
    return produced;
}

SharedTextureView DesktopDuplicationSource::GetSourceTexture() const {
    std::lock_guard<std::mutex> lock(mutex_);
    SharedTextureView view{};
    view.resource = sharedTexD3D12_.Get();
    view.fence = sharedFenceD3D12_.Get();
    view.fenceValue = fenceValue_;
    view.width = width_;
    view.height = height_;
    view.format = format_;
    return view;
}

void DesktopDuplicationSource::ProcessInput(const SourceInputEvent&) {
    // Desktop duplication uses native OS mouse/keyboard input on the isolated virtual monitor.
}

} // namespace santos::core

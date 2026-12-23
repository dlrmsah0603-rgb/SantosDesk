#include "santos/core/tv_blit_renderer.hpp"
#include "santos/logger.hpp"

#include "tv_quad_vs.h"
#include "tv_blit_rcas_ps.h"
#include "tv_boot_anim_ps.h"

#include <D3D12MemAlloc.h>
#include <dxgi1_4.h>

#include <algorithm>
#include <cstring>

using Microsoft::WRL::ComPtr;

namespace santos::core {

namespace {

struct alignas(16) BlitConstants {
    float sourceSize[2];
    float targetSize[2];
    float rcasEnabled;
    float rcasSharpness;
    float hdrOutput;
    float hdrPaperWhiteNits;
    float cursorRect[4];
    float cursorVisible;
    float rotation;
    float pad[2];
};

struct alignas(16) AnimConstants {
    float state;
    float progress;
    float timeSec;
    float aspect;
};

UINT Align256(UINT v) {
    return (v + 255u) & ~255u;
}

void ReleaseAlloc(D3D12MA::Allocation*& alloc) {
    if (alloc) {
        alloc->Release();
        alloc = nullptr;
    }
}

void ConvertPointerShapeToRgba(const PointerOverlayState& p, std::vector<uint8_t>& outRgba) {
    if (p.width == 0 || p.height == 0 || p.shapeBytes.empty()) {
        outRgba.assign(4, 0);
        return;
    }

    const uint32_t w = p.width;
    const uint32_t h = (p.shapeType == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME) ? (p.height / 2) : p.height;
    if (h == 0) {
        outRgba.assign(4, 0);
        return;
    }

    outRgba.assign(static_cast<size_t>(w) * h * 4, 0);

    if (p.shapeType == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_COLOR) {
        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* src = p.shapeBytes.data() + static_cast<size_t>(y) * p.pitch;
            uint8_t* dst = outRgba.data() + static_cast<size_t>(y) * w * 4;
            for (uint32_t x = 0; x < w; ++x) {
                if (static_cast<size_t>(y) * p.pitch + x * 4 + 3 >= p.shapeBytes.size()) break;
                // BGRA -> RGBA
                dst[x * 4 + 0] = src[x * 4 + 2];
                dst[x * 4 + 1] = src[x * 4 + 1];
                dst[x * 4 + 2] = src[x * 4 + 0];
                dst[x * 4 + 3] = src[x * 4 + 3];
            }
        }
    } else if (p.shapeType == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MASKED_COLOR) {
        for (uint32_t y = 0; y < h; ++y) {
            const uint8_t* src = p.shapeBytes.data() + static_cast<size_t>(y) * p.pitch;
            uint8_t* dst = outRgba.data() + static_cast<size_t>(y) * w * 4;
            for (uint32_t x = 0; x < w; ++x) {
                if (static_cast<size_t>(y) * p.pitch + x * 4 + 3 >= p.shapeBytes.size()) break;
                const uint8_t mask = src[x * 4 + 3];
                dst[x * 4 + 0] = src[x * 4 + 2];
                dst[x * 4 + 1] = src[x * 4 + 1];
                dst[x * 4 + 2] = src[x * 4 + 0];
                dst[x * 4 + 3] = (mask == 0) ? 255 : 0;
            }
        }
    } else if (p.shapeType == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME) {
        for (uint32_t y = 0; y < h; ++y) {
            const size_t andRowOffset = static_cast<size_t>(y) * p.pitch;
            const size_t xorRowOffset = static_cast<size_t>(y + h) * p.pitch;
            uint8_t* dst = outRgba.data() + static_cast<size_t>(y) * w * 4;
            for (uint32_t x = 0; x < w; ++x) {
                const size_t byteIdx = x / 8;
                const uint8_t bit = static_cast<uint8_t>(0x80u >> (x % 8));
                if (xorRowOffset + byteIdx >= p.shapeBytes.size()) break;
                const bool andBit = (p.shapeBytes[andRowOffset + byteIdx] & bit) != 0;
                const bool xorBit = (p.shapeBytes[xorRowOffset + byteIdx] & bit) != 0;
                if (!andBit && !xorBit) {
                    dst[x * 4 + 0] = 0;
                    dst[x * 4 + 1] = 0;
                    dst[x * 4 + 2] = 0;
                    dst[x * 4 + 3] = 255;
                } else if (!andBit && xorBit) {
                    dst[x * 4 + 0] = 255;
                    dst[x * 4 + 1] = 255;
                    dst[x * 4 + 2] = 255;
                    dst[x * 4 + 3] = 255;
                } else if (andBit && xorBit) {
                    // Inverted cursor fallback -> crisp white outline
                    dst[x * 4 + 0] = 255;
                    dst[x * 4 + 1] = 255;
                    dst[x * 4 + 2] = 255;
                    dst[x * 4 + 3] = 220;
                }
            }
        }
    }
}

} // namespace

TvBlitRenderer::~TvBlitRenderer() {
    Shutdown();
}

bool TvBlitRenderer::Initialize(ID3D12Device* device, IDXGIAdapter* adapter) {
    Shutdown();
    if (!device) return false;
    device_ = device;

    ComPtr<IDXGIAdapter> resolvedAdapter = adapter;
    if (!resolvedAdapter) {
        ComPtr<IDXGIFactory4> factory;
        if (SUCCEEDED(CreateDXGIFactory1(IID_PPV_ARGS(factory.GetAddressOf())))) {
            const LUID luid = device->GetAdapterLuid();
            factory->EnumAdapterByLuid(luid, IID_PPV_ARGS(resolvedAdapter.GetAddressOf()));
        }
    }

    if (resolvedAdapter) {
        D3D12MA::ALLOCATOR_DESC allocDesc{};
        allocDesc.pDevice = device_;
        allocDesc.pAdapter = resolvedAdapter.Get();
        if (FAILED(D3D12MA::CreateAllocator(&allocDesc, &allocator_))) {
            SANTOS_LOG_WARN("[Renderer] D3D12MA::CreateAllocator failed; check adapter/device.");
            return false;
        }
    } else {
        SANTOS_LOG_ERR("[Renderer] Failed to resolve IDXGIAdapter for D3D12MA.");
        return false;
    }

    if (!CreateRootSignature() || !CreateDescriptorHeaps() || !CreateDummyTexture()) {
        Shutdown();
        return false;
    }

    if (!EnsurePipelinesForFormat(DXGI_FORMAT_R8G8B8A8_UNORM)) {
        Shutdown();
        return false;
    }

    SANTOS_LOG_INFO("[Renderer] Initialized DX12 TV Blit Renderer (SM 6.0 + D3D12MA + FSR RCAS)");
    return true;
}

void TvBlitRenderer::Shutdown() {
    cursorUpload_.Reset();
    ReleaseAlloc(cursorUploadAlloc_);
    cursorTex_.Reset();
    ReleaseAlloc(cursorTexAlloc_);

    dummyUpload_.Reset();
    ReleaseAlloc(dummyUploadAlloc_);
    dummyTex_.Reset();
    ReleaseAlloc(dummyTexAlloc_);

    blitPso_.Reset();
    animPso_.Reset();
    rootSig_.Reset();
    srvHeap_.Reset();
    rtvHeap_.Reset();

    if (allocator_) {
        allocator_->Release();
        allocator_ = nullptr;
    }

    device_ = nullptr;
    psoFormat_ = DXGI_FORMAT_UNKNOWN;
    boundSourceResource_ = nullptr;
    boundSourceFormat_ = DXGI_FORMAT_UNKNOWN;
    dummyInitialized_ = false;
    cursorTexW_ = 0;
    cursorTexH_ = 0;
    uploadedCursorRev_ = 0;
}

bool TvBlitRenderer::CreateRootSignature() {
    D3D12_DESCRIPTOR_RANGE srvRange{};
    srvRange.RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    srvRange.NumDescriptors = 2; // t0: desktop, t1: cursor
    srvRange.BaseShaderRegister = 0;
    srvRange.RegisterSpace = 0;
    srvRange.OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_ROOT_PARAMETER params[2]{};
    // param 0: 16x 32-bit root constants (b0) — fits BlitConstants (16 floats) & AnimConstants (4 floats)
    params[0].ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    params[0].Constants.ShaderRegister = 0;
    params[0].Constants.RegisterSpace = 0;
    params[0].Constants.Num32BitValues = 16;
    params[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    // param 1: SRV table (t0, t1)
    params[1].ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    params[1].DescriptorTable.NumDescriptorRanges = 1;
    params[1].DescriptorTable.pDescriptorRanges = &srvRange;
    params[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_STATIC_SAMPLER_DESC sampler{};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ShaderRegister = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;

    D3D12_ROOT_SIGNATURE_DESC rsDesc{};
    rsDesc.NumParameters = 2;
    rsDesc.pParameters = params;
    rsDesc.NumStaticSamplers = 1;
    rsDesc.pStaticSamplers = &sampler;
    rsDesc.Flags = D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT;

    ComPtr<ID3DBlob> sigBlob;
    ComPtr<ID3DBlob> errBlob;
    const HRESULT hr = D3D12SerializeRootSignature(
        &rsDesc, D3D_ROOT_SIGNATURE_VERSION_1, sigBlob.GetAddressOf(), errBlob.GetAddressOf());
    if (FAILED(hr)) {
        if (errBlob) {
            SANTOS_LOG_ERR("[Renderer] RootSig error: %s",
                           static_cast<const char*>(errBlob->GetBufferPointer()));
        }
        return false;
    }

    return SUCCEEDED(device_->CreateRootSignature(
        0, sigBlob->GetBufferPointer(), sigBlob->GetBufferSize(),
        IID_PPV_ARGS(rootSig_.GetAddressOf())));
}

bool TvBlitRenderer::EnsurePipelinesForFormat(DXGI_FORMAT rtvFormat) {
    if (blitPso_ && animPso_ && psoFormat_ == rtvFormat) {
        return true;
    }

    D3D12_GRAPHICS_PIPELINE_STATE_DESC pso{};
    pso.pRootSignature = rootSig_.Get();
    pso.VS = {kTvQuadVS, sizeof(kTvQuadVS)};
    pso.PS = {kTvBlitRcasPS, sizeof(kTvBlitRcasPS)};
    pso.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    pso.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    pso.RasterizerState.DepthClipEnable = FALSE;
    pso.BlendState.RenderTarget[0].RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    pso.SampleMask = UINT_MAX;
    pso.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    pso.NumRenderTargets = 1;
    pso.RTVFormats[0] = rtvFormat;
    pso.SampleDesc.Count = 1;

    ComPtr<ID3D12PipelineState> newBlit;
    if (FAILED(device_->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(newBlit.GetAddressOf())))) {
        SANTOS_LOG_ERR("[Renderer] Failed to create Blit PSO for fmt=%u", static_cast<unsigned>(rtvFormat));
        return false;
    }

    pso.PS = {kTvBootAnimPS, sizeof(kTvBootAnimPS)};
    ComPtr<ID3D12PipelineState> newAnim;
    if (FAILED(device_->CreateGraphicsPipelineState(&pso, IID_PPV_ARGS(newAnim.GetAddressOf())))) {
        SANTOS_LOG_ERR("[Renderer] Failed to create Anim PSO for fmt=%u", static_cast<unsigned>(rtvFormat));
        return false;
    }

    blitPso_ = std::move(newBlit);
    animPso_ = std::move(newAnim);
    psoFormat_ = rtvFormat;
    return true;
}

bool TvBlitRenderer::CreateDescriptorHeaps() {
    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = 2;
    srvDesc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device_->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(srvHeap_.GetAddressOf())))) {
        return false;
    }
    srvIncSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);

    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = 16;
    if (FAILED(device_->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(rtvHeap_.GetAddressOf())))) {
        return false;
    }
    rtvIncSize_ = device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    rtvSlot_ = 0;
    return true;
}

bool TvBlitRenderer::CreateDummyTexture() {
    D3D12_RESOURCE_DESC td{};
    td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    td.Width = 1;
    td.Height = 1;
    td.DepthOrArraySize = 1;
    td.MipLevels = 1;
    td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    td.SampleDesc.Count = 1;
    td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

    D3D12MA::ALLOCATION_DESC allocDesc{};
    allocDesc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
    if (FAILED(allocator_->CreateResource(
            &allocDesc, &td, D3D12_RESOURCE_STATE_COPY_DEST, nullptr,
            &dummyTexAlloc_, IID_PPV_ARGS(dummyTex_.GetAddressOf())))) {
        return false;
    }

    D3D12_RESOURCE_DESC ub{};
    ub.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    ub.Width = 256;
    ub.Height = 1;
    ub.DepthOrArraySize = 1;
    ub.MipLevels = 1;
    ub.SampleDesc.Count = 1;
    ub.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

    allocDesc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
    if (FAILED(allocator_->CreateResource(
            &allocDesc, &ub, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
            &dummyUploadAlloc_, IID_PPV_ARGS(dummyUpload_.GetAddressOf())))) {
        return false;
    }

    void* mapped = nullptr;
    if (SUCCEEDED(dummyUpload_->Map(0, nullptr, &mapped))) {
        std::memset(mapped, 0, 256);
        dummyUpload_->Unmap(0, nullptr);
    }

    // Bind dummy SRV to both slots 0 and 1 initially
    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;

    D3D12_CPU_DESCRIPTOR_HANDLE h0 = srvHeap_->GetCPUDescriptorHandleForHeapStart();
    device_->CreateShaderResourceView(dummyTex_.Get(), &srv, h0);
    h0.ptr += srvIncSize_;
    device_->CreateShaderResourceView(dummyTex_.Get(), &srv, h0);
    return true;
}

void TvBlitRenderer::ClearBoundSource() {
    if (device_ && srvHeap_ && dummyTex_) {
        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;
        device_->CreateShaderResourceView(dummyTex_.Get(), &srv, srvHeap_->GetCPUDescriptorHandleForHeapStart());
    }
    boundSourceResource_ = nullptr;
    boundSourceFormat_ = DXGI_FORMAT_UNKNOWN;
}

void TvBlitRenderer::UpdateSourceSrvIfNeeded(const SharedTextureView& view) {
    if (!view.resource) return;
    if (boundSourceResource_ == view.resource && boundSourceFormat_ == view.format) {
        return;
    }

    D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
    srv.Format = view.format;
    srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    srv.Texture2D.MipLevels = 1;

    device_->CreateShaderResourceView(view.resource, &srv, srvHeap_->GetCPUDescriptorHandleForHeapStart());
    boundSourceResource_ = view.resource;
    boundSourceFormat_ = view.format;
}

void TvBlitRenderer::UpdateCursorTextureIfNeeded(ID3D12GraphicsCommandList* cmdList,
                                                 const PointerOverlayState& pointer) {
    if (!pointer.visible || pointer.shapeBytes.empty() || pointer.width == 0 || pointer.height == 0) {
        return;
    }
    if (pointer.shapeRevision == uploadedCursorRev_) {
        return;
    }

    const uint32_t w = pointer.width;
    const uint32_t h = (pointer.shapeType == DXGI_OUTDUPL_POINTER_SHAPE_TYPE_MONOCHROME)
        ? (pointer.height / 2)
        : pointer.height;
    if (w == 0 || h == 0) return;

    ConvertPointerShapeToRgba(pointer, cursorRgbaScratch_);

    const UINT rowPitch = Align256(w * 4);
    const UINT uploadBytes = rowPitch * h;

    if (!cursorTex_ || cursorTexW_ != w || cursorTexH_ != h) {
        cursorUpload_.Reset();
        ReleaseAlloc(cursorUploadAlloc_);
        cursorTex_.Reset();
        ReleaseAlloc(cursorTexAlloc_);

        D3D12_RESOURCE_DESC td{};
        td.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
        td.Width = w;
        td.Height = h;
        td.DepthOrArraySize = 1;
        td.MipLevels = 1;
        td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        td.SampleDesc.Count = 1;
        td.Layout = D3D12_TEXTURE_LAYOUT_UNKNOWN;

        D3D12MA::ALLOCATION_DESC allocDesc{};
        allocDesc.HeapType = D3D12_HEAP_TYPE_DEFAULT;
        if (FAILED(allocator_->CreateResource(
                &allocDesc, &td, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, nullptr,
                &cursorTexAlloc_, IID_PPV_ARGS(cursorTex_.GetAddressOf())))) {
            return;
        }

        D3D12_RESOURCE_DESC ub{};
        ub.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        ub.Width = uploadBytes;
        ub.Height = 1;
        ub.DepthOrArraySize = 1;
        ub.MipLevels = 1;
        ub.SampleDesc.Count = 1;
        ub.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;

        allocDesc.HeapType = D3D12_HEAP_TYPE_UPLOAD;
        if (FAILED(allocator_->CreateResource(
                &allocDesc, &ub, D3D12_RESOURCE_STATE_GENERIC_READ, nullptr,
                &cursorUploadAlloc_, IID_PPV_ARGS(cursorUpload_.GetAddressOf())))) {
            return;
        }

        cursorTexW_ = w;
        cursorTexH_ = h;

        D3D12_SHADER_RESOURCE_VIEW_DESC srv{};
        srv.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        srv.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
        srv.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
        srv.Texture2D.MipLevels = 1;

        D3D12_CPU_DESCRIPTOR_HANDLE h1 = srvHeap_->GetCPUDescriptorHandleForHeapStart();
        h1.ptr += srvIncSize_;
        device_->CreateShaderResourceView(cursorTex_.Get(), &srv, h1);
    }

    uint8_t* mapped = nullptr;
    if (SUCCEEDED(cursorUpload_->Map(0, nullptr, reinterpret_cast<void**>(&mapped)))) {
        for (uint32_t y = 0; y < h; ++y) {
            std::memcpy(mapped + static_cast<size_t>(y) * rowPitch,
                        cursorRgbaScratch_.data() + static_cast<size_t>(y) * w * 4,
                        static_cast<size_t>(w) * 4);
        }
        cursorUpload_->Unmap(0, nullptr);
    }

    D3D12_RESOURCE_BARRIER toCopy{};
    toCopy.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toCopy.Transition.pResource = cursorTex_.Get();
    toCopy.Transition.StateBefore = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    toCopy.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_DEST;
    toCopy.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    cmdList->ResourceBarrier(1, &toCopy);

    D3D12_TEXTURE_COPY_LOCATION dst{};
    dst.pResource = cursorTex_.Get();
    dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    dst.SubresourceIndex = 0;

    D3D12_TEXTURE_COPY_LOCATION src{};
    src.pResource = cursorUpload_.Get();
    src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    src.PlacedFootprint.Offset = 0;
    src.PlacedFootprint.Footprint.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    src.PlacedFootprint.Footprint.Width = w;
    src.PlacedFootprint.Footprint.Height = h;
    src.PlacedFootprint.Footprint.Depth = 1;
    src.PlacedFootprint.Footprint.RowPitch = rowPitch;

    cmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

    D3D12_RESOURCE_BARRIER toSrv = toCopy;
    toSrv.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
    toSrv.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    cmdList->ResourceBarrier(1, &toSrv);

    uploadedCursorRev_ = pointer.shapeRevision;
}

void TvBlitRenderer::PreExecuteSync(ID3D12CommandQueue* cmdQueue, const SharedTextureView& view) {
    if (cmdQueue && view.fence && view.fenceValue > 0) {
        cmdQueue->Wait(view.fence, view.fenceValue);
    }
}

void TvBlitRenderer::RenderToTvFbo(ID3D12GraphicsCommandList* cmdList,
                                   const TvRenderTargetDesc& target,
                                   SessionState state,
                                   float stateProgress,
                                   float timeSec,
                                   const RuntimeConfig& config,
                                   const SharedTextureView* sourceView,
                                   const PointerOverlayState* pointerState) {
    if (!cmdList || !target.resource || target.width == 0 || target.height == 0) {
        return;
    }
    if (!EnsurePipelinesForFormat(target.format)) {
        return;
    }

    if (!dummyInitialized_ && dummyTex_ && dummyUpload_) {
        D3D12_TEXTURE_COPY_LOCATION dst{};
        dst.pResource = dummyTex_.Get();
        dst.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        D3D12_TEXTURE_COPY_LOCATION src{};
        src.pResource = dummyUpload_.Get();
        src.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        src.PlacedFootprint.Footprint = {DXGI_FORMAT_R8G8B8A8_UNORM, 1, 1, 1, 256};
        cmdList->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);

        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = dummyTex_.Get();
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &b);
        dummyInitialized_ = true;
    }

    const bool hasLiveSource = (state == SessionState::ActivePc) && sourceView && sourceView->resource;
    if (hasLiveSource) {
        UpdateSourceSrvIfNeeded(*sourceView);
        if (pointerState) {
            UpdateCursorTextureIfNeeded(cmdList, *pointerState);
        }
    }

    // 1. Transition TV FBO -> RENDER_TARGET (RT-pipeline safe tracking)
    const bool needsBarrier = (target.currentState != D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (needsBarrier) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = target.resource;
        b.Transition.StateBefore = target.currentState;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &b);
    }

    // Use provided RTV handle or allocate a unique rotating slot in our internal heap
    // so rendering multiple ring-buffer targets in one command list never clobbers descriptors.
    D3D12_CPU_DESCRIPTOR_HANDLE rtv = target.rtvHandle;
    if (rtv.ptr == 0) {
        rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += static_cast<SIZE_T>(rtvSlot_) * rtvIncSize_;
        rtvSlot_ = (rtvSlot_ + 1u) % 16u;
        D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = target.format;
        rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device_->CreateRenderTargetView(target.resource, &rtvDesc, rtv);
    }

    D3D12_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(target.width), static_cast<float>(target.height), 0.0f, 1.0f};
    D3D12_RECT scissor{0, 0, static_cast<LONG>(target.width), static_cast<LONG>(target.height)};

    cmdList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);
    cmdList->RSSetViewports(1, &vp);
    cmdList->RSSetScissorRects(1, &scissor);

    ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
    cmdList->SetDescriptorHeaps(1, heaps);
    cmdList->SetGraphicsRootSignature(rootSig_.Get());
    cmdList->SetGraphicsRootDescriptorTable(1, srvHeap_->GetGPUDescriptorHandleForHeapStart());
    cmdList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    if (hasLiveSource) {
        BlitConstants cb{};
        const uint32_t logicalW = sourceView->desktopWidth > 0 ? sourceView->desktopWidth : sourceView->width;
        const uint32_t logicalH = sourceView->desktopHeight > 0 ? sourceView->desktopHeight : sourceView->height;
        const float srcW = static_cast<float>(std::max(1u, logicalW));
        const float srcH = static_cast<float>(std::max(1u, logicalH));
        cb.sourceSize[0] = srcW;
        cb.sourceSize[1] = srcH;
        cb.targetSize[0] = static_cast<float>(target.width);
        cb.targetSize[1] = static_cast<float>(target.height);
        cb.rcasEnabled = config.rcasEnabled ? 1.0f : 0.0f;
        cb.rcasSharpness = config.rcasSharpness;
        cb.hdrOutput = config.hdrOutput ? 1.0f : 0.0f;
        cb.hdrPaperWhiteNits = config.hdrPaperWhiteNits;
        cb.rotation = static_cast<float>(sourceView->rotation);

        if (pointerState && pointerState->visible && cursorTexW_ > 0 && cursorTexH_ > 0) {
            cb.cursorVisible = 1.0f;
            cb.cursorRect[0] = static_cast<float>(pointerState->x) / srcW;
            cb.cursorRect[1] = static_cast<float>(pointerState->y) / srcH;
            cb.cursorRect[2] = static_cast<float>(cursorTexW_) / srcW;
            cb.cursorRect[3] = static_cast<float>(cursorTexH_) / srcH;
        }

        cmdList->SetPipelineState(blitPso_.Get());
        cmdList->SetGraphicsRoot32BitConstants(0, 16, &cb, 0);
    } else {
        AnimConstants ac{};
        ac.state = static_cast<float>(state);
        ac.progress = stateProgress;
        ac.timeSec = timeSec;
        ac.aspect = static_cast<float>(target.width) / static_cast<float>(std::max(1u, target.height));

        cmdList->SetPipelineState(animPso_.Get());
        cmdList->SetGraphicsRoot32BitConstants(0, 4, &ac, 0);
    }

    cmdList->DrawInstanced(3, 1, 0, 0);

    // 2. Restore exact prior DX12 resource state
    if (needsBarrier) {
        D3D12_RESOURCE_BARRIER restore{};
        restore.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        restore.Transition.pResource = target.resource;
        restore.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        restore.Transition.StateAfter = target.currentState;
        restore.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &restore);
    }
}

void TvBlitRenderer::ClearTvFboBlack(ID3D12GraphicsCommandList* cmdList,
                                     const TvRenderTargetDesc& target) {
    if (!cmdList || !device_ || !rtvHeap_ || !target.resource ||
        target.width == 0 || target.height == 0) {
        return;
    }

    const bool needsBarrier = (target.currentState != D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (needsBarrier) {
        D3D12_RESOURCE_BARRIER b{};
        b.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        b.Transition.pResource = target.resource;
        b.Transition.StateBefore = target.currentState;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &b);
    }

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = target.rtvHandle;
    if (rtv.ptr == 0) {
        rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
        rtv.ptr += static_cast<SIZE_T>(rtvSlot_) * rtvIncSize_;
        rtvSlot_ = (rtvSlot_ + 1u) % 16u;
        D3D12_RENDER_TARGET_VIEW_DESC rtvDesc{};
        rtvDesc.Format = target.format;
        rtvDesc.ViewDimension = D3D12_RTV_DIMENSION_TEXTURE2D;
        device_->CreateRenderTargetView(target.resource, &rtvDesc, rtv);
    }

    constexpr float kBlack[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    cmdList->ClearRenderTargetView(rtv, kBlack, 0, nullptr);

    if (needsBarrier) {
        D3D12_RESOURCE_BARRIER restore{};
        restore.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        restore.Transition.pResource = target.resource;
        restore.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
        restore.Transition.StateAfter = target.currentState;
        restore.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        cmdList->ResourceBarrier(1, &restore);
    }
}

} // namespace santos::core

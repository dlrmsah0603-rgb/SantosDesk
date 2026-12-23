#pragma once

#include "santos/igame_adapter.hpp"

#include <d3d12.h>

#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace santos::gta5e {

struct TrackedRenderTarget {
    ID3D12Resource*       resource       = nullptr; // Non-owning pointer; never AddRef'd
    uint32_t              width          = 0;
    uint32_t              height         = 0;
    DXGI_FORMAT           format         = DXGI_FORMAT_UNKNOWN;
    D3D12_RESOURCE_STATES lastState      = D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
    uint64_t              lastSeenFrame  = 0;
    uint32_t              bindsThisFrame = 0;
    uint32_t              bindsLastFrame = 0;
    uint32_t              probeHitCount  = 0;
    int                   autoScore      = 0;
};

struct SavedTvProfile {
    bool        valid  = false;
    uint32_t    width  = 0;
    uint32_t    height = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

// Tracks candidate offscreen color RenderTargets seen via DX12 RTV creation,
// OMSetRenderTargets binds, and ResourceBarrier transitions.
class Dx12RtTracker {
public:
    static Dx12RtTracker& Instance();

    // Thread-local guard preventing internal TvBlitRenderer / Dx12Inspector calls
    // from polluting the tracked candidate table.
    struct ScopedInternalRtvGuard {
        ScopedInternalRtvGuard();
        ~ScopedInternalRtvGuard();
        ScopedInternalRtvGuard(const ScopedInternalRtvGuard&) = delete;
        ScopedInternalRtvGuard& operator=(const ScopedInternalRtvGuard&) = delete;
    };

    static bool IsInternalCall() noexcept;

    Dx12RtTracker(const Dx12RtTracker&) = delete;
    Dx12RtTracker& operator=(const Dx12RtTracker&) = delete;

    void Initialize();
    void Shutdown();

    void SetBackBuffers(const std::vector<ID3D12Resource*>& buffers);
    void OnResizeBuffers();

    void OnCreateRenderTargetView(ID3D12Resource* resource,
                                  const D3D12_RENDER_TARGET_VIEW_DESC* desc,
                                  D3D12_CPU_DESCRIPTOR_HANDLE handle);
    void OnOMSetRenderTargets(UINT numRtvs, const D3D12_CPU_DESCRIPTOR_HANDLE* rtvDescriptors);
    void OnResourceBarrier(UINT numBarriers, const D3D12_RESOURCE_BARRIER* barriers);
    void OnEndFrame(bool tvScreenHintActive, bool keepTvCandidatesAlive);

    bool ResolveActiveTvTarget(TvRenderTargetDesc& outDesc) const;
    std::vector<TvRenderTargetDesc> ResolveMatchingTvTargets(bool includeAll512Candidates) const;
    std::vector<TrackedRenderTarget> SnapshotCandidates() const;

    void LockResource(ID3D12Resource* resource);
    void Unlock();
    ID3D12Resource* GetLockedResource() const;

    void SaveProfile(uint32_t width, uint32_t height, DXGI_FORMAT format);
    void LoadProfile();
    void ClearProfile();
    SavedTvProfile GetSavedProfile() const;

    static const char* FormatToShortName(DXGI_FORMAT fmt) noexcept;
    static const char* ResourceStateToShortName(D3D12_RESOURCE_STATES state) noexcept;

private:
    Dx12RtTracker() = default;
    ~Dx12RtTracker() = default;

    struct HandleEntry {
        ID3D12Resource* resource = nullptr;
        uint32_t        width    = 0;
        uint32_t        height   = 0;
        DXGI_FORMAT     format   = DXGI_FORMAT_UNKNOWN;
    };

    static bool IsSupportedColorFormat(DXGI_FORMAT fmt) noexcept;
    static bool IsSafeBlitState(D3D12_RESOURCE_STATES state) noexcept;
    static std::wstring GetProfilePath();

    mutable std::mutex mutex_;
    std::unordered_set<ID3D12Resource*>            backBuffers_;
    std::unordered_map<SIZE_T, HandleEntry>        handleMap_;
    std::unordered_map<ID3D12Resource*, D3D12_RESOURCE_STATES> resourceStates_;
    std::unordered_map<ID3D12Resource*, TrackedRenderTarget> trackedMap_;

    ID3D12Resource* lockedResource_ = nullptr;
    SavedTvProfile  savedProfile_{};
    uint64_t        currentFrame_   = 0;
};

} // namespace santos::gta5e

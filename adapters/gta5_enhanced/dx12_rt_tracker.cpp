#include "dx12_rt_tracker.hpp"
#include "santos/logger.hpp"

#include <nlohmann/json.hpp>
#include <shlobj.h>

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace santos::gta5e {

namespace {

thread_local int gInternalRtvDepth = 0;

constexpr uint64_t kPruneAgeFrames       = 120;
constexpr uint64_t kLockedMaxAgeFrames   = 30;
constexpr uint64_t kAutoMaxAgeFrames     = 10;
constexpr int      kAutoScoreThreshold   = 400;

bool IsLikelyTvTarget(uint32_t w, uint32_t h, DXGI_FORMAT fmt) noexcept {
    const bool isSize = (w == 512 && (h == 256 || h == 512));
    const bool isFmt  = (fmt == DXGI_FORMAT_R8G8B8A8_UNORM ||
                         fmt == DXGI_FORMAT_B8G8R8A8_UNORM ||
                         fmt == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                         fmt == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB);
    return isSize && isFmt;
}

} // namespace

Dx12RtTracker::ScopedInternalRtvGuard::ScopedInternalRtvGuard() {
    ++gInternalRtvDepth;
}

Dx12RtTracker::ScopedInternalRtvGuard::~ScopedInternalRtvGuard() {
    if (gInternalRtvDepth > 0) {
        --gInternalRtvDepth;
    }
}

bool Dx12RtTracker::IsInternalCall() noexcept {
    return gInternalRtvDepth > 0;
}

Dx12RtTracker& Dx12RtTracker::Instance() {
    static Dx12RtTracker inst;
    return inst;
}

void Dx12RtTracker::Initialize() {
    LoadProfile();
}

void Dx12RtTracker::Shutdown() {
    std::lock_guard<std::mutex> lock(mutex_);
    backBuffers_.clear();
    handleMap_.clear();
    resourceStates_.clear();
    trackedMap_.clear();
    lockedResource_ = nullptr;
}

std::wstring Dx12RtTracker::GetProfilePath() {
    PWSTR localAppData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_LocalAppData, 0, nullptr, &localAppData)) && localAppData) {
        std::filesystem::path dir = std::filesystem::path(localAppData) / L"SantosDesk";
        CoTaskMemFree(localAppData);
        std::error_code ec;
        std::filesystem::create_directories(dir, ec);
        return (dir / L"gta5e_tv_profile.json").wstring();
    }
    return L"gta5e_tv_profile.json";
}

bool Dx12RtTracker::IsSupportedColorFormat(DXGI_FORMAT fmt) noexcept {
    switch (fmt) {
        case DXGI_FORMAT_R8G8B8A8_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
        case DXGI_FORMAT_B8G8R8A8_UNORM:
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        case DXGI_FORMAT_R10G10B10A2_UNORM:
        case DXGI_FORMAT_R16G16B16A16_FLOAT:
        case DXGI_FORMAT_R11G11B10_FLOAT:
            return true;
        default:
            return false;
    }
}

bool Dx12RtTracker::IsSafeBlitState(D3D12_RESOURCE_STATES state) noexcept {
    return state == D3D12_RESOURCE_STATE_COMMON ||
           state == D3D12_RESOURCE_STATE_RENDER_TARGET ||
           state == D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE ||
           state == D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE;
}

const char* Dx12RtTracker::FormatToShortName(DXGI_FORMAT fmt) noexcept {
    switch (fmt) {
        case DXGI_FORMAT_R8G8B8A8_UNORM:      return "RGBA8";
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: return "RGBA8_sRGB";
        case DXGI_FORMAT_B8G8R8A8_UNORM:      return "BGRA8";
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: return "BGRA8_sRGB";
        case DXGI_FORMAT_R10G10B10A2_UNORM:   return "RGB10A2";
        case DXGI_FORMAT_R16G16B16A16_FLOAT:  return "RGBA16F";
        case DXGI_FORMAT_R11G11B10_FLOAT:     return "R11G11B10F";
        default:                              return "OTHER";
    }
}

const char* Dx12RtTracker::ResourceStateToShortName(D3D12_RESOURCE_STATES state) noexcept {
    if (state == D3D12_RESOURCE_STATE_COMMON)                return "COMMON";
    if (state == D3D12_RESOURCE_STATE_RENDER_TARGET)         return "RT";
    if (state == D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE) return "PS_SRV";
    if (state == D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE) return "NONPS_SRV";
    if (state == D3D12_RESOURCE_STATE_COPY_SOURCE)           return "COPY_SRC";
    if (state == D3D12_RESOURCE_STATE_COPY_DEST)             return "COPY_DST";
    if (state == D3D12_RESOURCE_STATE_UNORDERED_ACCESS)      return "UAV";
    if ((state & D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE) == D3D12_RESOURCE_STATE_ALL_SHADER_RESOURCE)
        return "ALL_SRV";
    return "MIXED";
}

void Dx12RtTracker::SetBackBuffers(const std::vector<ID3D12Resource*>& buffers) {
    std::lock_guard<std::mutex> lock(mutex_);
    backBuffers_.clear();
    for (ID3D12Resource* res : buffers) {
        if (res) {
            backBuffers_.insert(res);
            trackedMap_.erase(res);
            if (lockedResource_ == res) {
                lockedResource_ = nullptr;
            }
        }
    }
}

void Dx12RtTracker::OnResizeBuffers() {
    std::lock_guard<std::mutex> lock(mutex_);
    backBuffers_.clear();
    trackedMap_.clear();
    handleMap_.clear();
    resourceStates_.clear();
    lockedResource_ = nullptr;
}

void Dx12RtTracker::OnCreateRenderTargetView(ID3D12Resource* resource,
                                             const D3D12_RENDER_TARGET_VIEW_DESC* desc,
                                             D3D12_CPU_DESCRIPTOR_HANDLE handle) {
    if (IsInternalCall() || !resource || handle.ptr == 0) {
        return;
    }

    const D3D12_RESOURCE_DESC rDesc = resource->GetDesc();
    if (rDesc.Dimension != D3D12_RESOURCE_DIMENSION_TEXTURE2D ||
        rDesc.SampleDesc.Count != 1 ||
        rDesc.Width < 128 || rDesc.Width > 2560 ||
        rDesc.Height < 128 || rDesc.Height > 1440) {
        return;
    }

    const DXGI_FORMAT resolvedFormat =
        (desc && desc->Format != DXGI_FORMAT_UNKNOWN) ? desc->Format : rDesc.Format;
    if (!IsSupportedColorFormat(resolvedFormat)) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    if (backBuffers_.find(resource) != backBuffers_.end()) {
        return;
    }
    handleMap_[handle.ptr] = HandleEntry{
        resource,
        static_cast<uint32_t>(rDesc.Width),
        static_cast<uint32_t>(rDesc.Height),
        resolvedFormat
    };
    resourceStates_.try_emplace(resource, D3D12_RESOURCE_STATE_COMMON);
}

void Dx12RtTracker::OnOMSetRenderTargets(UINT numRtvs, const D3D12_CPU_DESCRIPTOR_HANDLE* rtvDescriptors) {
    if (IsInternalCall() || numRtvs == 0 || !rtvDescriptors) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (UINT i = 0; i < numRtvs; ++i) {
        const auto hIt = handleMap_.find(rtvDescriptors[i].ptr);
        if (hIt == handleMap_.end()) {
            continue;
        }
        const HandleEntry& he = hIt->second;
        if (backBuffers_.find(he.resource) != backBuffers_.end()) {
            continue;
        }

        auto& entry = trackedMap_[he.resource];
        entry.resource      = he.resource;
        entry.width         = he.width;
        entry.height        = he.height;
        entry.format        = he.format;
        entry.lastState     = D3D12_RESOURCE_STATE_RENDER_TARGET;
        entry.lastSeenFrame = currentFrame_;
        ++entry.bindsThisFrame;
        resourceStates_[he.resource] = D3D12_RESOURCE_STATE_RENDER_TARGET;
    }
}

void Dx12RtTracker::OnResourceBarrier(UINT numBarriers, const D3D12_RESOURCE_BARRIER* barriers) {
    if (IsInternalCall() || numBarriers == 0 || !barriers) {
        return;
    }

    std::lock_guard<std::mutex> lock(mutex_);
    for (UINT i = 0; i < numBarriers; ++i) {
        const auto& b = barriers[i];
        if (b.Type != D3D12_RESOURCE_BARRIER_TYPE_TRANSITION || !b.Transition.pResource) {
            continue;
        }
        // Ignore split-barrier BEGIN_ONLY (state transition is not completed yet)
        // and non-zero mip/slice transitions that do not change subresource 0.
        if ((b.Flags & D3D12_RESOURCE_BARRIER_FLAG_BEGIN_ONLY) != 0) {
            continue;
        }
        if (b.Transition.Subresource != D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES && b.Transition.Subresource != 0) {
            continue;
        }

        auto sIt = resourceStates_.find(b.Transition.pResource);
        if (sIt != resourceStates_.end()) {
            sIt->second = b.Transition.StateAfter;
        }
        auto it = trackedMap_.find(b.Transition.pResource);
        if (it != trackedMap_.end()) {
            it->second.lastState = b.Transition.StateAfter;
        }
    }
}

void Dx12RtTracker::OnEndFrame(bool tvScreenHintActive, bool keepTvCandidatesAlive) {
    std::lock_guard<std::mutex> lock(mutex_);
    ++currentFrame_;

    for (auto it = trackedMap_.begin(); it != trackedMap_.end();) {
        auto& e = it->second;
        const bool keepAlive = (e.resource == lockedResource_) ||
                               (keepTvCandidatesAlive && IsLikelyTvTarget(e.width, e.height, e.format));
        if (!keepAlive && currentFrame_ > e.lastSeenFrame && (currentFrame_ - e.lastSeenFrame) > kPruneAgeFrames) {
            resourceStates_.erase(e.resource);
            it = trackedMap_.erase(it);
            continue;
        }

        e.bindsLastFrame = e.bindsThisFrame;
        e.bindsThisFrame = 0;

        int score = 0;
        if (savedProfile_.valid &&
            e.width == savedProfile_.width &&
            e.height == savedProfile_.height &&
            e.format == savedProfile_.format) {
            score += 1000;
        }

        // Classic GTA V tvscreen (prefer 512x256 BGRA8 over 512x512)
        if (e.width == 512 && e.height == 256) {
            score += (e.format == DXGI_FORMAT_B8G8R8A8_UNORM || e.format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) ? 450 : 350;
        } else if ((e.width == 512 && e.height == 512) ||
                   (e.width == 1024 && e.height == 512)) {
            score += 300;
        } else if ((e.width == 640 && e.height == 360) ||
                   (e.width == 1280 && e.height == 720) ||
                   (e.width == 1024 && e.height == 576)) {
            score += 150;
        }

        if (e.format == DXGI_FORMAT_R8G8B8A8_UNORM ||
            e.format == DXGI_FORMAT_B8G8R8A8_UNORM ||
            e.format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
            e.format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB) {
            score += 100;
        }

        if (currentFrame_ >= e.lastSeenFrame && (currentFrame_ - e.lastSeenFrame) <= 3) {
            score += 80;
        }
        if (tvScreenHintActive && e.bindsLastFrame >= 1) {
            if (IsLikelyTvTarget(e.width, e.height, e.format)) {
                ++e.probeHitCount;
            }
            score += 120;
        }
        if (e.probeHitCount > 0) {
            score += 250;
        }

        e.autoScore = score;
        ++it;
    }
}

bool Dx12RtTracker::ResolveActiveTvTarget(TvRenderTargetDesc& outDesc) const {
    std::lock_guard<std::mutex> lock(mutex_);

    const TrackedRenderTarget* chosen = nullptr;

    // 1. Explicit manual lock from F9 Inspector
    if (lockedResource_) {
        auto it = trackedMap_.find(lockedResource_);
        if (it != trackedMap_.end() &&
            currentFrame_ >= it->second.lastSeenFrame &&
            (currentFrame_ - it->second.lastSeenFrame) <= kLockedMaxAgeFrames) {
            chosen = &it->second;
        }
    }

    // 2. Saved TV profile auto-match
    if (!chosen && savedProfile_.valid) {
        int bestScore = -1;
        for (const auto& [res, e] : trackedMap_) {
            (void)res;
            if (currentFrame_ < e.lastSeenFrame || (currentFrame_ - e.lastSeenFrame) > kAutoMaxAgeFrames) {
                continue;
            }
            if (e.width == savedProfile_.width &&
                e.height == savedProfile_.height &&
                e.format == savedProfile_.format &&
                e.autoScore > bestScore) {
                bestScore = e.autoScore;
                chosen = &e;
            }
        }
    }

    // 3. Heuristic auto-detection
    if (!chosen) {
        int bestScore = kAutoScoreThreshold - 1;
        for (const auto& [res, e] : trackedMap_) {
            (void)res;
            if (currentFrame_ < e.lastSeenFrame || (currentFrame_ - e.lastSeenFrame) > kAutoMaxAgeFrames) {
                continue;
            }
            if (e.autoScore > bestScore) {
                bestScore = e.autoScore;
                chosen = &e;
            }
        }
    }

    if (!chosen) {
        return false;
    }

    outDesc.resource      = chosen->resource;
    outDesc.rtvHandle.ptr = 0; // Let TvBlitRenderer build a safe transient RTV
    outDesc.currentState  = chosen->lastState;
    outDesc.width         = chosen->width;
    outDesc.height        = chosen->height;
    outDesc.format        = chosen->format;
    return true;
}

std::vector<TvRenderTargetDesc> Dx12RtTracker::ResolveMatchingTvTargets(bool includeAll512Candidates) const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<TvRenderTargetDesc> results;

    auto pushDesc = [&](const TrackedRenderTarget& e) {
        TvRenderTargetDesc d{};
        d.resource      = e.resource;
        d.rtvHandle.ptr = 0;
        d.currentState  = e.lastState;
        d.width         = e.width;
        d.height        = e.height;
        d.format        = e.format;
        results.push_back(d);
    };

    if (includeAll512Candidates) {
        // Debug probe mode: render to known 512x256/512 color targets that are in a safe DX12 state.
        for (const auto& [res, e] : trackedMap_) {
            (void)res;
            if (IsLikelyTvTarget(e.width, e.height, e.format) && IsSafeBlitState(e.lastState)) {
                pushDesc(e);
            }
        }
        return results;
    }

    // 1. Explicit manual lock from F9 Inspector: target ONLY the locked resource.
    if (lockedResource_) {
        auto it = trackedMap_.find(lockedResource_);
        if (it != trackedMap_.end() && IsSafeBlitState(it->second.lastState)) {
            pushDesc(it->second);
            return results;
        }
    }

    // Helper: pick the SINGLE best safe RT matching (w, h, fmt) so auxiliary sibling RTs
    // are never clobbered with mismatched ResourceBarriers (prevents ERR_GFX_STATE).
    auto pickBestBySpec = [&](uint32_t specW, uint32_t specH, DXGI_FORMAT specFmt) -> const TrackedRenderTarget* {
        const TrackedRenderTarget* best = nullptr;
        for (const auto& [res, e] : trackedMap_) {
            (void)res;
            if (e.width != specW || e.height != specH || e.format != specFmt) {
                continue;
            }
            if (!IsSafeBlitState(e.lastState)) {
                continue;
            }
            if (!best ||
                e.probeHitCount > best->probeHitCount ||
                (e.probeHitCount == best->probeHitCount && e.autoScore > best->autoScore) ||
                (e.probeHitCount == best->probeHitCount && e.autoScore == best->autoScore && e.lastSeenFrame > best->lastSeenFrame)) {
                best = &e;
            }
        }
        return best;
    };

    // 2. Saved profile match (single safest/highest-scoring target)
    if (savedProfile_.valid) {
        if (const TrackedRenderTarget* best = pickBestBySpec(savedProfile_.width, savedProfile_.height, savedProfile_.format)) {
            pushDesc(*best);
            return results;
        }
    }

    // 3. Fallback: single highest-scoring safe candidate (e.g. 512x256 BGRA8)
    const TrackedRenderTarget* best = nullptr;
    int bestScore = kAutoScoreThreshold - 1;
    for (const auto& [res, e] : trackedMap_) {
        (void)res;
        if (!IsSafeBlitState(e.lastState)) {
            continue;
        }
        if (e.autoScore > bestScore ||
            (best && e.autoScore == bestScore && e.probeHitCount > best->probeHitCount)) {
            bestScore = e.autoScore;
            best = &e;
        }
    }
    if (best) {
        pushDesc(*best);
    }
    return results;
}

std::vector<TrackedRenderTarget> Dx12RtTracker::SnapshotCandidates() const {
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<TrackedRenderTarget> list;
    list.reserve(trackedMap_.size());
    for (const auto& [res, e] : trackedMap_) {
        (void)res;
        list.push_back(e);
    }
    std::sort(list.begin(), list.end(), [](const TrackedRenderTarget& a, const TrackedRenderTarget& b) {
        if (a.autoScore != b.autoScore) return a.autoScore > b.autoScore;
        return a.lastSeenFrame > b.lastSeenFrame;
    });
    if (list.size() > 32) {
        list.resize(32);
    }
    return list;
}

void Dx12RtTracker::LockResource(ID3D12Resource* resource) {
    std::lock_guard<std::mutex> lock(mutex_);
    lockedResource_ = resource;
    if (resource) {
        auto it = trackedMap_.find(resource);
        if (it != trackedMap_.end()) {
            SANTOS_LOG_INFO("[RTTracker] Manually locked RT %p (%ux%u fmt=%s state=%s binds=%u)",
                            static_cast<void*>(resource),
                            it->second.width, it->second.height,
                            FormatToShortName(it->second.format),
                            ResourceStateToShortName(it->second.lastState),
                            it->second.bindsLastFrame);
        } else {
            SANTOS_LOG_INFO("[RTTracker] Manually locked RT %p (not in trackedMap)",
                            static_cast<void*>(resource));
        }
    }
}

void Dx12RtTracker::Unlock() {
    std::lock_guard<std::mutex> lock(mutex_);
    lockedResource_ = nullptr;
}

ID3D12Resource* Dx12RtTracker::GetLockedResource() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lockedResource_;
}

void Dx12RtTracker::SaveProfile(uint32_t width, uint32_t height, DXGI_FORMAT format) {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        savedProfile_ = {true, width, height, format};
    }

    nlohmann::json j{
        {"width", width},
        {"height", height},
        {"format", static_cast<uint32_t>(format)}
    };
    std::ofstream ofs(GetProfilePath(), std::ios::out | std::ios::trunc);
    if (ofs.is_open()) {
        ofs << j.dump(2);
    }
    SANTOS_LOG_INFO("[RTTracker] Saved TV profile: %ux%u fmt=%s (%u)",
                    width, height, FormatToShortName(format), static_cast<unsigned>(format));
}

void Dx12RtTracker::LoadProfile() {
    std::ifstream ifs(GetProfilePath());
    if (!ifs.is_open()) {
        return;
    }
    try {
        nlohmann::json j;
        ifs >> j;
        const uint32_t w = j.value("width", 0u);
        const uint32_t h = j.value("height", 0u);
        const DXGI_FORMAT fmt = static_cast<DXGI_FORMAT>(j.value("format", 0u));
        if (w >= 128 && h >= 128 && IsSupportedColorFormat(fmt)) {
            std::lock_guard<std::mutex> lock(mutex_);
            savedProfile_ = {true, w, h, fmt};
            SANTOS_LOG_INFO("[RTTracker] Loaded saved TV profile: %ux%u fmt=%s",
                            w, h, FormatToShortName(fmt));
        }
    } catch (...) {
        SANTOS_LOG_WARN("[RTTracker] Failed to parse gta5e_tv_profile.json");
    }
}

void Dx12RtTracker::ClearProfile() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        savedProfile_ = {};
    }
    std::error_code ec;
    std::filesystem::remove(GetProfilePath(), ec);
    SANTOS_LOG_INFO("[RTTracker] Cleared saved TV profile.");
}

SavedTvProfile Dx12RtTracker::GetSavedProfile() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return savedProfile_;
}

} // namespace santos::gta5e

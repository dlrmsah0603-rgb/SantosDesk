#include "dx12_inspector.hpp"
#include "scripthook_bridge.hpp"
#include "santos/logger.hpp"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace santos::gta5e {

namespace {
Dx12Inspector* gActiveInspector = nullptr;

const char* SessionStateToKo(SessionState state) noexcept {
    switch (state) {
        case SessionState::NoSignal:     return "대기 (NO_SIGNAL)";
        case SessionState::Booting:      return "부팅 중 (BOOTING)";
        case SessionState::ActivePc:     return "내 PC 활성 (ACTIVE_PC)";
        case SessionState::ShuttingDown: return "종료 중 (SHUTTING_DOWN)";
        default:                         return "알 수 없음";
    }
}

void LoadKoreanImGuiFont(ImGuiIO& io) {
    const char* candidates[] = {
        "C:\\Windows\\Fonts\\malgun.ttf",
        "C:\\Windows\\Fonts\\malgunbd.ttf",
        "C:\\Windows\\Fonts\\gulim.ttc"
    };
    for (const char* path : candidates) {
        if (GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES) {
            if (io.Fonts->AddFontFromFileTTF(path, 17.0f, nullptr, io.Fonts->GetGlyphRangesKorean())) {
                return;
            }
        }
    }
    io.Fonts->AddFontDefault();
}
} // namespace

Dx12Inspector::~Dx12Inspector() {
    Shutdown();
}

bool Dx12Inspector::Initialize(HWND gameWindow, ID3D12Device* device, IDXGISwapChain* swapChain) {
    Shutdown();
    if (!gameWindow || !device || !swapChain) {
        return false;
    }

    Dx12RtTracker::ScopedInternalRtvGuard guard;

    DXGI_SWAP_CHAIN_DESC sd{};
    if (FAILED(swapChain->GetDesc(&sd))) {
        return false;
    }

    gameWindow_       = gameWindow;
    device_           = device;
    backBufferFormat_ = sd.BufferDesc.Format;
    bufferCount_      = sd.BufferCount > 0 ? sd.BufferCount : 2;
    rtvDescriptorSize_= device_->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);

    D3D12_DESCRIPTOR_HEAP_DESC srvDesc{};
    srvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    srvDesc.NumDescriptors = 1;
    srvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device_->CreateDescriptorHeap(&srvDesc, IID_PPV_ARGS(srvHeap_.GetAddressOf())))) {
        return false;
    }

    D3D12_DESCRIPTOR_HEAP_DESC rtvDesc{};
    rtvDesc.Type           = D3D12_DESCRIPTOR_HEAP_TYPE_RTV;
    rtvDesc.NumDescriptors = bufferCount_;
    rtvDesc.Flags          = D3D12_DESCRIPTOR_HEAP_FLAG_NONE;
    if (FAILED(device_->CreateDescriptorHeap(&rtvDesc, IID_PPV_ARGS(rtvHeap_.GetAddressOf())))) {
        srvHeap_.Reset();
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    LoadKoreanImGuiFont(io);
    if (sd.BufferDesc.Width >= 2560) {
        io.FontGlobalScale = 1.45f;
    } else if (sd.BufferDesc.Width >= 1920) {
        io.FontGlobalScale = 1.15f;
    }
    ImGui::StyleColorsDark();
    ImGui::GetStyle().WindowRounding = 8.0f;
    ImGui::GetStyle().FrameRounding  = 5.0f;

    ImGui_ImplWin32_Init(gameWindow_);
    ImGui_ImplDX12_Init(
        device_,
        static_cast<int>(bufferCount_),
        backBufferFormat_,
        srvHeap_.Get(),
        srvHeap_->GetCPUDescriptorHandleForHeapStart(),
        srvHeap_->GetGPUDescriptorHandleForHeapStart());

    EnsureBackBuffers(swapChain);

    // Subclass AFTER SessionController::Initialize so Shutdown restores WndProc in LIFO order.
    gActiveInspector = this;
    SetLastError(0);
    const LONG_PTR prev = SetWindowLongPtrW(
        gameWindow_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&Dx12Inspector::SubclassWndProc));
    if (prev != 0 || GetLastError() == 0) {
        originalWndProc_ = reinterpret_cast<WNDPROC>(prev);
    }

    initialized_ = true;
    visible_.store(false);
    SANTOS_LOG_INFO("[Inspector] Initialized F9 RT Inspector (hidden by default, buffers=%u).", bufferCount_);
    return true;
}

void Dx12Inspector::Shutdown() {
    if (gameWindow_ && originalWndProc_ && IsWindow(gameWindow_)) {
        SetWindowLongPtrW(gameWindow_, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(originalWndProc_));
    }
    originalWndProc_ = nullptr;
    if (gActiveInspector == this) {
        gActiveInspector = nullptr;
    }

    if (initialized_) {
        ImGui_ImplDX12_Shutdown();
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        initialized_ = false;
    }

    backBuffers_.clear();
    rtvHeap_.Reset();
    srvHeap_.Reset();
    device_     = nullptr;
    gameWindow_ = nullptr;
    visible_.store(false);
}

void Dx12Inspector::PollToggleHotkey() {
    const bool f9Now = (GetAsyncKeyState(VK_F9) & 0x8000) != 0;
    if (f9Now && !f9Prev_) {
        const bool next = !visible_.load();
        visible_.store(next);
        SANTOS_LOG_INFO("[Inspector] F9 RT Inspector %s", next ? "OPENED" : "CLOSED");
    }
    f9Prev_ = f9Now;
}

void Dx12Inspector::OnBeforeResizeBuffers() {
    backBuffers_.clear();
}

void Dx12Inspector::EnsureBackBuffers(IDXGISwapChain* swapChain) {
    if (!swapChain || !device_ || !rtvHeap_ || !backBuffers_.empty()) {
        return;
    }

    Dx12RtTracker::ScopedInternalRtvGuard guard;

    DXGI_SWAP_CHAIN_DESC sd{};
    if (FAILED(swapChain->GetDesc(&sd))) {
        return;
    }
    const UINT count = sd.BufferCount > 0 ? sd.BufferCount : bufferCount_;
    backBufferFormat_ = sd.BufferDesc.Format;
    backBuffers_.resize(count);

    D3D12_CPU_DESCRIPTOR_HANDLE rtvHandle = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    for (UINT i = 0; i < count; ++i) {
        if (SUCCEEDED(swapChain->GetBuffer(i, IID_PPV_ARGS(backBuffers_[i].GetAddressOf())))) {
            device_->CreateRenderTargetView(backBuffers_[i].Get(), nullptr, rtvHandle);
        }
        rtvHandle.ptr += rtvDescriptorSize_;
    }
}

std::vector<ID3D12Resource*> Dx12Inspector::GetBackBufferPointers() const {
    std::vector<ID3D12Resource*> ptrs;
    ptrs.reserve(backBuffers_.size());
    for (const auto& b : backBuffers_) {
        if (b) ptrs.push_back(b.Get());
    }
    return ptrs;
}

void Dx12Inspector::RenderIfVisible(IDXGISwapChain* swapChain,
                                    ID3D12GraphicsCommandList* cmdList,
                                    core::SessionController& session,
                                    Gta5EnhancedAdapter& adapter,
                                    Dx12RtTracker& tracker) {
    if (!initialized_ || !visible_.load() || !swapChain || !cmdList) {
        return;
    }

    EnsureBackBuffers(swapChain);
    if (backBuffers_.empty()) {
        return;
    }

    Microsoft::WRL::ComPtr<IDXGISwapChain3> sc3;
    if (FAILED(swapChain->QueryInterface(IID_PPV_ARGS(sc3.GetAddressOf())))) {
        return;
    }
    const UINT bbIdx = sc3->GetCurrentBackBufferIndex();
    if (bbIdx >= backBuffers_.size() || !backBuffers_[bbIdx]) {
        return;
    }

    Dx12RtTracker::ScopedInternalRtvGuard guard;

    ID3D12Resource* bb = backBuffers_[bbIdx].Get();
    D3D12_RESOURCE_BARRIER toRt{};
    toRt.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toRt.Transition.pResource   = bb;
    toRt.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    toRt.Transition.StateAfter  = D3D12_RESOURCE_STATE_RENDER_TARGET;
    toRt.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    cmdList->ResourceBarrier(1, &toRt);

    D3D12_CPU_DESCRIPTOR_HANDLE rtv = rtvHeap_->GetCPUDescriptorHandleForHeapStart();
    rtv.ptr += static_cast<SIZE_T>(bbIdx) * rtvDescriptorSize_;
    cmdList->OMSetRenderTargets(1, &rtv, FALSE, nullptr);

    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    const RpSnapshot rp = ScriptHookBridge::Instance().GetSnapshot();
    const SessionState state = session.GetState();
    const SavedTvProfile profile = tracker.GetSavedProfile();
    ID3D12Resource* lockedRes = tracker.GetLockedResource();

    ImGui::SetNextWindowPos(ImVec2(80, 340), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(860, 560), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("SantosDesk GTA5E 인스펙터 [F9]", nullptr)) {
        ImGui::Text("세션: %s  |  IPC: %s  |  ScriptHookV: %s",
                    SessionStateToKo(state),
                    session.IsDaemonConnected() ? "연결됨" : "연결 끊김",
                    rp.scriptHookLoaded ? "로드됨" : "미설치");
        ImGui::Text("RP 상태: 실내=%d  TV채널=%d  착석=%d  HDMI2=%d  tvscreen=%d (id=%d)  온라인=%d",
                    rp.isIndoors ? 1 : 0,
                    rp.tvChannel,
                    rp.isSeatedWatchingTv ? 1 : 0,
                    rp.hdmiPcSelected ? 1 : 0,
                    rp.tvScreenRegistered ? 1 : 0,
                    rp.tvScreenRenderId,
                    rp.onlineSession ? 1 : 0);
        ImGui::Text("스트리밍: 스로틀=%d  프리웜=%d  어댑터=%s",
                    rp.streamingThrottled ? 1 : 0,
                    rp.prewarmActive ? 1 : 0,
                    adapter.GetAdapterId());

        ImGui::Separator();

        bool bypass = rp.bypassRpCheck;
        if (ImGui::Checkbox("RP 조건 우회", &bypass)) {
            ScriptHookBridge::Instance().SetBypassRpCheck(bypass);
        }
        ImGui::SameLine();
        if (ImGui::Button("HDMI2 전환")) {
            ScriptHookBridge::Instance().ToggleHdmiPcChannel();
        }
        ImGui::SameLine();
        if (ImGui::Button("tvscreen 프로브")) {
            ScriptHookBridge::Instance().RequestProbeTvScreen();
        }

        bool probeAll = probeAll512_.load();
        if (ImGui::Checkbox("512x256/512 전체 프로브", &probeAll)) {
            probeAll512_.store(probeAll);
            SANTOS_LOG_INFO("[Inspector] Probe ALL 512x256/512 -> %d", probeAll ? 1 : 0);
        }
        ImGui::SameLine();
        if (state == SessionState::NoSignal) {
            if (ImGui::Button("전원 켜기 [Ctrl+F8]")) {
                session.RequestPowerOn();
            }
        } else if (state == SessionState::ActivePc) {
            if (ImGui::Button("전원 끄기 [Ctrl+F8]")) {
                session.RequestPowerOff();
            }
        }

        ImGui::Separator();
        if (profile.valid) {
            ImGui::Text("저장된 TV 프로필: %ux%u  %s",
                        profile.width, profile.height,
                        Dx12RtTracker::FormatToShortName(profile.format));
            ImGui::SameLine();
            if (ImGui::Button("프로필 삭제")) {
                tracker.ClearProfile();
            }
        } else {
            ImGui::TextDisabled("저장된 TV 프로필: (없음 - 자동 탐지 중)");
        }
        if (lockedRes) {
            ImGui::SameLine();
            if (ImGui::Button("타겟 고정 해제")) {
                tracker.Unlock();
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("후보 RT 로그 출력")) {
            const auto dump = tracker.SnapshotCandidates();
            SANTOS_LOG_INFO("[Inspector] === Dumping %zu candidate RTs ===", dump.size());
            for (size_t i = 0; i < dump.size(); ++i) {
                const auto& c = dump[i];
                SANTOS_LOG_INFO("[Inspector]  [%02zu] %p  %ux%u  %-10s  %-9s  binds=%u  score=%d%s",
                                i, static_cast<void*>(c.resource),
                                c.width, c.height,
                                Dx12RtTracker::FormatToShortName(c.format),
                                Dx12RtTracker::ResourceStateToShortName(c.lastState),
                                c.bindsLastFrame, c.autoScore,
                                (c.resource == lockedRes) ? "  [LOCKED]" : "");
            }
        }

        ImGui::Separator();
        const auto candidates = tracker.SnapshotCandidates();
        if (ImGui::BeginTable("Candidates", 7,
                              ImGuiTableFlags_Borders | ImGuiTableFlags_RowBg |
                              ImGuiTableFlags_ScrollY | ImGuiTableFlags_SizingFixedFit,
                              ImVec2(0, 320))) {
            ImGui::TableSetupColumn("해상도");
            ImGui::TableSetupColumn("포맷");
            ImGui::TableSetupColumn("상태");
            ImGui::TableSetupColumn("바인딩");
            ImGui::TableSetupColumn("점수");
            ImGui::TableSetupColumn("고정");
            ImGui::TableSetupColumn("프로필");
            ImGui::TableHeadersRow();

            for (size_t i = 0; i < candidates.size(); ++i) {
                const auto& c = candidates[i];
                ImGui::PushID(static_cast<int>(i));
                ImGui::TableNextRow();
                ImGui::TableNextColumn();
                ImGui::Text("%ux%u", c.width, c.height);
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(Dx12RtTracker::FormatToShortName(c.format));
                ImGui::TableNextColumn();
                ImGui::TextUnformatted(Dx12RtTracker::ResourceStateToShortName(c.lastState));
                ImGui::TableNextColumn();
                ImGui::Text("%u", c.bindsLastFrame);
                ImGui::TableNextColumn();
                if (c.probeHitCount > 0) {
                    ImGui::Text("%d [TV:%u]", c.autoScore, c.probeHitCount);
                } else {
                    ImGui::Text("%d", c.autoScore);
                }
                ImGui::TableNextColumn();
                const bool isLocked = (c.resource == lockedRes);
                if (ImGui::SmallButton(isLocked ? "해제" : "고정")) {
                    if (isLocked) tracker.Unlock();
                    else tracker.LockResource(c.resource);
                }
                ImGui::TableNextColumn();
                if (ImGui::SmallButton("저장")) {
                    tracker.SaveProfile(c.width, c.height, c.format);
                }
                ImGui::PopID();
            }
            ImGui::EndTable();
        }
    }
    ImGui::End();

    ImGui::Render();
    ID3D12DescriptorHeap* heaps[] = {srvHeap_.Get()};
    cmdList->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), cmdList);

    D3D12_RESOURCE_BARRIER toPresent{};
    toPresent.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    toPresent.Transition.pResource   = bb;
    toPresent.Transition.StateBefore = D3D12_RESOURCE_STATE_RENDER_TARGET;
    toPresent.Transition.StateAfter  = D3D12_RESOURCE_STATE_PRESENT;
    toPresent.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    cmdList->ResourceBarrier(1, &toPresent);
}

LRESULT CALLBACK Dx12Inspector::SubclassWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    Dx12Inspector* self = gActiveInspector;
    if (!self || !self->originalWndProc_) {
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    if (self->visible_.load()) {
        if (ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam)) {
            return TRUE;
        }
        const ImGuiIO& io = ImGui::GetIO();
        const bool isMouseMsg =
            (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) || (msg == WM_INPUT);
        const bool isKeyMsg =
            (msg == WM_KEYDOWN || msg == WM_KEYUP || msg == WM_CHAR) && (wParam != VK_F9) && (wParam != VK_F8);
        if ((isMouseMsg && io.WantCaptureMouse) || (isKeyMsg && io.WantCaptureKeyboard)) {
            return 0;
        }
    }

    return CallWindowProcW(self->originalWndProc_, hwnd, msg, wParam, lParam);
}

} // namespace santos::gta5e

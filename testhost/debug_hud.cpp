#include "debug_hud.hpp"
#include "santos/logger.hpp"

#include <imgui.h>
#include <imgui_impl_dx12.h>
#include <imgui_impl_win32.h>
#include <shellapi.h>

#include <filesystem>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

namespace santos::testhost {

namespace {

void LaunchDaemonSibling() {
    wchar_t exePath[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    std::filesystem::path dir = std::filesystem::path(exePath).parent_path();
    std::filesystem::path daemonPath = dir / L"SantosDesk.Daemon.exe";

    if (!std::filesystem::exists(daemonPath)) {
        // Common multi-project CMake build layout fallback: ../daemon/<Config>/SantosDesk.Daemon.exe
        const auto cfgName = dir.filename();
        daemonPath = dir.parent_path().parent_path() / L"daemon" / cfgName / L"SantosDesk.Daemon.exe";
    }

    SHELLEXECUTEINFOW sei{};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"open";
    sei.lpFile = daemonPath.c_str();
    sei.nShow = SW_SHOWMINNOACTIVE;
    if (!ShellExecuteExW(&sei)) {
        SANTOS_LOG_WARN("[TestHost] Could not launch daemon at %ls (err=%lu)",
                        daemonPath.c_str(), GetLastError());
    }
}

void OpenWebDashboard(uint32_t port) {
    const std::wstring url = L"http://localhost:" + std::to_wstring(port);
    ShellExecuteW(nullptr, L"open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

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
            if (io.Fonts->AddFontFromFileTTF(path, 16.0f, nullptr, io.Fonts->GetGlyphRangesKorean())) {
                return;
            }
        }
    }
    io.Fonts->AddFontDefault();
}

} // namespace

DebugHud::~DebugHud() {
    Shutdown();
}

bool DebugHud::Initialize(HWND hwnd, ID3D12Device* device, DXGI_FORMAT rtvFormat, UINT framesInFlight) {
    Shutdown();

    D3D12_DESCRIPTOR_HEAP_DESC desc{};
    desc.Type = D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV;
    desc.NumDescriptors = 1;
    desc.Flags = D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE;
    if (FAILED(device->CreateDescriptorHeap(&desc, IID_PPV_ARGS(imguiSrvHeap_.GetAddressOf())))) {
        return false;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    LoadKoreanImGuiFont(io);
    ImGui::StyleColorsDark();

    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowRounding = 8.0f;
    style.FrameRounding = 6.0f;
    style.WindowBorderSize = 1.0f;

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX12_Init(
        device,
        static_cast<int>(framesInFlight),
        rtvFormat,
        imguiSrvHeap_.Get(),
        imguiSrvHeap_->GetCPUDescriptorHandleForHeapStart(),
        imguiSrvHeap_->GetGPUDescriptorHandleForHeapStart());

    initialized_ = true;
    return true;
}

void DebugHud::Shutdown() {
    if (!initialized_) return;
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    imguiSrvHeap_.Reset();
    initialized_ = false;
}

bool DebugHud::HandleWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (!initialized_) return false;
    return ImGui_ImplWin32_WndProcHandler(hwnd, msg, wParam, lParam) != 0;
}

void DebugHud::BeginFrame() {
    if (!initialized_) return;
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void DebugHud::BuildUi(core::SessionController& controller, TestHostGameAdapter& adapter) {
    if (!initialized_) return;

    const auto state = controller.GetState();
    const auto tel = controller.GetTelemetry();
    RuntimeConfig cfg = controller.GetConfig();

    ImGui::SetNextWindowPos(ImVec2(18, 18), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("SantosDesk TestHost 제어", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("상태: %s", SessionStateToKo(state));
        ImGui::Text("채널: %s", ToString(controller.GetChannel()));
        ImGui::Text("데몬 IPC: %s", controller.IsDaemonConnected() ? "연결됨" : "연결 끊김");
        ImGui::Text("디스플레이: %s",
                    tel.isVirtualDisplay ? "가상 모니터 (MttVDD)"
                    : (tel.isFallbackDisplay ? "폴백 모니터" : "대기 중"));
        ImGui::Text("캡처: %.1f fps  (%.2f ms)", tel.fps, tel.captureMs);
        ImGui::Text("VRAM: %.0f / %.0f MB", tel.vramUsageMb, tel.vramBudgetMb);
        ImGui::Text("스트리밍: %s", adapter.GetStreamingStatusText());

        ImGui::Separator();

        bool onPcChannel = adapter.IsOnPcChannel();
        if (ImGui::Checkbox("HDMI 2 / PC 채널 활성", &onPcChannel)) {
            adapter.SetOnPcChannel(onPcChannel);
        }

        if (state == SessionState::NoSignal) {
            if (ImGui::Button("TV 전원 켜기 [Ctrl+F8]", ImVec2(-1, 32))) {
                controller.RequestPowerOn();
            }
        } else if (state == SessionState::ActivePc) {
            if (ImGui::Button("TV 전원 끄기 [Ctrl+F8]", ImVec2(-1, 32))) {
                controller.RequestPowerOff();
            }
            if (ImGui::Button("커서 해제 (Ctrl+Alt+F8)", ImVec2(-1, 0))) {
                controller.SetInputCapturePaused(true);
            }
        } else {
            ImGui::TextDisabled("전환 중 (%s)...", SessionStateToKo(state));
        }

        ImGui::Separator();
        bool changed = false;
        changed |= ImGui::Checkbox("FSR RCAS 선명화", &cfg.rcasEnabled);
        changed |= ImGui::SliderFloat("RCAS 선명도", &cfg.rcasSharpness, 0.0f, 1.0f, "%.2f");
        changed |= ImGui::Checkbox("HDR10 출력 (PQ)", &cfg.hdrOutput);
        changed |= ImGui::Checkbox("부팅 시 VRAM 정리", &cfg.vramTrimEnabled);
        changed |= ImGui::Checkbox("폴백 시 커서 가두기", &cfg.lockCursorOnFallback);
        changed |= ImGui::Checkbox("가상 모니터 전용 강제 (MttVDD)", &cfg.requireVirtualDisplay);
        changed |= ImGui::Checkbox("작업표시줄 덮기", &cfg.coverTaskbar);
        if (changed) {
            controller.SetConfig(cfg);
        }

        ImGui::Separator();
        if (!controller.IsDaemonConnected()) {
            if (ImGui::Button("데몬 실행", ImVec2(160, 0))) {
                LaunchDaemonSibling();
            }
            ImGui::SameLine();
            if (ImGui::Button("IPC 재연결", ImVec2(160, 0))) {
                controller.TryConnectDaemon();
            }
        } else {
            if (ImGui::Button("웹 제어판 열기 (:28500)", ImVec2(-1, 0))) {
                OpenWebDashboard(cfg.webPort);
            }
        }
    }
    ImGui::End();

    // Minimal in-game style prompt when standing in front of TV on HDMI 2 / PC
    if (adapter.ShouldShowTurnOnPrompt()) {
        const ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(
            ImVec2(vp->WorkPos.x + vp->WorkSize.x * 0.5f, vp->WorkPos.y + vp->WorkSize.y - 68.0f),
            ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::Begin("##TurnOnPrompt", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNav);
        ImGui::Text("[E / Ctrl+F8] 내 PC 켜기 (HDMI 2 / PC)");
        ImGui::End();
    }
}

void DebugHud::Render(ID3D12GraphicsCommandList* cmdList) {
    if (!initialized_ || !cmdList) return;
    ImGui::Render();
    ID3D12DescriptorHeap* heaps[] = {imguiSrvHeap_.Get()};
    cmdList->SetDescriptorHeaps(1, heaps);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), cmdList);
}

} // namespace santos::testhost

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
    ImGui::SetNextWindowSize(ImVec2(340, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin("SantosDesk TestHost Control", nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text("State: %s", ToString(state));
        ImGui::Text("Channel: %s", ToString(controller.GetChannel()));
        ImGui::Text("Daemon IPC: %s", controller.IsDaemonConnected() ? "Connected" : "Disconnected");
        ImGui::Text("Display: %s",
                    tel.isVirtualDisplay ? "Virtual (MttVDD)"
                    : (tel.isFallbackDisplay ? "Fallback Monitor" : "Idle"));
        ImGui::Text("Capture: %.1f fps  (%.2f ms)", tel.fps, tel.captureMs);
        ImGui::Text("VRAM: %.0f / %.0f MB", tel.vramUsageMb, tel.vramBudgetMb);
        ImGui::Text("Streaming: %s", adapter.GetStreamingStatusText());

        ImGui::Separator();

        bool onPcChannel = adapter.IsOnPcChannel();
        if (ImGui::Checkbox("HDMI 2 / PC Channel Active", &onPcChannel)) {
            adapter.SetOnPcChannel(onPcChannel);
        }

        if (state == SessionState::NoSignal) {
            if (ImGui::Button("Power On TV [F8]", ImVec2(-1, 32))) {
                controller.RequestPowerOn();
            }
        } else if (state == SessionState::ActivePc) {
            if (ImGui::Button("Power Off TV [F8]", ImVec2(-1, 32))) {
                controller.RequestPowerOff();
            }
            if (ImGui::Button("Release Cursor (Ctrl+Alt+F8)", ImVec2(-1, 0))) {
                controller.SetInputCapturePaused(true);
            }
        } else {
            ImGui::TextDisabled("Transitioning (%s)...", ToString(state));
        }

        ImGui::Separator();
        bool changed = false;
        changed |= ImGui::Checkbox("FSR RCAS Sharpening", &cfg.rcasEnabled);
        changed |= ImGui::SliderFloat("RCAS Sharpness", &cfg.rcasSharpness, 0.0f, 1.0f, "%.2f");
        changed |= ImGui::Checkbox("HDR10 Output (PQ)", &cfg.hdrOutput);
        changed |= ImGui::Checkbox("VRAM Trim on Boot", &cfg.vramTrimEnabled);
        changed |= ImGui::Checkbox("Clip Cursor on Fallback", &cfg.lockCursorOnFallback);
        changed |= ImGui::Checkbox("Require Virtual Display (MttVDD Only)", &cfg.requireVirtualDisplay);
        changed |= ImGui::Checkbox("Cover Taskbar", &cfg.coverTaskbar);
        if (changed) {
            controller.SetConfig(cfg);
        }

        ImGui::Separator();
        if (!controller.IsDaemonConnected()) {
            if (ImGui::Button("Launch Daemon", ImVec2(150, 0))) {
                LaunchDaemonSibling();
            }
            ImGui::SameLine();
            if (ImGui::Button("Reconnect IPC", ImVec2(150, 0))) {
                controller.TryConnectDaemon();
            }
        } else {
            if (ImGui::Button("Open Web UI (:28500)", ImVec2(-1, 0))) {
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
        ImGui::Text("[E / F8] Turn On Virtual PC (HDMI 2 / PC)");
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

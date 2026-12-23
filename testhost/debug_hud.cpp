#include "debug_hud.hpp"
#include "santos/imgui_i18n_font.hpp"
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
    const auto initLang = santos::i18n::DetectSystemLanguage();
    santos::i18n::LoadImGuiFontForLanguage(io, initLang, 16.0f);
    loadedFontGroup_ = static_cast<uint8_t>(santos::i18n::FontGroupForLanguage(initLang));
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
    if (pendingFontLang_ >= 0) {
        const auto lang = santos::i18n::FromGtaLanguageId(pendingFontLang_);
        pendingFontLang_ = -1;
        ImGui_ImplDX12_InvalidateDeviceObjects();
        santos::i18n::LoadImGuiFontForLanguage(ImGui::GetIO(), lang, 16.0f);
        ImGui_ImplDX12_CreateDeviceObjects();
        loadedFontGroup_ = static_cast<uint8_t>(santos::i18n::FontGroupForLanguage(lang));
    }
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
}

void DebugHud::BuildUi(core::SessionController& controller, TestHostGameAdapter& adapter) {
    if (!initialized_) return;

    const auto state = controller.GetState();
    const auto tel = controller.GetTelemetry();
    RuntimeConfig cfg = controller.GetConfig();
    const auto lang = santos::i18n::ResolveLanguage(cfg.uiLanguage);
    const auto wantGroup = static_cast<uint8_t>(santos::i18n::FontGroupForLanguage(lang));
    if (wantGroup != loadedFontGroup_) {
        pendingFontLang_ = static_cast<int>(lang);
    }
    const auto& tr = santos::i18n::Strings(lang);

    ImGui::SetNextWindowPos(ImVec2(18, 18), ImGuiCond_FirstUseEver);
    ImGui::SetNextWindowSize(ImVec2(360, 0), ImGuiCond_FirstUseEver);
    if (ImGui::Begin(tr.thTitle, nullptr, ImGuiWindowFlags_AlwaysAutoResize)) {
        ImGui::Text(tr.thStateFmt, santos::i18n::SessionStateLabel(state, lang));
        ImGui::Text(tr.thChannelFmt, ToString(controller.GetChannel()));
        ImGui::Text(tr.thDaemonIpcFmt, controller.IsDaemonConnected() ? tr.inspConnected : tr.inspDisconnected);
        ImGui::Text(tr.thDisplayFmt,
                    tel.isVirtualDisplay ? tr.thDispVirtual
                    : (tel.isFallbackDisplay ? tr.thDispFallback : tr.thDispStandby));
        ImGui::Text(tr.thCaptureFmt, tel.fps, tel.captureMs);
        ImGui::Text(tr.thVramFmt, tel.vramUsageMb, tel.vramBudgetMb);
        ImGui::Text(tr.thStreamingFmt, adapter.GetStreamingStatusText());

        ImGui::Separator();

        bool onPcChannel = adapter.IsOnPcChannel();
        if (ImGui::Checkbox(tr.thHdmiActive, &onPcChannel)) {
            adapter.SetOnPcChannel(onPcChannel);
        }

        if (state == SessionState::NoSignal) {
            if (ImGui::Button(tr.thPowerOn, ImVec2(-1, 32))) {
                controller.RequestPowerOn();
            }
        } else if (state == SessionState::ActivePc) {
            if (ImGui::Button(tr.thPowerOff, ImVec2(-1, 32))) {
                controller.RequestPowerOff();
            }
            if (ImGui::Button(tr.thReleaseCursor, ImVec2(-1, 0))) {
                controller.SetInputCapturePaused(true);
            }
        } else {
            ImGui::TextDisabled(tr.thTransitionFmt, santos::i18n::SessionStateLabel(state, lang));
        }

        ImGui::Separator();
        bool changed = false;
        changed |= ImGui::Checkbox(tr.thRcasEnable, &cfg.rcasEnabled);
        changed |= ImGui::SliderFloat(tr.thRcasSharpness, &cfg.rcasSharpness, 0.0f, 1.0f, "%.2f");
        changed |= ImGui::Checkbox(tr.thHdrOutput, &cfg.hdrOutput);
        changed |= ImGui::Checkbox(tr.thVramTrim, &cfg.vramTrimEnabled);
        changed |= ImGui::Checkbox(tr.thLockCursorFallback, &cfg.lockCursorOnFallback);
        changed |= ImGui::Checkbox(tr.thRequireVirtual, &cfg.requireVirtualDisplay);
        changed |= ImGui::Checkbox(tr.thCoverTaskbar, &cfg.coverTaskbar);
        if (changed) {
            controller.SetConfig(cfg);
        }

        ImGui::Separator();
        if (!controller.IsDaemonConnected()) {
            if (ImGui::Button(tr.thLaunchDaemon, ImVec2(160, 0))) {
                LaunchDaemonSibling();
            }
            ImGui::SameLine();
            if (ImGui::Button(tr.thReconnectIpc, ImVec2(160, 0))) {
                controller.TryConnectDaemon();
            }
        } else {
            if (ImGui::Button(tr.thOpenWebUi, ImVec2(-1, 0))) {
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
        ImGui::TextUnformatted(tr.thPromptTurnOn);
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

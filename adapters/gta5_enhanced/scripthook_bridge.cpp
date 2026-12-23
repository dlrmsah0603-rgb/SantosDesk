#include "scripthook_bridge.hpp"
#include "santos/i18n.hpp"
#include "santos/logger.hpp"

#include <cstring>

namespace santos::gta5e {

namespace {

// Verified ScriptHookV.dll MSVC x64 mangled exports
constexpr const char* kExpScriptRegister   = "?scriptRegister@@YAXPEAUHINSTANCE__@@P6AXXZ@Z";
constexpr const char* kExpScriptUnregister = "?scriptUnregister@@YAXPEAUHINSTANCE__@@@Z";
constexpr const char* kExpScriptWait       = "?scriptWait@@YAXK@Z";
constexpr const char* kExpNativeInit       = "?nativeInit@@YAX_K@Z";
constexpr const char* kExpNativePush64     = "?nativePush64@@YAX_K@Z";
constexpr const char* kExpNativeCall       = "?nativeCall@@YAPEA_KXZ";

// Verified Day-1 GTA V native hashes (translated by ScriptHookV crossmap)
namespace natives {
constexpr UINT64 kNetworkIsSessionStarted            = 0x9DE624D2FC4B603FULL;
constexpr UINT64 kPlayerId                           = 0x4F8644AF03D0E0D6ULL;
constexpr UINT64 kPlayerPedId                        = 0xD80958FC74E988A6ULL;
constexpr UINT64 kGetEntityCoords                    = 0x3FEF770D40960D5AULL;
constexpr UINT64 kGetInteriorFromEntity              = 0x2107BA504071A6BBULL;
constexpr UINT64 kIsPlayerControlOn                  = 0x49C32D60007AFA47ULL;
constexpr UINT64 kIsPedUsingAnyScenario              = 0x57AB4A3080F85143ULL;
constexpr UINT64 kGetRenderingCam                    = 0x5234F9F10919EABAULL;
constexpr UINT64 kIsControlJustPressed               = 0x580417101DDB492FULL;
constexpr UINT64 kGetTvChannel                       = 0xFC1E275A90D39995ULL;
constexpr UINT64 kSetTvChannel                       = 0xBAABBB23EB6E484EULL;
constexpr UINT64 kGetTvVolume                        = 0x2170813D3DD8661BULL;
constexpr UINT64 kSetTvVolume                        = 0x2982BF73F66E9DDCULL;
constexpr UINT64 kIsNamedRenderTargetRegistered      = 0x78DCDC15C9F116B4ULL;
constexpr UINT64 kGetNamedRenderTargetRenderId       = 0x1A6478B61C6BDC3BULL;
constexpr UINT64 kSetTextRenderId                    = 0x5F15302936E07111ULL;
constexpr UINT64 kDrawRect                           = 0x3A618A217E5154F0ULL;
constexpr UINT64 kBeginTextCommandDisplayHelp        = 0x8509B634FBE7DA11ULL;
constexpr UINT64 kAddTextComponentSubstringPlayerName= 0x6C188BE134E074AAULL;
constexpr UINT64 kGetCamCoord                        = 0xBAC038F7459AE5AEULL;
constexpr UINT64 kGetCamRot                          = 0x7D304C1C955E3E12ULL;
constexpr UINT64 kGetCamFov                          = 0xC3330A45CCCDB26AULL;
constexpr UINT64 kGetGameplayCamCoord                = 0x14D6F5678D8F1B37ULL;
constexpr UINT64 kGetGameplayCamRot                  = 0x837765A25378F0BBULL;
constexpr UINT64 kGetGameplayCamFov                  = 0x65019750A0324133ULL;
constexpr UINT64 kCreateCam                          = 0xC3981DCE61D9E13FULL;
constexpr UINT64 kSetCamCoord                        = 0x4D41783FB745E42EULL;
constexpr UINT64 kSetCamRot                          = 0x85973643155D0B07ULL;
constexpr UINT64 kSetCamFov                          = 0xB13C14F66A00D047ULL;
constexpr UINT64 kRenderScriptCams                   = 0x07E5B515DB0636FCULL;
constexpr UINT64 kDestroyCam                         = 0x865908C81A2C22E9ULL;
constexpr UINT64 kSetControlValueNextFrame           = 0xE8A25867FBA3B05EULL;
constexpr UINT64 kEndTextCommandDisplayHelp          = 0x238FFE5C7B0498A6ULL;
constexpr UINT64 kHideHelpTextThisFrame              = 0xD46923FC481CA285ULL;
constexpr UINT64 kHideHudAndRadarThisFrame           = 0x719FF505F097FD20ULL;
constexpr UINT64 kDisplayRadar                       = 0xA0EBB943C300E693ULL;
constexpr UINT64 kDisableAllControlActions           = 0x5F4B6931816E599BULL;
constexpr UINT64 kDisableControlAction               = 0xFE99B66D079CF6BCULL;
constexpr UINT64 kIsDisabledControlJustPressed       = 0x91AEF906BCA88877ULL;
constexpr UINT64 kSetEntityVisible                   = 0xEA1C610A04DB6BBBULL;
constexpr UINT64 kGetCurrentLanguage                 = 0x2BDD44CC428A7EAEULL;
constexpr UINT64 kSetReducePedModelBudget            = 0x77B5F9A36BF96710ULL;
constexpr UINT64 kSetReduceVehicleModelBudget        = 0x80C527893080CCF3ULL;
constexpr UINT64 kSetPedDensityMultiplierThisFrame   = 0x95E3D6257B166CF2ULL;
constexpr UINT64 kSetVehicleDensityMultiplierThisFrame = 0x245A6883D966D537ULL;
constexpr UINT64 kNewLoadSceneStartSphere            = 0xACCFB4ACF53551B0ULL;
constexpr UINT64 kIsNewLoadSceneActive               = 0xA41A05B6CB741B85ULL;
constexpr UINT64 kNewLoadSceneStop                   = 0xC197616D221FF4A4ULL;
} // namespace natives

struct NativeVector3 {
    float x;
    float y;
    float z;
};

template <typename T>
UINT64 PackArg(T value);

template <>
UINT64 PackArg<int>(int value) {
    return static_cast<UINT64>(static_cast<int64_t>(value));
}

template <>
UINT64 PackArg<uint32_t>(uint32_t value) {
    return static_cast<UINT64>(value);
}

template <>
UINT64 PackArg<bool>(bool value) {
    return value ? 1ULL : 0ULL;
}

template <>
UINT64 PackArg<float>(float value) {
    uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return static_cast<UINT64>(bits);
}

template <>
UINT64 PackArg<const char*>(const char* value) {
    return static_cast<UINT64>(reinterpret_cast<uintptr_t>(value));
}

template <typename R, typename... Args>
R InvokeNative(void(*initFn)(UINT64),
               void(*pushFn)(UINT64),
               UINT64*(*callFn)(),
               UINT64 hash,
               Args... args) {
    initFn(hash);
    (pushFn(PackArg(args)), ...);
    UINT64* ret = callFn();
    if constexpr (std::is_void_v<R>) {
        (void)ret;
        return;
    } else if constexpr (std::is_same_v<R, bool>) {
        return ret && (*ret != 0);
    } else if constexpr (std::is_same_v<R, int>) {
        return ret ? static_cast<int>(*ret) : 0;
    } else if constexpr (std::is_same_v<R, float>) {
        float out = 0.0f;
        if (ret) {
            uint32_t bits = static_cast<uint32_t>(*ret);
            std::memcpy(&out, &bits, sizeof(out));
        }
        return out;
    } else if constexpr (std::is_same_v<R, NativeVector3>) {
        NativeVector3 v{0.0f, 0.0f, 0.0f};
        if (ret) {
            uint32_t bx = static_cast<uint32_t>(ret[0]);
            uint32_t by = static_cast<uint32_t>(ret[1]);
            uint32_t bz = static_cast<uint32_t>(ret[2]);
            std::memcpy(&v.x, &bx, sizeof(float));
            std::memcpy(&v.y, &by, sizeof(float));
            std::memcpy(&v.z, &bz, sizeof(float));
        }
        return v;
    } else {
        static_assert(!sizeof(R*), "Unsupported native return type");
    }
}

constexpr float    kMutedTvVolumeDb  = -36.0f;
constexpr uint64_t kPrewarmHoldMs    = 1500;

} // namespace

ScriptHookBridge& ScriptHookBridge::Instance() {
    static ScriptHookBridge inst;
    return inst;
}

bool ScriptHookBridge::Initialize(HMODULE asiModule) {
    if (loaded_.load()) return true;

    HMODULE shv = GetModuleHandleW(L"ScriptHookV.dll");
    if (!shv) {
        SANTOS_LOG_INFO("[SHV] ScriptHookV.dll not loaded; running in DX12 + F9 Inspector fallback mode.");
        return false;
    }

    fnScriptRegister_   = reinterpret_cast<ScriptRegisterFn>(GetProcAddress(shv, kExpScriptRegister));
    fnScriptUnregister_ = reinterpret_cast<ScriptUnregisterFn>(GetProcAddress(shv, kExpScriptUnregister));
    fnScriptWait_       = reinterpret_cast<ScriptWaitFn>(GetProcAddress(shv, kExpScriptWait));
    fnNativeInit_       = reinterpret_cast<NativeInitFn>(GetProcAddress(shv, kExpNativeInit));
    fnNativePush64_     = reinterpret_cast<NativePush64Fn>(GetProcAddress(shv, kExpNativePush64));
    fnNativeCall_       = reinterpret_cast<NativeCallFn>(GetProcAddress(shv, kExpNativeCall));

    if (!fnScriptRegister_ || !fnScriptUnregister_ || !fnScriptWait_ ||
        !fnNativeInit_ || !fnNativePush64_ || !fnNativeCall_) {
        SANTOS_LOG_ERR("[SHV] ScriptHookV.dll is present but required exports are missing.");
        return false;
    }

    shuttingDown_.store(false);
    loaded_.store(true);
    {
        std::lock_guard<std::mutex> lock(snapshotMutex_);
        snapshot_.scriptHookLoaded = true;
    }

    fnScriptRegister_(asiModule, &ScriptHookBridge::ScriptMain);
    registered_.store(true);
    SANTOS_LOG_INFO("[SHV] Registered hybrid ScriptHookV bridge successfully.");
    return true;
}

void ScriptHookBridge::Shutdown(HMODULE asiModule) {
    shuttingDown_.store(true);
    if (registered_.exchange(false) && fnScriptUnregister_) {
        fnScriptUnregister_(asiModule);
    }
    loaded_.store(false);
}

bool ScriptHookBridge::IsOnPcChannel() const noexcept {
    if (bypassRpCheck_.load()) {
        return true;
    }
    if (!loaded_.load()) {
        return false;
    }
    return hdmiPcSelected_.load();
}

bool ScriptHookBridge::IsHdmiStandbyActive() const noexcept {
    return hdmiPcSelected_.load() && sessionState_.load() == SessionState::NoSignal;
}

void ScriptHookBridge::SetSessionState(SessionState state) {
    sessionState_.store(state);
}

void ScriptHookBridge::SetSkipOriginalTvPass(bool skip) {
    skipOriginalTvPass_.store(skip);
}

void ScriptHookBridge::SetThrottleStreaming(bool throttle) {
    throttleStreaming_.store(throttle);
}

void ScriptHookBridge::RequestPrewarmStreaming() {
    prewarmRequested_.store(true);
}

void ScriptHookBridge::SetBypassRpCheck(bool bypass) {
    bypassRpCheck_.store(bypass);
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    snapshot_.bypassRpCheck = bypass;
}

void ScriptHookBridge::ToggleHdmiPcChannel() {
    pendingToggleHdmi_.store(true);
}

void ScriptHookBridge::ForceExitStandby() {
    skipStandbyOnNextNoSignal_.store(true);
    hdmiPcSelected_.store(false);
}

void ScriptHookBridge::RequestProbeTvScreen() {
    probeTvScreenRequested_.store(true);
}

bool ScriptHookBridge::ConsumePendingPowerOn() {
    return pendingPowerOn_.exchange(false);
}

bool ScriptHookBridge::ConsumePendingResumePcControl() {
    return pendingResumePcControl_.exchange(false);
}

RpSnapshot ScriptHookBridge::GetSnapshot() const {
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    return snapshot_;
}

void ScriptHookBridge::ScriptMain() {
    auto& self = Instance();
    SANTOS_LOG_INFO("[SHV] ScriptMain fiber started.");
    while (!self.shuttingDown_.load()) {
        self.TickScript();
        self.fnScriptWait_(0);
    }
    self.ReleaseLockedCamera();
    self.RestoreTvChannelIfPaused();
    self.RestoreTvVolumeIfMuted();
    self.ApplyStreamingBudgetIfChanged(false);
    SANTOS_LOG_INFO("[SHV] ScriptMain fiber stopped.");
}

void ScriptHookBridge::AcquireLockedCamera() {
    if (lockedCamHandle_ != 0 || !fnNativeInit_ || !fnNativePush64_ || !fnNativeCall_) {
        return;
    }

    NativeVector3 pos{};
    NativeVector3 rot{};
    float fov = 50.0f;
    const char* srcLabel = "saved";
    int activeCam = -1;

    if (hasSavedTvCam_) {
        pos = {savedTvCamPos_[0], savedTvCamPos_[1], savedTvCamPos_[2]};
        rot = {savedTvCamRot_[0], savedTvCamRot_[1], savedTvCamRot_[2]};
        fov = savedTvCamFov_;
    } else {
        activeCam = InvokeNative<int>(
            fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetRenderingCam);
        const bool useScriptCam = (activeCam != -1);
        srcLabel = useScriptCam ? "script" : "gameplay";

        pos = useScriptCam
            ? InvokeNative<NativeVector3>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetCamCoord, activeCam)
            : InvokeNative<NativeVector3>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetGameplayCamCoord);
        rot = useScriptCam
            ? InvokeNative<NativeVector3>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetCamRot, activeCam, 2)
            : InvokeNative<NativeVector3>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetGameplayCamRot, 2);
        fov = useScriptCam
            ? InvokeNative<float>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetCamFov, activeCam)
            : InvokeNative<float>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetGameplayCamFov);

        savedTvCamPos_[0] = pos.x; savedTvCamPos_[1] = pos.y; savedTvCamPos_[2] = pos.z;
        savedTvCamRot_[0] = rot.x; savedTvCamRot_[1] = rot.y; savedTvCamRot_[2] = rot.z;
        savedTvCamFov_    = (fov > 10.0f ? fov : 50.0f);

        const int ped = InvokeNative<int>(
            fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kPlayerPedId);
        if (ped != 0) {
            const NativeVector3 pedPos = InvokeNative<NativeVector3>(
                fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetEntityCoords, ped, true);
            savedTvAnchorPos_[0] = pedPos.x;
            savedTvAnchorPos_[1] = pedPos.y;
            savedTvAnchorPos_[2] = pedPos.z;
        } else {
            savedTvAnchorPos_[0] = pos.x;
            savedTvAnchorPos_[1] = pos.y;
            savedTvAnchorPos_[2] = pos.z;
        }
        hasSavedTvCam_ = true;
    }

    const int cam = InvokeNative<int>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kCreateCam, "DEFAULT_SCRIPTED_CAMERA", true);
    if (cam != 0) {
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kSetCamCoord, cam, pos.x, pos.y, pos.z);
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kSetCamRot, cam, rot.x, rot.y, rot.z, 2);
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kSetCamFov, cam, fov > 10.0f ? fov : 50.0f);
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kRenderScriptCams, true, false, 0, true, false);
        lockedCamHandle_ = cam;
        SANTOS_LOG_INFO("[SHV] Locked TV camera (cam=%d, src=%s(%d), fov=%.1f, pos=(%.1f, %.1f, %.1f))",
                        cam, srcLabel, activeCam, fov, pos.x, pos.y, pos.z);
    }
}

void ScriptHookBridge::ReleaseLockedCamera() {
    if (pedHiddenByUs_ && fnNativeInit_ && fnNativePush64_ && fnNativeCall_) {
        const int targetPed = hiddenPedHandle_ != 0
            ? hiddenPedHandle_
            : InvokeNative<int>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kPlayerPedId);
        if (targetPed != 0) {
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                               natives::kSetEntityVisible, targetPed, true, false);
        }
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kDisplayRadar, true);
        pedHiddenByUs_ = false;
        hiddenPedHandle_ = 0;
        SANTOS_LOG_INFO("[SHV] Restored player ped visibility and radar (ped=%d)", targetPed);
    }
    if (lockedCamHandle_ == 0 || !fnNativeInit_ || !fnNativePush64_ || !fnNativeCall_) {
        return;
    }
    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                       natives::kRenderScriptCams, false, false, 0, true, false);
    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                       natives::kDestroyCam, lockedCamHandle_, false);
    SANTOS_LOG_INFO("[SHV] Released locked TV camera (cam=%d)", lockedCamHandle_);
    lockedCamHandle_ = 0;
}

void ScriptHookBridge::RestoreTvVolumeIfMuted() {
    if (tvMutedByUs_ && fnNativeInit_ && fnNativePush64_ && fnNativeCall_) {
        const float vol = (savedTvVolume_ > -30.0f) ? savedTvVolume_ : 0.0f;
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvVolume, vol);
        tvMutedByUs_ = false;
        tvVolumeNeedsRestore_ = true;
        SANTOS_LOG_INFO("[SHV] Restored GTA TV volume (%.1f dB)", vol);
    }
}

void ScriptHookBridge::RestoreTvChannelIfPaused() {
    if (tvPausedByUs_ && fnNativeInit_ && fnNativePush64_ && fnNativeCall_) {
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvChannel, savedTvChannel_);
        tvPausedByUs_ = false;
        savedTvChannel_ = -1;
    }
}

void ScriptHookBridge::ApplyStreamingBudgetIfChanged(bool reduce) {
    if (reduce == budgetReducedByUs_) return;
    if (!fnNativeInit_ || !fnNativePush64_ || !fnNativeCall_) return;

    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetReducePedModelBudget, reduce);
    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetReduceVehicleModelBudget, reduce);
    budgetReducedByUs_ = reduce;
    SANTOS_LOG_INFO("[SHV] Streaming model budget reduced=%d", reduce ? 1 : 0);
}

void ScriptHookBridge::ShowHelpText(const char* text) const {
    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                       natives::kBeginTextCommandDisplayHelp, "STRING");
    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                       natives::kAddTextComponentSubstringPlayerName, text);
    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                       natives::kEndTextCommandDisplayHelp, 0, false, false, 4500);
}

void ScriptHookBridge::TickScript() {
    // 0. Detect GTA V UI language once (0=en .. 8=ko .. 12=zh-CN)
    if (gtaLanguage_.load() < 0) {
        const int detected = InvokeNative<int>(
            fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetCurrentLanguage);
        if (detected >= 0 && detected < static_cast<int>(santos::i18n::UiLanguage::Count)) {
            gtaLanguage_.store(detected);
            SANTOS_LOG_INFO("[SHV] Detected GTA V language id=%d (%s)",
                            detected, santos::i18n::ToCode(santos::i18n::FromGtaLanguageId(detected)));
        }
    }

    // 1. Online session guard (single-player offline only)
    const bool online = InvokeNative<bool>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kNetworkIsSessionStarted);
    onlineSession_.store(online);
    if (online) {
        ReleaseLockedCamera();
        if (hdmiPcSelected_.exchange(false)) {
            RestoreTvChannelIfPaused();
            RestoreTvVolumeIfMuted();
        }
        ApplyStreamingBudgetIfChanged(false);
        std::lock_guard<std::mutex> lock(snapshotMutex_);
        snapshot_.onlineSession = true;
        snapshot_.hdmiPcSelected = false;
        snapshot_.streamingThrottled = false;
        return;
    }

    // 2. Query player & TV RP state
    const int playerId = InvokeNative<int>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kPlayerId);
    const int ped = InvokeNative<int>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kPlayerPedId);
    const int interior = InvokeNative<int>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetInteriorFromEntity, ped);
    const int tvChannel = InvokeNative<int>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetTvChannel);
    const int renderingCam = InvokeNative<int>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetRenderingCam);
    const bool usingScenario = InvokeNative<bool>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kIsPedUsingAnyScenario, ped);
    const bool controlOn = InvokeNative<bool>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kIsPlayerControlOn, playerId);

    // 3. Query named render target "tvscreen"
    const bool tvReg = InvokeNative<bool>(
        fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kIsNamedRenderTargetRegistered, "tvscreen");
    const int tvRenderId = tvReg
        ? InvokeNative<int>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                            natives::kGetNamedRenderTargetRenderId, "tvscreen")
        : 0;

    const bool isIndoors = (interior != 0);
    const bool isTvOn    = (tvChannel != -1);
    const bool isSeated  = isIndoors && isTvOn && (tvReg || renderingCam != -1 || usingScenario || !controlOn);
    seatedWatchingTv_.store(isSeated);

    const bool bypass   = bypassRpCheck_.load();
    const auto curState = sessionState_.load();
    const bool freeRoam = (curState == SessionState::ActivePc) && freeRoamMode_.load();

    // 4. Manual HDMI 2 / PC standby & TV toggle control in NO_SIGNAL:
    //    - Watching GTA TV + H -> enter HDMI 2 / PC standby screen (turns off GTA TV, locks view)
    //    - In standby + Ctrl+F8 -> boot My PC (handled by SessionController::TogglePower)
    //    - In standby + H      -> return to live GTA TV (releases camera & re-triggers native TV)
    //    - In standby + E      -> turn TV completely off (pure black) & return to free-roam
    const bool hNow = (GetAsyncKeyState('H') & 0x8000) != 0;
    const bool hEdge = hNow && !hKeyPrev_;
    hKeyPrev_ = hNow;

    if (curState == SessionState::Booting) {
        skipStandbyOnNextNoSignal_.store(false);
        pendingReturnToTv_ = false;
        standbySettleTicks_ = 0;
        reopenGtaTvTicks_ = 0;
        reopeningGtaTv_.store(false);
    }

    const bool inspectorToggle = pendingToggleHdmi_.exchange(false);
    if (curState == SessionState::NoSignal) {
        if (skipStandbyOnNextNoSignal_.exchange(false)) {
            hdmiPcSelected_.store(false);
            pendingReturnToTv_ = false;
            standbySettleTicks_ = 0;
            blankTvTicks_ = 15;
        }
        if (suppressPauseTicks_ > 0) {
            --suppressPauseTicks_;
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                               natives::kDisableControlAction, 0, 200, true);
        }
        if (hdmiPcSelected_.load()) {
            if (standbySettleTicks_ > 0) {
                --standbySettleTicks_;
            }
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                               natives::kDisableControlAction, 0, 200, true);
            const bool escPressed = InvokeNative<bool>(
                fnNativeInit_, fnNativePush64_, fnNativeCall_,
                natives::kIsDisabledControlJustPressed, 0, 200);
            bool ePressed = false;
            if (standbyIgnoreETicks_ > 0) {
                --standbyIgnoreETicks_;
            } else {
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                   natives::kDisableControlAction, 0, 51, true);
                ePressed = InvokeNative<bool>(
                    fnNativeInit_, fnNativePush64_, fnNativeCall_,
                    natives::kIsDisabledControlJustPressed, 0, 51);
            }
            if (hEdge) {
                pendingReturnToTv_ = true;
            }
            if (ePressed || escPressed || inspectorToggle) {
                if (escPressed) {
                    suppressPauseTicks_ = 6;
                }
                hdmiPcSelected_.store(false);
                tvPowerOffSent_ = false;
                standbyIgnoreETicks_ = 0;
                standbySettleTicks_ = 0;
                pendingReturnToTv_ = false;
                hasSavedTvCam_ = false;
                tvPausedByUs_ = false;
                savedTvChannel_ = -1;
                reopenGtaTvTicks_ = 0;
                reopeningGtaTv_.store(false);
                blankTvTicks_ = 15;
                ReleaseLockedCamera();
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvChannel, -1);
                RestoreTvVolumeIfMuted();
                SANTOS_LOG_INFO("[SHV] Exited HDMI 2 / PC standby via %s -> TV off (black) + free-roam",
                                escPressed ? "ESC" : "E");
            } else if (pendingReturnToTv_ && standbySettleTicks_ == 0) {
                pendingReturnToTv_ = false;
                hdmiPcSelected_.store(false);
                tvPowerOffSent_ = false;
                standbyIgnoreETicks_ = 0;
                hasSavedTvCam_ = false;
                tvPausedByUs_ = false;
                savedTvChannel_ = -1;
                ReleaseLockedCamera();
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvChannel, -1);
                RestoreTvVolumeIfMuted();
                reopenGtaTvTicks_ = 70;
                reopeningGtaTv_.store(true);
                SANTOS_LOG_INFO("[SHV] Pressed H in standby -> returning to live GTA TV");
            }
        } else if (reopenGtaTvTicks_ == 0 && (inspectorToggle || (hEdge && (isSeated || bypass)))) {
            hdmiPcSelected_.store(true);
            standbyIgnoreETicks_ = 6;
            standbySettleTicks_ = 28;
            pendingReturnToTv_ = false;
            SANTOS_LOG_INFO("[SHV] Switched TV to HDMI 2 / PC standby mode");
        }
    }

    const bool standbyActive = (curState == SessionState::NoSignal) && hdmiPcSelected_.load();
    const bool takeoverTv    = (curState != SessionState::NoSignal) || standbyActive;

    // While virtual PC is active (BOOTING / ACTIVE_PC / SHUTTING_DOWN) OR in H standby mode:
    //   - mute GTA TV audio and turn off GTA's native TV broadcast so it never overwrites tvscreen
    //   - in normal PC/standby mode: lock TV camera, hide ped & minimap, block game controls in ActivePc
    //   - in Alt+F8 free-roam mode: release camera/ped/controls so player can walk around while TV stays ON,
    //     and steal E (INPUT_CONTEXT = 51) near the TV to snap back into locked TV view + PC control.
    if (takeoverTv) {
        const bool freeRoamShutdown = (curState == SessionState::ShuttingDown) && skipStandbyOnNextNoSignal_.load();
        if (curState != SessionState::NoSignal && !skipStandbyOnNextNoSignal_.load()) {
            hdmiPcSelected_.store(true);
        }

        if (!tvMutedByUs_) {
            const float curVol = InvokeNative<float>(
                fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetTvVolume);
            if (curVol > -30.0f) {
                savedTvVolume_ = curVol;
            } else if (!tvVolumeNeedsRestore_) {
                savedTvVolume_ = 0.0f;
            }
            InvokeNative<void>(
                fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvVolume, kMutedTvVolumeDb);
            tvMutedByUs_ = true;
            tvVolumeNeedsRestore_ = true;
            SANTOS_LOG_INFO("[SHV] Muted GTA TV audio (saved=%.1f dB)", savedTvVolume_);
        }
        if (tvChannel != -1) {
            if (!tvPausedByUs_) {
                savedTvChannel_ = tvChannel;
                tvPausedByUs_ = true;
                SANTOS_LOG_INFO("[SHV] Paused GTA TV broadcast (saved ch=%d) for virtual desktop FBO", savedTvChannel_);
            }
            if (!tvPowerOffSent_) {
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                   natives::kSetControlValueNextFrame, 0, 51, 1.0f);
                tvPowerOffSent_ = true;
                standbyIgnoreETicks_ = 6;
                SANTOS_LOG_INFO("[SHV] Sent single E pulse to turn off GTA native TV script");
            }
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvChannel, -1);
        }

        if (freeRoam || freeRoamShutdown) {
            // Alt+F8 free-roam (or shutting down from free-roam / Ctrl+Alt+F8): keep camera/ped/radar unlocked.
            if (lockedCamHandle_ != 0) {
                ReleaseLockedCamera();
            }
            // Steal E (INPUT_CONTEXT = 51) near the saved TV location only while ActivePc free-roam is active.
            bool nearTv = false;
            if (freeRoam && hasSavedTvCam_ && ped != 0) {
                const NativeVector3 pedPos = InvokeNative<NativeVector3>(
                    fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetEntityCoords, ped, true);
                const float dx = pedPos.x - savedTvAnchorPos_[0];
                const float dy = pedPos.y - savedTvAnchorPos_[1];
                const float dz = pedPos.z - savedTvAnchorPos_[2];
                nearTv = (dx * dx + dy * dy + dz * dz) <= 16.0f; // 4.0m radius
            }
            if (nearTv) {
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                   natives::kDisableControlAction, 0, 51, true);
                if (!freeRoamNearTvPromptShown_) {
                    ShowHelpText("~g~[E]~s~ 내 PC 조작");
                    freeRoamNearTvPromptShown_ = true;
                }
                const bool ePressed = InvokeNative<bool>(
                    fnNativeInit_, fnNativePush64_, fnNativeCall_,
                    natives::kIsDisabledControlJustPressed, 0, 51);
                if (ePressed) {
                    pendingResumePcControl_.store(true);
                    freeRoamNearTvPromptShown_ = false;
                    SANTOS_LOG_INFO("[SHV] Captured E near TV -> requesting resume of locked PC control");
                }
            } else {
                freeRoamNearTvPromptShown_ = false;
            }
        } else {
            freeRoamNearTvPromptShown_ = false;
            AcquireLockedCamera();
            const bool showActivePcHelp = (curState == SessionState::ActivePc) && (GetTickCount64() < activePcHelpUntilMs_);
            if (curState != SessionState::NoSignal && !showActivePcHelp) {
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kHideHelpTextThisFrame);
            }
            if (curState == SessionState::ActivePc) {
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                   natives::kDisableAllControlActions, 0);
            }
            if (lockedCamHandle_ != 0 && ped != 0) {
                if (!pedHiddenByUs_ || hiddenPedHandle_ != ped) {
                    pedHiddenByUs_ = true;
                    hiddenPedHandle_ = ped;
                    SANTOS_LOG_INFO("[SHV] Hiding player ped and radar while TV camera is locked (ped=%d)", ped);
                }
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                   natives::kSetEntityVisible, ped, false, false);
                InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                   natives::kDisplayRadar, false);
                if (curState != SessionState::NoSignal && !showActivePcHelp) {
                    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                       natives::kHideHudAndRadarThisFrame);
                }
            }
        }
    } else {
        tvPowerOffSent_ = false;
        hasSavedTvCam_ = false;
        freeRoamNearTvPromptShown_ = false;
        if (lockedCamHandle_ != 0) {
            ReleaseLockedCamera();
        }
        if (tvPausedByUs_) {
            // Keep GTA TV channel OFF (-1) so ob_tv.c never gets desynced with a frozen channel.
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvChannel, -1);
            tvPausedByUs_ = false;
            savedTvChannel_ = -1;
            RestoreTvVolumeIfMuted();
            SANTOS_LOG_INFO("[SHV] Kept GTA TV off (-1) and restored audio volume");
        }
        if (tvVolumeNeedsRestore_ && tvChannel != -1) {
            const float vol = (savedTvVolume_ > -30.0f) ? savedTvVolume_ : 0.0f;
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTvVolume, vol);
            tvVolumeNeedsRestore_ = false;
            SANTOS_LOG_INFO("[SHV] Re-applied GTA TV volume (%.1f dB) after TV turned back on", vol);
        }
        if (reopenGtaTvTicks_ > 0) {
            if (tvChannel != -1) {
                reopenGtaTvTicks_ = 0;
                reopeningGtaTv_.store(false);
                SANTOS_LOG_INFO("[SHV] Live GTA TV resumed (ch=%d)", tvChannel);
            } else {
                --reopenGtaTvTicks_;
                if (reopenGtaTvTicks_ == 60 || reopenGtaTvTicks_ == 48 || reopenGtaTvTicks_ == 36 ||
                    reopenGtaTvTicks_ == 24 || reopenGtaTvTicks_ == 12 || reopenGtaTvTicks_ == 4) {
                    InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                                       natives::kSetControlValueNextFrame, 0, 51, 1.0f);
                    SANTOS_LOG_INFO("[SHV] Pulsed E to turn live GTA TV back on (ticksLeft=%d)", reopenGtaTvTicks_);
                }
                if (reopenGtaTvTicks_ == 0) {
                    reopeningGtaTv_.store(false);
                }
            }
        }
    }

    const bool onPcChannel = bypass || hdmiPcSelected_.load();

    // 6. Quiet single-shot help prompt on state transitions (never spamming beep)
    int helpMode = 0;
    if (curState == SessionState::ActivePc && !freeRoam) {
        helpMode = 3;
    } else if (curState == SessionState::NoSignal) {
        if (hdmiPcSelected_.load()) {
            helpMode = 2;
        } else if (isSeated) {
            helpMode = 1;
        }
    }
    const int langOv = uiLanguageOverride_.load();
    const auto activeLang = (langOv >= 0)
        ? santos::i18n::FromGtaLanguageId(langOv)
        : santos::i18n::FromGtaLanguageId(gtaLanguage_.load());
    const auto& tr = santos::i18n::Strings(activeLang);
    if (helpMode != 0 && helpMode != lastHelpMode_) {
        if (helpMode == 1) {
            ShowHelpText(tr.helpEnterStandby);
        } else if (helpMode == 2) {
            ShowHelpText(tr.helpStandbyControls);
        } else if (helpMode == 3) {
            activePcHelpUntilMs_ = GetTickCount64() + 4800;
            ShowHelpText(tr.helpActivePcControls);
        }
        lastHelpTickMs_ = GetTickCount64();
    }
    lastHelpMode_ = helpMode;
    (void)onPcChannel;

    // 7. tvscreen marker & broadcast blanking pass
    uint64_t tvDrawTick = 0;
    const bool probeNow = probeTvScreenRequested_.exchange(false);
    if (tvReg && tvRenderId > 1 && (hdmiPcSelected_.load() || skipOriginalTvPass_.load() || probeNow)) {
        blankTvTicks_ = 0;
        tvDrawTick = GetTickCount64();
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTextRenderId, tvRenderId);
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kDrawRect,
                           0.5f, 0.5f, 1.0f, 1.0f, 2, 4, 8, 255);
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTextRenderId, 1);
    } else if (blankTvTicks_ > 0 && reopenGtaTvTicks_ == 0) {
        --blankTvTicks_;
        if (tvReg && tvRenderId > 1) {
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTextRenderId, tvRenderId);
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kDrawRect,
                               0.5f, 0.5f, 1.0f, 1.0f, 0, 0, 0, 255);
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kSetTextRenderId, 1);
        }
    }

    // 8. World streaming throttle & pre-warm
    const bool shouldThrottle = throttleStreaming_.load();
    ApplyStreamingBudgetIfChanged(shouldThrottle);
    if (shouldThrottle) {
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kSetPedDensityMultiplierThisFrame, 0.0f);
        InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kSetVehicleDensityMultiplierThisFrame, 0.0f);
    }

    if (prewarmRequested_.exchange(false)) {
        const NativeVector3 coords = InvokeNative<NativeVector3>(
            fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kGetEntityCoords, ped, true);
        InvokeNative<bool>(fnNativeInit_, fnNativePush64_, fnNativeCall_,
                           natives::kNewLoadSceneStartSphere, coords.x, coords.y, coords.z, 45.0f, 0);
        prewarmActive_ = true;
        prewarmStartTickMs_ = GetTickCount64();
        SANTOS_LOG_INFO("[SHV] Pre-warm scene sphere started at (%.1f, %.1f, %.1f)",
                        coords.x, coords.y, coords.z);
    }

    if (prewarmActive_ && (GetTickCount64() - prewarmStartTickMs_) >= kPrewarmHoldMs) {
        if (InvokeNative<bool>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kIsNewLoadSceneActive)) {
            InvokeNative<void>(fnNativeInit_, fnNativePush64_, fnNativeCall_, natives::kNewLoadSceneStop);
        }
        prewarmActive_ = false;
        SANTOS_LOG_INFO("[SHV] Pre-warm scene sphere completed.");
    }

    // 9. Publish snapshot
    {
        std::lock_guard<std::mutex> lock(snapshotMutex_);
        snapshot_.scriptHookLoaded   = true;
        snapshot_.onlineSession      = false;
        snapshot_.isIndoors          = isIndoors;
        snapshot_.tvChannel          = tvChannel;
        snapshot_.isSeatedWatchingTv = isSeated;
        snapshot_.hdmiPcSelected     = hdmiPcSelected_.load();
        snapshot_.bypassRpCheck      = bypass;
        snapshot_.tvScreenRegistered = tvReg;
        snapshot_.tvScreenRenderId   = tvRenderId;
        snapshot_.streamingThrottled = shouldThrottle;
        snapshot_.prewarmActive      = prewarmActive_;
        snapshot_.gtaLanguage        = gtaLanguage_.load();
        if (tvDrawTick != 0) {
            snapshot_.tvScreenDrawTickMs = tvDrawTick;
        }
    }
}

} // namespace santos::gta5e

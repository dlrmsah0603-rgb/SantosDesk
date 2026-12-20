# SantosDesk

Windows 11 x64 환경에서 **《GTA V 인핸스드(Enhanced, DirectX 12)》**의 실내 TV 화면(FBO)에 실제 PC의 독립된 윈도우 바탕화면을 실시간 렌더링하고 조작하는 3계층 모듈러 모드입니다.

추후 **《GTA VI》 PC판**으로의 빠른 이식과 **에뮬레이터(`HDMI 1 / Console`)** 확장을 고려해 OS/데스크톱 제어, 범용 DX12 렌더링 코어, 게임 어댑터를 완전히 분리했습니다.

## 아키텍처

```text
SantosDesk/
├── shared/                     # 공통 헤더 (IPC 프로토콜, IVideoSource, IGameAdapter, PatternScanner, Logger)
├── daemon/                     # [Layer 1] SantosDesk.Daemon.exe (OS 제어, 독립 바탕화면, 웹 설정 서버)
│   ├── vdd/                    # MttVDD 제어 및 모니터 폴백 탐색
│   ├── watchdog/               # 타겟 프로세스 종료/크래시 감시 및 안전 복구
│   ├── desktop_layer/          # %USERPROFILE%\SantosDesk_Desktop 전용 HWND_BOTTOM 셸 (D2D/DW/WIC)
│   └── web_server/             # 로컬 HTTP 설정 서버 (http://localhost:28500)
├── core/                       # [Layer 2] SantosDesk.Core.lib (범용 DX12 코어)
│   ├── sources/                # DesktopDuplicationSource (D3D11.4 Zero-Copy) + LibretroSource 스텁
│   ├── renderer/               # DX12 Quad Blit + D3D12MA + 커서 합성 + RT 배리어 보호
│   ├── shaders/                # HLSL SM 6.0 셰이더 (dxc.exe 오프라인 컴파일)
│   ├── input_vram/             # Always Focused 패치, ClipCursor, XInput 차단, IDXGIDevice3::Trim()
│   └── session/                # Disguised Loading 상태 머신 및 Named Pipe IPC 클라이언트
├── adapters/
│   └── gta5_enhanced/          # [Layer 3] SantosDesk.Adapter.GTA5E.asi (안티치트 가드, DX12 훅, RE 스텁)
└── testhost/                   # [검증용] SantosDesk.TestHost.exe (가상 TV FBO 독립 DX12 앱)
```

## 요구 사항

- Windows 11 x64
- Visual Studio 2022 (MSVC C++20, CMake 포함)
- Windows 10/11 SDK (`dxc.exe` 포함)
- (선택) [Virtual Display Driver (MttVDD)](https://github.com/itsmikethetech/Virtual-Display-Driver)
  - 미설치 환경에서는 보조 모니터 또는 단일 모니터 폴백으로 동작합니다.

## 빌드 방법

CMake 프리셋(`vs2022-x64`)으로 구성 및 빌드할 수 있습니다. 첫 구성 시 `FetchContent`로 의존성(`D3D12MemoryAllocator`, `MinHook`, `nlohmann/json`, `cpp-httplib`, `Dear ImGui`)을 다운로드합니다.

```powershell
cmake --preset vs2022-x64
cmake --build build --config Debug --parallel
```

빌드 산출물 (`Debug` 기준):

- `build/daemon/Debug/SantosDesk.Daemon.exe`
- `build/core/Debug/SantosDesk.Core.lib`
- `build/testhost/Debug/SantosDesk.TestHost.exe`
- `build/adapters/gta5_enhanced/Debug/SantosDesk.Adapter.GTA5E.asi`

## TestHost로 실행 및 검증

1. `SantosDesk.Daemon.exe`를 실행합니다.
   - 웹 설정 패널: `http://localhost:28500`
   - 전용 바탕화면 폴더: `%USERPROFILE%\SantosDesk_Desktop` (기본 Windows 바탕화면은 건드리지 않습니다.)
2. `SantosDesk.TestHost.exe`를 실행합니다.
3. `[F8]` 또는 ImGui 패널의 **Power On TV [F8]** 버튼으로 전체 흐름을 확인할 수 있습니다.
   - `NO_SIGNAL` → `BOOTING`(위장 로딩 + VRAM Trim + 디스플레이 마운트) → `ACTIVE_PC`(실시간 Blit + RCAS + 커서 합성) → `SHUTTING_DOWN`(`layout.json` 저장 + 언마운트 + 프리웜)

### 단축키 및 패드 조작

- **전원 켜기 / 끄기:** `F8` (또는 바탕화면의 `⏻ PC 끄기 (게임 복귀)` 아이콘 더블클릭)
- **비상 커서/포커스 해제:** `Ctrl + Alt + F8`
- **패드 1단계(일시 게임 복귀):** `LB + RB + Back` 짧게 탭
- **패드 2단계(PC 완전 종료):** `LB + RB + Back` 1.5초 이상 홀드 또는 `LB + RB + Start`

## GTA V Enhanced 어댑터 주의사항 및 배포

- `SantosDesk.Adapter.GTA5E.asi`는 **싱글플레이 오프라인(`-nobattleye`) 전용**입니다.
- `-nobattleye` 인자가 없거나 BattlEye/온라인 세션(`NETWORK_IS_SESSION_STARTED`)이 감지되면 즉시 언로드됩니다.
- **하이브리드 구조:** 동적 `ScriptHookV.dll` 런타임 브리지(RP 상태·프롬프트·스트리밍 스로틀/프리웜·온라인 감지) + DX12 오프스크린 RT 트래커(`CreateRenderTargetView`, `OMSetRenderTargets`, `ResourceBarrier`, `ResizeBuffers`) + 기본 숨김 **`F9` ImGui RT 인스펙터**.
- **인게임 조작 (엄격한 RP 모드):**
  - 실내 소파 착석 + TV ON → **`H`**: `HDMI 2 / PC` 전환 (TV 음소거 + 안내 표시)
  - `HDMI 2 / PC` 선택 상태 → **`E`** 또는 **`F8`**: 가상 PC 부팅
  - 개발/검증용 오버레이: **`F9`** (RT 후보 확인, `Lock`/`Save`, `Bypass RP Check (Debug)`)
- **배포 스크립트:**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\deploy_gta5e.ps1
```

## 주요 설정

데몬 웹 UI(`http://localhost:28500`)에서 실시간으로 조정할 수 있으며 `%LOCALAPPDATA%\SantosDesk\config.json`에 저장됩니다.

- **FSR RCAS Sharpening** 토글 및 강도 (`0.00` ~ `1.00`)
- **HDR10 Output (Rec.2020 PQ)** 토글
- **VRAM Trim (`IDXGIDevice3::Trim`)** 토글
- **단일 모니터 폴백 시 커서 가두기** 토글
- **Require Virtual Display (MttVDD Only)** 토글 (활성 시 물리 모니터 폴백 차단)
- **Cover Taskbar** 토글 (전체화면 셸 vs 작업표시줄 영역 `rcWork` 유지, 실시간 적용)
- **독립 바탕화면 배경화면 선택** (웹 UI 경로/찾아보기/기본값 복원 및 셸 우클릭 메뉴, 종횡비 유지 중앙 크롭)
- **독립 바탕화면 다중 선택/삭제** (`Ctrl+클릭`, `Ctrl+A`, 드래그 사각 선택, 다중 드래그 스냅, `Delete`/우클릭 휴지통 삭제)
- **감지된 디스플레이 목록 및 새로고침**
- 원격 **PC 끄기**, **비상 커서 해제**, **데몬 종료**

## 자동화 테스트

데몬 HTTP API, Phase 2 설정 검증, Named Pipe IPC 양방향 푸시, `requireVirtualDisplay` 폴백 차단 및 정상 종료(`quit_daemon`)를 한 번에 검증할 수 있습니다.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\test_daemon.ps1
```

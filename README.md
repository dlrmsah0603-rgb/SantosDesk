# SantosDesk

Windows 11 x64 환경에서 **《GTA V 인핸스드(Enhanced, DirectX 12)》**의 실내 TV 화면(FBO)에 실제 PC의 독립된 윈도우 바탕화면을 실시간 렌더링하고 조작하는 3계층 모듈러 모드입니다.

추후 **《GTA VI》 PC판**으로의 빠른 이식과 **에뮬레이터(`HDMI 1 / Console`)** 확장을 고려해 OS/데스크톱 제어, 범용 DX12 렌더링 코어, 게임 어댑터를 완전히 분리했습니다.

> **links**
> 
> [Nexus Mods](https://www.nexusmods.com/gta5enhanced/mods/2235)
> 
> [GTA5-Mods](https://www.gta5-mods.com/ko/scripts/santosdesk)

## 아키텍처

```text
SantosDesk/
├── shared/                     # 공통 헤더 (IPC 프로토콜, IVideoSource, IGameAdapter, PatternScanner, Logger)
├── daemon/                     # [Layer 1] SantosDesk.Daemon.exe (OS 제어, 독립 바탕화면, 웹 설정 서버)
│   ├── vdd/                    # MttVDD 제어 및 모니터 폴백 탐색
│   ├── watchdog/               # 타겟 프로세스 종료/크래시 감시 및 안전 복구
│   ├── desktop_layer/          # %USERPROFILE%\SantosDesk_Desktop 전용 HWND_BOTTOM 셸, WinEvent 창 배치·복원
│   └── web_server/             # 로컬 HTTP 설정 서버 (http://localhost:28500)
├── core/                       # [Layer 2] SantosDesk.Core.lib (범용 DX12 코어)
│   ├── sources/                # DesktopDuplicationSource (D3D11.4 Zero-Copy) + LibretroSource 스텁
│   ├── renderer/               # DX12 Quad Blit (16슬롯 회전 RTV 힙) + D3D12MA + 커서 합성 + RT 배리어 보호
│   ├── shaders/                # HLSL SM 6.0 셰이더 (4×4 슈퍼샘플링 다운스케일 + FSR RCAS, dxc.exe 컴파일)
│   ├── input_vram/             # Raw Input/NtUserSetCursorPos/ClipCursor 훅, XInput 차단, 종료 시 커서 복귀, VRAM Trim
│   └── session/                # Disguised Loading 상태 머신, 포그라운드 핸드오프 및 Named Pipe IPC 클라이언트
├── adapters/
│   └── gta5_enhanced/          # [Layer 3] SantosDesk.Adapter.GTA5E.asi (안티치트 가드, ScriptHookV 브리지, DX12 RT 트래커)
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

- `build/daemon/Debug/SantosDesk.Daemon.exe` (+ `SantosDesk 제어판.url` 웹 UI 바로가기 자동 생성)
- `build/core/Debug/SantosDesk.Core.lib`
- `build/testhost/Debug/SantosDesk.TestHost.exe`
- `build/adapters/gta5_enhanced/Debug/SantosDesk.Adapter.GTA5E.asi`

## TestHost로 실행 및 검증

1. `SantosDesk.Daemon.exe`를 실행합니다.
   - 웹 설정 패널: `http://localhost:28500`
   - 전용 바탕화면 폴더: `%USERPROFILE%\SantosDesk_Desktop` (기본 Windows 바탕화면은 건드리지 않습니다.)
2. `SantosDesk.TestHost.exe`를 실행합니다.
3. `[Ctrl+F8]` 또는 ImGui 패널의 **TV 전원 켜기 [Ctrl+F8]** 버튼으로 전체 흐름을 확인할 수 있습니다.
   - `NO_SIGNAL` → `BOOTING`(위장 로딩 + VRAM Trim + 디스플레이 마운트) → `ACTIVE_PC`(실시간 Blit + RCAS + 커서 합성) → `SHUTTING_DOWN`(`layout.json` 저장 + 언마운트 + 프리웜)

### 단축키 및 패드 조작

- **전원 켜기 / 끄기:** `Ctrl + F8` (또는 바탕화면의 `⏻ PC 끄기 (게임 복귀)` 아이콘 더블클릭)
- **화면 켠 채 자유 이동:** `Alt + F8` (TV 화면은 계속 재생, 조작·커서 게임 복귀)
- **비상 강제 종료:** `Ctrl + Alt + F8` (커서·포커스 즉시 해제 후 검은 화면 + 자유 이동)
- **패드 1단계(일시 게임 복귀):** `LB + RB + Back` 짧게 탭
- **패드 2단계(PC 완전 종료):** `LB + RB + Back` 1.5초 이상 홀드 또는 `LB + RB + Start`

## GTA V Enhanced 어댑터 주의사항 및 배포

- `SantosDesk.Adapter.GTA5E.asi`는 **싱글플레이 오프라인(`-nobattleye`) 전용**입니다.
- `-nobattleye` 인자가 없거나 BattlEye/온라인 세션(`NETWORK_IS_SESSION_STARTED`)이 감지되면 즉시 언로드됩니다.
- **하이브리드 구조:** 동적 `ScriptHookV.dll` 런타임 브리지(카메라 고정, 캐릭터·미니맵 동시 숨김/복구, `DISABLE_ALL_CONTROL_ACTIONS`, 스트리밍 스로틀/프리웜, 온라인 감지) + DX12 단일 타겟 RT 트래커(`ResourceBarrier` 상태 검증 및 `ERR_GFX_STATE` 방지) + 기본 숨김 **`F9` ImGui RT 인스펙터**(`[TV:N]` 프로브 태그).
- **인게임 조작:**
  - **GTA TV 시청 중:** **`H`**만 동작 — GTA TV를 끄고 `HDMI 2 / 내 PC` 대기화면으로 전환
  - **대기화면:** **`Ctrl + F8`** 내 PC 켜기 / **`H`** 다시 GTA TV 켜기 / **`E` (또는 `ESC`)** TV 끄기(검은 화면 + 자유 이동, 중단 메뉴 억제)
  - **내 PC 활성:** **`Ctrl + F8`** 정상 종료(대기화면 복귀) / **`Alt + F8`** 화면 켠 채 자유 이동 / **`Ctrl + Alt + F8`** 비상 강제 종료(검은 화면 + 자유 이동) — 진입 시 상단에 단축키 4.5초 안내
  - **화면 켠 채 자유 이동 중:** TV 앞 4m 이내 **`E`** 고정 시야·내 PC 조작 복귀 / **`Ctrl + F8`** 자유 이동 유지한 채 종료(검은 화면) / **`Ctrl + Alt + F8`** 비상 강제 종료
  - **`F9`**: 개발/검증용 RT 인스펙터 토글 (`Lock`/`Save`, `Probe tvscreen`, `Bypass RP Check`)
- **권장 가상 모니터 설정:** GTA V TV FBO(`512×256 BGRA8`)의 정확한 2:1 정수 배율인 **`1024×512 @ 60Hz (배율 100%)`**을 권장합니다. (레이 트레이싱 RTGI 활성화 시 순백 UI가 발광 광원으로 샘플링되어 벽면에 하얀 점(fireflies)이 보일 수 있습니다.)
- **배포 스크립트 (관리자 권한 PowerShell):**

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\deploy_gta5e.ps1 -Config Debug
```

## 사용 시 참고 및 제한사항

- **마이클 거실 프로젝터 미지원:** 일반 TV와 달리 마이클 거실 프로젝터는 기본 TV 스크립트 종료 시 `v_ilev_mm_screen2` 스크린 오버레이까지 함께 내려가 출력되지 않습니다. 프랭클린 집·트레버 트레일러·일반 아파트 등 일반 TV 모델에서 사용하세요.
- **TV 바깥 하얀 점(Fireflies):** GTA V Enhanced 레이 트레이싱(RTGI/RT 반사)이 켜져 있으면 바탕화면·브라우저의 흰 배경이 발광 광원으로 샘플링되어 벽면에 격자형 하얀 점이 보일 수 있습니다. 레이 트레이싱을 끄거나 내 PC 쪽 앱을 다크 모드로 쓰면 완화됩니다.
- **가상 모니터로 넘어간 창 되돌리기:** 평소(`NO_SIGNAL`)에 프로그램이 가상 모니터 쪽에서 열려 안 보일 때는 작업 표시줄에서 해당 앱을 클릭해 포커스한 뒤 **`Win + Shift + ←` (또는 `→`)**로 바로 메인 모니터로 가져올 수 있습니다.
- **이미 켜둔 앱 불러오기 및 자동 복원:** 컴퓨터 모드 중 기존에 열려 있던 프로그램(크롬·디스코드 등)에 포커스를 주면 가상 모니터로 자동 이동하고, 컴퓨터 모드를 끄면 원래 모니터와 크기로 자동 복원됩니다.
- **`Virtual Driver Control` 해상도 표기:** Windows 디스플레이 설정이 `1024×512 @ 60Hz (배율 100%)`라면 정상이며, `Virtual Driver Control` 화면에 `1025×513 / 110%`로 표시되는 것은 UI 반올림 오차입니다.
- **NVIDIA 드라이버:** `616.64`의 IddCx 가상 디스플레이 회귀 버그(`[6674464]`)를 피하기 위해 **`621.47` 이상** 버전을 권장합니다.
- **데몬 재빌드 시 주의:** `SantosDesk.Daemon.exe`를 다시 빌드할 때는 실행 중인 데몬을 먼저 종료해야 링크 오류(`LNK1168`)가 발생하지 않습니다.

## 주요 설정

데몬 웹 UI(`http://localhost:28500`)에서 실시간으로 조정할 수 있으며 `%LOCALAPPDATA%\SantosDesk\config.json`에 저장됩니다.

- **FSR RCAS Sharpening** 토글 및 강도 (`0.00` ~ `1.00`)
- **HDR10 Output (Rec.2020 PQ)** 토글
- **VRAM Trim (`IDXGIDevice3::Trim`)** 토글
- **단일 모니터 폴백 시 커서 가두기** 토글
- **가상 모니터 전용 강제 (MttVDD만 허용)** 토글 (활성 시 물리 모니터 폴백 차단)
- **작업표시줄 덮기** 토글 (전체화면 셸 vs 작업표시줄 영역 `rcWork` 유지, 실시간 적용)
- **연결할 모니터 선택** 드롭다운 (`자동 (가상 모니터 우선)` 또는 감지된 개별 모니터 지정, `config.json` 저장)
- **독립 바탕화면 배경화면 선택** (웹 UI 경로/찾아보기/기본값 복원 및 셸 우클릭 메뉴, 종횡비 유지 중앙 크롭)
- **독립 바탕화면 다중 선택/삭제** (`Ctrl+클릭`, `Ctrl+A`, 드래그 사각 선택, 다중 드래그 스냅, `Delete`/우클릭 휴지통 삭제)
- **감지된 디스플레이 목록 및 새로고침**
- 원격 **PC 끄기**, **비상 커서 해제**, **데몬 종료**

## 자동화 테스트

데몬 HTTP API, Phase 2 설정 검증, Named Pipe IPC 양방향 푸시, `requireVirtualDisplay` 폴백 차단 및 정상 종료(`quit_daemon`)를 한 번에 검증할 수 있습니다.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tests\test_daemon.ps1
```

# SantosDesk TODO

마지막 갱신: 2026-12-23

## 완료 (Phase 1 & 데몬/TestHost 안정화)
- [x] 3계층 모듈러 아키텍처 스캐폴딩 (`shared/`, `daemon/`, `core/`, `testhost/`, `adapters/gta5_enhanced/`)
- [x] Named Pipe IPC `FILE_FLAG_OVERLAPPED` 비동기 전환 및 웹 UI ↔ IPC 실시간 푸시 데드락 해결
- [x] 세로/회전 모니터(`ROTATE90`/`180`/`270`) 캡처 크기 자동 스왑·동적 재생성 및 셰이더 UV 회전·종횡비 유지
- [x] IPC 스레드 → 메인 스레드 액션 디스패치 및 GPU 드레인 후 공유 리소스 해제
- [x] `DesktopShellWindow` Per-Monitor DPI 정렬, 최초 실행 바탕화면 아이콘 가져오기, 실행 앱/폴더 대상 모니터 배치
- [x] 데몬 시스템 트레이 아이콘, 웹 UI `데몬 종료` 버튼, 종료 시 COM 해제 순서(`0xC0000005`) 수정
- [x] `SantosDesk.Daemon.exe` + `SantosDesk.TestHost.exe` 실환경 수동 검증 완료

---

## Phase 2 — VDD & 사용성 보강
- [x] **가상 모니터 전용 강제 옵션(`requireVirtualDisplay`) 구현 및 검증**
  - `MonitorEnumerator`, `SessionController`, `daemon/main.cpp`, 웹 UI, TestHost HUD 연동 및 물리 모니터 폴백 차단 테스트 통과
  - `MttVddController`에서 `vdd_settings.xml` 감지 로그 추가, 마운트 후 가상 디스플레이 토폴로지 폴링(최대 1.5s) 및 실패 시 자동 언마운트
- [x] **MttVDD 가상 모니터 실환경 검증**
  - `Virtual Driver Control v2.0.1` / `MttVDD 26.12.3.103` (`ROOT\DISPLAY\0000`, `vdd_settings.xml`, `D3D12SwapChain=true`) 설치 및 확장 확인
  - NVIDIA `616.64` (`32.0.16.1664`) IddCx 회귀 버그(`[6674464]`)를 **`621.47` (`32.0.16.2147`)** 업데이트로 해결 후 `tests/test_daemon.ps1`의 `MountDisplayRequest(requireVirtual=true)` 통과 확인 (`PASSED=41 / FAILED=0`)
- [x] **독립 바탕화면 셸(`DesktopShellWindow`) 개선**
  - 작업표시줄 표시 정책 옵션(`coverTaskbar`: 전체화면 `desktopRect` vs 작업표시줄 유지 `rcWork`, 실시간 반영)
  - 배경화면 선택 UI (셸 우클릭 `IFileOpenDialog` 및 웹 UI 경로/찾아보기/기본값 복원, 종횡비 유지 중앙 크롭 렌더링)
  - 다중 아이콘 선택(Ctrl+클릭, Ctrl+A, 빈 공간 드래그 사각 선택), 다중 드래그·그리드 스냅 및 안전한 휴지통 삭제(`Delete` 키/우클릭 메뉴, `PC 끄기` 아이콘 및 폴더 외부 경로 보호)
- [x] **자동화 테스트 저장소 편입**
  - [tests/test_daemon.ps1](../tests/test_daemon.ps1) 정식 편입 (`PASSED=41 / FAILED=0`, 종료 코드 `0`)

---

## Phase 3 — GTA V Enhanced 어댑터 (하이브리드 ScriptHookV + DX12 RT 트래커)
- [x] **동적 `ScriptHookV.dll` 브리지 구현** (`adapters/gta5_enhanced/scripthook_bridge.{hpp,cpp}`)
  - 컴파일 타임 SDK `.lib` 의존 없이 MSVC x64 mangled export 런타임 바인딩 (미설치 시 DX12 + `F9` 인스펙터 폴백)
  - 엄격한 RP 흐름: 실내 + 소파 착석 + TV ON → `H`로 `HDMI 2 / PC` 전환(TV 음소거) → `E` / `F8`로 부팅 (일어서면 자동 복귀)
  - `NETWORK_IS_SESSION_STARTED` 온라인 세션 감지 연동 (감지 시 즉시 훅 세션 종료)
  - 네이티브 기반 오픈월드 스트리밍 스로틀/프리웜(`SET_REDUCE_*_MODEL_BUDGET`, 밀도 배율 `0.0f`, `NEW_LOAD_SCENE_START_SPHERE`)
- [x] **DX12 오프스크린 RT 트래커 및 `F9` ImGui 인스펙터 구현**
  - `Dx12RtTracker`: `CreateRenderTargetView`, `OMSetRenderTargets`, `ResourceBarrier`, `ResizeBuffers` 추적 및 `gta5e_tv_profile.json` 자동 매칭/저장
  - `Dx12Inspector` (`F9`, 기본 숨김): 실시간 후보 RT 테이블, `Lock`/`Save`, `Bypass RP Check (Debug)`, `Probe tvscreen`
  - 배포/점검 스크립트 추가: [scripts/deploy_gta5e.ps1](../scripts/deploy_gta5e.ps1)
- [x] **실제 《GTA V 인핸스드》(`1.0.1158.16`, `-nobattleye`) 인게임 통합 테스트 및 후속 수정**
  - [x] `C:\Program Files\Epic Games\GTAVEnhanced`에 `ScriptHookV.dll` + `dinput8.dll` + `xinput1_4.dll` 설치 및 `scripts/deploy_gta5e.ps1` 배포
  - [x] 인게임 3D TV 가상 모니터 출력 확인 (`512x256 BGRA8`, 16슬롯 회전 RTV 힙, `Dx12RtTracker` TV 후보 보존)
  - [x] `F8` 원버튼 전환, `HIDE_HELP_TEXT_THIS_FRAME` 기본 안내문구 숨김, TV 카메라 고정 및 캐릭터·미니맵(`DISPLAY_RADAR` + `HIDE_HUD_AND_RADAR_THIS_FRAME`) 동시 숨김/복구 확인
  - [x] 마우스 좌측 고정 문제 해결 (`ActivePc` 포그라운드 핸드오프, `GetRawInputData`/`GetRawInputBuffer`/`NtUserSetCursorPos` 훅, `DISABLE_ALL_CONTROL_ACTIONS`, 종료 시 GTA 창 중앙 커서 복귀)
  - [x] 바탕화면 우클릭 후 포커스 없는 상태에서 `ESC` 입력 시 컴퓨터 모드가 종료되던 버그 수정
  - [x] TV 화면 내 글씨 가독성 개선 (4×4 텐트 슈퍼샘플링 다운스케일 + `1024×512 @ 100%` 2:1 정수 배율 매칭)
  - [x] 일부 창/게임이 메인 모니터에 나타나는 문제 해결 (`SetWinEventHook`으로 새 창 및 포커스된 기존 창을 가상 모니터로 자동 이동, 종료 시 기존 창 원래 모니터 원복)
  - [x] `ERR_GFX_STATE` 및 ScriptHookV 네이티브 크래시 해결 (단일 타겟 Blit, `ResourceBarrier` 상태 추적·스플릿 배리어 제외, `NoSignal` 시 만료 RT 정리, `HIDE_HUD_AND_RADAR_THIS_FRAME`/`DISABLE_ALL_CONTROL_ACTIONS` 해시 수정)
  - [x] `F9` 인스펙터 `[TV:N]` 프로브 점수·단일 타겟 확정 및 포커스 복귀 확인
  - [x] 구동 중 화면 바깥 하얀 점 원인 규명 (GTA V Enhanced 레이 트레이싱 RTGI/RT 반사의 emissive fireflies — 레이 트레이싱 비활성화 시 미발생 확인)
  - [x] 인게임 안내 문구·ImGui(`malgun.ttf`)·웹 대시보드·트레이 한국어 통일 및 용어 `"내 PC"`로 일원화
  - [x] 직관적 TV/대기화면/내 PC/자유 이동 상태 머신 완성 (TV 중 `H` 대기화면 → 대기화면 `Ctrl+F8` 켜기/`H` TV 복귀·볼륨 자동 복원/`E`·`ESC` 검은 화면 끄기 → 활성 `Ctrl+F8` 대기화면 복귀/`Alt+F8` 화면 켠 채 자유 이동/`Ctrl+Alt+F8` 비상 강종 + 진입 시 4.5초 단축키 안내 → 자유 이동 TV 앞 `E` 조작 복귀/`Ctrl+F8` 자유 이동 유지 종료 + 완전 종료 시 네이티브/DX12 이중 검은 화면 클리어)
  - [x] 데몬 웹 UI(`:28500`) `연결할 모니터` 선택 드롭다운 추가, 자동 모드 가상 모니터 최우선 고정, 빌드 시 `SantosDesk 제어판.url` 바로가기 자동 생성
  - [x] `README.md` 사용 시 참고·제한사항(마이클 거실 프로젝터 미지원, `Win+Shift+←/→` 등) 및 최종 단축키 문서화
  - [x] GTA V 공식 13개 언어 전체 다국어 UI 지원 (`GET_CURRENT_LANGUAGE` 자동 감지 + Windows/브라우저 폴백 + 웹 제어판 `UI 언어` 선택기 + ImGui 언어별 동적 폰트 로드)
- [ ] **선택 개선 (Phase 3.5)**
  - [ ] 레이 트레이싱(RTGI) 활성화 상태에서도 fireflies를 줄이기 위한 `tv_blit_rcas_ps.hlsl` 최대 휘도 소프트 클램프 옵션 추가
  - [ ] `NO_SIGNAL`(평소 상태)에서 가상 모니터 창 오배치를 막는 메인 모니터 자동 복귀 가드 추가

---

## 장기 확장 (Phase 4)
- [ ] `HDMI 1 / Console`용 `LibretroSource` 구현 (에뮬레이터 코어 연동)
- [ ] 《GTA VI》 PC판 출시 시 Layer 3 어댑터(`adapters/gta6/`) 이식

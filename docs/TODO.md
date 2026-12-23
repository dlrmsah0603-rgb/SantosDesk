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
- [ ] **실제 《GTA V 인핸스드》(`1.0.1158.16`, `-nobattleye`) 인게임 통합 테스트 및 후속 수정**
  - [x] `C:\Program Files\Epic Games\GTAVEnhanced`에 `ScriptHookV.dll` + `dinput8.dll` + `xinput1_4.dll` 설치 및 `scripts/deploy_gta5e.ps1` 배포
  - [x] 인게임 3D TV 가상 모니터 출력 확인 (`512x256 BGRA8`, 16슬롯 회전 RTV 힙, `Dx12RtTracker` TV 후보 보존, `Probe ALL 512x256/512`)
  - [x] `F8` 원버튼 전환, `HIDE_HELP_TEXT_THIS_FRAME` 기본 안내문구 숨김, TV 카메라 고정 및 `SET_ENTITY_VISIBLE(ped, false, false)` 캐릭터 숨김 확인
  - [ ] 마우스 좌측 고정 문제 해결 (미해결)
  - [ ] TV 화면 내 글씨 가독성 개선 (글씨를 알아볼 수 없음)
  - [ ] 일부 창/게임이 가상 모니터가 아닌 메인 모니터 위에 나타나는 문제
  - [ ] 구동 중 화면에 하얀 점이 나타나는 문제
  - [ ] `F9` 인스펙터로 실내 TV FBO(`tvscreen`) 확정·프로필 저장 및 `Alt+Tab` 후 종료 시 포커스 복귀 최종 확인

---

## 장기 확장 (Phase 4)
- [ ] `HDMI 1 / Console`용 `LibretroSource` 구현 (에뮬레이터 코어 연동)
- [ ] 《GTA VI》 PC판 출시 시 Layer 3 어댑터(`adapters/gta6/`) 이식

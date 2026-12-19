# SantosDesk TODO

마지막 갱신: 2026-12-20

## 완료 (Phase 1 & 데몬/TestHost 안정화)
- [x] 3계층 모듈러 아키텍처 스캐폴딩 (`shared/`, `daemon/`, `core/`, `testhost/`, `adapters/gta5_enhanced/`)
- [x] Named Pipe IPC `FILE_FLAG_OVERLAPPED` 비동기 전환 및 웹 UI ↔ IPC 실시간 푸시 데드락 해결
- [x] 세로/회전 모니터(`ROTATE90`/`180`/`270`) 캡처 크기 자동 스왑·동적 재생성 및 셰이더 UV 회전·종횡비 유지
- [x] IPC 스레드 → 메인 스레드 액션 디스패치 및 GPU 드레인 후 공유 리소스 해제
- [x] `DesktopShellWindow` Per-Monitor DPI 정렬, 최초 실행 바탕화면 아이콘 가져오기, 실행 앱/폴더 대상 모니터 배치
- [x] 데몬 시스템 트레이 아이콘, 웹 UI `데몬 종료` 버튼, 종료 시 COM 해제 순서(`0xC0000005`) 수정
- [x] `SantosDesk.Daemon.exe` + `SantosDesk.TestHost.exe` 실환경 수동 검증 완료

---

## 진행 예정 (Phase 2 — VDD & 사용성 보강)
- [ ] **MttVDD 가상 모니터 실환경 검증**
  - MttVDD 드라이버 설치 후 동적 마운트/언마운트 및 `1920×1080@60Hz` 고정 모드(`C:\VirtualDisplayDriver\option.txt`) 검증
  - 가상 모니터 전용 강제 옵션(`requireVirtualDisplay`, 물리 모니터 폴백 차단) 및 웹 UI 토글 추가 검토
- [ ] **독립 바탕화면 셸(`DesktopShellWindow`) 개선**
  - 작업표시줄 표시 정책 선택 옵션 추가 (전체화면 `desktopRect` vs 작업표시줄 유지 `rcWork`)
  - 배경화면 선택 UI(웹 패널 또는 우클릭 메뉴) 및 다중 아이콘 선택/삭제 UX 검토
- [ ] **자동화 테스트 저장소 편입**
  - 현재 임시 스크립트(`test_daemon.ps1` + `quit_daemon`)를 저장소 내 테스트 스크립트(`tests/` 또는 `scripts/`)로 정식 편입

---

## 진행 예정 (Phase 3 — GTA V Enhanced 어댑터 리버싱)
- [ ] `GTA5_Enhanced.exe` (`-nobattleye` 싱글플레이 오프라인 전용) 패턴 스캔 및 `adapters/gta5_enhanced/`의 `TODO(Phase2-RE)` 시그니처 구현:
  - 실내 TV FBO 캡처 및 원본 방송 패스 스킵
  - 플레이어 위치 및 `HDMI 2 / PC` 채널 상태 판별
  - 온라인 세션 감지 플래그 연동 (감지 시 즉시 언로드)
  - 오픈월드 스트리밍 스로틀 / Pre-warm 함수 연동
- [ ] 실제 《GTA V 인핸스드》 실내 TV 렌더링·입력 전환(`F8`, `Ctrl+Alt+F8`, 패드 2단계 콤보) 통합 테스트

---

## 장기 확장 (Phase 4)
- [ ] `HDMI 1 / Console`용 `LibretroSource` 구현 (에뮬레이터 코어 연동)
- [ ] 《GTA VI》 PC판 출시 시 Layer 3 어댑터(`adapters/gta6/`) 이식

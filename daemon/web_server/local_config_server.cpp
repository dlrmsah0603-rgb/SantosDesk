// cpp-httplib MUST be included before <windows.h> to prevent WinSock redefinition errors.
#include <httplib.h>

#include "web_server/local_config_server.hpp"
#include "santos/ipc_protocol.hpp"
#include "santos/logger.hpp"

namespace santos::daemon {

namespace {

constexpr char kDashboardHtml1[] = R"HTML(<!doctype html>
<html lang="en">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>SantosDesk</title>
<style>
  :root { color-scheme: dark; --bg:#0b1120; --card:#131c31; --border:#253351; --accent:#3b82f6; --danger:#ef4444; --text:#e2e8f0; --muted:#94a3b8; }
  * { box-sizing:border-box; font-family: "Segoe UI", system-ui, sans-serif; }
  body { margin:0; padding:18px; background:var(--bg); color:var(--text); }
  .wrap { max-width:680px; margin:0 auto; display:grid; gap:14px; }
  .card { background:var(--card); border:1px solid var(--border); border-radius:14px; padding:16px; }
  h1 { margin:0 0 4px; font-size:1.3rem; }
  .sub { color:var(--muted); font-size:0.86rem; margin-bottom:10px; }
  .grid { display:grid; grid-template-columns:repeat(2,minmax(0,1fr)); gap:10px; }
  .stat { background:#0f172a; border:1px solid var(--border); border-radius:10px; padding:10px; }
  .stat .k { color:var(--muted); font-size:0.75rem; }
  .stat .v { font-size:1.05rem; font-weight:600; margin-top:2px; }
  .row { display:flex; align-items:center; justify-content:space-between; gap:12px; padding:8px 0; border-bottom:1px solid #1e293b; }
  .row:last-child { border-bottom:none; }
  label { font-size:0.92rem; }
  input[type=range] { width:180px; accent-color:var(--accent); }
  input[type=checkbox] { width:18px; height:18px; accent-color:var(--accent); }
  input[type=text], select { width:100%; background:#0f172a; color:var(--text); border:1px solid var(--border); border-radius:8px; padding:8px 10px; font-size:0.86rem; }
  select { max-width:340px; cursor:pointer; }
  .wp-row { display:grid; gap:8px; padding:10px 0 2px; border-top:1px solid #1e293b; margin-top:4px; }
  .wp-actions { display:flex; gap:8px; flex-wrap:wrap; }
  .btn-sm { padding:7px 12px; font-size:0.84rem; border-radius:8px; }
  .btn-primary { background:var(--accent); }
  .mon-list { display:grid; gap:6px; margin-top:8px; }
  .mon-item { background:#0f172a; border:1px solid var(--border); border-radius:8px; padding:8px 10px; font-size:0.82rem; display:flex; justify-content:space-between; gap:8px; }
  .btns { display:flex; gap:10px; flex-wrap:wrap; margin-top:8px; }
  button { border:none; border-radius:10px; padding:10px 14px; font-weight:600; cursor:pointer; color:#fff; }
  .btn-danger { background:var(--danger); }
  .btn-sec { background:#334155; }
  .tip { background:#172554; border:1px solid #1e40af; border-radius:10px; padding:10px 12px; font-size:0.84rem; color:#dbeafe; line-height:1.45; }
  .badge { display:inline-block; padding:2px 8px; border-radius:99px; font-size:0.76rem; background:#1e293b; color:#93c5fd; }
</style>
</head>
<body>
<div class="wrap">
  <div class="card">
    <h1 data-i18n="heading">SantosDesk Control Panel</h1>
    <div class="sub" data-i18n="subtitle">GTA V Enhanced (DX12) In-Game Virtual Desktop • Live Settings</div>
    <div class="grid">
      <div class="stat"><div class="k" data-i18n="statState">Session State</div><div class="v" id="st-state">-</div></div>
      <div class="stat"><div class="k" data-i18n="statFps">Capture / FPS</div><div class="v" id="st-fps">-</div></div>
      <div class="stat"><div class="k" data-i18n="statDisp">Display Mode</div><div class="v" id="st-disp">-</div></div>
      <div class="stat"><div class="k" data-i18n="statVram">VRAM Usage</div><div class="v" id="st-vram">-</div></div>
    </div>
  </div>

  <div class="card">
    <div class="row">
      <label for="uiLanguage" data-i18n="lblLang">UI Language</label>
      <select id="uiLanguage">
        <option value="auto" data-i18n="optAutoLang">Auto (GTA V / System)</option>
        <option value="en">English</option>
        <option value="ko">한국어</option>
        <option value="ja">日本語</option>
        <option value="zh-CN">简体中文</option>
        <option value="zh-TW">繁體中文</option>
        <option value="fr">Français</option>
        <option value="de">Deutsch</option>
        <option value="it">Italiano</option>
        <option value="es">Español (ES)</option>
        <option value="es-MX">Español (MX)</option>
        <option value="pt-BR">Português (BR)</option>
        <option value="pl">Polski</option>
        <option value="ru">Русский</option>
      </select>
    </div>
    <div class="row">
      <label for="rcasEnabled" data-i18n="lblRcas">FSR RCAS Sharpening</label>
      <input id="rcasEnabled" type="checkbox"/>
    </div>
    <div class="row">
      <label for="rcasSharpness"><span data-i18n="lblRcasVal">RCAS Sharpness</span> <span class="badge" id="rcasVal">0.55</span></label>
      <input id="rcasSharpness" type="range" min="0" max="1" step="0.01"/>
    </div>
    <div class="row">
      <label for="hdrOutput" data-i18n="lblHdr">HDR10 Output (Rec.2020 PQ)</label>
      <input id="hdrOutput" type="checkbox"/>
    </div>
    <div class="row">
      <label for="vramTrimEnabled" data-i18n="lblVramTrim">VRAM Trim (IDXGIDevice3::Trim)</label>
      <input id="vramTrimEnabled" type="checkbox"/>
    </div>
    <div class="row">
      <label for="lockCursorOnFallback" data-i18n="lblLockCursor">Lock Cursor on Single-Monitor Fallback</label>
      <input id="lockCursorOnFallback" type="checkbox"/>
    </div>
    <div class="row">
      <label for="requireVirtualDisplay" data-i18n="lblReqVirtual">Require Virtual Monitor Only (MttVDD)</label>
      <input id="requireVirtualDisplay" type="checkbox"/>
    </div>
    <div class="row">
      <label for="coverTaskbar" data-i18n="lblCoverTaskbar">Cover Taskbar (Fullscreen Shell)</label>
      <input id="coverTaskbar" type="checkbox"/>
    </div>
    <div class="row">
      <label for="preferredMonitorName" data-i18n="lblMonitor">Target Monitor</label>
      <select id="preferredMonitorName">
        <option value="">Auto (Prefer Virtual Monitor)</option>
      </select>
    </div>
    <div class="wp-row">
      <label for="wallpaperPath" data-i18n="lblWallpaper">Isolated Desktop Wallpaper Path</label>
      <input id="wallpaperPath" type="text" placeholder=""/>
      <div class="wp-actions">
        <button class="btn-sm btn-primary" onclick="pushWallpaper($('wallpaperPath').value.trim())" data-i18n="btnApply">Apply</button>
        <button class="btn-sm btn-sec" onclick="sendAction('browse_wallpaper')" data-i18n="btnBrowse">Browse...</button>
        <button class="btn-sm btn-sec" onclick="pushWallpaper('')" data-i18n="btnDefault">Default</button>
      </div>
    </div>
  </div>

  <div class="card">
    <div style="display:flex;align-items:center;justify-content:space-between;gap:8px;">
      <strong style="font-size:0.95rem;" data-i18n="secDisplays">Detected Displays</strong>
      <button class="btn-sm btn-sec" onclick="sendAction('refresh_displays')" data-i18n="btnRefreshDisp">Refresh Displays</button>
    </div>
    <div class="mon-list" id="st-monitors"><div class="sub" style="margin:0;">...</div></div>
  </div>

  <div class="card">
    <div class="tip" id="tip-box"></div>
    <div class="btns">
      <button class="btn-danger" onclick="sendAction('power_off')" data-i18n="btnPowerOff">⏻ Turn Off PC (Back to Game)</button>
      <button class="btn-sec" onclick="sendAction('emergency_release')" data-i18n="btnEmergency">Emergency Release (Ctrl+Alt+F8)</button>
      <button class="btn-sec" onclick="quitDaemon()" data-i18n="btnQuit">Quit Daemon</button>
    </div>
    <div class="sub" id="action-status" style="margin-top:8px;margin-bottom:0;"></div>
  </div>
</div>
<script>
const $ = id => document.getElementById(id);
const I18N = {
  en: {
    pageTitle:'SantosDesk — Remote Control Panel', heading:'SantosDesk Control Panel',
    subtitle:'GTA V Enhanced (DX12) In-Game Virtual Desktop • Live Settings',
    statState:'Session State', statFps:'Capture / FPS', statDisp:'Display Mode', statVram:'VRAM Usage',
    lblLang:'UI Language', optAutoLang:'Auto (GTA V / System)',
    lblRcas:'FSR RCAS Sharpening', lblRcasVal:'RCAS Sharpness', lblHdr:'HDR10 Output (Rec.2020 PQ)',
    lblVramTrim:'VRAM Trim (IDXGIDevice3::Trim)', lblLockCursor:'Lock Cursor on Single-Monitor Fallback',
    lblReqVirtual:'Require Virtual Monitor Only (MttVDD)', lblCoverTaskbar:'Cover Taskbar (Fullscreen Shell)',
    lblMonitor:'Target Monitor', optAutoMon:'Auto (Prefer Virtual Monitor)',
    lblWallpaper:'Isolated Desktop Wallpaper Path', phWallpaper:'Leave empty for default dark slate gradient',
    btnApply:'Apply', btnBrowse:'Browse...', btnDefault:'Default',
    secDisplays:'Detected Displays', btnRefreshDisp:'Refresh Displays', noDisplays:'No displays detected',
    tip:'<strong>Recommended Virtual Monitor:</strong> Set MttVDD to <strong>1024×512 @ 60Hz (100% scale)</strong> — an exact 2:1 integer scale of the GTA V TV FBO (<code>512×256</code>) for sharpest text.',
    btnPowerOff:'⏻ Turn Off PC (Back to Game)', btnEmergency:'Emergency Release (Ctrl+Alt+F8)', btnQuit:'Quit Daemon',
    stNoSignal:'Standby (No Signal)', stBooting:'Booting', stActive:'My PC Active', stShutdown:'Shutting Down',
    dispVirt:'Virtual Monitor (MttVDD)', dispFallback:'Fallback Monitor', dispReady:'Virtual Monitor Ready', dispPhys:'Physical Monitor',
    tagPrimary:'Primary', tagSecondary:'Secondary', tagDisconnected:'Disconnected', tagSelected:'Selected',
    msgWpApplied:'Wallpaper applied: ', msgWpReset:'Restored default wallpaper.',
    msgSent:'Sent: ', msgFailed:'Failed: ', msgQuitSent:'Daemon shutdown requested.'
  },
  ko: {
    pageTitle:'SantosDesk — 원격 제어판', heading:'SantosDesk 제어판',
    subtitle:'GTA V 인핸스드 (DX12) 실내 가상 데스크톱 • 실시간 설정',
    statState:'세션 상태', statFps:'캡처 / FPS', statDisp:'디스플레이 모드', statVram:'VRAM 사용량',
    lblLang:'UI 언어', optAutoLang:'자동 (GTA V / 시스템)',
    lblRcas:'FSR RCAS 선명화', lblRcasVal:'RCAS 선명도', lblHdr:'HDR10 출력 (Rec.2020 PQ)',
    lblVramTrim:'VRAM 정리 (IDXGIDevice3::Trim)', lblLockCursor:'단일 모니터 폴백 시 커서 가두기',
    lblReqVirtual:'가상 모니터 전용 강제 (MttVDD만 허용 · 폴백 차단)', lblCoverTaskbar:'작업표시줄 덮기 (전체화면 셸 / 해제 시 작업표시줄 유지)',
    lblMonitor:'연결할 모니터', optAutoMon:'자동 (가상 모니터 우선)',
    lblWallpaper:'독립 바탕화면 배경이미지 경로', phWallpaper:'비어 있으면 기본 다크 슬레이트 그라데이션 사용',
    btnApply:'적용', btnBrowse:'찾아보기...', btnDefault:'기본값',
    secDisplays:'감지된 디스플레이', btnRefreshDisp:'디스플레이 새로고침', noDisplays:'감지된 디스플레이 없음',
    tip:'<strong>가상 모니터 권장 설정:</strong> GTA V TV FBO(<code>512×256</code>)의 정확한 2:1 정수 배율인 <strong>1024×512 @ 60Hz (배율 100%)</strong>로 설정하면 텍스트 가독성이 가장 좋습니다.',
    btnPowerOff:'⏻ PC 끄기 (게임 복귀)', btnEmergency:'비상 커서 해제 (Ctrl+Alt+F8)', btnQuit:'데몬 종료',
    stNoSignal:'대기 (신호 없음)', stBooting:'부팅 중', stActive:'내 PC 활성', stShutdown:'종료 중',
    dispVirt:'가상 모니터 (MttVDD)', dispFallback:'폴백 모니터', dispReady:'가상 모니터 준비됨', dispPhys:'물리 모니터',
    tagPrimary:'주 모니터', tagSecondary:'보조 모니터', tagDisconnected:'연결 안 됨', tagSelected:'선택됨',
    msgWpApplied:'배경화면 적용: ', msgWpReset:'기본 배경화면으로 복원했습니다.',
    msgSent:'요청 전송: ', msgFailed:'요청 실패: ', msgQuitSent:'데몬 종료 요청을 보냈습니다.'
  },
  ja: {
    pageTitle:'SantosDesk — リモートコントロールパネル', heading:'SantosDesk コントロールパネル',
    subtitle:'GTA V Enhanced (DX12) 室内仮想デスクトップ • リアルタイム設定',
    statState:'セッション状態', statFps:'キャプチャ / FPS', statDisp:'ディスプレイモード', statVram:'VRAM使用量',
    lblLang:'UI言語', optAutoLang:'自動 (GTA V / システム)',
    lblRcas:'FSR RCAS シャープ化', lblRcasVal:'RCAS 強度', lblHdr:'HDR10 出力 (Rec.2020 PQ)',
    lblVramTrim:'VRAM 解放 (IDXGIDevice3::Trim)', lblLockCursor:'単一モニター時カーソル固定',
    lblReqVirtual:'仮想モニター専用強制 (MttVDDのみ許可)', lblCoverTaskbar:'タスクバーを覆う (全画面シェル)',
    lblMonitor:'接続先モニター', optAutoMon:'自動 (仮想モニター優先)',
    lblWallpaper:'独立デスクトップ壁紙パス', phWallpaper:'空欄時はデフォルトのダークグラデーションを使用',
    btnApply:'適用', btnBrowse:'参照...', btnDefault:'デフォルト',
    secDisplays:'検出されたディスプレイ', btnRefreshDisp:'ディスプレイ更新', noDisplays:'ディスプレイ未検出',
    tip:'<strong>仮想モニター推奨設定:</strong> GTA V TV FBO (<code>512×256</code>) の正確な2:1整数倍 <strong>1024×512 @ 60Hz (拡大率100%)</strong> にすると文字が最も鮮明です。',
    btnPowerOff:'⏻ PC終了 (ゲームへ戻る)', btnEmergency:'緊急カーソル解除 (Ctrl+Alt+F8)', btnQuit:'デーモン終了',
    stNoSignal:'待機 (信号なし)', stBooting:'起動中', stActive:'マイPC 使用中', stShutdown:'終了中',
    dispVirt:'仮想モニター (MttVDD)', dispFallback:'フォールバック', dispReady:'仮想モニター準備完了', dispPhys:'物理モニター',
    tagPrimary:'メイン', tagSecondary:'サブ', tagDisconnected:'未接続', tagSelected:'選択中',
    msgWpApplied:'壁紙を適用しました: ', msgWpReset:'デフォルト壁紙に戻しました。',
    msgSent:'送信完了: ', msgFailed:'送信失敗: ', msgQuitSent:'デーモン終了を要求しました。'
  },
  'zh-CN': {
    pageTitle:'SantosDesk — 远程控制面板', heading:'SantosDesk 控制面板',
    subtitle:'GTA V 增强版 (DX12) 室内虚拟桌面 • 实时设置',
    statState:'会话状态', statFps:'捕获 / FPS', statDisp:'显示模式', statVram:'VRAM 使用量',
    lblLang:'界面语言', optAutoLang:'自动 (GTA V / 系统)',
    lblRcas:'FSR RCAS 锐化', lblRcasVal:'RCAS 锐度', lblHdr:'HDR10 输出 (Rec.2020 PQ)',
    lblVramTrim:'清理 VRAM (IDXGIDevice3::Trim)', lblLockCursor:'单显示器备用时锁定光标',
    lblReqVirtual:'仅允许虚拟显示器 (MttVDD)', lblCoverTaskbar:'覆盖任务栏 (全屏外壳)',
    lblMonitor:'目标显示器', optAutoMon:'自动 (优先虚拟显示器)',
    lblWallpaper:'独立桌面壁纸路径', phWallpaper:'留空则使用默认深色渐变背景',
    btnApply:'应用', btnBrowse:'浏览...', btnDefault:'默认',
    secDisplays:'已检测到的显示器', btnRefreshDisp:'刷新显示器', noDisplays:'未检测到显示器',
    tip:'<strong>虚拟显示器推荐设置：</strong>设为 GTA V TV FBO (<code>512×256</code>) 的精确 2:1 整数倍 <strong>1024×512 @ 60Hz (100% 缩放)</strong> 可获得最清晰文字。',
    btnPowerOff:'⏻ 关闭电脑 (返回游戏)', btnEmergency:'紧急释放光标 (Ctrl+Alt+F8)', btnQuit:'退出守护进程',
    stNoSignal:'待机 (无信号)', stBooting:'开机中', stActive:'我的电脑运行中', stShutdown:'关机中',
    dispVirt:'虚拟显示器 (MttVDD)', dispFallback:'备用显示器', dispReady:'虚拟显示器就绪', dispPhys:'物理显示器',
    tagPrimary:'主显示器', tagSecondary:'副显示器', tagDisconnected:'未连接', tagSelected:'已选择',
    msgWpApplied:'已应用壁纸: ', msgWpReset:'已恢复默认壁纸。',
    msgSent:'已发送: ', msgFailed:'失败: ', msgQuitSent:'已请求退出守护进程。'
  },
)HTML";

constexpr char kDashboardHtml2a[] = R"HTML(  'zh-TW': {
    pageTitle:'SantosDesk — 遠端控制台', heading:'SantosDesk 控制台',
    subtitle:'GTA V 強化版 (DX12) 室內虛擬桌面 • 即時設定',
    statState:'工作階段狀態', statFps:'擷取 / FPS', statDisp:'顯示模式', statVram:'VRAM 使用量',
    lblLang:'介面語言', optAutoLang:'自動 (GTA V / 系統)',
    lblRcas:'FSR RCAS 銳化', lblRcasVal:'RCAS 銳利度', lblHdr:'HDR10 輸出 (Rec.2020 PQ)',
    lblVramTrim:'清理 VRAM (IDXGIDevice3::Trim)', lblLockCursor:'單螢幕備用時鎖定游標',
    lblReqVirtual:'僅限虛擬螢幕 (MttVDD)', lblCoverTaskbar:'覆蓋工作列 (全螢幕外殼)',
    lblMonitor:'目標螢幕', optAutoMon:'自動 (優先虛擬螢幕)',
    lblWallpaper:'獨立桌面桌布路徑', phWallpaper:'留空則使用預設深色漸層背景',
    btnApply:'套用', btnBrowse:'瀏覽...', btnDefault:'預設',
    secDisplays:'偵測到的顯示器', btnRefreshDisp:'重新整理顯示器', noDisplays:'未偵測到顯示器',
    tip:'<strong>虛擬螢幕建議設定：</strong>設為 GTA V TV FBO (<code>512×256</code>) 的精確 2:1 整數倍 <strong>1024×512 @ 60Hz (100% 縮放)</strong> 文字最清晰。',
    btnPowerOff:'⏻ 關閉電腦 (返回遊戲)', btnEmergency:'緊急釋放游標 (Ctrl+Alt+F8)', btnQuit:'結束背景程式',
    stNoSignal:'待機 (無訊號)', stBooting:'開機中', stActive:'我的電腦使用中', stShutdown:'關機中',
    dispVirt:'虛擬螢幕 (MttVDD)', dispFallback:'備用螢幕', dispReady:'虛擬螢幕就緒', dispPhys:'實體螢幕',
    tagPrimary:'主螢幕', tagSecondary:'副螢幕', tagDisconnected:'未連線', tagSelected:'已選取',
    msgWpApplied:'已套用桌布: ', msgWpReset:'已還原預設桌布。',
    msgSent:'已傳送: ', msgFailed:'失敗: ', msgQuitSent:'已要求結束背景程式。'
  },
  fr: {
    pageTitle:'SantosDesk — Panneau de contrôle', heading:'Panneau SantosDesk',
    subtitle:'Bureau virtuel en jeu GTA V Enhanced (DX12) • Réglages en direct',
    statState:'État de session', statFps:'Capture / FPS', statDisp:'Mode d\'affichage', statVram:'Utilisation VRAM',
    lblLang:'Langue de l\'interface', optAutoLang:'Auto (GTA V / Système)',
    lblRcas:'Netteté FSR RCAS', lblRcasVal:'Force RCAS', lblHdr:'Sortie HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Nettoyage VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Confiner le curseur en mode secours',
    lblReqVirtual:'Exiger un écran virtuel (MttVDD)', lblCoverTaskbar:'Couvrir la barre des tâches',
    lblMonitor:'Écran cible', optAutoMon:'Auto (Écran virtuel prioritaire)',
    lblWallpaper:'Chemin du fond d\'écran isolé', phWallpaper:'Laisser vide pour le dégradé sombre par défaut',
    btnApply:'Appliquer', btnBrowse:'Parcourir...', btnDefault:'Par défaut',
    secDisplays:'Écrans détectés', btnRefreshDisp:'Actualiser', noDisplays:'Aucun écran détecté',
    tip:'<strong>Écran virtuel recommandé :</strong> Réglez MttVDD sur <strong>1024×512 @ 60Hz (échelle 100%)</strong> pour une netteté optimale sur le FBO TV (<code>512×256</code>).',
    btnPowerOff:'⏻ Éteindre PC (Retour au jeu)', btnEmergency:'Libération d\'urgence (Ctrl+Alt+F8)', btnQuit:'Quitter le démon',
    stNoSignal:'Veille (Sans signal)', stBooting:'Démarrage', stActive:'Mon PC actif', stShutdown:'Arrêt',
    dispVirt:'Écran virtuel (MttVDD)', dispFallback:'Écran de secours', dispReady:'Écran virtuel prêt', dispPhys:'Écran physique',
    tagPrimary:'Principal', tagSecondary:'Secondaire', tagDisconnected:'Déconnecté', tagSelected:'Sélectionné',
    msgWpApplied:'Fond appliqué : ', msgWpReset:'Fond par défaut restauré.',
    msgSent:'Envoyé : ', msgFailed:'Échec : ', msgQuitSent:'Arrêt du démon demandé.'
  },
  de: {
    pageTitle:'SantosDesk — Web-Steuerung', heading:'SantosDesk Steuerung',
    subtitle:'GTA V Enhanced (DX12) Virtueller In-Game-Desktop • Live-Einstellungen',
    statState:'Sitzungsstatus', statFps:'Aufnahme / FPS', statDisp:'Anzeigemodus', statVram:'VRAM-Nutzung',
    lblLang:'UI-Sprache', optAutoLang:'Auto (GTA V / System)',
    lblRcas:'FSR RCAS Schärfen', lblRcasVal:'RCAS-Stärke', lblHdr:'HDR10-Ausgabe (Rec.2020 PQ)',
    lblVramTrim:'VRAM-Trim (IDXGIDevice3::Trim)', lblLockCursor:'Maus bei Fallback sperren',
    lblReqVirtual:'Nur virtueller Monitor (MttVDD)', lblCoverTaskbar:'Taskleiste verdecken (Vollbild)',
    lblMonitor:'Zielmonitor', optAutoMon:'Auto (Virtueller Monitor zuerst)',
    lblWallpaper:'Hintergrundbild-Pfad', phWallpaper:'Leer lassen für Standard-Farbverlauf',
    btnApply:'Übernehmen', btnBrowse:'Durchsuchen...', btnDefault:'Standard',
    secDisplays:'Erkannte Displays', btnRefreshDisp:'Aktualisieren', noDisplays:'Keine Displays erkannt',
    tip:'<strong>Empfohlener virtueller Monitor:</strong> <strong>1024×512 @ 60Hz (100% Skalierung)</strong> entspricht exakt 2:1 des GTA V TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ PC aus (Zurück ins Spiel)', btnEmergency:'Not-Freigabe (Ctrl+Alt+F8)', btnQuit:'Daemon beenden',
    stNoSignal:'Standby (Kein Signal)', stBooting:'Startet', stActive:'Mein PC aktiv', stShutdown:'Fährt herunter',
    dispVirt:'Virtueller Monitor (MttVDD)', dispFallback:'Fallback-Monitor', dispReady:'Virtueller Monitor bereit', dispPhys:'Physischer Monitor',
    tagPrimary:'Primär', tagSecondary:'Sekundär', tagDisconnected:'Getrennt', tagSelected:'Ausgewählt',
    msgWpApplied:'Hintergrund gesetzt: ', msgWpReset:'Standard-Hintergrund wiederhergestellt.',
    msgSent:'Gesendet: ', msgFailed:'Fehler: ', msgQuitSent:'Beenden des Daemons angefordert.'
  },
  it: {
    pageTitle:'SantosDesk — Pannello di controllo', heading:'Pannello SantosDesk',
    subtitle:'Desktop virtuale in-game GTA V Enhanced (DX12) • Impostazioni live',
    statState:'Stato sessione', statFps:'Cattura / FPS', statDisp:'Modalità schermo', statVram:'Uso VRAM',
    lblLang:'Lingua interfaccia', optAutoLang:'Auto (GTA V / Sistema)',
    lblRcas:'Nitidezza FSR RCAS', lblRcasVal:'Intensità RCAS', lblHdr:'Uscita HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Pulizia VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Blocca cursore su fallback',
    lblReqVirtual:'Richiedi solo monitor virtuale (MttVDD)', lblCoverTaskbar:'Copri barra delle applicazioni',
    lblMonitor:'Monitor di destinazione', optAutoMon:'Auto (Preferisci monitor virtuale)',
    lblWallpaper:'Percorso sfondo desktop isolato', phWallpaper:'Lascia vuoto per lo sfondo predefinito',
    btnApply:'Applica', btnBrowse:'Sfoglia...', btnDefault:'Predefinito',
    secDisplays:'Schermi rilevati', btnRefreshDisp:'Aggiorna schermi', noDisplays:'Nessuno schermo rilevato',
    tip:'<strong>Monitor virtuale consigliato:</strong> Imposta <strong>1024×512 @ 60Hz (scala 100%)</strong> per scala intera 2:1 del TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ Spegni PC (Torna al gioco)', btnEmergency:'Rilascio emergenza (Ctrl+Alt+F8)', btnQuit:'Esci dal demone',
    stNoSignal:'Standby (Nessun segnale)', stBooting:'Avvio', stActive:'Mio PC attivo', stShutdown:'Spegnimento',
    dispVirt:'Monitor virtuale (MttVDD)', dispFallback:'Monitor fallback', dispReady:'Monitor virtuale pronto', dispPhys:'Monitor fisico',
    tagPrimary:'Principale', tagSecondary:'Secondario', tagDisconnected:'Disconnesso', tagSelected:'Selezionato',
    msgWpApplied:'Sfondo applicato: ', msgWpReset:'Sfondo predefinito ripristinato.',
    msgSent:'Inviato: ', msgFailed:'Errore: ', msgQuitSent:'Chiusura demone richiesta.'
  },
)HTML";

constexpr char kDashboardHtml2b[] = R"HTML(  es: {
    pageTitle:'SantosDesk — Panel de control', heading:'Panel de SantosDesk',
    subtitle:'Escritorio virtual en GTA V Enhanced (DX12) • Ajustes en vivo',
    statState:'Estado de sesión', statFps:'Captura / FPS', statDisp:'Modo de pantalla', statVram:'Uso de VRAM',
    lblLang:'Idioma de interfaz', optAutoLang:'Auto (GTA V / Sistema)',
    lblRcas:'Nitidez FSR RCAS', lblRcasVal:'Nivel RCAS', lblHdr:'Salida HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Limpieza VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Bloquear cursor en respaldo',
    lblReqVirtual:'Exigir monitor virtual (MttVDD)', lblCoverTaskbar:'Cubrir barra de tareas',
    lblMonitor:'Monitor de destino', optAutoMon:'Auto (Preferir monitor virtual)',
    lblWallpaper:'Ruta del fondo de pantalla', phWallpaper:'Dejar vacío para el degradado oscuro predeterminado',
    btnApply:'Aplicar', btnBrowse:'Examinar...', btnDefault:'Predeterminado',
    secDisplays:'Pantallas detectadas', btnRefreshDisp:'Actualizar pantallas', noDisplays:'No se detectaron pantallas',
    tip:'<strong>Monitor virtual recomendado:</strong> Usa <strong>1024×512 @ 60Hz (escala 100%)</strong> para escala entera 2:1 del TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ Apagar PC (Volver al juego)', btnEmergency:'Liberación de emergencia (Ctrl+Alt+F8)', btnQuit:'Salir del demonio',
    stNoSignal:'En espera (Sin señal)', stBooting:'Iniciando', stActive:'Mi PC activo', stShutdown:'Apagando',
    dispVirt:'Monitor virtual (MttVDD)', dispFallback:'Monitor alternativo', dispReady:'Monitor virtual listo', dispPhys:'Monitor físico',
    tagPrimary:'Principal', tagSecondary:'Secundario', tagDisconnected:'Desconectado', tagSelected:'Seleccionado',
    msgWpApplied:'Fondo aplicado: ', msgWpReset:'Fondo predeterminado restaurado.',
    msgSent:'Enviado: ', msgFailed:'Error: ', msgQuitSent:'Cierre del demonio solicitado.'
  },
  'es-MX': {
    pageTitle:'SantosDesk — Panel de control', heading:'Panel de SantosDesk',
    subtitle:'Escritorio virtual en GTA V Enhanced (DX12) • Ajustes en vivo',
    statState:'Estado de sesión', statFps:'Captura / FPS', statDisp:'Modo de pantalla', statVram:'Uso de VRAM',
    lblLang:'Idioma de interfaz', optAutoLang:'Auto (GTA V / Sistema)',
    lblRcas:'Nitidez FSR RCAS', lblRcasVal:'Nivel RCAS', lblHdr:'Salida HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Limpieza VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Bloquear cursor en respaldo',
    lblReqVirtual:'Exigir monitor virtual (MttVDD)', lblCoverTaskbar:'Cubrir barra de tareas',
    lblMonitor:'Monitor de destino', optAutoMon:'Auto (Preferir monitor virtual)',
    lblWallpaper:'Ruta del fondo de pantalla', phWallpaper:'Dejar vacío para el fondo oscuro predeterminado',
    btnApply:'Aplicar', btnBrowse:'Explorar...', btnDefault:'Predeterminado',
    secDisplays:'Pantallas detectadas', btnRefreshDisp:'Actualizar pantallas', noDisplays:'No se detectaron pantallas',
    tip:'<strong>Monitor virtual recomendado:</strong> Configura <strong>1024×512 @ 60Hz (escala 100%)</strong> para escala exacta 2:1 del TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ Apagar PC (Volver al juego)', btnEmergency:'Liberar cursor (Ctrl+Alt+F8)', btnQuit:'Salir del demonio',
    stNoSignal:'En espera (Sin señal)', stBooting:'Iniciando', stActive:'Mi PC activo', stShutdown:'Apagando',
    dispVirt:'Monitor virtual (MttVDD)', dispFallback:'Monitor de respaldo', dispReady:'Monitor virtual listo', dispPhys:'Monitor físico',
    tagPrimary:'Principal', tagSecondary:'Secundario', tagDisconnected:'Desconectado', tagSelected:'Seleccionado',
    msgWpApplied:'Fondo aplicado: ', msgWpReset:'Fondo predeterminado restaurado.',
    msgSent:'Enviado: ', msgFailed:'Error: ', msgQuitSent:'Cierre del demonio solicitado.'
  },
  'pt-BR': {
    pageTitle:'SantosDesk — Painel de controle', heading:'Painel SantosDesk',
    subtitle:'Área de trabalho virtual GTA V Enhanced (DX12) • Ajustes ao vivo',
    statState:'Estado da sessão', statFps:'Captura / FPS', statDisp:'Modo de exibição', statVram:'Uso de VRAM',
    lblLang:'Idioma da interface', optAutoLang:'Auto (GTA V / Sistema)',
    lblRcas:'Nitidez FSR RCAS', lblRcasVal:'Nível RCAS', lblHdr:'Saída HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Limpar VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Travar cursor no modo reserva',
    lblReqVirtual:'Exigir apenas monitor virtual (MttVDD)', lblCoverTaskbar:'Cobrir barra de tarefas',
    lblMonitor:'Monitor de destino', optAutoMon:'Auto (Preferir monitor virtual)',
    lblWallpaper:'Caminho do papel de parede', phWallpaper:'Deixe vazio para o gradiente escuro padrão',
    btnApply:'Aplicar', btnBrowse:'Procurar...', btnDefault:'Padrão',
    secDisplays:'Telas detectadas', btnRefreshDisp:'Atualizar telas', noDisplays:'Nenhuma tela detectada',
    tip:'<strong>Monitor virtual recomendado:</strong> Use <strong>1024×512 @ 60Hz (escala 100%)</strong> para escala exata 2:1 do TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ Desligar PC (Voltar ao jogo)', btnEmergency:'Liberação de emergência (Ctrl+Alt+F8)', btnQuit:'Sair do daemon',
    stNoSignal:'Espera (Sem sinal)', stBooting:'Iniciando', stActive:'Meu PC ativo', stShutdown:'Desligando',
    dispVirt:'Monitor virtual (MttVDD)', dispFallback:'Monitor reserva', dispReady:'Monitor virtual pronto', dispPhys:'Monitor físico',
    tagPrimary:'Principal', tagSecondary:'Secundário', tagDisconnected:'Desconectado', tagSelected:'Selecionado',
    msgWpApplied:'Papel de parede aplicado: ', msgWpReset:'Papel de parede padrão restaurado.',
    msgSent:'Enviado: ', msgFailed:'Falha: ', msgQuitSent:'Encerramento do daemon solicitado.'
  },
  pl: {
    pageTitle:'SantosDesk — Panel sterowania', heading:'Panel SantosDesk',
    subtitle:'Wirtualny pulpit GTA V Enhanced (DX12) • Ustawienia na żywo',
    statState:'Stan sesji', statFps:'Przechwytywanie / FPS', statDisp:'Tryb wyświetlania', statVram:'Użycie VRAM',
    lblLang:'Język interfejsu', optAutoLang:'Auto (GTA V / System)',
    lblRcas:'Wyostrzanie FSR RCAS', lblRcasVal:'Siła RCAS', lblHdr:'Wyjście HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Czyszczenie VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Blokuj kursor w trybie zapasowym',
    lblReqVirtual:'Wymagaj monitora wirtualnego (MttVDD)', lblCoverTaskbar:'Zakryj pasek zadań',
    lblMonitor:'Monitor docelowy', optAutoMon:'Auto (Preferuj monitor wirtualny)',
    lblWallpaper:'Ścieżka tapety pulpitu', phWallpaper:'Pozostaw puste dla domyślnego gradientu',
    btnApply:'Zastosuj', btnBrowse:'Przeglądaj...', btnDefault:'Domyślna',
    secDisplays:'Wykryte ekrany', btnRefreshDisp:'Odśwież ekrany', noDisplays:'Brak wykrytych ekranów',
    tip:'<strong>Zalecany monitor wirtualny:</strong> Ustaw <strong>1024×512 @ 60Hz (skala 100%)</strong> dla dokładnej skali 2:1 TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ Wyłącz PC (Powrót do gry)', btnEmergency:'Awaryjne zwolnienie (Ctrl+Alt+F8)', btnQuit:'Zakończ demona',
    stNoSignal:'Czuwanie (Brak sygnału)', stBooting:'Uruchamianie', stActive:'Mój PC aktywny', stShutdown:'Wyłączanie',
    dispVirt:'Monitor wirtualny (MttVDD)', dispFallback:'Monitor zapasowy', dispReady:'Monitor wirtualny gotowy', dispPhys:'Monitor fizyczny',
    tagPrimary:'Główny', tagSecondary:'Dodatkowy', tagDisconnected:'Rozłączony', tagSelected:'Wybrany',
    msgWpApplied:'Zastosowano tapetę: ', msgWpReset:'Przywrócono domyślną tapetę.',
    msgSent:'Wysłano: ', msgFailed:'Błąd: ', msgQuitSent:'Wysłano żądanie zakończenia demona.'
  },
  ru: {
    pageTitle:'SantosDesk — Панель управления', heading:'Панель SantosDesk',
    subtitle:'Виртуальный рабочий стол GTA V Enhanced (DX12) • Настройки',
    statState:'Статус сессии', statFps:'Захват / FPS', statDisp:'Режим экрана', statVram:'Память VRAM',
    lblLang:'Язык интерфейса', optAutoLang:'Авто (GTA V / Система)',
    lblRcas:'Резкость FSR RCAS', lblRcasVal:'Сила RCAS', lblHdr:'Вывод HDR10 (Rec.2020 PQ)',
    lblVramTrim:'Очистка VRAM (IDXGIDevice3::Trim)', lblLockCursor:'Фиксировать курсор (резерв)',
    lblReqVirtual:'Только вирт. монитор (MttVDD)', lblCoverTaskbar:'Закрывать панель задач',
    lblMonitor:'Целевой монитор', optAutoMon:'Авто (Вирт. монитор приоритетно)',
    lblWallpaper:'Путь к обоям рабочего стола', phWallpaper:'Оставьте пустым для стандартного фона',
    btnApply:'Применить', btnBrowse:'Обзор...', btnDefault:'По умолчанию',
    secDisplays:'Обнаруженные экраны', btnRefreshDisp:'Обновить', noDisplays:'Экраны не обнаружены',
    tip:'<strong>Рекомендуемый вирт. монитор:</strong> <strong>1024×512 @ 60Гц (масштаб 100%)</strong> — точное 2:1 масштабирование TV FBO (<code>512×256</code>).',
    btnPowerOff:'⏻ Выкл. ПК (В игру)', btnEmergency:'Сброс курсора (Ctrl+Alt+F8)', btnQuit:'Выход из демона',
    stNoSignal:'Ожидание (Нет сигнала)', stBooting:'Загрузка', stActive:'Мой ПК активен', stShutdown:'Выключение',
    dispVirt:'Вирт. монитор (MttVDD)', dispFallback:'Резервный монитор', dispReady:'Вирт. монитор готов', dispPhys:'Физ. монитор',
    tagPrimary:'Основной', tagSecondary:'Дополнительный', tagDisconnected:'Отключен', tagSelected:'Выбран',
    msgWpApplied:'Обои применены: ', msgWpReset:'Обои сброшены по умолчанию.',
    msgSent:'Отправлено: ', msgFailed:'Ошибка: ', msgQuitSent:'Запрошено завершение демона.'
  }
};
)HTML";

constexpr char kDashboardHtml3[] = R"HTML(
function resolveLang(code) {
  let c = (code && code !== 'auto') ? code : (navigator.language || 'en');
  const lc = c.toLowerCase();
  if (I18N[c]) return c;
  if (lc.startsWith('ko')) return 'ko';
  if (lc.startsWith('ja')) return 'ja';
  if (lc === 'zh-tw' || lc === 'zh-hk' || lc === 'zh-mo' || lc.includes('hant')) return 'zh-TW';
  if (lc.startsWith('zh')) return 'zh-CN';
  if (lc === 'es-mx' || lc === 'es-419') return 'es-MX';
  if (lc.startsWith('es')) return 'es';
  if (lc.startsWith('pt')) return 'pt-BR';
  if (lc.startsWith('fr')) return 'fr';
  if (lc.startsWith('de')) return 'de';
  if (lc.startsWith('it')) return 'it';
  if (lc.startsWith('pl')) return 'pl';
  if (lc.startsWith('ru')) return 'ru';
  return 'en';
}

let curLang = resolveLang('auto');
function T(k) { return (I18N[curLang] && I18N[curLang][k]) || I18N.en[k] || k; }
function applyI18n(langCode) {
  curLang = resolveLang(langCode);
  document.documentElement.lang = curLang;
  document.title = T('pageTitle');
  document.querySelectorAll('[data-i18n]').forEach(el => { el.textContent = T(el.dataset.i18n); });
  $('wallpaperPath').placeholder = T('phWallpaper');
  $('tip-box').innerHTML = T('tip');
}

let busy = false;
async function poll() {
  if (busy) return;
  try {
    const res = await fetch('/api/status');
    const data = await res.json();
    const t = data.telemetry || {};
    const c = data.config || {};
    const cfgLang = c.uiLanguage || 'auto';
    if (document.activeElement !== $('uiLanguage')) {
      $('uiLanguage').value = cfgLang;
      applyI18n(cfgLang);
    }
    const stateLabels = { NO_SIGNAL:T('stNoSignal'), BOOTING:T('stBooting'), ACTIVE_PC:T('stActive'), SHUTTING_DOWN:T('stShutdown') };
    $('st-state').textContent = stateLabels[t.state] || t.state || T('stNoSignal');
    $('st-fps').textContent = `${(t.fps||0).toFixed(1)} fps / ${(t.captureMs||0).toFixed(2)} ms`;
    $('st-disp').textContent = data.vddMounted ? T('dispVirt') : (t.isFallbackDisplay ? T('dispFallback') : (data.vddInstalled ? T('dispReady') : T('dispPhys')));
    $('st-vram').textContent = `${(t.vramUsageMb||0).toFixed(0)} / ${(t.vramBudgetMb||0).toFixed(0)} MB`;
    const displays = Array.isArray(data.displays) ? data.displays : [];
    const selMon = c.preferredMonitorName || '';
    if (document.activeElement.tagName !== 'INPUT' && document.activeElement.tagName !== 'SELECT') {
      $('rcasEnabled').checked = !!c.rcasEnabled;
      $('rcasSharpness').value = c.rcasSharpness ?? 0.55;
      $('rcasVal').textContent = Number(c.rcasSharpness ?? 0.55).toFixed(2);
      $('hdrOutput').checked = !!c.hdrOutput;
      $('vramTrimEnabled').checked = !!c.vramTrimEnabled;
      $('lockCursorOnFallback').checked = !!c.lockCursorOnFallback;
      $('requireVirtualDisplay').checked = !!c.requireVirtualDisplay;
      $('coverTaskbar').checked = c.coverTaskbar !== false;
      $('wallpaperPath').value = c.wallpaperPath || '';
      const selEl = $('preferredMonitorName');
      if (selEl) {
        const opts = [`<option value="">${T('optAutoMon')}</option>`];
        let hasSel = (selMon === '');
        for (const d of displays) {
          const name = d.monitorName || '';
          const r = d.desktopRect || {};
          const w = (r.r || 0) - (r.l || 0);
          const h = (r.b || 0) - (r.t || 0);
          const tag = d.isVirtual ? T('dispVirt') : (d.isFallback ? T('tagPrimary') : T('tagSecondary'));
          const dpi = Math.round((d.dpiScale || 1) * 100);
          if (name === selMon) hasSel = true;
          opts.push(`<option value="${name.replace(/"/g,'&quot;')}">${name} (${w}×${h}, ${dpi}%) — ${tag}</option>`);
        }
        if (!hasSel) {
          opts.push(`<option value="${selMon.replace(/"/g,'&quot;')}">${selMon} (${T('tagDisconnected')})</option>`);
        }
        const html = opts.join('');
        if (selEl.innerHTML !== html) selEl.innerHTML = html;
        selEl.value = selMon;
      }
    }
    const monEl = $('st-monitors');
    if (monEl) {
      if (displays.length === 0) {
        monEl.innerHTML = `<div class="sub" style="margin:0;">${T('noDisplays')}</div>`;
      } else {
        monEl.innerHTML = displays.map(d => {
          const r = d.desktopRect || {};
          const w = (r.r || 0) - (r.l || 0);
          const h = (r.b || 0) - (r.t || 0);
          const tag = d.isVirtual ? T('dispVirt') : (d.isFallback ? T('tagPrimary') : T('tagSecondary'));
          const dpi = Math.round((d.dpiScale || 1) * 100);
          const chosen = selMon && d.monitorName === selMon ? ` <span class="badge" style="background:#1d4ed8;color:#fff;">${T('tagSelected')}</span>` : '';
          return `<div class="mon-item"><span>${d.monitorName || 'Display'} (${w}×${h}, ${dpi}%)</span><span>${chosen}<span class="badge">${tag}</span></span></div>`;
        }).join('');
      }
    }
  } catch (e) {}
}
async function pushConfig() {
  busy = true;
  const uiLanguage = $('uiLanguage').value;
  applyI18n(uiLanguage);
  const body = {
    uiLanguage,
    rcasEnabled: $('rcasEnabled').checked,
    rcasSharpness: parseFloat($('rcasSharpness').value),
    hdrOutput: $('hdrOutput').checked,
    vramTrimEnabled: $('vramTrimEnabled').checked,
    lockCursorOnFallback: $('lockCursorOnFallback').checked,
    requireVirtualDisplay: $('requireVirtualDisplay').checked,
    coverTaskbar: $('coverTaskbar').checked,
    preferredMonitorName: $('preferredMonitorName').value
  };
  $('rcasVal').textContent = body.rcasSharpness.toFixed(2);
  try {
    await fetch('/api/config', { method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify(body) });
  } finally {
    busy = false;
  }
}
async function pushWallpaper(path) {
  busy = true;
  try {
    $('wallpaperPath').value = path;
    await fetch('/api/config', {
      method:'POST',
      headers:{'Content-Type':'application/json'},
      body: JSON.stringify({ wallpaperPath: path })
    });
    const st = $('action-status');
    if (st) st.textContent = path ? (T('msgWpApplied') + path) : T('msgWpReset');
  } finally {
    busy = false;
  }
}
async function sendAction(action) {
  try {
    await fetch('/api/action', { method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({action}) });
    const st = $('action-status');
    if (st) st.textContent = T('msgSent') + action;
  } catch (e) {
    const st = $('action-status');
    if (st) st.textContent = T('msgFailed') + e;
  }
}
async function quitDaemon() {
  await sendAction('quit_daemon');
  const st = $('action-status');
  if (st) st.textContent = T('msgQuitSent');
}
['uiLanguage','rcasEnabled','rcasSharpness','hdrOutput','vramTrimEnabled','lockCursorOnFallback','requireVirtualDisplay','coverTaskbar','preferredMonitorName'].forEach(id => {
  $(id).addEventListener('input', pushConfig);
  $(id).addEventListener('change', pushConfig);
});
applyI18n('auto');
poll();
setInterval(poll, 1000);
</script>
</body>
</html>
)HTML";

} // namespace

struct LocalConfigServer::Impl {
    std::mutex                     mutex;
    RuntimeConfig                  config;
    SessionTelemetry               telemetry;
    std::vector<DisplayTargetInfo> displays;
    bool                           vddInstalled = false;
    bool                           vddMounted   = false;
    ConfigChangedCallback          onConfigChanged;
    ActionCallback                 onAction;
    httplib::Server                server;
    std::thread                    thread;
    std::atomic<bool>              running{false};
};

LocalConfigServer::LocalConfigServer() : impl_(std::make_unique<Impl>()) {}

LocalConfigServer::~LocalConfigServer() {
    Stop();
}

bool LocalConfigServer::Start(uint32_t port,
                              const RuntimeConfig& initialConfig,
                              ConfigChangedCallback onConfigChanged,
                              ActionCallback onAction) {
    if (impl_->running.exchange(true)) return true;

    impl_->config = initialConfig;
    impl_->config.webPort = port;
    impl_->onConfigChanged = std::move(onConfigChanged);
    impl_->onAction = std::move(onAction);

    impl_->server.Get("/", [](const httplib::Request&, httplib::Response& res) {
        static const std::string html = std::string(kDashboardHtml1) + kDashboardHtml2a + kDashboardHtml2b + kDashboardHtml3;
        res.set_content(html, "text/html; charset=utf-8");
    });

    impl_->server.Get("/api/status", [this](const httplib::Request&, httplib::Response& res) {
        nlohmann::json body;
        {
            std::lock_guard<std::mutex> lock(impl_->mutex);
            body["config"] = impl_->config;
            body["telemetry"] = impl_->telemetry;
            body["displays"] = impl_->displays;
            body["vddInstalled"] = impl_->vddInstalled;
            body["vddMounted"] = impl_->vddMounted;
        }
        res.set_content(body.dump(), "application/json; charset=utf-8");
    });

    impl_->server.Post("/api/config", [this](const httplib::Request& req, httplib::Response& res) {
        RuntimeConfig updated;
        try {
            const nlohmann::json patch = nlohmann::json::parse(req.body);
            {
                std::lock_guard<std::mutex> lock(impl_->mutex);
                santos::from_json(patch, impl_->config);
                updated = impl_->config;
            }
            if (impl_->onConfigChanged) {
                impl_->onConfigChanged(updated);
            }
            nlohmann::json resp{{"ok", true}, {"config", updated}};
            res.set_content(resp.dump(), "application/json; charset=utf-8");
        } catch (const std::exception& e) {
            res.status = 400;
            nlohmann::json resp{{"ok", false}, {"error", e.what()}};
            res.set_content(resp.dump(), "application/json; charset=utf-8");
        }
    });

    impl_->server.Post("/api/action", [this](const httplib::Request& req, httplib::Response& res) {
        try {
            const nlohmann::json body = nlohmann::json::parse(req.body);
            const std::string action = body.value("action", std::string{});
            if (action.empty()) {
                res.status = 400;
                res.set_content(R"({"ok":false,"error":"missing action"})", "application/json");
                return;
            }
            if (impl_->onAction) {
                impl_->onAction(action);
            }
            res.set_content(R"({"ok":true})", "application/json");
        } catch (const std::exception& e) {
            res.status = 400;
            nlohmann::json resp{{"ok", false}, {"error", e.what()}};
            res.set_content(resp.dump(), "application/json; charset=utf-8");
        }
    });

    impl_->thread = std::thread([this, port]() {
        SANTOS_LOG_INFO("[Web] Listening on http://0.0.0.0:%u", port);
        impl_->server.listen("0.0.0.0", static_cast<int>(port));
        impl_->running.store(false);
    });

    return true;
}

void LocalConfigServer::Stop() {
    if (!impl_) return;
    if (impl_->running.load() || impl_->thread.joinable()) {
        impl_->server.stop();
        if (impl_->thread.joinable()) {
            impl_->thread.join();
        }
        impl_->running.store(false);
    }
}

void LocalConfigServer::UpdateTelemetry(const SessionTelemetry& telemetry) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->telemetry = telemetry;
}

void LocalConfigServer::UpdateVddStatus(bool installed, bool mounted) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->vddInstalled = installed;
    impl_->vddMounted = mounted;
}

void LocalConfigServer::UpdateConfig(const RuntimeConfig& config) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->config = config;
}

void LocalConfigServer::UpdateDisplays(const std::vector<DisplayTargetInfo>& displays) {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    impl_->displays = displays;
}

RuntimeConfig LocalConfigServer::GetConfig() const {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    return impl_->config;
}

} // namespace santos::daemon

// cpp-httplib MUST be included before <windows.h> to prevent WinSock redefinition errors.
#include <httplib.h>

#include "web_server/local_config_server.hpp"
#include "santos/ipc_protocol.hpp"
#include "santos/logger.hpp"

namespace santos::daemon {

namespace {

constexpr char kDashboardHtml[] = R"HTML(<!doctype html>
<html lang="ko">
<head>
<meta charset="utf-8"/>
<meta name="viewport" content="width=device-width,initial-scale=1"/>
<title>SantosDesk — 원격 제어판</title>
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
    <h1>SantosDesk 제어판</h1>
    <div class="sub">GTA V 인핸스드 (DX12) 실내 가상 데스크톱 • 실시간 설정</div>
    <div class="grid">
      <div class="stat"><div class="k">세션 상태</div><div class="v" id="st-state">-</div></div>
      <div class="stat"><div class="k">캡처 / FPS</div><div class="v" id="st-fps">-</div></div>
      <div class="stat"><div class="k">디스플레이 모드</div><div class="v" id="st-disp">-</div></div>
      <div class="stat"><div class="k">VRAM 사용량</div><div class="v" id="st-vram">-</div></div>
    </div>
  </div>

  <div class="card">
    <div class="row">
      <label for="rcasEnabled">FSR RCAS 선명화</label>
      <input id="rcasEnabled" type="checkbox"/>
    </div>
    <div class="row">
      <label for="rcasSharpness">RCAS 선명도 <span class="badge" id="rcasVal">0.55</span></label>
      <input id="rcasSharpness" type="range" min="0" max="1" step="0.01"/>
    </div>
    <div class="row">
      <label for="hdrOutput">HDR10 출력 (Rec.2020 PQ)</label>
      <input id="hdrOutput" type="checkbox"/>
    </div>
    <div class="row">
      <label for="vramTrimEnabled">VRAM 정리 (IDXGIDevice3::Trim)</label>
      <input id="vramTrimEnabled" type="checkbox"/>
    </div>
    <div class="row">
      <label for="lockCursorOnFallback">단일 모니터 폴백 시 커서 가두기</label>
      <input id="lockCursorOnFallback" type="checkbox"/>
    </div>
    <div class="row">
      <label for="requireVirtualDisplay">가상 모니터 전용 강제 (MttVDD만 허용 · 폴백 차단)</label>
      <input id="requireVirtualDisplay" type="checkbox"/>
    </div>
    <div class="row">
      <label for="coverTaskbar">작업표시줄 덮기 (전체화면 셸 / 해제 시 작업표시줄 유지)</label>
      <input id="coverTaskbar" type="checkbox"/>
    </div>
    <div class="row">
      <label for="preferredMonitorName">연결할 모니터</label>
      <select id="preferredMonitorName">
        <option value="">자동 (가상 모니터 우선)</option>
      </select>
    </div>
    <div class="wp-row">
      <label for="wallpaperPath">독립 바탕화면 배경이미지 경로</label>
      <input id="wallpaperPath" type="text" placeholder="비어 있으면 기본 다크 슬레이트 그라데이션 사용"/>
      <div class="wp-actions">
        <button class="btn-sm btn-primary" onclick="pushWallpaper($('wallpaperPath').value.trim())">적용</button>
        <button class="btn-sm btn-sec" onclick="sendAction('browse_wallpaper')">찾아보기...</button>
        <button class="btn-sm btn-sec" onclick="pushWallpaper('')">기본값</button>
      </div>
    </div>
  </div>

  <div class="card">
    <div style="display:flex;align-items:center;justify-content:space-between;gap:8px;">
      <strong style="font-size:0.95rem;">감지된 디스플레이</strong>
      <button class="btn-sm btn-sec" onclick="sendAction('refresh_displays')">디스플레이 새로고침</button>
    </div>
    <div class="mon-list" id="st-monitors"><div class="sub" style="margin:0;">조회 중...</div></div>
  </div>

  <div class="card">
    <div class="tip">
      <strong>가상 모니터 권장 설정:</strong> GTA V TV FBO(<code>512×256</code>)의 정확한 2:1 정수 배율인 <strong>1024×512 @ 60Hz (배율 100%)</strong>로 설정하면 텍스트 가독성이 가장 좋습니다.
    </div>
    <div class="btns">
      <button class="btn-danger" onclick="sendAction('power_off')">⏻ PC 끄기 (게임 복귀)</button>
      <button class="btn-sec" onclick="sendAction('emergency_release')">비상 커서 해제 (Ctrl+Alt+F8)</button>
      <button class="btn-sec" onclick="quitDaemon()">데몬 종료</button>
    </div>
    <div class="sub" id="action-status" style="margin-top:8px;margin-bottom:0;"></div>
  </div>
</div>
<script>
const $ = id => document.getElementById(id);
let busy = false;
async function poll() {
  if (busy) return;
  try {
    const res = await fetch('/api/status');
    const data = await res.json();
    const t = data.telemetry || {};
    const c = data.config || {};
    const stateLabels = { NO_SIGNAL:'대기 (신호 없음)', BOOTING:'부팅 중', ACTIVE_PC:'내 PC 활성', SHUTTING_DOWN:'종료 중' };
    $('st-state').textContent = stateLabels[t.state] || t.state || '대기 (신호 없음)';
    $('st-fps').textContent = `${(t.fps||0).toFixed(1)} fps / ${(t.captureMs||0).toFixed(2)} ms`;
    $('st-disp').textContent = data.vddMounted ? '가상 모니터 (MttVDD)' : (t.isFallbackDisplay ? '폴백 모니터' : (data.vddInstalled ? '가상 모니터 준비됨' : '물리 모니터'));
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
        const opts = ['<option value="">자동 (가상 모니터 우선)</option>'];
        let hasSel = (selMon === '');
        for (const d of displays) {
          const name = d.monitorName || '';
          const r = d.desktopRect || {};
          const w = (r.r || 0) - (r.l || 0);
          const h = (r.b || 0) - (r.t || 0);
          const tag = d.isVirtual ? '가상 모니터 (MttVDD)' : (d.isFallback ? '주 모니터' : '보조 모니터');
          const dpi = Math.round((d.dpiScale || 1) * 100);
          if (name === selMon) hasSel = true;
          opts.push(`<option value="${name.replace(/"/g,'&quot;')}">${name} (${w}×${h}, ${dpi}%) — ${tag}</option>`);
        }
        if (!hasSel) {
          opts.push(`<option value="${selMon.replace(/"/g,'&quot;')}">${selMon} (연결 안 됨)</option>`);
        }
        const html = opts.join('');
        if (selEl.innerHTML !== html) selEl.innerHTML = html;
        selEl.value = selMon;
      }
    }
    const monEl = $('st-monitors');
    if (monEl) {
      if (displays.length === 0) {
        monEl.innerHTML = '<div class="sub" style="margin:0;">감지된 디스플레이 없음</div>';
      } else {
        monEl.innerHTML = displays.map(d => {
          const r = d.desktopRect || {};
          const w = (r.r || 0) - (r.l || 0);
          const h = (r.b || 0) - (r.t || 0);
          const tag = d.isVirtual ? '가상 모니터 (MttVDD)' : (d.isFallback ? '주 모니터' : '보조 모니터');
          const dpi = Math.round((d.dpiScale || 1) * 100);
          const chosen = selMon && d.monitorName === selMon ? ' <span class="badge" style="background:#1d4ed8;color:#fff;">선택됨</span>' : '';
          return `<div class="mon-item"><span>${d.monitorName || '디스플레이'} (${w}×${h}, ${dpi}%)</span><span>${chosen}<span class="badge">${tag}</span></span></div>`;
        }).join('');
      }
    }
  } catch (e) {}
}
async function pushConfig() {
  busy = true;
  const body = {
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
    if (st) st.textContent = path ? `배경화면 적용: ${path}` : '기본 배경화면으로 복원했습니다.';
  } finally {
    busy = false;
  }
}
async function sendAction(action) {
  const actionLabels = {
    power_off: 'PC 끄기',
    emergency_release: '비상 커서 해제',
    browse_wallpaper: '배경화면 찾아보기',
    refresh_displays: '디스플레이 새로고침',
    quit_daemon: '데몬 종료'
  };
  try {
    await fetch('/api/action', { method:'POST', headers:{'Content-Type':'application/json'}, body: JSON.stringify({action}) });
    const st = $('action-status');
    if (st) st.textContent = `요청 전송: ${actionLabels[action] || action}`;
  } catch (e) {
    const st = $('action-status');
    if (st) st.textContent = `요청 실패: ${e}`;
  }
}
async function quitDaemon() {
  await sendAction('quit_daemon');
  const st = $('action-status');
  if (st) st.textContent = '데몬 종료 요청을 보냈습니다.';
}
['rcasEnabled','rcasSharpness','hdrOutput','vramTrimEnabled','lockCursorOnFallback','requireVirtualDisplay','coverTaskbar','preferredMonitorName'].forEach(id => {
  $(id).addEventListener('input', pushConfig);
  $(id).addEventListener('change', pushConfig);
});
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
        res.set_content(kDashboardHtml, "text/html; charset=utf-8");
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

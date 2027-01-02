import "./style.css";
import { ApiError, eventsWsUrl, noemaApi, type NoemaEvent } from "./api";
import { captureDomSnapshot, restoreDomSnapshot } from "./dom_preserve";
import { bindModals, renderCreateModal, renderTokenModal } from "./modals";
import { bindCommandPalette, renderCommandPalette, type PaletteDeps } from "./palette";
import { agentCap, applyUiScale, createInitialState, navigate, parseHash, serviceAlertBadge, sidebarStatus, type AppState } from "./store";
import { errorMessage, escapeHtml, ICONS } from "./ui";
import { bindHomeView, renderHomeView } from "./views/home_view";
import { bindSetupView, renderSetupView } from "./views/setup_view";
import { bindServicesView, renderServicesView } from "./views/services_view";
import { bindServiceDetailView, renderServiceDetailView } from "./views/service_detail_view";
import { bindSessionsView, renderSessionsView } from "./views/sessions_view";
import { bindChannelDetailView, renderChannelDetailView } from "./views/channel_detail_view";
import { bindAgentsView, renderAgentsView } from "./views/agents_view";
import { bindAgentDetailView, renderAgentDetailView } from "./views/agent_detail_view";
import { bindLogsView, renderLogsView } from "./views/logs_view";
import { bindSettingsView, renderSettingsView } from "./views/settings_view";

declare const __APP_VERSION__: string;

const root = document.querySelector<HTMLDivElement>("#app")!;
const state: AppState = createInitialState();
applyUiScale(state.uiScale);

let wsSocket: WebSocket | null = null;
let wsRetryMs = 1000;
let wsRetryTimer: number | null = null;
let setupPollTimer: number | null = null;
let setupPollErrors = 0;
let noticeTimer: number | null = null;
let qrPollTimer: number | null = null;
let qrPollTicks = 0;
let backendLoadSeq = 0;
let startupRetryTimers: number[] = [];

function recordClientError(msg: string): void {
  if (!msg) return;
  state.clientErrors = [...state.clientErrors, `[${new Date().toISOString()}] ${msg}`].slice(-50);
}

function setNotice(kind: "ok" | "err", text: string): void {
  if (!text) return;
  if (kind === "err") recordClientError(text);
  state.notice = { kind, text };
  if (noticeTimer !== null) {
    window.clearTimeout(noticeTimer);
    noticeTimer = null;
  }
  if (kind === "ok") {
    noticeTimer = window.setTimeout(() => {
      state.notice = null;
      noticeTimer = null;
      if (canLiveRerender()) render();
    }, 3500);
  }
  render();
}

function clearNotice(): void {
  if (noticeTimer !== null) {
    window.clearTimeout(noticeTimer);
    noticeTimer = null;
  }
  state.notice = null;
  render();
}

function canLiveRerender(): boolean {
  if (state.showTokenModal || state.showCreateModal || state.showCreateAgent || state.showCreateService || state.showPalette) return false;
  if (state.route.name === "channel" || state.route.name === "settings" || state.route.name === "setup" || state.route.name === "service") return false;
  if (state.route.name === "agent" && state.route.sub !== "activity") return false;
  if (state.route.name === "logs" && state.logPaused) return false;
  return true;
}

function stopQrLoginPoll(): void {
  if (qrPollTimer !== null) {
    window.clearInterval(qrPollTimer);
    qrPollTimer = null;
  }
  qrPollTicks = 0;
  state.backendQrPolling = false;
}

function clearStartupRetries(): void {
  for (const id of startupRetryTimers) window.clearTimeout(id);
  startupRetryTimers = [];
}

function startQrLoginPoll(serviceId: string): void {
  stopQrLoginPoll();
  qrPollTicks = 0;
  state.backendQrPolling = true;
  qrPollTimer = window.setInterval(() => {
    if (state.route.name !== "service" || state.route.id !== serviceId) {
      stopQrLoginPoll();
      return;
    }
    qrPollTicks += 1;
    if (qrPollTicks > 120) {
      stopQrLoginPoll();
      state.backendWarning = "二维码轮询已超时，如需继续请点击「刷新二维码」";
      render();
      return;
    }
    void noemaApi
      .backendStatus(serviceId)
      .then((st) => {
        if (state.route.name !== "service" || state.route.id !== serviceId) return;
        state.backendStatus = st;
        if (st.qq === "online") {
          stopQrLoginPoll();
          if (state.backendQrUrl) {
            URL.revokeObjectURL(state.backendQrUrl);
            state.backendQrUrl = "";
          }
          const label = st.account?.nickname || st.account?.name || String(st.account?.user_id ?? st.account?.uin ?? "");
          state.backendError = "";
          state.backendWarning = "";
          loadServiceBackend(true);
          void refreshAll();
          setNotice("ok", label ? `QQ 登录成功：${label}` : "QQ 登录成功");
        }
      })
      .catch((err) => {
        if (state.route.name === "service" && state.route.id === serviceId) {
          state.backendWarning = `轮询登录状态失败：${errorMessage(err)}`;
          render();
        }
      });
  }, 1500);
}

function scheduleBackendRefresh(serviceId: string, action: "start" | "stop" | "restart"): void {
  clearStartupRetries();
  if (action === "stop") {
    stopQrLoginPoll();
    if (state.backendQrUrl) {
      URL.revokeObjectURL(state.backendQrUrl);
      state.backendQrUrl = "";
    }
    loadServiceBackend(true);
    return;
  }
  loadServiceBackend(true);
  for (const delay of [900, 2400, 4600]) {
    const tid = window.setTimeout(() => {
      if (state.route.name === "service" && state.route.id === serviceId) {
        loadServiceBackend(true);
      }
      if (state.route.name === "services" || state.route.name === "home") {
        void noemaApi.services().then((svcs) => { state.services = svcs; if (canLiveRerender()) render(); }).catch(() => {});
      }
    }, delay);
    startupRetryTimers.push(tid);
  }
}

function maybeLoadPersona(): void {
  const route = state.route;
  if (route.name !== "agent" || route.sub !== "persona") return;
  const ag = state.agents.find((a) => a.id === route.id);
  const cap = ag ? agentCap(state, ag.kind) : undefined;
  if (!ag || !cap?.supports_persona_file || state.personaLoadedFor === ag.id || state.personaLoading) return;
  state.personaLoading = true;
  state.personaError = "";
  state.personaPath = ag.persona_file;
  state.personaContent = "";
  const targetId = ag.id;
  void noemaApi
    .getPersona(targetId)
    .then((doc) => {
      state.personaLoadedFor = targetId;
      state.personaPath = doc.path;
      state.personaContent = doc.content;
      state.personaError = "";
    })
    .catch((err) => {
      state.personaLoadedFor = targetId;
      state.personaPath = ag.persona_file;
      if (err instanceof ApiError && err.status === 404) {
        state.personaContent = "";
        state.personaError = "";
      } else {
        state.personaContent = "";
        state.personaError = `读取人设失败：${errorMessage(err)}`;
        recordClientError(state.personaError);
      }
    })
    .finally(() => { state.personaLoading = false; render(); });
}

function startSetupPoll(): void {
  if (setupPollTimer !== null) return;
  setupPollErrors = 0;
  setupPollTimer = window.setInterval(() => {
    void noemaApi
      .setupStatus()
      .then((job) => {
        setupPollErrors = 0;
        state.setupJob = job;
        if (!job.running) {
          if (setupPollTimer !== null) { window.clearInterval(setupPollTimer); setupPollTimer = null; }
          void refreshAll();
        } else {
          render();
        }
      })
      .catch((err) => {
        setupPollErrors += 1;
        if (setupPollErrors >= 3) {
          if (setupPollTimer !== null) { window.clearInterval(setupPollTimer); setupPollTimer = null; }
          setNotice("err", `开箱进度轮询中断：${errorMessage(err)}`);
        }
      });
  }, 1200);
}

function syncSetupJobStatus(): void {
  void noemaApi
    .setupStatus()
    .then((job) => {
      state.setupJob = job;
      if (job.running) {
        startSetupPoll();
        render();
      }
    })
    .catch(() => {});
}

function loadVersions(refresh = false, silent = false): void {
  if (state.versionsLoading) return;
  state.versionsLoading = true;
  if (!silent) render();
  void noemaApi
    .versions(refresh)
    .then((snap) => { state.versions = snap.components; state.versionsLoaded = true; })
    .catch((err) => { if (!silent) setNotice("err", errorMessage(err)); })
    .finally(() => {
      state.versionsLoading = false;
      if (!silent || canLiveRerender()) render();
    });
}

function loadServiceBackend(force = false): void {
  const route = state.route;
  if (route.name !== "service") return;
  const svc = state.services.find((s) => s.id === route.id);
  if (!svc || !svc.has_backend) return;
  if (!force && state.backendForService === svc.id && (state.backendLoading || state.backendStatus)) return;
  const targetId = svc.id;
  const seq = ++backendLoadSeq;
  state.backendForService = targetId;
  state.backendLoading = true;
  state.backendError = "";
  const warnings: string[] = [];
  void Promise.all([
    noemaApi.backendStatus(targetId),
    noemaApi.backendContacts(targetId).catch((err) => { warnings.push(`通讯录：${errorMessage(err)}`); return null; }),
    noemaApi.backendQsign(targetId).catch((err) => { warnings.push(`签名状态：${errorMessage(err)}`); return null; }),
  ])
    .then(([status, contacts, qsign]) => {
      if (seq !== backendLoadSeq) return;
      state.backendStatus = status;
      if (contacts !== null) {
        state.backendContacts = contacts;
        state.contactsByService[targetId] = contacts;
      }
      if (qsign !== null) state.backendQsign = qsign;
      state.backendError = "";
      state.backendWarning = warnings.join("；");
    })
    .catch((err) => {
      if (seq !== backendLoadSeq) return;
      state.backendError = errorMessage(err);
      recordClientError(`backend(${targetId}): ${state.backendError}`);
    })
    .finally(() => {
      if (seq !== backendLoadSeq) return;
      state.backendLoading = false;
      render();
    });
}

async function refreshAll(includeProbe?: boolean): Promise<boolean> {
  const wantProbe = includeProbe ?? (state.setupProbe === null || state.route.name === "setup" || state.route.name === "agents" || state.route.name === "home");
  const warnings: string[] = [];
  try {
    const [, capabilities, settings, status, channels, agents, sessions, logs, services, subosList, subosPs, setupProbe] = await Promise.all([
      noemaApi.health(), noemaApi.capabilities(), noemaApi.settings(),
      noemaApi.status(), noemaApi.channels(), noemaApi.agents(),
      noemaApi.sessions(), noemaApi.logs(0, 200, "all"),
      noemaApi.services(),
      noemaApi.subosList().catch((err) => { warnings.push(`SubOS 列表：${errorMessage(err)}`); return { entries: [] }; }),
      noemaApi.subosPs().catch((err) => { warnings.push(`SubOS 会话：${errorMessage(err)}`); return []; }),
      wantProbe
        ? noemaApi.setupProbe().catch((err) => { warnings.push(`环境探测：${errorMessage(err)}`); return state.setupProbe; })
        : Promise.resolve(state.setupProbe),
    ]);
    state.capabilities = capabilities;
    state.settings = settings;
    state.status = status;
    state.channels = channels;
    state.agents = agents;
    state.sessions = sessions;
    state.logs = logs;
    state.services = services;
    state.subosEntries = subosList.entries ?? [];
    state.subosSessions = subosPs;
    state.setupProbe = setupProbe;
    state.refreshWarnings = warnings;
    state.connError = null;
    state.authRequired = false;
    state.tokenError = "";
    maybeLoadPersona();
    loadServiceBackend(false);
    render();
    return true;
  } catch (err) {
    if (err instanceof ApiError && err.status === 401) {
      state.authRequired = true;
      state.showTokenModal = true;
      state.connError = "此控制面已开启访问密码，请输入 API Token。";
    } else {
      state.connError = errorMessage(err);
      recordClientError(`refreshAll: ${state.connError}`);
    }
    render();
    return false;
  }
}

function handleEvent(evt: NoemaEvent): void {
  if (evt.type === "hello" || evt.type === "status") {
    state.status = evt.data;
    state.connError = null;
    if (canLiveRerender()) render();
    return;
  }
  if (evt.type === "log") {
    if (!state.logs.some((l) => l.seq === evt.data.seq)) {
      state.logs = [...state.logs, evt.data].slice(-300);
      if (canLiveRerender()) render();
    }
    return;
  }
  if (evt.type === "dispatch") {
    void noemaApi.sessions()
      .then((sessions) => { state.sessions = sessions; if (canLiveRerender()) render(); })
      .catch((err) => recordClientError(`sessions refresh: ${errorMessage(err)}`));
  }
}

function reconnectWsNow(): void {
  state.authRequired = false;
  if (wsRetryTimer !== null) { window.clearTimeout(wsRetryTimer); wsRetryTimer = null; }
  if (wsSocket) { const old = wsSocket; wsSocket = null; old.close(); }
  wsRetryMs = 1000;
  connectEventsWs();
}

function connectEventsWs(): void {
  if (state.authRequired) return;
  if (wsSocket && (wsSocket.readyState === WebSocket.OPEN || wsSocket.readyState === WebSocket.CONNECTING)) return;
  const socket = new WebSocket(eventsWsUrl());
  wsSocket = socket;
  socket.addEventListener("open", () => { state.wsConnected = true; wsRetryMs = 1000; if (canLiveRerender()) render(); });
  socket.addEventListener("message", (ev) => {
    if (typeof ev.data !== "string") return;
    try { handleEvent(JSON.parse(ev.data) as NoemaEvent); } catch (err) { recordClientError(`ws parse: ${errorMessage(err)}`); }
  });
  socket.addEventListener("close", () => {
    if (wsSocket === socket) wsSocket = null;
    state.wsConnected = false;
    if (canLiveRerender()) render();
    if (state.authRequired) return;
    if (wsRetryTimer !== null) window.clearTimeout(wsRetryTimer);
    const delay = wsRetryMs;
    wsRetryMs = Math.min(wsRetryMs * 2, 10000);
    wsRetryTimer = window.setTimeout(() => { wsRetryTimer = null; connectEventsWs(); }, delay);
  });
  socket.addEventListener("error", () => socket.close());
}

function render(): void {
  const snap = captureDomSnapshot(root);
  const sideStat = sidebarStatus(state);
  const svcBadge = serviceAlertBadge(state);
  const isActive = (n: string) =>
    n === "home" ? state.route.name === "home" || state.route.name === "channel"
      : n === "services" ? state.route.name === "services" || state.route.name === "service"
      : n === "agents" ? state.route.name === "agents" || state.route.name === "agent"
      : state.route.name === n;

  let viewHtml = "";
  if (state.route.name === "home") viewHtml = renderHomeView(state);
  else if (state.route.name === "setup") viewHtml = renderSetupView(state);
  else if (state.route.name === "services") viewHtml = renderServicesView(state);
  else if (state.route.name === "service") viewHtml = renderServiceDetailView(state, state.route.id);
  else if (state.route.name === "sessions") viewHtml = renderSessionsView(state);
  else if (state.route.name === "channel") viewHtml = renderChannelDetailView(state, state.route.id);
  else if (state.route.name === "agents") viewHtml = renderAgentsView(state);
  else if (state.route.name === "agent") viewHtml = renderAgentDetailView(state, state.route.id, state.route.sub);
  else if (state.route.name === "logs") viewHtml = renderLogsView(state);
  else viewHtml = renderSettingsView(state);

  const toastHtml = state.notice
    ? `<div class="toast ${state.notice.kind}" role="${state.notice.kind === "err" ? "alert" : "status"}"><span class="toast-msg">${escapeHtml(state.notice.text)}</span>${state.notice.kind === "err" ? `<div class="toast-actions"><button type="button" class="toast-btn" id="toast-copy">复制</button><button type="button" class="toast-btn" id="toast-close">关闭</button></div>` : ""}</div>`
    : "";

  const palDeps: PaletteDeps = {
    onRefresh: () => void refreshAll(true),
    onCheckVersions: (refresh) => loadVersions(refresh, false),
    onMutated: (msg) => setNotice("ok", msg),
    onError: (msg) => setNotice("err", msg),
    onRerender: () => render(),
  };

  root.innerHTML = `
    <div class="shell">
      <aside class="sidebar">
        <div class="brand"><div class="brand-mark">N</div><div class="brand-text"><div class="brand-title">Noema</div><div class="brand-sub"><i class="dot ${sideStat.dot}"></i>${escapeHtml(sideStat.text)}</div></div></div>
        <button type="button" class="palette-trigger" id="palette-open-btn" title="快速跳转 (Ctrl+K)">
          <span class="palette-trigger-left">${ICONS.search}<span class="palette-trigger-text">跳转 / 命令…</span></span>
          <span class="kbd">Ctrl K</span>
        </button>
        <nav class="nav">
          <button type="button" class="nav-btn ${isActive("home") ? "active" : ""}" data-nav="home">${ICONS.home}<span class="nav-label">首页</span></button>
          <button type="button" class="nav-btn ${isActive("setup") ? "active" : ""}" data-nav="setup">${ICONS.setup}<span class="nav-label">开箱配置</span></button>
          <button type="button" class="nav-btn ${isActive("services") ? "active" : ""}" data-nav="services">${ICONS.services}<span class="nav-label">服务与环境</span>${svcBadge ? `<span class="nav-badge ${svcBadge.kind}">${svcBadge.count}</span>` : ""}</button>
          <button type="button" class="nav-btn ${isActive("sessions") ? "active" : ""}" data-nav="sessions">${ICONS.sessions}<span class="nav-label">会话</span></button>
          <button type="button" class="nav-btn ${isActive("agents") ? "active" : ""}" data-nav="agents">${ICONS.agents}<span class="nav-label">助手</span></button>
          <button type="button" class="nav-btn ${isActive("logs") ? "active" : ""}" data-nav="logs">${ICONS.logs}<span class="nav-label">日志</span></button>
          <div class="nav-sep"></div>
          <button type="button" class="nav-btn ${isActive("settings") ? "active" : ""}" data-nav="settings">${ICONS.settings}<span class="nav-label">设置</span></button>
        </nav>
        <div class="side-foot"><span class="side-ver">v${escapeHtml(state.status?.version ?? __APP_VERSION__)}</span><button type="button" class="btn-link" id="global-refresh">${ICONS.refresh}<span>刷新</span></button></div>
      </aside>
      <main class="main">
        ${state.connError ? `<div class="notice-bar err">${escapeHtml(state.connError)}</div>` : ""}
        ${!state.connError && state.refreshWarnings.length ? `<div class="notice-bar warn">${escapeHtml(state.refreshWarnings.join("；"))}</div>` : ""}
        <div id="view-host">${viewHtml}</div>
      </main>
    </div>
    ${toastHtml}
    ${renderCreateModal(state)}
    ${renderTokenModal(state)}
    ${renderCommandPalette(state, palDeps)}
  `;

  root.querySelector<HTMLButtonElement>("#palette-open-btn")?.addEventListener("click", () => {
    state.showPalette = true;
    state.paletteQuery = "";
    state.paletteIndex = 0;
    render();
  });
  root.querySelectorAll<HTMLButtonElement>("[data-nav]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: btn.dataset.nav as "home" | "setup" | "services" | "sessions" | "agents" | "logs" | "settings" }));
  });
  root.querySelector<HTMLButtonElement>("#global-refresh")?.addEventListener("click", () => void refreshAll(true));
  root.querySelector<HTMLButtonElement>("#toast-close")?.addEventListener("click", clearNotice);
  root.querySelector<HTMLButtonElement>("#toast-copy")?.addEventListener("click", (ev) => {
    const btn = ev.currentTarget as HTMLButtonElement;
    if (state.notice?.text && navigator.clipboard?.writeText) {
      void navigator.clipboard.writeText(state.notice.text).then(() => { btn.textContent = "已复制"; }).catch(() => {});
    }
  });
  bindModals(root, state, {
    refreshAll,
    reconnectWsNow,
    onUnlocked: () => {
      if (!state.versionsLoaded) loadVersions(false, state.route.name !== "services");
      if (state.route.name === "service") loadServiceBackend(true);
      if (state.route.name === "setup") syncSetupJobStatus();
    },
    onNotice: setNotice,
    onRerender: () => render(),
  });

  const host = root.querySelector<HTMLDivElement>("#view-host")!;
  const cb = {
    onMutated: async (msg: string) => { await refreshAll(); if (msg) setNotice("ok", msg); },
    onError: (msg: string) => setNotice("err", msg),
    onRerender: () => render(),
  };

  if (state.route.name === "home") bindHomeView(host, state, cb, scheduleBackendRefresh);
  else if (state.route.name === "setup") bindSetupView(host, state, cb, startSetupPoll);
  else if (state.route.name === "services") bindServicesView(host, state, cb, loadVersions, scheduleBackendRefresh);
  else if (state.route.name === "service") {
    bindServiceDetailView(host, state, state.route.id, cb, {
      reloadBackend: loadServiceBackend,
      onQrStarted: startQrLoginPoll,
      onQrStopped: stopQrLoginPoll,
      onAfterServiceAction: scheduleBackendRefresh,
    });
  } else if (state.route.name === "sessions") bindSessionsView(host, cb);
  else if (state.route.name === "channel") bindChannelDetailView(host, state, state.route.id, cb);
  else if (state.route.name === "agents") bindAgentsView(host, state, cb);
  else if (state.route.name === "agent") bindAgentDetailView(host, state, state.route.id, cb);
  else if (state.route.name === "logs") bindLogsView(host, state, cb);
  else bindSettingsView(host, state, cb);

  bindCommandPalette(root, state, palDeps);
  if (!state.showPalette) restoreDomSnapshot(root, snap);
}

window.addEventListener("keydown", (ev) => {
  if ((ev.ctrlKey || ev.metaKey) && ev.key.toLowerCase() === "k") {
    ev.preventDefault();
    state.showPalette = !state.showPalette;
    if (state.showPalette) { state.paletteQuery = ""; state.paletteIndex = 0; }
    render();
    return;
  }
  if (ev.key === "Escape") {
    if (state.showPalette) { state.showPalette = false; state.paletteQuery = ""; render(); }
    else if (state.showCreateModal) { state.showCreateModal = false; render(); }
    else if (state.showTokenModal && !state.authRequired) { state.showTokenModal = false; state.tokenError = ""; render(); }
    else if (state.showCreateService) { state.showCreateService = false; render(); }
    else if (state.showCreateAgent) { state.showCreateAgent = false; render(); }
  }
});

document.addEventListener("click", (ev) => {
  const btn = (ev.target as HTMLElement | null)?.closest<HTMLButtonElement>("[data-open-service-panel]");
  if (!btn) return;
  ev.preventDefault();
  ev.stopPropagation();
  const id = btn.dataset.openServicePanel!;
  const win = window.open("", "_blank");
  if (win) win.opener = null;
  btn.disabled = true;
  void noemaApi
    .serviceAdminUrl(id)
    .then((res) => {
      if (win) win.location.href = res.url;
      else window.location.assign(res.url);
    })
    .catch((err) => {
      win?.close();
      setNotice("err", `打开管理页失败：${errorMessage(err)}`);
    })
    .finally(() => {
      btn.disabled = false;
    });
});

window.addEventListener("error", (ev) => {
  const msg = ev.error ? errorMessage(ev.error) : (ev.message || "页面脚本异常");
  recordClientError(msg);
  setNotice("err", `页面异常：${msg}`);
});
window.addEventListener("unhandledrejection", (ev) => {
  const msg = errorMessage(ev.reason);
  recordClientError(`unhandledrejection: ${msg}`);
  setNotice("err", `未捕获错误：${msg}`);
});

window.addEventListener("hashchange", () => {
  const prev = state.route;
  state.route = parseHash(window.location.hash);
  if (prev.name === "service" && (state.route.name !== "service" || prev.id !== state.route.id)) {
    stopQrLoginPoll();
    clearStartupRetries();
  }
  if (state.route.name === "agent" && (prev.name !== "agent" || prev.id !== state.route.id)) {
    state.personaLoadedFor = null;
    state.personaError = "";
  }
  if (state.route.name === "service" && (prev.name !== "service" || prev.id !== state.route.id)) {
    state.backendForService = null;
    state.backendStatus = null;
    state.backendContacts = null;
    state.backendQsign = null;
    state.backendWarning = "";
    state.backendError = "";
    if (state.backendQrUrl) { URL.revokeObjectURL(state.backendQrUrl); state.backendQrUrl = ""; }
    loadServiceBackend(true);
  }
  if (state.route.name === "services" && !state.versionsLoaded) loadVersions(false, false);
  if (state.route.name === "setup") syncSetupJobStatus();
  maybeLoadPersona();
  render();
});

window.setInterval(() => {
  if (document.hidden || state.wsConnected || state.authRequired) return;
  if (canLiveRerender()) void refreshAll(false);
}, 5000);

void refreshAll(true).then((ok) => {
  if (ok) {
    connectEventsWs();
    if (!state.versionsLoaded) loadVersions(false, state.route.name !== "services");
    if (state.route.name === "setup") syncSetupJobStatus();
  }
});

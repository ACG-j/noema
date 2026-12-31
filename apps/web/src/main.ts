import "./style.css";
import { ApiError, eventsWsUrl, getApiToken, noemaApi, setApiToken, type NoemaEvent } from "./api";
import { agentCap, createInitialState, navigate, parseHash, type AppState } from "./store";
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

let wsSocket: WebSocket | null = null;
let wsRetryMs = 1000;
let wsRetryTimer: number | null = null;
let setupPollTimer: number | null = null;
let noticeTimer: number | null = null;

function setNotice(kind: "ok" | "err", text: string): void {
  if (!text) return;
  state.notice = { kind, text };
  if (noticeTimer !== null) window.clearTimeout(noticeTimer);
  noticeTimer = window.setTimeout(() => {
    state.notice = null;
    if (canLiveRerender()) render();
  }, 3500);
  render();
}

function canLiveRerender(): boolean {
  if (state.showTokenModal || state.showCreateModal || state.showCreateAgent || state.showCreateService) return false;
  if (state.route.name === "channel" || state.route.name === "settings" || state.route.name === "setup" || state.route.name === "service") return false;
  if (state.route.name === "agent" && state.route.sub !== "activity") return false;
  if (state.route.name === "logs" && state.logPaused) return false;
  return true;
}

function maybeLoadPersona(): void {
  const route = state.route;
  if (route.name !== "agent" || route.sub !== "persona") return;
  const ag = state.agents.find((a) => a.id === route.id);
  const cap = ag ? agentCap(state, ag.kind) : undefined;
  if (!ag || !cap?.supports_persona_file || state.personaLoadedFor === ag.id || state.personaLoading) return;
  state.personaLoading = true;
  state.personaPath = ag.persona_file;
  state.personaContent = "";
  const targetId = ag.id;
  void noemaApi
    .getPersona(targetId)
    .then((doc) => { state.personaLoadedFor = targetId; state.personaPath = doc.path; state.personaContent = doc.content; })
    .catch(() => { state.personaLoadedFor = targetId; state.personaPath = ag.persona_file; state.personaContent = ""; })
    .finally(() => { state.personaLoading = false; render(); });
}

function startSetupPoll(): void {
  if (setupPollTimer !== null) return;
  setupPollTimer = window.setInterval(() => {
    void noemaApi
      .setupStatus()
      .then((job) => {
        state.setupJob = job;
        if (!job.running) {
          if (setupPollTimer !== null) { window.clearInterval(setupPollTimer); setupPollTimer = null; }
          void refreshAll();
        } else {
          render();
        }
      })
      .catch(() => {
        if (setupPollTimer !== null) { window.clearInterval(setupPollTimer); setupPollTimer = null; }
      });
  }, 1200);
}

function loadVersions(refresh = false): void {
  if (state.versionsLoading) return;
  state.versionsLoading = true;
  render();
  void noemaApi
    .versions(refresh)
    .then((snap) => {
      state.versions = snap.components;
    })
    .catch((err) => setNotice("err", errorMessage(err)))
    .finally(() => {
      state.versionsLoading = false;
      render();
    });
}

function loadServiceBackend(force = false): void {
  const route = state.route;
  if (route.name !== "service") return;
  const svc = state.services.find((s) => s.id === route.id);
  if (!svc || !svc.has_backend) return;
  if (!force && state.backendForService === svc.id && (state.backendLoading || state.backendStatus)) return;
  const targetId = svc.id;
  state.backendForService = targetId;
  state.backendLoading = true;
  state.backendError = "";
  void Promise.all([
    noemaApi.backendStatus(targetId),
    noemaApi.backendContacts(targetId).catch(() => null),
    noemaApi.backendQsign(targetId).catch(() => null),
  ])
    .then(([status, contacts, qsign]) => {
      state.backendStatus = status;
      state.backendContacts = contacts;
      state.backendQsign = qsign;
      state.backendError = "";
    })
    .catch((err) => {
      state.backendError = errorMessage(err);
    })
    .finally(() => {
      state.backendLoading = false;
      render();
    });
}

async function refreshAll(): Promise<void> {
  try {
    const [, capabilities, settings, status, channels, agents, sessions, logs, services, subosList, subosPs, setupProbe] = await Promise.all([
      noemaApi.health(), noemaApi.capabilities(), noemaApi.settings(),
      noemaApi.status(), noemaApi.channels(), noemaApi.agents(),
      noemaApi.sessions(), noemaApi.logs(0, 200, "all"),
      noemaApi.services(),
      noemaApi.subosList().catch(() => ({ entries: [] })),
      noemaApi.subosPs().catch(() => []),
      noemaApi.setupProbe().catch(() => null),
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
    state.connError = null;
    state.authRequired = false;
    maybeLoadPersona();
    loadServiceBackend(false);
  } catch (err) {
    if (err instanceof ApiError && err.status === 401) {
      state.authRequired = true;
      state.showTokenModal = true;
      state.connError = "此控制面已开启访问密码，请输入 API Token。";
    } else {
      state.connError = errorMessage(err);
    }
  }
  render();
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
    void noemaApi.sessions().then((sessions) => { state.sessions = sessions; if (canLiveRerender()) render(); }).catch(() => {});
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
    try { handleEvent(JSON.parse(ev.data) as NoemaEvent); } catch {}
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

function renderCreateModal(): string {
  if (!state.showCreateModal) return "";
  const drivers = state.capabilities.channel_drivers;
  return `
    <div class="modal-bg">
      <form id="create-conn-form" class="modal card form-stack">
        <div class="block-head">
          <h2>新建连接</h2>
          <button type="button" class="btn-link" id="create-conn-cancel">取消</button>
        </div>
        <div class="fields-2">
          <label><span>连接名称</span><input name="id" required placeholder="例如：qq_main" /></label>
          <label>
            <span>平台类型</span>
            <select name="driver" id="modal-driver-select">
              ${drivers.map((d) => `<option value="${escapeHtml(d.driver)}" data-ep="${escapeHtml(d.default_endpoint)}">${escapeHtml(d.label)}</option>`).join("")}
            </select>
          </label>
          <label class="span-2"><span>连接地址</span><input name="endpoint" id="modal-ep-input" required value="${escapeHtml(drivers[0]?.default_endpoint ?? "ws://127.0.0.1:5701")}" /></label>
        </div>
        <details class="adv">
          <summary>高级选项</summary>
          <div class="adv-inner">
            <label><span>Access Token</span><input name="access_token" type="password" placeholder="留空无密码" /></label>
            <label><span>原厂面板地址</span><input name="admin_url" placeholder="http://127.0.0.1:6099" /></label>
          </div>
        </details>
        <div class="form-foot">
          <label class="check"><input type="checkbox" name="require_mention_in_group" checked /> 群聊需 @</label>
          <button type="submit" class="btn btn-sm">创建并启用</button>
        </div>
      </form>
    </div>`;
}

function render(): void {
  const online = state.status?.connected_channels ?? 0;
  const subText = state.connError ? "未连接" : online > 0 ? `在线 · ${online} 个连接` : state.wsConnected ? "已就绪" : "连接中";
  const subDot = state.connError ? "err" : online > 0 || state.wsConnected ? "ok" : "warn";

  const isActive = (n: string) => {
    if (n === "home") return state.route.name === "home" || state.route.name === "channel";
    if (n === "services") return state.route.name === "services" || state.route.name === "service";
    if (n === "agents") return state.route.name === "agents" || state.route.name === "agent";
    return state.route.name === n;
  };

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

  const tokenModal = state.showTokenModal
    ? `<div class="modal-bg"><form id="token-form" class="modal card form-stack"><div class="block-head"><h2>访问密码</h2>${state.authRequired ? "" : `<button type="button" class="btn-link" id="token-cancel">关闭</button>`}</div><p class="muted">输入后端配置的 <code>api_token</code> 以解锁控制面。</p><input id="token-input" type="password" value="${escapeHtml(getApiToken())}" placeholder="留空表示无密码" /><div class="form-foot"><button type="button" class="btn btn-ghost btn-sm" id="token-clear">清除</button><button type="submit" class="btn btn-sm">保存并连接</button></div></form></div>`
    : "";

  root.innerHTML = `
    <div class="shell">
      <aside class="sidebar">
        <div class="brand">
          <div class="brand-mark">N</div>
          <div class="brand-text">
            <div class="brand-title">Noema</div>
            <div class="brand-sub"><i class="dot ${subDot}"></i>${escapeHtml(subText)}</div>
          </div>
        </div>
        <nav class="nav">
          <button type="button" class="nav-btn ${isActive("home") ? "active" : ""}" data-nav="home">${ICONS.home}<span>首页</span></button>
          <button type="button" class="nav-btn ${isActive("setup") ? "active" : ""}" data-nav="setup">${ICONS.setup}<span>开箱配置</span></button>
          <button type="button" class="nav-btn ${isActive("services") ? "active" : ""}" data-nav="services">${ICONS.services}<span>服务与环境</span></button>
          <button type="button" class="nav-btn ${isActive("sessions") ? "active" : ""}" data-nav="sessions">${ICONS.sessions}<span>会话</span></button>
          <button type="button" class="nav-btn ${isActive("agents") ? "active" : ""}" data-nav="agents">${ICONS.agents}<span>助手</span></button>
          <button type="button" class="nav-btn ${isActive("logs") ? "active" : ""}" data-nav="logs">${ICONS.logs}<span>日志</span></button>
          <div class="nav-sep"></div>
          <button type="button" class="nav-btn ${isActive("settings") ? "active" : ""}" data-nav="settings">${ICONS.settings}<span>设置</span></button>
        </nav>
        <div class="side-foot">
          <span class="side-ver">v${escapeHtml(state.status?.version ?? __APP_VERSION__)}</span>
          <button type="button" class="btn-link" id="global-refresh">${ICONS.refresh}<span>刷新</span></button>
        </div>
      </aside>
      <main class="main">
        ${state.connError ? `<div class="notice-bar err">${escapeHtml(state.connError)}</div>` : ""}
        <div id="view-host">${viewHtml}</div>
      </main>
    </div>
    ${state.notice ? `<div class="toast ${state.notice.kind}">${escapeHtml(state.notice.text)}</div>` : ""}
    ${renderCreateModal()}
    ${tokenModal}
  `;

  root.querySelectorAll<HTMLButtonElement>("[data-nav]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: btn.dataset.nav as "home" | "setup" | "services" | "sessions" | "agents" | "logs" | "settings" }));
  });
  root.querySelector<HTMLButtonElement>("#global-refresh")?.addEventListener("click", () => void refreshAll());
  root.querySelector<HTMLButtonElement>("#create-conn-cancel")?.addEventListener("click", () => { state.showCreateModal = false; render(); });
  root.querySelector<HTMLSelectElement>("#modal-driver-select")?.addEventListener("change", (ev) => {
    const ep = (ev.currentTarget as HTMLSelectElement).selectedOptions[0]?.dataset.ep ?? "";
    const input = root.querySelector<HTMLInputElement>("#modal-ep-input");
    if (ep && input) input.value = ep;
  });
  root.querySelector<HTMLFormElement>("#create-conn-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const id = String(fd.get("id") ?? "").trim();
    void noemaApi.createChannel({
      id, protocol: "onebot_v11", driver: String(fd.get("driver") ?? "deepsuki"),
      endpoint: String(fd.get("endpoint") ?? "").trim(),
      access_token: String(fd.get("access_token") ?? "").trim(),
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      require_mention_in_group: fd.get("require_mention_in_group") === "on",
      enabled: true,
    }).then(async () => {
      state.showCreateModal = false;
      await refreshAll();
      setNotice("ok", `已创建连接 ${id}`);
    }).catch((err) => setNotice("err", errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#token-cancel")?.addEventListener("click", () => { state.showTokenModal = false; render(); });
  root.querySelector<HTMLButtonElement>("#token-clear")?.addEventListener("click", () => { setApiToken(""); state.showTokenModal = false; reconnectWsNow(); void refreshAll(); });
  root.querySelector<HTMLFormElement>("#token-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    setApiToken(root.querySelector<HTMLInputElement>("#token-input")?.value ?? "");
    state.showTokenModal = false;
    reconnectWsNow();
    void refreshAll();
  });

  const host = root.querySelector<HTMLDivElement>("#view-host")!;
  const cb = { onMutated: async (msg: string) => { await refreshAll(); if (msg) setNotice("ok", msg); }, onError: (msg: string) => setNotice("err", msg), onRerender: () => render() };

  if (state.route.name === "home") bindHomeView(host, state, () => render(), () => { state.showCreateModal = true; render(); });
  else if (state.route.name === "setup") bindSetupView(host, state, cb, startSetupPoll);
  else if (state.route.name === "services") bindServicesView(host, state, cb, loadVersions);
  else if (state.route.name === "service") bindServiceDetailView(host, state, state.route.id, cb, loadServiceBackend);
  else if (state.route.name === "sessions") bindSessionsView(host, cb);
  else if (state.route.name === "channel") bindChannelDetailView(host, state, state.route.id, cb);
  else if (state.route.name === "agents") bindAgentsView(host, state, cb);
  else if (state.route.name === "agent") bindAgentDetailView(host, state, state.route.id, cb);
  else if (state.route.name === "logs") bindLogsView(host, state, cb);
  else bindSettingsView(host, cb);
}

window.addEventListener("hashchange", () => {
  const prev = state.route;
  state.route = parseHash(window.location.hash);
  if (state.route.name === "agent" && (prev.name !== "agent" || prev.id !== state.route.id)) state.personaLoadedFor = null;
  if (state.route.name === "service" && (prev.name !== "service" || prev.id !== state.route.id)) {
    state.backendForService = null;
    loadServiceBackend(true);
  }
  if (state.route.name === "services" && state.versions.length === 0) {
    loadVersions(false);
  }
  maybeLoadPersona();
  render();
});

window.setInterval(() => {
  if (document.hidden || state.wsConnected || state.authRequired) return;
  if (canLiveRerender()) void refreshAll();
}, 5000);

void refreshAll().then(() => {
  if (state.route.name === "services") loadVersions(false);
});
connectEventsWs();

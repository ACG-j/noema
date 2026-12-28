import "./style.css";
import { ApiError, eventsWsUrl, getApiToken, noemaApi, setApiToken, type NoemaEvent } from "./api";
import {
  agentCap,
  createInitialState,
  navigate,
  parseHash,
  type AppState,
} from "./store";
import { errorMessage, escapeHtml } from "./ui";
import { bindOverviewView, renderOverviewView } from "./views/overview_view";
import { bindChannelsView, renderChannelsView } from "./views/channels_view";
import { bindChannelDetailView, renderChannelDetailView } from "./views/channel_detail_view";
import { bindAgentsView, renderAgentsView } from "./views/agents_view";
import { bindAgentDetailView, renderAgentDetailView } from "./views/agent_detail_view";
import { bindLogsView, renderLogsView } from "./views/logs_view";

const root = document.querySelector<HTMLDivElement>("#app")!;
const state: AppState = createInitialState();

let wsSocket: WebSocket | null = null;
let wsRetryMs = 1000;
let wsRetryTimer: number | null = null;
let noticeTimer: number | null = null;

function setNotice(kind: "ok" | "err", text: string): void {
  if (!text) return;
  state.notice = { kind, text };
  if (noticeTimer !== null) window.clearTimeout(noticeTimer);
  noticeTimer = window.setTimeout(() => {
    state.notice = null;
    if (canLiveRerender()) render();
  }, 4000);
  render();
}

function canLiveRerender(): boolean {
  if (state.showTokenModal || state.showCreateChannel || state.showCreateAgent) return false;
  if (state.route.name === "channel") return false;
  if (state.route.name === "agent" && state.route.sub !== "activity") return false;
  if (state.route.name === "logs" && state.logPaused) return false;
  return true;
}

function maybeLoadPersona(): void {
  const route = state.route;
  if (route.name !== "agent" || route.sub !== "persona") return;
  const ag = state.agents.find((a) => a.id === route.id);
  const cap = ag ? agentCap(state, ag.kind) : undefined;
  if (!ag || !cap?.supports_persona_file) return;
  if (state.personaLoadedFor === ag.id || state.personaLoading) return;

  state.personaLoading = true;
  state.personaPath = ag.persona_file;
  state.personaContent = "";
  const targetId = ag.id;
  void noemaApi
    .getPersona(targetId)
    .then((doc) => {
      state.personaLoadedFor = targetId;
      state.personaPath = doc.path;
      state.personaContent = doc.content;
    })
    .catch(() => {
      state.personaLoadedFor = targetId;
      state.personaPath = ag.persona_file;
      state.personaContent = "";
    })
    .finally(() => {
      state.personaLoading = false;
      render();
    });
}

async function refreshAll(): Promise<void> {
  try {
    const [, capabilities, status, channels, agents, sessions, logs] = await Promise.all([
      noemaApi.health(),
      noemaApi.capabilities(),
      noemaApi.status(),
      noemaApi.channels(),
      noemaApi.agents(),
      noemaApi.sessions(),
      noemaApi.logs(0, 200, "all"),
    ]);
    state.capabilities = capabilities;
    state.status = status;
    state.channels = channels;
    state.agents = agents;
    state.sessions = sessions;
    state.logs = logs;
    state.connError = null;
    state.authRequired = false;
    maybeLoadPersona();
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
    void noemaApi
      .sessions()
      .then((sessions) => {
        state.sessions = sessions;
        if (canLiveRerender()) render();
      })
      .catch(() => {});
  }
}

function reconnectWsNow(): void {
  state.authRequired = false;
  if (wsRetryTimer !== null) {
    window.clearTimeout(wsRetryTimer);
    wsRetryTimer = null;
  }
  if (wsSocket) {
    const old = wsSocket;
    wsSocket = null;
    old.close();
  }
  wsRetryMs = 1000;
  connectEventsWs();
}

function connectEventsWs(): void {
  if (state.authRequired) return;
  if (wsSocket && (wsSocket.readyState === WebSocket.OPEN || wsSocket.readyState === WebSocket.CONNECTING)) return;

  const socket = new WebSocket(eventsWsUrl());
  wsSocket = socket;

  socket.addEventListener("open", () => {
    state.wsConnected = true;
    wsRetryMs = 1000;
    if (canLiveRerender()) render();
  });
  socket.addEventListener("message", (ev) => {
    if (typeof ev.data !== "string") return;
    try {
      handleEvent(JSON.parse(ev.data) as NoemaEvent);
    } catch {
      // Ignore malformed event frames.
    }
  });
  socket.addEventListener("close", () => {
    if (wsSocket === socket) wsSocket = null;
    state.wsConnected = false;
    if (canLiveRerender()) render();
    if (state.authRequired) return;
    if (wsRetryTimer !== null) window.clearTimeout(wsRetryTimer);
    const delay = wsRetryMs;
    wsRetryMs = Math.min(wsRetryMs * 2, 10000);
    wsRetryTimer = window.setTimeout(() => {
      wsRetryTimer = null;
      connectEventsWs();
    }, delay);
  });
  socket.addEventListener("error", () => socket.close());
}

function render(): void {
  const navActive = (name: "overview" | "channels" | "agents" | "logs") => {
    if (name === "channels") return state.route.name === "channels" || state.route.name === "channel";
    if (name === "agents") return state.route.name === "agents" || state.route.name === "agent";
    return state.route.name === name;
  };

  let stageHtml = "";
  if (state.route.name === "overview") stageHtml = renderOverviewView(state);
  else if (state.route.name === "channels") stageHtml = renderChannelsView(state);
  else if (state.route.name === "channel") stageHtml = renderChannelDetailView(state, state.route.id);
  else if (state.route.name === "agents") stageHtml = renderAgentsView(state);
  else if (state.route.name === "agent") stageHtml = renderAgentDetailView(state, state.route.id, state.route.sub);
  else stageHtml = renderLogsView(state);

  const connPill = state.connError
    ? `<span class="pill err"><i class="dot"></i>未连接</span>`
    : `<span class="pill ${state.wsConnected ? "ok" : "warn"}"><i class="dot"></i>${state.wsConnected ? "实时已连接" : "轮询模式"}</span>`;

  const tokenModal = state.showTokenModal
    ? `
      <div class="modal-backdrop">
        <form id="token-modal-form" class="modal card form-stack">
          <div class="section-head">
            <h2>访问密码（API Token）</h2>
            ${state.authRequired ? "" : `<button type="button" class="btn btn-ghost btn-sm" id="token-cancel">关闭</button>`}
          </div>
          <p class="muted">当后端配置了 <code>api_token</code> 时，浏览器需要凭此 Token 访问控制面。</p>
          <input id="token-input" type="password" value="${escapeHtml(getApiToken())}" placeholder="留空表示无密码" />
          <div class="form-footer">
            <button type="button" class="btn btn-ghost btn-sm" id="token-clear">清除</button>
            <button type="submit" class="btn">保存并连接</button>
          </div>
        </form>
      </div>`
    : "";

  root.innerHTML = `
    <div class="layout">
      <aside class="sidebar">
        <div class="brand">
          <span class="brand-mark">N</span>
          <div>
            <div class="brand-name">Noema</div>
            <div class="brand-ver">v${escapeHtml(state.status?.version ?? "0.1.0")}</div>
          </div>
        </div>
        <nav class="nav">
          <button type="button" class="nav-item ${navActive("overview") ? "active" : ""}" data-nav="overview">总览</button>
          <button type="button" class="nav-item ${navActive("channels") ? "active" : ""}" data-nav="channels">消息平台 <em>${state.channels.length}</em></button>
          <button type="button" class="nav-item ${navActive("agents") ? "active" : ""}" data-nav="agents">AI 助手 <em>${state.agents.length}</em></button>
          <button type="button" class="nav-item ${navActive("logs") ? "active" : ""}" data-nav="logs">实时日志</button>
        </nav>
        <div class="sidebar-foot">
          ${connPill}
          <div class="foot-actions">
            <button type="button" class="btn btn-ghost btn-sm" id="open-token-btn">${getApiToken() ? "已设密码" : "访问密码"}</button>
            <button type="button" class="btn btn-ghost btn-sm" id="global-refresh-btn">刷新</button>
          </div>
        </div>
      </aside>
      <main class="stage">
        ${state.connError ? `<div class="callout err"><span>${escapeHtml(state.connError)}</span></div>` : ""}
        ${state.notice ? `<div class="toast ${state.notice.kind}"><span>${escapeHtml(state.notice.text)}</span><button type="button" class="btn-icon" id="notice-close">×</button></div>` : ""}
        <div id="view-host">${stageHtml}</div>
      </main>
    </div>
    ${tokenModal}
  `;

  root.querySelectorAll<HTMLButtonElement>("[data-nav]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const target = btn.dataset.nav as "overview" | "channels" | "agents" | "logs";
      navigate({ name: target });
    });
  });
  root.querySelector<HTMLButtonElement>("#global-refresh-btn")?.addEventListener("click", () => void refreshAll());
  root.querySelector<HTMLButtonElement>("#open-token-btn")?.addEventListener("click", () => {
    state.showTokenModal = true;
    render();
  });
  root.querySelector<HTMLButtonElement>("#token-cancel")?.addEventListener("click", () => {
    state.showTokenModal = false;
    render();
  });
  root.querySelector<HTMLButtonElement>("#token-clear")?.addEventListener("click", () => {
    setApiToken("");
    state.showTokenModal = false;
    reconnectWsNow();
    void refreshAll();
  });
  root.querySelector<HTMLFormElement>("#token-modal-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const val = root.querySelector<HTMLInputElement>("#token-input")?.value ?? "";
    setApiToken(val);
    state.showTokenModal = false;
    reconnectWsNow();
    void refreshAll();
  });
  root.querySelector<HTMLButtonElement>("#notice-close")?.addEventListener("click", () => {
    state.notice = null;
    render();
  });

  const host = root.querySelector<HTMLDivElement>("#view-host")!;
  const cb = {
    onMutated: async (msg: string) => {
      await refreshAll();
      if (msg) setNotice("ok", msg);
    },
    onError: (msg: string) => setNotice("err", msg),
    onRerender: () => render(),
  };

  if (state.route.name === "overview") bindOverviewView(host);
  else if (state.route.name === "channels") bindChannelsView(host, state, cb);
  else if (state.route.name === "channel") bindChannelDetailView(host, state, state.route.id, cb);
  else if (state.route.name === "agents") bindAgentsView(host, state, cb);
  else if (state.route.name === "agent") bindAgentDetailView(host, state, state.route.id, cb);
  else bindLogsView(host, state, cb);
}

window.addEventListener("hashchange", () => {
  const prevRoute = state.route;
  state.route = parseHash(window.location.hash);
  if (state.route.name === "agent" && (prevRoute.name !== "agent" || prevRoute.id !== state.route.id)) {
    state.personaLoadedFor = null;
  }
  maybeLoadPersona();
  render();
});

window.setInterval(() => {
  if (document.hidden || state.wsConnected || state.authRequired) return;
  if (canLiveRerender()) void refreshAll();
}, 5000);

void refreshAll();
connectEventsWs();

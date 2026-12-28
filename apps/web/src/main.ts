import "./style.css";
import {
  eventsWsUrl,
  noemaApi,
  type AgentConfig,
  type ChannelConfig,
  type ChannelRuntimeState,
  type LogEntry,
  type NoemaEvent,
  type SessionView,
  type StatusSnapshot,
} from "./api";
import { bindChannelsPanel, renderChannelsPanel, type ChannelsPanelState } from "./panels/channels_panel";
import { bindAgentsPanel, renderAgentsPanel, type AgentsPanelState } from "./panels/agents_panel";
import {
  bindOpsPanel,
  renderDispatchAndSessionsPanel,
  renderLogsPanel,
  type OpsPanelState,
} from "./panels/ops_panel";
import { errorMessage, escapeHtml } from "./ui_helpers";

type TabId = "channels" | "agents" | "ops" | "logs";

const root = document.querySelector<HTMLDivElement>("#app")!;

let activeTab: TabId = "channels";
let statusData: StatusSnapshot | null = null;
let channelsData: ChannelConfig[] = [];
let agentsData: AgentConfig[] = [];
let sessionsData: SessionView[] = [];
let logsData: LogEntry[] = [];
let connError: string | null = null;
let banner: { kind: "ok" | "err"; text: string } | null = null;
let wsConnected = false;
let wsSocket: WebSocket | null = null;
let wsRetryMs = 1000;
let wsRetryTimer: number | null = null;

const channelsState: ChannelsPanelState = { editingId: null, showCreate: false };
const agentsState: AgentsPanelState = {
  showCreate: false,
  personaAgentId: null,
  personaPath: "",
  personaContent: "",
  personaLoading: false,
};
const opsState: OpsPanelState = {
  dispatchChannelId: "",
  dispatchChatId: "debug_chat",
  dispatchChatType: "private",
  dispatchMentioned: true,
  dispatchDeliver: false,
  dispatchInput: "",
  dispatchBusy: false,
  chatHistory: [],
  logLevel: "all",
  logAutoRefresh: true,
};

function setBanner(kind: "ok" | "err", text: string): void {
  banner = { kind, text };
  render();
}

async function refreshLogs(): Promise<void> {
  try {
    logsData = await noemaApi.logs(0, 200, opsState.logLevel);
    render();
  } catch (err) {
    setBanner("err", errorMessage(err));
  }
}

async function refreshAll(): Promise<void> {
  try {
    const [, status, channels, agents, sessions, logs] = await Promise.all([
      noemaApi.health(),
      noemaApi.status(),
      noemaApi.channels(),
      noemaApi.agents(),
      noemaApi.sessions(),
      noemaApi.logs(0, 200, opsState.logLevel),
    ]);
    statusData = status;
    channelsData = channels;
    agentsData = agents;
    sessionsData = sessions;
    logsData = logs;
    connError = null;
  } catch (err) {
    connError = errorMessage(err);
  }
  render();
}

function render(): void {
  const runtimeMap = new Map<string, ChannelRuntimeState>();
  for (const rt of statusData?.channel_states ?? []) {
    runtimeMap.set(rt.id, rt);
  }

  const healthBadge = connError
    ? `<span class="badge err">未连接后端</span>`
    : `<span class="badge ok">已连接 v${escapeHtml(statusData?.version ?? "0.1.0")}${wsConnected ? " · 实时" : " · 轮询"}</span>`;

  const tabs: Array<{ id: TabId; label: string }> = [
    { id: "channels", label: `通道 (${channelsData.length})` },
    { id: "agents", label: `Agent 与人设 (${agentsData.length})` },
    { id: "ops", label: `测试对话与会话 (${sessionsData.length})` },
    { id: "logs", label: `实时日志 (${logsData.length})` },
  ];

  let bodyHtml = "";
  if (activeTab === "channels") {
    bodyHtml = renderChannelsPanel(channelsData, runtimeMap, channelsState);
  } else if (activeTab === "agents") {
    bodyHtml = renderAgentsPanel(agentsData, channelsData, agentsState);
  } else if (activeTab === "ops") {
    bodyHtml = renderDispatchAndSessionsPanel(channelsData, sessionsData, opsState);
  } else {
    bodyHtml = renderLogsPanel(logsData, opsState);
  }

  root.innerHTML = `
    <main class="shell">
      <header class="topbar">
        <div>
          <h1 class="title">Noema 控制台</h1>
          <div class="muted">C++26 Named Modules · RESTful /api/v1 · 实时热重载控制面</div>
        </div>
        <div class="row-actions">
          ${healthBadge}
          <button id="refresh-btn" type="button" class="btn-ghost">刷新</button>
        </div>
      </header>

      ${connError ? `<div class="banner err"><strong>后端连接失败：</strong>${escapeHtml(connError)}</div>` : ""}
      ${banner ? `<div class="banner ${banner.kind}"><span>${escapeHtml(banner.text)}</span><button type="button" class="btn-ghost btn-sm" id="banner-close">×</button></div>` : ""}

      <section class="metrics">
        <div class="metric"><span class="muted">监听地址</span><strong class="mono">${escapeHtml(statusData ? `${statusData.listen_host}:${statusData.listen_port}` : "-")}</strong></div>
        <div class="metric"><span class="muted">在线 / 通道数</span><strong>${statusData?.connected_channels ?? 0} / ${statusData?.channel_count ?? 0}</strong></div>
        <div class="metric"><span class="muted">启用 Agent</span><strong>${statusData?.enabled_agents.length ?? 0} / ${statusData?.agent_count ?? 0}</strong></div>
        <div class="metric"><span class="muted">转发桥 / 会话</span><strong>${statusData?.forward_bridges ?? 0} / ${statusData?.active_sessions ?? 0}</strong></div>
      </section>

      <nav class="tabs">
        ${tabs
          .map(
            (t) => `<button type="button" class="tab ${activeTab === t.id ? "active" : ""}" data-tab="${t.id}">${escapeHtml(t.label)}</button>`
          )
          .join("")}
      </nav>

      <div id="panel-host">${bodyHtml}</div>
    </main>
  `;

  root.querySelector<HTMLButtonElement>("#refresh-btn")?.addEventListener("click", () => void refreshAll());
  root.querySelector<HTMLButtonElement>("#banner-close")?.addEventListener("click", () => {
    banner = null;
    render();
  });
  root.querySelectorAll<HTMLButtonElement>("[data-tab]").forEach((btn) => {
    btn.addEventListener("click", () => {
      activeTab = btn.dataset.tab as TabId;
      render();
    });
  });

  const host = root.querySelector<HTMLDivElement>("#panel-host")!;
  const onMutated = async (notice: string) => {
    banner = { kind: "ok", text: notice };
    await refreshAll();
  };
  const onError = (msg: string) => setBanner("err", msg);

  if (activeTab === "channels") {
    bindChannelsPanel(host, channelsState, { onMutated, onError, onRerender: render });
  } else if (activeTab === "agents") {
    bindAgentsPanel(host, agentsState, { onMutated, onError, onRerender: render });
  } else {
    bindOpsPanel(host, opsState, { onMutated, onRefreshLogs: refreshLogs, onError, onRerender: render });
  }
}

function canLiveRerender(): boolean {
  if (activeTab === "channels" && (channelsState.showCreate || channelsState.editingId)) return false;
  if (activeTab === "agents" && (agentsState.showCreate || agentsState.personaAgentId)) return false;
  if (activeTab === "ops") return false;
  return true;
}

function handleEvent(evt: NoemaEvent): void {
  if (evt.type === "hello" || evt.type === "status") {
    statusData = evt.data;
    connError = null;
    if (canLiveRerender()) render();
    return;
  }
  if (evt.type === "log") {
    if (opsState.logLevel !== "all" && evt.data.level !== opsState.logLevel) return;
    if (!opsState.logAutoRefresh) return;
    if (logsData.some((item) => item.seq === evt.data.seq)) return;
    logsData = [...logsData, evt.data].slice(-200);
    if (canLiveRerender()) render();
    return;
  }
  if (evt.type === "dispatch") {
    void noemaApi
      .sessions()
      .then((sessions) => {
        sessionsData = sessions;
        if (canLiveRerender()) render();
      })
      .catch(() => {});
  }
}

function connectEventsWs(): void {
  if (wsSocket && (wsSocket.readyState === WebSocket.OPEN || wsSocket.readyState === WebSocket.CONNECTING)) {
    return;
  }
  const socket = new WebSocket(eventsWsUrl());
  wsSocket = socket;

  socket.addEventListener("open", () => {
    wsConnected = true;
    wsRetryMs = 1000;
    connError = null;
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
    wsConnected = false;
    if (canLiveRerender()) render();
    if (wsRetryTimer !== null) window.clearTimeout(wsRetryTimer);
    const delay = wsRetryMs;
    wsRetryMs = Math.min(wsRetryMs * 2, 10000);
    wsRetryTimer = window.setTimeout(() => {
      wsRetryTimer = null;
      connectEventsWs();
    }, delay);
  });

  socket.addEventListener("error", () => {
    socket.close();
  });
}

window.setInterval(() => {
  if (document.hidden || wsConnected) return;
  if (activeTab === "logs" && opsState.logAutoRefresh) {
    void refreshLogs();
  } else if (activeTab === "channels" && !channelsState.showCreate && !channelsState.editingId) {
    void noemaApi
      .status()
      .then((s) => {
        statusData = s;
        connError = null;
        render();
      })
      .catch(() => {});
  }
}, 5000);

void refreshAll();
connectEventsWs();

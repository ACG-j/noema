import {
  agentCap,
  boundAgentsForChannel,
  channelDriverInfo,
  navigate,
  runtimeStateFor,
  type AppState,
} from "../store";
import { channelStatusPill, escapeHtml, externalLinkBtn } from "../ui";

export function renderOverviewView(state: AppState): string {
  const connected = state.status?.connected_channels ?? 0;
  const totalCh = state.channels.length;
  const enabledAg = state.agents.filter((a) => a.enabled).length;
  const sessions = state.status?.active_sessions ?? state.sessions.length;

  const flowCards = state.channels
    .map((ch) => {
      const rt = runtimeStateFor(state, ch.id);
      const drv = channelDriverInfo(state, ch.driver);
      const bound = boundAgentsForChannel(state, ch.id);
      const primary = bound.find((a) => a.enabled) ?? bound[0];
      const cap = primary ? agentCap(state, primary.kind) : undefined;

      const agentSide = primary
        ? `
          <div class="flow-node agent">
            <div class="node-kicker">${escapeHtml(cap?.label ?? primary.kind)}</div>
            <div class="node-title">${escapeHtml(primary.id)}</div>
            <div class="node-actions">
              <button type="button" class="btn btn-sm" data-open-agent="${escapeHtml(primary.id)}">打开管理</button>
              ${externalLinkBtn(primary.admin_url, "原厂面板")}
            </div>
          </div>`
        : `
          <div class="flow-node empty-node">
            <div class="node-kicker">未连接助手</div>
            <div class="muted">绑定一个 AI 助手后才会自动回复</div>
            <button type="button" class="btn btn-ghost btn-sm" data-go-agents="1">去绑定</button>
          </div>`;

      return `
        <article class="flow-card">
          <div class="flow-node">
            <div class="node-top">
              <span class="node-kicker">${escapeHtml(drv?.label ?? ch.driver)}</span>
              ${channelStatusPill(rt, ch.enabled)}
            </div>
            <div class="node-title">${escapeHtml(ch.id)}</div>
            <div class="node-actions">
              <button type="button" class="btn btn-ghost btn-sm" data-open-channel="${escapeHtml(ch.id)}">平台设置</button>
              ${externalLinkBtn(ch.admin_url, "原厂面板")}
            </div>
          </div>
          <div class="flow-arrow" aria-hidden="true">→</div>
          ${agentSide}
        </article>`;
    })
    .join("");

  const guide = connected === 0
    ? `
      <div class="callout info">
        <strong>快速上手</strong>
        <div class="steps">
          <span><b>1.</b> 在「消息平台」里确认平台已启用并填好连接地址</span>
          <span><b>2.</b> 点进对应「AI 助手」的管理页，检查绑定关系或直接「快速试聊」</span>
          <span><b>3.</b> 如果平台或助手自带管理后台（如 QQ WebUI / Miyu Web），卡片上可直接跳转</span>
        </div>
      </div>`
    : "";

  const agentCards = state.agents
    .map((a) => {
      const cap = agentCap(state, a.kind);
      return `
        <div class="mini-card">
          <div class="mini-head">
            <div>
              <strong>${escapeHtml(a.id)}</strong>
              <span class="muted"> · ${escapeHtml(cap?.label ?? a.kind)}</span>
            </div>
            <span class="pill ${a.enabled ? "ok" : "off"}"><i class="dot"></i>${a.enabled ? "启用" : "停用"}</span>
          </div>
          <p class="muted card-desc">${escapeHtml(cap?.description ?? "")}</p>
          <div class="row-actions">
            <button type="button" class="btn btn-sm" data-open-agent="${escapeHtml(a.id)}">打开管理</button>
            ${!cap?.is_relay ? `<button type="button" class="btn btn-ghost btn-sm" data-open-agent-chat="${escapeHtml(a.id)}">快速试聊</button>` : ""}
            ${externalLinkBtn(a.admin_url, "原厂面板")}
          </div>
        </div>`;
    })
    .join("");

  return `
    <section class="page-head">
      <div>
        <h1>总览</h1>
        <p class="muted">一眼看清消息从哪个平台进来、交给哪个助手处理。</p>
      </div>
      <div class="row-actions">
        <button type="button" class="btn btn-ghost" data-go-channels="1">管理平台</button>
        <button type="button" class="btn" data-go-agents="1">管理助手</button>
      </div>
    </section>

    <section class="stats-row">
      <div class="stat"><span class="muted">在线平台</span><strong>${connected}<small> / ${totalCh}</small></strong></div>
      <div class="stat"><span class="muted">启用中的助手</span><strong>${enabledAg}<small> / ${state.agents.length}</small></strong></div>
      <div class="stat"><span class="muted">活跃对话</span><strong>${sessions}</strong></div>
      <div class="stat"><span class="muted">实时推送</span><strong>${state.wsConnected ? "已连接" : "轮询中"}</strong></div>
    </section>

    ${guide}

    <section class="section">
      <div class="section-head"><h2>消息流转</h2></div>
      <div class="flow-list">${flowCards || `<div class="empty-card">还没有接入消息平台，先去「消息平台」添加一个吧。</div>`}</div>
    </section>

    <section class="section">
      <div class="section-head"><h2>我的 AI 助手</h2></div>
      <div class="grid-2">${agentCards || `<div class="empty-card">还没有添加 AI 助手，去「AI 助手」添加一个吧。</div>`}</div>
    </section>
  `;
}

export function bindOverviewView(root: HTMLElement): void {
  root.querySelectorAll<HTMLButtonElement>("[data-open-channel]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "channel", id: btn.dataset.openChannel! }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-agent]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openAgent!, sub: "settings" }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-agent-chat]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openAgentChat!, sub: "chat" }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-go-channels]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "channels" }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-go-agents]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agents" }));
  });
}

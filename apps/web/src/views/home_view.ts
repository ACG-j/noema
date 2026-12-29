import {
  bindingLabel,
  boundAgentsForChannel,
  channelDriverInfo,
  navigate,
  runtimeStateFor,
  type AppState,
} from "../store";
import { escapeHtml, formatUptime, ICONS, renderLogLines, statusDot } from "../ui";

export function renderHomeView(state: AppState): string {
  const stats = state.status?.stats ?? { received: 0, replied: 0, errors: 0, skipped: 0, started_at_ms: 0 };
  const activeSessions = state.status?.active_sessions ?? state.sessions.length;
  const defaultAgent = state.settings.default_agent_id;

  const backendSvcs = state.services.filter((s) => s.role === "channel" || s.has_backend);
  const nativeSvcs = state.services.filter((s) => s.role === "native_agent");

  const backendRows = backendSvcs
    .map((svc) => {
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const target = bindingLabel(state, svc);
      const targetCls = svc.bound_mode ? "tag accent" : "tag quiet";
      const portMeta = svc.backend_url ? svc.backend_url.replace(/^https?:\/\//, "") : svc.subos_name || svc.unit;
      return `
        <div class="flat-row clickable" data-go-service="${escapeHtml(svc.id)}">
          <div class="row-lead">
            <i class="dot ${dotCls}"></i>
            <div class="row-text">
              <span class="row-title ellipsis">${escapeHtml(svc.label)}</span>
              <span class="row-sub ellipsis">${escapeHtml(svc.subos_name || svc.id)}</span>
            </div>
          </div>
          <div class="actions">
            <span class="${targetCls}">→ ${escapeHtml(target)}</span>
            <span class="row-meta">${escapeHtml(portMeta)}</span>
            <span class="muted">${ICONS.chevron}</span>
          </div>
        </div>`;
    })
    .join("");

  const nativeRows = nativeSvcs
    .map((svc) => {
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const peerText = svc.peer_connected
        ? `${svc.peer_impl || ""}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`.trim()
        : svc.running
          ? "等待接入"
          : "已停止";
      return `
        <div class="flat-row clickable" data-go-services="1">
          <div class="row-lead">
            <i class="dot ${dotCls}"></i>
            <div class="row-text">
              <span class="row-title ellipsis">${escapeHtml(svc.label)}</span>
              <span class="row-sub ellipsis">${escapeHtml(peerText)}</span>
            </div>
          </div>
          <div class="actions">
            <span class="tag quiet">${svc.deploy_mode === "subos" ? "SubOS" : "本机"}</span>
            <span class="row-meta">${svc.running ? "运行中" : "已停止"}</span>
            <span class="muted">${ICONS.chevron}</span>
          </div>
        </div>`;
    })
    .join("");

  const connRows = state.channels
    .filter((ch) => ch.enabled)
    .map((ch) => {
      const rt = runtimeStateFor(state, ch.id);
      const drv = channelDriverInfo(state, ch.driver);
      const dot = statusDot(rt, ch.enabled);
      const bound = boundAgentsForChannel(state, ch.id);
      const handler = bound.find((a) => a.enabled) ?? bound[0];
      return `
        <div class="flat-row clickable" data-open-channel="${escapeHtml(ch.id)}">
          <div class="row-lead">
            <i class="dot ${dot.cls}"></i>
            <div class="row-text">
              <span class="row-title ellipsis">${escapeHtml(ch.id)}</span>
              <span class="row-sub ellipsis">${escapeHtml(drv?.label ?? ch.driver)}</span>
            </div>
          </div>
          <div class="actions">
            <span class="tag accent">→ ${escapeHtml(handler ? handler.id : defaultAgent || "未绑定")}</span>
            <span class="row-meta">${dot.text}${stats.started_at_ms ? ` · ${formatUptime(stats.started_at_ms)}` : ""}</span>
            <span class="muted">${ICONS.chevron}</span>
          </div>
        </div>`;
    })
    .join("");

  const recentLogs = state.logs.slice(-16).reverse();

  return `
    <header class="page-head">
      <div class="page-head-main"><h1>首页</h1></div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="home-open-setup">开箱配置</button>
        <button type="button" class="btn btn-sm" id="home-add-instance">添加实例</button>
      </div>
    </header>

    <section class="section">
      <div class="metric-bar">
        <div class="metric-cell">
          <div class="metric-label">协议端实例</div>
          <div class="metric-value">${backendSvcs.filter((s) => s.running).length} / ${backendSvcs.length}</div>
        </div>
        <div class="metric-cell">
          <div class="metric-label">桥接消息</div>
          <div class="metric-value">${stats.received}</div>
          <div class="metric-sub">回复 ${stats.replied}</div>
        </div>
        <div class="metric-cell">
          <div class="metric-label">报错</div>
          <div class="metric-value">${stats.errors}</div>
          ${stats.skipped > 0 ? `<div class="metric-sub">跳过 ${stats.skipped}</div>` : ""}
        </div>
        <div class="metric-cell">
          <div class="metric-label">会话</div>
          <div class="metric-value">${activeSessions}</div>
          ${defaultAgent ? `<div class="metric-sub">默认 ${escapeHtml(defaultAgent)}</div>` : ""}
        </div>
      </div>
    </section>

    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>协议端实例</h2><span>${backendSvcs.length}</span></div>
        <button type="button" class="btn-link" id="home-go-services">全部${ICONS.chevron}</button>
      </div>
      ${backendRows ? `<div class="flat-list">${backendRows}</div>` : `<div class="panel"><span class="muted">暂无实例</span></div>`}
    </section>

    ${nativeRows ? `
    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>原生助手</h2><span>${nativeSvcs.length}</span></div>
        <button type="button" class="btn-link" id="home-go-agents">助手${ICONS.chevron}</button>
      </div>
      <div class="flat-list">${nativeRows}</div>
    </section>` : ""}

    ${connRows ? `
    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>桥接通道</h2></div>
        <button type="button" class="btn-link" id="home-go-sessions">规则${ICONS.chevron}</button>
      </div>
      <div class="flat-list">${connRows}</div>
    </section>` : ""}

    <section class="section">
      <div class="section-head">
        <h2>日志</h2>
        <div class="actions">
          <div class="seg">
            <button type="button" class="${state.logMode === "activity" ? "active" : ""}" data-home-log-mode="activity">活动</button>
            <button type="button" class="${state.logMode === "raw" ? "active" : ""}" data-home-log-mode="raw">原始</button>
          </div>
          <button type="button" class="btn-link" id="home-go-logs">全部${ICONS.chevron}</button>
        </div>
      </div>
      <div class="log-feed">${renderLogLines(recentLogs, state.logMode)}</div>
    </section>
  `;
}

export function bindHomeView(root: HTMLElement, state: AppState, rerender: () => void, _openCreate: () => void): void {
  root.querySelector<HTMLButtonElement>("#home-add-instance")?.addEventListener("click", () => {
    state.showCreateService = true;
    navigate({ name: "services" });
  });
  root.querySelector<HTMLButtonElement>("#home-open-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#home-go-services")?.addEventListener("click", () => navigate({ name: "services" }));
  root.querySelector<HTMLButtonElement>("#home-go-agents")?.addEventListener("click", () => navigate({ name: "agents" }));
  root.querySelector<HTMLButtonElement>("#home-go-sessions")?.addEventListener("click", () => navigate({ name: "sessions" }));
  root.querySelector<HTMLButtonElement>("#home-go-logs")?.addEventListener("click", () => navigate({ name: "logs" }));
  root.querySelectorAll<HTMLElement>("[data-go-services]").forEach((el) => {
    el.addEventListener("click", () => navigate({ name: "services" }));
  });
  root.querySelectorAll<HTMLElement>("[data-go-service]").forEach((el) => {
    el.addEventListener("click", () => navigate({ name: "service", id: el.dataset.goService! }));
  });
  root.querySelectorAll<HTMLElement>("[data-open-channel]").forEach((el) => {
    el.addEventListener("click", () => navigate({ name: "channel", id: el.dataset.openChannel! }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-home-log-mode]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.logMode = btn.dataset.homeLogMode === "raw" ? "raw" : "activity";
      rerender();
    });
  });
}

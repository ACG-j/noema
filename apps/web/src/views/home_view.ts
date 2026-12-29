import {
  boundAgentsForChannel,
  channelDriverInfo,
  navigate,
  runtimeStateFor,
  type AppState,
} from "../store";
import { escapeHtml, externalLinkBtn, formatUptime, ICONS, renderLogLines, statusDot } from "../ui";

export function renderHomeView(state: AppState): string {
  const stats = state.status?.stats ?? { received: 0, replied: 0, errors: 0, skipped: 0, started_at_ms: 0 };
  const activeSessions = state.status?.active_sessions ?? state.sessions.length;
  const defaultAgent = state.settings.default_agent_id;

  const nativeSvc = state.services.find((s) => s.role === "native_agent" && s.running);
  const channelSvc = state.services.find((s) => s.role === "channel" && s.running);
  const bridgeBar =
    nativeSvc || channelSvc
      ? `
    <section class="section">
      <div class="bridge-line">
        <div class="bridge-flow">
          ${channelSvc ? `<span class="bridge-item"><i class="dot ok"></i>${escapeHtml(channelSvc.label)}</span>` : ""}
          ${channelSvc && nativeSvc ? `<span class="bridge-sep">↔</span>` : ""}
          ${nativeSvc ? `<span class="bridge-item"><i class="dot ${nativeSvc.peer_connected ? "ok" : "warn"}"></i>${escapeHtml(nativeSvc.label)}</span>` : ""}
          ${nativeSvc?.peer_id ? `<span class="bridge-id">${escapeHtml(nativeSvc.peer_id)}</span>` : ""}
        </div>
        <div class="actions">
          ${channelSvc?.has_backend ? `<button type="button" class="btn btn-sm" data-go-service="${escapeHtml(channelSvc.id)}">管理</button>` : ""}
          ${nativeSvc?.admin_url ? externalLinkBtn(nativeSvc.admin_url, "面板") : ""}
        </div>
      </div>
    </section>`
      : "";

  const svcRows = state.services
    .map((svc) => {
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const sub = svc.peer_connected
        ? `${svc.peer_impl || "已连接"}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
        : svc.subos_name || svc.unit || "";
      const targetId = svc.has_backend ? svc.id : "";
      return `
        <div class="flat-row clickable" data-go-service="${escapeHtml(targetId)}">
          <div class="row-lead">
            <i class="dot ${dotCls}"></i>
            <div class="row-text">
              <div class="row-title"><span class="ellipsis">${escapeHtml(svc.label)}</span></div>
              ${sub ? `<div class="row-sub">${escapeHtml(sub)}</div>` : ""}
            </div>
          </div>
          <div class="actions">
            <span class="row-meta">${svc.running ? "运行中" : "已停止"}</span>
            <span class="muted">${ICONS.chevron}</span>
          </div>
        </div>`;
    })
    .join("");

  const connRows = state.channels
    .map((ch) => {
      const rt = runtimeStateFor(state, ch.id);
      const drv = channelDriverInfo(state, ch.driver);
      const dot = statusDot(rt, ch.enabled);
      const bound = boundAgentsForChannel(state, ch.id);
      const handler = bound.find((a) => a.enabled) ?? bound[0];
      const sub = [drv?.label ?? ch.driver, handler ? handler.id : defaultAgent || ""].filter(Boolean).join(" · ");
      return `
        <div class="flat-row clickable" data-open-channel="${escapeHtml(ch.id)}">
          <div class="row-lead">
            <i class="dot ${dot.cls}"></i>
            <div class="row-text">
              <div class="row-title"><span class="ellipsis">${escapeHtml(ch.id)}</span></div>
              <div class="row-sub">${escapeHtml(sub)}</div>
            </div>
          </div>
          <div class="actions">
            <span class="row-meta">${dot.text}${ch.enabled && stats.started_at_ms ? ` · ${formatUptime(stats.started_at_ms)}` : ""}</span>
            <span class="muted">${ICONS.chevron}</span>
          </div>
        </div>`;
    })
    .join("");

  const recentLogs = state.logs.slice(-20).reverse();

  return `
    <header class="page-head">
      <h1>首页</h1>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="home-open-setup">开箱配置</button>
        <button type="button" class="btn btn-sm" id="home-new-conn">新建连接</button>
      </div>
    </header>

    ${state.setupProbe && !state.setupProbe.ready ? `
    <section class="section">
      <div class="bridge-line">
        <span class="dim">存在未就绪组件</span>
        <button type="button" class="btn btn-sm" id="home-banner-setup">去配置</button>
      </div>
    </section>` : ""}

    ${bridgeBar}

    <section class="section">
      <div class="metric-bar">
        <div class="metric-cell">
          <div class="metric-label">收到</div>
          <div class="metric-value">${stats.received}</div>
        </div>
        <div class="metric-cell">
          <div class="metric-label">回复</div>
          <div class="metric-value">${stats.replied}</div>
        </div>
        <div class="metric-cell">
          <div class="metric-label">报错</div>
          <div class="metric-value">${stats.errors}</div>
          ${stats.skipped > 0 ? `<div class="metric-sub">跳过 ${stats.skipped}</div>` : ""}
        </div>
        <div class="metric-cell">
          <div class="metric-label">会话</div>
          <div class="metric-value">${activeSessions}</div>
          ${defaultAgent ? `<div class="metric-sub">${escapeHtml(defaultAgent)}</div>` : ""}
        </div>
      </div>
    </section>

    ${state.services.length ? `
    <section class="section">
      <div class="section-head">
        <div class="section-title">
          <h2>托管服务</h2>
          <span>${state.services.filter((s) => s.running).length}/${state.services.length}</span>
        </div>
        <button type="button" class="btn-link" id="home-go-services">全部${ICONS.chevron}</button>
      </div>
      <div class="flat-list">${svcRows}</div>
    </section>` : ""}

    ${state.channels.length ? `
    <section class="section">
      <div class="section-head">
        <div class="section-title">
          <h2>连接</h2>
          <span>${state.channels.length}</span>
        </div>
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

export function bindHomeView(root: HTMLElement, state: AppState, rerender: () => void, openCreate: () => void): void {
  root.querySelector<HTMLButtonElement>("#home-new-conn")?.addEventListener("click", openCreate);
  root.querySelector<HTMLButtonElement>("#home-open-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#home-banner-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#home-go-services")?.addEventListener("click", () => navigate({ name: "services" }));
  root.querySelectorAll<HTMLElement>("[data-go-service]").forEach((el) => {
    el.addEventListener("click", (ev) => {
      ev.stopPropagation();
      const id = el.dataset.goService;
      if (id) navigate({ name: "service", id });
      else navigate({ name: "services" });
    });
  });
  root.querySelector<HTMLButtonElement>("#home-go-sessions")?.addEventListener("click", () => navigate({ name: "sessions" }));
  root.querySelector<HTMLButtonElement>("#home-go-logs")?.addEventListener("click", () => navigate({ name: "logs" }));
  root.querySelectorAll<HTMLElement>("[data-open-channel]").forEach((el) => {
    el.addEventListener("click", (ev) => {
      ev.stopPropagation();
      navigate({ name: "channel", id: el.dataset.openChannel! });
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-home-log-mode]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.logMode = btn.dataset.homeLogMode === "raw" ? "raw" : "activity";
      rerender();
    });
  });
}

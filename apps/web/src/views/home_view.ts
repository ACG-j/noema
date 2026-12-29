import {
  boundAgentsForChannel,
  channelDriverInfo,
  navigate,
  runtimeStateFor,
  type AppState,
} from "../store";
import { escapeHtml, formatUptime, GEAR_SVG, renderLogLines, statusDot } from "../ui";

export function renderHomeView(state: AppState): string {
  const onlineCount = state.status?.connected_channels ?? 0;
  const stats = state.status?.stats ?? { received: 0, replied: 0, errors: 0, skipped: 0, started_at_ms: 0 };
  const activeSessions = state.status?.active_sessions ?? state.sessions.length;
  const defaultAgent = state.settings.default_agent_id;

  const connCards = state.channels
    .map((ch) => {
      const rt = runtimeStateFor(state, ch.id);
      const drv = channelDriverInfo(state, ch.driver);
      const dot = statusDot(rt, ch.enabled);
      const bound = boundAgentsForChannel(state, ch.id);
      const handler = bound.find((a) => a.enabled) ?? bound[0];
      const badgeChar = (ch.id[0] ?? "N").toUpperCase();
      return `
        <div class="conn-card">
          <div class="conn-avatar">${escapeHtml(badgeChar)}<i class="dot ${dot.cls}"></i></div>
          <div class="conn-info">
            <div class="conn-name">${escapeHtml(ch.id)}</div>
            <div class="conn-sub">${escapeHtml(drv?.label ?? ch.driver)} · ${escapeHtml(handler ? `交给 ${handler.id}` : defaultAgent ? `默认 ${defaultAgent}` : "未选助手")}</div>
            <div class="conn-meta"><i class="dot ${dot.cls}"></i><span>${dot.text}${stats.started_at_ms ? ` · 运行 ${formatUptime(stats.started_at_ms)}` : ""}</span></div>
          </div>
          <button type="button" class="icon-btn" title="设置此连接" data-open-channel="${escapeHtml(ch.id)}">${GEAR_SVG}</button>
        </div>`;
    })
    .join("");

  const recentLogs = state.logs.slice(-40).reverse();
  const runningSvcCount = state.services.filter((s) => s.running).length;
  const svcCards = state.services
    .map((svc) => {
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const sub = svc.peer_connected
        ? `${svc.peer_impl || "已连接"}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
        : svc.subos_name
          ? `SubOS: ${svc.subos_name}`
          : svc.note || svc.unit || "";
      const badge = (svc.label[0] ?? "S").toUpperCase();
      return `
        <div class="conn-card">
          <div class="conn-avatar">${escapeHtml(badge)}<i class="dot ${dotCls}"></i></div>
          <div class="conn-info">
            <div class="conn-name">${escapeHtml(svc.label)}</div>
            <div class="conn-sub">${escapeHtml(sub)}</div>
            <div class="conn-meta"><i class="dot ${dotCls}"></i><span>${svc.running ? "运行中" : "已停止"}</span></div>
          </div>
          <button type="button" class="icon-btn" title="${svc.has_backend ? "登录与管理" : "管理服务"}" data-go-service="${svc.has_backend ? escapeHtml(svc.id) : ""}">${GEAR_SVG}</button>
        </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <h1>首页</h1>
      <button type="button" class="btn btn-ghost btn-sm" id="home-open-setup">开箱配置</button>
    </header>

    ${state.setupProbe && !state.setupProbe.ready ? `
    <section class="block">
      <div class="strip-card">
        <div class="strip-main">
          <strong>还有组件未就绪</strong>
          <span>打开「开箱配置」一键安装、配通 Miyu 和 DeepSuki</span>
        </div>
        <button type="button" class="btn btn-sm" id="home-banner-setup">去配置</button>
      </div>
    </section>` : ""}

    ${state.services.length ? `
    <section class="block">
      <div class="block-head">
        <div class="block-title">
          <h2>托管服务</h2>
          <span>${runningSvcCount} / ${state.services.length} 运行中</span>
        </div>
        <button type="button" class="btn-link" id="home-go-services">管理全部 ›</button>
      </div>
      <div class="conn-row">${svcCards}</div>
    </section>` : ""}

    <section class="block">
      <div class="block-head">
        <div class="block-title">
          <h2>连接</h2>
          <span>${onlineCount > 0 ? `${onlineCount} 个在线` : `${state.channels.length} 个连接`}</span>
        </div>
        <button type="button" class="btn btn-sm" id="home-new-conn">+ 新建连接</button>
      </div>
      ${state.channels.length
        ? `<div class="conn-row">${connCards}</div>`
        : `<div class="empty-box"><p>还没有接入聊天平台，点击右上角「+ 新建连接」开始。</p></div>`}
    </section>

    <section class="block">
      <div class="block-head">
        <div class="block-title"><h2>运行概况</h2></div>
        <button type="button" class="btn-link" id="home-go-settings">切换默认助手 ›</button>
      </div>
      <div class="stats-grid">
        <div class="stat-card">
          <div class="stat-label">收到</div>
          <div class="stat-value">${stats.received}</div>
          <div class="stat-sub">累计处理消息</div>
        </div>
        <div class="stat-card">
          <div class="stat-label">回复</div>
          <div class="stat-value">${stats.replied}</div>
          <div class="stat-sub">已发出答复</div>
        </div>
        <div class="stat-card">
          <div class="stat-label">报错</div>
          <div class="stat-value ${stats.errors > 0 ? "has-err" : ""}">${stats.errors}</div>
          <div class="stat-sub">跳过 ${stats.skipped} 条</div>
        </div>
        <div class="stat-card">
          <div class="stat-label">活跃会话</div>
          <div class="stat-value">${activeSessions}</div>
          <div class="stat-sub">默认：${escapeHtml(defaultAgent || "未设定")}</div>
        </div>
      </div>
    </section>

    <section class="block">
      <div class="strip-card">
        <div class="strip-main">
          <strong>会话设置</strong>
          <span>${state.channels.length} 个连接 · ${activeSessions} 个会话</span>
        </div>
        <button type="button" class="btn btn-ghost btn-sm" id="home-go-sessions">去设置</button>
      </div>
    </section>

    <section class="block">
      <div class="block-head">
        <h2>运行日志</h2>
        <div class="seg">
          <button type="button" class="${state.logMode === "activity" ? "active" : ""}" data-home-log-mode="activity">活动</button>
          <button type="button" class="${state.logMode === "raw" ? "active" : ""}" data-home-log-mode="raw">原始日志</button>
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
  root.querySelectorAll<HTMLButtonElement>("[data-go-service]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.goService;
      if (id) navigate({ name: "service", id });
      else navigate({ name: "services" });
    });
  });
  root.querySelector<HTMLButtonElement>("#home-go-sessions")?.addEventListener("click", () => navigate({ name: "sessions" }));
  root.querySelector<HTMLButtonElement>("#home-go-settings")?.addEventListener("click", () => navigate({ name: "settings" }));
  root.querySelectorAll<HTMLButtonElement>("[data-open-channel]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "channel", id: btn.dataset.openChannel! }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-home-log-mode]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.logMode = btn.dataset.homeLogMode === "raw" ? "raw" : "activity";
      rerender();
    });
  });
}

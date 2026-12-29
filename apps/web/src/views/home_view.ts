import {
  boundAgentsForChannel,
  channelDriverInfo,
  navigate,
  runtimeStateFor,
  type AppState,
} from "../store";
import { escapeHtml, externalLinkBtn, formatUptime, GEAR_SVG, ICONS, renderLogLines, statusDot } from "../ui";

export function renderHomeView(state: AppState): string {
  const onlineCount = state.status?.connected_channels ?? 0;
  const stats = state.status?.stats ?? { received: 0, replied: 0, errors: 0, skipped: 0, started_at_ms: 0 };
  const activeSessions = state.status?.active_sessions ?? state.sessions.length;
  const defaultAgent = state.settings.default_agent_id;

  const nativeSvc = state.services.find((s) => s.role === "native_agent" && s.running);
  const channelSvc = state.services.find((s) => s.role === "channel" && s.running);
  const bridgeHero =
    nativeSvc || channelSvc
      ? `
    <section class="block">
      <div class="bridge-card">
        <div class="bridge-left">
          <div class="bridge-flow">
            ${channelSvc ? `<span class="bridge-node"><i class="dot ok"></i>${escapeHtml(channelSvc.label)}</span>` : ""}
            ${channelSvc && nativeSvc ? `<span class="bridge-arrow">${ICONS.swap}</span>` : ""}
            ${nativeSvc ? `<span class="bridge-node"><i class="dot ${nativeSvc.peer_connected ? "ok" : "warn"}"></i>${escapeHtml(nativeSvc.label)}</span>` : ""}
          </div>
          ${nativeSvc?.peer_id ? `<div class="bridge-meta">已连账号 ${escapeHtml(nativeSvc.peer_id)}${nativeSvc.peer_version ? ` · ${escapeHtml(nativeSvc.peer_impl || "OneBot")} ${escapeHtml(nativeSvc.peer_version)}` : ""}</div>` : ""}
        </div>
        <div class="actions">
          ${channelSvc?.has_backend ? `<button type="button" class="btn btn-sm" data-go-service="${escapeHtml(channelSvc.id)}">登录与管理</button>` : ""}
          ${nativeSvc?.admin_url ? externalLinkBtn(nativeSvc.admin_url, "原厂面板") : ""}
        </div>
      </div>
    </section>`
      : "";

  const connCards = state.channels
    .map((ch) => {
      const rt = runtimeStateFor(state, ch.id);
      const drv = channelDriverInfo(state, ch.driver);
      const dot = statusDot(rt, ch.enabled);
      const bound = boundAgentsForChannel(state, ch.id);
      const handler = bound.find((a) => a.enabled) ?? bound[0];
      const badgeChar = (ch.id[0] ?? "N").toUpperCase();
      return `
        <div class="conn-card clickable" data-open-channel="${escapeHtml(ch.id)}">
          <div class="conn-avatar ${dot.cls === "ok" ? "is-ok" : ""}">${escapeHtml(badgeChar)}<i class="dot ${dot.cls}"></i></div>
          <div class="conn-info">
            <div class="conn-name">${escapeHtml(ch.id)}</div>
            <div class="conn-sub">${escapeHtml(drv?.label ?? ch.driver)} · ${escapeHtml(handler ? `交给 ${handler.id}` : defaultAgent ? `默认 ${defaultAgent}` : "未选助手")}</div>
            <div class="conn-meta"><i class="dot ${dot.cls}"></i><span>${dot.text}${ch.enabled && stats.started_at_ms ? ` · 运行 ${formatUptime(stats.started_at_ms)}` : ""}</span></div>
          </div>
          <button type="button" class="icon-btn" title="设置此连接" data-open-channel="${escapeHtml(ch.id)}">${GEAR_SVG}</button>
        </div>`;
    })
    .join("");

  const recentLogs = state.logs.slice(-30).reverse();
  const runningSvcCount = state.services.filter((s) => s.running).length;
  const svcCards = state.services
    .map((svc) => {
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const sub = svc.peer_connected
        ? `${svc.peer_impl || "已连接"}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
        : svc.subos_name
          ? `SubOS · ${svc.subos_name}`
          : svc.note || svc.unit || "";
      const badge = (svc.label[0] ?? "S").toUpperCase();
      const targetId = svc.has_backend ? svc.id : "";
      return `
        <div class="conn-card clickable" data-go-service="${escapeHtml(targetId)}">
          <div class="conn-avatar ${dotCls === "ok" ? "is-ok" : ""}">${escapeHtml(badge)}<i class="dot ${dotCls}"></i></div>
          <div class="conn-info">
            <div class="conn-name">${escapeHtml(svc.label)}</div>
            <div class="conn-sub">${escapeHtml(sub)}</div>
            <div class="conn-meta"><i class="dot ${dotCls}"></i><span>${svc.running ? "运行中" : "已停止"}${svc.has_backend ? " · 可扫码登录" : ""}</span></div>
          </div>
          <button type="button" class="icon-btn" title="${svc.has_backend ? "登录与管理" : "管理服务"}" data-go-service="${escapeHtml(targetId)}">${ICONS.chevron}</button>
        </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <div class="page-head-main">
        <h1>首页</h1>
        <p class="muted">当前链路、托管服务与实时动态一览。</p>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="home-open-setup">开箱配置</button>
        <button type="button" class="btn btn-sm" id="home-new-conn">+ 新建连接</button>
      </div>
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

    ${bridgeHero}

    ${state.services.length ? `
    <section class="block">
      <div class="block-head">
        <div class="block-title">
          <h2>托管服务</h2>
          <span>${runningSvcCount} / ${state.services.length} 运行中</span>
        </div>
        <button type="button" class="btn-link" id="home-go-services">管理全部${ICONS.chevron}</button>
      </div>
      <div class="conn-row">${svcCards}</div>
    </section>` : ""}

    ${state.channels.length ? `
    <section class="block">
      <div class="block-head">
        <div class="block-title">
          <h2>Noema 桥接连接</h2>
          <span>${onlineCount > 0 ? `${onlineCount} 个在线` : `${state.channels.length} 个配置`}</span>
        </div>
        <button type="button" class="btn-link" id="home-go-sessions">会话规则${ICONS.chevron}</button>
      </div>
      <div class="conn-row">${connCards}</div>
    </section>` : ""}

    <section class="block">
      <div class="block-head">
        <div class="block-title"><h2>桥接统计</h2></div>
        <button type="button" class="btn-link" id="home-go-settings">切换默认助手${ICONS.chevron}</button>
      </div>
      <div class="stats-grid">
        <div class="stat-card">
          <div class="stat-label">收到</div>
          <div class="stat-value">${stats.received}</div>
          <div class="stat-sub">累计消息</div>
        </div>
        <div class="stat-card">
          <div class="stat-label">回复</div>
          <div class="stat-value">${stats.replied}</div>
          <div class="stat-sub">已发出</div>
        </div>
        <div class="stat-card">
          <div class="stat-label">报错</div>
          <div class="stat-value ${stats.errors > 0 ? "has-err" : ""}">${stats.errors}</div>
          <div class="stat-sub">跳过 ${stats.skipped} 条</div>
        </div>
        <div class="stat-card">
          <div class="stat-label">活跃会话</div>
          <div class="stat-value">${activeSessions}</div>
          <div class="stat-sub">默认 ${escapeHtml(defaultAgent || "未设定")}</div>
        </div>
      </div>
    </section>

    <section class="block card">
      <div class="block-head">
        <h2>运行日志</h2>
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
  root.querySelector<HTMLButtonElement>("#home-go-settings")?.addEventListener("click", () => navigate({ name: "settings" }));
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

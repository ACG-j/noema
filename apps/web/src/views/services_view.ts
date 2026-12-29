import { noemaApi, type ManagedServiceState } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, ICONS } from "../ui";
import type { ViewCb } from "./sessions_view";

function roleLabel(role: string): string {
  if (role === "channel") return "协议端";
  if (role === "native_agent") return "原生助手";
  if (role === "agent") return "Agent 接入";
  if (role === "sandbox") return "沙箱";
  return "服务";
}

function renderServiceCard(svc: ManagedServiceState, busyId: string | null): string {
  const busy = busyId === svc.id;
  const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
  const statusLabel = svc.error ? "异常" : svc.running ? "运行中" : "已停止";
  const peerLine = svc.peer_connected
    ? `${svc.peer_impl || "客户端"}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
    : svc.subos_name
      ? `SubOS · ${svc.subos_name}`
      : svc.unit || svc.note || "";

  return `
    <div class="agent-card">
      <div class="agent-top">
        <div class="agent-title">
          <i class="dot ${dotCls}"></i>
          <span class="ellipsis">${escapeHtml(svc.label)}</span>
          <span class="tag">${roleLabel(svc.role)}</span>
        </div>
        ${svc.admin_url ? externalLinkBtn(svc.admin_url, "面板") : ""}
      </div>
      <div class="muted ellipsis">${statusLabel}${peerLine ? ` · ${escapeHtml(peerLine)}` : ""}</div>
      ${svc.error ? `<div class="muted" style="color:var(--err)">${escapeHtml(svc.error)}</div>` : ""}
      <div class="actions">
        ${svc.has_backend ? `<button type="button" class="btn btn-sm" data-svc-open="${escapeHtml(svc.id)}">登录与管理</button>` : ""}
        ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-svc-action="start" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>${busy ? "处理中..." : "启动"}</button>` : ""}
        ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-svc-action="restart" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>${busy ? "处理中..." : "重启"}</button>` : ""}
        ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-svc-action="stop" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>停止</button>` : ""}
        <button type="button" class="btn btn-ghost btn-sm" data-svc-logs="${escapeHtml(svc.id)}" data-svc-label="${escapeHtml(svc.label)}">日志</button>
      </div>
    </div>`;
}

export function renderServicesView(state: AppState): string {
  const runningSubos = new Map(state.subosSessions.map((s) => [s.instance, s]));
  const subosCards = state.subosEntries
    .map((entry) => {
      const sess = runningSubos.get(entry.name);
      const linked = state.services.find((s) => s.subos_name === entry.name);
      const busy = state.serviceBusyId === `subos:${entry.name}`;
      return `
        <div class="agent-card">
          <div class="agent-top">
            <div class="agent-title">
              <i class="dot ${sess ? "ok" : "off"}"></i>
              <span class="ellipsis">${escapeHtml(entry.name)}</span>
              ${linked ? `<span class="tag primary">${escapeHtml(linked.label)}</span>` : ""}
            </div>
            <span class="tag ${sess ? "ok" : ""}">${sess ? escapeHtml(sess.backend) : "离线"}</span>
          </div>
          <div class="muted tnum">${sess ? `运行中 · PID ${sess.sandbox_pid}` : `未运行 · ${entry.packages} 个包 / ${entry.commands} 个命令`}</div>
          <div class="actions">
            <button type="button" class="btn btn-ghost btn-sm" data-subos-logs="${escapeHtml(entry.name)}">审计日志</button>
            ${sess ? `<button type="button" class="btn ${linked ? "btn-ghost" : "btn-danger"} btn-sm" data-subos-stop="${escapeHtml(entry.name)}" ${busy ? "disabled" : ""}>${busy ? "停止中..." : "停止会话"}</button>` : ""}
          </div>
        </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <div class="page-head-main">
        <h1>服务与环境</h1>
        <p class="muted">统一启停、查看状态与日志：覆盖协议端、原生助手与本机 SubOS。</p>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="services-refresh">${ICONS.refresh}<span>刷新</span></button>
      </div>
    </header>

    <section class="block">
      <div class="block-head">
        <div class="block-title">
          <h2>托管服务</h2>
          <span>${state.services.filter((s) => s.running).length} / ${state.services.length} 运行中</span>
        </div>
      </div>
      ${state.services.length
        ? `<div class="grid-2">${state.services.map((s) => renderServiceCard(s, state.serviceBusyId)).join("")}</div>`
        : `<div class="empty-box"><p>还没有在配置里登记 <code>services</code> 托管项。</p></div>`}
    </section>

    <section class="block">
      <div class="block-head">
        <div class="block-title">
          <h2>SubOS 隔离环境</h2>
          <span>${state.subosSessions.length} 个运行中</span>
        </div>
      </div>
      ${state.subosEntries.length
        ? `<div class="grid-2">${subosCards}</div>`
        : `<div class="empty-box"><p>未检测到可用的 xlings SubOS。</p></div>`}
    </section>

    ${state.serviceLogTitle ? `
      <section class="block card" id="svc-log-panel">
        <div class="block-head">
          <div class="block-title">
            <h2>${escapeHtml(state.serviceLogTitle)}</h2>
            <span class="mono ellipsis">${escapeHtml(state.serviceLogSource)}</span>
          </div>
          <button type="button" class="btn-link" id="svc-log-close">关闭</button>
        </div>
        <pre class="log-pre">${escapeHtml(state.serviceLogContent || "（暂无日志）")}</pre>
      </section>` : ""}
  `;
}

export function bindServicesView(root: HTMLElement, state: AppState, cb: ViewCb): void {
  const scrollToLog = () => {
    window.requestAnimationFrame(() => {
      root.querySelector("#svc-log-panel")?.scrollIntoView({ behavior: "smooth", block: "nearest" });
    });
  };

  root.querySelector<HTMLButtonElement>("#services-refresh")?.addEventListener("click", () => {
    void cb.onMutated("状态已刷新");
  });

  root.querySelectorAll<HTMLButtonElement>("[data-svc-open]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "service", id: btn.dataset.svcOpen! }));
  });

  root.querySelectorAll<HTMLButtonElement>("[data-svc-action]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.svcId!;
      const action = btn.dataset.svcAction as "start" | "stop" | "restart";
      const label = action === "start" ? "启动" : action === "stop" ? "停止" : "重启";
      state.serviceBusyId = id;
      cb.onRerender();
      void noemaApi
        .serviceAction(id, action)
        .then(() => {
          state.serviceBusyId = null;
          return cb.onMutated(`${id} 已${label}`);
        })
        .catch((err) => {
          state.serviceBusyId = null;
          cb.onRerender();
          cb.onError(errorMessage(err));
        });
    });
  });

  root.querySelectorAll<HTMLButtonElement>("[data-svc-logs]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.svcLogs!;
      const label = btn.dataset.svcLabel ?? id;
      void noemaApi
        .serviceLogs(id, 100)
        .then((res) => {
          state.serviceLogTitle = `${label} 日志`;
          state.serviceLogSource = res.source;
          state.serviceLogContent = res.content;
          cb.onRerender();
          scrollToLog();
        })
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  root.querySelectorAll<HTMLButtonElement>("[data-subos-stop]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const name = btn.dataset.subosStop!;
      state.serviceBusyId = `subos:${name}`;
      cb.onRerender();
      void noemaApi
        .subosStop(name)
        .then(() => {
          state.serviceBusyId = null;
          return cb.onMutated(`已停止 ${name}`);
        })
        .catch((err) => {
          state.serviceBusyId = null;
          cb.onRerender();
          cb.onError(errorMessage(err));
        });
    });
  });

  root.querySelectorAll<HTMLButtonElement>("[data-subos-logs]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const name = btn.dataset.subosLogs!;
      void noemaApi
        .subosLogs(name, 80)
        .then((res) => {
          state.serviceLogTitle = `${name} 审计日志`;
          state.serviceLogSource = res.source;
          state.serviceLogContent = res.content;
          cb.onRerender();
          scrollToLog();
        })
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  root.querySelector<HTMLButtonElement>("#svc-log-close")?.addEventListener("click", () => {
    state.serviceLogTitle = "";
    state.serviceLogSource = "";
    state.serviceLogContent = "";
    cb.onRerender();
  });
}

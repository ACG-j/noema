import { noemaApi, type ManagedServiceState } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, ICONS } from "../ui";
import type { ViewCb } from "./sessions_view";

function roleLabel(role: string): string {
  if (role === "channel") return "协议端";
  if (role === "native_agent") return "原生助手";
  if (role === "agent") return "Agent";
  if (role === "sandbox") return "沙箱";
  return "";
}

function renderServiceRow(svc: ManagedServiceState, busyId: string | null): string {
  const busy = busyId === svc.id;
  const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
  const sub = svc.peer_connected
    ? `${svc.peer_impl || "已连接"}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
    : svc.subos_name || svc.unit || "";
  const role = roleLabel(svc.role);

  return `
    <div class="flat-row">
      <div class="row-lead">
        <i class="dot ${dotCls}"></i>
        <div class="row-text">
          <div class="row-title">
            <span class="ellipsis">${escapeHtml(svc.label)}</span>
            ${role ? `<span class="tag">${role}</span>` : ""}
          </div>
          ${svc.error ? `<div class="row-sub" style="color:var(--err)">${escapeHtml(svc.error)}</div>` : sub ? `<div class="row-sub">${escapeHtml(sub)}</div>` : ""}
        </div>
      </div>
      <div class="actions">
        ${svc.has_backend ? `<button type="button" class="btn btn-sm" data-svc-open="${escapeHtml(svc.id)}">管理</button>` : ""}
        ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-svc-action="start" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>${busy ? "…" : "启动"}</button>` : ""}
        ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-svc-action="restart" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>${busy ? "…" : "重启"}</button>` : ""}
        ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-svc-action="stop" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>停止</button>` : ""}
        <button type="button" class="btn btn-ghost btn-sm" data-svc-logs="${escapeHtml(svc.id)}" data-svc-label="${escapeHtml(svc.label)}">日志</button>
        ${svc.admin_url ? externalLinkBtn(svc.admin_url, "面板") : ""}
      </div>
    </div>`;
}

export function renderServicesView(state: AppState): string {
  const runningSubos = new Map(state.subosSessions.map((s) => [s.instance, s]));
  const subosRows = state.subosEntries
    .map((entry) => {
      const sess = runningSubos.get(entry.name);
      const linked = state.services.find((s) => s.subos_name === entry.name);
      const busy = state.serviceBusyId === `subos:${entry.name}`;
      return `
        <div class="flat-row">
          <div class="row-lead">
            <i class="dot ${sess ? "ok" : "off"}"></i>
            <div class="row-text">
              <div class="row-title">
                <span class="ellipsis">${escapeHtml(entry.name)}</span>
                ${linked ? `<span class="tag">${escapeHtml(linked.label)}</span>` : ""}
              </div>
              <div class="row-sub tnum">${sess ? `${escapeHtml(sess.backend)} · PID ${sess.sandbox_pid}` : `${entry.packages} 包 / ${entry.commands} 命令`}</div>
            </div>
          </div>
          <div class="actions">
            <button type="button" class="btn btn-ghost btn-sm" data-subos-logs="${escapeHtml(entry.name)}">审计日志</button>
            ${sess ? `<button type="button" class="btn btn-danger btn-sm" data-subos-stop="${escapeHtml(entry.name)}" ${busy ? "disabled" : ""}>${busy ? "…" : "停止"}</button>` : ""}
          </div>
        </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <h1>服务与环境</h1>
      <button type="button" class="btn btn-ghost btn-sm" id="services-refresh">${ICONS.refresh}<span>刷新</span></button>
    </header>

    <section class="section">
      <div class="section-head">
        <div class="section-title">
          <h2>托管服务</h2>
          <span>${state.services.filter((s) => s.running).length}/${state.services.length}</span>
        </div>
      </div>
      ${state.services.length
        ? `<div class="flat-list">${state.services.map((s) => renderServiceRow(s, state.serviceBusyId)).join("")}</div>`
        : `<div class="empty">无</div>`}
    </section>

    <section class="section">
      <div class="section-head">
        <div class="section-title">
          <h2>SubOS</h2>
          <span>${state.subosSessions.length} 运行中</span>
        </div>
      </div>
      ${state.subosEntries.length
        ? `<div class="flat-list">${subosRows}</div>`
        : `<div class="empty">未检测到 xlings</div>`}
    </section>

    ${state.serviceLogTitle ? `
      <section class="section" id="svc-log-panel">
        <div class="section-head">
          <div class="section-title">
            <h2>${escapeHtml(state.serviceLogTitle)}</h2>
            <span class="mono ellipsis">${escapeHtml(state.serviceLogSource)}</span>
          </div>
          <button type="button" class="btn-link" id="svc-log-close">关闭</button>
        </div>
        <pre class="log-pre">${escapeHtml(state.serviceLogContent || "暂无")}</pre>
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
    void cb.onMutated("已刷新");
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
          state.serviceLogTitle = `${name} 审计`;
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

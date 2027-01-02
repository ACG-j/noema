import { noemaApi, type ManagedServiceState, type VersionUpdateResult } from "../api";
import { bindingLabel, navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, ICONS, servicePanelBtn } from "../ui";
import type { ViewCb } from "./sessions_view";

function renderBindingOptions(state: AppState): string {
  const nativeOpts = state.services
    .filter((s) => s.role === "native_agent")
    .map((s) => `<option value="native:${escapeHtml(s.id)}">原生 · ${escapeHtml(s.label)}</option>`);
  const agentOpts = state.agents.map(
    (a) => `<option value="channel:${escapeHtml(a.id)}">桥接 · ${escapeHtml(a.id)}</option>`
  );
  return [`<option value="none">暂不绑定</option>`, ...nativeOpts, ...agentOpts].join("");
}

function renderServiceRow(state: AppState, svc: ManagedServiceState, busyId: string | null): string {
  const busy = busyId === svc.id;
  const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
  const sub = svc.peer_connected
    ? `${svc.peer_impl || "已连接"}${svc.peer_version ? ` ${svc.peer_version}` : ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
    : svc.subos_name || svc.unit || svc.id;
  const isBackend = svc.role === "channel" || svc.has_backend;
  const bindText = isBackend ? bindingLabel(state, svc) : "";

  const canManage = svc.has_backend || (svc.role === "channel" && svc.has_config_file);
  return `
    <div class="flat-row ${canManage ? "clickable" : ""}" ${canManage ? `data-svc-row="${escapeHtml(svc.id)}"` : ""}>
      <div class="row-lead">
        <i class="dot ${dotCls}"></i>
        <div class="row-text col">
          <div class="row-title">
            <span class="ellipsis">${escapeHtml(svc.label)}</span>
            ${isBackend ? `<span class="${svc.bound_mode ? "tag accent" : "tag quiet"}">→ ${escapeHtml(bindText)}</span>` : ""}
          </div>
          <span class="row-sub ellipsis" ${svc.error ? `style="color:var(--err)"` : ""}>${escapeHtml(svc.error || sub)}</span>
        </div>
      </div>
      <div class="actions">
        ${canManage ? `<button type="button" class="btn btn-ghost btn-sm" data-svc-open="${escapeHtml(svc.id)}">${svc.has_backend ? "管理" : "扫码/管理"}</button>` : ""}
        ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-ghost btn-sm" data-svc-action="start" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>${busy ? `<span class="spin"></span>` : "启动"}</button>` : ""}
        ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-svc-action="restart" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>${busy ? `<span class="spin"></span>` : "重启"}</button>` : ""}
        ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-svc-action="stop" data-svc-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>停止</button>` : ""}
        <button type="button" class="btn btn-ghost btn-sm" data-svc-logs="${escapeHtml(svc.id)}" data-svc-label="${escapeHtml(svc.label)}">日志</button>
        ${svc.admin_url || svc.role === "native_agent" ? servicePanelBtn(svc, "面板") : ""}
      </div>
    </div>`;
}

export function renderServicesView(state: AppState): string {
  const backendSvcs = state.services.filter((s) => s.role === "channel" || s.has_backend);
  const otherSvcs = state.services.filter((s) => s.role !== "channel" && !s.has_backend);

  const createPanel = state.showCreateService
    ? `
      <section class="section">
        <form id="svc-create-form" class="panel form-stack">
          <div class="section-head" style="margin-bottom:0">
            <h2>添加 OneBot 实例</h2>
            <button type="button" class="btn-link" id="svc-create-cancel">取消</button>
          </div>
          <div class="fields-2">
            <label><span>ID</span><input name="id" required placeholder="qq_alt" pattern="[A-Za-z0-9][A-Za-z0-9_-]*" /></label>
            <label><span>名称</span><input name="label" placeholder="QQ 小号" /></label>
            <label>
              <span>方式</span>
              <select name="mode" id="svc-create-mode">
                <option value="deploy">新建隔离 SubOS（复用本机 DeepSuki）</option>
                <option value="attach">纳管已有 WebUI 地址</option>
              </select>
            </label>
            <label>
              <span>初始绑定</span>
              <select name="bind">${renderBindingOptions(state)}</select>
            </label>
          </div>
          <div class="fields-2" id="svc-deploy-fields">
            <label><span>WebUI 端口</span><input name="webui_port" type="number" min="0" max="65535" value="0" /><span class="field-hint">填 0 自动分配空闲本机端口</span></label>
            <label><span>反向 WS 端口（原生模式）</span><input name="bind_port" type="number" min="0" max="65535" value="8301" /><span class="field-hint">默认对齐 Miyu IM 的 8301</span></label>
          </div>
          <div class="fields-2" id="svc-attach-fields" style="display:none">
            <label><span>WebUI 地址</span><input name="backend_url" placeholder="http://127.0.0.1:6100" /></label>
            <label><span>OneBot WS 地址</span><input name="endpoint_url" placeholder="ws://127.0.0.1:5702" /></label>
            <label><span>env 文件路径（可选）</span><input name="backend_env_file" placeholder="~/.local/state/noema/subos/qq_alt/env" /><span class="field-hint">留空则无需密码代理或手动登录</span></label>
            <label><span>config.json 路径（可选）</span><input name="backend_config_file" placeholder=".../qqnt/data/config.json" /><span class="field-hint">填写后可自动同步助手绑定</span></label>
          </div>
          <div class="form-foot">
            <label class="check" style="margin-right:auto"><input type="checkbox" name="start_now" /> 创建后启动</label>
            <button type="submit" class="btn btn-sm">创建</button>
          </div>
        </form>
      </section>`
    : "";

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
              <span class="row-title ellipsis">${escapeHtml(entry.name)}</span>
              ${linked ? `<span class="tag quiet">${escapeHtml(linked.label)}</span>` : ""}
              <span class="row-sub tnum">${sess ? `${escapeHtml(sess.backend)} · PID ${sess.sandbox_pid}` : `${entry.packages} 包 / ${entry.commands} 命令`}</span>
            </div>
          </div>
          <div class="actions">
            <button type="button" class="btn btn-ghost btn-sm" data-subos-logs="${escapeHtml(entry.name)}">审计</button>
            ${sess ? `<button type="button" class="btn btn-danger btn-sm" data-subos-stop="${escapeHtml(entry.name)}" ${busy ? "disabled" : ""}>${busy ? "…" : "停止"}</button>` : ""}
          </div>
        </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <div class="page-head-main"><h1>服务与环境</h1></div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="services-refresh">${ICONS.refresh}<span>刷新</span></button>
        <button type="button" class="btn btn-sm" id="services-add-btn">${state.showCreateService ? "收起" : "添加实例"}</button>
      </div>
    </header>

    ${createPanel}

    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>协议端实例</h2><span>${backendSvcs.filter((s) => s.running).length}/${backendSvcs.length}</span></div>
      </div>
      ${backendSvcs.length
        ? `<div class="flat-list">${backendSvcs.map((s) => renderServiceRow(state, s, state.serviceBusyId)).join("")}</div>`
        : `<div class="panel"><span class="muted">无</span></div>`}
    </section>

    ${otherSvcs.length ? `
    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>原生助手与服务</h2><span>${otherSvcs.filter((s) => s.running).length}/${otherSvcs.length}</span></div>
      </div>
      <div class="flat-list">${otherSvcs.map((s) => renderServiceRow(state, s, state.serviceBusyId)).join("")}</div>
    </section>` : ""}

    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>版本管理</h2><span>${state.versions.filter((v) => v.update_available).length ? `${state.versions.filter((v) => v.update_available).length} 可更新` : "组件"}</span></div>
        <button type="button" class="btn btn-ghost btn-sm" id="versions-check-btn" ${state.versionsLoading ? "disabled" : ""}>${ICONS.refresh}<span>${state.versionsLoading ? "检查中…" : "检查更新"}</span></button>
      </div>
      ${state.versions.length
        ? `<div class="flat-list">${state.versions.map((v) => {
            const busy = state.versionBusyId === v.id;
            const dotCls = v.error ? "err" : v.update_available ? "warn" : v.installed ? "ok" : "off";
            const parts: string[] = [];
            parts.push(v.current_version ? `当前 ${v.current_version}` : (v.installed ? "已安装" : "未安装"));
            if (v.plugin_version) parts.push(v.plugin_version);
            if (v.latest_version) parts.push(`最新 ${v.latest_version}`);
            if (v.source) parts.push(v.source);
            const sub = [parts.join(" · "), v.update_hint, v.error].filter(Boolean).join(" — ");
            return `
              <div class="flat-row">
                <div class="row-lead">
                  <i class="dot ${dotCls}"></i>
                  <div class="row-text col">
                    <div class="row-title">
                      <span class="ellipsis">${escapeHtml(v.label)}</span>
                      ${v.update_available ? `<span class="tag accent">可更新</span>` : ""}
                    </div>
                    <span class="row-sub tnum ellipsis" ${v.error ? `style="color:var(--err)"` : ""}>${escapeHtml(busy ? "正在下载并执行更新，完成后自动重启相关服务…" : sub)}</span>
                  </div>
                </div>
                <div class="actions">
                  ${v.can_auto_update && (v.update_available || !v.installed)
                    ? `<button type="button" class="btn btn-sm" data-version-update="${escapeHtml(v.id)}" ${busy ? "disabled" : ""}>${busy ? `<span class="spin"></span><span>更新中…</span>` : (v.installed ? "更新" : "安装")}</button>`
                    : ""}
                  ${v.id === "miyu" && v.installed && v.can_auto_update
                    ? `<button type="button" class="btn btn-ghost btn-sm" data-version-update="miyu" data-upgrade-core="0" data-upgrade-plugins="1" ${busy ? "disabled" : ""}>更新插件</button>`
                    : ""}
                  ${v.release_notes ? `<button type="button" class="btn btn-ghost btn-sm" data-version-notes="${escapeHtml(v.id)}">${state.versionNotesOpenId === v.id ? "收起日志" : "更新日志"}</button>` : ""}
                  ${v.release_url ? externalLinkBtn(v.release_url, "发布页") : ""}
                </div>
              </div>`;
          }).join("")}</div>
          ${(() => {
            const opened = state.versions.find((v) => v.id === state.versionNotesOpenId && v.release_notes);
            if (!opened) return "";
            return `
              <div class="panel" style="margin-top:10px">
                <div class="section-head" style="margin-bottom:6px">
                  <div class="section-title"><h2>${escapeHtml(opened.label)} ${escapeHtml(opened.latest_version ? `v${opened.latest_version}` : "")} 更新日志</h2></div>
                  <button type="button" class="btn-link" id="version-notes-close">收起</button>
                </div>
                <pre class="log-pre" style="margin:0;max-height:260px">${escapeHtml(opened.release_notes)}</pre>
              </div>`;
          })()}`
        : `<div class="panel"><span class="muted">${state.versionsLoading ? "正在检测版本…" : "点击右上角检查更新"}</span></div>`}
    </section>

    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>SubOS</h2><span>${state.subosSessions.length} 运行中</span></div>
      </div>
      ${state.subosEntries.length
        ? `<div class="flat-list">${subosRows}</div>`
        : `<div class="panel"><span class="muted">未检测到 xlings</span></div>`}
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

export function bindServicesView(
  root: HTMLElement,
  state: AppState,
  cb: ViewCb,
  onCheckVersions?: (refresh: boolean) => void,
  onAfterServiceAction?: (id: string, action: "start" | "stop" | "restart") => void,
): void {
  const scrollToLog = () => {
    window.requestAnimationFrame(() => {
      root.querySelector("#svc-log-panel")?.scrollIntoView({ behavior: "smooth", block: "nearest" });
    });
  };

  root.querySelector<HTMLButtonElement>("#versions-check-btn")?.addEventListener("click", () => {
    if (onCheckVersions) onCheckVersions(true);
  });
  root.querySelectorAll<HTMLButtonElement>("[data-version-notes]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.versionNotes!;
      state.versionNotesOpenId = state.versionNotesOpenId === id ? null : id;
      cb.onRerender();
    });
  });
  root.querySelector<HTMLButtonElement>("#version-notes-close")?.addEventListener("click", () => {
    state.versionNotesOpenId = null;
    cb.onRerender();
  });
  const formatVersionNotice = (res: VersionUpdateResult): string => {
    if (!res.steps?.length) {
      const base = res.after_version
        ? `${res.id} 已更新: ${res.before_version || "-"} -> ${res.after_version}`
        : `${res.id} 更新完成`;
      return res.restart_detail ? `${base}（${res.restart_detail}）` : base;
    }
    const core = res.steps.find((s) => s.step === "core");
    const plugins = res.steps.find((s) => s.step === "plugins");
    const parts: string[] = [];
    if (core?.status === "ok") parts.push(res.after_version ? `已更新: ${res.before_version || "-"} -> ${res.after_version}` : "已更新");
    else if (core?.status === "unchanged") parts.push(core.detail || (res.after_version ? `已是最新版本 ${res.after_version}` : "未能确认更新后版本"));
    if (plugins?.status === "ok") parts.push("插件已更新");
    else if (plugins?.status === "unchanged") parts.push("插件无可用更新");
    const base = parts.length ? `${res.id} ${parts.join("，")}` : `${res.id} 操作完成`;
    return res.restart_detail ? `${base}（${res.restart_detail}）` : base;
  };
  root.querySelectorAll<HTMLButtonElement>("[data-version-update]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.versionUpdate!;
      const upgradeCore = btn.dataset.upgradeCore !== "0";
      const upgradePlugins = btn.dataset.upgradePlugins === "1";
      state.versionBusyId = id;
      cb.onRerender();
      void noemaApi
        .updateVersion(id, { refresh_index: true, upgrade_core: upgradeCore, upgrade_plugins: upgradePlugins, restart_after_update: true })
        .then((res) => {
          state.versionBusyId = null;
          if (onCheckVersions) onCheckVersions(false);
          if (!res.ok) {
            cb.onRerender();
            cb.onError(res.error || `${id} 更新未完全成功`);
            return undefined;
          }
          return cb.onMutated(formatVersionNotice(res));
        })
        .catch((err) => {
          state.versionBusyId = null;
          if (onCheckVersions) onCheckVersions(false);
          cb.onRerender();
          cb.onError(errorMessage(err));
        });
    });
  });

  root.querySelector<HTMLButtonElement>("#services-refresh")?.addEventListener("click", () => {
    void cb.onMutated("已刷新");
  });
  root.querySelector<HTMLButtonElement>("#services-add-btn")?.addEventListener("click", () => {
    state.showCreateService = !state.showCreateService;
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#svc-create-cancel")?.addEventListener("click", () => {
    state.showCreateService = false;
    cb.onRerender();
  });
  const modeSel = root.querySelector<HTMLSelectElement>("#svc-create-mode");
  modeSel?.addEventListener("change", () => {
    const deploy = modeSel.value === "deploy";
    const df = root.querySelector<HTMLElement>("#svc-deploy-fields");
    const af = root.querySelector<HTMLElement>("#svc-attach-fields");
    if (df) df.style.display = deploy ? "" : "none";
    if (af) af.style.display = deploy ? "none" : "";
  });
  root.querySelector<HTMLFormElement>("#svc-create-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const id = String(fd.get("id") ?? "").trim();
    const bindRaw = String(fd.get("bind") ?? "none");
    let bind_mode: "native" | "channel" | "" = "";
    let bind_target = "";
    if (bindRaw.startsWith("native:")) { bind_mode = "native"; bind_target = bindRaw.slice(7); }
    else if (bindRaw.startsWith("channel:")) { bind_mode = "channel"; bind_target = bindRaw.slice(8); }
    const mode = String(fd.get("mode") ?? "deploy") as "deploy" | "attach";
    void noemaApi
      .createService({
        id,
        label: String(fd.get("label") ?? "").trim() || id,
        mode,
        webui_port: Number(fd.get("webui_port") ?? 0) || 0,
        bind_port: Number(fd.get("bind_port") ?? 8301) || 8301,
        backend_url: String(fd.get("backend_url") ?? "").trim(),
        endpoint_url: String(fd.get("endpoint_url") ?? "").trim(),
        backend_env_file: String(fd.get("backend_env_file") ?? "").trim(),
        backend_config_file: String(fd.get("backend_config_file") ?? "").trim(),
        bind_mode,
        bind_target,
        start_now: fd.get("start_now") === "on",
      })
      .then(() => {
        state.showCreateService = false;
        return cb.onMutated(`已创建实例 ${id}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelectorAll<HTMLElement>("[data-svc-row]").forEach((row) => {
    row.addEventListener("click", (ev) => {
      const target = ev.target as HTMLElement;
      if (target.closest("button, a, input, select")) return;
      navigate({ name: "service", id: row.dataset.svcRow! });
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-svc-open]").forEach((btn) => {
    btn.addEventListener("click", (ev) => {
      ev.stopPropagation();
      navigate({ name: "service", id: btn.dataset.svcOpen! });
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-svc-action]").forEach((btn) => {
    btn.addEventListener("click", (ev) => {
      ev.stopPropagation();
      const id = btn.dataset.svcId!;
      const action = btn.dataset.svcAction as "start" | "stop" | "restart";
      const label = action === "start" ? "启动" : action === "stop" ? "停止" : "重启";
      state.serviceBusyId = id;
      cb.onRerender();
      void noemaApi
        .serviceAction(id, action)
        .then(() => {
          state.serviceBusyId = null;
          onAfterServiceAction?.(id, action);
          return cb.onMutated(`${id} 已${label}`);
        })
        .catch((err) => { state.serviceBusyId = null; cb.onRerender(); cb.onError(errorMessage(err)); });
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-svc-logs]").forEach((btn) => {
    btn.addEventListener("click", (ev) => {
      ev.stopPropagation();
      const id = btn.dataset.svcLogs!;
      void noemaApi
        .serviceLogs(id, 100)
        .then((res) => {
          state.serviceLogTitle = `${btn.dataset.svcLabel ?? id} 日志`;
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
        .then(() => { state.serviceBusyId = null; return cb.onMutated(`已停止 ${name}`); })
        .catch((err) => { state.serviceBusyId = null; cb.onRerender(); cb.onError(errorMessage(err)); });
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

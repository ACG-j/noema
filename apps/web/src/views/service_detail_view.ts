import { noemaApi, type BackendContacts, type ManagedServiceState } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, ICONS, servicePanelBtn } from "../ui";
import type { ViewCb } from "./sessions_view";

function filterContacts(contacts: BackendContacts | null, query: string) {
  const q = query.trim().toLowerCase();
  const friends = (contacts?.friends ?? []).filter((f) => {
    if (!q) return true;
    return `${f.nickname ?? ""} ${f.remark ?? ""} ${f.user_id ?? ""}`.toLowerCase().includes(q);
  });
  const groups = (contacts?.groups ?? []).filter((g) => {
    if (!q) return true;
    return `${g.group_name ?? ""} ${g.group_id ?? ""}`.toLowerCase().includes(q);
  });
  return { friends, groups };
}

function renderContactRows(
  contacts: BackendContacts | null,
  tab: "friends" | "groups",
  query: string,
): { html: string; fCount: number; gCount: number } {
  const { friends, groups } = filterContacts(contacts, query);
  if (tab === "friends") {
    const html =
      friends
        .slice(0, 80)
        .map(
          (f) =>
            `<div class="flat-row"><span class="row-title ellipsis">${escapeHtml(f.remark || f.nickname || String(f.user_id ?? ""))}</span><span class="row-meta">${escapeHtml(String(f.user_id ?? ""))}</span></div>`
        )
        .join("") || `<div class="empty">无记录</div>`;
    return { html, fCount: friends.length, gCount: groups.length };
  }
  const html =
    groups
      .slice(0, 80)
      .map(
        (g) =>
          `<div class="flat-row"><span class="row-title ellipsis">${escapeHtml(g.group_name || String(g.group_id ?? ""))}</span><span class="row-meta">${escapeHtml(String(g.group_id ?? ""))}${g.member_count ? ` · ${g.member_count}人` : ""}</span></div>`
      )
      .join("") || `<div class="empty">无记录</div>`;
  return { html, fCount: friends.length, gCount: groups.length };
}

function renderBindingSection(state: AppState, svc: ManagedServiceState): string {
  const currentVal = svc.bound_mode && svc.bound_target ? `${svc.bound_mode}:${svc.bound_target}` : "none";
  const nativeOpts = state.services
    .filter((s) => s.role === "native_agent")
    .map((s) => {
      const v = `native:${s.id}`;
      return `<option value="${escapeHtml(v)}" ${currentVal === v ? "selected" : ""}>原生直连 · ${escapeHtml(s.label)}</option>`;
    });
  const agentOpts = state.agents.map((a) => {
    const v = `channel:${a.id}`;
    return `<option value="${escapeHtml(v)}" ${currentVal === v ? "selected" : ""}>桥接 · ${escapeHtml(a.id)}</option>`;
  });
  const linkedCh = svc.bound_channel_id ? state.channels.find((c) => c.id === svc.bound_channel_id) : undefined;
  const isNative = svc.bound_mode === "native";
  const isChannel = svc.bound_mode === "channel";
  const reversePort = svc.reverse_ws_port || 8301;

  return `
    <section class="section">
      <div class="section-head">
        <h2>助手绑定</h2>
        ${svc.has_config_file ? `<span class="muted">变更写入 config.json</span>` : ""}
      </div>
      <form id="sd-binding-form" class="panel form-stack">
        <div class="binding-bar">
          <label>
            <span>目标助手</span>
            <select name="binding" id="sd-bind-select">
              <option value="none" ${currentVal === "none" ? "selected" : ""}>未绑定</option>
              ${nativeOpts.join("")}
              ${agentOpts.join("")}
            </select>
          </label>
          <label id="sd-bind-port-wrap" style="${isChannel ? "display:none" : ""}">
            <span>反向 WS 端口</span>
            <input name="reverse_ws_port" type="number" min="1" max="65535" value="${reversePort}" />
          </label>
          <label id="sd-bind-ep-wrap" style="${isChannel ? "" : "display:none"}">
            <span>OneBot WS 地址</span>
            <input name="endpoint" value="${escapeHtml(linkedCh?.endpoint ?? "")}" placeholder="ws://127.0.0.1:5702" />
          </label>
          <div class="actions">
            <button type="submit" class="btn btn-sm">保存绑定</button>
          </div>
        </div>
        ${svc.running && svc.kind === "systemd_user" ? `
          <div class="checks">
            <label class="check"><input type="checkbox" name="restart" /> 保存后重启实例</label>
            ${isNative ? `<span class="muted">当前直连 ${escapeHtml(svc.bound_target)}</span>` : ""}
            ${isChannel && linkedCh ? `<button type="button" class="btn-link" id="sd-open-ch">配置群聊规则${ICONS.chevron}</button>` : ""}
          </div>` : ""}
      </form>
    </section>`;
}

export function renderServiceDetailView(state: AppState, serviceId: string): string {
  const svc = state.services.find((s) => s.id === serviceId);
  if (!svc) {
    return `
      <header class="page-head">
        <div class="page-head-main">
          <button type="button" class="back-crumb" id="sd-back">${ICONS.back}<span>服务与环境</span></button>
          <span class="crumb-sep">/</span>
          <h1>${escapeHtml(serviceId)}</h1>
        </div>
      </header>
      <section class="section"><div class="panel"><span class="muted">未找到服务</span></div></section>`;
  }

  const busy = state.serviceBusyId === svc.id;
  const upgrading = state.runtimeUpgradeBusyId === svc.id;
  const st = state.backendForService === svc.id ? state.backendStatus : null;
  const contacts = state.backendForService === svc.id ? state.backendContacts : null;
  const qsign = state.backendForService === svc.id ? state.backendQsign : null;
  const qrUrl = state.backendForService === svc.id ? state.backendQrUrl : "";
  const logsText = state.backendForService === svc.id ? state.backendLogsText : "";

  const qqOnline = st?.qq === "online";
  const accountId = st?.account?.user_id ?? st?.account?.uin ?? "";
  const accountName = st?.account?.nickname ?? st?.account?.name ?? "";
  const list = renderContactRows(contacts, state.backendContactTab, state.backendContactQuery);

  const backendSection = svc.has_backend
    ? `
      <section class="section">
        <div class="metric-bar">
          <div class="metric-cell">
            <div class="metric-label">QQ</div>
            <div class="metric-value">${qqOnline ? escapeHtml(accountName || "在线") : escapeHtml(st?.qq || (state.backendLoading ? "…" : "-"))}</div>
            ${accountId ? `<div class="metric-sub mono">${escapeHtml(String(accountId))}</div>` : ""}
          </div>
          <div class="metric-cell">
            <div class="metric-label">OneBot</div>
            <div class="metric-value">${escapeHtml(st?.onebot === "available" ? "就绪" : st?.onebot || "-")}</div>
            ${st?.version?.app_version ? `<div class="metric-sub mono">${escapeHtml(st.version.app_version)}</div>` : ""}
          </div>
          <div class="metric-cell">
            <div class="metric-label">签名</div>
            <div class="metric-value">${qsign?.ok || st?.qsign === "healthy" ? "正常" : escapeHtml(st?.qsign || "-")}</div>
            ${qsign?.worker_count ? `<div class="metric-sub">${qsign.worker_count} 进程</div>` : ""}
          </div>
          <div class="metric-cell">
            <div class="metric-label">通讯录</div>
            <div class="metric-value">${contacts ? `${(contacts.friends ?? []).length} / ${(contacts.groups ?? []).length}` : "-"}</div>
            <div class="metric-sub">好友 / 群</div>
          </div>
        </div>
      </section>

      ${state.backendError ? `<section class="section"><div class="notice-bar err" style="margin:0">${escapeHtml(state.backendError)}</div></section>` : ""}
      ${!state.backendError && state.backendWarning ? `<section class="section"><div class="notice-bar warn" style="margin:0">${escapeHtml(state.backendWarning)}</div></section>` : ""}

      ${renderBindingSection(state, svc)}

      <section class="section">
        <div class="detail-grid">
          <div class="panel">
            <div class="section-head">
              <h2>登录</h2>
              <div class="actions">
                <button type="button" class="btn btn-sm" id="sd-qr-btn" ${state.backendQrLoading ? "disabled" : ""}>${state.backendQrLoading ? `<span class="spin"></span><span>生成中…</span>` : (qrUrl ? "刷新二维码" : "获取二维码")}</button>
                <button type="button" class="btn btn-danger btn-sm" id="sd-logout-btn" ${!qqOnline ? `disabled title="当前未登录"` : ""}>退出</button>
              </div>
            </div>
            ${qrUrl
              ? `<div class="qr-box"><img src="${qrUrl}" alt="QR" /><div class="muted">${state.backendQrPolling ? "等待手机 QQ 扫码确认，登录后自动刷新…" : "已生成二维码，扫码后点击刷新或重新获取"}</div></div>`
              : `<div class="muted">${qqOnline ? `当前在线：${escapeHtml(accountName || String(accountId))}` : "未登录"}</div>`}
          </div>
          <div class="panel">
            <div class="section-head">
              <h2>后端日志</h2>
              <button type="button" class="btn btn-ghost btn-sm" id="sd-logs-btn">读取</button>
            </div>
            <pre class="log-pre">${escapeHtml(logsText || "暂无")}</pre>
          </div>
        </div>
      </section>

      <section class="section">
        <div class="toolbar">
          <div class="subtabs" style="margin-bottom:0;border-bottom:0">
            <button type="button" class="subtab ${state.backendContactTab === "friends" ? "active" : ""}" data-sd-tab="friends">好友 <span id="sd-friends-count">${list.fCount}</span></button>
            <button type="button" class="subtab ${state.backendContactTab === "groups" ? "active" : ""}" data-sd-tab="groups">群聊 <span id="sd-groups-count">${list.gCount}</span></button>
          </div>
          <input type="search" id="sd-contact-query" class="inline-search" placeholder="筛选" value="${escapeHtml(state.backendContactQuery)}" />
        </div>
        <div class="flat-list" id="sd-contact-list">${list.html}</div>
      </section>`
    : `${renderBindingSection(state, svc)}
      ${svc.role === "channel" && svc.has_config_file ? `
      <section class="section">
        <div class="panel">
          <div class="section-head">
            <h2>登录（standalone 二维码）</h2>
            <div class="actions">
              <button type="button" class="btn btn-sm" id="sd-standalone-qr-btn" ${state.backendQrLoading ? "disabled" : ""}>${state.backendQrLoading ? `<span class="spin"></span><span>读取中…</span>` : "读取二维码"}</button>
              <button type="button" class="btn btn-ghost btn-sm" id="sd-standalone-logs-btn">查看日志</button>
            </div>
          </div>
          ${state.backendError ? `<div class="notice-bar err" style="margin:0 0 10px">${escapeHtml(state.backendError)}</div>` : ""}
          ${state.backendForService === svc.id && state.backendQrUrl
            ? `<div class="qr-box"><img src="${state.backendQrUrl}" alt="QR" /><div class="muted">请使用手机 QQ 扫码确认登录</div></div>`
            : `<div class="muted">当前为独立运行包（不含原厂 WebUI），点「读取二维码」查看 qrcode.png</div>`}
        </div>
      </section>` : ""}`;

  return `
    <header class="page-head">
      <div class="page-head-main">
        <button type="button" class="back-crumb" id="sd-back">${ICONS.back}<span>服务与环境</span></button>
        <span class="crumb-sep">/</span>
        <i class="dot ${svc.running ? "ok" : "off"}"></i>
        <h1 class="ellipsis">${escapeHtml(svc.label)}</h1>
        ${svc.subos_name ? `<span class="tag quiet">${escapeHtml(svc.subos_name)}</span>` : ""}
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="sd-refresh">${ICONS.refresh}<span>刷新</span></button>
        ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-sd-act="start" ${busy ? "disabled" : ""}>启动</button>` : ""}
        ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-sd-act="restart" ${busy ? "disabled" : ""}>重启</button>` : ""}
        ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-sd-act="stop" ${busy ? "disabled" : ""}>停止</button>` : ""}
        ${servicePanelBtn(svc, "面板")}
      </div>
    </header>
    ${backendSection}
    <section class="section">
      ${upgrading ? `<div class="notice-bar info" style="margin:0 0 10px"><span style="display:inline-flex;align-items:center;gap:8px"><span class="spin"></span>正在下载、校验并替换 qqnt_onebot，完成后自动重启实例…</span></div>` : ""}
      <div class="actions" style="justify-content:flex-end">
        ${svc.has_backend && svc.subos_name ? `<button type="button" class="btn btn-ghost btn-sm" id="sd-upgrade-runtime-btn" ${busy || upgrading ? "disabled" : ""}>${upgrading ? `<span class="spin"></span><span>升级中…</span>` : "升级运行副本"}</button>` : ""}
        <button type="button" class="btn btn-danger btn-sm" id="sd-delete-btn" ${upgrading ? "disabled" : ""}>移除登记</button>
      </div>
    </section>
  `;
}

export interface ServiceDetailHooks {
  reloadBackend: (force?: boolean) => void;
  onQrStarted: (serviceId: string) => void;
  onQrStopped: () => void;
  onAfterServiceAction: (serviceId: string, action: "start" | "stop" | "restart") => void;
}

export function bindServiceDetailView(
  root: HTMLElement,
  state: AppState,
  serviceId: string,
  cb: ViewCb,
  hooks: ServiceDetailHooks,
): void {
  root.querySelector<HTMLButtonElement>("#sd-back")?.addEventListener("click", () => navigate({ name: "services" }));
  root.querySelector<HTMLButtonElement>("#sd-refresh")?.addEventListener("click", () => {
    hooks.reloadBackend(true);
    void cb.onMutated("");
  });
  root.querySelector<HTMLButtonElement>("#sd-open-ch")?.addEventListener("click", () => {
    const svc = state.services.find((s) => s.id === serviceId);
    if (svc?.bound_channel_id) navigate({ name: "channel", id: svc.bound_channel_id });
  });

  const bindSel = root.querySelector<HTMLSelectElement>("#sd-bind-select");
  bindSel?.addEventListener("change", () => {
    const isCh = bindSel.value.startsWith("channel:");
    const isNat = bindSel.value.startsWith("native:");
    const pw = root.querySelector<HTMLElement>("#sd-bind-port-wrap");
    const ew = root.querySelector<HTMLElement>("#sd-bind-ep-wrap");
    if (pw) pw.style.display = isNat ? "" : "none";
    if (ew) ew.style.display = isCh ? "" : "none";
  });

  root.querySelector<HTMLFormElement>("#sd-binding-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const val = String(fd.get("binding") ?? "none");
    let mode: "native" | "channel" | "none" = "none";
    let target = "";
    if (val.startsWith("native:")) { mode = "native"; target = val.slice(7); }
    else if (val.startsWith("channel:")) { mode = "channel"; target = val.slice(8); }
    const existingSvc = state.services.find((s) => s.id === serviceId);
    const fallbackPort = existingSvc?.reverse_ws_port || 8301;
    void noemaApi
      .setServiceBinding(serviceId, {
        mode,
        target,
        reverse_ws_port: Number(fd.get("reverse_ws_port") ?? fallbackPort) || fallbackPort,
        endpoint: String(fd.get("endpoint") ?? "").trim(),
        restart: fd.get("restart") === "on",
      })
      .then((res) => {
        const suffix = res.restarted ? "（已重启生效）" : res.restart_required ? "（重启实例后生效）" : "";
        return cb.onMutated(`${res.detail}${suffix}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelectorAll<HTMLButtonElement>("[data-sd-act]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const action = btn.dataset.sdAct as "start" | "stop" | "restart";
      state.serviceBusyId = serviceId;
      cb.onRerender();
      void noemaApi
        .serviceAction(serviceId, action)
        .then(() => {
          state.serviceBusyId = null;
          hooks.onAfterServiceAction(serviceId, action);
          return cb.onMutated(`${serviceId} 已${action === "start" ? "启动" : action === "stop" ? "停止" : "重启"}`);
        })
        .catch((err) => { state.serviceBusyId = null; cb.onRerender(); cb.onError(errorMessage(err)); });
    });
  });

  root.querySelector<HTMLButtonElement>("#sd-standalone-qr-btn")?.addEventListener("click", () => {
    state.backendQrLoading = true;
    state.backendError = "";
    cb.onRerender();
    void noemaApi
      .serviceQrBlob(serviceId)
      .then((blob) => {
        if (state.backendQrUrl) URL.revokeObjectURL(state.backendQrUrl);
        state.backendForService = serviceId;
        state.backendQrUrl = URL.createObjectURL(blob);
        state.backendQrLoading = false;
        state.backendError = "";
        cb.onRerender();
      })
      .catch((err) => {
        state.backendQrLoading = false;
        state.backendError = errorMessage(err);
        cb.onRerender();
      });
  });
  root.querySelector<HTMLButtonElement>("#sd-standalone-logs-btn")?.addEventListener("click", () => {
    navigate({ name: "services" });
  });

  root.querySelector<HTMLButtonElement>("#sd-qr-btn")?.addEventListener("click", () => {
    state.backendQrLoading = true;
    state.backendError = "";
    cb.onRerender();
    let startWarning = "";
    void noemaApi
      .backendLoginStart(serviceId)
      .catch((err) => { startWarning = errorMessage(err); })
      .then(() => noemaApi.backendQrBlob(serviceId))
      .then((blob) => {
        if (state.backendQrUrl) URL.revokeObjectURL(state.backendQrUrl);
        state.backendForService = serviceId;
        state.backendQrUrl = URL.createObjectURL(blob);
        state.backendQrLoading = false;
        state.backendError = "";
        state.backendWarning = startWarning ? `启动登录流程返回提示：${startWarning}` : "";
        hooks.onQrStarted(serviceId);
        cb.onRerender();
      })
      .catch((err) => {
        state.backendQrLoading = false;
        const msg = startWarning ? `${startWarning}；获取二维码失败：${errorMessage(err)}` : errorMessage(err);
        state.backendError = msg;
        cb.onRerender();
        cb.onError(msg);
      });
  });

  root.querySelector<HTMLButtonElement>("#sd-logout-btn")?.addEventListener("click", () => {
    if (!window.confirm("确定退出当前 QQ 账号？")) return;
    hooks.onQrStopped();
    void noemaApi
      .backendLogout(serviceId)
      .then(() => {
        if (state.backendQrUrl) {
          URL.revokeObjectURL(state.backendQrUrl);
          state.backendQrUrl = "";
        }
        state.backendContacts = null;
        state.backendWarning = "";
        hooks.reloadBackend(true);
        return cb.onMutated("已退出登录");
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelectorAll<HTMLButtonElement>("[data-sd-tab]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.backendContactTab = btn.dataset.sdTab === "groups" ? "groups" : "friends";
      cb.onRerender();
    });
  });

  root.querySelector<HTMLInputElement>("#sd-contact-query")?.addEventListener("input", (ev) => {
    state.backendContactQuery = (ev.currentTarget as HTMLInputElement).value;
    const contacts = state.backendForService === serviceId ? state.backendContacts : null;
    const res = renderContactRows(contacts, state.backendContactTab, state.backendContactQuery);
    const listEl = root.querySelector("#sd-contact-list");
    const fCnt = root.querySelector("#sd-friends-count");
    const gCnt = root.querySelector("#sd-groups-count");
    if (listEl) listEl.innerHTML = res.html;
    if (fCnt) fCnt.textContent = String(res.fCount);
    if (gCnt) gCnt.textContent = String(res.gCount);
  });

  root.querySelector<HTMLButtonElement>("#sd-logs-btn")?.addEventListener("click", () => {
    void noemaApi
      .backendLogs(serviceId)
      .then((res) => {
        state.backendForService = serviceId;
        state.backendLogsText = typeof res === "string" ? res : JSON.stringify(res, null, 2);
        cb.onRerender();
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelector<HTMLButtonElement>("#sd-upgrade-runtime-btn")?.addEventListener("click", () => {
    if (!window.confirm(`从 DeepSukiQQNT 最新 Release 下载并校验替换「${serviceId}」的运行副本 qqnt_onebot（不改动 data/ 和登录态，自动备份旧版并重启实例），继续吗？`)) return;
    state.runtimeUpgradeBusyId = serviceId;
    cb.onRerender();
    void noemaApi
      .upgradeServiceRuntime(serviceId, { restart: true })
      .then((res) => {
        state.runtimeUpgradeBusyId = null;
        hooks.reloadBackend(true);
        return cb.onMutated(res.detail || `已升级至 v${res.target_version}`);
      })
      .catch((err) => { state.runtimeUpgradeBusyId = null; cb.onRerender(); cb.onError(errorMessage(err)); });
  });

  root.querySelector<HTMLButtonElement>("#sd-delete-btn")?.addEventListener("click", () => {
    if (!window.confirm(`仅从 Noema 移除「${serviceId}」登记（不会删除本地数据目录和 systemd 单元），继续吗？`)) return;
    void noemaApi
      .deleteService(serviceId)
      .then(() => {
        navigate({ name: "services" });
        return cb.onMutated(`已移除 ${serviceId} 登记`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

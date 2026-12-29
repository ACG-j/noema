import { noemaApi, type BackendContacts } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, ICONS } from "../ui";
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

export function renderServiceDetailView(state: AppState, serviceId: string): string {
  const svc = state.services.find((s) => s.id === serviceId);
  if (!svc) {
    return `
      <div class="back-row"><button type="button" class="btn-link" id="sd-back">${ICONS.back}<span>服务与环境</span></button></div>
      <header class="page-head"><h1>${escapeHtml(serviceId)}</h1></header>
      <div class="empty">未找到服务</div>`;
  }

  const busy = state.serviceBusyId === svc.id;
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

      ${state.backendError ? `<div class="notice-bar err">${escapeHtml(state.backendError)}</div>` : ""}

      <section class="section">
        <div class="section-head">
          <h2>登录</h2>
          <div class="actions">
            <button type="button" class="btn btn-sm" id="sd-qr-btn">获取二维码</button>
            ${qqOnline ? `<button type="button" class="btn btn-danger btn-sm" id="sd-logout-btn">退出登录</button>` : ""}
          </div>
        </div>
        ${qrUrl ? `<div class="qr-box"><img src="${escapeHtml(qrUrl)}" alt="QQ 登录二维码" /></div>` : `<div class="muted">${qqOnline ? "已在线" : "未登录"}</div>`}
      </section>

      <section class="section">
        <div class="section-head" style="margin-bottom:0">
          <div class="subtabs" style="margin-bottom:0;border-bottom:0">
            <button type="button" class="subtab ${state.backendContactTab === "friends" ? "active" : ""}" data-sd-tab="friends">好友 <span id="sd-friends-count">${list.fCount}</span></button>
            <button type="button" class="subtab ${state.backendContactTab === "groups" ? "active" : ""}" data-sd-tab="groups">群聊 <span id="sd-groups-count">${list.gCount}</span></button>
          </div>
          <input id="sd-contact-query" type="search" class="inline-search" value="${escapeHtml(state.backendContactQuery)}" placeholder="搜索..." />
        </div>
        <div id="sd-contact-list" class="flat-list">${list.html}</div>
      </section>

      <section class="section">
        <div class="section-head">
          <h2>日志</h2>
          <button type="button" class="btn btn-ghost btn-sm" id="sd-logs-btn">${ICONS.refresh}<span>读取</span></button>
        </div>
        ${logsText ? `<pre class="log-pre">${escapeHtml(logsText)}</pre>` : `<div class="muted">暂无</div>`}
      </section>`
    : `<section class="section"><div class="muted">无可用管理接口</div></section>`;

  return `
    <div class="back-row"><button type="button" class="btn-link" id="sd-back">${ICONS.back}<span>服务与环境</span></button></div>
    <header class="page-head">
      <div class="page-head-main">
        <div class="agent-title">
          <i class="dot ${svc.running ? "ok" : "off"}"></i>
          <h1>${escapeHtml(svc.label)}</h1>
          ${svc.subos_name ? `<span class="tag">${escapeHtml(svc.subos_name)}</span>` : ""}
        </div>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="sd-refresh">${ICONS.refresh}<span>刷新</span></button>
        ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-sd-act="start" ${busy ? "disabled" : ""}>启动</button>` : ""}
        ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-sd-act="restart" ${busy ? "disabled" : ""}>重启</button>` : ""}
        ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-sd-act="stop" ${busy ? "disabled" : ""}>停止</button>` : ""}
        ${externalLinkBtn(svc.admin_url, "面板")}
      </div>
    </header>
    ${backendSection}
  `;
}

export function bindServiceDetailView(
  root: HTMLElement,
  state: AppState,
  serviceId: string,
  cb: ViewCb,
  reloadBackend: (force?: boolean) => void,
): void {
  root.querySelector<HTMLButtonElement>("#sd-back")?.addEventListener("click", () => navigate({ name: "services" }));
  root.querySelector<HTMLButtonElement>("#sd-refresh")?.addEventListener("click", () => {
    reloadBackend(true);
    void cb.onMutated("");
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
          reloadBackend(true);
          return cb.onMutated(`${serviceId} 已${action === "start" ? "启动" : action === "stop" ? "停止" : "重启"}`);
        })
        .catch((err) => {
          state.serviceBusyId = null;
          cb.onRerender();
          cb.onError(errorMessage(err));
        });
    });
  });

  root.querySelector<HTMLButtonElement>("#sd-qr-btn")?.addEventListener("click", () => {
    void noemaApi
      .backendLoginStart(serviceId)
      .catch(() => {})
      .then(() => noemaApi.backendQrBlob(serviceId))
      .then((blob) => {
        if (state.backendQrUrl) URL.revokeObjectURL(state.backendQrUrl);
        state.backendForService = serviceId;
        state.backendQrUrl = URL.createObjectURL(blob);
        state.backendError = "";
        cb.onRerender();
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelector<HTMLButtonElement>("#sd-logout-btn")?.addEventListener("click", () => {
    if (!window.confirm("确定退出当前 QQ 账号？")) return;
    void noemaApi
      .backendLogout(serviceId)
      .then(() => {
        reloadBackend(true);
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
}

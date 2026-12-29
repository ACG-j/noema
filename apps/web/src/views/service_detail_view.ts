import { noemaApi } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderServiceDetailView(state: AppState, serviceId: string): string {
  const svc = state.services.find((s) => s.id === serviceId);
  if (!svc) {
    return `
      <header class="page-head">
        <div>
          <button type="button" class="btn-link" id="sd-back">‹ 返回服务与环境</button>
          <h1>未找到服务：${escapeHtml(serviceId)}</h1>
        </div>
      </header>`;
  }

  const busy = state.serviceBusyId === svc.id;
  const st = state.backendForService === svc.id ? state.backendStatus : null;
  const contacts = state.backendForService === svc.id ? state.backendContacts : null;
  const qsign = state.backendForService === svc.id ? state.backendQsign : null;
  const qrUrl = state.backendForService === svc.id ? state.backendQrUrl : "";
  const logsText = state.backendForService === svc.id ? state.backendLogsText : "";
  const q = state.backendContactQuery.trim().toLowerCase();

  const friends = (contacts?.friends ?? []).filter((f) => {
    if (!q) return true;
    return `${f.nickname ?? ""} ${f.remark ?? ""} ${f.user_id ?? ""}`.toLowerCase().includes(q);
  });
  const groups = (contacts?.groups ?? []).filter((g) => {
    if (!q) return true;
    return `${g.group_name ?? ""} ${g.group_id ?? ""}`.toLowerCase().includes(q);
  });

  const qqOnline = st?.qq === "online";
  const accountId = st?.account?.user_id ?? st?.account?.uin ?? "";
  const accountName = st?.account?.nickname ?? st?.account?.name ?? "";

  const backendSection = svc.has_backend
    ? `
      <section class="block">
        <div class="stats-grid">
          <div class="stat-card">
            <div class="stat-label">QQ 状态</div>
            <div class="stat-value" style="font-size:20px">${qqOnline ? "在线" : escapeHtml(st?.qq || (state.backendLoading ? "读取中" : "未知"))}</div>
            <div class="stat-sub">${accountId ? `${escapeHtml(String(accountId))}${accountName ? ` · ${escapeHtml(accountName)}` : ""}` : "等待登录"}</div>
          </div>
          <div class="stat-card">
            <div class="stat-label">OneBot</div>
            <div class="stat-value" style="font-size:20px">${escapeHtml(st?.onebot === "available" ? "就绪" : st?.onebot || "-")}</div>
            <div class="stat-sub">${escapeHtml(st?.version?.app_version || "")}</div>
          </div>
          <div class="stat-card">
            <div class="stat-label">签名服务</div>
            <div class="stat-value" style="font-size:20px">${qsign?.ok || st?.qsign === "healthy" ? "正常" : escapeHtml(st?.qsign || "-")}</div>
            <div class="stat-sub">${qsign?.worker_count ? `${qsign.worker_count} 个工作进程` : ""}</div>
          </div>
          <div class="stat-card">
            <div class="stat-label">通讯录</div>
            <div class="stat-value" style="font-size:20px">${contacts ? `${(contacts.friends ?? []).length} / ${(contacts.groups ?? []).length}` : "-"}</div>
            <div class="stat-sub">好友 / 群聊</div>
          </div>
        </div>
      </section>

      ${state.backendError ? `<div class="notice-bar err">${escapeHtml(state.backendError)}</div>` : ""}

      <section class="block card form-stack">
        <div class="block-head">
          <h2>QQ 登录管理</h2>
          <div class="actions">
            <button type="button" class="btn btn-sm" id="sd-qr-btn">获取 / 刷新二维码</button>
            ${qqOnline ? `<button type="button" class="btn btn-danger btn-sm" id="sd-logout-btn">退出登录</button>` : ""}
          </div>
        </div>
        ${qrUrl
          ? `<div class="qr-box"><img src="${escapeHtml(qrUrl)}" alt="QQ 登录二维码" /><p class="muted">请使用手机 QQ 扫码登录，完成后点击顶部「刷新」。</p></div>`
          : `<p class="muted">${qqOnline ? "当前账号已在线，如需切换账号可先退出登录再重新获取二维码。" : "点击「获取 / 刷新二维码」直接在这里扫码登录 QQ。"}</p>`}
      </section>

      <section class="block card form-stack">
        <div class="block-head">
          <h2>好友与群聊</h2>
          <input id="sd-contact-query" class="inline-search" value="${escapeHtml(state.backendContactQuery)}" placeholder="搜索昵称 / 群名 / ID" />
        </div>
        <div class="detail-grid">
          <div class="row-list">
            ${friends.slice(0, 40).map((f) => `<div class="row-item pad"><span>${escapeHtml(f.remark || f.nickname || String(f.user_id ?? ""))}</span><span class="muted mono">${escapeHtml(String(f.user_id ?? ""))}</span></div>`).join("") || `<div class="empty">暂无好友数据</div>`}
          </div>
          <div class="row-list">
            ${groups.slice(0, 40).map((g) => `<div class="row-item pad"><span>${escapeHtml(g.group_name || String(g.group_id ?? ""))}</span><span class="muted mono">${escapeHtml(String(g.group_id ?? ""))}${g.member_count ? ` · ${g.member_count}人` : ""}</span></div>`).join("") || `<div class="empty">暂无群聊数据</div>`}
          </div>
        </div>
      </section>

      <section class="block card form-stack">
        <div class="block-head">
          <h2>协议端日志</h2>
          <button type="button" class="btn btn-ghost btn-sm" id="sd-logs-btn">读取日志</button>
        </div>
        <pre class="log-pre">${escapeHtml(logsText || "点击「读取日志」查看最新输出。")}</pre>
      </section>`
    : `<section class="block card"><p class="muted">此服务未配置可接管的后端管理接口（backend_kind）。</p></section>`;

  return `
    <header class="page-head">
      <div>
        <button type="button" class="btn-link" id="sd-back">‹ 返回服务与环境</button>
        <div class="agent-title" style="margin-top:6px">
          <i class="dot ${svc.running ? "ok" : "off"}"></i>
          <h1>${escapeHtml(svc.label)}</h1>
          ${svc.deploy_mode ? `<span class="tag">${svc.deploy_mode === "subos" ? "SubOS" : "本机"}</span>` : ""}
        </div>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="sd-refresh">刷新</button>
        ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-sd-act="start" ${busy ? "disabled" : ""}>启动</button>` : ""}
        ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-sd-act="restart" ${busy ? "disabled" : ""}>重启</button>` : ""}
        ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-sd-act="stop" ${busy ? "disabled" : ""}>停止</button>` : ""}
        ${externalLinkBtn(svc.admin_url, "原厂面板")}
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
        return cb.onMutated("已发起退出登录");
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelector<HTMLInputElement>("#sd-contact-query")?.addEventListener("input", (ev) => {
    state.backendContactQuery = (ev.currentTarget as HTMLInputElement).value;
    cb.onRerender();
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

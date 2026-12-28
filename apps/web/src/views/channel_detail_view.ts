import { noemaApi, type ChannelConfig } from "../api";
import {
  boundAgentsForChannel,
  channelDriverInfo,
  logsForKeywords,
  navigate,
  runtimeStateFor,
  sessionsForChannels,
  type AppState,
} from "../store";
import { channelStatusPill, errorMessage, escapeHtml, externalLinkBtn, formatTime, parseCsv } from "../ui";
import type { ViewCallbacks } from "./channels_view";

export function renderChannelDetailView(state: AppState, channelId: string): string {
  const ch = state.channels.find((c) => c.id === channelId);
  if (!ch) {
    return `
      <div class="empty-card">
        <p>找不到消息平台 <strong>${escapeHtml(channelId)}</strong>。</p>
        <button type="button" class="btn btn-ghost btn-sm" id="ch-back">← 返回消息平台</button>
      </div>`;
  }

  const rt = runtimeStateFor(state, ch.id);
  const drv = channelDriverInfo(state, ch.driver);
  const bound = boundAgentsForChannel(state, ch.id);
  const sessions = sessionsForChannels(state, [ch.id]);
  const logs = logsForKeywords(state, [ch.id]).slice(-30).reverse();

  const driverOpts = state.capabilities.channel_drivers
    .map((d) => `<option value="${escapeHtml(d.driver)}" ${d.driver === ch.driver ? "selected" : ""}>${escapeHtml(d.label)}</option>`)
    .join("");

  const sessionRows = sessions
    .map(
      (s) => `
      <div class="mini-row">
        <div>
          <strong class="mono">${escapeHtml(s.key)}</strong>
          <div class="muted mono">${escapeHtml(s.session_id)}</div>
        </div>
        <button type="button" class="btn btn-ghost btn-sm" data-reset-sess="${escapeHtml(s.key)}">重置</button>
      </div>`
    )
    .join("");

  const logRows = logs
    .map(
      (l) => `
      <div class="log-row ${escapeHtml(l.level)}">
        <span class="muted mono">${formatTime(l.timestamp_ms)}</span>
        <span class="log-lvl">${escapeHtml(l.level)}</span>
        <span class="log-msg">${escapeHtml(l.message)}</span>
      </div>`
    )
    .join("");

  return `
    <div class="detail-nav">
      <button type="button" class="btn btn-ghost btn-sm" id="ch-back">← 返回消息平台</button>
    </div>

    <section class="page-head">
      <div>
        <div class="entity-title">
          <h1>${escapeHtml(ch.id)}</h1>
          ${channelStatusPill(rt, ch.enabled)}
        </div>
        <p class="muted">${escapeHtml(drv?.label ?? ch.driver)} · 当前绑定助手：${bound.length ? bound.map((a) => escapeHtml(a.id)).join("、") : "未绑定"}</p>
      </div>
      <div class="row-actions">
        ${externalLinkBtn(ch.admin_url, "打开原厂面板")}
        <button type="button" class="btn btn-ghost btn-sm" id="ch-toggle-btn" data-enabled="${ch.enabled ? "1" : "0"}">${ch.enabled ? "停用" : "启用"}</button>
        <button type="button" class="btn btn-danger btn-sm" id="ch-delete-btn">删除</button>
      </div>
    </section>

    <div class="detail-grid">
      <form id="ch-edit-form" class="card form-stack">
        <h2>连接与规则</h2>
        <div class="fields-2">
          <label><span>平台类型</span><select name="driver">${driverOpts}</select></label>
          <label><span>原厂管理面板地址（可选）</span><input name="admin_url" value="${escapeHtml(ch.admin_url)}" placeholder="http://127.0.0.1:6099" /></label>
          <label class="span-2"><span>WebSocket 连接地址</span><input name="endpoint" required value="${escapeHtml(ch.endpoint)}" placeholder="ws://127.0.0.1:5701 或 wss://..." /></label>
          <label><span>只允许这些群（逗号分隔，留空不限）</span><input name="allow_groups" value="${escapeHtml(ch.allow_groups.join(", "))}" placeholder="123456, 789012" /></label>
          <label><span>只允许这些用户（逗号分隔，留空不限）</span><input name="allow_users" value="${escapeHtml(ch.allow_users.join(", "))}" placeholder="480416949" /></label>
          <label class="span-2"><span>触发前缀（逗号分隔，留空则直接触发）</span><input name="trigger_prefixes" value="${escapeHtml(ch.trigger_prefixes.join(", "))}" placeholder="/ask, !" /></label>
        </div>
        <div class="checks-row">
          <label class="check"><input type="checkbox" name="require_mention_in_group" ${ch.require_mention_in_group ? "checked" : ""} /> 群聊需要 @Bot 才回复</label>
          <label class="check"><input type="checkbox" name="reply_on_error" ${ch.reply_on_error ? "checked" : ""} /> 出错时给对方回传提示</label>
        </div>
        <details class="advanced">
          <summary>高级连接设置</summary>
          <div class="fields-2 adv-body">
            <label><span>Access Token</span><input name="access_token" type="password" value="${escapeHtml(ch.access_token)}" placeholder="留空表示无密码" /></label>
            <label><span>SubOS 名称</span><input name="subos_name" value="${escapeHtml(ch.subos_name)}" placeholder="留空直连" /></label>
            <label><span>TLS CA 证书路径</span><input name="tls_ca_file" value="${escapeHtml(ch.tls_ca_file)}" placeholder="自签 wss:// 时填写" /></label>
            <label><span>长回复分段字符上限</span><input name="max_reply_chars" type="number" min="0" value="${ch.max_reply_chars}" /></label>
          </div>
        </details>
        <div class="form-footer">
          <button type="submit" class="btn">保存并立即生效</button>
        </div>
      </form>

      <div class="side-stack">
        <section class="card">
          <div class="section-head"><h2>该平台的会话 (${sessions.length})</h2></div>
          <div class="mini-list">${sessionRows || `<div class="muted">暂无活跃会话。</div>`}</div>
        </section>
        <section class="card">
          <div class="section-head"><h2>相关日志</h2></div>
          <div class="log-box compact">${logRows || `<div class="muted">暂无该平台的日志。</div>`}</div>
        </section>
      </div>
    </div>
  `;
}

export function bindChannelDetailView(root: HTMLElement, _state: AppState, channelId: string, cb: ViewCallbacks): void {
  root.querySelector<HTMLButtonElement>("#ch-back")?.addEventListener("click", () => navigate({ name: "channels" }));
  root.querySelector<HTMLButtonElement>("#ch-toggle-btn")?.addEventListener("click", (ev) => {
    const enabled = (ev.currentTarget as HTMLButtonElement).dataset.enabled !== "1";
    void noemaApi
      .patchChannel(channelId, { enabled })
      .then(() => cb.onMutated(`${channelId} 已${enabled ? "启用" : "停用"}`))
      .catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#ch-delete-btn")?.addEventListener("click", () => {
    if (!window.confirm(`确认删除消息平台「${channelId}」？`)) return;
    void noemaApi
      .deleteChannel(channelId)
      .then(() => {
        navigate({ name: "channels" });
        return cb.onMutated(`已删除平台 ${channelId}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-reset-sess]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.resetSess!;
      void noemaApi
        .deleteSession(key)
        .then(() => cb.onMutated(`已重置会话 ${key}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
  root.querySelector<HTMLFormElement>("#ch-edit-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const patch: Partial<ChannelConfig> = {
      driver: String(fd.get("driver") ?? "deepsuki"),
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      endpoint: String(fd.get("endpoint") ?? "").trim(),
      access_token: String(fd.get("access_token") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
      tls_ca_file: String(fd.get("tls_ca_file") ?? "").trim(),
      allow_groups: parseCsv(String(fd.get("allow_groups") ?? "")),
      allow_users: parseCsv(String(fd.get("allow_users") ?? "")),
      trigger_prefixes: parseCsv(String(fd.get("trigger_prefixes") ?? "")),
      require_mention_in_group: fd.get("require_mention_in_group") === "on",
      reply_on_error: fd.get("reply_on_error") === "on",
      max_reply_chars: Math.max(0, Number(fd.get("max_reply_chars") ?? 2000) || 0),
    };
    void noemaApi
      .patchChannel(channelId, patch)
      .then(() => cb.onMutated(`平台 ${channelId} 设置已保存`))
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

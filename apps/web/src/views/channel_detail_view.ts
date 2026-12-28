import { noemaApi, type ChannelConfig } from "../api";
import {
  boundAgentsForChannel,
  channelDriverInfo,
  logsForKeywords,
  navigate,
  relayAgents,
  runtimeStateFor,
  sessionsForChannels,
  visibleAgents,
  type AppState,
} from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, parseCsv, renderLogLines, statusDot } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderChannelDetailView(state: AppState, channelId: string): string {
  const ch = state.channels.find((c) => c.id === channelId);
  if (!ch) {
    return `<div class="empty-box"><p>找不到连接 <strong>${escapeHtml(channelId)}</strong></p><button type="button" class="btn btn-ghost btn-sm" id="ch-back">← 返回首页</button></div>`;
  }

  const rt = runtimeStateFor(state, ch.id);
  const drv = channelDriverInfo(state, ch.driver);
  const dot = statusDot(rt, ch.enabled);
  const bound = boundAgentsForChannel(state, ch.id);
  const currentAgentId = bound.find((a) => a.enabled)?.id ?? bound[0]?.id ?? "";

  const nonRelay = visibleAgents(state);
  const relays = relayAgents(state);
  const agentOpts = [
    `<option value="" ${!currentAgentId ? "selected" : ""}>不指定（使用全局默认）</option>`,
    ...nonRelay.map(
      (a) => `<option value="${escapeHtml(a.id)}" ${a.id === currentAgentId ? "selected" : ""}>${escapeHtml(a.id)}${a.enabled ? "" : "（已停用）"}</option>`
    ),
    ...relays.map(
      (a) => `<option value="${escapeHtml(a.id)}" ${a.id === currentAgentId ? "selected" : ""}>[透明转发] ${escapeHtml(a.id)}</option>`
    ),
  ].join("");

  const driverOpts = state.capabilities.channel_drivers
    .map((d) => `<option value="${escapeHtml(d.driver)}" ${d.driver === ch.driver ? "selected" : ""}>${escapeHtml(d.label)}</option>`)
    .join("");

  const sessions = sessionsForChannels(state, [ch.id]);
  const logs = logsForKeywords(state, [ch.id]).slice(-30).reverse();

  return `
    <div class="back-row">
      <button type="button" class="btn-link" id="ch-back">← 返回首页</button>
    </div>

    <header class="page-head">
      <div>
        <div class="agent-title">
          <h1>${escapeHtml(ch.id)}</h1>
          <span class="tag"><i class="dot ${dot.cls}"></i> ${dot.text}</span>
        </div>
        <p class="muted">${escapeHtml(drv?.label ?? ch.driver)}</p>
      </div>
      <div class="actions">
        ${externalLinkBtn(ch.admin_url, "原厂面板")}
        <button type="button" class="btn btn-ghost btn-sm" id="ch-toggle-btn" data-enabled="${ch.enabled ? "1" : "0"}">${ch.enabled ? "停用" : "启用"}</button>
        <button type="button" class="btn btn-danger btn-sm" id="ch-delete-btn">删除</button>
      </div>
    </header>

    <div class="detail-grid">
      <form id="ch-edit-form" class="card form-stack">
        <h2>基本设置</h2>
        <div class="fields-2">
          <label class="span-2">
            <span>交给哪个 AI 助手处理</span>
            <select name="bound_agent_id">${agentOpts}</select>
          </label>
          <label>
            <span>平台类型</span>
            <select name="driver">${driverOpts}</select>
          </label>
          <label>
            <span>原厂面板地址</span>
            <input name="admin_url" value="${escapeHtml(ch.admin_url)}" placeholder="http://127.0.0.1:6099" />
          </label>
          <label class="span-2">
            <span>连接地址（ws:// 或 wss://）</span>
            <input name="endpoint" required value="${escapeHtml(ch.endpoint)}" placeholder="ws://127.0.0.1:5701" />
          </label>
          <label>
            <span>允许的群</span>
            <input name="allow_groups" value="${escapeHtml(ch.allow_groups.join(", "))}" placeholder="逗号分隔，留空不限" />
          </label>
          <label>
            <span>允许的用户</span>
            <input name="allow_users" value="${escapeHtml(ch.allow_users.join(", "))}" placeholder="逗号分隔，留空不限" />
          </label>
          <label class="span-2">
            <span>触发前缀</span>
            <input name="trigger_prefixes" value="${escapeHtml(ch.trigger_prefixes.join(", "))}" placeholder="逗号分隔，如 /ask, !" />
          </label>
        </div>
        <div class="checks">
          <label class="check"><input type="checkbox" name="require_mention_in_group" ${ch.require_mention_in_group ? "checked" : ""} /> 群聊需 @ 才回复</label>
          <label class="check"><input type="checkbox" name="reply_on_error" ${ch.reply_on_error ? "checked" : ""} /> 出错时回传提示</label>
        </div>
        <details class="adv">
          <summary>高级连接设置</summary>
          <div class="adv-inner">
            <label><span>Access Token</span><input name="access_token" type="password" value="${escapeHtml(ch.access_token)}" placeholder="留空无密码" /></label>
            <label><span>SubOS 名称</span><input name="subos_name" value="${escapeHtml(ch.subos_name)}" placeholder="留空直连" /></label>
            <label><span>TLS CA 证书路径</span><input name="tls_ca_file" value="${escapeHtml(ch.tls_ca_file)}" placeholder="自签 wss:// 时填写" /></label>
            <label><span>单条分段字符上限</span><input name="max_reply_chars" type="number" min="0" value="${ch.max_reply_chars}" /></label>
          </div>
        </details>
        <div class="form-foot">
          <button type="submit" class="btn">保存并立即生效</button>
        </div>
      </form>

      <div class="stack">
        <section class="card">
          <div class="block-head"><h2>会话 (${sessions.length})</h2></div>
          <div class="row-list">
            ${sessions.map((s) => `<div class="row-item pad"><div><strong class="mono">${escapeHtml(s.key)}</strong><div class="muted mono">${escapeHtml(s.session_id)}</div></div><button type="button" class="btn btn-ghost btn-sm" data-reset-sess="${escapeHtml(s.key)}">重置</button></div>`).join("") || `<div class="empty">暂无会话</div>`}
          </div>
        </section>
        <section class="card">
          <div class="block-head"><h2>近期记录</h2></div>
          <div class="log-feed log-scroll compact">${renderLogLines(logs, "activity")}</div>
        </section>
      </div>
    </div>
  `;
}

export function bindChannelDetailView(root: HTMLElement, state: AppState, channelId: string, cb: ViewCb): void {
  root.querySelector<HTMLButtonElement>("#ch-back")?.addEventListener("click", () => navigate({ name: "home" }));
  root.querySelector<HTMLButtonElement>("#ch-toggle-btn")?.addEventListener("click", (ev) => {
    const enabled = (ev.currentTarget as HTMLButtonElement).dataset.enabled !== "1";
    void noemaApi.patchChannel(channelId, { enabled }).then(() => cb.onMutated(`${channelId} 已${enabled ? "启用" : "停用"}`)).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#ch-delete-btn")?.addEventListener("click", () => {
    if (!window.confirm(`确认删除连接「${channelId}」？`)) return;
    void noemaApi.deleteChannel(channelId).then(() => { navigate({ name: "home" }); return cb.onMutated(`已删除 ${channelId}`); }).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-reset-sess]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.resetSess!;
      void noemaApi.deleteSession(key).then(() => cb.onMutated(`已重置对话 ${key}`)).catch((err) => cb.onError(errorMessage(err)));
    });
  });
  root.querySelector<HTMLFormElement>("#ch-edit-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const chosenAgentId = String(fd.get("bound_agent_id") ?? "");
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

    const rebindTasks: Promise<unknown>[] = [];
    for (const a of state.agents) {
      const has = a.bind_channels.includes(channelId);
      const want = a.id === chosenAgentId;
      if (has && !want) {
        rebindTasks.push(noemaApi.patchAgent(a.id, { bind_channels: a.bind_channels.filter((id) => id !== channelId) }));
      } else if (!has && want) {
        rebindTasks.push(noemaApi.patchAgent(a.id, { bind_channels: [...a.bind_channels, channelId] }));
      }
    }

    void noemaApi
      .patchChannel(channelId, patch)
      .then(() => Promise.all(rebindTasks))
      .then(() => cb.onMutated(`${channelId} 设置已保存`))
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

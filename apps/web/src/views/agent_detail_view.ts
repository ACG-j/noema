import { noemaApi, type AgentCapabilities, type AgentConfig } from "../api";
import {
  agentCap,
  logsForKeywords,
  navigate,
  sessionsForChannels,
  type AppState,
} from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, formatTime } from "../ui";
import type { ViewCallbacks } from "./channels_view";

type SubTab = "settings" | "persona" | "chat" | "activity";

function renderSettingsTab(state: AppState, ag: AgentConfig, cap: AgentCapabilities | undefined): string {
  const relayBanner = cap?.is_relay
    ? `<div class="callout info"><strong>这是一个透明转发助手</strong><span>它只把消息原样转交给目标服务，不读取 SOUL.md。人设、白名单和群策略请前往目标服务面板修改。</span></div>`
    : "";

  const personaNameField = cap?.supports_persona_name
    ? `<label class="span-2">
         <span>自带人设名称（可选）</span>
         <input name="persona_name" value="${escapeHtml(ag.persona_name)}" placeholder="对应目标工具里配置的人设名，不读取 SOUL.md" />
       </label>`
    : "";

  const endpointFields = cap?.uses_endpoint
    ? `<label class="span-2"><span>转发目标地址</span><input name="endpoint" value="${escapeHtml(ag.endpoint)}" placeholder="ws://127.0.0.1:8301/ws" /></label>
       <label><span>Bot 账号 ID（Self ID）</span><input name="self_id" value="${escapeHtml(ag.self_id)}" placeholder="例如：3937735147" /></label>
       <label><span>目标服务 Token</span><input name="access_token" type="password" value="${escapeHtml(ag.access_token)}" placeholder="留空表示无密码" /></label>`
    : "";

  const cmdFields = cap?.uses_command
    ? `<label><span>可执行命令</span><input name="command" value="${escapeHtml(ag.command)}" placeholder="留空使用默认命令" /></label>
       <label><span>启动参数（空格分隔）</span><input name="args" value="${escapeHtml(ag.args.join(" "))}" placeholder="例如：--profile acp" /></label>`
    : "";

  const personaFileField = cap?.supports_persona_file
    ? `<label class="span-2"><span>SOUL.md 文件路径</span><input name="persona_file" value="${escapeHtml(ag.persona_file)}" placeholder="留空则在保存人设时自动创建" /></label>`
    : "";

  const chChecks = state.channels
    .map((c) => {
      const checked = ag.bind_channels.includes(c.id) ? "checked" : "";
      return `<label class="chip-check"><input type="checkbox" name="bind_channels" value="${escapeHtml(c.id)}" ${checked} /> ${escapeHtml(c.id)}</label>`;
    })
    .join("");

  return `
    ${relayBanner}
    <form id="ag-edit-form" class="card form-stack">
      <h2>基本设置</h2>
      <div class="fields-2">
        <label class="span-2">
          <span>原厂管理面板地址（可选，配置后顶部会出现直达按钮）</span>
          <input name="admin_url" value="${escapeHtml(ag.admin_url)}" placeholder="例如：http://127.0.0.1:8300" />
        </label>
        ${personaNameField}
        ${endpointFields}
      </div>
      <div class="field-group">
        <span class="field-label">接入的消息平台</span>
        <div class="chips">${chChecks || `<span class="muted">还没有创建消息平台</span>`}</div>
      </div>
      <details class="advanced">
        <summary>高级设置（命令、参数、隔离环境）</summary>
        <div class="fields-2 adv-body">
          ${cmdFields}
          ${personaFileField}
          <label><span>SubOS 沙箱名称</span><input name="subos_name" value="${escapeHtml(ag.subos_name)}" placeholder="留空直接在宿主机运行" /></label>
        </div>
      </details>
      <div class="form-footer">
        <button type="submit" class="btn">保存并立即生效</button>
      </div>
    </form>`;
}

function renderPersonaTab(state: AppState, ag: AgentConfig): string {
  return `
    <section class="card form-stack">
      <div class="section-head">
        <div>
          <h2>人设（SOUL.md）</h2>
          <div class="muted mono">${escapeHtml(state.personaPath || ag.persona_file || "保存后自动创建")}</div>
        </div>
      </div>
      <textarea id="persona-editor" rows="14" ${state.personaLoading ? "disabled" : ""} placeholder="用自然语言写下这个助手的性格、职责和说话方式...">${escapeHtml(state.personaContent)}</textarea>
      <div class="form-footer">
        <button type="button" class="btn" id="persona-save-btn" ${state.personaLoading ? "disabled" : ""}>保存人设</button>
      </div>
    </section>`;
}

function renderChatTab(state: AppState, ag: AgentConfig): string {
  const candidates = state.channels.filter((c) => ag.bind_channels.includes(c.id));
  const activeCh = state.chatChannelByAgent[ag.id] && candidates.some((c) => c.id === state.chatChannelByAgent[ag.id])
    ? state.chatChannelByAgent[ag.id]
    : (candidates[0]?.id ?? "");
  const bubbles = state.chatByAgent[ag.id] ?? [];
  const draft = state.chatDraftByAgent[ag.id] ?? "";

  if (candidates.length === 0) {
    return `
      <div class="empty-card">
        <p>请先在「设置」里给 <strong>${escapeHtml(ag.id)}</strong> 绑定至少一个消息平台，才能直接发起试聊。</p>
        <button type="button" class="btn btn-sm" data-switch-sub="settings">去绑定平台</button>
      </div>`;
  }

  return `
    <section class="card form-stack">
      <div class="section-head">
        <h2>快速试聊</h2>
        <div class="row-actions">
          <button type="button" class="btn btn-ghost btn-sm" data-quick-cmd="/status">查看状态</button>
          <button type="button" class="btn btn-ghost btn-sm" data-quick-cmd="/new">开启新对话</button>
          <button type="button" class="btn btn-ghost btn-sm" id="chat-clear-btn">清空记录</button>
        </div>
      </div>
      <div class="chat-box">
        ${bubbles.map((b) => `<div class="bubble ${b.role}"><div class="bubble-meta">${escapeHtml(b.meta)}</div><pre class="bubble-text">${escapeHtml(b.text)}</pre></div>`).join("") || `<div class="empty">发一句话试试看，确认这个助手能正常回复。</div>`}
      </div>
      <form id="ag-chat-form" class="chat-input-row">
        <select name="channel_id" class="chat-channel-select" ${candidates.length <= 1 ? "hidden" : ""}>
          ${candidates.map((c) => `<option value="${escapeHtml(c.id)}" ${c.id === activeCh ? "selected" : ""}>${escapeHtml(c.id)}</option>`).join("")}
        </select>
        <input id="ag-chat-input" name="text" value="${escapeHtml(draft)}" placeholder="输入消息..." ${state.chatBusy ? "disabled" : ""} />
        <button type="submit" class="btn" ${state.chatBusy ? "disabled" : ""}>${state.chatBusy ? "回复中..." : "发送"}</button>
      </form>
    </section>`;
}

function renderActivityTab(state: AppState, ag: AgentConfig): string {
  const sessions = sessionsForChannels(state, ag.bind_channels);
  const logs = logsForKeywords(state, [ag.id, ...ag.bind_channels]).slice(-60).reverse();
  return `
    <div class="detail-grid">
      <section class="card">
        <div class="section-head"><h2>活跃对话 (${sessions.length})</h2></div>
        <div class="mini-list">
          ${sessions.map((s) => `<div class="mini-row"><div><strong class="mono">${escapeHtml(s.key)}</strong><div class="muted mono">${escapeHtml(s.session_id)}</div></div><button type="button" class="btn btn-ghost btn-sm" data-reset-sess="${escapeHtml(s.key)}">重置</button></div>`).join("") || `<div class="muted">暂无活跃对话。</div>`}
        </div>
      </section>
      <section class="card">
        <div class="section-head"><h2>相关日志</h2></div>
        <div class="log-box compact">
          ${logs.map((l) => `<div class="log-row ${escapeHtml(l.level)}"><span class="muted mono">${formatTime(l.timestamp_ms)}</span><span class="log-lvl">${escapeHtml(l.level)}</span><span class="log-msg">${escapeHtml(l.message)}</span></div>`).join("") || `<div class="muted">暂无相关日志。</div>`}
        </div>
      </section>
    </div>`;
}

export function renderAgentDetailView(state: AppState, agentId: string, sub: SubTab): string {
  const ag = state.agents.find((a) => a.id === agentId);
  if (!ag) {
    return `<div class="empty-card"><p>找不到 AI 助手 <strong>${escapeHtml(agentId)}</strong>。</p><button type="button" class="btn btn-ghost btn-sm" id="ag-back">← 返回 AI 助手</button></div>`;
  }
  const cap = agentCap(state, ag.kind);
  const allowedTabs: Array<{ id: SubTab; label: string }> = [{ id: "settings", label: "设置" }];
  if (cap?.supports_persona_file) allowedTabs.push({ id: "persona", label: "人设 (SOUL.md)" });
  if (!cap?.is_relay) allowedTabs.push({ id: "chat", label: "快速试聊" });
  allowedTabs.push({ id: "activity", label: "对话与日志" });

  const activeSub = allowedTabs.some((t) => t.id === sub) ? sub : "settings";
  let body = "";
  if (activeSub === "settings") body = renderSettingsTab(state, ag, cap);
  else if (activeSub === "persona") body = renderPersonaTab(state, ag);
  else if (activeSub === "chat") body = renderChatTab(state, ag);
  else body = renderActivityTab(state, ag);

  return `
    <div class="detail-nav">
      <button type="button" class="btn btn-ghost btn-sm" id="ag-back">← 返回 AI 助手</button>
    </div>
    <section class="page-head">
      <div>
        <div class="entity-title">
          <h1>${escapeHtml(ag.id)}</h1>
          <span class="pill ${ag.enabled ? "ok" : "off"}"><i class="dot"></i>${ag.enabled ? "启用" : "停用"}</span>
        </div>
        <p class="muted">${escapeHtml(cap?.label ?? ag.kind)} · ${escapeHtml(cap?.description ?? "")}</p>
      </div>
      <div class="row-actions">
        ${externalLinkBtn(ag.admin_url, "打开原厂面板")}
        <button type="button" class="btn btn-ghost btn-sm" id="ag-toggle-btn" data-enabled="${ag.enabled ? "1" : "0"}">${ag.enabled ? "停用" : "启用"}</button>
        <button type="button" class="btn btn-danger btn-sm" id="ag-delete-btn">删除</button>
      </div>
    </section>
    <nav class="subtabs">
      ${allowedTabs.map((t) => `<button type="button" class="subtab ${t.id === activeSub ? "active" : ""}" data-switch-sub="${t.id}">${escapeHtml(t.label)}</button>`).join("")}
    </nav>
    ${body}`;
}

export function bindAgentDetailView(root: HTMLElement, state: AppState, agentId: string, cb: ViewCallbacks): void {
  const ag = state.agents.find((a) => a.id === agentId);
  root.querySelector<HTMLButtonElement>("#ag-back")?.addEventListener("click", () => navigate({ name: "agents" }));
  root.querySelectorAll<HTMLButtonElement>("[data-switch-sub]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: agentId, sub: btn.dataset.switchSub as SubTab }));
  });
  root.querySelector<HTMLButtonElement>("#ag-toggle-btn")?.addEventListener("click", (ev) => {
    const enabled = (ev.currentTarget as HTMLButtonElement).dataset.enabled !== "1";
    void noemaApi.patchAgent(agentId, { enabled }).then(() => cb.onMutated(`${agentId} 已${enabled ? "启用" : "停用"}`)).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#ag-delete-btn")?.addEventListener("click", () => {
    if (!window.confirm(`确认删除助手「${agentId}」？`)) return;
    void noemaApi.deleteAgent(agentId).then(() => { navigate({ name: "agents" }); return cb.onMutated(`已删除助手 ${agentId}`); }).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLFormElement>("#ag-edit-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const argsRaw = String(fd.get("args") ?? "").trim();
    const patch: Partial<AgentConfig> = {
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
      bind_channels: fd.getAll("bind_channels").map(String),
    };
    if (fd.has("command")) patch.command = String(fd.get("command") ?? "").trim();
    if (fd.has("args")) patch.args = argsRaw ? argsRaw.split(/\s+/).filter(Boolean) : [];
    if (fd.has("persona_file")) patch.persona_file = String(fd.get("persona_file") ?? "").trim();
    if (fd.has("persona_name")) patch.persona_name = String(fd.get("persona_name") ?? "").trim();
    if (fd.has("endpoint")) patch.endpoint = String(fd.get("endpoint") ?? "").trim();
    if (fd.has("self_id")) patch.self_id = String(fd.get("self_id") ?? "").trim();
    if (fd.has("access_token")) patch.access_token = String(fd.get("access_token") ?? "").trim();
    void noemaApi.patchAgent(agentId, patch).then(() => cb.onMutated(`助手 ${agentId} 设置已保存`)).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLTextAreaElement>("#persona-editor")?.addEventListener("input", (ev) => {
    state.personaContent = (ev.currentTarget as HTMLTextAreaElement).value;
  });
  root.querySelector<HTMLButtonElement>("#persona-save-btn")?.addEventListener("click", () => {
    void noemaApi.putPersona(agentId, state.personaContent).then((doc) => {
      state.personaPath = doc.path;
      return cb.onMutated(`已保存 ${agentId} 的人设`);
    }).catch((err) => cb.onError(errorMessage(err)));
  });
  const sendChat = (text: string, channelId: string) => {
    if (!ag || !text || !channelId) return;
    state.chatChannelByAgent[agentId] = channelId;
    state.chatDraftByAgent[agentId] = "";
    state.chatBusy = true;
    const list = (state.chatByAgent[agentId] ??= []);
    list.push({ role: "user", meta: `我 · ${channelId}`, text });
    cb.onRerender();
    void noemaApi.dispatch({
      channel_id: channelId, chat_id: `console_${agentId}`, chat_type: "private",
      sender_id: "console", sender_name: "Console", text, mentioned_self: true, deliver: false,
    }).then((res) => {
      if (res.error) list.push({ role: "error", meta: "出错了", text: res.error });
      else if (res.skipped) list.push({ role: "error", meta: "被规则跳过", text: "消息未触发回复，请检查对应平台的触发规则。" });
      else list.push({ role: "assistant", meta: res.agent_id || agentId, text: res.reply_text || "(空回复)" });
      return cb.onMutated("");
    }).catch((err) => {
      list.push({ role: "error", meta: "请求失败", text: errorMessage(err) });
      cb.onError(errorMessage(err));
    }).finally(() => {
      state.chatBusy = false;
      cb.onRerender();
    });
  };
  root.querySelector<HTMLInputElement>("#ag-chat-input")?.addEventListener("input", (ev) => {
    state.chatDraftByAgent[agentId] = (ev.currentTarget as HTMLInputElement).value;
  });
  root.querySelector<HTMLFormElement>("#ag-chat-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const ch = String(fd.get("channel_id") ?? "") || (ag?.bind_channels[0] ?? "");
    sendChat(String(fd.get("text") ?? "").trim(), ch);
  });
  root.querySelectorAll<HTMLButtonElement>("[data-quick-cmd]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const ch = state.chatChannelByAgent[agentId] || (ag?.bind_channels[0] ?? "");
      sendChat(btn.dataset.quickCmd!, ch);
    });
  });
  root.querySelector<HTMLButtonElement>("#chat-clear-btn")?.addEventListener("click", () => {
    state.chatByAgent[agentId] = [];
    cb.onRerender();
  });
  root.querySelectorAll<HTMLButtonElement>("[data-reset-sess]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.resetSess!;
      void noemaApi.deleteSession(key).then(() => cb.onMutated(`已重置对话 ${key}`)).catch((err) => cb.onError(errorMessage(err)));
    });
  });
}

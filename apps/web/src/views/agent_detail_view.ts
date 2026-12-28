import { noemaApi, type AgentCapabilities, type AgentConfig } from "../api";
import {
  agentCap,
  logsForKeywords,
  navigate,
  sessionsForChannels,
  type AppState,
} from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, renderLogLines } from "../ui";
import type { ViewCb } from "./sessions_view";

type SubTab = "settings" | "persona" | "chat" | "activity";

function renderSettingsTab(ag: AgentConfig, cap: AgentCapabilities | undefined): string {
  return `
    <form id="ag-edit-form" class="card form-stack">
      <h2>基本设置</h2>
      <div class="fields-2">
        <label class="span-2">
          <span>原厂面板地址（可选）</span>
          <input name="admin_url" value="${escapeHtml(ag.admin_url)}" placeholder="例如：http://127.0.0.1:8300" />
        </label>
        ${cap?.supports_persona_name ? `
          <label class="span-2">
            <span>自带人设名称（可选）</span>
            <input name="persona_name" value="${escapeHtml(ag.persona_name)}" placeholder="对应目标工具里的人设名" />
          </label>` : ""}
        ${cap?.uses_endpoint ? `
          <label class="span-2"><span>转发目标地址</span><input name="endpoint" value="${escapeHtml(ag.endpoint)}" /></label>
          <label><span>Bot ID</span><input name="self_id" value="${escapeHtml(ag.self_id)}" /></label>
          <label><span>Token</span><input name="access_token" type="password" value="${escapeHtml(ag.access_token)}" /></label>` : ""}
      </div>
      <details class="adv">
        <summary>高级设置（命令、参数、隔离环境）</summary>
        <div class="adv-inner">
          ${cap?.uses_command ? `
            <label><span>可执行命令</span><input name="command" value="${escapeHtml(ag.command)}" /></label>
            <label><span>启动参数</span><input name="args" value="${escapeHtml(ag.args.join(" "))}" placeholder="--profile acp" /></label>` : ""}
          ${cap?.supports_persona_file ? `<label class="span-2"><span>SOUL.md 路径</span><input name="persona_file" value="${escapeHtml(ag.persona_file)}" placeholder="保存人设时自动创建" /></label>` : ""}
          <label><span>SubOS 沙箱名称</span><input name="subos_name" value="${escapeHtml(ag.subos_name)}" placeholder="留空宿主机运行" /></label>
        </div>
      </details>
      <div class="form-foot">
        <button type="submit" class="btn btn-sm">保存设置</button>
      </div>
    </form>`;
}

function renderPersonaTab(state: AppState, ag: AgentConfig): string {
  return `
    <section class="card form-stack">
      <div class="block-head">
        <div>
          <h2>人设（SOUL.md）</h2>
          <div class="muted mono">${escapeHtml(state.personaPath || ag.persona_file || "保存后自动创建")}</div>
        </div>
      </div>
      <textarea id="persona-editor" rows="14" ${state.personaLoading ? "disabled" : ""} placeholder="写下这个助手的性格、职责和说话方式...">${escapeHtml(state.personaContent)}</textarea>
      <div class="form-foot">
        <button type="button" class="btn btn-sm" id="persona-save-btn" ${state.personaLoading ? "disabled" : ""}>保存人设</button>
      </div>
    </section>`;
}

function renderChatTab(state: AppState, ag: AgentConfig): string {
  const bubbles = state.chatByAgent[ag.id] ?? [];
  const draft = state.chatDraftByAgent[ag.id] ?? "";
  return `
    <section class="card form-stack">
      <div class="block-head">
        <h2>快速试聊</h2>
        <div class="actions">
          <button type="button" class="btn btn-ghost btn-sm" id="chat-new-btn">新对话</button>
          <button type="button" class="btn btn-ghost btn-sm" id="chat-clear-btn">清空</button>
        </div>
      </div>
      <div class="chat-box">
        ${bubbles.map((b) => `<div class="bubble ${b.role}"><pre class="bubble-text">${escapeHtml(b.text)}</pre></div>`).join("") || `<div class="empty">发一句话，直接测这个助手是否正常工作。</div>`}
      </div>
      <form id="ag-chat-form" class="chat-bar">
        <input id="ag-chat-input" name="text" value="${escapeHtml(draft)}" placeholder="输入消息..." ${state.chatBusy ? "disabled" : ""} />
        <button type="submit" class="btn btn-sm" ${state.chatBusy ? "disabled" : ""}>${state.chatBusy ? "回复中..." : "发送"}</button>
      </form>
    </section>`;
}

function renderActivityTab(state: AppState, ag: AgentConfig): string {
  const directPrefix = `direct:${ag.id}`;
  const sessions = sessionsForChannels(state, [directPrefix, ...ag.bind_channels]);
  const logs = logsForKeywords(state, [ag.id, ...ag.bind_channels]).slice(-50).reverse();
  return `
    <div class="detail-grid">
      <section class="card">
        <div class="block-head"><h2>对话 (${sessions.length})</h2></div>
        <div class="row-list">
          ${sessions.map((s) => `<div class="row-item pad"><div><strong class="mono">${escapeHtml(s.key)}</strong><div class="muted mono">${escapeHtml(s.session_id)}</div></div><button type="button" class="btn btn-ghost btn-sm" data-reset-sess="${escapeHtml(s.key)}">重置</button></div>`).join("") || `<div class="empty">暂无对话</div>`}
        </div>
      </section>
      <section class="card">
        <div class="block-head"><h2>相关日志</h2></div>
        <div class="log-feed log-scroll compact">${renderLogLines(logs, "activity")}</div>
      </section>
    </div>`;
}

export function renderAgentDetailView(state: AppState, agentId: string, sub: SubTab): string {
  const ag = state.agents.find((a) => a.id === agentId);
  if (!ag) {
    return `<div class="empty-box"><p>找不到助手 <strong>${escapeHtml(agentId)}</strong></p><button type="button" class="btn btn-ghost btn-sm" id="ag-back">← 返回 AI 助手</button></div>`;
  }
  const cap = agentCap(state, ag.kind);
  const tabs: Array<{ id: SubTab; label: string }> = [{ id: "settings", label: "设置" }];
  if (cap?.supports_persona_file) tabs.push({ id: "persona", label: "人设" });
  if (!cap?.is_relay) tabs.push({ id: "chat", label: "试聊" });
  tabs.push({ id: "activity", label: "日志" });

  const active = tabs.some((t) => t.id === sub) ? sub : "settings";
  let body = "";
  if (active === "settings") body = renderSettingsTab(ag, cap);
  else if (active === "persona") body = renderPersonaTab(state, ag);
  else if (active === "chat") body = renderChatTab(state, ag);
  else body = renderActivityTab(state, ag);

  const isDefault = ag.id === state.settings.default_agent_id;

  return `
    <div class="back-row">
      <button type="button" class="btn-link" id="ag-back">← 返回 AI 助手</button>
    </div>
    <header class="page-head">
      <div>
        <div class="agent-title">
          <h1>${escapeHtml(ag.id)}</h1>
          <span class="tag">${escapeHtml(cap?.label ?? ag.kind)}</span>
          ${isDefault ? `<span class="tag primary">默认</span>` : ""}
        </div>
        <p class="muted">${escapeHtml(cap?.description ?? "")}</p>
      </div>
      <div class="actions">
        ${externalLinkBtn(ag.admin_url, "原厂面板")}
        ${!isDefault && !cap?.is_relay ? `<button type="button" class="btn btn-ghost btn-sm" id="ag-make-default">设为默认</button>` : ""}
        <button type="button" class="btn btn-ghost btn-sm" id="ag-toggle-btn" data-enabled="${ag.enabled ? "1" : "0"}">${ag.enabled ? "停用" : "启用"}</button>
        <button type="button" class="btn btn-danger btn-sm" id="ag-delete-btn">删除</button>
      </div>
    </header>
    <nav class="subtabs">
      ${tabs.map((t) => `<button type="button" class="subtab ${t.id === active ? "active" : ""}" data-switch-sub="${t.id}">${escapeHtml(t.label)}</button>`).join("")}
    </nav>
    ${body}`;
}

export function bindAgentDetailView(root: HTMLElement, state: AppState, agentId: string, cb: ViewCb): void {
  root.querySelector<HTMLButtonElement>("#ag-back")?.addEventListener("click", () => navigate({ name: "agents" }));
  root.querySelectorAll<HTMLButtonElement>("[data-switch-sub]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: agentId, sub: btn.dataset.switchSub as SubTab }));
  });
  root.querySelector<HTMLButtonElement>("#ag-make-default")?.addEventListener("click", () => {
    void noemaApi.patchSettings({ default_agent_id: agentId }).then(() => cb.onMutated(`已将 ${agentId} 设为默认助手`)).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#ag-toggle-btn")?.addEventListener("click", (ev) => {
    const enabled = (ev.currentTarget as HTMLButtonElement).dataset.enabled !== "1";
    void noemaApi.patchAgent(agentId, { enabled }).then(() => cb.onMutated(`${agentId} 已${enabled ? "启用" : "停用"}`)).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#ag-delete-btn")?.addEventListener("click", () => {
    if (!window.confirm(`确认删除助手「${agentId}」？`)) return;
    void noemaApi.deleteAgent(agentId).then(() => { navigate({ name: "agents" }); return cb.onMutated(`已删除 ${agentId}`); }).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLFormElement>("#ag-edit-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const argsRaw = String(fd.get("args") ?? "").trim();
    const patch: Partial<AgentConfig> = {
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
    };
    if (fd.has("command")) patch.command = String(fd.get("command") ?? "").trim();
    if (fd.has("args")) patch.args = argsRaw ? argsRaw.split(/\s+/).filter(Boolean) : [];
    if (fd.has("persona_file")) patch.persona_file = String(fd.get("persona_file") ?? "").trim();
    if (fd.has("persona_name")) patch.persona_name = String(fd.get("persona_name") ?? "").trim();
    if (fd.has("endpoint")) patch.endpoint = String(fd.get("endpoint") ?? "").trim();
    if (fd.has("self_id")) patch.self_id = String(fd.get("self_id") ?? "").trim();
    if (fd.has("access_token")) patch.access_token = String(fd.get("access_token") ?? "").trim();
    void noemaApi.patchAgent(agentId, patch).then(() => cb.onMutated(`${agentId} 设置已保存`)).catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLTextAreaElement>("#persona-editor")?.addEventListener("input", (ev) => {
    state.personaContent = (ev.currentTarget as HTMLTextAreaElement).value;
  });
  root.querySelector<HTMLButtonElement>("#persona-save-btn")?.addEventListener("click", () => {
    void noemaApi.putPersona(agentId, state.personaContent).then((doc) => { state.personaPath = doc.path; return cb.onMutated("人设已保存"); }).catch((err) => cb.onError(errorMessage(err)));
  });
  const sendDirect = (text: string) => {
    if (!text) return;
    state.chatDraftByAgent[agentId] = "";
    state.chatBusy = true;
    const list = (state.chatByAgent[agentId] ??= []);
    list.push({ role: "user", meta: "我", text });
    cb.onRerender();
    void noemaApi.dispatch({
      agent_id: agentId, chat_id: "console", chat_type: "private",
      sender_id: "console", sender_name: "Console", text, mentioned_self: true, deliver: false,
    }).then((res) => {
      if (res.error) list.push({ role: "error", meta: "出错", text: res.error });
      else list.push({ role: "assistant", meta: agentId, text: res.reply_text || "(空回复)" });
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
    sendDirect(String(new FormData(ev.currentTarget as HTMLFormElement).get("text") ?? "").trim());
  });
  root.querySelector<HTMLButtonElement>("#chat-new-btn")?.addEventListener("click", () => sendDirect("/new"));
  root.querySelector<HTMLButtonElement>("#chat-clear-btn")?.addEventListener("click", () => {
    state.chatByAgent[agentId] = [];
    cb.onRerender();
  });
  root.querySelectorAll<HTMLButtonElement>("[data-reset-sess]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.resetSess!;
      void noemaApi.deleteSession(key).then(() => cb.onMutated(`已重置 ${key}`)).catch((err) => cb.onError(errorMessage(err)));
    });
  });
}

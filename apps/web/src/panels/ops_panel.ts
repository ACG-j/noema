import {
  noemaApi,
  type ChannelConfig,
  type DispatchResponse,
  type LogEntry,
  type SessionView,
} from "../api";
import { errorMessage, escapeHtml, formatTime } from "../ui_helpers";

export interface ChatBubble {
  role: "user" | "assistant" | "error";
  meta: string;
  text: string;
}

export interface OpsPanelState {
  dispatchChannelId: string;
  dispatchChatId: string;
  dispatchChatType: "private" | "group";
  dispatchMentioned: boolean;
  dispatchDeliver: boolean;
  dispatchInput: string;
  dispatchBusy: boolean;
  chatHistory: ChatBubble[];
  logLevel: string;
  logAutoRefresh: boolean;
}

export interface OpsPanelCallbacks {
  onMutated: (notice: string) => Promise<void>;
  onRefreshLogs: () => Promise<void>;
  onError: (msg: string) => void;
  onRerender: () => void;
}

export function renderDispatchAndSessionsPanel(
  channels: ChannelConfig[],
  sessions: SessionView[],
  state: OpsPanelState
): string {
  const activeChannel =
    channels.some((c) => c.id === state.dispatchChannelId)
      ? state.dispatchChannelId
      : (channels[0]?.id ?? "");

  const channelOptions = channels
    .map(
      (c) => `<option value="${escapeHtml(c.id)}" ${c.id === activeChannel ? "selected" : ""}>${escapeHtml(c.id)}${c.enabled ? "" : " (停用)"}</option>`
    )
    .join("");

  const bubbles = state.chatHistory
    .map(
      (b) => `
      <div class="bubble ${b.role}">
        <div class="bubble-meta">${escapeHtml(b.meta)}</div>
        <pre class="bubble-text">${escapeHtml(b.text)}</pre>
      </div>`
    )
    .join("");

  const sessionRows = sessions
    .map(
      (s) => `
      <div class="list-row">
        <div class="row-main">
          <div class="mono"><strong>${escapeHtml(s.key)}</strong></div>
          <div class="muted mono">session_id: ${escapeHtml(s.session_id)}</div>
        </div>
        <button type="button" class="btn-danger btn-sm" data-session-del="${escapeHtml(s.key)}">重置会话</button>
      </div>`
    )
    .join("");

  return `
    <div class="two-col">
      <section class="card">
        <div class="card-head">
          <h2>本地 Dispatch 测试对话窗</h2>
          <button type="button" class="btn-ghost btn-sm" id="chat-clear-btn">清空记录</button>
        </div>
        <form id="dispatch-form" class="form-grid">
          <div class="fields-3">
            <label>
              <span>目标通道</span>
              <select name="channel_id" ${channels.length === 0 ? "disabled" : ""}>
                ${channelOptions || `<option value="">无可用通道</option>`}
              </select>
            </label>
            <label>
              <span>Chat ID</span>
              <input name="chat_id" value="${escapeHtml(state.dispatchChatId)}" placeholder="debug_chat" />
            </label>
            <label>
              <span>会话类型</span>
              <select name="chat_type">
                <option value="private" ${state.dispatchChatType === "private" ? "selected" : ""}>private (私聊)</option>
                <option value="group" ${state.dispatchChatType === "group" ? "selected" : ""}>group (群聊)</option>
              </select>
            </label>
          </div>
          <div class="checks-row">
            <label class="check"><input type="checkbox" name="mentioned_self" ${state.dispatchMentioned ? "checked" : ""} /> 模拟 @Bot</label>
            <label class="check"><input type="checkbox" name="deliver" ${state.dispatchDeliver ? "checked" : ""} /> 同步下发到真实通道</label>
          </div>
          <div class="chat-box">${bubbles || `<div class="empty">发送消息或输入 /status、/new 测试完整路由、人设与 Agent 链路。</div>`}</div>
          <div class="chat-input-row">
            <input id="dispatch-text" name="text" value="${escapeHtml(state.dispatchInput)}" placeholder="输入测试消息，如：你好 或 /status 或 /new" ${state.dispatchBusy || channels.length === 0 ? "disabled" : ""} />
            <button type="submit" ${state.dispatchBusy || channels.length === 0 ? "disabled" : ""}>${state.dispatchBusy ? "发送中..." : "发送"}</button>
          </div>
        </form>
      </section>

      <section class="card">
        <div class="card-head">
          <h2>活跃会话 (${sessions.length})</h2>
          <span class="muted">自动持久化至 sessions.json</span>
        </div>
        <div class="list">${sessionRows || `<div class="empty">当前没有活跃会话。</div>`}</div>
      </section>
    </div>
  `;
}

export function renderLogsPanel(logs: LogEntry[], state: OpsPanelState): string {
  const rows = logs
    .slice()
    .reverse()
    .map(
      (item) => `
      <div class="log-row">
        <span class="muted mono">#${item.seq}</span>
        <span class="muted mono">${escapeHtml(formatTime(item.timestamp_ms))}</span>
        <span class="lvl lvl-${escapeHtml(item.level)}">${escapeHtml(item.level.toUpperCase())}</span>
        <span class="tag">${escapeHtml(item.source)}</span>
        <span class="log-msg mono">${escapeHtml(item.message)}</span>
      </div>`
    )
    .join("");

  return `
    <section class="card">
      <div class="card-head">
        <h2>运行时环形日志 (${logs.length})</h2>
        <div class="row-actions">
          <select id="log-level-select" class="select-sm">
            ${["all", "info", "warn", "error"]
              .map((lv) => `<option value="${lv}" ${state.logLevel === lv ? "selected" : ""}>级别: ${lv}</option>`)
              .join("")}
          </select>
          <label class="check"><input type="checkbox" id="log-auto-check" ${state.logAutoRefresh ? "checked" : ""} /> 自动轮询</label>
          <button type="button" class="btn-ghost btn-sm" id="log-refresh-btn">刷新</button>
          <button type="button" class="btn-danger btn-sm" id="log-clear-btn">清空</button>
        </div>
      </div>
      <div class="log-list">${rows || `<div class="empty">暂无运行日志。</div>`}</div>
    </section>
  `;
}

export function bindOpsPanel(
  container: HTMLElement,
  state: OpsPanelState,
  cb: OpsPanelCallbacks
): void {
  container.querySelector<HTMLButtonElement>("#chat-clear-btn")?.addEventListener("click", () => {
    state.chatHistory = [];
    cb.onRerender();
  });

  container.querySelector<HTMLInputElement>("#dispatch-text")?.addEventListener("input", (ev) => {
    state.dispatchInput = (ev.currentTarget as HTMLInputElement).value;
  });

  container.querySelector<HTMLFormElement>("#dispatch-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const form = ev.currentTarget as HTMLFormElement;
    const fd = new FormData(form);
    const channelId = String(fd.get("channel_id") ?? "").trim();
    const chatId = String(fd.get("chat_id") ?? "").trim() || "debug_chat";
    const chatType = (String(fd.get("chat_type") ?? "private") === "group" ? "group" : "private") as
      | "private"
      | "group";
    const mentioned = fd.get("mentioned_self") === "on";
    const deliver = fd.get("deliver") === "on";
    const text = String(fd.get("text") ?? "").trim();
    if (!channelId || !text) return;

    state.dispatchChannelId = channelId;
    state.dispatchChatId = chatId;
    state.dispatchChatType = chatType;
    state.dispatchMentioned = mentioned;
    state.dispatchDeliver = deliver;
    state.dispatchInput = "";
    state.dispatchBusy = true;
    state.chatHistory.push({
      role: "user",
      meta: `${channelId}:${chatId} (${chatType}${mentioned ? ", @bot" : ""})`,
      text,
    });
    cb.onRerender();

    void noemaApi
      .dispatch({
        channel_id: channelId,
        chat_id: chatId,
        chat_type: chatType,
        sender_id: "web_console",
        sender_name: "Web Console",
        text,
        mentioned_self: mentioned,
        deliver,
      })
      .then((res: DispatchResponse) => {
        if (res.error) {
          state.chatHistory.push({
            role: "error",
            meta: `${res.agent_id || "dispatch"} · error`,
            text: res.reply_text ? `${res.error}\n(回传提示: ${res.reply_text})` : res.error,
          });
        } else if (res.skipped) {
          state.chatHistory.push({
            role: "error",
            meta: "policy · skipped",
            text: "消息被通道策略跳过（检查白名单、群 @Bot 或触发前缀）。",
          });
        } else {
          state.chatHistory.push({
            role: "assistant",
            meta: `${res.agent_id || "builtin"} · session=${res.session_id || "none"}${res.delivered ? " · delivered" : ""}`,
            text: res.reply_text || "(空回复)",
          });
        }
        return cb.onMutated("测试分发完成");
      })
      .catch((err) => {
        state.chatHistory.push({ role: "error", meta: "HTTP error", text: errorMessage(err) });
        cb.onError(errorMessage(err));
      })
      .finally(() => {
        state.dispatchBusy = false;
        cb.onRerender();
      });
  });

  container.querySelectorAll<HTMLButtonElement>("[data-session-del]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.sessionDel!;
      void noemaApi
        .deleteSession(key)
        .then(() => cb.onMutated(`已重置会话 ${key}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  container.querySelector<HTMLSelectElement>("#log-level-select")?.addEventListener("change", (ev) => {
    state.logLevel = (ev.currentTarget as HTMLSelectElement).value;
    void cb.onRefreshLogs();
  });

  container.querySelector<HTMLInputElement>("#log-auto-check")?.addEventListener("change", (ev) => {
    state.logAutoRefresh = (ev.currentTarget as HTMLInputElement).checked;
    cb.onRerender();
  });

  container.querySelector<HTMLButtonElement>("#log-refresh-btn")?.addEventListener("click", () => {
    void cb.onRefreshLogs();
  });

  container.querySelector<HTMLButtonElement>("#log-clear-btn")?.addEventListener("click", () => {
    void noemaApi
      .clearLogs()
      .then(() => cb.onRefreshLogs())
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

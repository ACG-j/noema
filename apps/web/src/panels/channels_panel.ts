import { noemaApi, type ChannelConfig, type ChannelRuntimeState } from "../api";
import { channelLedHtml, errorMessage, escapeHtml, parseCsv } from "../ui_helpers";

export interface ChannelsPanelState {
  editingId: string | null;
  showCreate: boolean;
}

export interface ChannelsPanelCallbacks {
  onMutated: (notice: string) => Promise<void>;
  onError: (msg: string) => void;
  onRerender: () => void;
}

function renderChannelForm(ch: ChannelConfig | null): string {
  const isEdit = ch !== null;
  const title = isEdit ? `编辑通道：${escapeHtml(ch.id)}` : "新增消息通道";
  return `
    <form id="channel-form" class="subcard form-grid" data-mode="${isEdit ? "edit" : "create"}" data-id="${escapeHtml(ch?.id ?? "")}">
      <div class="form-head">
        <strong>${title}</strong>
        <button type="button" class="btn-ghost btn-sm" id="channel-form-cancel">取消</button>
      </div>
      <div class="fields-2">
        <label>
          <span>通道 ID</span>
          <input name="id" required ${isEdit ? "readonly" : ""} value="${escapeHtml(ch?.id ?? "")}" placeholder="qq_main" />
        </label>
        <label>
          <span>协议驱动</span>
          <select name="driver">
            ${["deepsuki", "napcat", "onebot"]
              .map((d) => `<option value="${d}" ${(ch?.driver ?? "deepsuki") === d ? "selected" : ""}>${d}</option>`)
              .join("")}
          </select>
        </label>
        <label class="span-2">
          <span>WebSocket 地址 (OneBot v11)</span>
          <input name="endpoint" required value="${escapeHtml(ch?.endpoint ?? "ws://127.0.0.1:3001")}" placeholder="ws://127.0.0.1:3001" />
        </label>
        <label>
          <span>Access Token (可选)</span>
          <input name="access_token" value="${escapeHtml(ch?.access_token ?? "")}" placeholder="留空表示无鉴权" />
        </label>
        <label>
          <span>SubOS 名称 (可选)</span>
          <input name="subos_name" value="${escapeHtml(ch?.subos_name ?? "")}" placeholder="qq-deepsuki" />
        </label>
        <label>
          <span>群白名单 (逗号分隔，留空不限)</span>
          <input name="allow_groups" value="${escapeHtml((ch?.allow_groups ?? []).join(", "))}" placeholder="123456, 789012" />
        </label>
        <label>
          <span>用户白名单 (逗号分隔，留空不限)</span>
          <input name="allow_users" value="${escapeHtml((ch?.allow_users ?? []).join(", "))}" placeholder="10001, 10002" />
        </label>
        <label>
          <span>触发前缀 (逗号分隔，如 /ask, !)</span>
          <input name="trigger_prefixes" value="${escapeHtml((ch?.trigger_prefixes ?? []).join(", "))}" placeholder="/ask, !" />
        </label>
        <label>
          <span>单条分段字符上限</span>
          <input name="max_reply_chars" type="number" min="0" value="${ch?.max_reply_chars ?? 2000}" />
        </label>
      </div>
      <div class="checks-row">
        <label class="check"><input type="checkbox" name="enabled" ${ch ? (ch.enabled ? "checked" : "") : "checked"} /> 启用通道</label>
        <label class="check"><input type="checkbox" name="require_mention_in_group" ${ch?.require_mention_in_group ? "checked" : ""} /> 群聊需 @Bot</label>
        <label class="check"><input type="checkbox" name="reply_on_error" ${ch ? (ch.reply_on_error ? "checked" : "") : "checked"} /> 异常回传提示</label>
      </div>
      <div class="form-actions">
        <button type="submit">${isEdit ? "保存并热生效" : "创建通道"}</button>
      </div>
    </form>
  `;
}

export function renderChannelsPanel(
  channels: ChannelConfig[],
  runtimeMap: Map<string, ChannelRuntimeState>,
  state: ChannelsPanelState
): string {
  const editing = state.editingId ? channels.find((c) => c.id === state.editingId) ?? null : null;
  const rows = channels
    .map((c) => {
      const rt = runtimeMap.get(c.id);
      const policies: string[] = [];
      if (c.require_mention_in_group) policies.push("群@");
      if (c.allow_groups.length > 0) policies.push(`群白名单(${c.allow_groups.length})`);
      if (c.allow_users.length > 0) policies.push(`用户白名单(${c.allow_users.length})`);
      if (c.trigger_prefixes.length > 0) policies.push(`前缀:${c.trigger_prefixes.join("/")}`);
      return `
        <div class="list-row">
          <div class="row-main">
            <div class="row-title">
              <strong>${escapeHtml(c.id)}</strong>
              ${channelLedHtml(rt, c.enabled)}
              <span class="tag">${escapeHtml(c.driver)}</span>
              ${rt?.mode === "miyu_forward" ? `<span class="tag accent">转发 → ${escapeHtml(rt.forward_agent_id)}</span>` : ""}
            </div>
            <div class="muted mono">${escapeHtml(c.endpoint || "(未配置 endpoint)")}</div>
            <div class="muted">
              策略: ${escapeHtml(policies.join(" · ") || "无限制")} · 分段上限: ${c.max_reply_chars || "不限"}
            </div>
          </div>
          <div class="row-actions">
            <button type="button" class="btn-ghost btn-sm" data-ch-toggle="${escapeHtml(c.id)}" data-enabled="${c.enabled ? "1" : "0"}">
              ${c.enabled ? "停用" : "启用"}
            </button>
            <button type="button" class="btn-ghost btn-sm" data-ch-edit="${escapeHtml(c.id)}">编辑</button>
            <button type="button" class="btn-danger btn-sm" data-ch-del="${escapeHtml(c.id)}">删除</button>
          </div>
        </div>
      `;
    })
    .join("");

  return `
    <section class="card">
      <div class="card-head">
        <h2>消息通道 (Channels)</h2>
        <button type="button" class="btn-sm" id="channel-add-btn">+ 新增通道</button>
      </div>
      ${state.showCreate ? renderChannelForm(null) : ""}
      ${editing ? renderChannelForm(editing) : ""}
      <div class="list">${rows || `<div class="empty">暂无消息通道，点击右上角「新增通道」。</div>`}</div>
    </section>
  `;
}

export function bindChannelsPanel(
  container: HTMLElement,
  state: ChannelsPanelState,
  cb: ChannelsPanelCallbacks
): void {
  container.querySelector<HTMLButtonElement>("#channel-add-btn")?.addEventListener("click", () => {
    state.editingId = null;
    state.showCreate = !state.showCreate;
    cb.onRerender();
  });

  container.querySelector<HTMLButtonElement>("#channel-form-cancel")?.addEventListener("click", () => {
    state.editingId = null;
    state.showCreate = false;
    cb.onRerender();
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ch-edit]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.showCreate = false;
      state.editingId = btn.dataset.chEdit ?? null;
      cb.onRerender();
    });
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ch-toggle]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.chToggle!;
      const enabled = btn.dataset.enabled !== "1";
      void noemaApi
        .patchChannel(id, { enabled })
        .then(() => cb.onMutated(`通道 ${id} 已${enabled ? "启用" : "停用"}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ch-del]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.chDel!;
      if (!window.confirm(`确认删除通道 "${id}"？`)) return;
      void noemaApi
        .deleteChannel(id)
        .then(() => {
          if (state.editingId === id) state.editingId = null;
          return cb.onMutated(`已删除通道 ${id}`);
        })
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  container.querySelector<HTMLFormElement>("#channel-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const form = ev.currentTarget as HTMLFormElement;
    const fd = new FormData(form);
    const id = String(fd.get("id") ?? "").trim();
    const payload: Partial<ChannelConfig> = {
      id,
      protocol: "onebot_v11",
      driver: String(fd.get("driver") ?? "deepsuki"),
      endpoint: String(fd.get("endpoint") ?? "").trim(),
      access_token: String(fd.get("access_token") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
      enabled: fd.get("enabled") === "on",
      require_mention_in_group: fd.get("require_mention_in_group") === "on",
      allow_groups: parseCsv(String(fd.get("allow_groups") ?? "")),
      allow_users: parseCsv(String(fd.get("allow_users") ?? "")),
      trigger_prefixes: parseCsv(String(fd.get("trigger_prefixes") ?? "")),
      max_reply_chars: Math.max(0, Number(fd.get("max_reply_chars") ?? 2000) || 0),
      reply_on_error: fd.get("reply_on_error") === "on",
    };

    const isEdit = form.dataset.mode === "edit";
    const req = isEdit ? noemaApi.patchChannel(id, payload) : noemaApi.createChannel(payload);
    void req
      .then(() => {
        state.editingId = null;
        state.showCreate = false;
        return cb.onMutated(isEdit ? `通道 ${id} 配置已更新并热生效` : `已创建通道 ${id}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

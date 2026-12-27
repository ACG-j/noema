import { noemaApi, type AgentConfig, type ChannelConfig } from "../api";
import { errorMessage, escapeHtml } from "../ui_helpers";

export interface AgentsPanelState {
  showCreate: boolean;
  personaAgentId: string | null;
  personaPath: string;
  personaContent: string;
  personaLoading: boolean;
}

export interface AgentsPanelCallbacks {
  onMutated: (notice: string) => Promise<void>;
  onError: (msg: string) => void;
  onRerender: () => void;
}

const AGENT_KINDS = ["claude_cli", "codex_cli", "dsh_rpc", "miyu_cli", "miyu_forward"] as const;

function renderCreateAgentForm(channels: ChannelConfig[]): string {
  const chChecks = channels
    .map(
      (c) => `<label class="check"><input type="checkbox" name="bind_channels" value="${escapeHtml(c.id)}" /> ${escapeHtml(c.id)}</label>`
    )
    .join("");
  return `
    <form id="agent-create-form" class="subcard form-grid">
      <div class="form-head">
        <strong>新增 Agent 驱动</strong>
        <button type="button" class="btn-ghost btn-sm" id="agent-create-cancel">取消</button>
      </div>
      <div class="fields-2">
        <label>
          <span>Agent ID</span>
          <input name="id" required placeholder="agent_claude_2" />
        </label>
        <label>
          <span>驱动类型</span>
          <select name="kind">
            ${AGENT_KINDS.map((k) => `<option value="${k}">${k}</option>`).join("")}
          </select>
        </label>
        <label>
          <span>可执行命令</span>
          <input name="command" placeholder="claude / codex / dsh / miyu" />
        </label>
        <label>
          <span>SubOS 名称 (可选)</span>
          <input name="subos_name" placeholder="留空表示宿主机执行" />
        </label>
        <label class="span-2">
          <span>人设文件路径 (可选，默认 config/personas/&lt;id&gt;.SOUL.md)</span>
          <input name="persona_file" placeholder="config/personas/default.SOUL.md" />
        </label>
      </div>
      ${chChecks ? `<div class="checks-row"><span class="muted">绑定通道：</span>${chChecks}</div>` : ""}
      <div class="checks-row">
        <label class="check"><input type="checkbox" name="enabled" checked /> 立即启用</label>
      </div>
      <div class="form-actions">
        <button type="submit">创建并注册</button>
      </div>
    </form>
  `;
}

function renderPersonaEditor(state: AgentsPanelState): string {
  if (!state.personaAgentId) return "";
  return `
    <div class="subcard persona-box">
      <div class="form-head">
        <div>
          <strong>SOUL.md 在线编辑 · ${escapeHtml(state.personaAgentId)}</strong>
          <div class="muted mono">${escapeHtml(state.personaPath || "将在保存时自动创建默认 SOUL.md")}</div>
        </div>
        <button type="button" class="btn-ghost btn-sm" id="persona-close-btn">关闭</button>
      </div>
      <textarea id="persona-textarea" rows="10" ${state.personaLoading ? "disabled" : ""} placeholder="在此编写该 Agent 的系统人设提示词 (Markdown)...">${escapeHtml(state.personaContent)}</textarea>
      <div class="form-actions">
        <button type="button" id="persona-save-btn" ${state.personaLoading ? "disabled" : ""}>原子保存 SOUL.md</button>
      </div>
    </div>
  `;
}

export function renderAgentsPanel(
  agents: AgentConfig[],
  channels: ChannelConfig[],
  state: AgentsPanelState
): string {
  const rows = agents
    .map((a) => {
      const bindChecks = channels
        .map((c) => {
          const checked = a.bind_channels.includes(c.id) ? "checked" : "";
          return `<label class="chip-check"><input type="checkbox" data-bind-agent="${escapeHtml(a.id)}" value="${escapeHtml(c.id)}" ${checked} /> ${escapeHtml(c.id)}</label>`;
        })
        .join("");

      return `
        <div class="list-row col">
          <div class="row-top">
            <div class="row-main">
              <div class="row-title">
                <strong>${escapeHtml(a.id)}</strong>
                <span class="tag accent">${escapeHtml(a.kind)}</span>
                <span class="badge ${a.enabled ? "ok" : ""}">${a.enabled ? "启用" : "停用"}</span>
              </div>
              <div class="muted mono">
                cmd: ${escapeHtml(a.command || "(默认)")}${a.persona_file ? ` · persona: ${escapeHtml(a.persona_file)}` : ""}
              </div>
            </div>
            <div class="row-actions">
              <button type="button" class="btn-ghost btn-sm" data-ag-toggle="${escapeHtml(a.id)}" data-enabled="${a.enabled ? "1" : "0"}">
                ${a.enabled ? "停用" : "启用"}
              </button>
              <button type="button" class="btn-ghost btn-sm" data-ag-persona="${escapeHtml(a.id)}">编辑 SOUL.md</button>
              <button type="button" class="btn-danger btn-sm" data-ag-del="${escapeHtml(a.id)}">删除</button>
            </div>
          </div>
          <div class="bind-bar">
            <span class="muted">绑定通道：</span>
            <div class="chip-list">${bindChecks || `<span class="muted">暂无通道</span>`}</div>
            ${channels.length > 0 ? `<button type="button" class="btn-sm btn-ghost" data-ag-save-bind="${escapeHtml(a.id)}">应用绑定</button>` : ""}
          </div>
        </div>
      `;
    })
    .join("");

  return `
    <section class="card">
      <div class="card-head">
        <h2>Agent 驱动与 SOUL.md 人设</h2>
        <button type="button" class="btn-sm" id="agent-add-btn">+ 新增 Agent</button>
      </div>
      ${state.showCreate ? renderCreateAgentForm(channels) : ""}
      ${renderPersonaEditor(state)}
      <div class="list">${rows || `<div class="empty">暂无 Agent 配置。</div>`}</div>
    </section>
  `;
}

export function bindAgentsPanel(
  container: HTMLElement,
  state: AgentsPanelState,
  cb: AgentsPanelCallbacks
): void {
  container.querySelector<HTMLButtonElement>("#agent-add-btn")?.addEventListener("click", () => {
    state.showCreate = !state.showCreate;
    cb.onRerender();
  });

  container.querySelector<HTMLButtonElement>("#agent-create-cancel")?.addEventListener("click", () => {
    state.showCreate = false;
    cb.onRerender();
  });

  container.querySelector<HTMLFormElement>("#agent-create-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const form = ev.currentTarget as HTMLFormElement;
    const fd = new FormData(form);
    const id = String(fd.get("id") ?? "").trim();
    const bindChannels = fd.getAll("bind_channels").map((v) => String(v));
    const payload: Partial<AgentConfig> = {
      id,
      kind: String(fd.get("kind") ?? "claude_cli"),
      command: String(fd.get("command") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
      persona_file: String(fd.get("persona_file") ?? "").trim(),
      bind_channels: bindChannels,
      enabled: fd.get("enabled") === "on",
    };
    void noemaApi
      .createAgent(payload)
      .then(() => {
        state.showCreate = false;
        return cb.onMutated(`已创建 Agent ${id}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ag-toggle]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.agToggle!;
      const enabled = btn.dataset.enabled !== "1";
      void noemaApi
        .patchAgent(id, { enabled })
        .then(() => cb.onMutated(`Agent ${id} 已${enabled ? "启用" : "停用"}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ag-save-bind]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.agSaveBind!;
      const selected: string[] = [];
      container
        .querySelectorAll<HTMLInputElement>(`input[data-bind-agent="${CSS.escape(id)}"]`)
        .forEach((box) => {
          if (box.checked) selected.push(box.value);
        });
      void noemaApi
        .patchAgent(id, { bind_channels: selected })
        .then(() => cb.onMutated(`已更新 ${id} 的通道绑定`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ag-del]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.agDel!;
      if (!window.confirm(`确认删除 Agent "${id}"？`)) return;
      void noemaApi
        .deleteAgent(id)
        .then(() => {
          if (state.personaAgentId === id) state.personaAgentId = null;
          return cb.onMutated(`已删除 Agent ${id}`);
        })
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });

  container.querySelectorAll<HTMLButtonElement>("[data-ag-persona]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.agPersona!;
      state.personaAgentId = id;
      state.personaLoading = true;
      state.personaPath = "";
      state.personaContent = "";
      cb.onRerender();
      void noemaApi
        .getPersona(id)
        .then((doc) => {
          state.personaPath = doc.path;
          state.personaContent = doc.content;
        })
        .catch(() => {
          state.personaPath = "";
          state.personaContent = "";
        })
        .finally(() => {
          state.personaLoading = false;
          cb.onRerender();
        });
    });
  });

  container.querySelector<HTMLButtonElement>("#persona-close-btn")?.addEventListener("click", () => {
    state.personaAgentId = null;
    cb.onRerender();
  });

  container.querySelector<HTMLTextAreaElement>("#persona-textarea")?.addEventListener("input", (ev) => {
    state.personaContent = (ev.currentTarget as HTMLTextAreaElement).value;
  });

  container.querySelector<HTMLButtonElement>("#persona-save-btn")?.addEventListener("click", () => {
    if (!state.personaAgentId) return;
    const id = state.personaAgentId;
    void noemaApi
      .putPersona(id, state.personaContent)
      .then((doc) => {
        state.personaPath = doc.path;
        return cb.onMutated(`已保存 ${id} 的 SOUL.md (${doc.path})`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

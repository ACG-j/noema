import { noemaApi, type AgentConfig } from "../api";
import { agentCap, navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn } from "../ui";
import type { ViewCallbacks } from "./channels_view";

export function renderAgentsView(state: AppState): string {
  const kinds = state.capabilities.agent_kinds;
  const kindOpts = kinds
    .map((k) => `<option value="${escapeHtml(k.kind)}">${escapeHtml(k.label)}</option>`)
    .join("");

  const selectedKind = kinds[0];
  const createBox = state.showCreateAgent
    ? `
      <form id="ag-create-form" class="card form-stack">
        <div class="section-head">
          <h2>添加 AI 助手</h2>
          <button type="button" class="btn btn-ghost btn-sm" id="ag-create-cancel">取消</button>
        </div>
        <div class="fields-2">
          <label>
            <span>助手名称（ID）</span>
            <input name="id" required placeholder="例如：my_assistant" />
          </label>
          <label>
            <span>类型</span>
            <select name="kind" id="ag-kind-select">${kindOpts}</select>
          </label>
        </div>
        <p class="muted" id="ag-kind-desc">${escapeHtml(selectedKind?.description ?? "")}</p>
        <div class="fields-2">
          <label>
            <span>原厂管理面板地址（可选）</span>
            <input name="admin_url" placeholder="例如：http://127.0.0.1:8300" />
          </label>
          <label>
            <span>绑定到消息平台（可选）</span>
            <div class="inline-checks">
              ${state.channels
                .map((c) => `<label class="check"><input type="checkbox" name="bind_channels" value="${escapeHtml(c.id)}" /> ${escapeHtml(c.id)}</label>`)
                .join("") || `<span class="muted">暂无可选平台</span>`}
            </div>
          </label>
        </div>
        <details class="advanced">
          <summary>高级设置（命令、转发地址、SubOS）</summary>
          <div class="fields-2 adv-body">
            <label><span>可执行命令</span><input name="command" placeholder="留空使用默认命令" /></label>
            <label><span>SubOS 沙箱名称</span><input name="subos_name" placeholder="留空在宿主机运行" /></label>
            <label><span>转发目标地址（转发型专用）</span><input name="endpoint" placeholder="ws://127.0.0.1:8301/ws" /></label>
            <label><span>Miyu 人设名（如支持）</span><input name="persona_name" placeholder="可选" /></label>
          </div>
        </details>
        <div class="form-footer">
          <label class="check"><input type="checkbox" name="enabled" checked /> 添加后立即启用</label>
          <button type="submit" class="btn">添加助手</button>
        </div>
      </form>`
    : "";

  const cards = state.agents
    .map((a) => {
      const cap = agentCap(state, a.kind);
      const capabilityBadges: string[] = [];
      if (cap?.is_relay) capabilityBadges.push("透明转发");
      if (cap?.supports_persona_file) capabilityBadges.push("支持 SOUL.md");
      if (cap?.supports_persona_name) capabilityBadges.push(a.persona_name ? `人设: ${a.persona_name}` : "使用自带人设");

      return `
        <article class="card entity-card">
          <div class="entity-top">
            <div>
              <div class="entity-title">
                <strong>${escapeHtml(a.id)}</strong>
                <span class="pill ${a.enabled ? "ok" : "off"}"><i class="dot"></i>${a.enabled ? "启用" : "停用"}</span>
              </div>
              <div class="muted">${escapeHtml(cap?.label ?? a.kind)}${capabilityBadges.length ? ` · ${escapeHtml(capabilityBadges.join(" · "))}` : ""}</div>
            </div>
            <label class="switch" title="${a.enabled ? "点击停用" : "点击启用"}">
              <input type="checkbox" data-ag-toggle="${escapeHtml(a.id)}" ${a.enabled ? "checked" : ""} />
              <span>${a.enabled ? "已开启" : "已关闭"}</span>
            </label>
          </div>
          <p class="muted card-desc">${escapeHtml(cap?.description ?? "")}</p>
          <div class="entity-meta">
            <span>接入平台：${a.bind_channels.length ? a.bind_channels.map((id) => `<b>${escapeHtml(id)}</b>`).join("、") : `<em class="muted">未绑定</em>`}</span>
          </div>
          <div class="row-actions">
            <button type="button" class="btn btn-sm" data-open-agent="${escapeHtml(a.id)}">打开管理</button>
            ${cap?.supports_persona_file ? `<button type="button" class="btn btn-ghost btn-sm" data-open-persona="${escapeHtml(a.id)}">编辑人设</button>` : ""}
            ${!cap?.is_relay ? `<button type="button" class="btn btn-ghost btn-sm" data-open-chat="${escapeHtml(a.id)}">快速试聊</button>` : ""}
            ${externalLinkBtn(a.admin_url, "原厂面板")}
          </div>
        </article>`;
    })
    .join("");

  return `
    <section class="page-head">
      <div>
        <h1>AI 助手</h1>
        <p class="muted">每个助手只展示它实际支持的功能；点「打开管理」进入独立管理页。</p>
      </div>
      <button type="button" class="btn" id="ag-add-toggle">${state.showCreateAgent ? "收起表单" : "+ 添加助手"}</button>
    </section>
    ${createBox}
    <div class="grid-2">${cards || `<div class="empty-card">暂无 AI 助手，点击右上角「+ 添加助手」。</div>`}</div>
  `;
}

export function bindAgentsView(root: HTMLElement, state: AppState, cb: ViewCallbacks): void {
  root.querySelector<HTMLButtonElement>("#ag-add-toggle")?.addEventListener("click", () => {
    state.showCreateAgent = !state.showCreateAgent;
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#ag-create-cancel")?.addEventListener("click", () => {
    state.showCreateAgent = false;
    cb.onRerender();
  });
  root.querySelector<HTMLSelectElement>("#ag-kind-select")?.addEventListener("change", (ev) => {
    const kind = (ev.currentTarget as HTMLSelectElement).value;
    const desc = state.capabilities.agent_kinds.find((k) => k.kind === kind)?.description ?? "";
    const el = root.querySelector<HTMLElement>("#ag-kind-desc");
    if (el) el.textContent = desc;
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-agent]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openAgent!, sub: "settings" }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-persona]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openPersona!, sub: "persona" }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-chat]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openChat!, sub: "chat" }));
  });
  root.querySelectorAll<HTMLInputElement>("[data-ag-toggle]").forEach((box) => {
    box.addEventListener("change", () => {
      const id = box.dataset.agToggle!;
      void noemaApi
        .patchAgent(id, { enabled: box.checked })
        .then(() => cb.onMutated(`${id} 已${box.checked ? "开启" : "关闭"}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
  root.querySelector<HTMLFormElement>("#ag-create-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const id = String(fd.get("id") ?? "").trim();
    const payload: Partial<AgentConfig> = {
      id,
      kind: String(fd.get("kind") ?? "dsh_rpc"),
      command: String(fd.get("command") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
      endpoint: String(fd.get("endpoint") ?? "").trim(),
      persona_name: String(fd.get("persona_name") ?? "").trim(),
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      bind_channels: fd.getAll("bind_channels").map(String),
      enabled: fd.get("enabled") === "on",
    };
    void noemaApi
      .createAgent(payload)
      .then(() => {
        state.showCreateAgent = false;
        return cb.onMutated(`已添加助手 ${id}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

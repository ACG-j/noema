import { noemaApi, type AgentConfig } from "../api";
import { agentCap, navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderAgentsView(state: AppState): string {
  const kinds = state.capabilities.agent_kinds;
  const agents = state.agents;

  const createForm = state.showCreateAgent
    ? `
      <form id="ag-create-form" class="card form-stack block">
        <div class="block-head">
          <h2>添加 AI 助手</h2>
          <button type="button" class="btn-link" id="ag-create-cancel">取消</button>
        </div>
        <div class="fields-2">
          <label><span>名称（ID）</span><input name="id" required placeholder="例如：dsh / agy" /></label>
          <label>
            <span>类型</span>
            <select name="kind" id="ag-kind-select">
              ${kinds.map((k) => `<option value="${escapeHtml(k.kind)}">${escapeHtml(k.label)}</option>`).join("")}
            </select>
          </label>
          <label><span>命令路径</span><input name="command" placeholder="例如：dsh、agy" /></label>
          <label><span>启动参数</span><input name="args" placeholder="例如：acp 或 --profile acp" /></label>
        </div>
        <p class="muted" id="ag-kind-desc">${escapeHtml(kinds[0]?.description ?? "")}</p>
        <details class="adv">
          <summary>高级选项（原厂面板地址、SubOS）</summary>
          <div class="adv-inner">
            <label><span>原厂面板地址</span><input name="admin_url" placeholder="http://127.0.0.1:8300" /></label>
            <label><span>SubOS 名称</span><input name="subos_name" placeholder="留空宿主机运行" /></label>
          </div>
        </details>
        <div class="form-foot">
          <label class="check"><input type="checkbox" name="enabled" checked /> 添加后立即启用</label>
          <button type="submit" class="btn btn-sm">添加</button>
        </div>
      </form>`
    : "";

  const cards = agents
    .map((a) => {
      const cap = agentCap(state, a.kind);
      const isDefault = a.id === state.settings.default_agent_id;
      return `
        <article class="agent-card">
          <div class="agent-top">
            <div class="agent-title">
              <i class="dot ${a.enabled ? "ok" : "off"}"></i>
              <span>${escapeHtml(a.id)}</span>
              ${isDefault ? `<span class="tag primary">默认</span>` : ""}
            </div>
            <span class="tag">${escapeHtml(cap?.label ?? a.kind)}</span>
          </div>
          <p class="muted">${escapeHtml(cap?.description ?? "")}</p>
          <div class="actions">
            <button type="button" class="btn btn-ghost btn-sm" data-open-agent="${escapeHtml(a.id)}">管理</button>
            <button type="button" class="btn btn-ghost btn-sm" data-open-chat="${escapeHtml(a.id)}">试聊</button>
            ${cap?.supports_persona_file ? `<button type="button" class="btn btn-ghost btn-sm" data-open-persona="${escapeHtml(a.id)}">人设</button>` : ""}
            ${externalLinkBtn(a.admin_url, "原厂面板")}
          </div>
        </article>`;
    })
    .join("");

  const nativeServices = state.services.filter((s) => s.role === "native_agent" || s.id === "miyu_im");
  const miyuProbe = state.setupProbe?.miyu;
  const nativeCards = nativeServices
    .map((svc) => {
      const busy = state.serviceBusyId === svc.id;
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const imMissing = svc.id === "miyu_im" && miyuProbe && !miyuProbe.im_installed;
      const modeText = svc.deploy_mode === "subos" ? `SubOS · ${svc.subos_name}` : "本机";
      const peerLine = svc.peer_connected
        ? `已接平台：${svc.peer_impl || "客户端"} ${svc.peer_version || ""}${svc.peer_id ? ` · ${svc.peer_id}` : ""}`
        : svc.running
          ? "运行中，等待协议端接入"
          : "未运行";
      return `
        <article class="agent-card">
          <div class="agent-top">
            <div class="agent-title">
              <i class="dot ${dotCls}"></i>
              <span>${escapeHtml(svc.label)}</span>
              <span class="tag primary">原生</span>
              <span class="tag">${escapeHtml(modeText)}</span>
            </div>
            <span class="tag">${imMissing ? "待装 IM 插件" : "自带人设与 IM"}</span>
          </div>
          <p class="muted">${escapeHtml(peerLine)}；人设、记忆与群聊策略均由原厂管理，无需在 Noema 编辑 SOUL.md。</p>
          <div class="actions">
            ${imMissing ? `<button type="button" class="btn btn-sm" id="miyu-install-im-btn">安装 IM 插件</button>` : ""}
            ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-native-act="start" data-native-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>启动</button>` : ""}
            ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-native-act="restart" data-native-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>重启</button>` : ""}
            ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-native-act="stop" data-native-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>停止</button>` : ""}
            <button type="button" class="btn btn-ghost btn-sm" id="native-open-setup">重新配对</button>
            ${externalLinkBtn(svc.admin_url, "原厂面板")}
          </div>
        </article>`;
    })
    .join("");

  return `
    <header class="page-head">
      <div>
        <h1>AI 助手</h1>
        <p class="muted">原生助手（如 Miyu）自带完整 IM 与人设系统；下方托管后端（如 DSH、Agy）由 Noema 桥接通道。</p>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="ag-open-setup">开箱配置</button>
        <button type="button" class="btn btn-sm" id="ag-add-toggle">${state.showCreateAgent ? "收起" : "+ 添加后端"}</button>
      </div>
    </header>
    ${nativeServices.length ? `
      <section class="block">
        <div class="block-head"><h2>原生集成助手</h2></div>
        <div class="grid-2">${nativeCards}</div>
      </section>` : ""}
    ${createForm}
    <section class="block">
      <div class="block-head"><h2>托管对话后端</h2></div>
      <div class="grid-2">${cards || `<div class="empty-box">暂无托管对话后端。</div>`}</div>
    </section>
  `;
}

export function bindAgentsView(root: HTMLElement, state: AppState, cb: ViewCb): void {
  root.querySelector<HTMLButtonElement>("#ag-open-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#native-open-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#miyu-install-im-btn")?.addEventListener("click", () => {
    void noemaApi
      .setupInstallMiyuIm()
      .then(() => cb.onMutated("已安装 Miyu IM 插件"))
      .catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-native-act]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const id = btn.dataset.nativeId!;
      const action = btn.dataset.nativeAct as "start" | "stop" | "restart";
      state.serviceBusyId = id;
      cb.onRerender();
      void noemaApi
        .serviceAction(id, action)
        .then(() => {
          state.serviceBusyId = null;
          return cb.onMutated(`${id} 已${action === "start" ? "启动" : action === "stop" ? "停止" : "重启"}`);
        })
        .catch((err) => {
          state.serviceBusyId = null;
          cb.onRerender();
          cb.onError(errorMessage(err));
        });
    });
  });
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
  root.querySelectorAll<HTMLButtonElement>("[data-open-chat]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openChat!, sub: "chat" }));
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-persona]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "agent", id: btn.dataset.openPersona!, sub: "persona" }));
  });
  root.querySelector<HTMLFormElement>("#ag-create-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const id = String(fd.get("id") ?? "").trim();
    const argsRaw = String(fd.get("args") ?? "").trim();
    const payload: Partial<AgentConfig> = {
      id,
      kind: String(fd.get("kind") ?? "acp"),
      command: String(fd.get("command") ?? "").trim(),
      args: argsRaw ? argsRaw.split(/\s+/).filter(Boolean) : [],
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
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

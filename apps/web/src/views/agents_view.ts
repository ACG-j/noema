import { noemaApi, type AgentConfig } from "../api";
import { agentCap, navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, servicePanelBtn } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderAgentsView(state: AppState): string {
  const kinds = state.capabilities.agent_kinds;
  const agents = state.agents;

  const createForm = state.showCreateAgent
    ? `
      <section class="section">
      <form id="ag-create-form" class="panel form-stack">
        <div class="section-head" style="margin-bottom:0">
          <h2>添加后端</h2>
          <button type="button" class="btn-link" id="ag-create-cancel">取消</button>
        </div>
        <div class="fields-2">
          <label><span>ID</span><input name="id" required placeholder="dsh / agy" /></label>
          <label>
            <span>类型</span>
            <select name="kind" id="ag-kind-select">
              ${kinds.map((k) => `<option value="${escapeHtml(k.kind)}">${escapeHtml(k.label)}</option>`).join("")}
            </select>
          </label>
          <label><span>命令</span><input name="command" placeholder="dsh" /></label>
          <label><span>参数</span><input name="args" placeholder="--profile acp" /></label>
        </div>
        <details class="adv">
          <summary>高级选项</summary>
          <div class="adv-inner">
            <label><span>面板地址</span><input name="admin_url" placeholder="http://127.0.0.1:8300" /></label>
            <label><span>SubOS</span><input name="subos_name" placeholder="留空宿主机" /></label>
          </div>
        </details>
        <div class="form-foot">
          <label class="check" style="margin-right:auto"><input type="checkbox" name="enabled" checked /> 立即启用</label>
          <button type="submit" class="btn btn-sm">添加</button>
        </div>
      </form>
      </section>`
    : "";

  const nativeServices = state.services.filter((s) => s.role === "native_agent" || s.id === "miyu_im");
  const miyuProbe = state.setupProbe?.miyu;
  const nativeRows = nativeServices
    .map((svc) => {
      const busy = state.serviceBusyId === svc.id;
      const dotCls = svc.error ? "err" : svc.running ? "ok" : "off";
      const imMissing = svc.id === "miyu_im" && miyuProbe && !miyuProbe.im_installed;
      const modeText = svc.deploy_mode === "subos" ? svc.subos_name : "本机";
      const sub = svc.peer_connected
        ? `${modeText} · ${svc.peer_impl || ""} ${svc.peer_version || ""} · ${svc.peer_id || ""}`
        : `${modeText} · ${svc.running ? "等待接入" : "未运行"}`;
      return `
        <div class="flat-row">
          <div class="row-lead">
            <i class="dot ${dotCls}"></i>
            <div class="row-text col">
              <div class="row-title">
                <span>${escapeHtml(svc.label)}</span>
                <span class="tag quiet">${imMissing ? "待装 IM" : "原生"}</span>
              </div>
              <div class="row-sub">${escapeHtml(sub)}</div>
            </div>
          </div>
          <div class="actions">
            ${imMissing ? `<button type="button" class="btn btn-sm" id="miyu-install-im-btn">安装 IM</button>` : ""}
            ${!svc.running && svc.can_start ? `<button type="button" class="btn btn-sm" data-native-act="start" data-native-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>启动</button>` : ""}
            ${svc.running && svc.can_restart ? `<button type="button" class="btn btn-ghost btn-sm" data-native-act="restart" data-native-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>重启</button>` : ""}
            ${svc.running && svc.can_stop ? `<button type="button" class="btn btn-danger btn-sm" data-native-act="stop" data-native-id="${escapeHtml(svc.id)}" ${busy ? "disabled" : ""}>停止</button>` : ""}
            <button type="button" class="btn btn-ghost btn-sm" id="native-open-setup">配对</button>
            ${servicePanelBtn(svc, "面板")}
          </div>
        </div>`;
    })
    .join("");

  const agentRows = agents
    .map((a) => {
      const cap = agentCap(state, a.kind);
      const isDefault = a.id === state.settings.default_agent_id;
      const cmdLine = [a.command, ...(a.args ?? [])].filter(Boolean).join(" ");
      return `
        <div class="flat-row">
          <div class="row-lead">
            <i class="dot ${a.enabled ? "ok" : "off"}"></i>
            <div class="row-text col">
              <div class="row-title">
                <span>${escapeHtml(a.id)}</span>
                ${isDefault ? `<span class="tag accent">默认</span>` : ""}
                <span class="tag quiet">${escapeHtml(cap?.label ?? a.kind)}</span>
              </div>
              ${cmdLine ? `<div class="row-sub mono">${escapeHtml(cmdLine)}</div>` : ""}
            </div>
          </div>
          <div class="actions">
            <button type="button" class="btn btn-ghost btn-sm" data-open-agent="${escapeHtml(a.id)}">管理</button>
            <button type="button" class="btn btn-ghost btn-sm" data-open-chat="${escapeHtml(a.id)}">试聊</button>
            ${cap?.supports_persona_file ? `<button type="button" class="btn btn-ghost btn-sm" data-open-persona="${escapeHtml(a.id)}">人设</button>` : ""}
            ${externalLinkBtn(a.admin_url, "面板")}
          </div>
        </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <h1>助手</h1>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="ag-open-setup">开箱配置</button>
        <button type="button" class="btn btn-sm" id="ag-add-toggle">${state.showCreateAgent ? "收起" : "添加后端"}</button>
      </div>
    </header>
    ${nativeServices.length ? `
      <section class="section">
        <div class="section-head"><h2>原生集成</h2></div>
        <div class="flat-list">${nativeRows}</div>
      </section>` : ""}
    ${createForm}
    <section class="section">
      <div class="section-head"><h2>托管后端</h2></div>
      ${agents.length ? `<div class="flat-list">${agentRows}</div>` : `<div class="empty">无</div>`}
    </section>
  `;
}

export function bindAgentsView(root: HTMLElement, state: AppState, cb: ViewCb): void {
  root.querySelector<HTMLButtonElement>("#ag-open-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#native-open-setup")?.addEventListener("click", () => navigate({ name: "setup" }));
  root.querySelector<HTMLButtonElement>("#miyu-install-im-btn")?.addEventListener("click", () => {
    void noemaApi
      .setupInstallMiyuIm()
      .then(() => cb.onMutated("已安装 IM 插件"))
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
        return cb.onMutated(`已添加 ${id}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

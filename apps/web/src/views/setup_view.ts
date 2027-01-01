import { noemaApi } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, ICONS } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderSetupView(state: AppState): string {
  const probe = state.setupProbe;
  const job = state.setupJob;
  const chosen = state.setupAgentChoice || "miyu";
  const miyuHost = probe?.miyu.host_installed ?? false;
  const miyuSubos = probe?.miyu.subos_installed ?? false;
  const xlingsOk = probe?.xlings.available ?? false;
  const dsReady = probe?.deepsuki.subos_exists ?? false;
  const dsXlings = probe?.xlings.deepsuki_installed ?? false;

  const miyuInstalled = miyuHost || miyuSubos;
  const miyuXlings = probe?.xlings.miyu_available ?? false;
  const subosPrereqOk = probe?.subos_prereq?.ready ?? true;
  const miyuDetail = miyuHost
    ? `${escapeHtml(probe?.miyu.version || "")}${probe?.miyu.install_source === "xlings" ? " · xlings" : ""}${probe?.miyu.im_installed ? " · im" : ""}`
    : miyuSubos
      ? `SubOS · ${escapeHtml(probe?.miyu.subos_name || "noema-miyu")}${probe?.miyu.im_installed ? " · im" : ""}`
      : miyuXlings
        ? `xlings miyu-agent:miyu ${escapeHtml(probe?.xlings.miyu_version || "")}`
        : "官方脚本";
  const agentCards = [
    `
      <button type="button" class="opt ${chosen === "miyu" ? "selected" : ""}" data-setup-agent="miyu">
        <div class="opt-top">
          <strong>Miyu</strong>
          <span class="muted">${miyuInstalled ? "已安装" : "未安装"}</span>
        </div>
        <div class="muted ellipsis">${miyuDetail}</div>
      </button>`,
    ...(probe?.cli_agents ?? []).map((a) => `
      <button type="button" class="opt ${chosen === a.id ? "selected" : ""}" data-setup-agent="${escapeHtml(a.id)}">
        <div class="opt-top">
          <strong>${escapeHtml(a.label)}</strong>
          <span class="muted">${a.installed ? "已安装" : "未安装"}</span>
        </div>
        <div class="muted ellipsis mono" title="${escapeHtml(a.path || a.command)}">${escapeHtml(a.installed ? a.path : a.command)}</div>
      </button>`),
  ].join("");

  const miyuModeSection =
    chosen === "miyu"
      ? `
        <section class="section">
          <div class="section-head"><h2>部署位置</h2></div>
          <div class="grid-2">
            <label class="radio-opt ${state.setupMiyuMode === "host" ? "selected" : ""}">
              <input type="radio" name="miyu_mode" value="host" ${state.setupMiyuMode === "host" ? "checked" : ""} />
              <div>
                <strong style="color:var(--text);font-size:12.5px">本机</strong>
                <div class="muted">${miyuHost ? "纳管现有" : "~/.local/bin"}</div>
              </div>
            </label>
            <label class="radio-opt ${state.setupMiyuMode === "subos" ? "selected" : ""}">
              <input type="radio" name="miyu_mode" value="subos" ${state.setupMiyuMode === "subos" ? "checked" : ""} />
              <div>
                <strong style="color:var(--text);font-size:12.5px">SubOS 隔离</strong>
                <div class="muted">${miyuSubos ? "noema-miyu 已存在" : !xlingsOk ? "需安装 xlings" : !subosPrereqOk ? "缺少 bwrap/pasta" : "新建 noema-miyu"}</div>
              </div>
            </label>
          </div>
          ${!subosPrereqOk && probe?.subos_prereq?.missing_hint ? `<div class="notice-bar err" style="margin:10px 0 0">${escapeHtml(probe.subos_prereq.missing_hint)}</div>` : ""}
        </section>`
      : "";

  const jobSteps = (job?.steps ?? [])
    .map((s) => {
      const dotCls = s.status === "ok" ? "ok" : s.status === "error" ? "err" : "warn";
      return `<div class="flat-row"><div class="row-lead"><i class="dot ${dotCls}"></i><span class="dim">${escapeHtml(s.detail)}</span></div><span class="row-meta">${escapeHtml(s.status)}</span></div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <div class="page-head-main">
        <h1>开箱配置</h1>
        <span class="tag quiet">默认组合</span>
      </div>
      <button type="button" class="btn btn-ghost btn-sm" id="setup-reprobe">${ICONS.refresh}<span>重新检测</span></button>
    </header>

    <section class="section">
      <div class="section-head"><h2>默认助手</h2></div>
      <div class="grid-2">${agentCards}</div>
    </section>

    ${miyuModeSection}

    <section class="section">
      <div class="section-head">
        <h2>默认协议端</h2>
        <button type="button" class="btn-link" id="setup-more-instances">多实例管理${ICONS.chevron}</button>
      </div>
      <div class="opt selected" style="cursor:default">
        <div class="opt-top">
          <strong>QQ · DeepSuki</strong>
          <span class="muted">${dsReady ? (probe?.deepsuki.running ? "运行中" : "已部署") : dsXlings ? "xlings 已装" : "待安装"}</span>
        </div>
        <div class="muted">${dsReady ? escapeHtml(probe?.deepsuki.subos_name || "noema-qq-deepsuki") : xlingsOk ? `xim:deepsuki-qqnt ${escapeHtml(probe?.xlings.deepsuki_version || "")}` : "未检测到 xlings"}${(probe?.backends?.length ?? 0) > 1 ? ` · 已有 ${probe!.backends.length} 个实例，此处仅管理默认组合` : ""}</div>
      </div>
      ${chosen !== "miyu" && !subosPrereqOk && probe?.subos_prereq?.missing_hint ? `<div class="notice-bar err" style="margin:10px 0 0">${escapeHtml(probe.subos_prereq.missing_hint)}</div>` : ""}
    </section>

    <section class="section">
      <div class="form-foot" style="justify-content:space-between">
        <div class="checks">
          <label class="check"><input type="checkbox" id="setup-deploy-missing" ${state.setupDeployMissing ? "checked" : ""} /> 缺失时自动安装</label>
          <label class="check"><input type="checkbox" id="setup-start-services" ${state.setupStartServices ? "checked" : ""} /> 完成后启动</label>
        </div>
        <button type="button" class="btn btn-sm" id="setup-apply-btn" ${state.setupBusy || job?.running ? "disabled" : ""}>
          ${job?.running || state.setupBusy ? "配置中…" : "应用默认配置"}
        </button>
      </div>
    </section>

    ${job && (job.running || job.steps.length || job.error) ? `
      <section class="section">
        <div class="section-head">
          <h2>进度</h2>
          <span class="muted" style="display:inline-flex;align-items:center;gap:6px">${job.running ? `<span class="spin"></span><span>执行中…</span>` : job.ok ? "已完成" : "失败"}</span>
        </div>
        <div class="flat-list">${jobSteps}</div>
        ${job.error ? `<div class="muted" style="color:var(--err);margin-top:8px">${escapeHtml(job.error)}</div>` : ""}
        ${job.ok ? `
          <div class="actions" style="margin-top:12px">
            <button type="button" class="btn btn-sm" id="setup-open-next">前往管理</button>
            <button type="button" class="btn btn-ghost btn-sm" id="setup-open-agents">查看助手</button>
          </div>` : ""}
      </section>` : ""}
    ${!job?.running && probe?.ready ? `
      <section class="section">
        <div class="notice-bar info" style="margin:0">
          <span>默认环境已就绪，可以直接去扫码登录或查看服务状态</span>
          <button type="button" class="btn btn-sm" id="setup-go-ready">前往服务与环境</button>
        </div>
      </section>` : ""}
  `;
}

export function bindSetupView(root: HTMLElement, state: AppState, cb: ViewCb, startPoll: () => void): void {
  root.querySelector<HTMLButtonElement>("#setup-reprobe")?.addEventListener("click", () => {
    void noemaApi
      .setupProbe()
      .then((probe) => { state.setupProbe = probe; cb.onRerender(); })
      .catch((err) => cb.onError(errorMessage(err)));
  });
  root.querySelector<HTMLButtonElement>("#setup-more-instances")?.addEventListener("click", () => {
    navigate({ name: "services" });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-setup-agent]").forEach((btn) => {
    btn.addEventListener("click", () => { state.setupAgentChoice = btn.dataset.setupAgent || "miyu"; cb.onRerender(); });
  });
  root.querySelectorAll<HTMLInputElement>('input[name="miyu_mode"]').forEach((el) => {
    el.addEventListener("change", () => { state.setupMiyuMode = el.value === "subos" ? "subos" : "host"; cb.onRerender(); });
  });
  root.querySelector<HTMLInputElement>("#setup-deploy-missing")?.addEventListener("change", (ev) => {
    state.setupDeployMissing = (ev.currentTarget as HTMLInputElement).checked;
  });
  root.querySelector<HTMLInputElement>("#setup-start-services")?.addEventListener("change", (ev) => {
    state.setupStartServices = (ev.currentTarget as HTMLInputElement).checked;
  });
  root.querySelector<HTMLButtonElement>("#setup-apply-btn")?.addEventListener("click", () => {
    state.setupBusy = true;
    cb.onRerender();
    void noemaApi
      .setupApply({
        default_agent: state.setupAgentChoice || "miyu",
        miyu_mode: state.setupMiyuMode,
        channel_platform: "qq",
        channel_backend: "deepsuki",
        deepsuki_port: 8301,
        deploy_missing: state.setupDeployMissing,
        start_services: state.setupStartServices,
      })
      .then((job) => {
        state.setupJob = job;
        state.setupBusy = false;
        startPoll();
        cb.onRerender();
      })
      .catch((err) => { state.setupBusy = false; cb.onRerender(); cb.onError(errorMessage(err)); });
  });
  root.querySelector<HTMLButtonElement>("#setup-open-next")?.addEventListener("click", () => {
    const next = state.setupJob?.next_route || "#/services";
    if (next.startsWith("#/services/")) navigate({ name: "service", id: decodeURIComponent(next.slice("#/services/".length)) });
    else if (next === "#/agents") navigate({ name: "agents" });
    else navigate({ name: "services" });
  });
  root.querySelector<HTMLButtonElement>("#setup-open-agents")?.addEventListener("click", () => navigate({ name: "agents" }));
  root.querySelector<HTMLButtonElement>("#setup-go-ready")?.addEventListener("click", () => navigate({ name: "services" }));
}

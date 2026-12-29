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

  const agentCards = [
    `
      <button type="button" class="setup-option ${chosen === "miyu" ? "selected" : ""}" data-setup-agent="miyu">
        <div class="agent-top">
          <strong>Miyu</strong>
          <span class="tag primary">推荐 · 原生 IM</span>
        </div>
        <div class="muted ellipsis">
          ${miyuHost ? `本机 ${escapeHtml(probe?.miyu.version || "")}` : "未安装，自动用官方脚本安装"}
          ${miyuHost && probe?.miyu.im_installed ? " · im 已装" : miyuHost ? " · 待装 im" : ""}
        </div>
      </button>`,
    ...(probe?.cli_agents ?? []).map((a) => `
      <button type="button" class="setup-option ${chosen === a.id ? "selected" : ""}" data-setup-agent="${escapeHtml(a.id)}">
        <div class="agent-top">
          <strong>${escapeHtml(a.label)}</strong>
          <span class="tag ${a.installed ? "ok" : ""}">${a.installed ? "已安装" : "未检测到"}</span>
        </div>
        <div class="muted ellipsis" title="${escapeHtml(a.path || a.command)}">${a.installed ? escapeHtml(a.path) : `由 Noema 桥接（需要 ${escapeHtml(a.command)}）`}</div>
      </button>`),
  ].join("");

  const miyuModeSection =
    chosen === "miyu"
      ? `
        <div class="sub-choice">
          <div class="muted" style="margin-bottom:8px">Miyu 部署方式</div>
          <div class="fields-2">
            <label class="radio-card ${state.setupMiyuMode === "host" ? "selected" : ""}">
              <input type="radio" name="miyu_mode" value="host" ${state.setupMiyuMode === "host" ? "checked" : ""} />
              <div>
                <strong>使用本机 Miyu</strong>
                <div class="muted">${miyuHost ? "直接纳管现有配置与 IM 插件" : "在当前用户 ~/.local/bin 安装"}</div>
              </div>
            </label>
            <label class="radio-card ${state.setupMiyuMode === "subos" ? "selected" : ""}">
              <input type="radio" name="miyu_mode" value="subos" ${state.setupMiyuMode === "subos" ? "checked" : ""} />
              <div>
                <strong>在 SubOS 中隔离部署</strong>
                <div class="muted">${miyuSubos ? "noema-miyu 已部署" : xlingsOk ? "创建 noema-miyu 并跑官方脚本" : "需要先安装 xlings"}</div>
              </div>
            </label>
          </div>
        </div>`
      : "";

  const jobSteps = (job?.steps ?? [])
    .map((s) => {
      const dotCls = s.status === "ok" ? "ok" : s.status === "error" ? "err" : "warn";
      return `<div class="row-item pad"><div class="agent-title"><i class="dot ${dotCls}"></i><span>${escapeHtml(s.detail)}</span></div><span class="tag">${escapeHtml(s.status)}</span></div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <div class="page-head-main">
        <h1>开箱配置</h1>
        <p class="muted">选好助手与消息后端，自动完成检测、安装、插件配置与对接。</p>
      </div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="setup-reprobe">${ICONS.refresh}<span>重新检测</span></button>
      </div>
    </header>

    <section class="block card form-stack">
      <div class="step-head"><span class="step-num">1</span><h2>选择默认助手</h2></div>
      <div class="grid-2">${agentCards}</div>
      ${miyuModeSection}
    </section>

    <section class="block card form-stack">
      <div class="step-head"><span class="step-num">2</span><h2>选择消息平台与后端</h2></div>
      <div class="grid-2">
        <div class="setup-option selected">
          <div class="agent-top">
            <strong>QQ · DeepSuki (OneBot v11)</strong>
            <span class="tag ${dsReady ? "ok" : ""}">${dsReady ? "已部署" : dsXlings ? "xlings 已装" : "待安装"}</span>
          </div>
          <div class="muted">
            ${dsReady
              ? `检测到 noema-qq-deepsuki（${probe?.deepsuki.running ? "运行中" : "已停止"}），可直接纳管并扫码登录`
              : xlingsOk
                ? `可用 xlings 安装 xim:deepsuki-qqnt ${escapeHtml(probe?.xlings.deepsuki_version || "")}`
                : "未检测到 xlings"}
          </div>
        </div>
        <div class="setup-option disabled">
          <div class="agent-top">
            <strong>QQ · NapCat / 其他平台</strong>
            <span class="tag">手动接入</span>
          </div>
          <div class="muted">通过首页「+ 新建连接」接入标准 OneBot v11 服务。</div>
        </div>
      </div>
      <div class="form-foot">
        <div class="checks">
          <label class="check"><input type="checkbox" id="setup-deploy-missing" ${state.setupDeployMissing ? "checked" : ""} /> 缺少组件自动安装</label>
          <label class="check"><input type="checkbox" id="setup-start-services" ${state.setupStartServices ? "checked" : ""} /> 完成后自动启动</label>
        </div>
        <button type="button" class="btn btn-sm" id="setup-apply-btn" ${state.setupBusy || job?.running ? "disabled" : ""}>
          ${job?.running || state.setupBusy ? "正在配置..." : "一键安装并配通"}
        </button>
      </div>
    </section>

    ${job && (job.running || job.steps.length || job.error) ? `
      <section class="block card form-stack">
        <div class="block-head" style="margin-bottom:0">
          <h2>执行进度</h2>
          <span class="tag ${job.ok ? "ok" : job.error ? "err" : ""}">${job.running ? "执行中" : job.ok ? "已完成" : "失败"}</span>
        </div>
        <div class="row-list">${jobSteps}</div>
        ${job.error ? `<div class="muted" style="color:var(--err)">${escapeHtml(job.error)}</div>` : ""}
        ${job.ok ? `
          <div class="actions">
            <button type="button" class="btn btn-sm" id="setup-open-next">前往登录 / 管理</button>
            <button type="button" class="btn btn-ghost btn-sm" id="setup-open-agents">查看助手</button>
          </div>` : ""}
      </section>` : ""}
  `;
}

export function bindSetupView(root: HTMLElement, state: AppState, cb: ViewCb, startPoll: () => void): void {
  root.querySelector<HTMLButtonElement>("#setup-reprobe")?.addEventListener("click", () => {
    void noemaApi
      .setupProbe()
      .then((probe) => {
        state.setupProbe = probe;
        cb.onRerender();
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });

  root.querySelectorAll<HTMLButtonElement>("[data-setup-agent]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.setupAgentChoice = btn.dataset.setupAgent || "miyu";
      cb.onRerender();
    });
  });

  root.querySelectorAll<HTMLInputElement>('input[name="miyu_mode"]').forEach((el) => {
    el.addEventListener("change", () => {
      state.setupMiyuMode = el.value === "subos" ? "subos" : "host";
      cb.onRerender();
    });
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
      .catch((err) => {
        state.setupBusy = false;
        cb.onRerender();
        cb.onError(errorMessage(err));
      });
  });

  root.querySelector<HTMLButtonElement>("#setup-open-next")?.addEventListener("click", () => {
    const next = state.setupJob?.next_route || "#/services";
    if (next.startsWith("#/services/")) {
      navigate({ name: "service", id: decodeURIComponent(next.slice("#/services/".length)) });
    } else if (next === "#/agents") {
      navigate({ name: "agents" });
    } else {
      navigate({ name: "services" });
    }
  });

  root.querySelector<HTMLButtonElement>("#setup-open-agents")?.addEventListener("click", () => {
    navigate({ name: "agents" });
  });
}

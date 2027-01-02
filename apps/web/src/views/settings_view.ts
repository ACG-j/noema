import { noemaApi } from "../api";
import { exportDiagnostics } from "../diagnostics";
import { applyUiScale, type AppState, type UiScale } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, parseCsv, servicePanelBtn } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderSettingsView(state: AppState): string {
  const choices = state.agents;
  const opts = [
    `<option value="">未设定</option>`,
    ...choices.map(
      (a) => `<option value="${escapeHtml(a.id)}" ${a.id === state.settings.default_agent_id ? "selected" : ""}>${escapeHtml(a.id)}${a.enabled ? "" : "（停用）"}</option>`
    ),
  ].join("");

  const seenUrls = new Set<string>();
  const externalLinks = [
    ...state.services.filter((s) => s.admin_url || s.role === "native_agent").map((s) => ({ label: s.label, url: s.admin_url, svc: s })),
    ...state.channels.filter((c) => c.admin_url).map((c) => ({ label: c.id, url: c.admin_url, svc: null })),
    ...state.agents.filter((a) => a.admin_url).map((a) => ({ label: a.id, url: a.admin_url, svc: null })),
  ].filter((item) => {
    const key = item.svc && (item.svc.role === "native_agent" || item.svc.id === "miyu_im") ? `svc:${item.svc.id}` : item.url;
    if (!key || seenUrls.has(key)) return false;
    seenUrls.add(key);
    return true;
  });

  return `
    <header class="page-head">
      <div class="page-head-main"><h1>设置</h1></div>
    </header>

    <section class="section">
      <div class="section-head"><h2>显示与缩放</h2></div>
      <div class="panel form-stack">
        <div class="fields-2">
          <label class="span-2">
            <span>界面缩放</span>
            <select id="settings-ui-scale">
              <option value="auto" ${state.uiScale === "auto" ? "selected" : ""}>自动适配（高分屏自动放大）</option>
              <option value="compact" ${state.uiScale === "compact" ? "selected" : ""}>紧凑（13px）</option>
              <option value="standard" ${state.uiScale === "standard" ? "selected" : ""}>标准（14px）</option>
              <option value="large" ${state.uiScale === "large" ? "selected" : ""}>放大（16px）</option>
              <option value="xlarge" ${state.uiScale === "xlarge" ? "selected" : ""}>超大（18px）</option>
            </select>
            <span class="field-hint">切换立即生效，仅保存在当前浏览器；也可在 Ctrl+K 命令面板中切换。</span>
          </label>
        </div>
      </div>
    </section>

    <section class="section">
    <form id="settings-form" class="panel form-stack">
      <div class="fields-2">
        <label class="span-2">
          <span>默认桥接助手</span>
          <select name="default_agent_id">${opts}</select>
        </label>
        <label class="span-2">
          <span>API Token${state.settings.api_token_set ? "（已启用）" : ""}</span>
          <input name="api_token" type="password" placeholder="留空不修改" />
        </label>
        <label class="check span-2">
          <input type="checkbox" name="clear_token" /> 清空 API Token
        </label>
      </div>
      <details class="adv">
        <summary>CORS 白名单</summary>
        <div class="adv-inner">
          <label class="span-2">
            <span>来源（逗号分隔）</span>
            <input name="cors_origins" value="${escapeHtml(state.settings.cors_origins.join(", "))}" placeholder="https://example.com" />
          </label>
        </div>
      </details>
      <div class="form-foot">
        <button type="submit" class="btn btn-sm">保存</button>
      </div>
    </form>
    </section>

    <section class="section">
      <div class="section-head"><h2>诊断与排障</h2></div>
      <div class="actions">
        <button type="button" class="btn btn-ghost btn-sm" id="settings-diag-btn">导出脱敏诊断 JSON</button>
      </div>
    </section>

    ${externalLinks.length ? `
      <section class="section">
        <div class="section-head"><h2>外部面板</h2></div>
        <div class="actions">
          ${externalLinks.map((x) => (x.svc ? servicePanelBtn(x.svc, x.label) : externalLinkBtn(x.url, x.label))).join("")}
        </div>
      </section>` : ""}
  `;
}

export function bindSettingsView(root: HTMLElement, state: AppState, cb: ViewCb): void {
  root.querySelector<HTMLSelectElement>("#settings-ui-scale")?.addEventListener("change", (ev) => {
    const scale = (ev.currentTarget as HTMLSelectElement).value as UiScale;
    state.uiScale = scale;
    applyUiScale(scale);
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#settings-diag-btn")?.addEventListener("click", () => {
    void exportDiagnostics(state, (msg) => { void cb.onMutated(msg); }, cb.onError);
  });
  root.querySelector<HTMLFormElement>("#settings-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const patch: { default_agent_id?: string; api_token?: string; cors_origins?: string[] } = {
      default_agent_id: String(fd.get("default_agent_id") ?? ""),
      cors_origins: parseCsv(String(fd.get("cors_origins") ?? "")),
    };
    const nextToken = String(fd.get("api_token") ?? "");
    if (fd.get("clear_token") === "on") {
      patch.api_token = "";
    } else if (nextToken.trim()) {
      patch.api_token = nextToken.trim();
    }
    void noemaApi
      .patchSettings(patch)
      .then(() => cb.onMutated("已保存"))
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

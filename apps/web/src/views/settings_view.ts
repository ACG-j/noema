import { noemaApi } from "../api";
import { type AppState } from "../store";
import { errorMessage, escapeHtml, externalLinkBtn, parseCsv } from "../ui";
import type { ViewCb } from "./sessions_view";

export function renderSettingsView(state: AppState): string {
  const choices = state.agents;
  const opts = [
    `<option value="">未设定</option>`,
    ...choices.map(
      (a) => `<option value="${escapeHtml(a.id)}" ${a.id === state.settings.default_agent_id ? "selected" : ""}>${escapeHtml(a.id)}${a.enabled ? "" : "（已停用）"}</option>`
    ),
  ].join("");

  const seenUrls = new Set<string>();
  const externalLinks = [
    ...state.services.filter((s) => s.admin_url).map((s) => ({ label: `${s.label}`, url: s.admin_url })),
    ...state.channels.filter((c) => c.admin_url).map((c) => ({ label: `${c.id}`, url: c.admin_url })),
    ...state.agents.filter((a) => a.admin_url).map((a) => ({ label: `${a.id}`, url: a.admin_url })),
  ].filter((item) => {
    if (seenUrls.has(item.url)) return false;
    seenUrls.add(item.url);
    return true;
  });

  return `
    <header class="page-head">
      <div class="page-head-main">
        <h1>设置</h1>
        <p class="muted">切换默认 AI 助手、控制面访问密码与跨域来源。</p>
      </div>
    </header>

    <form id="settings-form" class="card form-stack block">
      <h2>全局偏好</h2>
      <div class="fields-2">
        <label class="span-2">
          <span>默认桥接 AI 助手</span>
          <select name="default_agent_id">${opts}</select>
        </label>
        <label class="span-2">
          <span>控制面访问密码（API Token）${state.settings.api_token_set ? " · 当前已启用" : " · 当前未设置"}</span>
          <input name="api_token" type="password" placeholder="留空不修改；如需清空请在下方勾选" />
        </label>
        <label class="check span-2">
          <input type="checkbox" name="clear_token" /> 清空现有访问密码
        </label>
      </div>
      <details class="adv">
        <summary>高级设置（CORS 跨域白名单）</summary>
        <div class="adv-inner">
          <label class="span-2">
            <span>允许跨域来源（逗号分隔）</span>
            <input name="cors_origins" value="${escapeHtml(state.settings.cors_origins.join(", "))}" placeholder="https://example.com" />
          </label>
        </div>
      </details>
      <div class="form-foot">
        <span class="muted">保存后立即生效并写入配置文件</span>
        <button type="submit" class="btn btn-sm">保存设置</button>
      </div>
    </form>

    ${externalLinks.length ? `
      <section class="card block form-stack">
        <h2>外部管理面板</h2>
        <div class="actions">
          ${externalLinks.map((x) => externalLinkBtn(x.url, x.label)).join("")}
        </div>
      </section>` : ""}
  `;
}

export function bindSettingsView(root: HTMLElement, cb: ViewCb): void {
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
      .then(() => cb.onMutated("设置已保存"))
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

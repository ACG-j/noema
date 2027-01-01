import { noemaApi } from "../api";
import { exportDiagnostics } from "../diagnostics";
import type { AppState } from "../store";
import { errorMessage, escapeHtml, renderLogLines } from "../ui";
import type { ViewCb } from "./sessions_view";

function filteredLogs(state: AppState) {
  const q = state.logQuery.trim().toLowerCase();
  return state.logs
    .filter((l) => state.logLevel === "all" || l.level === state.logLevel)
    .filter((l) => state.logSource === "all" || l.source === state.logSource)
    .filter((l) => !q || l.message.toLowerCase().includes(q) || l.source.toLowerCase().includes(q))
    .slice(-250)
    .reverse();
}

export function renderLogsView(state: AppState): string {
  const sources = Array.from(new Set(state.logs.map((l) => l.source))).sort();
  if (state.logSource !== "all" && !sources.includes(state.logSource)) {
    sources.unshift(state.logSource);
  }
  return `
    <header class="page-head">
      <h1>日志</h1>
      <div class="actions">
        <div class="seg">
          <button type="button" class="${state.logMode === "activity" ? "active" : ""}" data-log-mode="activity">活动</button>
          <button type="button" class="${state.logMode === "raw" ? "active" : ""}" data-log-mode="raw">原始</button>
        </div>
        <button type="button" class="btn btn-ghost btn-sm" id="logs-diag-btn">导出诊断</button>
        <button type="button" class="btn btn-ghost btn-sm" id="log-pause-btn">${state.logPaused ? "继续" : "暂停"}</button>
        <button type="button" class="btn btn-danger btn-sm" id="log-clear-btn">清空</button>
      </div>
    </header>

    <section class="section">
      <div class="toolbar">
        <div class="actions">
          <div class="seg">
            ${["all", "info", "warn", "error"]
              .map((lv) => `<button type="button" class="${state.logLevel === lv ? "active" : ""}" data-log-lvl="${lv}">${lv === "all" ? "全部" : lv === "info" ? "信息" : lv === "warn" ? "提示" : "报错"}</button>`)
              .join("")}
          </div>
          <select id="log-source" aria-label="日志来源">
            <option value="all" ${state.logSource === "all" ? "selected" : ""}>全部来源</option>
            ${sources.map((s) => `<option value="${escapeHtml(s)}" ${state.logSource === s ? "selected" : ""}>${escapeHtml(s)}</option>`).join("")}
          </select>
        </div>
        <input id="log-search" type="search" value="${escapeHtml(state.logQuery)}" placeholder="筛选…" />
      </div>
      <div id="log-feed-list" class="log-feed log-scroll">${renderLogLines(filteredLogs(state), state.logMode)}</div>
    </section>
  `;
}

export function bindLogsView(root: HTMLElement, state: AppState, cb: ViewCb): void {
  root.querySelectorAll<HTMLButtonElement>("[data-log-mode]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.logMode = btn.dataset.logMode === "raw" ? "raw" : "activity";
      cb.onRerender();
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-log-lvl]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.logLevel = btn.dataset.logLvl ?? "all";
      cb.onRerender();
    });
  });
  root.querySelector<HTMLSelectElement>("#log-source")?.addEventListener("change", (ev) => {
    state.logSource = (ev.currentTarget as HTMLSelectElement).value || "all";
    cb.onRerender();
  });
  root.querySelector<HTMLInputElement>("#log-search")?.addEventListener("input", (ev) => {
    state.logQuery = (ev.currentTarget as HTMLInputElement).value;
    const list = root.querySelector("#log-feed-list");
    if (list) list.innerHTML = renderLogLines(filteredLogs(state), state.logMode);
  });
  root.querySelector<HTMLButtonElement>("#logs-diag-btn")?.addEventListener("click", () => {
    void exportDiagnostics(state, (msg) => { void cb.onMutated(msg); }, cb.onError);
  });
  root.querySelector<HTMLButtonElement>("#log-pause-btn")?.addEventListener("click", () => {
    state.logPaused = !state.logPaused;
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#log-clear-btn")?.addEventListener("click", () => {
    void noemaApi.clearLogs().then(() => { state.logs = []; cb.onRerender(); }).catch((err) => cb.onError(errorMessage(err)));
  });
}

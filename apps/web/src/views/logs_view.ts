import { noemaApi } from "../api";
import type { AppState } from "../store";
import { errorMessage, escapeHtml, formatTime } from "../ui";
import type { ViewCallbacks } from "./channels_view";

const LEVELS = [
  { id: "all", label: "全部" },
  { id: "info", label: "信息" },
  { id: "warn", label: "警告" },
  { id: "error", label: "错误" },
];

export function renderLogsView(state: AppState): string {
  const q = state.logQuery.trim().toLowerCase();
  const filtered = state.logs
    .filter((l) => state.logLevel === "all" || l.level === state.logLevel)
    .filter((l) => !q || l.message.toLowerCase().includes(q) || l.source.toLowerCase().includes(q))
    .slice(-200)
    .reverse();

  return `
    <section class="page-head">
      <div>
        <h1>实时日志</h1>
        <p class="muted">${state.wsConnected ? "正在通过 WebSocket 实时接收事件" : "当前未连上实时流，每 5 秒自动刷新一次"}</p>
      </div>
      <div class="row-actions">
        <button type="button" class="btn btn-ghost btn-sm" id="log-pause-btn">${state.logPaused ? "继续接收" : "暂停滚动"}</button>
        <button type="button" class="btn btn-danger btn-sm" id="log-clear-btn">清空</button>
      </div>
    </section>

    <section class="card form-stack">
      <div class="toolbar">
        <div class="chips">
          ${LEVELS.map((lv) => `<button type="button" class="chip-btn ${state.logLevel === lv.id ? "active" : ""}" data-log-lvl="${lv.id}">${lv.label}</button>`).join("")}
        </div>
        <input id="log-search" type="search" value="${escapeHtml(state.logQuery)}" placeholder="搜索来源或内容..." />
      </div>
      <div class="log-box">
        ${filtered.map((l) => `
          <div class="log-row ${escapeHtml(l.level)}">
            <span class="muted mono">${formatTime(l.timestamp_ms)}</span>
            <span class="log-lvl">${escapeHtml(l.level)}</span>
            <span class="log-src mono">${escapeHtml(l.source)}</span>
            <span class="log-msg">${escapeHtml(l.message)}</span>
          </div>`).join("") || `<div class="empty">暂无匹配的日志。</div>`}
      </div>
    </section>
  `;
}

export function bindLogsView(root: HTMLElement, state: AppState, cb: ViewCallbacks): void {
  root.querySelectorAll<HTMLButtonElement>("[data-log-lvl]").forEach((btn) => {
    btn.addEventListener("click", () => {
      state.logLevel = btn.dataset.logLvl ?? "all";
      cb.onRerender();
    });
  });
  root.querySelector<HTMLInputElement>("#log-search")?.addEventListener("input", (ev) => {
    state.logQuery = (ev.currentTarget as HTMLInputElement).value;
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#log-pause-btn")?.addEventListener("click", () => {
    state.logPaused = !state.logPaused;
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#log-clear-btn")?.addEventListener("click", () => {
    void noemaApi
      .clearLogs()
      .then(() => {
        state.logs = [];
        cb.onRerender();
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

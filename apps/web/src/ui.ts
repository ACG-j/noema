import type { ChannelRuntimeState, LogEntry } from "./api";

export function escapeHtml(raw: string): string {
  return raw
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;")
    .replaceAll("'", "&#39;");
}

export function errorMessage(err: unknown): string {
  return err instanceof Error ? err.message : String(err);
}

export function parseCsv(raw: string): string[] {
  return raw
    .split(/[,\n]/)
    .map((s) => s.trim())
    .filter(Boolean);
}

export function safeHttpUrl(raw: string): string | null {
  const trimmed = raw.trim();
  if (!trimmed) return null;
  try {
    const u = new URL(trimmed);
    return u.protocol === "http:" || u.protocol === "https:" ? u.toString() : null;
  } catch {
    return null;
  }
}

export function formatTime(ms: number): string {
  const d = new Date(ms);
  return `${String(d.getHours()).padStart(2, "0")}:${String(d.getMinutes()).padStart(2, "0")}:${String(d.getSeconds()).padStart(2, "0")}`;
}

export function formatUptime(startedAtMs: number): string {
  if (!startedAtMs) return "-";
  const sec = Math.max(0, Math.floor((Date.now() - startedAtMs) / 1000));
  if (sec < 60) return `${sec} 秒`;
  const min = Math.floor(sec / 60);
  if (min < 60) return `${min} 分钟`;
  const hr = Math.floor(min / 60);
  if (hr < 48) return `${hr} 小时`;
  return `${Math.floor(hr / 24)} 天`;
}

export function statusDot(rt: ChannelRuntimeState | undefined, enabled: boolean): { cls: string; text: string } {
  if (!enabled) return { cls: "off", text: "已停用" };
  if (!rt) return { cls: "off", text: "未启动" };
  if (rt.mode === "miyu_forward") {
    if (rt.connected && rt.upstream_connected) return { cls: "ok", text: "转发中" };
    return { cls: "warn", text: rt.connected ? "上游断开" : "未连接" };
  }
  return rt.connected ? { cls: "ok", text: "在线" } : { cls: "warn", text: "未连接" };
}

export function externalLinkBtn(rawUrl: string, label = "原厂面板"): string {
  const href = safeHttpUrl(rawUrl);
  if (!href) return "";
  return `<a class="btn btn-ghost btn-sm" href="${escapeHtml(href)}" target="_blank" rel="noopener noreferrer">${escapeHtml(label)} ↗</a>`;
}

export function renderLogLines(entries: LogEntry[], mode: "activity" | "raw"): string {
  const visible = mode === "activity"
    ? entries.filter((l) => l.level !== "debug")
    : entries;
  if (visible.length === 0) {
    return `<div class="empty">暂无运行记录</div>`;
  }
  if (mode === "raw") {
    return visible
      .map(
        (l) => `<div class="log-raw ${escapeHtml(l.level)}"><span class="log-ts">${formatTime(l.timestamp_ms)}</span><span class="log-tag">${escapeHtml(l.level.toUpperCase())}</span><span class="log-src">${escapeHtml(l.source)}</span><span class="log-text">${escapeHtml(l.message)}</span></div>`
      )
      .join("");
  }
  return visible
    .map(
      (l) => `<div class="log-item"><span class="log-ts">${formatTime(l.timestamp_ms)}</span><div class="log-body"><div class="log-main ${l.level === "error" ? "is-err" : ""}">${escapeHtml(l.message)}</div><div class="log-sub">${escapeHtml(l.source)}${l.level === "warn" ? " · 提示" : l.level === "error" ? " · 出错" : ""}</div></div></div>`
    )
    .join("");
}

export const GEAR_SVG = `<svg width="16" height="16" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.8" stroke-linecap="round" stroke-linejoin="round"><circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.604.852.997 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/></svg>`;

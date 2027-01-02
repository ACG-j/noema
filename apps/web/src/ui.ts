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
  return rt.connected ? { cls: "ok", text: "在线" } : { cls: "warn", text: "未连接" };
}

const icon = (d: string, size = 16) =>
  `<svg class="svg-ico" width="${size}" height="${size}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round" aria-hidden="true">${d}</svg>`;

export const ICONS = {
  home: icon(`<path d="M3 10.5 12 3l9 7.5"/><path d="M5.5 9.5V20a1 1 0 0 0 1 1h11a1 1 0 0 0 1-1V9.5"/>`),
  setup: icon(`<path d="M12 3l1.9 4.6L18.5 9.5l-4.6 1.9L12 16l-1.9-4.6L5.5 9.5l4.6-1.9L12 3z"/><path d="M19 16l.8 1.9L21.7 18.7l-1.9.8L19 21.4l-.8-1.9-1.9-.8 1.9-.8L19 16z"/>`),
  services: icon(`<rect x="3" y="4" width="18" height="6" rx="1.5"/><rect x="3" y="14" width="18" height="6" rx="1.5"/><path d="M7 7h.01M7 17h.01"/>`),
  sessions: icon(`<path d="M21 12a8 8 0 0 1-8 8H7l-4 3 1.3-4.6A8 8 0 1 1 21 12z"/>`),
  agents: icon(`<rect x="4" y="8" width="16" height="12" rx="3"/><path d="M12 8V4M9 4h6M9 14h.01M15 14h.01"/>`),
  logs: icon(`<path d="M4 17l6-5-6-5M12 19h8"/>`),
  settings: icon(`<circle cx="12" cy="12" r="3"/><path d="M19.4 15a1.65 1.65 0 0 0 .33 1.82l.06.06a2 2 0 1 1-2.83 2.83l-.06-.06a1.65 1.65 0 0 0-1.82-.33 1.65 1.65 0 0 0-1 1.51V21a2 2 0 1 1-4 0v-.09A1.65 1.65 0 0 0 9 19.4a1.65 1.65 0 0 0-1.82.33l-.06.06a2 2 0 1 1-2.83-2.83l.06-.06a1.65 1.65 0 0 0 .33-1.82 1.65 1.65 0 0 0-1.51-1H3a2 2 0 1 1 0-4h.09A1.65 1.65 0 0 0 4.6 9a1.65 1.65 0 0 0-.33-1.82l-.06-.06a2 2 0 1 1 2.83-2.83l.06.06a1.65 1.65 0 0 0 1.82.33H9a1.65 1.65 0 0 0 1-1.51V3a2 2 0 1 1 4 0v.09a1.65 1.65 0 0 0 1 1.51 1.65 1.65 0 0 0 1.82-.33l.06-.06a2 2 0 1 1 2.83 2.83l-.06.06a1.65 1.65 0 0 0-.33 1.82V9c.26.604.852.997 1.51 1H21a2 2 0 1 1 0 4h-.09a1.65 1.65 0 0 0-1.51 1z"/>`),
  search: icon(`<circle cx="11" cy="11" r="7"/><path d="m20 20-3.5-3.5"/>`, 14),
  ext: icon(`<path d="M14 5h5v5"/><path d="M10 14 19 5"/><path d="M19 14v5a1 1 0 0 1-1 1H6a1 1 0 0 1-1-1V6a1 1 0 0 1 1-1h5"/>`, 13),
  chevron: icon(`<path d="m9 18 6-6-6-6"/>`, 14),
  back: icon(`<path d="m15 18-6-6 6-6"/>`, 14),
  refresh: icon(`<path d="M21 12a9 9 0 1 1-2.64-6.36"/><path d="M21 3v6h-6"/>`, 13),
  arrow: icon(`<path d="M5 12h14"/><path d="m12 5 7 7-7 7"/>`, 14),
  swap: icon(`<path d="m7 16-4-4 4-4"/><path d="M3 12h18"/><path d="m17 8 4 4-4 4"/>`, 14),
};

export const GEAR_SVG = ICONS.settings;

export function externalLinkBtn(rawUrl: string, label = "原厂面板"): string {
  const href = safeHttpUrl(rawUrl);
  if (!href) return "";
  return `<a class="btn btn-ghost btn-sm" href="${escapeHtml(href)}" target="_blank" rel="noopener noreferrer">${escapeHtml(label)}${ICONS.ext}</a>`;
}

export function servicePanelBtn(
  svc: { id: string; role: string; admin_url: string },
  label = "面板"
): string {
  if (svc.role === "native_agent" || svc.id === "miyu_im") {
    return `<button type="button" class="btn btn-ghost btn-sm" data-open-service-panel="${escapeHtml(svc.id)}">${escapeHtml(label)}${ICONS.ext}</button>`;
  }
  return externalLinkBtn(svc.admin_url, label);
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

import type { ChannelRuntimeState } from "./api";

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
  const hh = String(d.getHours()).padStart(2, "0");
  const mm = String(d.getMinutes()).padStart(2, "0");
  const ss = String(d.getSeconds()).padStart(2, "0");
  return `${hh}:${mm}:${ss}`;
}

export function channelStatusPill(rt: ChannelRuntimeState | undefined, enabled: boolean): string {
  if (!enabled) return `<span class="pill off"><i class="dot"></i>已停用</span>`;
  if (!rt) return `<span class="pill"><i class="dot"></i>未启动</span>`;
  if (rt.mode === "miyu_forward") {
    if (rt.connected && rt.upstream_connected) return `<span class="pill ok"><i class="dot"></i>转发中</span>`;
    if (rt.connected) return `<span class="pill warn"><i class="dot"></i>上游断开</span>`;
    return `<span class="pill warn"><i class="dot"></i>重连中</span>`;
  }
  return rt.connected
    ? `<span class="pill ok"><i class="dot"></i>在线</span>`
    : `<span class="pill warn"><i class="dot"></i>等待连接</span>`;
}

export function externalLinkBtn(rawUrl: string, label = "打开原厂面板"): string {
  const href = safeHttpUrl(rawUrl);
  if (!href) return "";
  return `<a class="btn btn-ghost btn-sm" href="${escapeHtml(href)}" target="_blank" rel="noopener noreferrer">${escapeHtml(label)} ↗</a>`;
}

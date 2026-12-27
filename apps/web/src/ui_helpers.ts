import type { ChannelRuntimeState } from "./api";

export function escapeHtml(text: string): string {
  return text
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;");
}

export function parseCsv(raw: string): string[] {
  return raw
    .split(/[\n,]+/)
    .map((s) => s.trim())
    .filter((s) => s.length > 0);
}

export function formatTime(timestampMs: number): string {
  if (!timestampMs) return "--:--:--";
  const d = new Date(timestampMs);
  const pad = (n: number) => String(n).padStart(2, "0");
  return `${pad(d.getHours())}:${pad(d.getMinutes())}:${pad(d.getSeconds())}`;
}

export function channelLedHtml(state: ChannelRuntimeState | undefined, enabled: boolean): string {
  if (!enabled) {
    return `<span class="led-wrap"><span class="led off"></span>停用</span>`;
  }
  if (state?.connected) {
    const extra =
      state.mode === "miyu_forward"
        ? ` · 转发:${state.upstream_connected ? "在线" : "断连"}`
        : "";
    return `<span class="led-wrap ok"><span class="led on"></span>在线${escapeHtml(extra)}</span>`;
  }
  if (state?.active) {
    return `<span class="led-wrap warn"><span class="led wait"></span>重连中</span>`;
  }
  return `<span class="led-wrap warn"><span class="led wait"></span>未连接</span>`;
}

export function errorMessage(err: unknown): string {
  return err instanceof Error ? err.message : String(err);
}

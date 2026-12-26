import "./style.css";
import { noemaApi, type AgentConfig, type ChannelConfig, type StatusSnapshot } from "./api";

const root = document.querySelector<HTMLDivElement>("#app")!;

function escapeHtml(text: string): string {
  return text
    .replaceAll("&", "&amp;")
    .replaceAll("<", "&lt;")
    .replaceAll(">", "&gt;")
    .replaceAll('"', "&quot;");
}

function render(
  status: StatusSnapshot | null,
  channels: ChannelConfig[],
  agents: AgentConfig[],
  error: string | null
): void {
  const healthBadge = error
    ? `<span class="badge err">未连接后端</span>`
    : `<span class="badge ok">已连接 v${escapeHtml(status?.version ?? "0.1.0")}</span>`;

  const channelsHtml = channels
    .map(
      (c) => `
      <div class="item">
        <div>
          <strong>${escapeHtml(c.id)}</strong>
          <div class="muted">${escapeHtml(c.protocol)} · ${escapeHtml(c.driver)} · subos: ${escapeHtml(c.subos_name || "none")}</div>
        </div>
        <span class="badge ${c.enabled ? "ok" : ""}">${c.enabled ? "启用" : "停用"}</span>
      </div>`
    )
    .join("");

  const agentsHtml = agents
    .map(
      (a) => `
      <div class="item">
        <div>
          <strong>${escapeHtml(a.id)}</strong>
          <div class="muted">${escapeHtml(a.kind)} · 绑定: ${escapeHtml(a.bind_channels.join(", ") || "未绑定")}</div>
        </div>
        <span class="badge ${a.enabled ? "ok" : ""}">${a.enabled ? "启用" : "停用"}</span>
      </div>`
    )
    .join("");

  root.innerHTML = `
    <main class="shell">
      <header>
        <div>
          <h1 style="margin:0;font-size:1.45rem;">Noema 控制台</h1>
          <div class="muted">C++26 Core + RESTful /api/v1 + xlings SubOS</div>
        </div>
        <div style="display:flex;align-items:center;gap:0.75rem;">
          ${healthBadge}
          <button id="refresh-btn" type="button">刷新状态</button>
        </div>
      </header>

      ${error ? `<section class="card" style="margin-bottom:1rem;border-color:#7f1d1d;"><strong>连接错误：</strong>${escapeHtml(error)}</section>` : ""}

      <section class="grid">
        <div class="card">
          <h2>运行概览</h2>
          <div class="item"><span>监听地址</span><span>${escapeHtml(status ? `${status.listen_host}:${status.listen_port}` : "-")}</span></div>
          <div class="item"><span>消息通道</span><span>${status?.channel_count ?? 0}</span></div>
          <div class="item"><span>已配置 Agent</span><span>${status?.agent_count ?? 0}</span></div>
          <div class="item"><span>活跃会话</span><span>${status?.active_sessions ?? 0}</span></div>
        </div>

        <div class="card">
          <h2>消息通道 (Channels / SubOS)</h2>
          ${channelsHtml || `<div class="muted">暂无配置</div>`}
        </div>

        <div class="card">
          <h2>Agent 驱动</h2>
          ${agentsHtml || `<div class="muted">暂无配置</div>`}
        </div>
      </section>
    </main>
  `;

  root.querySelector<HTMLButtonElement>("#refresh-btn")?.addEventListener("click", () => {
    void loadDashboard();
  });
}

async function loadDashboard(): Promise<void> {
  try {
    const [, status, channels, agents] = await Promise.all([
      noemaApi.health(),
      noemaApi.status(),
      noemaApi.channels(),
      noemaApi.agents(),
    ]);
    render(status, channels, agents, null);
  } catch (err) {
    render(null, [], [], err instanceof Error ? err.message : String(err));
  }
}

void loadDashboard();

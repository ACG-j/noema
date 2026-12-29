import { noemaApi } from "../api";
import { navigate, type AppState } from "../store";
import { errorMessage, escapeHtml, GEAR_SVG } from "../ui";

export interface ViewCb {
  onMutated: (msg: string) => Promise<void>;
  onError: (msg: string) => void;
  onRerender: () => void;
}

export function renderSessionsView(state: AppState): string {
  const chRows = state.channels
    .map((ch) => {
      const rules: string[] = [];
      if (ch.require_mention_in_group) rules.push("群聊需 @");
      if (ch.allow_groups.length) rules.push(`允许 ${ch.allow_groups.length} 个群`);
      if (ch.allow_users.length) rules.push(`允许 ${ch.allow_users.length} 个用户`);
      if (ch.trigger_prefixes.length) rules.push(`前缀 ${ch.trigger_prefixes.join(" / ")}`);
      return `
        <div class="row-item">
          <div>
            <strong>${escapeHtml(ch.id)}</strong>
            <div class="muted">${escapeHtml(rules.join(" · ") || "不限制群聊和私聊")}</div>
          </div>
          <div class="actions">
            <label class="check">
              <input type="checkbox" data-sess-mention="${escapeHtml(ch.id)}" ${ch.require_mention_in_group ? "checked" : ""} />
              群聊需 @
            </label>
            <button type="button" class="icon-btn" title="详细规则" data-open-channel="${escapeHtml(ch.id)}">${GEAR_SVG}</button>
          </div>
        </div>`;
    })
    .join("");

  const sessRows = state.sessions
    .map(
      (s) => `
      <div class="row-item pad">
        <div>
          <strong class="mono">${escapeHtml(s.key)}</strong>
          <div class="muted mono">${escapeHtml(s.session_id)}</div>
        </div>
        <button type="button" class="btn btn-ghost btn-sm" data-reset-sess="${escapeHtml(s.key)}">重置</button>
      </div>`
    )
    .join("");

  return `
    <header class="page-head">
      <div class="page-head-main">
        <h1>会话设置</h1>
        <p class="muted">管理各个连接的群聊/私聊触发规则，或清空已有对话上下文。</p>
      </div>
    </header>

    <section class="block card">
      <div class="block-head"><h2>连接规则</h2></div>
      ${chRows || `<div class="empty">还没有连接，先回首页添加一个。</div>`}
    </section>

    <section class="block card">
      <div class="block-head"><h2>活跃会话 (${state.sessions.length})</h2></div>
      <div class="row-list">${sessRows || `<div class="empty">当前没有正在进行的对话。</div>`}</div>
    </section>
  `;
}

export function bindSessionsView(root: HTMLElement, cb: ViewCb): void {
  root.querySelectorAll<HTMLButtonElement>("[data-open-channel]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "channel", id: btn.dataset.openChannel! }));
  });
  root.querySelectorAll<HTMLInputElement>("[data-sess-mention]").forEach((box) => {
    box.addEventListener("change", () => {
      const id = box.dataset.sessMention!;
      void noemaApi
        .patchChannel(id, { require_mention_in_group: box.checked })
        .then(() => cb.onMutated(`已更新 ${id} 的群聊 @ 规则`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-reset-sess]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.resetSess!;
      void noemaApi
        .deleteSession(key)
        .then(() => cb.onMutated(`已重置对话 ${key}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
}

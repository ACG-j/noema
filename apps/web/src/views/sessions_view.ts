import { noemaApi } from "../api";
import { navigate, resolveSessionLabel, type AppState } from "../store";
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
      if (ch.require_mention_in_group) rules.push("需 @");
      if (ch.allow_groups.length) rules.push(`${ch.allow_groups.length} 群`);
      if (ch.allow_users.length) rules.push(`${ch.allow_users.length} 用户`);
      if (ch.trigger_prefixes.length) rules.push(ch.trigger_prefixes.join(" / "));
      return `
        <div class="flat-row">
          <div class="row-text">
            <div class="row-title">${escapeHtml(ch.id)}</div>
            <div class="row-sub">${escapeHtml(rules.join(" · ") || "无限制")}</div>
          </div>
          <div class="actions">
            <label class="check">
              <input type="checkbox" data-sess-mention="${escapeHtml(ch.id)}" ${ch.require_mention_in_group ? "checked" : ""} />
              需 @
            </label>
            <button type="button" class="icon-btn" title="规则" data-open-channel="${escapeHtml(ch.id)}">${GEAR_SVG}</button>
          </div>
        </div>`;
    })
    .join("");

  const sessRows = state.sessions
    .map((s) => {
      const friendly = resolveSessionLabel(state, s.key);
      return `
      <div class="flat-row">
        <div class="row-text col">
          <div class="row-title ${friendly ? "" : "mono"}">${escapeHtml(friendly || s.key)}</div>
          <div class="row-sub mono">${escapeHtml(friendly ? `${s.key} · ${s.session_id}` : s.session_id)}</div>
        </div>
        <button type="button" class="btn btn-ghost btn-sm" data-reset-sess="${escapeHtml(s.key)}">重置</button>
      </div>`;
    })
    .join("");

  return `
    <header class="page-head">
      <h1>会话</h1>
    </header>

    <section class="section">
      <div class="section-head"><h2>触发规则</h2></div>
      ${chRows ? `<div class="flat-list">${chRows}</div>` : `<div class="empty">无连接</div>`}
    </section>

    <section class="section">
      <div class="section-head">
        <div class="section-title"><h2>活跃会话</h2><span>${state.sessions.length}</span></div>
      </div>
      ${sessRows ? `<div class="flat-list">${sessRows}</div>` : `<div class="empty">无</div>`}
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
        .then(() => cb.onMutated(`已更新 ${id}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
  root.querySelectorAll<HTMLButtonElement>("[data-reset-sess]").forEach((btn) => {
    btn.addEventListener("click", () => {
      const key = btn.dataset.resetSess!;
      void noemaApi
        .deleteSession(key)
        .then(() => cb.onMutated(`已重置 ${key}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
}

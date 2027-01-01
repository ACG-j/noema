import { getApiToken, noemaApi, setApiToken } from "./api";
import type { AppState } from "./store";
import { errorMessage, escapeHtml } from "./ui";

export interface ModalDeps {
  refreshAll: (includeProbe?: boolean) => Promise<boolean>;
  reconnectWsNow: () => void;
  onUnlocked: () => void;
  onNotice: (kind: "ok" | "err", msg: string) => void;
  onRerender: () => void;
}

export function renderCreateModal(state: AppState): string {
  if (!state.showCreateModal) return "";
  const drivers = state.capabilities.channel_drivers;
  return `
    <div class="modal-bg" data-modal-close="create">
      <form id="create-conn-form" class="modal card form-stack">
        <div class="block-head"><h2>新建连接</h2><button type="button" class="btn-link" id="create-conn-cancel">取消</button></div>
        <div class="fields-2">
          <label><span>连接名称</span><input name="id" required placeholder="例如：qq_main" /></label>
          <label><span>平台类型</span><select name="driver" id="modal-driver-select">${drivers.map((d) => `<option value="${escapeHtml(d.driver)}" data-ep="${escapeHtml(d.default_endpoint)}">${escapeHtml(d.label)}</option>`).join("")}</select></label>
          <label class="span-2"><span>连接地址</span><input name="endpoint" id="modal-ep-input" required value="${escapeHtml(drivers[0]?.default_endpoint ?? "ws://127.0.0.1:5701")}" /></label>
        </div>
        <details class="adv"><summary>高级选项</summary><div class="adv-inner"><label><span>Access Token</span><input name="access_token" type="password" placeholder="留空无密码" /></label><label><span>原厂面板地址</span><input name="admin_url" placeholder="http://127.0.0.1:6099" /></label></div></details>
        <div class="form-foot"><label class="check"><input type="checkbox" name="require_mention_in_group" checked /> 群聊需 @</label><button type="submit" class="btn btn-sm">创建并启用</button></div>
      </form>
    </div>`;
}

export function renderTokenModal(state: AppState): string {
  if (!state.showTokenModal) return "";
  return `
    <div class="modal-bg" data-modal-close="token">
      <form id="token-form" class="modal card form-stack">
        <div class="block-head"><h2>访问密码</h2>${state.authRequired ? "" : `<button type="button" class="btn-link" id="token-cancel">关闭</button>`}</div>
        <p class="muted">输入后端配置的 <code>api_token</code> 以解锁控制面。</p>
        ${state.tokenError ? `<div class="notice-bar err" style="margin:0">${escapeHtml(state.tokenError)}</div>` : ""}
        <input id="token-input" type="password" value="${escapeHtml(getApiToken())}" placeholder="留空表示无密码" />
        <div class="form-foot">
          <button type="button" class="btn btn-ghost btn-sm" id="token-clear">清除</button>
          <button type="submit" class="btn btn-sm">保存并连接</button>
        </div>
      </form>
    </div>`;
}

export function bindModals(root: HTMLElement, state: AppState, deps: ModalDeps): void {
  root.querySelectorAll<HTMLElement>("[data-modal-close]").forEach((bg) => {
    bg.addEventListener("mousedown", (ev) => {
      if (ev.target !== bg) return;
      if (bg.dataset.modalClose === "create") {
        state.showCreateModal = false;
        deps.onRerender();
      } else if (bg.dataset.modalClose === "token" && !state.authRequired) {
        state.showTokenModal = false;
        state.tokenError = "";
        deps.onRerender();
      }
    });
  });

  root.querySelector<HTMLButtonElement>("#create-conn-cancel")?.addEventListener("click", () => {
    state.showCreateModal = false;
    deps.onRerender();
  });
  root.querySelector<HTMLSelectElement>("#modal-driver-select")?.addEventListener("change", (ev) => {
    const ep = (ev.currentTarget as HTMLSelectElement).selectedOptions[0]?.dataset.ep ?? "";
    const input = root.querySelector<HTMLInputElement>("#modal-ep-input");
    if (ep && input) input.value = ep;
  });
  root.querySelector<HTMLFormElement>("#create-conn-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const id = String(fd.get("id") ?? "").trim();
    void noemaApi
      .createChannel({
        id,
        protocol: "onebot_v11",
        driver: String(fd.get("driver") ?? "deepsuki"),
        endpoint: String(fd.get("endpoint") ?? "").trim(),
        access_token: String(fd.get("access_token") ?? "").trim(),
        admin_url: String(fd.get("admin_url") ?? "").trim(),
        require_mention_in_group: fd.get("require_mention_in_group") === "on",
        enabled: true,
      })
      .then(async () => {
        state.showCreateModal = false;
        await deps.refreshAll(false);
        deps.onNotice("ok", `已创建连接 ${id}`);
      })
      .catch((err) => deps.onNotice("err", errorMessage(err)));
  });

  root.querySelector<HTMLButtonElement>("#token-cancel")?.addEventListener("click", () => {
    state.showTokenModal = false;
    state.tokenError = "";
    deps.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#token-clear")?.addEventListener("click", () => {
    setApiToken("");
    state.tokenError = "";
    void deps.refreshAll(true).then((ok) => {
      if (ok) { state.showTokenModal = false; deps.reconnectWsNow(); deps.onUnlocked(); deps.onRerender(); }
      else { state.tokenError = "当前后端需要有效 API Token"; deps.onRerender(); }
    });
  });
  root.querySelector<HTMLFormElement>("#token-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    setApiToken(root.querySelector<HTMLInputElement>("#token-input")?.value ?? "");
    state.tokenError = "";
    void deps.refreshAll(true).then((ok) => {
      if (ok) {
        state.showTokenModal = false;
        deps.reconnectWsNow();
        deps.onUnlocked();
        deps.onNotice("ok", "已解锁并刷新");
      } else if (state.authRequired) {
        state.tokenError = "API Token 不正确，请重新输入";
        deps.onRerender();
      }
    });
  });
}

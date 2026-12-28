import { noemaApi, type ChannelConfig } from "../api";
import {
  boundAgentsForChannel,
  channelDriverInfo,
  navigate,
  runtimeStateFor,
  type AppState,
} from "../store";
import { channelStatusPill, errorMessage, escapeHtml, externalLinkBtn } from "../ui";

export interface ViewCallbacks {
  onMutated: (msg: string) => Promise<void>;
  onError: (msg: string) => void;
  onRerender: () => void;
}

export function renderChannelsView(state: AppState): string {
  const drivers = state.capabilities.channel_drivers;
  const driverOpts = drivers
    .map((d) => `<option value="${escapeHtml(d.driver)}" data-ep="${escapeHtml(d.default_endpoint)}">${escapeHtml(d.label)}</option>`)
    .join("");

  const createBox = state.showCreateChannel
    ? `
      <form id="ch-create-form" class="card form-stack">
        <div class="section-head">
          <h2>添加消息平台</h2>
          <button type="button" class="btn btn-ghost btn-sm" id="ch-create-cancel">取消</button>
        </div>
        <div class="fields-2">
          <label>
            <span>平台名称（ID）</span>
            <input name="id" required placeholder="例如：qq_main" />
          </label>
          <label>
            <span>平台类型</span>
            <select name="driver" id="ch-driver-select">${driverOpts}</select>
          </label>
          <label class="span-2">
            <span>连接地址</span>
            <input name="endpoint" id="ch-endpoint-input" required value="${escapeHtml(drivers[0]?.default_endpoint ?? "ws://127.0.0.1:3001")}" placeholder="ws://127.0.0.1:5701 或 wss://..." />
          </label>
        </div>
        <details class="advanced">
          <summary>高级选项（鉴权、白名单、原厂面板地址）</summary>
          <div class="fields-2 adv-body">
            <label><span>Access Token</span><input name="access_token" placeholder="留空表示无密码" /></label>
            <label><span>原厂管理面板地址</span><input name="admin_url" placeholder="例如：http://127.0.0.1:6099" /></label>
            <label><span>TLS CA 证书路径（自签 wss:// 用）</span><input name="tls_ca_file" placeholder="留空使用系统证书" /></label>
            <label><span>SubOS 沙箱名称</span><input name="subos_name" placeholder="留空直接连接" /></label>
          </div>
        </details>
        <div class="form-footer">
          <label class="check"><input type="checkbox" name="require_mention_in_group" checked /> 群聊里需要 @ 才回复</label>
          <label class="check"><input type="checkbox" name="enabled" checked /> 添加后立即启用</label>
          <button type="submit" class="btn">添加平台</button>
        </div>
      </form>`
    : "";

  const cards = state.channels
    .map((ch) => {
      const rt = runtimeStateFor(state, ch.id);
      const drv = channelDriverInfo(state, ch.driver);
      const bound = boundAgentsForChannel(state, ch.id);
      const rules: string[] = [];
      if (ch.require_mention_in_group) rules.push("群聊需 @");
      if (ch.allow_groups.length) rules.push(`${ch.allow_groups.length} 个白名单群`);
      if (ch.allow_users.length) rules.push(`${ch.allow_users.length} 个白名单用户`);
      if (ch.trigger_prefixes.length) rules.push(`前缀 ${ch.trigger_prefixes.join("/")}`);

      return `
        <article class="card entity-card">
          <div class="entity-top">
            <div>
              <div class="entity-title">
                <strong>${escapeHtml(ch.id)}</strong>
                ${channelStatusPill(rt, ch.enabled)}
              </div>
              <div class="muted">${escapeHtml(drv?.label ?? ch.driver)} · ${escapeHtml(rules.join(" · ") || "无限制")}</div>
            </div>
            <label class="switch" title="${ch.enabled ? "点击停用" : "点击启用"}">
              <input type="checkbox" data-ch-toggle="${escapeHtml(ch.id)}" ${ch.enabled ? "checked" : ""} />
              <span>${ch.enabled ? "已开启" : "已关闭"}</span>
            </label>
          </div>
          <div class="entity-meta">
            <span>交给：${bound.length ? bound.map((a) => `<b>${escapeHtml(a.id)}</b>`).join("、") : `<em class="muted">未绑定助手</em>`}</span>
          </div>
          <div class="row-actions">
            <button type="button" class="btn btn-sm" data-open-channel="${escapeHtml(ch.id)}">打开管理</button>
            ${externalLinkBtn(ch.admin_url, "原厂面板")}
          </div>
        </article>`;
    })
    .join("");

  return `
    <section class="page-head">
      <div>
        <h1>消息平台</h1>
        <p class="muted">接入聊天软件后，点「打开管理」单独调整它的连接、群聊规则和会话。</p>
      </div>
      <button type="button" class="btn" id="ch-add-toggle">${state.showCreateChannel ? "收起表单" : "+ 添加平台"}</button>
    </section>
    ${createBox}
    <div class="grid-2">${cards || `<div class="empty-card">暂无消息平台，点击右上角「+ 添加平台」开始配置。</div>`}</div>
  `;
}

export function bindChannelsView(root: HTMLElement, state: AppState, cb: ViewCallbacks): void {
  root.querySelector<HTMLButtonElement>("#ch-add-toggle")?.addEventListener("click", () => {
    state.showCreateChannel = !state.showCreateChannel;
    cb.onRerender();
  });
  root.querySelector<HTMLButtonElement>("#ch-create-cancel")?.addEventListener("click", () => {
    state.showCreateChannel = false;
    cb.onRerender();
  });
  root.querySelector<HTMLSelectElement>("#ch-driver-select")?.addEventListener("change", (ev) => {
    const sel = ev.currentTarget as HTMLSelectElement;
    const ep = sel.selectedOptions[0]?.dataset.ep ?? "";
    const input = root.querySelector<HTMLInputElement>("#ch-endpoint-input");
    if (ep && input) input.value = ep;
  });
  root.querySelectorAll<HTMLButtonElement>("[data-open-channel]").forEach((btn) => {
    btn.addEventListener("click", () => navigate({ name: "channel", id: btn.dataset.openChannel! }));
  });
  root.querySelectorAll<HTMLInputElement>("[data-ch-toggle]").forEach((box) => {
    box.addEventListener("change", () => {
      const id = box.dataset.chToggle!;
      void noemaApi
        .patchChannel(id, { enabled: box.checked })
        .then(() => cb.onMutated(`${id} 已${box.checked ? "开启" : "关闭"}`))
        .catch((err) => cb.onError(errorMessage(err)));
    });
  });
  root.querySelector<HTMLFormElement>("#ch-create-form")?.addEventListener("submit", (ev) => {
    ev.preventDefault();
    const fd = new FormData(ev.currentTarget as HTMLFormElement);
    const id = String(fd.get("id") ?? "").trim();
    const payload: Partial<ChannelConfig> = {
      id,
      protocol: "onebot_v11",
      driver: String(fd.get("driver") ?? "deepsuki"),
      endpoint: String(fd.get("endpoint") ?? "").trim(),
      access_token: String(fd.get("access_token") ?? "").trim(),
      admin_url: String(fd.get("admin_url") ?? "").trim(),
      tls_ca_file: String(fd.get("tls_ca_file") ?? "").trim(),
      subos_name: String(fd.get("subos_name") ?? "").trim(),
      require_mention_in_group: fd.get("require_mention_in_group") === "on",
      enabled: fd.get("enabled") === "on",
    };
    void noemaApi
      .createChannel(payload)
      .then(() => {
        state.showCreateChannel = false;
        return cb.onMutated(`已添加平台 ${id}`);
      })
      .catch((err) => cb.onError(errorMessage(err)));
  });
}

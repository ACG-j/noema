import { exportDiagnostics } from "./diagnostics";
import { applyUiScale, navigate, type AppState, type UiScale } from "./store";
import { escapeHtml, ICONS } from "./ui";

export interface PaletteItem {
  id: string;
  group: string;
  label: string;
  hint?: string;
  icon: string;
  run: () => void;
}

export interface PaletteDeps {
  onRefresh: () => void;
  onCheckVersions: (refresh: boolean) => void;
  onMutated: (msg: string) => void;
  onError: (msg: string) => void;
  onRerender: () => void;
}

export function buildPaletteItems(state: AppState, deps: PaletteDeps): PaletteItem[] {
  const items: PaletteItem[] = [
    { id: "nav-home", group: "页面", label: "首页", icon: ICONS.home, run: () => navigate({ name: "home" }) },
    { id: "nav-setup", group: "页面", label: "开箱配置", icon: ICONS.setup, run: () => navigate({ name: "setup" }) },
    { id: "nav-services", group: "页面", label: "服务与环境", icon: ICONS.services, run: () => navigate({ name: "services" }) },
    { id: "nav-sessions", group: "页面", label: "会话", icon: ICONS.sessions, run: () => navigate({ name: "sessions" }) },
    { id: "nav-agents", group: "页面", label: "助手", icon: ICONS.agents, run: () => navigate({ name: "agents" }) },
    { id: "nav-logs", group: "页面", label: "日志", icon: ICONS.logs, run: () => navigate({ name: "logs" }) },
    { id: "nav-settings", group: "页面", label: "设置", icon: ICONS.settings, run: () => navigate({ name: "settings" }) },
  ];

  for (const svc of state.services) {
    if (svc.has_backend) {
      items.push({
        id: `svc-${svc.id}`,
        group: "协议端实例",
        label: svc.label,
        hint: svc.running ? "运行中" : "已停止",
        icon: ICONS.services,
        run: () => navigate({ name: "service", id: svc.id }),
      });
    }
  }

  for (const ag of state.agents) {
    items.push({
      id: `ag-${ag.id}`,
      group: "助手",
      label: ag.id,
      hint: "试聊 / 设置",
      icon: ICONS.agents,
      run: () => navigate({ name: "agent", id: ag.id, sub: "chat" }),
    });
  }

  items.push(
    {
      id: "act-add-svc",
      group: "快捷操作",
      label: "添加 OneBot 实例",
      icon: ICONS.services,
      run: () => { state.showCreateService = true; navigate({ name: "services" }); },
    },
    {
      id: "act-refresh",
      group: "快捷操作",
      label: "刷新全部状态",
      icon: ICONS.refresh,
      run: () => deps.onRefresh(),
    },
    {
      id: "act-check-updates",
      group: "快捷操作",
      label: "检查组件更新",
      icon: ICONS.refresh,
      run: () => { navigate({ name: "services" }); deps.onCheckVersions(true); },
    },
    {
      id: "act-diag",
      group: "快捷操作",
      label: "导出脱敏诊断 JSON",
      icon: ICONS.logs,
      run: () => { void exportDiagnostics(state, deps.onMutated, deps.onError); },
    },
  );

  const scales: Array<{ v: UiScale; label: string }> = [
    { v: "auto", label: "界面缩放：自动适配" },
    { v: "standard", label: "界面缩放：标准 (14px)" },
    { v: "large", label: "界面缩放：放大 (16px)" },
    { v: "xlarge", label: "界面缩放：超大 (18px)" },
  ];
  for (const sc of scales) {
    items.push({
      id: `scale-${sc.v}`,
      group: "显示",
      label: sc.label,
      hint: state.uiScale === sc.v ? "当前" : "",
      icon: ICONS.settings,
      run: () => {
        state.uiScale = sc.v;
        applyUiScale(sc.v);
        deps.onMutated(`已切换为${sc.label}`);
      },
    });
  }

  const q = state.paletteQuery.trim().toLowerCase();
  if (!q) return items;
  return items.filter((it) => `${it.group} ${it.label} ${it.hint ?? ""}`.toLowerCase().includes(q));
}

function renderPaletteRows(items: PaletteItem[], activeIdx: number): string {
  if (items.length === 0) return `<div class="empty">无匹配项</div>`;
  let html = "";
  let prevGroup = "";
  items.forEach((it, idx) => {
    if (it.group !== prevGroup) {
      prevGroup = it.group;
      html += `<div class="palette-group">${escapeHtml(it.group)}</div>`;
    }
    html += `
      <button type="button" class="palette-item ${idx === activeIdx ? "active" : ""}" data-pal-idx="${idx}">
        <span class="palette-item-left">${it.icon}<span>${escapeHtml(it.label)}</span></span>
        ${it.hint ? `<span class="muted">${escapeHtml(it.hint)}</span>` : ""}
      </button>`;
  });
  return html;
}

export function renderCommandPalette(state: AppState, deps: PaletteDeps): string {
  if (!state.showPalette) return "";
  const items = buildPaletteItems(state, deps);
  const clamped = items.length === 0 ? 0 : Math.min(Math.max(0, state.paletteIndex), items.length - 1);
  return `
    <div class="modal-bg palette-bg" id="palette-bg">
      <div class="palette" role="dialog" aria-label="命令面板">
        <div class="palette-head">
          ${ICONS.search}
          <input id="palette-input" type="text" placeholder="搜索页面、实例、助手或操作…" value="${escapeHtml(state.paletteQuery)}" autocomplete="off" />
          <span class="kbd">Esc</span>
        </div>
        <div class="palette-list" id="palette-list">${renderPaletteRows(items, clamped)}</div>
        <div class="palette-foot">
          <span>↑↓ 选择 · Enter 执行</span>
          <span>Ctrl+K 打开/关闭</span>
        </div>
      </div>
    </div>`;
}

export function bindCommandPalette(root: HTMLElement, state: AppState, deps: PaletteDeps): void {
  if (!state.showPalette) return;
  const bg = root.querySelector<HTMLElement>("#palette-bg");
  const input = root.querySelector<HTMLInputElement>("#palette-input");
  const listEl = root.querySelector<HTMLElement>("#palette-list");

  const close = () => {
    state.showPalette = false;
    state.paletteQuery = "";
    state.paletteIndex = 0;
    deps.onRerender();
  };

  const runIdx = (idx: number) => {
    const items = buildPaletteItems(state, deps);
    const chosen = items[idx];
    if (!chosen) return;
    state.showPalette = false;
    state.paletteQuery = "";
    state.paletteIndex = 0;
    chosen.run();
    deps.onRerender();
  };

  const wireRows = () => {
    listEl?.querySelectorAll<HTMLButtonElement>("[data-pal-idx]").forEach((btn) => {
      btn.addEventListener("click", () => runIdx(Number(btn.dataset.palIdx)));
    });
  };

  bg?.addEventListener("mousedown", (ev) => {
    if (ev.target === bg) close();
  });

  input?.addEventListener("input", () => {
    state.paletteQuery = input.value;
    state.paletteIndex = 0;
    const items = buildPaletteItems(state, deps);
    if (listEl) {
      listEl.innerHTML = renderPaletteRows(items, 0);
      wireRows();
    }
  });

  input?.addEventListener("keydown", (ev) => {
    const items = buildPaletteItems(state, deps);
    if (ev.key === "ArrowDown") {
      ev.preventDefault();
      state.paletteIndex = items.length ? (state.paletteIndex + 1) % items.length : 0;
      if (listEl) { listEl.innerHTML = renderPaletteRows(items, state.paletteIndex); wireRows(); }
      listEl?.querySelector(".palette-item.active")?.scrollIntoView({ block: "nearest" });
    } else if (ev.key === "ArrowUp") {
      ev.preventDefault();
      state.paletteIndex = items.length ? (state.paletteIndex - 1 + items.length) % items.length : 0;
      if (listEl) { listEl.innerHTML = renderPaletteRows(items, state.paletteIndex); wireRows(); }
      listEl?.querySelector(".palette-item.active")?.scrollIntoView({ block: "nearest" });
    } else if (ev.key === "Enter") {
      ev.preventDefault();
      runIdx(state.paletteIndex);
    }
  });

  wireRows();
  window.requestAnimationFrame(() => input?.focus());
}

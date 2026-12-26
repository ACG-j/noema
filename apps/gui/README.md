# Noema Desktop GUI (HuxerUI — 预留目录)

本目录用于后续接入 HuxerUI 原生桌面 GUI（GTK4 / Win32 / AppKit）。

## 接入约定
1. 桌面端不直接写业务逻辑，统一复用 `noema` 核心模块（`import noema;`）或通过本地 RESTful 控制面 API（默认监听 `127.0.0.1:8787`，路径前缀 `/api/v1/`）与核心库交互。
2. 建议按需引入以下 HuxerUI 官方模块：
   - `huxerui.huxerui@0.9.5`：声明式桌面视图
   - `huxerui.qrcode`：渲染通道扫码登录二维码
   - `huxerui.terminal`：内嵌终端，用于 Claude/Codex 自带订阅登录与 SubOS 日志查看
   - `huxerui.sqlite`：本地会话持久化（或复用核心库的 SQLite 模块）
3. 桌面 GUI 目标与 OpenKAL 跨系统二进制包解耦：`noema` CLI 面向 `x86_64-openkal` / `aarch64-openkal` 打包，桌面 GUI 面向各宿主原生平台单独编译。

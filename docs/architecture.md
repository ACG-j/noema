# 架构与技术特色

本文展开说明 Noema README 中各条核心特性的设计与边界。

## 1. 核心架构边界

```text
core/        noema 核心库（模型、进程、SubOS、通道、助手、路由、运行时、控制面）
apps/cli/    基于 mcpplibs.cmdline 的分层命令行薄壳
apps/web/    纯 TypeScript + Vite 控制台薄壳（无 Wasm）
apps/gui/    预留原生桌面端（HuxerUI）
```

- 全部协议解析、会话持久化、SubOS 管理与能力判断都收敛在 `core/` 内，前端和 CLI 不重复实现业务规则。
- 通用层统一使用 `channel`、`agent`、`binding`、`session`、`persona` 建模，具体 IM 协议方言收敛在 `core/src/channel/` 下。

## 2. 助手接入原则

遵循「Agent 缺什么补什么，不缺直接用原生功能」：

- **原生自带 IM 能力的助手**（如 `Miyu IM`）：协议端直连其原生监听端口（如 `ws://127.0.0.1:8301/ws`），Noema 只负责环境部署、生命周期管理、只读状态探测与原厂面板入口，不在中间插入多余转发层。
- **缺少 IM 桥接的通用助手**：通过 `channel <-> agent` 路由桥接，统一支持通用 `acp`（JSON-RPC 2.0，适用于 `dsh`、`agy` 等）、`claude_cli` 与 `codex_cli`。

每个受管 OneBot 后端实例都可以独立切换绑定模式（`native` / `channel` / `none`），互不干扰。

## 3. 沙箱与进程隔离

- 所有外部子进程统一通过 `noema.process` 封装，不散落平台相关的 `fork` / `popen` / `system` 调用，以保持 OpenKAL 可移植性。
- 外部协议端与可选 Agent 环境通过 `xlings subos` 隔离，无需 Docker/Podman；默认仅绑定宿主机回环地址（如 `127.0.0.1/6099:6099`）。
- 支持多实例独立部署（独立数据目录、SubOS 与空闲端口），便于同时运行多个账号实例。

## 4. C++26 模块化与跨平台分发

- 使用 `mcpp` 管理构建，工具链锁定 `llvm@23.1.3`，标准为 `c++26`。
- 第三方依赖优先通过 `mcpplibs.mwrap` 与 `mcpplibs.*` 命名模块引入（`glaze`、`boost.asio` / `.beast` / `.process`、`openssl`、`cmdline`、`os`），`boost` 开启 `default-features = false`。
- 跨平台环境目录、环境变量、可执行文件路径与宿主平台判断统一使用 `mcpplibs.os`（`dirs` / `env` / `platform`），避免散落 `std::getenv` 与 `#ifdef _WIN32` 分支。
- 通过 OpenKAL 交叉编译打包为合并双架构（`x86_64-openkal` + `aarch64-openkal`）的 `.okb` 产物，可通过 `okrun` 与 `xlings` 内置 `libokrun` 在多系统直接运行。

## 5. 控制面与实时事件流

所有 REST 接口挂载于 `/api/v1/*`，并由 C++ `noema.server` 同步静态托管 `apps/web/dist/`：

- 资源集合与单资源：`channels`、`agents`、`bindings`、`sessions`、`services`、`subos`、`settings`、`capabilities`
- 引导与代理：`/api/v1/setup/probe|apply|status`、`/api/v1/services/{id}/binding`、`/api/v1/services/{id}/backend/*`
- 日志与测试派发：`/api/v1/logs`、`/api/v1/messages/dispatch`
- 实时推送：`WS /api/v1/events`（推送 `hello` / `status` / `log` / `dispatch` 帧，有界队列防慢客户端阻塞）

除 `GET /api/v1/health` 与 `OPTIONS` 预检外，配置 `api_token` 后统一执行常量时间 Bearer Token 校验（WS 支持 `?token=` 查询参数）。

## 6. 测试与持续集成

`.github/workflows/ci.yml` 包含 4 个 Job：

- `checks`：校验 `config/noema.example.json` 并强制检查源文件不超过 600 行红线
- `web`：TypeScript 类型检查与 Vite 打包（Node 26 + pnpm 12）
- `core`：Linux x86_64 构建与全量 `mcpp test` 单元/集成测试
- `openkal`：与 `core`/`web` 并行打包双架构 `.okb`，并执行 `okld bundle check` 与 `okrun` 冒烟校验

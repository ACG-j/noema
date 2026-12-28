# Noema

> **C++26 Named Modules · `mcpp` + LLVM 23.1.3 · `mcpplibs.cmdline` · `xlings subos` · OpenKAL (`x86_64` + `aarch64` `.okb`) Verified · MIT License**

**Noema** 是一个轻量级、通道无关的多消息通道（IM Channels）与多 AI Agent 桥接控制面。

核心采用 **C++26 Named Modules + `mcpp` + 全量 `mwrap` 模块化依赖** 编写，命令行层采用 **`mcpplibs.cmdline`** 构建，使用 **`xlings subos`** 替代重量级容器完成外部协议端与 Agent 运行环境的沙箱隔离，并内置共享 `boost::asio::io_context` 驱动的 **异步 RESTful `/api/v1/*` 控制面** 与轻量级 TypeScript/Vite Web 控制台。

---

## 核心特性

- **通道无关架构（Channel-Agnostic Core）**：核心数据模型、会话路由与 RESTful API 统一围绕 `channel` / `agent` / `binding` / `session` / `persona` 建模。首个落地通道为 **NT QQ（OneBot v11：`DeepSukiQQNT` / `NapCat` 方言）**，基于 `Boost.Beast` 异步 WebSocket + OpenSSL 3.5（`mcpplibs.mwrap.openssl` 内存 BIO，`ws://` 与 `wss://` TLS 证书/主机名校验）实现消息段/CQ 码解析、原始帧透传、鉴权头注入、发送队列与指数退避重连，后续扩展 Telegram / Discord / Matrix 无需改动主干。
- **多 AI Agent 驱动与 Miyu 双模式接入**：统一驱动注册表（`noema.agent`），内置 `claude_cli`、`codex_cli`、`miyu_cli`、`miyu_forward`、`dsh_rpc` 驱动：
  - **CLI 驱动（`claude_cli` / `codex_cli` / `miyu_cli`）**：自动解析 Claude JSON、Codex JSONL 与 `miyu ask --format json` 输出，提取回复文本与真实 `session_id` / `thread_id` / `session` 实现多轮上下文续接，并支持人设注入与 `xlings subos exec` 沙箱化执行。
  - **常驻 ACP JSON-RPC 驱动（`dsh_rpc`）**：基于 `noema.process::ChildProcess` 常驻双向 stdio 管道启动 `dsh --profile acp`，支持 `initialize` / `session/new` / `session/resume` / `session/prompt`、流式聚合 `agent_message_chunk`、自动应答 `session/request_permission` 与断线拉起恢复。
  - **Miyu 透明桥接（`miyu_forward`）**：对接 `miyu im` 反向 WebSocket 服务，在 QQ 协议端与 `miyu im` 之间双向无损透传原始 OneBot v11 帧（自动注入 `Authorization: Bearer`、`X-Client-Role: Universal`、`X-Self-ID` 握手头）。
- **异步消息调度闭环与防炸群护栏（`noema.runtime`）**：内置工作线程池并按 `(channel_id, chat_id)` 分配独立 `strand`，保证同一会话严格有序、不同会话并发执行；支持按通道配置群/用户白名单（`allow_groups` / `allow_users`）、`@bot` 要求（`require_mention_in_group`）、触发前缀（`trigger_prefixes`）、聊天内 `/new` 与 `/status` 指令、UTF-8 安全的长回复段落自动分段（`max_reply_chars`）及可控的异常回传（`reply_on_error`）。
- **模块化 CLI（`mcpplibs.cmdline`）**：采用纯 C++23/26 模块库 `mcpplibs.cmdline@0.7.0`，提供紧凑版式帮助输出、类型校验选项与子命令分发，同时原生兼容 Linux 与 OpenKAL 双架构构建。
- **轻量级 SubOS 沙箱隔离**：无需 Docker/Podman，通过项目级 `xlings.toml`、`xlings.qq-deepsuki.toml`、`xlings.qq-napcat.toml` 声明隔离环境与端口探测，降低本地部署复杂度。
- **纯现代 C++26 模块化工程与 OpenKAL 双架构分发**：全仓 `import std;`、零传统头文件依赖，基于 `mcpplibs.mwrap`（Glaze）、`mcpplibs.mwrap.boost`（Asio / Beast / Process v2）与 `mcpplibs.mwrap.openssl`（TLS 1.2/1.3），原生支持交叉编译并合并打包为 **`x86_64-openkal` + `aarch64-openkal` 双架构通用 `.okb` 包**。
- **前后端彻底解耦**：`core/`（`noema_core`）封装全部核心逻辑，`apps/cli`、`apps/web` 与预留的 `apps/gui`（HuxerUI）均作为薄壳接入同一套核心库或 `/api/v1/*` 控制面。

---

## 系统架构

```mermaid
flowchart LR
    subgraph Channels["IM Channels (xlings subos 隔离)"]
        QQ1["NT QQ / DeepSukiQQNT<br/>(OneBot v11 WS)"]
        QQ2["NT QQ / NapCat<br/>(OneBot v11 WS)"]
        Other["Future Channels<br/>(Telegram / Discord / ...)"]
    end

    subgraph Core["Noema Core (C++26 Named Modules)"]
        CH["noema.channel<br/>异步 WS / 原始帧透传与事件解析"]
        RUN["noema.runtime<br/>异步调度 / Strand / WS 转发桥"]
        RT["noema.router<br/>绑定 / 会话 / SOUL.md"]
        AG["noema.agent<br/>Agent 驱动与输出解析"]
        PR["noema.process & noema.subos<br/>子进程与 SubOS 编排"]
        SV["noema.server<br/>异步 Boost.Beast REST /api/v1"]
    end

    subgraph Agents["AI Agent Backends"]
        CL["Claude Code CLI (JSON)"]
        CX["Codex CLI (JSONL)"]
        MY1["Miyu CLI (miyu ask --format json)"]
        MY2["Miyu IM (OneBot v11 WS Forward)"]
        DS["dsh (JSON-RPC)"]
    end

    subgraph Clients["Control Clients"]
        CLI["apps/cli (noema · mcpplibs.cmdline)"]
        WEB["apps/web (TS + Vite)"]
        GUI["apps/gui (HuxerUI 预留)"]
    end

    Channels <--> CH
    CH <--> RUN
    RUN <--> RT
    RUN <--> AG
    RUN <--> MY2
    AG --> PR
    PR --> CL
    PR --> CX
    PR --> MY1
    PR --> DS
    Clients <--> SV
    SV <--> RT
    SV --> PR
```

---

## 目录结构

```text
noema/
├── AGENTS.md                     # 工程与 AI Coding Agent 协作规范（模块拆分与代码红线）
├── LICENSE                       # MIT License
├── mcpp.toml                     # mcpp 构建清单（C++26 / llvm@23.1.3 / cmdline / mwrap 依赖）
├── xlings.toml                   # 主项目 SubOS 环境声明
├── xlings.qq-deepsuki.toml       # DeepSukiQQNT 独立 SubOS 配置
├── xlings.qq-napcat.toml         # NapCat 独立 SubOS 配置
├── config/
│   ├── noema.example.json        # 配置模板（复制为 config/noema.json 后生效）
│   └── personas/                 # Agent 人设文件目录（*.SOUL.md）
├── core/src/
│   ├── noema.cppm                # 根聚合模块 (export module noema;)
│   ├── model.cppm + model/       # 配置与领域数据结构、Glaze JSON 编解码
│   ├── process.cppm + process/   # Boost.Process v2 一次性执行与常驻双向管道 ChildProcess
│   ├── subos.cppm + subos/       # xlings subos 查询与本地空闲端口探测
│   ├── channel.cppm + channel/   # 异步 OneBot v11 WS 客户端（事件/原始帧双模式）与方言适配
│   ├── agent.cppm + agent/       # Claude / Codex / Miyu / dsh (ACP JSON-RPC 2.0) 驱动与解析
│   ├── router.cppm + router/     # 线程安全通道-Agent 绑定、会话管理与 Persona 读写
│   ├── runtime.cppm + runtime/   # 异步消息调度器（线程池 + 按会话 Strand + 通道热重载 + Miyu 透明转发桥）
│   └── server.cppm + server/     # 异步 RESTful /api/v1 控制面（热生效/原子落盘/本地 dispatch）与静态资源托管
├── apps/
│   ├── cli/main.cpp              # 基于 mcpplibs.cmdline 的 CLI 入口（serve / status / subos-check / version）
│   ├── web/                      # TypeScript + Vite Web 控制台
│   └── gui/                      # HuxerUI 原生桌面端预留目录
└── tests/
    ├── core_test.cpp             # 模型、子进程、路由与 RESTful API 单元测试
    ├── runtime_test.cpp          # OneBot/Claude/Codex 解析、会话续接与回环 WS + 异步 HTTP 端到端测试
    ├── miyu_cmdline_test.cpp     # Miyu CLI 解析、透明双向 WS 桥接回环 E2E 与 cmdline 解析/lint 隔离测试
    ├── dsh_process_test.cpp      # ChildProcess 双向管道与 dsh ACP JSON-RPC 2.0 隔离测试
    ├── control_persistence_test.cpp # 配置原子落盘、sessions.json 持久化、通道热重载与本地 dispatch 隔离测试
    ├── chat_guardrails_test.cpp  # 群/用户白名单、触发前缀、/new /status、UTF-8 长消息分段与错误回传隔离测试
    └── logs_api_test.cpp         # 环形日志缓冲、GET/DELETE /api/v1/logs 与 URL 编码会话删除隔离测试
```

---

## 快速开始

### 环境要求

- `mcpp`（自动拉取并锁定 `llvm@23.1.3` 工具链、`mcpplibs.cmdline` 与 `mwrap` 模块依赖）
- `xlings`（用于 SubOS 环境管理）
- Node.js + `pnpm`（仅构建 `apps/web` 前端面板时需要）

### 1. 构建 C++26 核心与运行测试

```bash
# 编译核心库 noema_core 与 CLI 可执行文件 noema
mcpp build

# 运行全量模块化单元测试（7 个测试程序共 25 cases，全部严格隔离运行）
mcpp test
```

### 2. 构建 Web 控制台

```bash
cd apps/web
pnpm install
pnpm build
cd ../..
```

构建产物位于 `apps/web/dist/`，启动 `noema serve` 时会由 C++ 控制面直接静态托管。

### 3. 配置与启动

```bash
# 从模板生成本地配置（config/noema.json 已被 .gitignore 忽略）
cp config/noema.example.json config/noema.json

# 查看紧凑帮助与版本
mcpp run -- --help
mcpp run -- version

# 查看解析后的配置状态与 SubOS 环境
mcpp run -- status -c config/noema.json
mcpp run -- subos-check --start-port 3001

# 启动异步 RESTful 控制面与通道运行时（默认监听 127.0.0.1:8787）
mcpp run -- serve -c config/noema.json --port 8787 --workers 2
```

启动后在浏览器访问 `127.0.0.1:8787` 即可打开 Noema 控制台。

---

## CLI 命令说明（`mcpplibs.cmdline`）

`noema` 命令行基于 `mcpplibs.cmdline@0.7.0` 实现，支持全局选项 `-c, --config <path>`（也兼容位置参数 `[config]`）：

| 命令 | 主要选项 | 说明 |
| :--- | :--- | :--- |
| `noema serve [config]` | `--host <ip>`、`-p, --port <N>`、`-w, --workers <N>`、`--require-mention` | 启动共享 `io_context` 的 RESTful 控制面、OneBot 通道与 Miyu 透明转发桥 |
| `noema status [config]` | `-c, --config <path>` | 打印解析后的配置、通道与 Agent 摘要 JSON |
| `noema subos-check` | `--start-port <N>` | 检查 `xlings` 可用性并探测首个空闲本地端口 |
| `noema version` | — | 输出当前版本与进程 PID |

---

## Miyu 接入配置（双模式）

Noema 支持两种互补的 Miyu 接入方式，可在 `config/noema.json` 的 `agents` 列表中按需启用：

### 1. `miyu_forward`（透明双向 OneBot v11 WebSocket 转发）

适合直接复用 `miyu im` 自带的 QQ 会话、群聊策略与多媒体能力。通道绑定到 `miyu_forward` 后，Noema 在 QQ 协议端（DeepSukiQQNT / NapCat）与 `miyu im` 反向 WS 端口之间原样双向透传所有 OneBot v11 帧：

```json
{
  "id": "agent_miyu_forward",
  "kind": "miyu_forward",
  "command": "miyu",
  "endpoint": "ws://127.0.0.1:8301/ws",
  "access_token": "<miyu-im-reverse-ws-token>",
  "self_id": "10001",
  "bind_channels": ["qq_deepsuki"],
  "enabled": true
}
```

### 2. `miyu_cli`（调用 `miyu ask --format json`）

适合通道无关的统一路由调度，由 Noema 管理会话映射并调用 `miyu ask --format json --from noema`：首轮按配置传入 `--persona <persona_name>`，后续轮次自动使用 `-s <session>` 续接上下文（省略 `--persona`），并支持通过 `subos_name` 经 `xlings subos exec` 隔离执行：

```json
{
  "id": "agent_miyu_cli",
  "kind": "miyu_cli",
  "command": "miyu",
  "subos_name": "",
  "persona_name": "engineer",
  "bind_channels": ["qq_deepsuki"],
  "enabled": true
}
```

---

## OpenKAL 跨系统双架构构建与合并打包

Noema 的核心 CLI 与完整 C++ 依赖链（`mcpplibs.cmdline` + `glaze` + `boost.asio` / `beast` / `process`）已适配 **`openkal-platform`**，支持同时编译 **`x86_64-openkal`** 与 **`aarch64-openkal`** 目标并合并打包为单个跨平台 `.okb` Bundle（配合 `okrun` 可在 Linux / macOS / Windows / FreeBSD 的 x86_64 与 arm64 环境直接运行）：

```bash
# 1. 分别交叉编译 x86_64 与 aarch64 OpenKAL 镜像（产出 noema.oke）
mcpp build --target x86_64-openkal
mcpp build --target aarch64-openkal

# 2. 在宿主机用 okrun 冒烟验证 x86_64 镜像
mcpp run --target x86_64-openkal -- --help
mcpp run --target x86_64-openkal -- version
mcpp run --target x86_64-openkal -- status -c config/noema.example.json

# 3. 合并双架构打包为通用 .okb Bundle（产物位于 target/dist/noema-0.1.0.okb）
#    默认使用 release profile；本地快速验证可追加 --dev 复用开发缓存
mcpp pack noema --target x86_64-openkal --target aarch64-openkal --pkg-format okb

# 4. 校验合并后的 .okb 完整性并直接运行
okld bundle check target/dist/noema-0.1.0.okb
okrun target/dist/noema-0.1.0.okb version
okrun target/dist/noema-0.1.0.okb status -c config/noema.example.json
```

> 注：未来接入的原生桌面端 `apps/gui`（HuxerUI）与 OpenKAL 镜像解耦，将面向各宿主原生平台单独编译。

---

## RESTful 控制面 API（`/api/v1`）

所有控制面接口默认监听 `127.0.0.1:8787`，返回标准 JSON 与 HTTP 状态码（`200` / `201` / `204` / `400` / `401` / `404` / `405` / `409` / `426` / `500` / `503`）。当配置 `api_token` 后，除 `GET /api/v1/health` 与 `OPTIONS` 预检外，所有接口需携带 `Authorization: Bearer <token>`（`WS /api/v1/events` 同时支持 `?token=<token>`）；可通过 `cors_origins` 显式配置允许跨域的 Origin 白名单。

| Method | Endpoint | 说明 |
| :--- | :--- | :--- |
| `GET` | `/api/v1/health` | 服务健康检查与版本信息 |
| `GET` | `/api/v1/status` | 通道、Agent、活跃会话与真实 WS 在线状态的运行概览快照 |
| `GET` | `/api/v1/runtime/channels` | 查询各消息通道实时在线与转发桥连接状态 |
| `GET` | `/api/v1/config` | 返回当前已加载的完整配置 |
| `GET` / `POST` | `/api/v1/channels` | 列出所有消息通道 / 新增通道配置（热生效并原子落盘） |
| `GET` / `PUT` / `PATCH` / `DELETE` | `/api/v1/channels/{id}` | 查询 / 更新 / 局部修改 / 删除通道（动态启停 WS 并原子落盘） |
| `GET` / `POST` | `/api/v1/agents` | 列出所有已配置 Agent 驱动 / 新增 Agent（热注册并原子落盘） |
| `GET` / `PUT` / `PATCH` / `DELETE` | `/api/v1/agents/{id}` | 查询 / 更新 / 局部修改绑定与开关 / 删除 Agent（热生效并原子落盘） |
| `GET` / `PUT` | `/api/v1/agents/{id}/persona` | 读取 / 原子保存指定 Agent 绑定的 `SOUL.md` 人设 |
| `GET` | `/api/v1/bindings` | 查询 `channel ↔ agent` 路由绑定关系 |
| `GET` | `/api/v1/sessions` | 列出当前活跃会话映射（自动持久化至 `sessions.json`） |
| `DELETE` | `/api/v1/sessions/{key}` | 清除 / 重置指定会话上下文并同步持久化 |
| `POST` | `/api/v1/messages/dispatch` | 本地调试分发入口（默认 `deliver=false`，无需真实 QQ 即可实测整条路由与 Agent 链路） |
| `GET` / `DELETE` | `/api/v1/logs` | 查询有界内存环形运行日志（支持 `?after=&limit=&level=`） / 清空内存日志缓冲 |
| `GET` | `/api/v1/subos` | 查询 `xlings subos list --json` 沙箱状态 |
| `WS` | `/api/v1/events` | 实时事件流（推送 `hello` / `status` / `log` / `dispatch` JSON 帧；普通 HTTP 返回 `426`） |

---

## 路线图

- [x] C++26 模块化核心骨架（`model` / `process` / `subos` / `channel` / `agent` / `router` / `runtime` / `server`）
- [x] 异步 RESTful `/api/v1/*` 控制面与 TypeScript + Vite 控制台
- [x] OneBot v11 `Boost.Beast` 异步 WebSocket 长连接、断线重连、事件解析与消息调度闭环
- [x] Claude CLI JSON / Codex CLI JSONL / Miyu CLI JSON 输出解析与真实会话 ID 续接
- [x] Miyu 透明双向 OneBot v11 WebSocket 转发桥（`miyu_forward`）与 `mcpplibs.cmdline` CLI 框架重构
- [x] `mcpplibs.mtest` 全量隔离单测（25 cases，含回环 WS、常驻 ACP、热重载/持久化、聊天护栏、实时事件流与鉴权/CORS）与 OpenKAL 双架构（`x86_64` + `aarch64`）合并 `.okb` 打包验证
- [x] `dsh` 常驻 stdio JSON-RPC 2.0（ACP v1）传输与常驻双向管道子进程封装（`ChildProcess`）
- [x] 配置原子持久化、`sessions.json` 会话持久化、控制面与运行时热联动及 `/api/v1/messages/dispatch` 本地调试接口
- [x] 真实 IM 聊天护栏：按通道群/用户白名单、触发前缀、`@bot` 过滤、聊天内 `/new` 与 `/status` 指令、UTF-8 长回复分段及可控错误回传
- [x] 后端有界内存环形日志（`GET/DELETE /api/v1/logs`）、`WS /api/v1/events` 实时事件推送与全功能 Web 控制台（通道增删改与实时在线灯、Agent 启停/绑定、`SOUL.md` 在线编辑、会话重置、实时日志、Token 解锁与内置 `dispatch` 测试对话窗）
- [x] 控制面可选 Bearer 鉴权（`api_token`）、CORS 白名单（`cors_origins`）与 `wss://` TLS 传输（`mcpplibs.mwrap.openssl` 内存 BIO + CA/主机名校验）
- [ ] 会话历史持久化归档（可选增强）
- [ ] 更多消息通道接入（Telegram / Discord / Matrix）与 HuxerUI 原生桌面客户端（`apps/gui`）

---

## 开发规范

本项目遵循 [`AGENTS.md`](AGENTS.md) 中的工程约束（含单文件 400/600 行红线、C++26 模块分区与嵌套子模块二阶拆分规则、全量 `mwrap` 依赖约束与变更验证清单）。参与贡献或使用 AI Coding Agent 协作前请先阅读该文档。

## License

本项目基于 [MIT License](LICENSE) 开源。

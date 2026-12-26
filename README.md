# Noema

> **C++26 Named Modules · `mcpp` + LLVM 23.1.3 · `xlings subos` · OpenKAL (`x86_64-openkal`) Verified · MIT License**

**Noema** 是一个轻量级、通道无关的多消息通道（IM Channels）与多 AI Agent 桥接控制面。

核心采用 **C++26 Named Modules + `mcpp` + 全量 `mwrap` 模块化依赖** 编写，使用 **`xlings subos`** 替代重量级容器完成外部协议端与 Agent 运行环境的沙箱隔离，并内置面向本地的 **RESTful `/api/v1/*` 控制面** 与轻量级 TypeScript/Vite Web 控制台。

---

## 核心特性

- **通道无关架构（Channel-Agnostic Core）**：核心数据模型、会话路由与 RESTful API 统一围绕 `channel` / `agent` / `binding` / `session` / `persona` 建模。首个落地通道为 **NT QQ（OneBot v11：`DeepSukiQQNT` / `NapCat` 方言）**，协议细节隔离在 `core/src/channel/` 内，便于扩展 Telegram、Discord、Matrix 等通道。
- **多 AI Agent 驱动抽象**：统一驱动注册表（`noema.agent`），内置 `claude_cli`、`codex_cli`、`dsh_rpc`、`miyu_forward` 驱动骨架，支持按通道绑定 Agent、自动注入 `SOUL.md` 系统人设以及通过 `xlings subos exec` 沙箱化执行。
- **轻量级 SubOS 沙箱隔离**：无需 Docker/Podman，通过项目级 `xlings.toml`、`xlings.qq-deepsuki.toml`、`xlings.qq-napcat.toml` 声明隔离环境与端口探测，降低本地部署复杂度。
- **纯现代 C++26 模块化工程**：全仓 `import std;`、零传统头文件依赖，使用 `mcpplibs.mwrap`（Glaze 编译期反射 JSON）与 `mcpplibs.mwrap.boost`（Asio / Beast / Process v2），原生支持编译为 **OpenKAL（`x86_64-openkal`）** 跨系统可执行文件。
- **前后端彻底解耦**：`core/`（`noema_core`）封装全部核心逻辑，`apps/cli`、`apps/web` 与预留的 `apps/gui`（HuxerUI）均作为薄壳接入同一套核心库或 `/api/v1/*` 控制面。

---

## 系统架构

```mermaid
flowchart LR
    subgraph Channels["IM Channels (xlings subos 隔离)"]
        QQ1["NT QQ / DeepSukiQQNT<br/>(OneBot v11)"]
        QQ2["NT QQ / NapCat<br/>(OneBot v11)"]
        Other["Future Channels<br/>(Telegram / Discord / ...)"]
    end

    subgraph Core["Noema Core (C++26 Named Modules)"]
        CH["noema.channel<br/>协议与方言适配"]
        RT["noema.router<br/>绑定 / 会话 / SOUL.md"]
        AG["noema.agent<br/>Agent 驱动注册表"]
        PR["noema.process & noema.subos<br/>子进程与 SubOS 编排"]
        SV["noema.server<br/>Boost.Beast REST /api/v1"]
    end

    subgraph Agents["AI Agent Backends"]
        CL["Claude Code CLI"]
        CX["Codex CLI"]
        DS["dsh (JSON-RPC)"]
        MY["miyu-im (WS Forward)"]
    end

    subgraph Clients["Control Clients"]
        CLI["apps/cli (noema)"]
        WEB["apps/web (TS + Vite)"]
        GUI["apps/gui (HuxerUI 预留)"]
    end

    Channels <--> CH
    CH <--> RT
    RT <--> AG
    AG --> PR
    PR --> Agents
    Clients <--> SV
    SV <--> RT
    SV --> PR
```

---

## 目录结构

```text
noema/
├── AGENTS.md                   # 工程与 AI Coding Agent 协作规范（模块拆分与代码红线）
├── LICENSE                     # MIT License
├── mcpp.toml                   # mcpp 构建清单（C++26 / llvm@23.1.3 / mwrap 依赖）
├── xlings.toml                 # 主项目 SubOS 环境声明
├── xlings.qq-deepsuki.toml     # DeepSukiQQNT 独立 SubOS 配置
├── xlings.qq-napcat.toml       # NapCat 独立 SubOS 配置
├── config/
│   ├── noema.example.json      # 配置模板（复制为 config/noema.json 后生效）
│   └── personas/               # Agent 人设文件目录（*.SOUL.md）
├── core/src/
│   ├── noema.cppm              # 根聚合模块 (export module noema;)
│   ├── model.cppm + model/     # 配置与领域数据结构、Glaze JSON 编解码
│   ├── process.cppm + process/ # Boost.Process v2 子进程抽象层
│   ├── subos.cppm + subos/     # xlings subos 查询与本地空闲端口探测
│   ├── channel.cppm + channel/ # 通用通道接口与 OneBot v11 方言实现
│   ├── agent.cppm + agent/     # Claude / Codex / dsh / miyu-im 驱动与注册表
│   ├── router.cppm + router/   # 通道-Agent 绑定、会话管理与 Persona 读写
│   └── server.cppm + server/   # RESTful /api/v1 路由、HTTP 服务与静态资源托管
├── apps/
│   ├── cli/main.cpp            # CLI 入口（version / status / subos-check / serve）
│   ├── web/                    # TypeScript + Vite Web 控制台
│   └── gui/                    # HuxerUI 原生桌面端预留目录
└── tests/
    └── core_test.cpp           # mcpplibs.mtest 模块化单元测试
```

---

## 快速开始

### 环境要求

- `mcpp`（自动拉取并锁定 `llvm@23.1.3` 工具链与 `mwrap` 模块依赖）
- `xlings`（用于 SubOS 环境管理）
- Node.js + `pnpm`（仅构建 `apps/web` 前端面板时需要）

### 1. 构建 C++26 核心与运行测试

```bash
# 编译核心库 noema_core 与 CLI 可执行文件 noema
mcpp build

# 运行单元测试（mcpplibs.mtest）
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

# 查看版本、配置状态与 SubOS 环境
mcpp run -- version
mcpp run -- status
mcpp run -- subos-check

# 启动 RESTful 控制面与 Web UI（默认监听 127.0.0.1:8787）
mcpp run -- serve
```

启动后在浏览器访问 `127.0.0.1:8787` 即可打开 Noema 控制台。

---

## OpenKAL 跨系统构建

Noema 的核心 CLI 与 C++ 依赖链已适配 **`openkal-platform`**，支持直接交叉编译为跨系统可执行镜像并在 `okrun` 中运行：

```bash
# 交叉编译为 x86_64-openkal 目标（产出 noema.oke）
mcpp build --target x86_64-openkal

# 使用 okrun 运行验证
mcpp run --target x86_64-openkal -- version

# 打包为可分发 .okb 包
mcpp pack --target openkal --pkg-format okb
```

> 注：未来接入的原生桌面端 `apps/gui`（HuxerUI）与 OpenKAL 镜像解耦，将面向各宿主原生平台单独编译。

---

## RESTful 控制面 API（`/api/v1`）

所有控制面接口默认监听 `127.0.0.1:8787`，返回标准 JSON 与 HTTP 状态码（`200` / `201` / `204` / `400` / `404` / `405` / `409` / `500` / `503`）：

| Method | Endpoint | 说明 |
| :--- | :--- | :--- |
| `GET` | `/api/v1/health` | 服务健康检查与版本信息 |
| `GET` | `/api/v1/status` | 通道、Agent、活跃会话的运行概览快照 |
| `GET` | `/api/v1/config` | 返回当前已加载的完整配置 |
| `GET` / `POST` | `/api/v1/channels` | 列出所有消息通道 / 新增通道配置 |
| `GET` / `DELETE` | `/api/v1/channels/{id}` | 查询 / 删除指定消息通道 |
| `GET` | `/api/v1/agents` | 列出所有已配置 Agent 驱动 |
| `GET` | `/api/v1/agents/{id}` | 查询指定 Agent 详情 |
| `GET` / `PUT` | `/api/v1/agents/{id}/persona` | 读取 / 保存指定 Agent 绑定的 `SOUL.md` 人设 |
| `GET` | `/api/v1/bindings` | 查询 `channel ↔ agent` 路由绑定关系 |
| `GET` | `/api/v1/sessions` | 列出当前活跃会话映射 |
| `DELETE` | `/api/v1/sessions/{key}` | 清除 / 重置指定会话上下文 |
| `GET` | `/api/v1/subos` | 查询 `xlings subos list --json` 沙箱状态 |

---

## 路线图

- [x] C++26 模块化核心骨架（`model` / `process` / `subos` / `channel` / `agent` / `router` / `server`）
- [x] RESTful `/api/v1/*` 控制面与 TypeScript + Vite 控制台
- [x] `mcpplibs.mtest` 单元测试与 `x86_64-openkal` 构建/运行验证
- [ ] OneBot v11 WebSocket 双向长连接、断线重连与事件分发闭环
- [ ] `dsh` 常驻 stdio JSON-RPC 传输与 `miyu-im` 透明 WebSocket 转发
- [ ] `WS /api/v1/events` 实时日志流与前端人设/通道在线编辑面板
- [ ] 本地 SQLite 会话与配置持久化
- [ ] 更多消息通道接入（Telegram / Discord / Matrix）与 HuxerUI 原生桌面客户端（`apps/gui`）

---

## 开发规范

本项目遵循 [`AGENTS.md`](AGENTS.md) 中的工程约束（含单文件 400/600 行红线、C++26 模块分区与嵌套子模块二阶拆分规则、全量 `mwrap` 依赖约束与变更验证清单）。参与贡献或使用 AI Coding Agent 协作前请先阅读该文档。

## License

本项目基于 [MIT License](LICENSE) 开源。

# Noema

[![CI](https://github.com/ACG-j/noema/actions/workflows/ci.yml/badge.svg)](https://github.com/ACG-j/noema/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/ACG-j/noema?include_prereleases)](https://github.com/ACG-j/noema/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

轻量级的多消息通道与多 AI Agent 桥接控制面，把聊天平台、协议端与 AI 助手统一纳管到一个干净的控制台里。

## 项目特色

- **通道与助手解耦**：核心按 `channel` / `agent` / `binding` / `session` 抽象，可按实例独立绑定原生集成（如 Miyu IM）或通用 ACP / Claude / Codex 助手。详见 [`docs/architecture.md`](docs/architecture.md)。
- **分层命令行与零配置启动**：基于 `mcpplibs.cmdline` 分层组织命令，80% 日常操作只需几条命令即可完成，进阶选项按需展开。详见 [`docs/cli.md`](docs/cli.md)。
- **开箱即用的 Web 控制台**：内置极简暗色面板，提供引导向导、多账号实例管理、扫码登录接管与 `WS /api/v1/events` 实时事件流。详见 [`docs/quickstart-qq-miyu.md`](docs/quickstart-qq-miyu.md)。
- **轻量沙箱与安全传输**：使用 `xlings subos` 隔离外部协议端与运行环境，支持 `wss://` TLS、`api_token` 鉴权、CORS 白名单及群聊触发护栏。详见 [`docs/configuration.md`](docs/configuration.md)。
- **现代模块化与跨平台分发**：基于 C++26 Named Modules、`mcpp` 与 OpenKAL 双架构（`x86_64` + `aarch64`）打包，单 `.okb` 文件跨平台运行。详见 [`docs/architecture.md`](docs/architecture.md)。

## 快速开始

```bash
# 1. 通过 xlings 全局安装
xlings install acg-j:noema -g

# 2. 生成默认配置并启动（也可直接运行 noema serve 使用内置默认配置）
noema init
noema serve
```

浏览器打开 `http://127.0.0.1:8787`，在引导页即可完成环境探测、后端部署与助手绑定。

> 也可以从 [Releases](https://github.com/ACG-j/noema/releases) 下载 `noema-openkal.tar.gz` 解压后直接运行；详细说明见 [`docs/cli.md`](docs/cli.md)。

## 常用命令

| 命令 | 说明 |
| :--- | :--- |
| `noema init` | 生成默认用户配置（`~/.config/noema/config.json`，自动探测 Web 面板目录） |
| `noema serve` | 启动控制面与消息运行时（默认 `http://127.0.0.1:8787`） |
| `noema doctor` | 一键检查 `xlings`、协议后端、Miyu 及本机 CLI 助手状态 |
| `noema service list` | 查看受管服务与协议端实例状态（支持 `start` / `stop` / `restart` / `logs`） |
| `noema status` | 输出状态 JSON（加 `--format text` 显示简洁摘要） |

查看进阶选项与专家命令：`noema --help --all`、`noema --help --all --expert`。

<details>
<summary>从源码构建与打包</summary>

### 环境要求

- [`mcpp`](https://github.com/mcpp-community/mcpp)（自动拉取 `llvm@23.1.3` 工具链与依赖）
- Node.js + `pnpm`（构建 Web 控制台）
- `xlings`（可选，用于 SubOS 沙箱管理）

### 构建与测试

```bash
# 编译核心库与 CLI，并运行全量测试
mcpp build
mcpp test

# 构建 Web 控制台（产物输出至 apps/web/dist/）
cd apps/web && pnpm install && pnpm build && cd ../..
```

### 本地运行

```bash
mcpp run -- serve
```

### OpenKAL 双架构打包

```bash
mcpp pack noema --target x86_64-openkal --target aarch64-openkal --pkg-format okb
```

产物位于 `target/dist/noema-<version>.okb`，可通过 `okrun` 在 Linux / macOS / Windows / FreeBSD（`x86_64` / `aarch64`）上直接运行。

</details>

## 文档

- [`docs/cli.md`](docs/cli.md) — 分层命令行指南、配置发现顺序与 Shell 补全
- [`docs/configuration.md`](docs/configuration.md) — 配置文件字段、安全传输与群聊护栏参考
- [`docs/architecture.md`](docs/architecture.md) — 模块化架构、SubOS 隔离、控制面 API 与跨平台分发
- [`docs/quickstart-qq-miyu.md`](docs/quickstart-qq-miyu.md) — QQ（DeepSuki）与 Miyu IM / 通用 ACP 接入与多实例说明
- [`AGENTS.md`](AGENTS.md) — 工程规范、模块拆分决策与变更验证清单

## License

基于 [MIT License](LICENSE) 开源。

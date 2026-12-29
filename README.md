# Noema

[![CI](https://github.com/ACG-j/noema/actions/workflows/ci.yml/badge.svg)](https://github.com/ACG-j/noema/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/license-MIT-blue.svg)](LICENSE)

轻量级的多消息通道与多 AI Agent 桥接控制面，把聊天平台、协议端与 AI 助手统一纳管到一个干净的控制台里。

## 核心特色

- **通道与助手解耦**：核心围绕 `channel` / `agent` / `binding` / `session` 建模，不绑定单一 IM。目前支持 NT QQ（OneBot v11：DeepSukiQQNT / NapCat），并可按实例独立绑定原生集成的 Miyu IM 或通用 ACP / Claude / Codex 助手。
- **开箱即用的 Web 控制台**：内置极简暗色面板，提供首次引导向导、多账号实例独立管理、DeepSuki 扫码登录与联系人/日志接管，支持实时事件推送。
- **轻量隔离与安全传输**：使用 `xlings subos` 隔离外部协议端与运行环境，无需 Docker/Podman；支持 `wss://` TLS、可选 `api_token` 鉴权、CORS 白名单及群聊白名单/@触发护栏。
- **现代模块化与跨平台分发**：基于 C++26 Named Modules、`mcpp` 与 OpenKAL 双架构（`x86_64` + `aarch64`）打包，单 `.okb` 文件即可跨平台运行，前后端彻底分离。

## 快速开始

### 1. 安装

通过 `xlings` 全局安装（推荐）：

```bash
xlings install acg-j:noema -g
```

也可以直接从 [Releases](https://github.com/ACG-j/noema/releases) 下载 `noema-openkal.tar.gz` 并解压（内含 `noema-*.okb`、`web/dist/` 和 `config/noema.example.json`）。

### 2. 配置并启动

```bash
# 使用 Release 解压目录（或 xlings 安装目录 ~/.xlings/data/xpkgs/acg-j-x-noema/*/）下的示例配置
cp config/noema.example.json config/noema.json
# 将 config/noema.json 中的 web_dist_dir 改为对应的 web/dist 路径后启动
noema serve -c config/noema.json
```

打开浏览器访问 `http://127.0.0.1:8787`，即可进入控制台完成向导配置与连接管理。

## 从源码构建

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
cp config/noema.example.json config/noema.json
mcpp run -- serve -c config/noema.json
```

### OpenKAL 双架构打包

```bash
mcpp pack noema --target x86_64-openkal --target aarch64-openkal --pkg-format okb
```

产物位于 `target/dist/noema-<version>.okb`，可通过 `okrun` 直接在 Linux / macOS / Windows / FreeBSD（`x86_64` / `aarch64`）上运行。

## 常用命令

| 命令 | 说明 |
| :--- | :--- |
| `noema serve [-c config]` | 启动控制面与消息运行时（默认 `127.0.0.1:8787`） |
| `noema status [-c config]` | 输出当前配置与通道/助手摘要 JSON |
| `noema subos-check` | 检查 `xlings` 可用性并探测空闲本地端口 |
| `noema version` | 查看当前版本 |

## 参与开发

工程约定、模块拆分规则与验证清单见 [`AGENTS.md`](AGENTS.md)。

## License

基于 [MIT License](LICENSE) 开源。

# Noema Engineering & Agent Guidelines (`AGENTS.md`)

Noema 是一个轻量级、跨消息通道与多 AI Agent 的通用桥接层（当前首个落地通道为 NT QQ / OneBot v11，架构不绑定单一 IM），采用 **C++26 Named Modules + `mcpp` + `xlings subos` + TypeScript/Vite（以及预留的 HuxerUI 桌面端）** 构建。

所有人类开发者与 AI Coding Agent 在本仓库工作时，必须遵循以下规范。

---

## 1. 核心架构边界

1. **前端与核心彻底解耦**：
   - `core/`（核心库 `noema`）承载全部业务、协议、子进程、路由与控制面逻辑。
   - `apps/cli/`（命令行入口）、`apps/web/`（TS + Vite 面板）、`apps/gui/`（未来 HuxerUI 桌面端）只作为薄壳，禁止把协议解析、会话管理或 SubOS 逻辑写进入口层。
2. **术语保持通道无关**：
   - 核心模型、路由和 RESTful API 统一使用 `channel`（消息通道）、`agent`、`binding`、`session`、`persona`，不要在通用抽象层写死 `qq_` 或单一 IM 字段。
   - NT QQ / OneBot v11 的方言细节收敛在 `core/src/channel/` 下的具体实现文件中。
3. **沙箱与进程隔离边界**：
   - 使用 `xlings subos` 隔离外部协议端和可选的 Agent 运行环境，不使用容器（Docker/Podman）。
   - 所有子进程操作必须经过 `noema.process` 模块，禁止在业务模块里散落平台相关的 `fork`/`popen`/`system` 调用，以便未来在 OpenKAL 目标下无缝切换底层实现。

---

## 2. 工具链与依赖规范

1. **编译器与标准**：
   - 统一使用 `mcpp` 管理构建，工具链锁定 `llvm@23.1.3`（与 `openkal-platform` 对齐），标准为 `c++26`。
2. **全量 `mwrap` 模块化依赖**：
   - 第三方 C/C++ 依赖**一律优先使用 `mcpplibs.mwrap` / `mcpplibs.mwrap.*` 提供的 C++23/26 命名模块**（如 `mcpplibs.mwrap.glaze`、`mcpplibs.mwrap.boost.asio` / `.beast` / `.process`、`mcpplibs.mtest`）。
   - 禁止直接引入裸 `compat.*` 头文件依赖或在业务代码里 `#include` 第三方头文件；若所需库尚未封装到 `mwrap`，先在边界隔离或向上游提交 PR 补齐封装。
   - 引入 `mcpplibs.mwrap.boost` 时必须保持 `default-features = false`，仅开启实际使用的模块 feature。
3. **OpenKAL 可移植性**：
   - `noema` CLI 目标需要考虑打包为 OpenKAL 镜像（`x86_64-openkal` / `aarch64-openkal` / `.okb`）。
   - `apps/gui`（HuxerUI）与 OpenKAL 镜像解耦，面向各宿主原生平台单独编译。

---

## 3. 代码规模与现代 C++26 语法规范

1. **单文件行数红线**：
   - **推荐上限**：单个源文件（`.cppm` / `.cpp` / `.ts`）控制在 **400 行以内**。
   - **硬性上限**：严禁超过 **600 行**。接近或达到 400 行时应主动按职责拆文件或拆子模块。
2. **现代 C++26 写法要求**：
   - 业务代码一律使用 `import std;`，禁止手写 `<stdio.h>`、`<iostream>` 等 C/STL 头文件（使用 `std::println`、`std::cerr`、`std::filesystem`）。
   - 错误处理优先使用 `std::expected<T, std::string>`（或领域错误枚举），避免用裸 `bool` 或输出参数传递错误；非异常控制流不要滥用 `throw`。
   - 优先使用聚合结构体 + 指定初始化器（designated initializers）、`std::string_view`、`std::span`、`std::ranges`、`[[nodiscard]]`、智能指针与 RAII，禁止裸 `new`/`delete`。
   - 需要被 `glz::read_json` / `glz::write_json` 编译期反射的结构体**不得定义在匿名命名空间 `namespace { ... }` 中**，必须放在具名命名空间（如 `namespace detail`）以具备外部链接。

---

## 4. 文件命名与模块拆分决策规则

**严禁使用 `mod.cppm`、`index.cppm` 等无语义重名文件。** 采用类似 Rust 2018+ 的语义化布局：模块接口文件名即模块名（`<name>.cppm`），配套实现放在同名目录（`<name>/*.cpp`）中。

当单个领域模块（例如 `agent.cppm`、`channel.cppm`、`server.cppm`）增长需要拆分时，按以下**二阶确定性规则**决策，避免随意混用：

### 第一阶（默认）：模块分区（Module Partitions，`noema.<domain>:<part>`）
* **适用条件**：模块超过 400 行、或内部存在多个并列职责（如 `driver` / `registry` / `claude` / `codex`），但它们仍属于同一领域、对外只需保持单一 `import noema.<domain>;` 入口。
* **目录形态**：
  ```text
  core/src/
  ├── agent.cppm              # export module noema.agent; (仅做 export import :xxx 聚合)
  └── agent/
      ├── driver.cppm         # export module noema.agent:driver;
      ├── registry.cppm       # export module noema.agent:registry;
      ├── registry.cpp        # module noema.agent;
      ├── claude.cppm         # export module noema.agent:claude;
      └── claude.cpp          # module noema.agent;
  ```
* **内部共享工具**：仅模块内部使用的辅助代码使用非导出实现分区 `module noema.<domain>:<helper>;`（不写 `export`）。

### 第二阶（升级条件）：嵌套子模块（Dotted Submodules，`noema.<domain>.<subname>`）
* **触发阈值**：仅当某个子功能满足以下任一条件时，升级为独立嵌套子模块：
  1. 自身需要独立子目录存放 `>= 3` 个实现文件；或
  2. 自身代码总量超过 400 行，且具备独立的状态机、外部协议或单独测试边界（例如完整的 `claude` 流式解析 + 会话池 + 认证子系统，或独立的 `telegram` / `onebot` 通道子系统）。
* **目录形态**：
  ```text
  core/src/
  ├── agent.cppm                  # export module noema.agent; (聚合转发)
  └── agent/
      ├── claude.cppm             # export module noema.agent.claude;
      └── claude/
          ├── stream_parser.cpp   # module noema.agent.claude;
          ├── session_pool.cpp    # module noema.agent.claude;
          └── auth.cpp            # module noema.agent.claude;
  ```

---

## 5. RESTful 控制面 API 与前端规范

1. **API 设计**：
   - 所有控制面接口统一挂载在 `/api/v1/*` 下，严格遵循 RESTful 资源语义：
     - 资源集合：`GET/POST /api/v1/{resources}`
     - 单个资源：`GET/PATCH/PUT/DELETE /api/v1/{resources}/{id}`
     - 子资源：`GET/PUT /api/v1/agents/{id}/persona`
     - 实时流与日志推送（后续扩展）：独立使用 `WS /api/v1/events`
   - 状态码语义清晰：`200` / `201` / `204` / `400` / `404` / `405` / `409` / `500` / `503`。
2. **Web 前端（`apps/web`）**：
   - 保持纯 TypeScript + Vite 打包，不引入 Wasm，确保本地加载速度。
   - `pnpm build` 生成的 `apps/web/dist/` 由 C++ `noema.server` 静态托管。

---

## 6. 变更验证清单

提交或结束一轮改动前，至少执行以下检查：

```bash
# 1. C++26 构建与单元测试
mcpp build
mcpp test

# 2. Web 前端类型检查与打包
cd apps/web && pnpm build

# 3. 检查文件行数是否触及 400/600 红线
wc -l core/src/*.cppm core/src/*/*.cpp apps/cli/*.cpp tests/*.cpp apps/web/src/*.ts

# 4. OpenKAL 双架构交叉编译与合并打包验证（按需）
mcpp build --target x86_64-openkal
mcpp build --target aarch64-openkal
mcpp pack noema --target x86_64-openkal --target aarch64-openkal --pkg-format okb
```

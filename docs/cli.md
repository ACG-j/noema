# 命令行指南（CLI）

Noema 的命令行基于 [`mcpplibs.cmdline`](https://github.com/mcpplibs/cmdline) 构建，采用分层设计：默认 `--help` 只展示 80% 日常高频命令，低频配置与排障命令收进 `--all` 与 `--expert` 层级，避免新手面对一屏参数。

## 三层命令结构

| 层级 | 查看方式 | 包含内容 |
| :--- | :--- | :--- |
| 常用（`common`） | `noema --help` | `init`、`serve`（`start`）、`status`、`doctor`、`service`（`svc`）、`version`、`completions` |
| 进阶（`more`） | `noema --help --all` | `config`（`path` / `show` / `validate`）、`subos-check`、`service bind`、`serve --host`、`serve --require-mention`、`init --port` |
| 专家（`expert`） | `noema --help --all --expert` | `subos`（`list` / `ps` / `logs` / `stop`）、`service remove`（`rm`）、`serve --workers`、`init --host` |

任意子命令都支持查看独立帮助，例如 `noema help service` 或 `noema service --help`。

## 高频命令速查

### 初始化与启动

```bash
# 生成 ~/.config/noema/config.json，自动探测 web/dist 路径
noema init

# 覆盖已有配置
noema init --force

# 直接启动（未找到配置文件时也会按内置默认值启动）
noema serve

# 临时指定端口或配置文件
noema serve -p 9090
noema serve -c ./config/noema.json
```

### 状态检查与环境诊断

```bash
# 一键检查 xlings、Miyu、DeepSuki 与本机 CLI 助手
noema doctor
noema doctor --json

# 状态摘要（默认输出 JSON 便于脚本消费）
noema status
noema status --format text
```

### 管理后端与服务

```bash
noema service list                  # 别名：noema svc ls
noema service start <id>
noema service stop <id>
noema service restart <id>
noema service logs <id> -n 120
```

进阶绑定与清理：

```bash
# 将指定实例绑定为原生直连（如 Miyu IM）或 Noema 通道桥接（如 dsh）
noema service bind <id> --mode native --target miyu_im --port 8301 --restart
noema service bind <id> --mode channel --target dsh --restart
noema service bind <id> --mode none

# 从配置中移除登记（expert）
noema service remove <id>           # 别名：noema svc rm <id>
```

### 配置检查与 SubOS 排障

```bash
# 进阶配置命令
noema config path
noema config validate
noema config show
noema subos-check --start-port 3001

# 专家 SubOS 命令
noema subos list
noema subos ps
noema subos logs <name> -n 80
noema subos stop <name>
```

## 配置文件自动发现顺序

未传 `-c` / `--config` 时，Noema 按以下顺序解析配置文件：

1. `./config/noema.json`
2. `$XDG_CONFIG_HOME/noema/config.json`（未设置时为 `~/.config/noema/config.json`）
3. `./config/noema.example.json`
4. 以上均不存在时：`serve`、`status`、`doctor`、`service list` 会自动回落到内置默认配置（`127.0.0.1:8787`），并自动探测 `web/dist` 目录。

`noema init` 会按以下顺序探测 `web_dist_dir` 并写入规范化绝对路径：

1. `./apps/web/dist`
2. `./web/dist`
3. 可执行文件同级或上级 `web/dist`
4. `$XLINGS_HOME/data/xpkgs/acg-j-x-noema/*/web/dist`（或 `~/.xlings/data/xpkgs/acg-j-x-noema/*/web/dist`）

## Shell 自动补全

补全由命令树动态回答，新增命令后无需重新安装脚本：

```bash
# fish
noema completions fish > ~/.config/fish/completions/noema.fish

# bash
source <(noema completions bash)

# zsh
source <(noema completions zsh)
```

常见拼写/习惯词提示：`up` → `serve`，`check` → `doctor`，`uninstall` → `service remove`。

## 面向 Agent 的内嵌说明（`--agent-skill-doc`）

命令行已通过 `mcpplibs.cmdline`（`agent-skills` feature）和构建脚本 `build.mcpp` 将 `docs/noema-skills/` 下的说明书在编译期嵌入二进制，运行时无需读取外部文档文件：

```bash
# 查看总览、主题索引与全部命令清单
noema --agent-skill-doc

# 查看跨平台配置发现顺序与默认值主题
noema --agent-skill-doc configuration

# 查看某个子命令的说明
noema serve --agent-skill-doc
noema service --agent-skill-doc
```

单元测试会调用 `agent_skills::check` 校验内嵌说明书与命令树完全一致（命令覆盖、选项名、示例解析、关联命令、纯 ASCII 与 100 行上限）。

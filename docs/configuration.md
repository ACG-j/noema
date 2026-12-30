# 配置文件参考

大多数日常场景只需 `noema init` + `noema serve` 或在 Web 控制台中操作；只有需要自定义安全策略、群聊护栏、TLS 证书、外部托管服务或高级参数时，才需要手动编辑 JSON。

完整示例见仓库内的 [`config/noema.example.json`](../config/noema.example.json)。

## 顶层字段

| 字段 | 默认值 | 说明 |
| :--- | :--- | :--- |
| `listen_host` | `"127.0.0.1"` | 控制面 HTTP/WS 监听地址 |
| `listen_port` | `8787` | 控制面端口 |
| `web_dist_dir` | `"apps/web/dist"` | 静态托管的 Web 面板目录（`noema init` 会自动探测写入绝对路径） |
| `personas_dir` | `"config/personas"` | 人设文件目录 |
| `sessions_file` | `""` | 会话映射持久化路径；留空时随配置文件目录生成 `sessions.json` |
| `api_token` | `""` | 可选的控制面访问密钥；非空时 `/api/v1/*` 与 `WS /api/v1/events` 启用校验 |
| `cors_origins` | `[]` | CORS 允许来源白名单；设了 `api_token` 且留空时不输出 `*` |
| `default_agent_id` | `""` | 默认助手 ID（用于控制台与全局回退） |

## 通道（`channels`）

| 字段 | 说明 |
| :--- | :--- |
| `id` | 通道唯一标识 |
| `protocol` | 当前支持 `"onebot_v11"` |
| `driver` | `"deepsuki"` 或 `"napcat"` |
| `endpoint` | OneBot WebSocket 地址，支持 `ws://` 与 `wss://` |
| `access_token` | 连接 OneBot 端时发送的 Bearer Token |
| `tls_ca_file` | 可选，`wss://` 自定义 CA 证书路径（未设时使用系统根证书） |
| `admin_url` | 可选，原厂后台地址（控制台显示直达链接） |
| `enabled` | 是否启用该通道 |
| `require_mention_in_group` | 群聊是否仅在 `@` 机器人时触发 |
| `allow_groups` / `allow_users` | 群/用户白名单；留空表示不限制 |
| `trigger_prefixes` | 可选的文本触发前缀列表 |
| `max_reply_chars` | 单条回复最大字符数，超长按 UTF-8 边界分段（默认 `2000`） |
| `reply_on_error` | Agent 报错时是否把错误回传给聊天窗口 |
| `error_reply_prefix` | 错误回传前缀（默认 `"[noema] "`） |

## 助手（`agents`）

| 字段 | 说明 |
| :--- | :--- |
| `id` | 助手唯一标识 |
| `kind` | `"acp"`（通用 ACP，如 `dsh` / `agy`）、`"claude_cli"` 或 `"codex_cli"` |
| `command` / `args` | 可执行文件与启动参数（如 `dsh` + `["--profile", "acp"]`） |
| `subos_name` | 可选，在指定 `xlings subos` 隔离环境中启动该助手 |
| `persona_file` | 可选，人设 `SOUL.md` 文件路径（仅支持人设注入的驱动生效） |
| `bind_channels` | 绑定到该助手的通道 ID 列表 |
| `enabled` | 是否启用 |

## 托管服务（`services`）

用于把外部协议端或原生集成助手纳入控制台与 `noema service` 管理：

- `kind`：`"systemd_user"`（通过 `systemctl --user` 管理）、`"subos"`（直接管 `xlings subos`）或 `"command"`（通过显式命令与参数数组启停）
- `role`：`"channel"`（协议端实例）或 `"native_agent"`（如 Miyu IM）
- `status_file` / `log_file`：可选的只读状态 JSON 与日志尾部路径
- `backend_kind` / `backend_url` / `backend_env_file` / `backend_config_file`：用于白名单代理接管（如 DeepSuki 扫码登录、状态、联系人与日志）
- `bound_mode` / `bound_target` / `bound_channel_id`：实例当前绑定关系（可通过 `noema service bind` 或控制台直接修改）

修改前可用 `noema config validate` 校验 JSON 结构；运行时修改会通过原子写入（临时文件 + `rename`）落盘，避免配置文件写坏。

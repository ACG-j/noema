# 常见场景：QQ（DeepSuki）与 Miyu IM / ACP 接入

## 方式 A：Miyu IM 原生直连（推荐给 Miyu 用户）

Miyu 自带完整的 `miyu-im` 群聊内核，Noema 不在中间插转发层，只负责安装、配对、生命周期管理与 DeepSuki 扫码接管：

1. 启动控制台：`noema init && noema serve`
2. 浏览器打开 `http://127.0.0.1:8787/#/setup`
3. 选择 **Miyu**（本机已有可直接纳管，或选 `noema-miyu` SubOS 隔离部署）和 **QQ · DeepSuki**
4. 点击执行，Noema 会自动检查/安装缺失组件（索引含 `miyu-agent:miyu` 时优先走 `xlings`，否则回退官方脚本）、对齐 `im.qq.hosts` / `im.qq.ports` 与反向 WS 地址（默认仅监听 `127.0.0.1:8301`）
5. 进入对应实例管理页，直接扫码登录 QQ、查看签名服务健康状态、联系人与日志；后续需要升级隔离 SubOS 里的 `qqnt_onebot` 运行副本时，可在实例详情页点击「升级运行副本」（校验 SHA-256 并自动备份，不碰 `data/` 和登录态）

> **Linux SubOS 前置依赖**：隔离模式（`--sandbox private --net nat`）需要宿主机安装 `bwrap` 与 `pasta`（Ubuntu/Debian：`sudo apt install bubblewrap passt`；Arch：`sudo pacman -S bubblewrap passt`）。可用 `noema doctor` 提前检查。

## 方式 B：通用 ACP 助手桥接（如 `dsh` / `agy`）

对于原生没有 IM 接入层的 CLI/ACP 助手：

1. 在控制台的「助手」页添加或启用对应 `acp` 助手（填写 `command` 与 `args`）
2. 在对应 DeepSuki 实例详情页将绑定切换为 **Noema 桥接**，选择目标助手
3. Noema 会自动禁用该实例指向其他上游的 `reverse_ws`、启停对应 `ChannelConfig` 并独占绑定目标助手
4. 如需自定义人设，在助手详情页编辑 `SOUL.md`（仅对支持人设注入的驱动显示）

## 多账号实例隔离

单个 `qqnt_onebot` 进程登录一个 QQ 账号。需要同时管理多个账号时：

- 在控制台「服务与环境」新建多个 DeepSuki 实例（独立数据目录、独立 SubOS、自动分配空闲端口）
- 每个实例可各自扫码登录不同账号，并独立选择绑定给原生 `Miyu IM` 或某个 Noema 托管的 ACP/CLI 助手

## 安全建议

- **只绑宿主回环**：`xlings subos --publish` 底层走 `pasta`，使用斜杠语法 `--publish 127.0.0.1/6099:6099` 即可仅暴露在宿主机 `127.0.0.1`，不挂到局域网网卡。
- **控制面访问控制**：若需跨机器访问 `8787`，务必在配置中设置 `api_token` 并收紧 `cors_origins`，或通过 SSH 隧道 / 反向代理加密访问。
- **群聊护栏**：上线群聊前建议开启 `require_mention_in_group`，并先用 `allow_users` / `allow_groups` 做小范围验证。

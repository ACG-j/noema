module noema.agent;

import std;
import noema.model;

namespace noema::agent {

std::vector<noema::model::AgentCapabilitiesView> all_agent_capabilities() {
    return {
        {
            .kind = "claude_cli",
            .label = "Claude Code",
            .description = "通过本机 claude 命令行对话，支持编辑 SOUL.md 人设与会话续接",
            .supports_persona_file = true,
            .supports_persona_name = false,
            .is_relay = false,
            .uses_command = true,
            .uses_endpoint = false,
        },
        {
            .kind = "codex_cli",
            .label = "Codex",
            .description = "通过本机 codex 命令行对话，支持编辑 SOUL.md 人设与线程续接",
            .supports_persona_file = true,
            .supports_persona_name = false,
            .is_relay = false,
            .uses_command = true,
            .uses_endpoint = false,
        },
        {
            .kind = "dsh_rpc",
            .label = "DSH 常驻助手",
            .description = "通过常驻 ACP 协议连接本机 dsh，响应快且支持 SOUL.md 人设",
            .supports_persona_file = true,
            .supports_persona_name = false,
            .is_relay = false,
            .uses_command = true,
            .uses_endpoint = false,
        },
        {
            .kind = "miyu_cli",
            .label = "Miyu 命令行对话",
            .description = "调用 miyu ask 对话；人设由 Miyu 自身管理（可填 persona 名称），不读取 SOUL.md",
            .supports_persona_file = false,
            .supports_persona_name = true,
            .is_relay = false,
            .uses_command = true,
            .uses_endpoint = false,
        },
        {
            .kind = "miyu_forward",
            .label = "Miyu 透明转发",
            .description = "将消息平台原样转发给 miyu im；人设、白名单与策略均在 Miyu 面板管理",
            .supports_persona_file = false,
            .supports_persona_name = false,
            .is_relay = true,
            .uses_command = false,
            .uses_endpoint = true,
        },
    };
}

std::optional<noema::model::AgentCapabilitiesView> agent_capabilities_for(std::string_view kind) {
    for (auto cap : all_agent_capabilities()) {
        if (cap.kind == kind) {
            return cap;
        }
    }
    return std::nullopt;
}

std::expected<void, std::string> Registry::register_from_config(const noema::model::AgentConfig& config) {
    if (config.id.empty()) {
        return std::unexpected("agent config id is empty");
    }
    std::unique_ptr<Driver> driver;
    if (config.kind == "claude_cli") {
        driver = make_claude_driver(config);
    } else if (config.kind == "codex_cli") {
        driver = make_codex_driver(config);
    } else if (config.kind == "dsh_rpc") {
        driver = make_dsh_driver(config);
    } else if (config.kind == "miyu_forward") {
        driver = make_miyu_driver(config);
    } else if (config.kind == "miyu_cli") {
        driver = make_miyu_cli_driver(config);
    } else {
        return std::unexpected("unsupported agent kind: " + config.kind);
    }
    return register_driver(config.id, std::move(driver), config);
}

std::expected<void, std::string> Registry::register_driver(
    std::string id,
    std::unique_ptr<Driver> driver,
    noema::model::AgentConfig config) {
    if (id.empty()) {
        return std::unexpected("agent id is empty");
    }
    if (!driver) {
        return std::unexpected("agent driver is null for id: " + id);
    }
    if (config.id.empty()) {
        config.id = id;
    }
    std::shared_ptr<Driver> shared{std::move(driver)};
    std::scoped_lock lock{mutex_};
    drivers_[id] = std::move(shared);
    configs_[std::move(id)] = std::move(config);
    return {};
}

std::expected<void, std::string> Registry::sync_agent(const noema::model::AgentConfig& config) {
    if (config.id.empty()) {
        return std::unexpected("agent config id is empty");
    }
    if (!config.enabled) {
        (void)remove(config.id);
        return {};
    }
    {
        std::scoped_lock lock{mutex_};
        auto drv_it = drivers_.find(config.id);
        auto cfg_it = configs_.find(config.id);
        if (drv_it != drivers_.end() && cfg_it != configs_.end()) {
            const auto& prev = cfg_it->second;
            bool same_driver_spec = prev.kind == config.kind && prev.command == config.command &&
                                    prev.args == config.args && prev.subos_name == config.subos_name &&
                                    prev.endpoint == config.endpoint && prev.access_token == config.access_token &&
                                    prev.self_id == config.self_id && prev.persona_name == config.persona_name;
            if (same_driver_spec) {
                cfg_it->second = config;
                return {};
            }
        }
    }
    return register_from_config(config);
}

bool Registry::remove(std::string_view agent_id) {
    std::scoped_lock lock{mutex_};
    std::string key{agent_id};
    bool removed = drivers_.erase(key) > 0;
    configs_.erase(key);
    return removed;
}

Driver* Registry::find(std::string_view agent_id) const noexcept {
    std::scoped_lock lock{mutex_};
    auto it = drivers_.find(std::string{agent_id});
    return it == drivers_.end() ? nullptr : it->second.get();
}

std::shared_ptr<Driver> Registry::find_shared(std::string_view agent_id) const {
    std::scoped_lock lock{mutex_};
    auto it = drivers_.find(std::string{agent_id});
    return it == drivers_.end() ? nullptr : it->second;
}

std::optional<noema::model::AgentConfig> Registry::find_config(std::string_view agent_id) const {
    std::scoped_lock lock{mutex_};
    auto it = configs_.find(std::string{agent_id});
    if (it == configs_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<std::string> Registry::ids() const {
    std::scoped_lock lock{mutex_};
    std::vector<std::string> out;
    out.reserve(drivers_.size());
    for (const auto& [id, _] : drivers_) {
        out.push_back(id);
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace noema::agent

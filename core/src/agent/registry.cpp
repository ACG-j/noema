module noema.agent;

import std;
import noema.model;

namespace noema::agent {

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
    drivers_[id] = std::move(driver);
    configs_[std::move(id)] = std::move(config);
    return {};
}

Driver* Registry::find(std::string_view agent_id) const noexcept {
    auto it = drivers_.find(std::string{agent_id});
    return it == drivers_.end() ? nullptr : it->second.get();
}

std::optional<noema::model::AgentConfig> Registry::find_config(std::string_view agent_id) const {
    auto it = configs_.find(std::string{agent_id});
    if (it == configs_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    out.reserve(drivers_.size());
    for (const auto& [id, _] : drivers_) {
        out.push_back(id);
    }
    std::ranges::sort(out);
    return out;
}

}  // namespace noema::agent

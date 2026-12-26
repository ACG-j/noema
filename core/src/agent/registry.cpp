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
    } else {
        return std::unexpected("unsupported agent kind: " + config.kind);
    }
    drivers_[config.id] = std::move(driver);
    return {};
}

Driver* Registry::find(std::string_view agent_id) const noexcept {
    auto it = drivers_.find(std::string{agent_id});
    return it == drivers_.end() ? nullptr : it->second.get();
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

export module noema.agent;

import std;
import noema.model;
import noema.process;

export namespace noema::agent {

struct InvokeContext {
    std::string session_id{};
    std::string system_prompt{};
    noema::model::IncomingMessage message{};
};

struct InvokeReply {
    std::string text{};
    std::string session_id{};
};

class Driver {
public:
    virtual ~Driver() = default;
    [[nodiscard]] virtual std::string_view kind() const noexcept = 0;
    [[nodiscard]] virtual noema::process::RunSpec build_command(const InvokeContext& ctx) const = 0;
    [[nodiscard]] virtual std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) = 0;
};

[[nodiscard]] std::expected<InvokeReply, std::string> parse_claude_json_output(
    std::string_view stdout_text,
    std::string_view fallback_session_id = {});

[[nodiscard]] std::expected<InvokeReply, std::string> parse_codex_jsonl_output(
    std::string_view stdout_text,
    std::string_view fallback_session_id = {});

[[nodiscard]] std::expected<InvokeReply, std::string> parse_miyu_json_output(
    std::string_view stdout_text,
    std::string_view fallback_session_id = {});

[[nodiscard]] std::vector<noema::model::AgentCapabilitiesView> all_agent_capabilities();
[[nodiscard]] std::optional<noema::model::AgentCapabilitiesView> agent_capabilities_for(std::string_view kind);

std::unique_ptr<Driver> make_claude_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_codex_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_dsh_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_miyu_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_miyu_cli_driver(noema::model::AgentConfig config);

class Registry {
public:
    std::expected<void, std::string> register_from_config(const noema::model::AgentConfig& config);
    std::expected<void, std::string> register_driver(
        std::string id,
        std::unique_ptr<Driver> driver,
        noema::model::AgentConfig config = {});
    std::expected<void, std::string> sync_agent(const noema::model::AgentConfig& config);
    bool remove(std::string_view agent_id);

    [[nodiscard]] Driver* find(std::string_view agent_id) const noexcept;
    [[nodiscard]] std::shared_ptr<Driver> find_shared(std::string_view agent_id) const;
    [[nodiscard]] std::optional<noema::model::AgentConfig> find_config(std::string_view agent_id) const;
    [[nodiscard]] std::vector<std::string> ids() const;

private:
    mutable std::mutex mutex_{};
    std::unordered_map<std::string, std::shared_ptr<Driver>> drivers_{};
    std::unordered_map<std::string, noema::model::AgentConfig> configs_{};
};

}  // namespace noema::agent

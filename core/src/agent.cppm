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

std::unique_ptr<Driver> make_claude_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_codex_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_dsh_driver(noema::model::AgentConfig config);
std::unique_ptr<Driver> make_miyu_driver(noema::model::AgentConfig config);

class Registry {
public:
    std::expected<void, std::string> register_from_config(const noema::model::AgentConfig& config);
    [[nodiscard]] Driver* find(std::string_view agent_id) const noexcept;
    [[nodiscard]] std::vector<std::string> ids() const;

private:
    std::unordered_map<std::string, std::unique_ptr<Driver>> drivers_{};
};

}  // namespace noema::agent

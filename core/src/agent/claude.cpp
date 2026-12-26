module noema.agent;

import std;
import noema.model;
import noema.process;

namespace noema::agent {

namespace {

class ClaudeCliDriver final : public Driver {
public:
    explicit ClaudeCliDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "claude_cli"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        std::vector<std::string> args{
            "-p",
            ctx.message.text,
            "--output-format",
            "json",
        };
        if (!ctx.system_prompt.empty()) {
            args.emplace_back("--system-prompt");
            args.push_back(ctx.system_prompt);
        }
        if (!ctx.session_id.empty()) {
            args.emplace_back("--resume");
            args.push_back(ctx.session_id);
        }
        std::string bin = config_.command.empty() ? "claude" : config_.command;
        if (!config_.subos_name.empty()) {
            std::vector<std::string> wrapped{"subos", "exec", config_.subos_name, "--", bin};
            wrapped.insert(wrapped.end(), args.begin(), args.end());
            return noema::process::RunSpec{.executable = "xlings", .args = std::move(wrapped)};
        }
        return noema::process::RunSpec{.executable = std::move(bin), .args = std::move(args)};
    }

    std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) override {
        auto res = noema::process::run_capture(build_command(ctx));
        if (!res) {
            return std::unexpected(res.error());
        }
        if (res->exit_code != 0) {
            return std::unexpected("claude exited with code " + std::to_string(res->exit_code) + ": " +
                                   res->stderr_text);
        }
        return InvokeReply{.text = res->stdout_text, .session_id = ctx.session_id};
    }

private:
    noema::model::AgentConfig config_;
};

}  // namespace

std::unique_ptr<Driver> make_claude_driver(noema::model::AgentConfig config) {
    return std::make_unique<ClaudeCliDriver>(std::move(config));
}

}  // namespace noema::agent

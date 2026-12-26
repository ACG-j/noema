module noema.agent;

import std;
import noema.model;
import noema.process;

namespace noema::agent {

namespace {

class DshRpcDriver final : public Driver {
public:
    explicit DshRpcDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "dsh_rpc"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        (void)ctx;
        std::string bin = config_.command.empty() ? "dsh" : config_.command;
        return noema::process::RunSpec{.executable = std::move(bin), .args = {"--stdio"}};
    }

    std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) override {
        (void)ctx;
        return std::unexpected("dsh persistent JSON-RPC transport is not connected yet");
    }

private:
    noema::model::AgentConfig config_;
};

}  // namespace

std::unique_ptr<Driver> make_dsh_driver(noema::model::AgentConfig config) {
    return std::make_unique<DshRpcDriver>(std::move(config));
}

}  // namespace noema::agent

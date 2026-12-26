module noema.agent;

import std;
import noema.model;
import noema.process;

namespace noema::agent {

namespace {

class MiyuForwardDriver final : public Driver {
public:
    explicit MiyuForwardDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "miyu_forward"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        (void)ctx;
        std::string bin = config_.command.empty() ? "miyu-im" : config_.command;
        return noema::process::RunSpec{.executable = std::move(bin), .args = {}};
    }

    std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) override {
        (void)ctx;
        return std::unexpected("miyu-im uses transparent channel WebSocket forwarding");
    }

private:
    noema::model::AgentConfig config_;
};

}  // namespace

std::unique_ptr<Driver> make_miyu_driver(noema::model::AgentConfig config) {
    return std::make_unique<MiyuForwardDriver>(std::move(config));
}

}  // namespace noema::agent

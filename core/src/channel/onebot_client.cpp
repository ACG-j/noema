module noema.channel;

import std;
import noema.model;

namespace noema::channel {

OneBotClient::OneBotClient(noema::model::ChannelConfig config) : config_(std::move(config)) {}

const noema::model::ChannelConfig& OneBotClient::config() const noexcept {
    return config_;
}

DialectCapabilities OneBotClient::capabilities() const {
    return capabilities_for(config_.driver);
}

bool OneBotClient::connected() const noexcept {
    return connected_;
}

std::expected<void, std::string> OneBotClient::connect() {
    if (config_.endpoint.empty()) {
        return std::unexpected("endpoint is empty for channel: " + config_.id);
    }
    connected_ = true;
    return {};
}

void OneBotClient::disconnect() noexcept {
    connected_ = false;
}

}  // namespace noema::channel

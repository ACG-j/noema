export module noema.channel;

import std;
import noema.model;

export namespace noema::channel {

struct DialectCapabilities {
    std::string driver_name{};
    bool supports_forward_msg{true};
    bool supports_poke{false};
    bool uses_cq_code_images{true};
};

DialectCapabilities capabilities_for(std::string_view driver_name);

std::expected<std::string, std::string> build_onebot_send_json(
    const noema::model::OutgoingMessage& outgoing,
    std::string_view driver_name);

class OneBotClient {
public:
    explicit OneBotClient(noema::model::ChannelConfig config);

    [[nodiscard]] const noema::model::ChannelConfig& config() const noexcept;
    [[nodiscard]] DialectCapabilities capabilities() const;
    [[nodiscard]] bool connected() const noexcept;

    std::expected<void, std::string> connect();
    void disconnect() noexcept;

private:
    noema::model::ChannelConfig config_;
    bool connected_{false};
};

}  // namespace noema::channel

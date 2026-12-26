export module noema.channel;

import std;
import noema.model;
import mcpplibs.mwrap.boost.asio;

export namespace noema::channel {

struct DialectCapabilities {
    std::string driver_name{};
    bool supports_forward_msg{true};
    bool supports_poke{false};
    bool uses_cq_code_images{true};
};

struct WsEndpoint {
    std::string host{};
    std::string port{};
    std::string target{"/"};
    bool tls{false};
};

struct WsHeader {
    std::string name{};
    std::string value{};
};

[[nodiscard]] DialectCapabilities capabilities_for(std::string_view driver_name);

[[nodiscard]] std::expected<WsEndpoint, std::string> parse_ws_endpoint(std::string_view url);

[[nodiscard]] std::expected<std::optional<noema::model::IncomingMessage>, std::string> parse_onebot_event(
    std::string_view channel_id,
    std::string_view raw_json);

[[nodiscard]] std::expected<std::string, std::string> build_onebot_send_json(
    const noema::model::OutgoingMessage& outgoing,
    std::string_view driver_name);

class OneBotClient {
public:
    using MessageCallback = std::function<void(noema::model::IncomingMessage)>;
    using RawFrameCallback = std::function<void(std::string)>;
    using StatusCallback = std::function<void(bool connected, std::string reason)>;

    explicit OneBotClient(noema::model::ChannelConfig config);
    ~OneBotClient();

    OneBotClient(const OneBotClient&) = delete;
    OneBotClient& operator=(const OneBotClient&) = delete;
    OneBotClient(OneBotClient&&) noexcept;
    OneBotClient& operator=(OneBotClient&&) noexcept;

    [[nodiscard]] const noema::model::ChannelConfig& config() const noexcept;
    [[nodiscard]] DialectCapabilities capabilities() const;
    [[nodiscard]] bool connected() const noexcept;

    std::expected<void, std::string> start(
        boost::asio::io_context& io,
        MessageCallback on_message,
        StatusCallback on_status = {},
        std::vector<WsHeader> extra_headers = {});

    std::expected<void, std::string> start_raw(
        boost::asio::io_context& io,
        RawFrameCallback on_raw_frame,
        StatusCallback on_status = {},
        std::vector<WsHeader> extra_headers = {});

    std::expected<void, std::string> send_message(const noema::model::OutgoingMessage& outgoing);
    void send_raw(std::string payload);
    void stop();

private:
    class Session;

    noema::model::ChannelConfig config_;
    std::shared_ptr<Session> session_{};
};

}  // namespace noema::channel

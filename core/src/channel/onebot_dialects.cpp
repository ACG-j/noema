module noema.channel;

import std;
import noema.model;
import mcpplibs.mwrap.glaze;

namespace noema::channel {

namespace detail {

using OneBotId = std::variant<std::int64_t, std::string>;

struct GroupMsgParams {
    OneBotId group_id{};
    std::string message{};
};

struct PrivateMsgParams {
    OneBotId user_id{};
    std::string message{};
};

template <class Params>
struct OneBotActionEnvelope {
    std::string action{};
    Params params{};
    std::string echo{};
};

OneBotId to_onebot_id(std::string_view raw) {
    if (!raw.empty()) {
        std::int64_t parsed = 0;
        auto [ptr, ec] = std::from_chars(raw.data(), raw.data() + raw.size(), parsed);
        if (ec == std::errc{} && ptr == raw.data() + raw.size()) {
            return parsed;
        }
    }
    return std::string{raw};
}

}  // namespace detail

DialectCapabilities capabilities_for(std::string_view driver_name) {
    if (driver_name == "deepsuki" || driver_name == "napcat") {
        return DialectCapabilities{
            .driver_name = std::string{driver_name},
            .supports_forward_msg = true,
            .supports_poke = true,
            .uses_cq_code_images = true,
        };
    }
    return DialectCapabilities{
        .driver_name = std::string{driver_name},
        .supports_forward_msg = false,
        .supports_poke = false,
        .uses_cq_code_images = true,
    };
}

std::expected<std::string, std::string> build_onebot_send_json(
    const noema::model::OutgoingMessage& outgoing,
    std::string_view driver_name) {
    (void)driver_name;
    if (outgoing.chat_type == "private") {
        detail::OneBotActionEnvelope<detail::PrivateMsgParams> env{
            .action = "send_private_msg",
            .params =
                detail::PrivateMsgParams{
                    .user_id = detail::to_onebot_id(outgoing.chat_id),
                    .message = outgoing.text,
                },
            .echo = outgoing.channel_id,
        };
        auto encoded = glz::write_json(env);
        if (!encoded) {
            return std::unexpected("failed to serialize send_private_msg");
        }
        return *encoded;
    }

    detail::OneBotActionEnvelope<detail::GroupMsgParams> env{
        .action = "send_group_msg",
        .params =
            detail::GroupMsgParams{
                .group_id = detail::to_onebot_id(outgoing.chat_id),
                .message = outgoing.text,
            },
        .echo = outgoing.channel_id,
    };
    auto encoded = glz::write_json(env);
    if (!encoded) {
        return std::unexpected("failed to serialize send_group_msg");
    }
    return *encoded;
}

}  // namespace noema::channel

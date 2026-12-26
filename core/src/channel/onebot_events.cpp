module noema.channel;

import std;
import noema.model;
import mcpplibs.mwrap.glaze;

namespace noema::channel {

namespace {

std::string trim_copy(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return std::string{s};
}

const glz::generic* find_field(const glz::generic::object_t& obj, std::string_view key) {
    auto it = obj.find(std::string{key});
    return it == obj.end() ? nullptr : &it->second;
}

std::string read_string_or_id(const glz::generic::object_t& obj, std::string_view key) {
    const auto* val = find_field(obj, key);
    if (!val) {
        return {};
    }
    if (val->is_string()) {
        return val->get_string();
    }
    if (val->is_number()) {
        return std::to_string(static_cast<std::int64_t>(std::llround(val->get_number())));
    }
    return {};
}

std::int64_t read_int64(const glz::generic::object_t& obj, std::string_view key) {
    const auto* val = find_field(obj, key);
    if (!val) {
        return 0;
    }
    if (val->is_number()) {
        return static_cast<std::int64_t>(std::llround(val->get_number()));
    }
    if (val->is_string()) {
        std::int64_t out = 0;
        const auto& str = val->get_string();
        auto [ptr, ec] = std::from_chars(str.data(), str.data() + str.size(), out);
        if (ec == std::errc{} && ptr == str.data() + str.size()) {
            return out;
        }
    }
    return 0;
}

void parse_cq_string(
    std::string_view raw,
    std::string_view self_id,
    std::string& text_out,
    std::vector<std::string>& attachments_out,
    bool& mentioned_self) {
    std::size_t pos = 0;
    while (pos < raw.size()) {
        auto start = raw.find("[CQ:", pos);
        if (start == std::string_view::npos) {
            text_out.append(raw.substr(pos));
            break;
        }
        text_out.append(raw.substr(pos, start - pos));
        auto end = raw.find(']', start);
        if (end == std::string_view::npos) {
            text_out.append(raw.substr(start));
            break;
        }
        std::string_view body = raw.substr(start + 4, end - (start + 4));
        auto comma = body.find(',');
        std::string_view cq_type = comma == std::string_view::npos ? body : body.substr(0, comma);
        std::string_view params = comma == std::string_view::npos ? std::string_view{} : body.substr(comma + 1);

        auto extract_param = [&](std::string_view wanted) -> std::string_view {
            std::size_t p = 0;
            while (p < params.size()) {
                auto next = params.find(',', p);
                auto kv = next == std::string_view::npos ? params.substr(p) : params.substr(p, next - p);
                if (auto eq = kv.find('='); eq != std::string_view::npos) {
                    if (kv.substr(0, eq) == wanted) {
                        return kv.substr(eq + 1);
                    }
                }
                if (next == std::string_view::npos) break;
                p = next + 1;
            }
            return {};
        };

        if (cq_type == "at") {
            auto qq = extract_param("qq");
            if (!self_id.empty() && qq == self_id) {
                mentioned_self = true;
            }
        } else if (cq_type == "image" || cq_type == "record" || cq_type == "video" || cq_type == "file") {
            auto url = extract_param("url");
            if (url.empty()) {
                url = extract_param("file");
            }
            if (!url.empty()) {
                attachments_out.emplace_back(url);
            }
        }
        pos = end + 1;
    }
}

void parse_segment_array(
    const glz::generic::array_t& segments,
    std::string_view self_id,
    std::string& text_out,
    std::vector<std::string>& attachments_out,
    bool& mentioned_self) {
    for (const auto& item : segments) {
        if (!item.is_object()) continue;
        const auto& seg = item.get_object();
        std::string type = read_string_or_id(seg, "type");
        const auto* data_val = find_field(seg, "data");
        if (!data_val || !data_val->is_object()) continue;
        const auto& data = data_val->get_object();

        if (type == "text") {
            text_out.append(read_string_or_id(data, "text"));
        } else if (type == "at") {
            std::string qq = read_string_or_id(data, "qq");
            if (!self_id.empty() && qq == self_id) {
                mentioned_self = true;
            }
        } else if (type == "image" || type == "record" || type == "video" || type == "file") {
            std::string url = read_string_or_id(data, "url");
            if (url.empty()) {
                url = read_string_or_id(data, "file");
            }
            if (!url.empty()) {
                attachments_out.push_back(std::move(url));
            }
        }
    }
}

}  // namespace

std::expected<WsEndpoint, std::string> parse_ws_endpoint(std::string_view url) {
    if (url.empty()) {
        return std::unexpected("websocket endpoint is empty");
    }

    WsEndpoint ep{};
    std::string_view rest = url;
    if (rest.starts_with("ws://")) {
        ep.tls = false;
        rest.remove_prefix(5);
    } else if (rest.starts_with("wss://")) {
        ep.tls = true;
        rest.remove_prefix(6);
    } else {
        return std::unexpected("websocket endpoint must start with ws:// or wss://");
    }

    auto slash = rest.find('/');
    std::string_view authority = slash == std::string_view::npos ? rest : rest.substr(0, slash);
    ep.target = slash == std::string_view::npos ? "/" : std::string{rest.substr(slash)};

    if (authority.empty()) {
        return std::unexpected("websocket endpoint missing host");
    }

    if (authority.front() == '[') {
        auto close_bracket = authority.find(']');
        if (close_bracket == std::string_view::npos) {
            return std::unexpected("malformed IPv6 host in websocket endpoint");
        }
        ep.host = std::string{authority.substr(1, close_bracket - 1)};
        auto after = authority.substr(close_bracket + 1);
        if (after.starts_with(':')) {
            ep.port = std::string{after.substr(1)};
        }
    } else if (auto colon = authority.rfind(':'); colon != std::string_view::npos) {
        ep.host = std::string{authority.substr(0, colon)};
        ep.port = std::string{authority.substr(colon + 1)};
    } else {
        ep.host = std::string{authority};
    }

    if (ep.host.empty()) {
        return std::unexpected("websocket endpoint missing host");
    }
    if (ep.port.empty()) {
        ep.port = ep.tls ? "443" : "80";
    }
    return ep;
}

std::expected<std::optional<noema::model::IncomingMessage>, std::string> parse_onebot_event(
    std::string_view channel_id,
    std::string_view raw_json) {
    glz::generic doc{};
    auto ec = glz::read_json(doc, raw_json);
    if (ec) {
        return std::unexpected("invalid OneBot JSON: " + glz::format_error(ec, raw_json));
    }
    if (!doc.is_object()) {
        return std::optional<noema::model::IncomingMessage>{std::nullopt};
    }

    const auto& obj = doc.get_object();
    std::string post_type = read_string_or_id(obj, "post_type");
    if (post_type != "message") {
        // Heartbeats (meta_event), notices, requests, or action responses (echo/status) are not inbound chats.
        return std::optional<noema::model::IncomingMessage>{std::nullopt};
    }

    std::string self_id = read_string_or_id(obj, "self_id");
    std::string user_id = read_string_or_id(obj, "user_id");
    if (!self_id.empty() && user_id == self_id) {
        return std::optional<noema::model::IncomingMessage>{std::nullopt};
    }

    std::string message_type = read_string_or_id(obj, "message_type");
    if (message_type.empty()) {
        message_type = find_field(obj, "group_id") != nullptr ? "group" : "private";
    }

    std::string chat_id = message_type == "group" ? read_string_or_id(obj, "group_id") : user_id;
    if (chat_id.empty()) {
        return std::unexpected("OneBot message event missing group_id/user_id");
    }

    noema::model::IncomingMessage msg{
        .channel_id = std::string{channel_id},
        .chat_id = std::move(chat_id),
        .chat_type = std::move(message_type),
        .sender_id = std::move(user_id),
        .timestamp = read_int64(obj, "time"),
    };

    if (const auto* sender_val = find_field(obj, "sender"); sender_val && sender_val->is_object()) {
        const auto& sender = sender_val->get_object();
        msg.sender_name = read_string_or_id(sender, "card");
        if (msg.sender_name.empty()) {
            msg.sender_name = read_string_or_id(sender, "nickname");
        }
    }

    std::string text;
    if (const auto* message_val = find_field(obj, "message")) {
        if (message_val->is_array()) {
            parse_segment_array(message_val->get_array(), self_id, text, msg.attachments, msg.mentioned_self);
        } else if (message_val->is_string()) {
            parse_cq_string(message_val->get_string(), self_id, text, msg.attachments, msg.mentioned_self);
        }
    }
    if (text.empty()) {
        std::string raw_msg = read_string_or_id(obj, "raw_message");
        if (!raw_msg.empty()) {
            parse_cq_string(raw_msg, self_id, text, msg.attachments, msg.mentioned_self);
        }
    }

    msg.text = trim_copy(text);
    if (msg.text.empty() && msg.attachments.empty()) {
        return std::optional<noema::model::IncomingMessage>{std::nullopt};
    }

    return std::optional<noema::model::IncomingMessage>{std::move(msg)};
}

}  // namespace noema::channel

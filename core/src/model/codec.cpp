module noema.model;

import std;
import mcpplibs.mwrap.glaze;

namespace noema::model {

namespace {

template <class T>
std::expected<std::string, std::string> encode_pretty(const T& value) {
    auto out = glz::write<glz::opts{.prettify = true}>(value);
    if (!out) {
        return std::unexpected(std::string{"glaze serialize failed: "} + glz::format_error(out.error()));
    }
    return *out;
}

template <class T>
std::expected<T, std::string> decode_json(std::string_view json_text) {
    T obj{};
    auto ec = glz::read_json(obj, json_text);
    if (ec) {
        return std::unexpected(glz::format_error(ec, json_text));
    }
    return obj;
}

}  // namespace

std::expected<std::string, std::string> to_json(const AppConfig& config) {
    return encode_pretty(config);
}

std::expected<AppConfig, std::string> parse_config_json(std::string_view json_text) {
    return decode_json<AppConfig>(json_text);
}

std::expected<AppConfig, std::string> load_config_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return std::unexpected("failed to open config file: " + path.string());
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return parse_config_json(content);
}

std::expected<void, std::string> save_config_file(const std::filesystem::path& path, const AppConfig& config) {
    auto encoded = to_json(config);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        return std::unexpected("failed to write config file: " + path.string());
    }
    ofs << *encoded << '\n';
    return {};
}

std::expected<std::string, std::string> to_json(const ChannelConfig& channel) {
    return encode_pretty(channel);
}

std::expected<std::string, std::string> to_json(const std::vector<ChannelConfig>& channels) {
    return encode_pretty(channels);
}

std::expected<ChannelConfig, std::string> parse_channel_json(std::string_view json_text) {
    return decode_json<ChannelConfig>(json_text);
}

std::expected<std::string, std::string> to_json(const AgentConfig& agent) {
    return encode_pretty(agent);
}

std::expected<std::string, std::string> to_json(const std::vector<AgentConfig>& agents) {
    return encode_pretty(agents);
}

std::expected<std::string, std::string> to_json(const std::vector<BindingView>& bindings) {
    return encode_pretty(bindings);
}

std::expected<std::string, std::string> to_json(const std::vector<SessionView>& sessions) {
    return encode_pretty(sessions);
}

std::expected<std::string, std::string> to_json(const PersonaDocument& doc) {
    return encode_pretty(doc);
}

std::expected<PersonaDocument, std::string> parse_persona_json(std::string_view json_text) {
    return decode_json<PersonaDocument>(json_text);
}

std::expected<std::string, std::string> to_json(const StatusSnapshot& snapshot) {
    return encode_pretty(snapshot);
}

std::expected<std::string, std::string> to_json(const IncomingMessage& msg) {
    return encode_pretty(msg);
}

std::expected<IncomingMessage, std::string> parse_incoming_json(std::string_view json_text) {
    return decode_json<IncomingMessage>(json_text);
}

}  // namespace noema::model

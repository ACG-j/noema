module noema.server;

import std;
import noema.model;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

namespace {

const glz::generic* field_ptr(const glz::generic::object_t& obj, std::string_view key) {
    auto it = obj.find(std::string{key});
    return it == obj.end() ? nullptr : &it->second;
}

bool apply_string(const glz::generic::object_t& obj, std::string_view key, std::string& target) {
    const auto* val = field_ptr(obj, key);
    if (!val) return true;
    if (!val->is_string()) return false;
    target = val->get_string();
    return true;
}

bool apply_bool(const glz::generic::object_t& obj, std::string_view key, bool& target) {
    const auto* val = field_ptr(obj, key);
    if (!val) return true;
    if (!val->is_boolean()) return false;
    target = val->get_boolean();
    return true;
}

bool apply_size(const glz::generic::object_t& obj, std::string_view key, std::size_t& target) {
    const auto* val = field_ptr(obj, key);
    if (!val) return true;
    if (!val->is_number()) return false;
    double raw = val->get_number();
    if (raw < 0.0) return false;
    target = static_cast<std::size_t>(std::llround(raw));
    return true;
}

bool apply_string_vec(const glz::generic::object_t& obj, std::string_view key, std::vector<std::string>& target) {
    const auto* val = field_ptr(obj, key);
    if (!val) return true;
    if (!val->is_array()) return false;
    std::vector<std::string> next;
    for (const auto& item : val->get_array()) {
        if (!item.is_string()) return false;
        next.push_back(item.get_string());
    }
    target = std::move(next);
    return true;
}

}  // namespace

std::expected<noema::model::ChannelConfig, std::string> patch_channel_json(
    const noema::model::ChannelConfig& base,
    std::string_view patch_json) {
    glz::generic doc{};
    if (auto ec = glz::read_json(doc, patch_json); ec || !doc.is_object()) {
        return std::unexpected("invalid JSON object for channel patch");
    }
    const auto& obj = doc.get_object();
    noema::model::ChannelConfig out = base;

    if (const auto* id_val = field_ptr(obj, "id")) {
        if (!id_val->is_string() || id_val->get_string() != base.id) {
            return std::unexpected("channel id cannot be changed via PATCH");
        }
    }
    if (!apply_string(obj, "protocol", out.protocol) ||
        !apply_string(obj, "driver", out.driver) ||
        !apply_string(obj, "subos_name", out.subos_name) ||
        !apply_string(obj, "endpoint", out.endpoint) ||
        !apply_string(obj, "access_token", out.access_token) ||
        !apply_string(obj, "tls_ca_file", out.tls_ca_file) ||
        !apply_string(obj, "admin_url", out.admin_url) ||
        !apply_bool(obj, "enabled", out.enabled) ||
        !apply_bool(obj, "require_mention_in_group", out.require_mention_in_group) ||
        !apply_string_vec(obj, "allow_groups", out.allow_groups) ||
        !apply_string_vec(obj, "allow_users", out.allow_users) ||
        !apply_string_vec(obj, "trigger_prefixes", out.trigger_prefixes) ||
        !apply_size(obj, "max_reply_chars", out.max_reply_chars) ||
        !apply_bool(obj, "reply_on_error", out.reply_on_error) ||
        !apply_string(obj, "error_reply_prefix", out.error_reply_prefix)) {
        return std::unexpected("invalid field type in channel patch");
    }
    return out;
}

std::expected<noema::model::AgentConfig, std::string> patch_agent_json(
    const noema::model::AgentConfig& base,
    std::string_view patch_json) {
    glz::generic doc{};
    if (auto ec = glz::read_json(doc, patch_json); ec || !doc.is_object()) {
        return std::unexpected("invalid JSON object for agent patch");
    }
    const auto& obj = doc.get_object();
    noema::model::AgentConfig out = base;

    if (const auto* id_val = field_ptr(obj, "id")) {
        if (!id_val->is_string() || id_val->get_string() != base.id) {
            return std::unexpected("agent id cannot be changed via PATCH");
        }
    }
    if (!apply_string(obj, "kind", out.kind) ||
        !apply_string(obj, "command", out.command) ||
        !apply_string_vec(obj, "args", out.args) ||
        !apply_string(obj, "subos_name", out.subos_name) ||
        !apply_string(obj, "endpoint", out.endpoint) ||
        !apply_string(obj, "access_token", out.access_token) ||
        !apply_string(obj, "self_id", out.self_id) ||
        !apply_string(obj, "persona_file", out.persona_file) ||
        !apply_string(obj, "persona_name", out.persona_name) ||
        !apply_string(obj, "admin_url", out.admin_url) ||
        !apply_string_vec(obj, "bind_channels", out.bind_channels) ||
        !apply_bool(obj, "enabled", out.enabled)) {
        return std::unexpected("invalid field type in agent patch");
    }
    return out;
}

}  // namespace noema::server::detail

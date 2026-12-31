module noema.agent;

import std;
import noema.model;
import mcpplibs.mwrap.glaze;

namespace noema::agent::detail {

using RpcId = std::variant<std::int64_t, std::string>;

enum class RpcLineKind {
    ignore,
    notification_chunk,
    server_request,
    response,
};

struct DecodedRpcLine {
    RpcLineKind kind{RpcLineKind::ignore};
    std::optional<RpcId> id{};
    std::string method{};
    std::string session_id{};
    std::string text{};
    std::string permission_option{};
    std::string error{};
};

struct ClientInfo {
    std::string name{"noema"};
    std::string version{std::string{noema::model::kVersion}};
};

struct InitializeParams {
    int protocolVersion{1};
    ClientInfo clientInfo{};
    std::map<std::string, std::string> clientCapabilities{};
};

struct SessionNewParams {
    std::string cwd{};
    std::vector<std::string> mcpServers{};
};

struct SessionResumeParams {
    std::string sessionId{};
    std::string cwd{};
    std::vector<std::string> mcpServers{};
};

struct PromptTextBlock {
    std::string type{"text"};
    std::string text{};
};

struct SessionPromptParams {
    std::string sessionId{};
    std::vector<PromptTextBlock> prompt{};
};

template <class Params>
struct RpcRequest {
    std::string jsonrpc{"2.0"};
    std::int64_t id{0};
    std::string method{};
    Params params{};
};

struct PermissionSelectedOutcome {
    std::string outcome{"selected"};
    std::string optionId{};
};

struct PermissionCancelledOutcome {
    std::string outcome{"cancelled"};
};

struct PermissionResultSelected {
    PermissionSelectedOutcome outcome{};
};

struct PermissionResultCancelled {
    PermissionCancelledOutcome outcome{};
};

template <class Result>
struct RpcResultResponse {
    std::string jsonrpc{"2.0"};
    RpcId id{};
    Result result{};
};

struct RpcErrorBody {
    int code{-32601};
    std::string message{};
};

struct RpcErrorResponse {
    std::string jsonrpc{"2.0"};
    RpcId id{};
    RpcErrorBody error{};
};

namespace {

const glz::generic* field_ptr(const glz::generic::object_t& obj, std::string_view key) {
    auto it = obj.find(std::string{key});
    return it == obj.end() ? nullptr : &it->second;
}

std::string field_string(const glz::generic::object_t& obj, std::string_view key) {
    const auto* val = field_ptr(obj, key);
    return (val && val->is_string()) ? val->get_string() : std::string{};
}

std::optional<RpcId> read_rpc_id(const glz::generic::object_t& obj) {
    const auto* val = field_ptr(obj, "id");
    if (!val) return std::nullopt;
    if (val->is_number()) return static_cast<std::int64_t>(std::llround(val->get_number()));
    if (val->is_string()) return val->get_string();
    return std::nullopt;
}

std::string format_rpc_error(const glz::generic& err_val) {
    if (!err_val.is_object()) {
        return "JSON-RPC error";
    }
    const auto& err = err_val.get_object();
    std::string msg = field_string(err, "message");
    if (const auto* code = field_ptr(err, "code"); code && code->is_number()) {
        auto n = static_cast<std::int64_t>(std::llround(code->get_number()));
        return "JSON-RPC error " + std::to_string(n) + (msg.empty() ? "" : ": " + msg);
    }
    return msg.empty() ? "JSON-RPC error" : msg;
}

std::string choose_permission_option(const glz::generic::object_t& params) {
    const auto* opts_val = field_ptr(params, "options");
    if (!opts_val || !opts_val->is_array()) {
        return {};
    }
    std::string fallback;
    for (const auto& item : opts_val->get_array()) {
        if (!item.is_object()) continue;
        const auto& opt = item.get_object();
        auto opt_id = field_string(opt, "optionId");
        auto kind = field_string(opt, "kind");
        if (opt_id.empty()) continue;
        if (kind == "allow_once" || opt_id == "allow-once") {
            return opt_id;
        }
        if (fallback.empty()) {
            fallback = opt_id;
        }
    }
    return fallback;
}

template <class Params>
std::expected<std::string, std::string> encode_request(std::int64_t id, std::string_view method, Params params) {
    RpcRequest<Params> req{.id = id, .method = std::string{method}, .params = std::move(params)};
    auto encoded = glz::write_json(req);
    if (!encoded) {
        return std::unexpected("failed to encode JSON-RPC request: " + std::string{method});
    }
    return *encoded;
}

}  // namespace

std::expected<std::string, std::string> encode_acp_initialize(std::int64_t id) {
    return encode_request(id, "initialize", InitializeParams{});
}

std::expected<std::string, std::string> encode_acp_session_new(std::int64_t id, std::string cwd) {
    return encode_request(id, "session/new", SessionNewParams{.cwd = std::move(cwd)});
}

std::expected<std::string, std::string> encode_acp_session_resume(
    std::int64_t id,
    std::string session_id,
    std::string cwd) {
    return encode_request(
        id, "session/resume", SessionResumeParams{.sessionId = std::move(session_id), .cwd = std::move(cwd)});
}

std::expected<std::string, std::string> encode_acp_session_prompt(
    std::int64_t id,
    std::string session_id,
    std::string prompt_text) {
    return encode_request(
        id,
        "session/prompt",
        SessionPromptParams{
            .sessionId = std::move(session_id),
            .prompt = {PromptTextBlock{.text = std::move(prompt_text)}},
        });
}

std::optional<std::string> encode_acp_permission_reply(const RpcId& req_id, std::string chosen_option) {
    if (!chosen_option.empty()) {
        RpcResultResponse<PermissionResultSelected> resp{
            .id = req_id,
            .result = {.outcome = {.optionId = std::move(chosen_option)}},
        };
        if (auto encoded = glz::write_json(resp)) return *encoded;
        return std::nullopt;
    }
    RpcResultResponse<PermissionResultCancelled> resp{.id = req_id};
    if (auto encoded = glz::write_json(resp)) return *encoded;
    return std::nullopt;
}

std::optional<std::string> encode_acp_method_not_found(const RpcId& req_id, std::string_view method) {
    RpcErrorResponse err{
        .id = req_id,
        .error = {.code = -32601, .message = "unsupported client method: " + std::string{method}},
    };
    if (auto encoded = glz::write_json(err)) return *encoded;
    return std::nullopt;
}

DecodedRpcLine decode_acp_rpc_line(std::string_view line) {
    DecodedRpcLine out{};
    if (line.empty() || line.front() != '{') {
        return out;
    }

    glz::generic frame{};
    if (glz::read_json(frame, line) || !frame.is_object()) {
        return out;
    }
    const auto& obj = frame.get_object();
    out.id = read_rpc_id(obj);
    out.method = field_string(obj, "method");

    if (!out.method.empty() && out.id.has_value()) {
        out.kind = RpcLineKind::server_request;
        if (out.method == "session/request_permission") {
            if (const auto* params = field_ptr(obj, "params"); params && params->is_object()) {
                out.permission_option = choose_permission_option(params->get_object());
            }
        }
        return out;
    }

    if (!out.method.empty()) {
        if (out.method == "session/update") {
            if (const auto* p = field_ptr(obj, "params"); p && p->is_object()) {
                const auto& p_obj = p->get_object();
                out.session_id = field_string(p_obj, "sessionId");
                if (const auto* upd = field_ptr(p_obj, "update"); upd && upd->is_object()) {
                    const auto& u_obj = upd->get_object();
                    if (field_string(u_obj, "sessionUpdate") == "agent_message_chunk") {
                        if (const auto* content = field_ptr(u_obj, "content"); content && content->is_object()) {
                            out.text = field_string(content->get_object(), "text");
                            if (!out.text.empty()) {
                                out.kind = RpcLineKind::notification_chunk;
                            }
                        }
                    }
                }
            }
        }
        return out;
    }

    if (out.id.has_value()) {
        out.kind = RpcLineKind::response;
        if (const auto* err_val = field_ptr(obj, "error")) {
            out.error = format_rpc_error(*err_val);
        } else if (const auto* res_val = field_ptr(obj, "result"); res_val && res_val->is_object()) {
            const auto& res_obj = res_val->get_object();
            out.session_id = field_string(res_obj, "sessionId");
            out.text = field_string(res_obj, "text");
        }
    }
    return out;
}

}  // namespace noema::agent::detail

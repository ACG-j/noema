module noema.server;

import std;
import noema.model;
import noema.router;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

std::string percent_decode_util(std::string_view input);
std::unordered_map<std::string, std::string> parse_query_params_util(std::string_view query);
std::string redact_secrets(std::string_view text);
std::string format_iso_utc(std::int64_t epoch_ms);
HttpResponseData make_json_response(unsigned int status, std::string body);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});
void append_rotated_log_line(
    const std::filesystem::path& path,
    std::size_t max_bytes,
    std::string_view line);
bool contains_ci(std::string_view haystack, std::string_view needle) noexcept;

}  // namespace noema::server::detail

namespace noema::server {

namespace {

std::uint64_t parse_u64_or(std::string_view text, std::uint64_t fallback) noexcept {
    if (text.empty()) return fallback;
    std::uint64_t val = 0;
    auto [ptr, ec] = std::from_chars(text.data(), text.data() + text.size(), val);
    return (ec == std::errc{} && ptr == text.data() + text.size()) ? val : fallback;
}

bool constant_time_equal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    unsigned char diff = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        diff |= static_cast<unsigned char>(a[i] ^ b[i]);
    }
    return diff == 0;
}

std::optional<std::string_view> extract_bearer(std::string_view auth) noexcept {
    constexpr std::string_view kPrefix = "Bearer ";
    if (auth.size() > kPrefix.size() && auth.substr(0, kPrefix.size()) == kPrefix) {
        return auth.substr(kPrefix.size());
    }
    return std::nullopt;
}

}  // namespace

bool ControlServer::is_authorized(const HttpRequestData& request, std::string_view query) const {
    std::string expected;
    {
        std::scoped_lock lock{mutex_};
        expected = config_.api_token;
    }
    if (expected.empty()) {
        return true;
    }
    if (auto bearer = extract_bearer(request.authorization)) {
        return constant_time_equal(*bearer, expected);
    }
    auto params = detail::parse_query_params_util(query);
    if (auto it = params.find("token"); it != params.end()) {
        return constant_time_equal(it->second, expected);
    }
    return false;
}

std::optional<std::string> ControlServer::resolve_cors_origin(std::string_view origin) const {
    std::scoped_lock lock{mutex_};
    if (config_.cors_origins.empty()) {
        if (config_.api_token.empty()) {
            return std::string{"*"};
        }
        return std::nullopt;
    }
    if (origin.empty()) {
        return std::nullopt;
    }
    for (const auto& allowed : config_.cors_origins) {
        if (allowed == "*" || allowed == origin) {
            return allowed;
        }
    }
    return std::nullopt;
}

LogBuffer::LogBuffer(std::size_t capacity) : capacity_(std::max<std::size_t>(1, capacity)) {}

noema::model::LogEntry LogBuffer::push_entry(std::string level, std::string source, std::string message) {
    auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::system_clock::now().time_since_epoch())
                      .count();
    auto clean_msg = detail::redact_secrets(message);
    std::scoped_lock lock{mutex_};
    std::uint64_t seq = next_seq_++;
    if (entries_.size() >= capacity_) {
        entries_.pop_front();
    }
    noema::model::LogEntry entry{
        .seq = seq,
        .timestamp_ms = now_ms,
        .level = level.empty() ? std::string{"info"} : std::move(level),
        .source = source.empty() ? std::string{"noema"} : std::move(source),
        .message = std::move(clean_msg),
    };
    entries_.push_back(entry);
    return entry;
}

std::uint64_t LogBuffer::push(std::string level, std::string source, std::string message) {
    return push_entry(std::move(level), std::move(source), std::move(message)).seq;
}

std::vector<noema::model::LogEntry> LogBuffer::list(
    std::uint64_t after_seq,
    std::size_t limit,
    std::string_view level,
    std::string_view source,
    std::string_view query) const {
    std::scoped_lock lock{mutex_};
    std::vector<noema::model::LogEntry> matched;
    matched.reserve(entries_.size());
    for (const auto& item : entries_) {
        if (item.seq <= after_seq) continue;
        if (!level.empty() && level != "all" && item.level != level) continue;
        if (!source.empty() && source != "all" && item.source != source) continue;
        if (!query.empty() &&
            !detail::contains_ci(item.message, query) &&
            !detail::contains_ci(item.source, query)) {
            continue;
        }
        matched.push_back(item);
    }
    if (limit > 0 && matched.size() > limit) {
        auto drop = static_cast<std::ptrdiff_t>(matched.size() - limit);
        matched.erase(matched.begin(), matched.begin() + drop);
    }
    return matched;
}

void LogBuffer::clear() {
    std::scoped_lock lock{mutex_};
    entries_.clear();
}

std::size_t LogBuffer::size() const noexcept {
    std::scoped_lock lock{mutex_};
    return entries_.size();
}

void ControlServer::attach_log_file(std::filesystem::path path, std::size_t max_bytes) {
    std::scoped_lock lock{log_sink_mutex_};
    log_file_path_ = std::move(path);
    log_max_bytes_ = max_bytes;
}

void ControlServer::set_stderr_logging(bool enabled) noexcept {
    std::scoped_lock lock{log_sink_mutex_};
    stderr_logging_ = enabled;
}

void ControlServer::log(std::string level, std::string source, std::string message) {
    auto entry = logs_.push_entry(std::move(level), std::move(source), std::move(message));
    {
        std::scoped_lock lock{log_sink_mutex_};
        std::string line;
        if (!log_file_path_.empty() || (stderr_logging_ && (entry.level == "warn" || entry.level == "error"))) {
            line = "[" + detail::format_iso_utc(entry.timestamp_ms) + "] [" +
                   entry.level + "] [" + entry.source + "] " + entry.message;
        }
        if (!log_file_path_.empty()) {
            detail::append_rotated_log_line(log_file_path_, log_max_bytes_, line);
        }
        if (stderr_logging_ && (entry.level == "warn" || entry.level == "error")) {
            std::println(std::cerr, "[noema] {}", line);
        }
    }
    broadcast_log(entry);
}

HttpResponseData ControlServer::handle_sessions(const HttpRequestData& request, const RouteMatch& match) {
    const auto& segs = match.segments;  // ["api", "v1", "sessions", ...]
    if (segs.size() == 3) {
        if (request.method == "GET") {
            auto encoded = noema::model::to_json(router_.list_sessions());
            return encoded ? detail::make_json_response(200, std::move(*encoded))
                           : detail::make_error_response(500, "serialize_failed");
        }
        return detail::make_error_response(405, "method_not_allowed");
    }
    if (segs.size() == 4) {
        if (request.method == "DELETE") {
            auto key = detail::percent_decode_util(segs[3]);
            if (router_.delete_session_by_key(key)) {
                log("info", "control", "session reset: " + key);
                broadcast_status();
                return detail::make_json_response(204, {});
            }
            return detail::make_error_response(404, "session_not_found");
        }
        return detail::make_error_response(405, "method_not_allowed");
    }
    return detail::make_error_response(404, "not_found");
}

HttpResponseData ControlServer::handle_logs(const HttpRequestData& request, const RouteMatch& match) {
    if (match.segments.size() != 3) {
        return detail::make_error_response(404, "not_found");
    }
    if (request.method == "GET") {
        auto params = detail::parse_query_params_util(match.query);
        std::uint64_t after = 0;
        std::size_t limit = 100;
        std::string level;
        std::string source;
        std::string query;
        if (auto it = params.find("after"); it != params.end()) after = parse_u64_or(it->second, 0);
        if (auto it = params.find("limit"); it != params.end()) {
            limit = static_cast<std::size_t>(std::min<std::uint64_t>(parse_u64_or(it->second, 100), 500));
        }
        if (auto it = params.find("level"); it != params.end()) level = it->second;
        if (auto it = params.find("source"); it != params.end()) source = it->second;
        if (auto it = params.find("q"); it != params.end()) query = it->second;
        auto encoded = noema::model::to_json(logs_.list(after, limit, level, source, query));
        return encoded ? detail::make_json_response(200, std::move(*encoded))
                       : detail::make_error_response(500, "serialize_failed");
    }
    if (request.method == "DELETE") {
        logs_.clear();
        return detail::make_json_response(204, {});
    }
    return detail::make_error_response(405, "method_not_allowed");
}

HttpResponseData ControlServer::handle_settings(const HttpRequestData& request, const RouteMatch& match) {
    if (match.segments.size() != 3) {
        return detail::make_error_response(404, "not_found");
    }
    std::scoped_lock lock{mutex_};
    if (request.method == "GET") {
        noema::model::SettingsSnapshot snap{
            .default_agent_id = config_.default_agent_id,
            .api_token_set = !config_.api_token.empty(),
            .cors_origins = config_.cors_origins,
        };
        auto encoded = noema::model::to_json(snap);
        return encoded ? detail::make_json_response(200, std::move(*encoded))
                       : detail::make_error_response(500, "serialize_failed");
    }
    if (request.method == "PATCH") {
        glz::generic doc{};
        if (auto ec = glz::read_json(doc, request.body); ec || !doc.is_object()) {
            return detail::make_error_response(400, "invalid_settings_payload", "expected JSON object");
        }
        const auto& obj = doc.get_object();
        auto prev = config_;
        if (auto it = obj.find("default_agent_id"); it != obj.end()) {
            if (!it->second.is_string()) {
                return detail::make_error_response(400, "invalid_settings_payload", "default_agent_id must be a string");
            }
            const auto& next_id = it->second.get_string();
            if (!next_id.empty() &&
                !std::ranges::any_of(config_.agents, [&](const auto& a) { return a.id == next_id; })) {
                return detail::make_error_response(400, "unknown_agent_id", "default_agent_id not found: " + next_id);
            }
            config_.default_agent_id = next_id;
        }
        if (auto it = obj.find("api_token"); it != obj.end()) {
            if (!it->second.is_string()) {
                return detail::make_error_response(400, "invalid_settings_payload", "api_token must be a string");
            }
            config_.api_token = it->second.get_string();
        }
        if (auto it = obj.find("cors_origins"); it != obj.end()) {
            if (!it->second.is_array()) {
                return detail::make_error_response(400, "invalid_settings_payload", "cors_origins must be an array");
            }
            std::vector<std::string> next_origins;
            for (const auto& item : it->second.get_array()) {
                if (!item.is_string()) {
                    return detail::make_error_response(400, "invalid_settings_payload", "cors_origins entries must be strings");
                }
                if (!item.get_string().empty()) next_origins.push_back(item.get_string());
            }
            config_.cors_origins = std::move(next_origins);
        }
        if (auto committed = commit_config_locked(prev); !committed) {
            return detail::make_error_response(500, "settings_commit_failed", committed.error());
        }
        log("info", "control", "settings updated (default_agent=" +
            (config_.default_agent_id.empty() ? std::string{"none"} : config_.default_agent_id) + ")");
        noema::model::SettingsSnapshot snap{
            .default_agent_id = config_.default_agent_id,
            .api_token_set = !config_.api_token.empty(),
            .cors_origins = config_.cors_origins,
        };
        auto encoded = noema::model::to_json(snap);
        return encoded ? detail::make_json_response(200, std::move(*encoded))
                       : detail::make_error_response(500, "serialize_failed");
    }
    return detail::make_error_response(405, "method_not_allowed");
}

HttpResponseData ControlServer::handle_messages_dispatch(const HttpRequestData& request) {
    if (request.method != "POST") {
        return detail::make_error_response(405, "method_not_allowed");
    }
    auto parsed = noema::model::parse_dispatch_request_json(request.body);
    if (!parsed || parsed->text.empty() || (parsed->channel_id.empty() && parsed->agent_id.empty())) {
        return detail::make_error_response(400, "invalid_dispatch_payload", "text and either channel_id or agent_id are required");
    }

    std::function<noema::model::DispatchResponse(const noema::model::DispatchRequest&)> fn;
    {
        std::scoped_lock lock{mutex_};
        fn = hooks_.on_dispatch;
    }
    if (!fn) {
        return detail::make_error_response(503, "runtime_not_attached");
    }

    auto reply = fn(*parsed);
    if (!reply.error.empty()) {
        log("error", "dispatch", reply.channel_id + ":" + reply.chat_id + " -> " + reply.error);
    } else if (reply.skipped) {
        log("warn", "dispatch", "skipped " + reply.channel_id + ":" + reply.chat_id);
    } else {
        log("info", "dispatch", reply.channel_id + ":" + reply.chat_id + " via " +
            (reply.agent_id.empty() ? std::string{"builtin"} : reply.agent_id));
    }
    broadcast_dispatch(reply);
    broadcast_status();
    auto encoded = noema::model::to_json(reply);
    return encoded ? detail::make_json_response(200, std::move(*encoded))
                   : detail::make_error_response(500, "serialize_failed");
}

}  // namespace noema::server

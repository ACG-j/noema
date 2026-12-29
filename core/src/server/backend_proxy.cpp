module noema.server;

import std;
import noema.model;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

struct WebuiLoginRequest {
    std::string password{};
};

struct WebuiLoginResponse {
    bool authenticated{false};
    std::string csrf{};
};

}  // namespace noema::server::detail

namespace noema::server {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = net::ip::tcp;

namespace {

struct CachedSession {
    std::string cookie{};
    std::string csrf{};
};

struct ParsedHttpUrl {
    std::string host{};
    std::string port{"80"};
    std::string base_path{};
};

struct UpstreamHttpReply {
    unsigned int status{0};
    std::string content_type{};
    std::string body{};
    std::vector<std::string> set_cookies{};
};

std::string json_escape_bp(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

HttpResponseData bp_error(unsigned int status, std::string_view code, std::string_view message = {}) {
    std::string body = R"({"error":")" + json_escape_bp(code) + "\"";
    if (!message.empty()) {
        body += R"(,"message":")" + json_escape_bp(message) + "\"";
    }
    body += "}";
    return HttpResponseData{
        .status = status,
        .content_type = "application/json; charset=utf-8",
        .body = std::move(body),
    };
}

std::filesystem::path expand_home_bp(std::string_view raw) {
    if (raw.starts_with("~/")) {
        if (const char* home = std::getenv("HOME"); home && *home != '\0') {
            return std::filesystem::path{home} / raw.substr(2);
        }
    }
    return std::filesystem::path{raw};
}

std::expected<ParsedHttpUrl, std::string> parse_http_url(std::string_view raw) {
    if (!raw.starts_with("http://")) {
        return std::unexpected("backend_url must use http://");
    }
    raw.remove_prefix(7);
    auto slash = raw.find('/');
    std::string_view authority = slash == std::string_view::npos ? raw : raw.substr(0, slash);
    std::string_view path = slash == std::string_view::npos ? std::string_view{} : raw.substr(slash);
    while (!path.empty() && path.back() == '/') {
        path.remove_suffix(1);
    }
    if (authority.empty()) {
        return std::unexpected("backend_url host is empty");
    }
    ParsedHttpUrl out{.base_path = std::string{path}};
    auto colon = authority.rfind(':');
    if (colon != std::string_view::npos && authority.find(']') == std::string_view::npos) {
        out.host = std::string{authority.substr(0, colon)};
        out.port = std::string{authority.substr(colon + 1)};
    } else {
        out.host = std::string{authority};
    }
    if (out.host.empty() || out.port.empty()) {
        return std::unexpected("invalid backend_url host/port");
    }
    return out;
}

std::expected<std::string, std::string> read_env_key(const std::string& raw_path, std::string_view key) {
    if (raw_path.empty()) {
        return std::unexpected("backend_env_file is not configured");
    }
    std::ifstream ifs(expand_home_bp(raw_path), std::ios::binary);
    if (!ifs) {
        return std::unexpected("failed to open backend_env_file");
    }
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string_view k{line.data(), eq};
        while (!k.empty() && (k.front() == ' ' || k.front() == '\t')) k.remove_prefix(1);
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.remove_suffix(1);
        if (k == key) {
            std::string_view v{line.data() + eq + 1, line.size() - eq - 1};
            while (!v.empty() && (v.front() == ' ' || v.front() == '\t')) v.remove_prefix(1);
            if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
                v = v.substr(1, v.size() - 2);
            }
            return std::string{v};
        }
    }
    return std::unexpected(std::string{"missing key "} + std::string{key} + " in backend_env_file");
}

std::expected<UpstreamHttpReply, std::string> perform_http(
    const ParsedHttpUrl& url,
    http::verb method,
    std::string_view target_path,
    std::string_view body,
    std::string_view cookie,
    std::string_view csrf) {
    try {
        net::io_context ioc{1};
        tcp::resolver resolver{ioc};
        beast::tcp_stream stream{ioc};
        stream.expires_after(std::chrono::seconds{5});

        auto endpoints = resolver.resolve(url.host, url.port);
        stream.connect(endpoints);

        std::string full_target = url.base_path;
        full_target.append(target_path);

        http::request<http::string_body> req{method, full_target, 11};
        req.set(http::field::host, url.host + ":" + url.port);
        req.set(http::field::user_agent, "noema/0.0.1-rc1");
        req.set(http::field::connection, "close");
        if (!cookie.empty()) {
            req.set(http::field::cookie, cookie);
        }
        if (!csrf.empty()) {
            req.set("X-CSRF-Token", csrf);
        }
        if (method == http::verb::post) {
            req.set(http::field::content_type, "application/json");
            req.body() = std::string{body.empty() ? std::string_view{"{}"} : body};
            req.prepare_payload();
        }

        http::write(stream, req);

        beast::flat_buffer buffer;
        http::response<http::string_body> res;
        http::read(stream, buffer, res);

        beast::error_code ec;
        stream.socket().shutdown(tcp::socket::shutdown_both, ec);

        UpstreamHttpReply out{
            .status = res.result_int(),
            .content_type = std::string{res[http::field::content_type]},
            .body = std::move(res.body()),
        };
        for (auto const& field : res) {
            if (field.name() == http::field::set_cookie) {
                std::string_view raw_cookie = field.value();
                auto semi = raw_cookie.find(';');
                out.set_cookies.emplace_back(raw_cookie.substr(0, semi));
            }
        }
        return out;
    } catch (const std::exception& ex) {
        return std::unexpected(std::string{"backend request failed: "} + ex.what());
    }
}

std::expected<CachedSession, std::string> login_onebot_webui(
    const ParsedHttpUrl& url,
    const noema::model::ManagedServiceConfig& svc) {
    auto pw = read_env_key(svc.backend_env_file, "DEEPSUKI_WEBUI_PASSWORD");
    if (!pw) {
        return std::unexpected(pw.error());
    }
    detail::WebuiLoginRequest payload{.password = *pw};
    std::string encoded;
    if (auto err = glz::write_json(payload, encoded); err) {
        return std::unexpected("failed to encode login request");
    }
    auto res = perform_http(url, http::verb::post, "/api/login", encoded, {}, {});
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->status != 200) {
        return std::unexpected("backend login rejected (HTTP " + std::to_string(res->status) + ")");
    }
    detail::WebuiLoginResponse parsed{};
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (glz::read<kOpts>(parsed, res->body) || !parsed.authenticated) {
        return std::unexpected("backend login response invalid");
    }
    std::string cookie_header;
    for (const auto& c : res->set_cookies) {
        if (!cookie_header.empty()) cookie_header.append("; ");
        cookie_header.append(c);
    }
    if (cookie_header.empty()) {
        return std::unexpected("backend login returned no session cookie");
    }
    return CachedSession{
        .cookie = std::move(cookie_header),
        .csrf = std::move(parsed.csrf),
    };
}

}  // namespace

class ControlServer::BackendSessionCache {
public:
    std::optional<CachedSession> get(const std::string& service_id) const {
        std::scoped_lock lock{mutex_};
        auto it = sessions_.find(service_id);
        if (it == sessions_.end()) return std::nullopt;
        return it->second;
    }

    void put(const std::string& service_id, CachedSession session) {
        std::scoped_lock lock{mutex_};
        sessions_[service_id] = std::move(session);
    }

    void erase(const std::string& service_id) {
        std::scoped_lock lock{mutex_};
        sessions_.erase(service_id);
    }

private:
    mutable std::mutex mutex_{};
    std::unordered_map<std::string, CachedSession> sessions_{};
};

namespace detail {

std::shared_ptr<ControlServer::BackendSessionCache> make_backend_session_cache() {
    return std::make_shared<ControlServer::BackendSessionCache>();
}

}  // namespace detail

HttpResponseData ControlServer::handle_service_backend(
    const noema::model::ManagedServiceConfig& svc,
    const HttpRequestData& request,
    const RouteMatch& match) {
    if (svc.backend_kind != "onebot_webui") {
        return bp_error(400, "backend_unsupported", "service does not expose a supported backend");
    }
    if (svc.backend_url.empty()) {
        return bp_error(400, "backend_url_missing", "backend_url is not configured");
    }
    auto url = parse_http_url(svc.backend_url);
    if (!url) {
        return bp_error(400, "invalid_backend_url", url.error());
    }

    const auto& segs = match.segments;  // ["api", "v1", "services", id, "backend", ...]
    std::string sub;
    for (std::size_t i = 5; i < segs.size(); ++i) {
        if (!sub.empty()) sub.push_back('/');
        sub.append(segs[i]);
    }

    http::verb verb = http::verb::get;
    std::string upstream_path;
    if (sub == "status" && request.method == "GET") {
        upstream_path = "/api/status";
    } else if (sub == "qr" && request.method == "GET") {
        upstream_path = "/api/login/qr";
    } else if (sub == "contacts" && request.method == "GET") {
        upstream_path = "/api/contacts";
    } else if (sub == "logs" && request.method == "GET") {
        upstream_path = "/api/logs";
    } else if (sub == "qsign" && request.method == "GET") {
        upstream_path = "/api/qsign/status";
    } else if (sub == "qsign/install" && request.method == "GET") {
        upstream_path = "/api/qsign/install";
    } else if (sub == "qsign/install" && request.method == "POST") {
        verb = http::verb::post;
        upstream_path = "/api/qsign/install";
    } else if (sub == "login/start" && request.method == "POST") {
        verb = http::verb::post;
        upstream_path = "/api/management/login/start";
    } else if (sub == "logout" && request.method == "POST") {
        verb = http::verb::post;
        upstream_path = "/api/management/logout";
    } else {
        return bp_error(404, "backend_route_not_found");
    }

    auto cached = backend_sessions_->get(svc.id);
    if (!cached) {
        auto logged_in = login_onebot_webui(*url, svc);
        if (!logged_in) {
            return bp_error(502, "backend_auth_failed", logged_in.error());
        }
        backend_sessions_->put(svc.id, *logged_in);
        cached = std::move(*logged_in);
    }

    auto reply = perform_http(*url, verb, upstream_path, request.body, cached->cookie, cached->csrf);
    if (reply && reply->status == 401) {
        backend_sessions_->erase(svc.id);
        auto logged_in = login_onebot_webui(*url, svc);
        if (!logged_in) {
            return bp_error(502, "backend_auth_failed", logged_in.error());
        }
        backend_sessions_->put(svc.id, *logged_in);
        reply = perform_http(*url, verb, upstream_path, request.body, logged_in->cookie, logged_in->csrf);
    }
    if (!reply) {
        return bp_error(502, "backend_unreachable", reply.error());
    }

    std::string ct = reply->content_type.empty() ? std::string{"application/json; charset=utf-8"} : reply->content_type;
    if (reply->status >= 400 && !ct.starts_with("application/json")) {
        return bp_error(reply->status, "backend_error", reply->body);
    }
    return HttpResponseData{
        .status = reply->status,
        .content_type = std::move(ct),
        .body = std::move(reply->body),
    };
}

}  // namespace noema::server

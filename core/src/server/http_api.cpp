module noema.server;

import std;
import noema.model;
import noema.router;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

namespace noema::server::detail {

std::string make_request_id();
std::string json_escape_safe(std::string_view raw);
std::string redact_secrets(std::string_view text);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});
std::shared_ptr<ControlServer::EventHub> make_event_hub();
std::shared_ptr<ControlServer::BackendSessionCache> make_backend_session_cache();
std::shared_ptr<ControlServer::SetupState> make_setup_state();
void accept_event_ws(
    const std::shared_ptr<ControlServer::EventHub>& hub,
    boost::asio::ip::tcp::socket socket,
    boost::beast::http::request<boost::beast::http::string_body> req,
    std::string hello_snapshot_json);
void close_event_hub(const std::shared_ptr<ControlServer::EventHub>& hub);

}  // namespace noema::server::detail

namespace noema::server {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

namespace {

using RequestHandler = std::function<HttpResponseData(const HttpRequestData&)>;
using UpgradeHandler = std::function<bool(tcp::socket&, http::request<http::string_body>&, std::string_view query)>;
using AuthCheck = std::function<bool(const HttpRequestData&, std::string_view query)>;

class HttpSession final : public std::enable_shared_from_this<HttpSession> {
public:
    HttpSession(tcp::socket socket, RequestHandler handler, UpgradeHandler on_upgrade, AuthCheck auth_check)
        : stream_(std::move(socket)),
          handler_(std::move(handler)),
          on_upgrade_(std::move(on_upgrade)),
          auth_check_(std::move(auth_check)) {}

    void run() {
        stream_.expires_after(std::chrono::seconds(30));
        http::async_read(
            stream_,
            buffer_,
            req_,
            [self = shared_from_this()](beast::error_code ec, std::size_t) { self->on_read(ec); });
    }

private:
    void on_read(beast::error_code ec) {
        if (ec) {
            return;
        }
        stream_.expires_after(std::chrono::seconds(180));

        std::string auth_hdr;
        if (auto it = req_.find(http::field::authorization); it != req_.end()) {
            auth_hdr = std::string{it->value()};
        }
        std::string origin_hdr;
        if (auto it = req_.find(http::field::origin); it != req_.end()) {
            origin_hdr = std::string{it->value()};
        }

        auto match = parse_request_target(req_.target());
        if (on_upgrade_ && match.segments.size() == 3 && match.segments[0] == "api" &&
            match.segments[1] == "v1" && match.segments[2] == "events" &&
            req_.method() == http::verb::get && websocket::is_upgrade(req_)) {
            HttpRequestData auth_req{
                .method = std::string{req_.method_string()},
                .target = std::string{req_.target()},
                .authorization = auth_hdr,
                .origin = origin_hdr,
            };
            if (!auth_check_ || auth_check_(auth_req, match.query)) {
                auto sock = stream_.release_socket();
                if (on_upgrade_(sock, req_, match.query)) {
                    return;
                }
            }
        }

        auto reply = handler_(HttpRequestData{
            .method = std::string{req_.method_string()},
            .target = std::string{req_.target()},
            .body = std::move(req_.body()),
            .authorization = std::move(auth_hdr),
            .origin = std::move(origin_hdr),
        });

        res_.result(static_cast<http::status>(reply.status));
        res_.version(req_.version());
        res_.set(http::field::server, "noema/" + std::string{noema::model::kVersion});
        if (!reply.request_id.empty()) {
            res_.set("X-Request-Id", reply.request_id);
        }
        if (!reply.body.empty()) {
            res_.set(http::field::content_type, reply.content_type);
        }
        if (reply.allow_origin.has_value()) {
            res_.set(http::field::access_control_allow_origin, *reply.allow_origin);
            if (*reply.allow_origin != "*") {
                res_.set(http::field::vary, "Origin");
            }
            res_.set(http::field::access_control_allow_methods, "GET, POST, PUT, PATCH, DELETE, OPTIONS");
            res_.set(http::field::access_control_allow_headers, "Content-Type, Authorization");
            res_.set(http::field::access_control_expose_headers, "X-Request-Id");
        }
        res_.keep_alive(false);
        res_.body() = std::move(reply.body);
        res_.prepare_payload();

        http::async_write(
            stream_,
            res_,
            [self = shared_from_this()](beast::error_code write_ec, std::size_t) { self->on_write(write_ec); });
    }

    void on_write(beast::error_code ec) {
        (void)ec;
        beast::error_code shutdown_ec;
        stream_.socket().shutdown(tcp::socket::shutdown_send, shutdown_ec);
    }

    beast::tcp_stream stream_;
    beast::flat_buffer buffer_{};
    http::request<http::string_body> req_{};
    http::response<http::string_body> res_{};
    RequestHandler handler_;
    UpgradeHandler on_upgrade_;
    AuthCheck auth_check_;
};

}  // namespace

class ControlServer::Listener final : public std::enable_shared_from_this<Listener> {
public:
    Listener(net::io_context& io, RequestHandler handler, UpgradeHandler on_upgrade, AuthCheck auth_check)
        : strand_(net::make_strand(io)),
          acceptor_(strand_),
          handler_(std::move(handler)),
          on_upgrade_(std::move(on_upgrade)),
          auth_check_(std::move(auth_check)) {}

    std::expected<std::uint16_t, std::string> open_and_listen(std::string_view host, std::uint16_t port) {
        beast::error_code ec;
        auto addr = net::ip::make_address(host, ec);
        if (ec) {
            return std::unexpected("invalid listen_host '" + std::string{host} + "': " + ec.message());
        }
        tcp::endpoint ep{addr, port};
        acceptor_.open(ep.protocol(), ec);
        if (ec) {
            return std::unexpected("acceptor open failed: " + ec.message());
        }
        acceptor_.set_option(net::socket_base::reuse_address(true), ec);
        if (ec) {
            return std::unexpected("acceptor reuse_address failed: " + ec.message());
        }
        acceptor_.bind(ep, ec);
        if (ec) {
            return std::unexpected("acceptor bind failed: " + ec.message());
        }
        acceptor_.listen(net::socket_base::max_listen_connections, ec);
        if (ec) {
            return std::unexpected("acceptor listen failed: " + ec.message());
        }
        auto local = acceptor_.local_endpoint(ec);
        if (ec) {
            return std::unexpected("failed to query local endpoint: " + ec.message());
        }
        return local.port();
    }

    void start() {
        net::post(strand_, [self = shared_from_this()] {
            self->stopped_ = false;
            self->do_accept();
        });
    }

    void stop() {
        net::post(strand_, [self = shared_from_this()] {
            self->stopped_ = true;
            beast::error_code ec;
            self->acceptor_.cancel(ec);
            self->acceptor_.close(ec);
        });
    }

private:
    void do_accept() {
        if (stopped_ || !acceptor_.is_open()) {
            return;
        }
        acceptor_.async_accept(
            net::make_strand(acceptor_.get_executor()),
            [self = shared_from_this()](beast::error_code ec, tcp::socket socket) {
                self->on_accept(ec, std::move(socket));
            });
    }

    void on_accept(beast::error_code ec, tcp::socket socket) {
        if (stopped_) {
            return;
        }
        if (!ec) {
            std::make_shared<HttpSession>(std::move(socket), handler_, on_upgrade_, auth_check_)->run();
        }
        do_accept();
    }

    net::strand<net::io_context::executor_type> strand_;
    tcp::acceptor acceptor_;
    RequestHandler handler_;
    UpgradeHandler on_upgrade_;
    AuthCheck auth_check_;
    bool stopped_{false};
};

ControlServer::ControlServer(noema::model::AppConfig config, noema::router::Router& router)
    : config_(std::move(config)),
      router_(router),
      started_at_ms_(std::chrono::duration_cast<std::chrono::milliseconds>(
                         std::chrono::system_clock::now().time_since_epoch())
                         .count()),
      events_(detail::make_event_hub()),
      backend_sessions_(detail::make_backend_session_cache()),
      setup_(detail::make_setup_state()) {}

ControlServer::~ControlServer() {
    stop();
}

void ControlServer::set_config_path(std::filesystem::path path) {
    std::scoped_lock lock{mutex_};
    config_path_ = std::move(path);
}

void ControlServer::set_runtime_hooks(RuntimeHooks hooks) {
    std::scoped_lock lock{mutex_};
    hooks_ = std::move(hooks);
}

noema::model::StatusSnapshot ControlServer::snapshot_locked() const {
    noema::model::StatusSnapshot snap{
        .service = "noema",
        .version = std::string{noema::model::kVersion},
        .listen_host = config_.listen_host,
        .listen_port = config_.listen_port,
        .channel_count = config_.channels.size(),
        .agent_count = config_.agents.size(),
        .active_sessions = router_.session_count(),
    };
    for (const auto& ch : config_.channels) {
        if (ch.enabled) snap.enabled_channels.push_back(ch.id);
    }
    for (const auto& ag : config_.agents) {
        if (ag.enabled) snap.enabled_agents.push_back(ag.id);
    }
    if (hooks_.connected_channels) {
        snap.connected_channels = hooks_.connected_channels();
    }
    if (hooks_.channel_states) {
        snap.channel_states = hooks_.channel_states();
    } else {
        snap.channel_states.reserve(config_.channels.size());
        for (const auto& ch : config_.channels) {
            snap.channel_states.push_back(noema::model::ChannelRuntimeState{
                .id = ch.id,
                .enabled = ch.enabled,
                .active = false,
                .connected = false,
            });
        }
    }
    snap.stats = noema::model::RuntimeStats{
        .received = stat_received_.load(std::memory_order_relaxed),
        .replied = stat_replied_.load(std::memory_order_relaxed),
        .errors = stat_errors_.load(std::memory_order_relaxed),
        .skipped = stat_skipped_.load(std::memory_order_relaxed),
        .started_at_ms = started_at_ms_,
    };
    return snap;
}

noema::model::StatusSnapshot ControlServer::snapshot() const {
    std::scoped_lock lock{mutex_};
    return snapshot_locked();
}

HttpResponseData ControlServer::handle_http_request(const HttpRequestData& request) {
    auto match = parse_request_target(request.target);
    auto cors_origin = resolve_cors_origin(request.origin);
    auto req_id = detail::make_request_id();

    HttpResponseData resp{};
    if (match.segments.size() >= 2 && match.segments[0] == "api" && match.segments[1] == "v1") {
        try {
            resp = route_v1_api(request, match);
        } catch (const std::exception& ex) {
            log("error", "http",
                request.method + " " + detail::redact_secrets(request.target) +
                    " unhandled exception (" + req_id + "): " + ex.what());
            resp = detail::make_error_response(500, "internal_error", ex.what(), req_id);
        } catch (...) {
            log("error", "http",
                request.method + " " + detail::redact_secrets(request.target) +
                    " unknown exception (" + req_id + ")");
            resp = detail::make_error_response(500, "internal_error", "unexpected server exception", req_id);
        }
        if (resp.status >= 400 && resp.content_type.starts_with("application/json") &&
            resp.body.starts_with("{") && !resp.body.contains("\"request_id\"") && resp.body.back() == '}') {
            resp.body.pop_back();
            resp.body += R"(,"request_id":")" + detail::json_escape_safe(req_id) + "\"}";
        }
        if (resp.status >= 500) {
            std::string snippet = resp.body.size() > 240 ? resp.body.substr(0, 240) + "..." : resp.body;
            log("error", "http",
                request.method + " " + detail::redact_secrets(request.target) +
                    " -> HTTP " + std::to_string(resp.status) + " (" + req_id + "): " + snippet);
        }
    } else if (!match.segments.empty() && match.segments[0] == "api") {
        resp = detail::make_error_response(404, "unknown_api_version", "use /api/v1/*", req_id);
    } else if (request.method != "GET") {
        resp = detail::make_error_response(405, "method_not_allowed", {}, req_id);
    } else {
        std::string web_dist_dir;
        {
            std::scoped_lock lock{mutex_};
            web_dist_dir = config_.web_dist_dir;
        }
        auto asset = load_static_asset(web_dist_dir, request.target);
        if (!asset) {
            resp = HttpResponseData{
                .status = 404,
                .content_type = "text/plain; charset=utf-8",
                .body = "Web UI not built yet. Run `pnpm build` inside apps/web.",
            };
        } else {
            resp = std::move(*asset);
        }
    }
    resp.request_id = std::move(req_id);
    resp.allow_origin = std::move(cors_origin);
    return resp;
}

std::expected<std::uint16_t, std::string> ControlServer::start_async(net::io_context& io) {
    stop();

    std::string host;
    std::uint16_t port = 0;
    {
        std::scoped_lock lock{mutex_};
        host = config_.listen_host;
        port = config_.listen_port;
    }

    auto listener = std::make_shared<Listener>(
        io,
        [this](const HttpRequestData& req) { return this->handle_http_request(req); },
        [this, events = events_](tcp::socket& sock, http::request<http::string_body>& req, std::string_view) {
            auto snap_json = noema::model::to_json(this->snapshot()).value_or("{}");
            detail::accept_event_ws(events, std::move(sock), std::move(req), std::move(snap_json));
            return true;
        },
        [this](const HttpRequestData& req, std::string_view query) {
            return this->is_authorized(req, query);
        });

    auto bound_port = listener->open_and_listen(host, port);
    if (!bound_port) {
        return std::unexpected(bound_port.error());
    }

    {
        std::scoped_lock lock{mutex_};
        config_.listen_port = *bound_port;
        listener_ = std::move(listener);
    }
    listener_->start();
    return *bound_port;
}

void ControlServer::stop() {
    std::shared_ptr<Listener> listener;
    {
        std::scoped_lock lock{mutex_};
        listener = std::move(listener_);
    }
    if (listener) {
        listener->stop();
    }
    detail::close_event_hub(events_);
}

std::expected<void, std::string> ControlServer::serve_blocking() {
    try {
        net::io_context io{1};
        auto port = start_async(io);
        if (!port) {
            return std::unexpected(port.error());
        }
        std::string host;
        {
            std::scoped_lock lock{mutex_};
            host = config_.listen_host;
        }
        std::println("[noema] RESTful control plane listening on {}:{}", host, *port);
        io.run();
        return {};
    } catch (const std::exception& ex) {
        return std::unexpected(std::string{"control server error: "} + ex.what());
    }
}

}  // namespace noema::server

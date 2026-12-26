module noema.server;

import std;
import noema.model;
import noema.router;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

namespace noema::server {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = net::ip::tcp;

ControlServer::ControlServer(noema::model::AppConfig config, noema::router::Router& router)
    : config_(std::move(config)), router_(router) {}

noema::model::StatusSnapshot ControlServer::snapshot() const {
    noema::model::StatusSnapshot snap{
        .service = "noema",
        .version = "0.1.0",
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
    return snap;
}

HttpResponseData ControlServer::handle_http_request(const HttpRequestData& request) {
    auto match = parse_request_target(request.target);

    if (match.segments.size() >= 2 && match.segments[0] == "api" && match.segments[1] == "v1") {
        return route_v1_api(request, match);
    }
    if (!match.segments.empty() && match.segments[0] == "api") {
        return HttpResponseData{
            .status = 404,
            .content_type = "application/json; charset=utf-8",
            .body = R"({"error":"unknown_api_version","hint":"use /api/v1/*"})",
        };
    }

    if (request.method != "GET") {
        return HttpResponseData{
            .status = 405,
            .content_type = "application/json; charset=utf-8",
            .body = R"({"error":"method_not_allowed"})",
        };
    }

    auto asset = load_static_asset(config_.web_dist_dir, request.target);
    if (!asset) {
        return HttpResponseData{
            .status = 404,
            .content_type = "text/plain; charset=utf-8",
            .body = "Web UI not built yet. Run `pnpm build` inside apps/web.",
        };
    }
    return std::move(*asset);
}

std::expected<void, std::string> ControlServer::serve_blocking() {
    try {
        net::io_context io{1};
        auto addr = net::ip::make_address(config_.listen_host);
        tcp::acceptor acceptor{io, tcp::endpoint{addr, config_.listen_port}};

        std::println("[noema] RESTful control plane listening on {}:{}", config_.listen_host, config_.listen_port);

        for (;;) {
            tcp::socket socket{io};
            acceptor.accept(socket);

            beast::flat_buffer buffer;
            http::request<http::string_body> req;
            beast::error_code ec;
            http::read(socket, buffer, req, ec);
            if (ec) {
                continue;
            }

            auto reply = handle_http_request(HttpRequestData{
                .method = std::string{req.method_string()},
                .target = std::string{req.target()},
                .body = std::move(req.body()),
            });

            http::response<http::string_body> res{
                static_cast<http::status>(reply.status),
                req.version(),
            };
            res.set(http::field::server, "noema/0.1.0");
            if (!reply.body.empty()) {
                res.set(http::field::content_type, reply.content_type);
            }
            res.set(http::field::access_control_allow_origin, "*");
            res.set(http::field::access_control_allow_methods, "GET, POST, PUT, PATCH, DELETE, OPTIONS");
            res.set(http::field::access_control_allow_headers, "Content-Type, Authorization");
            res.keep_alive(false);
            res.body() = std::move(reply.body);
            res.prepare_payload();

            http::write(socket, res, ec);
            socket.shutdown(tcp::socket::shutdown_send, ec);
        }
    } catch (const std::exception& ex) {
        return std::unexpected(std::string{"control server error: "} + ex.what());
    }
}

}  // namespace noema::server

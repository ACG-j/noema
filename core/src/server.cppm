export module noema.server;

import std;
import noema.model;
import noema.router;
import mcpplibs.mwrap.boost.asio;

export namespace noema::server {

struct HttpRequestData {
    std::string method{"GET"};
    std::string target{"/"};
    std::string body{};
};

struct HttpResponseData {
    unsigned int status{200};
    std::string content_type{"application/json; charset=utf-8"};
    std::string body{};
};

struct RouteMatch {
    std::vector<std::string> segments{};
    std::string query{};
};

RouteMatch parse_request_target(std::string_view target);
std::string mime_type_for_extension(std::string_view ext);
std::expected<HttpResponseData, std::string> load_static_asset(
    const std::filesystem::path& dist_root,
    std::string_view request_target);

class ControlServer {
public:
    ControlServer(noema::model::AppConfig config, noema::router::Router& router);
    ~ControlServer();

    ControlServer(const ControlServer&) = delete;
    ControlServer& operator=(const ControlServer&) = delete;

    [[nodiscard]] noema::model::StatusSnapshot snapshot() const;
    [[nodiscard]] HttpResponseData handle_http_request(const HttpRequestData& request);

    // Asynchronous HTTP control-plane listener attached to a shared Boost.Asio io_context.
    // Returns the bound TCP port (supports listen_port == 0 for ephemeral test ports).
    std::expected<std::uint16_t, std::string> start_async(boost::asio::io_context& io);
    void stop();

    // Convenience blocking loop wrapping start_async() on a dedicated io_context.
    std::expected<void, std::string> serve_blocking();

private:
    class Listener;

    [[nodiscard]] noema::model::StatusSnapshot snapshot_locked() const;
    HttpResponseData route_v1_api(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_channels(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_agents(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_sessions(const HttpRequestData& request, const RouteMatch& match);

    mutable std::mutex mutex_{};
    noema::model::AppConfig config_;
    noema::router::Router& router_;
    std::shared_ptr<Listener> listener_{};
};

}  // namespace noema::server

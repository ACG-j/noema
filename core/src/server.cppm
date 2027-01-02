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
    std::string authorization{};
    std::string origin{};
};

struct HttpResponseData {
    unsigned int status{200};
    std::string content_type{"application/json; charset=utf-8"};
    std::string body{};
    std::optional<std::string> allow_origin{};
    std::string request_id{};
};

struct RouteMatch {
    std::vector<std::string> segments{};
    std::string query{};
};

class LogBuffer {
public:
    explicit LogBuffer(std::size_t capacity = 500);

    std::uint64_t push(std::string level, std::string source, std::string message);
    noema::model::LogEntry push_entry(std::string level, std::string source, std::string message);
    [[nodiscard]] std::vector<noema::model::LogEntry> list(
        std::uint64_t after_seq = 0,
        std::size_t limit = 100,
        std::string_view level = {},
        std::string_view source = {},
        std::string_view query = {}) const;
    void clear();
    [[nodiscard]] std::size_t size() const noexcept;
    [[nodiscard]] std::size_t capacity() const noexcept { return capacity_; }

private:
    mutable std::mutex mutex_{};
    std::size_t capacity_;
    std::uint64_t next_seq_{1};
    std::deque<noema::model::LogEntry> entries_{};
};

struct RuntimeHooks {
    std::function<std::vector<noema::model::ChannelRuntimeState>()> channel_states{};
    std::function<std::size_t()> connected_channels{};
    std::function<std::expected<void, std::string>(const noema::model::AppConfig&)> on_config_changed{};
    std::function<std::expected<void, std::string>(const noema::model::AgentConfig&)> on_agent_upserted{};
    std::function<void(std::string_view)> on_agent_removed{};
    std::function<noema::model::DispatchResponse(const noema::model::DispatchRequest&)> on_dispatch{};
};

RouteMatch parse_request_target(std::string_view target);
std::string mime_type_for_extension(std::string_view ext);
std::expected<HttpResponseData, std::string> load_static_asset(
    const std::filesystem::path& dist_root,
    std::string_view request_target);
std::vector<std::string> detect_host_ca_mounts(const std::filesystem::path& root = "/");
std::string format_subos_net_error(std::string_view raw_err);
std::filesystem::path miyu_home_for(std::string_view subos_name);
std::vector<std::string> read_miyu_im_publish_specs(
    std::string_view subos_name,
    std::string_view admin_url = {},
    std::uint16_t fallback_ws_port = 8301);
bool is_miyu_im_status_starting(std::string_view status_text);

class ControlServer {
public:
    class EventHub;
    class BackendSessionCache;
    class SetupState;

    ControlServer(noema::model::AppConfig config, noema::router::Router& router);
    ~ControlServer();

    ControlServer(const ControlServer&) = delete;
    ControlServer& operator=(const ControlServer&) = delete;

    void set_config_path(std::filesystem::path path);
    void attach_log_file(std::filesystem::path path, std::size_t max_bytes = 2 * 1024 * 1024);
    void set_stderr_logging(bool enabled) noexcept;
    void set_runtime_hooks(RuntimeHooks hooks);

    void log(std::string level, std::string source, std::string message);
    void broadcast_status();
    void broadcast_dispatch(const noema::model::DispatchResponse& response);
    [[nodiscard]] LogBuffer& log_buffer() noexcept { return logs_; }
    [[nodiscard]] const LogBuffer& log_buffer() const noexcept { return logs_; }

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

    [[nodiscard]] bool is_authorized(const HttpRequestData& request, std::string_view query) const;
    [[nodiscard]] std::optional<std::string> resolve_cors_origin(std::string_view origin) const;
    [[nodiscard]] noema::model::StatusSnapshot snapshot_locked() const;
    void emit_status_locked();
    void broadcast_log(const noema::model::LogEntry& entry);
    std::expected<void, std::string> commit_config_locked(const noema::model::AppConfig& prev_config);
    HttpResponseData route_v1_api(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_channels(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_agents(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_sessions(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_logs(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_diagnostics(const HttpRequestData& request);
    HttpResponseData handle_settings(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_services(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_create_service(const HttpRequestData& request);
    HttpResponseData handle_service_binding(
        const std::string& id,
        const HttpRequestData& request);
    HttpResponseData handle_delete_service(const std::string& id);
    HttpResponseData handle_service_upgrade_runtime(
        const noema::model::ManagedServiceConfig& svc,
        const HttpRequestData& request);
    HttpResponseData handle_service_backend(
        const noema::model::ManagedServiceConfig& svc,
        const HttpRequestData& request,
        const RouteMatch& match);
    HttpResponseData handle_setup(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_versions(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_subos(const HttpRequestData& request, const RouteMatch& match);
    HttpResponseData handle_messages_dispatch(const HttpRequestData& request);

    mutable std::mutex mutex_{};
    noema::model::AppConfig config_;
    noema::router::Router& router_;
    std::filesystem::path config_path_{};
    RuntimeHooks hooks_{};
    LogBuffer logs_{500};
    std::mutex log_sink_mutex_{};
    std::filesystem::path log_file_path_{};
    std::size_t log_max_bytes_{2 * 1024 * 1024};
    bool stderr_logging_{false};
    std::int64_t started_at_ms_{0};
    std::atomic<std::uint64_t> stat_received_{0};
    std::atomic<std::uint64_t> stat_replied_{0};
    std::atomic<std::uint64_t> stat_errors_{0};
    std::atomic<std::uint64_t> stat_skipped_{0};
    std::shared_ptr<EventHub> events_{};
    std::shared_ptr<BackendSessionCache> backend_sessions_{};
    std::shared_ptr<SetupState> setup_{};
    std::shared_ptr<Listener> listener_{};
};

}  // namespace noema::server

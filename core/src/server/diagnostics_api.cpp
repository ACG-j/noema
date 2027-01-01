module noema.server;

import std;
import noema.model;
import mcpplibs.mwrap.glaze;
import mcpplibs.os.platform;

namespace noema::server::detail {

HttpResponseData make_json_response(unsigned int status, std::string body);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});
std::string format_iso_utc(std::int64_t epoch_ms);
noema::model::SetupSubosPrereqProbe probe_subos_prereq();

struct DiagChannelSummary {
    std::string id{};
    std::string protocol{};
    std::string driver{};
    std::string endpoint{};
    std::string subos_name{};
    bool enabled{false};
    bool access_token_set{false};
};

struct DiagAgentSummary {
    std::string id{};
    std::string kind{};
    std::string command{};
    std::string subos_name{};
    bool enabled{false};
    std::vector<std::string> bind_channels{};
};

struct DiagServiceSummary {
    std::string id{};
    std::string label{};
    std::string role{};
    std::string kind{};
    std::string deploy_mode{};
    std::string unit{};
    std::string subos_name{};
    std::string backend_kind{};
    std::string backend_url{};
    bool backend_env_configured{false};
    std::string bound_mode{};
    std::string bound_target{};
};

struct DiagnosticsSnapshot {
    std::string service{"noema"};
    std::string version{};
    std::string generated_at{};
    std::int64_t uptime_ms{0};
    std::string platform{};
    std::string arch{};
    std::string config_path{};
    std::string log_file{};
    std::string listen_host{};
    std::uint16_t listen_port{0};
    bool api_token_set{false};
    std::vector<std::string> cors_origins{};
    std::string default_agent_id{};
    noema::model::RuntimeStats stats{};
    std::size_t active_sessions{0};
    std::size_t connected_channels{0};
    noema::model::SetupSubosPrereqProbe subos_prereq{};
    std::vector<DiagChannelSummary> channels{};
    std::vector<DiagAgentSummary> agents{};
    std::vector<DiagServiceSummary> services{};
    std::vector<noema::model::LogEntry> recent_errors{};
    std::vector<noema::model::LogEntry> recent_logs{};
};

}  // namespace noema::server::detail

namespace noema::server {

HttpResponseData ControlServer::handle_diagnostics(const HttpRequestData& request) {
    if (request.method != "GET") {
        return detail::make_error_response(405, "method_not_allowed");
    }

    auto now_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::system_clock::now().time_since_epoch())
                      .count();
    auto platform_name = []() -> std::string_view {
        switch (mcpplibs::os::host()) {
#ifdef linux
#undef linux
#endif
            case mcpplibs::os::platform::linux: return "linux";
            case mcpplibs::os::platform::macos: return "macos";
            case mcpplibs::os::platform::windows: return "windows";
            case mcpplibs::os::platform::openkal: return "openkal";
            case mcpplibs::os::platform::emscripten: return "emscripten";
        }
        return "unknown";
    };
    auto arch_name = []() -> std::string_view {
#if defined(__x86_64__) || defined(_M_X64)
        return "x86_64";
#elif defined(__aarch64__) || defined(_M_ARM64)
        return "aarch64";
#elif defined(__riscv) && (__riscv_xlen == 64)
        return "riscv64";
#else
        return "unknown";
#endif
    };
    detail::DiagnosticsSnapshot diag{
        .version = std::string{noema::model::kVersion},
        .generated_at = detail::format_iso_utc(now_ms),
        .uptime_ms = std::max<std::int64_t>(0, now_ms - started_at_ms_),
        .platform = std::string{platform_name()},
        .arch = std::string{arch_name()},
        .subos_prereq = detail::probe_subos_prereq(),
    };

    {
        std::scoped_lock lock{mutex_};
        diag.config_path = config_path_.string();
        diag.listen_host = config_.listen_host;
        diag.listen_port = config_.listen_port;
        diag.api_token_set = !config_.api_token.empty();
        diag.cors_origins = config_.cors_origins;
        diag.default_agent_id = config_.default_agent_id;
        auto snap = snapshot_locked();
        diag.stats = snap.stats;
        diag.active_sessions = snap.active_sessions;
        diag.connected_channels = snap.connected_channels;

        diag.channels.reserve(config_.channels.size());
        for (const auto& ch : config_.channels) {
            diag.channels.push_back(detail::DiagChannelSummary{
                .id = ch.id,
                .protocol = ch.protocol,
                .driver = ch.driver,
                .endpoint = ch.endpoint,
                .subos_name = ch.subos_name,
                .enabled = ch.enabled,
                .access_token_set = !ch.access_token.empty(),
            });
        }
        diag.agents.reserve(config_.agents.size());
        for (const auto& ag : config_.agents) {
            diag.agents.push_back(detail::DiagAgentSummary{
                .id = ag.id,
                .kind = ag.kind,
                .command = ag.command,
                .subos_name = ag.subos_name,
                .enabled = ag.enabled,
                .bind_channels = ag.bind_channels,
            });
        }
        diag.services.reserve(config_.services.size());
        for (const auto& svc : config_.services) {
            diag.services.push_back(detail::DiagServiceSummary{
                .id = svc.id,
                .label = svc.label,
                .role = svc.role,
                .kind = svc.kind,
                .deploy_mode = svc.deploy_mode,
                .unit = svc.unit,
                .subos_name = svc.subos_name,
                .backend_kind = svc.backend_kind,
                .backend_url = svc.backend_url,
                .backend_env_configured = !svc.backend_env_file.empty(),
                .bound_mode = svc.bound_mode,
                .bound_target = svc.bound_target,
            });
        }
    }

    {
        std::scoped_lock sink_lock{log_sink_mutex_};
        diag.log_file = log_file_path_.string();
    }

    auto all_recent = logs_.list(0, 100);
    for (const auto& entry : all_recent) {
        if (entry.level == "error" || entry.level == "warn") {
            diag.recent_errors.push_back(entry);
        }
    }
    if (diag.recent_errors.size() > 50) {
        diag.recent_errors.erase(
            diag.recent_errors.begin(),
            diag.recent_errors.begin() + static_cast<std::ptrdiff_t>(diag.recent_errors.size() - 50));
    }
    diag.recent_logs = std::move(all_recent);

    auto out = glz::write<glz::opts{.prettify = true}>(diag);
    if (!out) {
        return detail::make_error_response(500, "serialize_failed");
    }
    return detail::make_json_response(200, std::move(*out));
}

}  // namespace noema::server

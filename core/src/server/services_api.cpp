module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

std::string json_escape_safe(std::string_view raw);
HttpResponseData make_json_response(unsigned int status, std::string body);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});
std::string tail_text_file(const std::filesystem::path& path, std::size_t max_lines);
noema::process::RunSpec subos_exec_published_spec(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);
std::expected<void, std::string> ensure_subos_session_running(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs);
bool is_miyu_im_process_alive(
    std::string_view subos_name,
    const std::filesystem::path& status_json_path,
    const std::vector<std::string>& publish_specs);
std::expected<std::pair<std::string, bool>, std::string> resolve_service_admin_url_impl(
    const noema::model::ManagedServiceConfig& cfg);
std::expected<std::string, std::string> read_service_qr_png(
    const noema::model::ManagedServiceConfig& cfg);
std::optional<std::uint16_t> extract_url_port(std::string_view url);

struct PeerStatusFile {
    std::optional<bool> connected{};
    std::optional<std::string> self_id{};
    std::optional<std::string> implementation{};
    std::optional<std::string> version{};
};

struct GenericStatusFile {
    std::optional<bool> running{};
    std::optional<bool> connected{};
    std::optional<std::int64_t> pid{};
    std::optional<std::string> self_id{};
    std::optional<std::string> implementation{};
    std::optional<std::string> version{};
    std::optional<PeerStatusFile> napcat{};
    std::optional<PeerStatusFile> peer{};
};

}  // namespace noema::server::detail

namespace noema::server {

namespace {

std::string json_escape_svc(std::string_view text) {
    return detail::json_escape_safe(text);
}

HttpResponseData svc_json(unsigned int status, std::string body) {
    return detail::make_json_response(status, std::move(body));
}

HttpResponseData svc_error(unsigned int status, std::string_view code, std::string_view message = {}) {
    return detail::make_error_response(status, code, message);
}

std::string trim_copy(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return std::string{s};
}

std::filesystem::path expand_home_path(std::string_view raw) {
    return noema::model::expand_home_path(raw);
}

std::size_t parse_lines_query(std::string_view query, std::size_t fallback = 80) {
    std::string_view target = "lines=";
    while (!query.empty()) {
        auto amp = query.find('&');
        auto part = amp == std::string_view::npos ? query : query.substr(0, amp);
        if (part.starts_with(target)) {
            auto val_str = part.substr(target.size());
            std::size_t val = 0;
            auto [ptr, ec] = std::from_chars(val_str.data(), val_str.data() + val_str.size(), val);
            if (ec == std::errc{} && ptr == val_str.data() + val_str.size()) {
                return std::clamp<std::size_t>(val, 1, 500);
            }
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return fallback;
}

std::string tail_file_lines(const std::filesystem::path& path, std::size_t max_lines) {
    return detail::tail_text_file(path, max_lines);
}

bool is_safe_name(std::string_view name) {
    if (name.empty() || name.size() > 128 || name.front() == '-') return false;
    return std::ranges::all_of(name, [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '@';
    });
}

void apply_status_file(const noema::model::ManagedServiceConfig& cfg, noema::model::ManagedServiceState& st) {
    if (cfg.status_file.empty()) return;
    auto path = expand_home_path(cfg.status_file);
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return;
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    detail::GenericStatusFile parsed{};
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (glz::read<kOpts>(parsed, content)) {
        return;
    }
    if (const auto& peer = parsed.peer ? parsed.peer : parsed.napcat; peer.has_value()) {
        st.peer_connected = peer->connected.value_or(false);
        st.peer_id = peer->self_id.value_or("");
        st.peer_impl = peer->implementation.value_or("");
        st.peer_version = peer->version.value_or("");
    } else {
        st.peer_connected = parsed.connected.value_or(false);
        st.peer_id = parsed.self_id.value_or("");
        st.peer_impl = parsed.implementation.value_or("");
        st.peer_version = parsed.version.value_or("");
    }
    if (cfg.kind == "command" && cfg.status_args.empty()) {
        if (parsed.running.has_value()) {
            st.running = *parsed.running;
        } else if (parsed.pid.has_value() && *parsed.pid > 0) {
            std::error_code ec;
            st.running = std::filesystem::exists("/proc/" + std::to_string(*parsed.pid), ec);
        }
    }
}

std::vector<std::string> service_publish_specs(const noema::model::ManagedServiceConfig& cfg) {
    if (cfg.subos_name.empty()) return {};
    if (cfg.role == "native_agent" || cfg.id == "miyu_im") {
        return read_miyu_im_publish_specs(cfg.subos_name, cfg.admin_url, 8301);
    }
    return {};
}

noema::process::RunSpec build_service_run_spec(
    const noema::model::ManagedServiceConfig& cfg,
    const std::vector<std::string>& args) {
    if (cfg.subos_name.empty()) {
        return {.executable = cfg.command, .args = args};
    }
    auto pub = service_publish_specs(cfg);
    if (cfg.command.starts_with("$HOME/")) {
        std::string cmd = "\"$HOME/" + cfg.command.substr(6) + "\"";
        for (const auto& a : args) {
            cmd.push_back(' ');
            cmd.push_back('\'');
            for (char c : a) {
                if (c == '\'') cmd.append("'\\''");
                else cmd.push_back(c);
            }
            cmd.push_back('\'');
        }
        return detail::subos_exec_published_spec(cfg.subos_name, pub, "sh", {"-c", std::move(cmd)});
    }
    return detail::subos_exec_published_spec(cfg.subos_name, pub, cfg.command, args);
}

std::uint16_t read_reverse_ws_port(const noema::model::ManagedServiceConfig& cfg) {
    if (cfg.backend_config_file.empty()) return 0;
    auto path = expand_home_path(cfg.backend_config_file);
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return 0;
    std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    glz::generic doc{};
    if (glz::read_json(doc, raw) || !doc.is_object()) return 0;
    auto& root = doc.get_object();
    auto ob_it = root.find("onebot");
    if (ob_it == root.end() || !ob_it->second.is_object()) return 0;
    auto& onebot = ob_it->second.get_object();
    auto ep_it = onebot.find("endpoints");
    if (ep_it == onebot.end() || !ep_it->second.is_array()) return 0;
    std::uint16_t fallback = 0;
    for (const auto& item : ep_it->second.get_array()) {
        if (!item.is_object()) continue;
        const auto& ep = item.get_object();
        auto type_it = ep.find("type");
        if (type_it == ep.end() || !type_it->second.is_string() || type_it->second.get_string() != "reverse_ws") {
            continue;
        }
        auto url_it = ep.find("url");
        if (url_it == ep.end() || !url_it->second.is_string()) continue;
        auto port = detail::extract_url_port(url_it->second.get_string());
        if (!port) continue;
        auto en_it = ep.find("enabled");
        if (en_it != ep.end() && en_it->second.is_boolean() && en_it->second.get_boolean()) {
            return *port;
        }
        if (fallback == 0) fallback = *port;
    }
    return fallback;
}

noema::model::ManagedServiceState probe_service(const noema::model::ManagedServiceConfig& cfg) {
    noema::model::ManagedServiceState st{
        .id = cfg.id,
        .label = cfg.label.empty() ? cfg.id : cfg.label,
        .role = cfg.role,
        .kind = cfg.kind,
        .deploy_mode = cfg.deploy_mode,
        .unit = cfg.unit,
        .subos_name = cfg.subos_name,
        .admin_url = cfg.admin_url,
        .backend_kind = cfg.backend_kind,
        .backend_url = cfg.backend_url,
        .has_backend = !cfg.backend_kind.empty() && !cfg.backend_url.empty(),
        .bound_mode = cfg.bound_mode,
        .bound_target = cfg.bound_target,
        .bound_channel_id = cfg.bound_channel_id,
        .has_config_file = !cfg.backend_config_file.empty(),
        .reverse_ws_port = read_reverse_ws_port(cfg),
        .note = cfg.note,
    };

    if (cfg.kind == "systemd_user") {
        st.can_start = !cfg.unit.empty();
        st.can_stop = !cfg.unit.empty();
        st.can_restart = !cfg.unit.empty();
        if (!is_safe_name(cfg.unit)) {
            st.error = "invalid unit name";
            return st;
        }
        auto res = noema::process::run_capture(noema::process::RunSpec{
            .executable = "systemctl",
            .args = {"--user", "is-active", cfg.unit},
        });
        if (!res) {
            st.error = res.error();
            return st;
        }
        st.status_text = trim_copy(res->stdout_text);
        st.running = (res->exit_code == 0 && st.status_text == "active");
        if (st.running) {
            apply_status_file(cfg, st);
        }
        return st;
    }

    if (cfg.kind == "subos") {
        st.can_stop = !cfg.subos_name.empty();
        if (!is_safe_name(cfg.subos_name)) {
            st.error = "invalid subos name";
            return st;
        }
        noema::subos::Manager mgr;
        auto running = mgr.is_running(cfg.subos_name);
        if (!running) {
            st.error = running.error();
            return st;
        }
        st.running = *running;
        st.status_text = st.running ? "running" : "stopped";
        return st;
    }

    // kind == "command"
    st.can_start = !cfg.command.empty() && !cfg.start_args.empty();
    st.can_stop = !cfg.command.empty() && !cfg.stop_args.empty();
    st.can_restart = !cfg.command.empty() && !cfg.restart_args.empty();
    if (!cfg.subos_name.empty()) {
        noema::subos::Manager mgr;
        auto sr = mgr.is_running(cfg.subos_name);
        if (!sr || !*sr) {
            st.running = false;
            st.peer_connected = false;
            st.status_text = "SubOS stopped";
            return st;
        }
    }
    if (!cfg.command.empty() && !cfg.status_args.empty()) {
        auto res = noema::process::run_capture(build_service_run_spec(cfg, cfg.status_args));
        if (!res) {
            st.error = res.error();
            return st;
        }
        st.status_text = trim_copy(res->stdout_text);
        st.running = (res->exit_code == 0) && !is_miyu_im_status_starting(st.status_text);
    }
    if (!cfg.subos_name.empty() && st.running && !cfg.status_file.empty()) {
        auto pub = service_publish_specs(cfg);
        if (!detail::is_miyu_im_process_alive(cfg.subos_name, expand_home_path(cfg.status_file), pub)) {
            st.running = false;
        }
    }
    apply_status_file(cfg, st);
    if (!st.running) {
        st.peer_connected = false;
    }
    return st;
}

std::expected<void, std::string> run_service_action(
    const noema::model::ManagedServiceConfig& cfg,
    std::string_view action) {
    if (cfg.kind == "systemd_user") {
        if (!is_safe_name(cfg.unit)) {
            return std::unexpected("invalid systemd unit name");
        }
        auto res = noema::process::run_capture(noema::process::RunSpec{
            .executable = "systemctl",
            .args = {"--user", std::string{action}, cfg.unit},
        });
        if (!res) return std::unexpected(res.error());
        if (res->exit_code != 0) {
            return std::unexpected(trim_copy(res->stderr_text.empty() ? res->stdout_text : res->stderr_text));
        }
        return {};
    }

    if (cfg.kind == "subos") {
        if (action != "stop") {
            return std::unexpected("subos entry without systemd unit only supports stop");
        }
        if (!is_safe_name(cfg.subos_name)) {
            return std::unexpected("invalid subos name");
        }
        noema::subos::Manager mgr;
        auto res = mgr.stop(cfg.subos_name);
        if (!res) return std::unexpected(res.error());
        return {};
    }

    if (cfg.command.empty()) {
        return std::unexpected("service command is empty");
    }
    const std::vector<std::string>* args = nullptr;
    if (action == "start") args = &cfg.start_args;
    else if (action == "stop") args = &cfg.stop_args;
    else if (action == "restart") args = &cfg.restart_args;
    if (!args || args->empty()) {
        return std::unexpected("action '" + std::string{action} + "' is not configured for service '" + cfg.id + "'");
    }
    if (!cfg.subos_name.empty() && (action == "start" || action == "restart")) {
        auto pub = service_publish_specs(cfg);
        if (auto started = detail::ensure_subos_session_running(cfg.subos_name, pub); !started) {
            return std::unexpected(started.error());
        }
    }
    auto res = noema::process::run_capture(build_service_run_spec(cfg, *args));
    if (!res) return std::unexpected(res.error());
    if (res->exit_code != 0) {
        return std::unexpected(trim_copy(res->stderr_text.empty() ? res->stdout_text : res->stderr_text));
    }
    return {};
}

noema::model::ServiceLogsResponse read_service_logs(
    const noema::model::ManagedServiceConfig& cfg,
    std::size_t lines) {
    noema::model::ServiceLogsResponse resp{.id = cfg.id};
    if (cfg.kind == "systemd_user" && is_safe_name(cfg.unit)) {
        resp.source = "journalctl:" + cfg.unit;
        auto res = noema::process::run_capture(noema::process::RunSpec{
            .executable = "journalctl",
            .args = {"--user", "-u", cfg.unit, "-n", std::to_string(lines), "--no-pager"},
        });
        resp.content = res ? res->stdout_text : res.error();
        return resp;
    }
    if (cfg.kind == "subos" && is_safe_name(cfg.subos_name)) {
        resp.source = "xlings:" + cfg.subos_name;
        noema::subos::Manager mgr;
        auto res = mgr.logs_tail(cfg.subos_name, lines);
        resp.content = res ? *res : res.error();
        return resp;
    }
    if (!cfg.log_file.empty()) {
        auto path = expand_home_path(cfg.log_file);
        resp.source = path.string();
        resp.content = tail_file_lines(path, lines);
        return resp;
    }
    if (!cfg.command.empty() && !cfg.logs_args.empty()) {
        resp.source = cfg.command;
        auto res = noema::process::run_capture(noema::process::RunSpec{
            .executable = cfg.command,
            .args = cfg.logs_args,
        });
        resp.content = res ? res->stdout_text : res.error();
        return resp;
    }
    resp.source = "none";
    return resp;
}

}  // namespace

namespace detail {

std::expected<void, std::string> run_service_action_impl(
    const noema::model::ManagedServiceConfig& cfg,
    std::string_view action) {
    return run_service_action(cfg, action);
}

}  // namespace detail

HttpResponseData ControlServer::handle_services(const HttpRequestData& request, const RouteMatch& match) {
    const auto& segs = match.segments;  // ["api", "v1", "services", ...]
    if (segs.size() == 3 && request.method == "POST") {
        return handle_create_service(request);
    }

    std::vector<noema::model::ManagedServiceConfig> services_copy;
    {
        std::scoped_lock lock{mutex_};
        services_copy = config_.services;
    }

    if (segs.size() == 3) {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        std::vector<noema::model::ManagedServiceState> states;
        states.reserve(services_copy.size());
        for (const auto& cfg : services_copy) {
            states.push_back(probe_service(cfg));
        }
        auto encoded = noema::model::to_json(states);
        if (!encoded) return svc_error(500, "serialize_failed");
        return svc_json(200, std::move(*encoded));
    }

    const auto& id = segs[3];
    auto it = std::ranges::find_if(services_copy, [&](const auto& s) { return s.id == id; });
    if (it == services_copy.end()) {
        return svc_error(404, "service_not_found");
    }

    if (segs.size() == 4) {
        if (request.method == "DELETE") return handle_delete_service(id);
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto encoded = noema::model::to_json(probe_service(*it));
        if (!encoded) return svc_error(500, "serialize_failed");
        return svc_json(200, std::move(*encoded));
    }

    if (segs.size() == 5 && segs[4] == "binding") {
        if (request.method != "PUT" && request.method != "POST") return svc_error(405, "method_not_allowed");
        return handle_service_binding(id, request);
    }

    if (segs.size() == 5 && segs[4] == "upgrade-runtime") {
        return handle_service_upgrade_runtime(*it, request);
    }

    if (segs.size() >= 6 && segs[4] == "backend") {
        return handle_service_backend(*it, request, match);
    }

    if (segs.size() == 5 && segs[4] == "qr") {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto png = detail::read_service_qr_png(*it);
        if (!png) {
            if (png.error() == "qr_not_ready") {
                return svc_error(404, "qr_not_ready", "二维码尚未生成（请查看日志确认网络或 DNS 是否正常）");
            }
            return svc_error(404, png.error());
        }
        return HttpResponseData{
            .status = 200,
            .content_type = "image/png",
            .body = std::move(*png),
        };
    }

    if (segs.size() == 5 && segs[4] == "admin-url") {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto resolved = detail::resolve_service_admin_url_impl(*it);
        if (!resolved) {
            if (resolved.error() == "admin_url_unavailable") {
                return svc_error(404, "admin_url_unavailable");
            }
            log("error", "service", id + " admin-url failed: " + resolved.error());
            return svc_error(500, "admin_url_failed", resolved.error());
        }
        std::string body = R"({"url":")" + json_escape_svc(resolved->first) +
                           R"(","dynamic":)" + (resolved->second ? "true" : "false") + "}";
        return svc_json(200, std::move(body));
    }

    if (segs.size() == 5 && segs[4] == "logs") {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto logs = read_service_logs(*it, parse_lines_query(match.query, 80));
        auto encoded = noema::model::to_json(logs);
        if (!encoded) return svc_error(500, "serialize_failed");
        return svc_json(200, std::move(*encoded));
    }

    if (segs.size() == 5 && (segs[4] == "start" || segs[4] == "stop" || segs[4] == "restart")) {
        if (request.method != "POST") return svc_error(405, "method_not_allowed");
        const auto& action = segs[4];
        if (auto res = run_service_action(*it, action); !res) {
            log("error", "service", id + " " + action + " failed: " + res.error());
            return svc_error(500, "service_action_failed", res.error());
        }
        log("info", "service", id + " action succeeded: " + action);
        auto encoded = noema::model::to_json(probe_service(*it));
        if (!encoded) return svc_error(500, "serialize_failed");
        return svc_json(200, std::move(*encoded));
    }

    return svc_error(404, "not_found");
}

HttpResponseData ControlServer::handle_subos(const HttpRequestData& request, const RouteMatch& match) {
    const auto& segs = match.segments;  // ["api", "v1", "subos", ...]
    noema::subos::Manager mgr;

    if (segs.size() == 3) {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto raw = mgr.list_raw_json();
        if (!raw) return svc_error(503, "xlings_unavailable", raw.error());
        return svc_json(200, std::move(*raw));
    }

    if (segs.size() == 4 && segs[3] == "ps") {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto raw = mgr.ps_raw_json_array();
        if (!raw) return svc_error(503, "xlings_unavailable", raw.error());
        return svc_json(200, std::move(*raw));
    }

    const auto& name = segs[3];
    if (!is_safe_name(name)) {
        return svc_error(400, "invalid_subos_name");
    }

    if (segs.size() == 5 && segs[4] == "config") {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto raw = mgr.config_raw_json(name);
        if (!raw) return svc_error(404, "subos_config_unavailable", raw.error());
        return svc_json(200, std::move(*raw));
    }

    if (segs.size() == 5 && segs[4] == "logs") {
        if (request.method != "GET") return svc_error(405, "method_not_allowed");
        auto text = mgr.logs_tail(name, parse_lines_query(match.query, 80));
        if (!text) return svc_error(500, "subos_logs_failed", text.error());
        noema::model::ServiceLogsResponse resp{
            .id = name,
            .source = "xlings:" + name,
            .content = std::move(*text),
        };
        auto encoded = noema::model::to_json(resp);
        if (!encoded) return svc_error(500, "serialize_failed");
        return svc_json(200, std::move(*encoded));
    }

    if (segs.size() == 5 && segs[4] == "stop") {
        if (request.method != "POST") return svc_error(405, "method_not_allowed");
        auto stopped = mgr.stop(name);
        if (!stopped) {
            log("error", "subos", "stop failed for " + name + ": " + stopped.error());
            return svc_error(500, "subos_stop_failed", stopped.error());
        }
        log("info", "subos", "stopped session: " + name);
        return svc_json(200, R"({"ok":true,"name":")" + json_escape_svc(name) + R"("})");
    }

    return svc_error(404, "not_found");
}

}  // namespace noema::server

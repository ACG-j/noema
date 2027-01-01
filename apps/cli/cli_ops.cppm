export module noema.cli_ops;

import std;
import noema;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.os.platform;

export namespace noema::cli_ops {

inline std::string console_url_for(const noema::model::AppConfig& cfg) {
    std::string host = cfg.listen_host;
    if (host.empty() || host == "0.0.0.0" || host == "::") {
        host = "127.0.0.1";
    }
    if (host.find(':') != std::string::npos && host.front() != '[') {
        host = "[" + host + "]";
    }
    return "http://" + host + ":" + std::to_string(cfg.listen_port);
}

inline bool is_tcp_reachable(const std::string& host, std::uint16_t port) {
    namespace net = boost::asio;
    using tcp = net::ip::tcp;
    std::string target = (host.empty() || host == "0.0.0.0" || host == "::") ? "127.0.0.1" : host;
    net::io_context io{1};
    tcp::resolver resolver{io};
    boost::system::error_code ec;
    auto endpoints = resolver.resolve(target, std::to_string(port), ec);
    if (ec || endpoints.empty()) return false;

    tcp::socket sock{io};
    bool ok = false;
    net::steady_timer timer{io};
    timer.expires_after(std::chrono::milliseconds(300));
    timer.async_wait([&](const boost::system::error_code& tec) {
        if (!tec) {
            boost::system::error_code cec;
            (void)sock.cancel(cec);
        }
    });
    net::async_connect(sock, endpoints, [&](const boost::system::error_code& cec, const tcp::endpoint&) {
        ok = !cec;
        timer.cancel();
    });
    io.run();
    return ok;
}

inline int open_console(const noema::model::AppConfig& cfg, bool print_only) {
    auto url = console_url_for(cfg);
    bool listening = is_tcp_reachable(cfg.listen_host, cfg.listen_port);
    if (print_only) {
        std::println("{}", url);
        if (!listening) {
            std::println(std::cerr, "note: noema is not listening on {} (start with 'noema serve')", url);
        }
        return 0;
    }
    if (!listening) {
        std::println(std::cerr, "warning: nothing is listening on {}; start it first with 'noema serve'", url);
    }

    noema::process::RunSpec spec;
    const auto host = mcpplibs::os::host();
    if (host == mcpplibs::os::platform::macos) {
        spec = {.executable = "open", .args = {url}};
    } else if (host == mcpplibs::os::platform::windows) {
        spec = {.executable = "cmd", .args = {"/c", "start", "", url}};
    } else {
        spec = {.executable = "xdg-open", .args = {url}};
    }
    auto res = noema::process::run_capture(spec);
    if (!res) {
        std::println(std::cerr, "error: failed to launch browser ({}); open manually: {}", res.error(), url);
        return 1;
    }
    if (res->exit_code != 0) {
        std::println(std::cerr, "error: browser command exited {}; open manually: {}", res->exit_code, url);
        return 1;
    }
    std::println("opened: {}", url);
    return 0;
}

inline std::vector<std::string_view> split_lines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t pos = 0;
    while (pos < text.size()) {
        auto nl = text.find('\n', pos);
        if (nl == std::string_view::npos) {
            lines.push_back(text.substr(pos));
            break;
        }
        lines.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }
    return lines;
}

inline int follow_service_logs(
    noema::server::ControlServer& server,
    const noema::model::AppConfig& cfg,
    const std::string& service_id,
    std::size_t initial_lines) {
    auto fetch = [&]() -> std::expected<std::string, std::string> {
        noema::server::HttpRequestData req{
            .method = "GET",
            .target = "/api/v1/services/" + service_id + "/logs?lines=" + std::to_string(initial_lines),
        };
        if (!cfg.api_token.empty()) req.authorization = "Bearer " + cfg.api_token;
        auto resp = server.handle_http_request(req);
        if (resp.status >= 400) {
            return std::unexpected("HTTP " + std::to_string(resp.status) + ": " + resp.body);
        }
        auto parsed = noema::model::parse_service_logs_json(resp.body);
        if (!parsed) return std::unexpected(parsed.error());
        return parsed->content;
    };

    auto first = fetch();
    if (!first) {
        std::println(std::cerr, "error: {}", first.error());
        return 1;
    }
    std::string prev = *first;
    std::print("{}", prev);
    std::cout << std::flush;

    std::size_t max_window = std::max<std::size_t>(initial_lines, 120);
    std::atomic<bool> stop{false};
    boost::asio::io_context io{1};
    boost::asio::signal_set signals{io};
    boost::system::error_code sig_ec;
    signals.add(2, sig_ec);
    if (!sig_ec) signals.add(15, sig_ec);
    if (!sig_ec) {
        signals.async_wait([&](const boost::system::error_code&, int) { stop.store(true); });
    }
    boost::asio::steady_timer timer{io};
    std::function<void()> tick = [&]() {
        if (stop.load()) return;
        timer.expires_after(std::chrono::milliseconds(1200));
        timer.async_wait([&](const boost::system::error_code& ec) {
            if (ec || stop.load()) return;
            noema::server::HttpRequestData req{
                .method = "GET",
                .target = "/api/v1/services/" + service_id + "/logs?lines=" + std::to_string(max_window),
            };
            if (!cfg.api_token.empty()) req.authorization = "Bearer " + cfg.api_token;
            auto resp = server.handle_http_request(req);
            if (resp.status == 200) {
                if (auto parsed = noema::model::parse_service_logs_json(resp.body)) {
                    const std::string& next = parsed->content;
                    if (next != prev) {
                        if (next.size() > prev.size() && next.starts_with(prev)) {
                            std::print("{}", next.substr(prev.size()));
                        } else {
                            auto prev_lines = split_lines(prev);
                            auto next_lines = split_lines(next);
                            std::size_t overlap = 0;
                            std::size_t max_ov = std::min(prev_lines.size(), next_lines.size());
                            for (std::size_t k = max_ov; k > 0; --k) {
                                bool match = true;
                                for (std::size_t i = 0; i < k; ++i) {
                                    if (prev_lines[prev_lines.size() - k + i] != next_lines[i]) {
                                        match = false;
                                        break;
                                    }
                                }
                                if (match) { overlap = k; break; }
                            }
                            for (std::size_t i = overlap; i < next_lines.size(); ++i) {
                                std::println("{}", next_lines[i]);
                            }
                        }
                        std::cout << std::flush;
                        prev = next;
                    }
                }
            }
            tick();
        });
    };
    tick();
    io.run();
    return 0;
}

inline int run_update(
    noema::server::ControlServer& server,
    const noema::model::AppConfig& cfg,
    const std::string& target_id,
    bool check_only,
    bool plugins_only,
    bool no_restart,
    bool json_out) {
    auto call = [&](std::string method, std::string target, std::string body = {}) {
        noema::server::HttpRequestData req{
            .method = std::move(method),
            .target = std::move(target),
            .body = std::move(body),
        };
        if (!cfg.api_token.empty()) req.authorization = "Bearer " + cfg.api_token;
        return server.handle_http_request(req);
    };

    if (check_only || target_id.empty()) {
        auto resp = call("GET", "/api/v1/versions?refresh=1");
        if (resp.status >= 400) {
            std::println(std::cerr, "error (HTTP {}): {}", resp.status, resp.body);
            return 1;
        }
        if (json_out) {
            std::println("{}", resp.body);
            return 0;
        }
        auto snap = noema::model::parse_versions_snapshot_json(resp.body);
        if (!snap) {
            std::println("{}", resp.body);
            return 0;
        }
        for (const auto& c : snap->components) {
            std::string cur = c.current_version.empty() ? (c.installed ? "installed" : "not-installed") : c.current_version;
            std::string lat = c.latest_version.empty() ? "-" : c.latest_version;
            std::string flag = c.update_available ? " [update]" : "";
            std::string src = c.source.empty() ? "" : (" (" + c.source + ")");
            std::println("{:<10} {:<12} -> {:<12}{}{}", c.id, cur, lat, flag, src);
            if (!c.update_hint.empty() && c.update_available) {
                std::println("           hint: {}", c.update_hint);
            }
            if (!c.error.empty()) {
                std::println("           error: {}", c.error);
            }
        }
        if (target_id.empty() && !check_only) {
            std::println("run 'noema update <noema|miyu|deepsuki>' to update a component");
        }
        return 0;
    }

    noema::model::VersionUpdateRequest req{
        .refresh_index = true,
        .upgrade_core = !plugins_only,
        .upgrade_plugins = plugins_only,
        .restart_after_update = !no_restart,
    };
    auto body = noema::model::to_json(req);
    if (!body) {
        std::println(std::cerr, "error: {}", body.error());
        return 1;
    }
    auto resp = call("POST", "/api/v1/versions/" + target_id + "/update", std::move(*body));
    if (json_out) {
        std::println("{}", resp.body);
        return resp.status >= 400 ? 1 : 0;
    }
    if (resp.status >= 400) {
        std::println(std::cerr, "error (HTTP {}): {}", resp.status, resp.body);
        return 1;
    }
    auto parsed = noema::model::parse_version_update_result_json(resp.body);
    if (!parsed) {
        std::println("{}", resp.body);
        return 0;
    }
    if (!parsed->ok) {
        std::println(std::cerr, "error: {}", parsed->error.empty() ? "update failed" : parsed->error);
        return 1;
    }
    std::println("{}: {} -> {}", parsed->id,
                 parsed->before_version.empty() ? "-" : parsed->before_version,
                 parsed->after_version.empty() ? "-" : parsed->after_version);
    for (const auto& step : parsed->steps) {
        std::println("  [{}] {}: {}", step.status, step.step, step.detail);
    }
    if (!parsed->restart_detail.empty()) {
        std::println("  restart: {}", parsed->restart_detail);
    }
    return 0;
}

}  // namespace noema::cli_ops

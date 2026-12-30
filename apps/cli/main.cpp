import std;
import noema;
import mcpplibs.cmdline;
import mcpplibs.mwrap.boost.asio;

namespace {

using namespace mcpplibs::cmdline;

constexpr int kSigInt = 2;
constexpr int kSigTerm = 15;

std::string g_argv0{};

std::filesystem::path resolve_cfg(const ParsedArgs& parsed) {
    if (auto opt = parsed.value("config"); opt && !opt->empty()) {
        return noema::model::resolve_config_path(*opt);
    }
    if (parsed.positional_count() > 0 && !parsed.positional(0).empty()) {
        return noema::model::resolve_config_path(parsed.positional(0));
    }
    return noema::model::resolve_config_path();
}

std::expected<std::pair<std::filesystem::path, noema::model::AppConfig>, std::string>
load_cfg_or_default(const ParsedArgs& parsed, bool allow_missing) {
    auto cfg_path = resolve_cfg(parsed);
    if (cfg_path.empty()) {
        if (!allow_missing) {
            return std::unexpected("no config file found; run 'noema init' first");
        }
        return std::pair{std::filesystem::path{}, noema::model::make_default_config(g_argv0)};
    }
    auto cfg = noema::model::load_config_file(cfg_path);
    if (!cfg) {
        return std::unexpected(cfg.error());
    }
    return std::pair{std::move(cfg_path), std::move(*cfg)};
}

std::filesystem::path resolve_sessions_path(
    const std::filesystem::path& cfg_path,
    const noema::model::AppConfig& cfg) {
    if (!cfg.sessions_file.empty()) {
        return std::filesystem::path{cfg.sessions_file};
    }
    if (cfg_path.empty() || cfg_path.filename() == "noema.example.json") {
        return {};
    }
    return cfg_path.parent_path() / "sessions.json";
}

noema::server::HttpResponseData call_local_api(
    noema::server::ControlServer& server,
    const noema::model::AppConfig& cfg,
    std::string method,
    std::string target,
    std::string body = {}) {
    noema::server::HttpRequestData req{
        .method = std::move(method),
        .target = std::move(target),
        .body = std::move(body),
    };
    if (!cfg.api_token.empty()) {
        req.authorization = "Bearer " + cfg.api_token;
    }
    return server.handle_http_request(req);
}

int print_api_error(const noema::server::HttpResponseData& resp) {
    std::println(std::cerr, "error (HTTP {}): {}", resp.status, resp.body);
    return 1;
}

noema::server::RuntimeHooks wire_runtime_hooks(
    noema::runtime::Dispatcher& dispatcher,
    noema::agent::Registry& registry,
    noema::router::Router& router) {
    return noema::server::RuntimeHooks{
        .channel_states = [&dispatcher] { return dispatcher.channel_states(); },
        .connected_channels = [&dispatcher] { return dispatcher.connected_channel_count(); },
        .on_config_changed = [&dispatcher](const noema::model::AppConfig& next_cfg) {
            return dispatcher.apply_config(next_cfg);
        },
        .on_agent_upserted = [&registry](const noema::model::AgentConfig& ag) {
            return registry.sync_agent(ag);
        },
        .on_agent_removed = [&registry](std::string_view id) { (void)registry.remove(id); },
        .on_dispatch = [&dispatcher, &registry, &router](const noema::model::DispatchRequest& req) {
            if (!req.agent_id.empty()) {
                std::string channel_key = req.channel_id.empty() ? ("direct:" + req.agent_id) : req.channel_id;
                std::string chat_id = req.chat_id.empty() ? std::string{"console"} : req.chat_id;
                if (req.text == "/new") {
                    router.delete_session_by_key(channel_key + ":" + chat_id);
                    return noema::model::DispatchResponse{
                        .ok = true, .channel_id = std::move(channel_key), .chat_id = std::move(chat_id),
                        .agent_id = req.agent_id, .reply_text = "已开启新对话",
                    };
                }
                auto driver = registry.find_shared(req.agent_id);
                if (!driver) {
                    return noema::model::DispatchResponse{
                        .ok = false, .channel_id = std::move(channel_key), .chat_id = std::move(chat_id),
                        .agent_id = req.agent_id, .error = "agent driver not enabled: " + req.agent_id,
                    };
                }
                std::string sys_prompt;
                if (auto ag_cfg = registry.find_config(req.agent_id); ag_cfg && !ag_cfg->persona_file.empty()) {
                    if (auto cap = noema::agent::agent_capabilities_for(ag_cfg->kind);
                        cap && cap->supports_persona_file && std::filesystem::exists(ag_cfg->persona_file)) {
                        if (auto loaded = noema::router::load_persona_file(ag_cfg->persona_file)) {
                            sys_prompt = std::move(*loaded);
                        }
                    }
                }
                auto prev_sid = router.find_session(channel_key, chat_id).value_or(std::string{});
                auto reply = driver->invoke(noema::agent::InvokeContext{
                    .session_id = prev_sid,
                    .system_prompt = std::move(sys_prompt),
                    .message = noema::model::IncomingMessage{
                        .channel_id = channel_key, .chat_id = chat_id, .chat_type = req.chat_type,
                        .sender_id = req.sender_id, .sender_name = req.sender_name,
                        .text = req.text, .mentioned_self = true,
                    },
                });
                if (!reply) {
                    return noema::model::DispatchResponse{
                        .ok = false, .channel_id = std::move(channel_key), .chat_id = std::move(chat_id),
                        .agent_id = req.agent_id, .error = reply.error(),
                    };
                }
                if (!reply->session_id.empty()) router.update_session(channel_key, chat_id, reply->session_id);
                return noema::model::DispatchResponse{
                    .ok = true, .channel_id = std::move(channel_key), .chat_id = std::move(chat_id),
                    .agent_id = req.agent_id, .session_id = reply->session_id.empty() ? prev_sid : reply->session_id,
                    .reply_text = std::move(reply->text),
                };
            }
            auto res = dispatcher.process_sync(
                noema::model::IncomingMessage{
                    .channel_id = req.channel_id, .chat_id = req.chat_id, .chat_type = req.chat_type,
                    .sender_id = req.sender_id, .sender_name = req.sender_name,
                    .text = req.text, .mentioned_self = req.mentioned_self,
                },
                req.deliver);
            return noema::model::DispatchResponse{
                .ok = res.error.empty() && !res.skipped, .skipped = res.skipped, .delivered = res.delivered,
                .channel_id = std::move(res.channel_id), .chat_id = std::move(res.chat_id),
                .agent_id = std::move(res.agent_id), .session_id = std::move(res.session_id),
                .reply_text = std::move(res.reply_text), .error = std::move(res.error),
            };
        },
    };
}

int cmd_version(const ParsedArgs&) {
    std::println("{} {} (pid={})", noema::kName, noema::kVersion, noema::process::current_pid());
    return 0;
}

int cmd_init(const ParsedArgs& parsed) {
    auto cfg_opt = parsed.value("config");
    auto target = (cfg_opt && !cfg_opt->empty())
                      ? std::filesystem::path{*cfg_opt}
                      : noema::model::default_user_config_path();
    bool force = parsed.is_flag_set("force");
    if (std::filesystem::exists(target) && !force) {
        std::println("config already exists: {} (pass --force to overwrite)", target.string());
        return 0;
    }
    auto cfg = noema::model::make_default_config(g_argv0);
    if (auto host = parsed.value("host"); host && !host->empty()) cfg.listen_host = *host;
    if (auto port = parsed.value_as<std::uint16_t>("port")) cfg.listen_port = *port;
    if (auto saved = noema::model::save_config_file(target, cfg); !saved) {
        std::println(std::cerr, "error: {}", saved.error());
        return 1;
    }
    std::println("created config: {}", target.string());
    std::println("web_dist_dir:   {}", cfg.web_dist_dir);
    std::println("next:           noema serve");
    return 0;
}

int cmd_serve(const ParsedArgs& parsed) {
    auto loaded = load_cfg_or_default(parsed, true);
    if (!loaded) {
        std::println(std::cerr, "error: {}", loaded.error());
        return 1;
    }
    auto [cfg_path, cfg] = std::move(*loaded);
    if (auto host = parsed.value("host"); host && !host->empty()) cfg.listen_host = *host;
    if (auto port = parsed.value_as<std::uint16_t>("port")) cfg.listen_port = *port;
    auto workers = parsed.value_as<std::size_t>("workers").value_or(2);
    bool require_mention = parsed.is_flag_set("require-mention");

    noema::router::Router router{cfg};
    if (auto sp = resolve_sessions_path(cfg_path, cfg); !sp.empty()) {
        if (auto attached = router.attach_sessions_file(sp); !attached) {
            std::println(std::cerr, "[noema] warning: sessions load failed ({}): {}", sp.string(), attached.error());
        }
    }
    noema::agent::Registry registry;
    for (const auto& ag : cfg.agents) {
        if (!ag.enabled) continue;
        if (auto reg = registry.register_from_config(ag); !reg) {
            std::println(std::cerr, "[noema] warning: skip agent '{}': {}", ag.id, reg.error());
        }
    }

    boost::asio::io_context io{1};
    noema::runtime::Dispatcher dispatcher{
        cfg, router, registry,
        noema::runtime::DispatchOptions{
            .worker_threads = std::max<std::size_t>(1, workers),
            .require_mention_in_group = require_mention,
        },
    };
    noema::server::ControlServer server{cfg, router};
    if (!cfg_path.empty() && cfg_path.filename() != "noema.example.json") server.set_config_path(cfg_path);

    dispatcher.set_on_complete([&server](noema::runtime::DispatchResult res) {
        noema::model::DispatchResponse evt{
            .ok = res.error.empty() && !res.skipped, .skipped = res.skipped, .delivered = res.delivered,
            .channel_id = res.channel_id, .chat_id = res.chat_id,
            .agent_id = res.command_handled ? std::string{"builtin"} : res.agent_id,
            .session_id = res.session_id, .reply_text = res.reply_text, .error = res.error,
        };
        if (!res.error.empty()) {
            std::println(std::cerr, "[noema] dispatch error ({}:{}): {}", res.channel_id, res.chat_id, res.error);
            server.log("error", "dispatcher", res.channel_id + ":" + res.chat_id + " -> " + res.error);
        } else if (!res.skipped) {
            std::string via = res.command_handled ? "builtin" : res.agent_id;
            std::println("[noema] replied ({}:{} via {})", res.channel_id, res.chat_id, via);
            server.log("info", "dispatcher", "replied " + res.channel_id + ":" + res.chat_id + " via " + via);
        }
        server.broadcast_dispatch(evt);
        server.broadcast_status();
    });

    auto started = dispatcher.start_channels(io, [&server](bool connected, std::string reason) {
        std::println("[noema] channel {}: {}", connected ? "online" : "offline", reason);
        server.log(connected ? "info" : "warn", "channel",
                   std::string{connected ? "online: " : "offline: "} + reason);
        server.broadcast_status();
    });
    if (!started) {
        std::println(std::cerr, "error: {}", started.error());
        return 1;
    }

    server.set_runtime_hooks(wire_runtime_hooks(dispatcher, registry, router));
    auto port = server.start_async(io);
    if (!port) {
        std::println(std::cerr, "error: {}", port.error());
        dispatcher.stop();
        return 1;
    }

    std::string cfg_label = cfg_path.empty() ? "defaults" : cfg_path.string();
    server.log("info", "server",
               "listening on " + cfg.listen_host + ":" + std::to_string(*port) +
                   " (" + std::to_string(*started) + " channel(s), config=" + cfg_label + ")");
    std::println("[noema] listening on http://{}:{} (config: {}, {} channel(s))",
                 cfg.listen_host, *port, cfg_label, *started);

    boost::asio::signal_set signals{io};
    boost::system::error_code sig_ec;
    signals.add(kSigInt, sig_ec);
    if (!sig_ec) signals.add(kSigTerm, sig_ec);
    if (!sig_ec) {
        signals.async_wait([&](const boost::system::error_code&, int) {
            std::println("[noema] shutting down...");
            server.stop();
            dispatcher.stop_channels();
        });
    }
    io.run();
    dispatcher.stop();
    return 0;
}

int cmd_status(const ParsedArgs& parsed) {
    auto loaded = load_cfg_or_default(parsed, true);
    if (!loaded) {
        std::println(std::cerr, "error: {}", loaded.error());
        return 1;
    }
    auto [cfg_path, cfg] = std::move(*loaded);
    noema::router::Router router{cfg};
    noema::server::ControlServer server{cfg, router};
    auto snap = server.snapshot();
    if (parsed.value("format").value_or("json") == "text") {
        std::println("noema {}  listen=http://{}:{}  config={}",
                     snap.version, snap.listen_host, snap.listen_port,
                     cfg_path.empty() ? "defaults" : cfg_path.string());
        std::println("channels={} (enabled {})  agents={} (enabled {})  services={}",
                     snap.channel_count, snap.enabled_channels.size(),
                     snap.agent_count, snap.enabled_agents.size(),
                     cfg.services.size());
        return 0;
    }
    auto json = noema::model::to_json(snap);
    if (!json) {
        std::println(std::cerr, "error: {}", json.error());
        return 1;
    }
    std::println("{}", *json);
    return 0;
}

int cmd_doctor(const ParsedArgs& parsed) {
    auto loaded = load_cfg_or_default(parsed, true);
    if (!loaded) {
        std::println(std::cerr, "error: {}", loaded.error());
        return 1;
    }
    auto [cfg_path, cfg] = std::move(*loaded);
    noema::router::Router router{cfg};
    noema::server::ControlServer server{cfg, router};
    auto resp = call_local_api(server, cfg, "GET", "/api/v1/setup/probe");
    if (resp.status != 200) return print_api_error(resp);
    if (parsed.is_flag_set("json")) {
        std::println("{}", resp.body);
        return 0;
    }
    auto probe = noema::model::parse_setup_probe_json(resp.body);
    if (!probe) {
        std::println(std::cerr, "error: {}", probe.error());
        return 1;
    }
    std::println("config:   {}", cfg_path.empty() ? "(defaults, run 'noema init')" : cfg_path.string());
    std::println("xlings:   {}", probe->xlings.available ? probe->xlings.version : "not found");
    std::println("miyu:     {}{}",
                 probe->miyu.host_installed ? probe->miyu.version : "not installed",
                 probe->miyu.host_installed ? (probe->miyu.im_installed ? " (im installed)" : " (im missing)") : "");
    std::println("deepsuki: {} (subos={}, running={}, webui={})",
                 probe->deepsuki.id, probe->deepsuki.subos_exists ? "yes" : "no",
                 probe->deepsuki.running ? "yes" : "no", probe->deepsuki.webui_reachable ? "ok" : "no");
    for (const auto& ag : probe->cli_agents) {
        std::println("agent {:<7} {}", ag.id + ":", ag.installed ? ag.path : "not found");
    }
    std::println("ready:    {}", probe->ready ? "yes" : "no");
    return 0;
}

int run_service_api(
    const ParsedArgs& parsed,
    std::string method,
    std::string target,
    std::string body = {},
    bool require_cfg = true,
    bool parse_list = false,
    bool parse_logs = false) {
    auto loaded = load_cfg_or_default(parsed, !require_cfg);
    if (!loaded) {
        std::println(std::cerr, "error: {}", loaded.error());
        return 1;
    }
    auto [cfg_path, cfg] = std::move(*loaded);
    noema::router::Router router{cfg};
    noema::server::ControlServer server{cfg, router};
    if (!cfg_path.empty() && cfg_path.filename() != "noema.example.json") server.set_config_path(cfg_path);
    auto resp = call_local_api(server, cfg, std::move(method), std::move(target), std::move(body));
    if (resp.status >= 400) return print_api_error(resp);
    if (parse_list) {
        auto states = noema::model::parse_service_states_json(resp.body);
        if (!states) return std::println("{}", resp.body), 0;
        if (states->empty()) {
            std::println("no managed services configured");
            return 0;
        }
        for (const auto& st : *states) {
            std::string peer = st.peer_id.empty() ? "" : (" peer=" + st.peer_id);
            std::string bind = st.bound_mode.empty() ? "" : (" bind=" + st.bound_mode + ":" + st.bound_target);
            std::println("{:<16} {:<8} role={:<12}{}{}",
                         st.id, st.running ? "running" : "stopped", st.role, peer, bind);
        }
        return 0;
    }
    if (parse_logs) {
        if (auto logs = noema::model::parse_service_logs_json(resp.body)) {
            std::print("{}", logs->content);
            return 0;
        }
    }
    std::println("{}", resp.body);
    return 0;
}

int cmd_service_bind(const ParsedArgs& parsed) {
    noema::model::ServiceBindingRequest req{
        .mode = parsed.value("mode").value_or("none"),
        .target = parsed.value("target").value_or(""),
        .reverse_ws_port = parsed.value_as<std::uint16_t>("port").value_or(8301),
        .restart = parsed.is_flag_set("restart"),
    };
    auto body = noema::model::to_json(req);
    if (!body) {
        std::println(std::cerr, "error: {}", body.error());
        return 1;
    }
    return run_service_api(parsed, "PUT", "/api/v1/services/" + parsed.positional(0) + "/binding", std::move(*body));
}

int cmd_config_path(const ParsedArgs& parsed) {
    auto explicit_cfg = parsed.value("config").value_or("");
    auto resolved = noema::model::resolve_config_path(explicit_cfg);
    if (resolved.empty()) {
        std::println("{} (not created)", noema::model::default_user_config_path().string());
        return 0;
    }
    std::println("{}", resolved.string());
    return 0;
}

int cmd_config_show(const ParsedArgs& parsed) {
    auto loaded = load_cfg_or_default(parsed, false);
    if (!loaded) {
        std::println(std::cerr, "error: {}", loaded.error());
        return 1;
    }
    auto json = noema::model::to_json(loaded->second);
    if (!json) {
        std::println(std::cerr, "error: {}", json.error());
        return 1;
    }
    std::println("{}", *json);
    return 0;
}

int cmd_config_validate(const ParsedArgs& parsed) {
    auto loaded = load_cfg_or_default(parsed, false);
    if (!loaded) {
        std::println(std::cerr, "invalid: {}", loaded.error());
        return 1;
    }
    std::println("ok: {}", loaded->first.string());
    return 0;
}

int cmd_subos_check(const ParsedArgs& parsed) {
    auto start_port = parsed.value_as<std::uint16_t>("start-port").value_or(3001);
    noema::subos::Manager mgr;
    auto ver = mgr.version();
    if (!ver) {
        std::println(std::cerr, "xlings unavailable: {}", ver.error());
        return 1;
    }
    std::println("xlings: {}", *ver);
    std::println("next available local port: {}", mgr.allocate_local_port(start_port));
    return 0;
}

int run_subos_api(std::string method, std::string target) {
    noema::model::AppConfig cfg{};
    noema::router::Router router{cfg};
    noema::server::ControlServer server{cfg, router};
    auto resp = server.handle_http_request({.method = std::move(method), .target = std::move(target)});
    if (resp.status >= 400) return print_api_error(resp);
    std::println("{}", resp.body);
    return 0;
}

App build_cli() {
    App app(noema::kName);
    (void)app.version(noema::kVersion)
        .description("Multi-IM and multi-AI Agent bridge")
        .help_options({.groups_as_sections = true, .help_command = true, .layout = HelpLayout::compact})
        .completion({.command = "completions", .entry = "__complete", .group = "Tools"})
        .synonyms({{"up", "serve"}, {"check", "doctor"}, {"uninstall", "service remove"}})
        .option(Option("config").short_name('c').value_hint(ValueHint::file).global()
                    .help("Path to config JSON file"));

    (void)app.subcommand(App("init").group("Start").description("Create a default user config")
        .option(Option("force").help("Overwrite existing config file"))
        .option(Option("port").short_name('p').value_type<std::uint16_t>().level(Level::more)
                    .help("Default HTTP listen port"))
        .option(Option("host").takes_value().level(Level::expert).help("Default HTTP listen host"))
        .example("noema init")
        .related({"serve", "doctor"})
        .action(cmd_init));

    (void)app.subcommand(App("serve").alias("start").group("Start").description("Start web console and runtime")
        .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
        .option(Option("port").short_name('p').value_type<std::uint16_t>().help("Override HTTP listen port"))
        .option(Option("host").takes_value().level(Level::more).help("Override HTTP listen host"))
        .option(Option("require-mention").level(Level::more).help("Require @mention in group chats"))
        .option(Option("workers").short_name('w').value_type<std::size_t>().level(Level::expert)
                    .help("Dispatcher worker thread count"))
        .example("noema serve")
        .example("noema serve --port 8787")
        .related({"init", "status", "service"})
        .action(cmd_serve));

    (void)app.subcommand(App("status").group("Manage").description("Show status JSON or text summary")
        .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
        .option(Option("format").values({"json", "text"}).help("Output format"))
        .example("noema status --format text")
        .related({"serve", "doctor"})
        .action(cmd_status));

    (void)app.subcommand(App("doctor").group("Manage").description("Check backends, xlings, and agents")
        .option(Option("json").help("Print raw probe JSON"))
        .example("noema doctor")
        .related({"init", "service"})
        .action(cmd_doctor));

    App service_cmd("service");
    (void)service_cmd.alias("svc").group("Manage").description("Manage backends and services")
        .subcommand(App("list").alias("ls").description("List configured services")
            .action([](const ParsedArgs& p) { return run_service_api(p, "GET", "/api/v1/services", {}, false, true); }))
        .subcommand(App("start").description("Start a managed service").arg(Arg("id").required())
            .action([](const ParsedArgs& p) { return run_service_api(p, "POST", "/api/v1/services/" + p.positional(0) + "/start"); }))
        .subcommand(App("stop").description("Stop a managed service").arg(Arg("id").required())
            .action([](const ParsedArgs& p) { return run_service_api(p, "POST", "/api/v1/services/" + p.positional(0) + "/stop"); }))
        .subcommand(App("restart").description("Restart a managed service").arg(Arg("id").required())
            .action([](const ParsedArgs& p) { return run_service_api(p, "POST", "/api/v1/services/" + p.positional(0) + "/restart"); }))
        .subcommand(App("logs").description("Tail logs for a service").arg(Arg("id").required())
            .option(Option("lines").short_name('n').value_type<std::size_t>().help("Number of lines"))
            .action([](const ParsedArgs& p) {
                auto lines = p.value_as<std::size_t>("lines").value_or(80);
                return run_service_api(p, "GET", "/api/v1/services/" + p.positional(0) + "/logs?lines=" + std::to_string(lines),
                                       {}, true, false, true);
            }))
        .subcommand(App("bind").level(Level::more).description("Bind service to native or channel")
            .arg(Arg("id").required())
            .option(Option("mode").values({"native", "channel", "none"}).help("Binding mode"))
            .option(Option("target").takes_value().help("Target agent id"))
            .option(Option("port").value_type<std::uint16_t>().help("Reverse WS port"))
            .option(Option("restart").help("Restart after saving"))
            .action(cmd_service_bind))
        .subcommand(App("remove").alias("rm").level(Level::expert).description("Remove service from config")
            .arg(Arg("id").required())
            .action([](const ParsedArgs& p) { return run_service_api(p, "DELETE", "/api/v1/services/" + p.positional(0)); }))
        .example("noema service list")
        .example("noema service restart qq_deepsuki");
    (void)app.subcommand(std::move(service_cmd));

    (void)app.subcommand(App("version").group("Manage").description("Show version and process PID")
        .action(cmd_version));

    App config_cmd("config");
    (void)config_cmd.group("Config").level(Level::more).description("Inspect or validate config JSON")
        .subcommand(App("path").description("Print resolved config path").action(cmd_config_path))
        .subcommand(App("show").description("Print parsed config JSON").action(cmd_config_show))
        .subcommand(App("validate").description("Validate config JSON file").action(cmd_config_validate));
    (void)app.subcommand(std::move(config_cmd));

    (void)app.subcommand(App("subos-check").group("Diagnostics").level(Level::more)
        .description("Check xlings and probe a free port")
        .option(Option("start-port").value_type<std::uint16_t>().help("Starting port for probe"))
        .action(cmd_subos_check));

    App subos_cmd("subos");
    (void)subos_cmd.group("Diagnostics").level(Level::expert).description("Manage xlings SubOS sandboxes")
        .subcommand(App("list").alias("ls").description("List xlings SubOS environments")
            .action([](const ParsedArgs&) { return run_subos_api("GET", "/api/v1/subos"); }))
        .subcommand(App("ps").description("List running SubOS sessions").arg(Arg("name"))
            .action([](const ParsedArgs& p) {
                std::string q = p.positional_count() > 0 ? ("?name=" + p.positional(0)) : "";
                return run_subos_api("GET", "/api/v1/subos/ps" + q);
            }))
        .subcommand(App("logs").description("Tail SubOS exec logs").arg(Arg("name").required())
            .option(Option("lines").short_name('n').value_type<std::size_t>().help("Number of lines"))
            .action([](const ParsedArgs& p) {
                auto lines = p.value_as<std::size_t>("lines").value_or(80);
                return run_subos_api("GET", "/api/v1/subos/" + p.positional(0) + "/logs?lines=" + std::to_string(lines));
            }))
        .subcommand(App("stop").description("Stop a running SubOS session").arg(Arg("name").required())
            .action([](const ParsedArgs& p) { return run_subos_api("POST", "/api/v1/subos/" + p.positional(0) + "/stop"); }));
    (void)app.subcommand(std::move(subos_cmd));

    return app;
}

}  // namespace

int main(int argc, char** argv) {
    if (argc > 0 && argv[0]) {
        g_argv0 = argv[0];
    }
    auto app = build_cli();
    if (argc <= 1) {
        app.print_help(noema::kName);
        return 0;
    }
    return app.run(argc, argv);
}

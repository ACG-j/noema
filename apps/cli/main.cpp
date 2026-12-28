import std;
import noema;
import mcpplibs.cmdline;
import mcpplibs.mwrap.boost.asio;

namespace {

using namespace mcpplibs::cmdline;

constexpr int kSigInt = 2;
constexpr int kSigTerm = 15;

std::filesystem::path resolve_config_path(const ParsedArgs& parsed) {
    if (auto opt = parsed.value("config"); opt && !opt->empty()) {
        return std::filesystem::path{*opt};
    }
    if (parsed.positional_count() > 0 && !parsed.positional(0).empty()) {
        return std::filesystem::path{parsed.positional(0)};
    }
    if (std::filesystem::exists("config/noema.json")) {
        return "config/noema.json";
    }
    return "config/noema.example.json";
}

std::filesystem::path resolve_sessions_path(const std::filesystem::path& cfg_path, const noema::model::AppConfig& cfg) {
    if (!cfg.sessions_file.empty()) {
        return std::filesystem::path{cfg.sessions_file};
    }
    if (cfg_path.filename() == "noema.example.json") {
        return {};
    }
    return cfg_path.parent_path() / "sessions.json";
}

noema::server::RuntimeHooks wire_runtime_hooks(
    noema::runtime::Dispatcher& dispatcher,
    noema::agent::Registry& registry,
    noema::router::Router& router) {
    return noema::server::RuntimeHooks{
        .channel_states = [&dispatcher] { return dispatcher.channel_states(); },
        .connected_channels = [&dispatcher] { return dispatcher.connected_channel_count(); },
        .forward_bridges = [&dispatcher] { return dispatcher.forward_bridge_count(); },
        .on_config_changed = [&dispatcher](const noema::model::AppConfig& next_cfg) {
            return dispatcher.apply_config(next_cfg);
        },
        .on_agent_upserted = [&registry](const noema::model::AgentConfig& ag) {
            return registry.sync_agent(ag);
        },
        .on_agent_removed = [&registry](std::string_view id) {
            (void)registry.remove(id);
        },
        .on_dispatch = [&dispatcher, &registry, &router](const noema::model::DispatchRequest& req) {
            if (!req.agent_id.empty()) {
                std::string channel_key = req.channel_id.empty() ? ("direct:" + req.agent_id) : req.channel_id;
                std::string chat_id = req.chat_id.empty() ? std::string{"console"} : req.chat_id;
                if (req.text == "/new") {
                    router.delete_session_by_key(channel_key + ":" + chat_id);
                    return noema::model::DispatchResponse{
                        .ok = true,
                        .channel_id = std::move(channel_key),
                        .chat_id = std::move(chat_id),
                        .agent_id = req.agent_id,
                        .reply_text = "已开启新对话",
                    };
                }
                auto driver = registry.find_shared(req.agent_id);
                if (!driver) {
                    return noema::model::DispatchResponse{
                        .ok = false,
                        .channel_id = std::move(channel_key),
                        .chat_id = std::move(chat_id),
                        .agent_id = req.agent_id,
                        .error = "agent driver not enabled or registered: " + req.agent_id,
                    };
                }
                auto ag_cfg = registry.find_config(req.agent_id);
                std::string sys_prompt;
                if (ag_cfg && !ag_cfg->persona_file.empty()) {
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
                        .channel_id = channel_key,
                        .chat_id = chat_id,
                        .chat_type = req.chat_type,
                        .sender_id = req.sender_id,
                        .sender_name = req.sender_name,
                        .text = req.text,
                        .mentioned_self = true,
                    },
                });
                if (!reply) {
                    return noema::model::DispatchResponse{
                        .ok = false,
                        .channel_id = std::move(channel_key),
                        .chat_id = std::move(chat_id),
                        .agent_id = req.agent_id,
                        .error = reply.error(),
                    };
                }
                if (!reply->session_id.empty()) {
                    router.update_session(channel_key, chat_id, reply->session_id);
                }
                return noema::model::DispatchResponse{
                    .ok = true,
                    .channel_id = std::move(channel_key),
                    .chat_id = std::move(chat_id),
                    .agent_id = req.agent_id,
                    .session_id = reply->session_id.empty() ? prev_sid : reply->session_id,
                    .reply_text = std::move(reply->text),
                };
            }
            auto res = dispatcher.process_sync(
                noema::model::IncomingMessage{
                    .channel_id = req.channel_id,
                    .chat_id = req.chat_id,
                    .chat_type = req.chat_type,
                    .sender_id = req.sender_id,
                    .sender_name = req.sender_name,
                    .text = req.text,
                    .mentioned_self = req.mentioned_self,
                },
                req.deliver);
            return noema::model::DispatchResponse{
                .ok = res.error.empty() && !res.skipped,
                .skipped = res.skipped,
                .delivered = res.delivered,
                .channel_id = std::move(res.channel_id),
                .chat_id = std::move(res.chat_id),
                .agent_id = std::move(res.agent_id),
                .session_id = std::move(res.session_id),
                .reply_text = std::move(res.reply_text),
                .error = std::move(res.error),
            };
        },
    };
}

int cmd_version(const ParsedArgs&) {
    std::println("{} {} (pid={})", noema::kName, noema::kVersion, noema::process::current_pid());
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
    auto port = mgr.allocate_local_port(start_port);
    std::println("xlings: {}", *ver);
    std::println("next available local port: {}", port);
    return 0;
}

int cmd_status(const ParsedArgs& parsed) {
    auto cfg_path = resolve_config_path(parsed);
    auto cfg = noema::model::load_config_file(cfg_path);
    if (!cfg) {
        std::println(std::cerr, "error: {}", cfg.error());
        return 1;
    }
    noema::router::Router router{*cfg};
    noema::server::ControlServer server{*cfg, router};
    auto json = noema::model::to_json(server.snapshot());
    if (!json) {
        std::println(std::cerr, "error: {}", json.error());
        return 1;
    }
    std::println("{}", *json);
    return 0;
}

int cmd_serve(const ParsedArgs& parsed) {
    auto cfg_path = resolve_config_path(parsed);
    auto cfg = noema::model::load_config_file(cfg_path);
    if (!cfg) {
        std::println(std::cerr, "error: {}", cfg.error());
        return 1;
    }

    if (auto host = parsed.value("host"); host && !host->empty()) {
        cfg->listen_host = *host;
    }
    if (auto port = parsed.value_as<std::uint16_t>("port")) {
        cfg->listen_port = *port;
    }

    auto workers = parsed.value_as<std::size_t>("workers").value_or(2);
    bool require_mention = parsed.is_flag_set("require-mention");

    noema::router::Router router{*cfg};
    if (auto sessions_path = resolve_sessions_path(cfg_path, *cfg); !sessions_path.empty()) {
        if (auto attached = router.attach_sessions_file(sessions_path); !attached) {
            std::println(std::cerr, "[noema] warning: sessions load failed ({}): {}",
                         sessions_path.string(), attached.error());
        }
    }

    noema::agent::Registry registry;
    for (const auto& agent_cfg : cfg->agents) {
        if (!agent_cfg.enabled) continue;
        if (auto reg = registry.register_from_config(agent_cfg); !reg) {
            std::println(std::cerr, "[noema] warning: skip agent '{}': {}", agent_cfg.id, reg.error());
        }
    }

    boost::asio::io_context io{1};
    noema::runtime::Dispatcher dispatcher{
        *cfg,
        router,
        registry,
        noema::runtime::DispatchOptions{
            .worker_threads = std::max<std::size_t>(1, workers),
            .require_mention_in_group = require_mention,
        },
    };

    noema::server::ControlServer server{*cfg, router};
    if (cfg_path.filename() != "noema.example.json") {
        server.set_config_path(cfg_path);
    }

    dispatcher.set_on_complete([&server](noema::runtime::DispatchResult res) {
        noema::model::DispatchResponse evt{
            .ok = res.error.empty() && !res.skipped,
            .skipped = res.skipped,
            .delivered = res.delivered,
            .channel_id = res.channel_id,
            .chat_id = res.chat_id,
            .agent_id = res.command_handled ? std::string{"builtin"} : res.agent_id,
            .session_id = res.session_id,
            .reply_text = res.reply_text,
            .error = res.error,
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

    auto started_channels = dispatcher.start_channels(io, [&server](bool connected, std::string reason) {
        std::println("[noema] channel {}: {}", connected ? "online" : "offline", reason);
        server.log(connected ? "info" : "warn", "channel",
                   std::string{connected ? "online: " : "offline: "} + reason);
        server.broadcast_status();
    });
    if (!started_channels) {
        std::println(std::cerr, "error: {}", started_channels.error());
        return 1;
    }

    server.set_runtime_hooks(wire_runtime_hooks(dispatcher, registry, router));

    auto port = server.start_async(io);
    if (!port) {
        std::println(std::cerr, "error: {}", port.error());
        dispatcher.stop();
        return 1;
    }

    server.log("info", "server",
               "listening on " + cfg->listen_host + ":" + std::to_string(*port) +
                   " (" + std::to_string(*started_channels) + " channel(s), " +
                   std::to_string(dispatcher.forward_bridge_count()) + " forward bridge(s))");
    std::println("[noema] RESTful control plane listening on {}:{} ({} channel(s), {} forward bridge(s))",
                 cfg->listen_host, *port, *started_channels, dispatcher.forward_bridge_count());

    boost::asio::signal_set signals{io};
    boost::system::error_code sig_ec;
    signals.add(kSigInt, sig_ec);
    if (!sig_ec) {
        signals.add(kSigTerm, sig_ec);
    }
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

App build_cli() {
    App app(noema::kName);
    (void)app.version(noema::kVersion)
        .description("Channel-agnostic multi-IM and multi-AI Agent bridge")
        .help_options({.layout = HelpLayout::compact})
        .option(Option("config")
                    .short_name('c')
                    .value_hint(ValueHint::file)
                    .global()
                    .help("Path to config JSON file"));

    (void)app.subcommand(App("serve")
                             .group("Runtime")
                             .description("Start RESTful control plane and channels")
                             .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
                             .option(Option("host").takes_value().help("Override HTTP listen host"))
                             .option(Option("port")
                                         .short_name('p')
                                         .value_type<std::uint16_t>()
                                         .help("Override HTTP listen port"))
                             .option(Option("workers")
                                         .short_name('w')
                                         .value_type<std::size_t>()
                                         .help("Dispatcher worker thread count"))
                             .option(Option("require-mention").help("Only respond in group chats when @mentioned"))
                             .example("noema serve -c config/noema.json --port 8787")
                             .related({"status", "subos-check"})
                             .action(cmd_serve));

    (void)app.subcommand(App("status")
                             .group("Inspect")
                             .description("Print parsed config and routing summary")
                             .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
                             .example("noema status config/noema.example.json")
                             .related({"serve"})
                             .action(cmd_status));

    (void)app.subcommand(App("subos-check")
                             .group("Inspect")
                             .description("Check xlings subos and probe a free port")
                             .option(Option("start-port")
                                         .value_type<std::uint16_t>()
                                         .help("Starting port for local availability probe"))
                             .example("noema subos-check --start-port 3001")
                             .related({"serve"})
                             .action(cmd_subos_check));

    (void)app.subcommand(App("version")
                             .group("Inspect")
                             .description("Show version and current process PID")
                             .example("noema version")
                             .action(cmd_version));

    return app;
}

}  // namespace

int main(int argc, char** argv) {
    auto app = build_cli();
    if (argc <= 1) {
        app.print_help(noema::kName);
        return 0;
    }
    return app.run(argc, argv);
}

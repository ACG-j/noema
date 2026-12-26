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

    dispatcher.set_on_complete([](noema::runtime::DispatchResult res) {
        if (!res.error.empty()) {
            std::println(std::cerr, "[noema] dispatch error ({}:{}): {}", res.channel_id, res.chat_id, res.error);
        } else if (!res.skipped) {
            std::println("[noema] replied ({}:{} via {})", res.channel_id, res.chat_id, res.agent_id);
        }
    });

    auto started_channels = dispatcher.start_channels(io, [](bool connected, std::string reason) {
        std::println("[noema] channel {}: {}", connected ? "online" : "offline", reason);
    });
    if (!started_channels) {
        std::println(std::cerr, "error: {}", started_channels.error());
        return 1;
    }

    noema::server::ControlServer server{*cfg, router};
    auto port = server.start_async(io);
    if (!port) {
        std::println(std::cerr, "error: {}", port.error());
        dispatcher.stop();
        return 1;
    }

    std::println("[noema] RESTful control plane listening on {}:{} ({} channel(s), {} forward bridge(s))",
                 cfg->listen_host, *port, *started_channels, dispatcher.forward_bridge_count());

    boost::asio::signal_set signals{io, kSigInt, kSigTerm};
    signals.async_wait([&](const boost::system::error_code&, int) {
        std::println("[noema] shutting down...");
        server.stop();
        dispatcher.stop_channels();
    });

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

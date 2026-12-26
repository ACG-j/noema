import std;
import noema;
import mcpplibs.mwrap.boost.asio;

namespace {

constexpr int kSigInt = 2;
constexpr int kSigTerm = 15;

void print_usage() {
    std::println("{} v{}", noema::kName, noema::kVersion);
    std::println("Usage:");
    std::println("  noema version                      Show version and process PID");
    std::println("  noema status [config.json]         Print parsed config & routing summary");
    std::println("  noema subos-check                  Check xlings subos availability and local port probe");
    std::println("  noema serve [config.json]          Start async RESTful /api/v1 control plane & channel runtime");
}

std::filesystem::path resolve_config_path(int argc, char** argv, int arg_idx) {
    if (argc > arg_idx) {
        return std::filesystem::path{argv[arg_idx]};
    }
    if (std::filesystem::exists("config/noema.json")) {
        return "config/noema.json";
    }
    return "config/noema.example.json";
}

}  // namespace

int main(int argc, char** argv) {
    std::string_view cmd = argc > 1 ? std::string_view{argv[1]} : "help";

    if (cmd == "help" || cmd == "--help" || cmd == "-h") {
        print_usage();
        return 0;
    }

    if (cmd == "version") {
        std::println("{} {} (pid={})", noema::kName, noema::kVersion, noema::process::current_pid());
        return 0;
    }

    if (cmd == "subos-check") {
        noema::subos::Manager mgr;
        auto ver = mgr.version();
        if (!ver) {
            std::println(std::cerr, "xlings unavailable: {}", ver.error());
            return 1;
        }
        auto port = mgr.allocate_local_port(3001);
        std::println("xlings: {}", *ver);
        std::println("next available local port: {}", port);
        return 0;
    }

    if (cmd == "status") {
        auto cfg_path = resolve_config_path(argc, argv, 2);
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

    if (cmd == "serve") {
        auto cfg_path = resolve_config_path(argc, argv, 2);
        auto cfg = noema::model::load_config_file(cfg_path);
        if (!cfg) {
            std::println(std::cerr, "error: {}", cfg.error());
            return 1;
        }

        noema::router::Router router{*cfg};
        noema::agent::Registry registry;
        for (const auto& agent_cfg : cfg->agents) {
            if (!agent_cfg.enabled) continue;
            if (auto reg = registry.register_from_config(agent_cfg); !reg) {
                std::println(std::cerr, "[noema] warning: skip agent '{}': {}", agent_cfg.id, reg.error());
            }
        }

        boost::asio::io_context io{1};
        noema::runtime::Dispatcher dispatcher{*cfg, router, registry};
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

        std::println("[noema] RESTful control plane listening on {}:{} ({} channel(s) active)",
                     cfg->listen_host, *port, *started_channels);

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

    std::println(std::cerr, "unknown command: {}", cmd);
    print_usage();
    return 2;
}

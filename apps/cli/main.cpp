import std;
import noema;

namespace {

void print_usage() {
    std::println("{} v{}", noema::kName, noema::kVersion);
    std::println("Usage:");
    std::println("  noema version                      Show version and process PID");
    std::println("  noema status [config.json]         Print parsed config & routing summary");
    std::println("  noema subos-check                  Check xlings subos availability and local port probe");
    std::println("  noema serve [config.json]          Start RESTful /api/v1 control plane & Web UI server");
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
        noema::server::ControlServer server{*cfg, router};
        auto res = server.serve_blocking();
        if (!res) {
            std::println(std::cerr, "error: {}", res.error());
            return 1;
        }
        return 0;
    }

    std::println(std::cerr, "unknown command: {}", cmd);
    print_usage();
    return 2;
}

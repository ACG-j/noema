#include <stdlib.h>

import std;
import noema;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

UTest glaze_config_roundtrip{"AppConfig Glaze JSON round-trip", tag{"model"}, [] {
    noema::model::AppConfig cfg{
        .listen_host = "127.0.0.1",
        .listen_port = 8787,
        .web_dist_dir = "apps/web/dist",
        .personas_dir = "config/personas",
        .channels = {
            noema::model::ChannelConfig{
                .id = "qq_1",
                .protocol = "onebot_v11",
                .driver = "deepsuki",
                .subos_name = "qq-deepsuki",
                .endpoint = "ws://127.0.0.1:3001",
                .enabled = true,
            },
        },
        .agents = {
            noema::model::AgentConfig{
                .id = "claude_main",
                .kind = "claude_cli",
                .command = "claude",
                .persona_file = "config/personas/default.SOUL.md",
                .bind_channels = {"qq_1"},
                .enabled = true,
            },
        },
    };

    auto encoded = noema::model::to_json(cfg);
    expect(fatal(encoded.has_value())) << "config encode failed";

    auto decoded = noema::model::parse_config_json(*encoded);
    expect(fatal(decoded.has_value())) << "config decode failed";
    expect(eq(decoded->listen_port, static_cast<std::uint16_t>(8787)));
    expect(eq(decoded->channels.size(), static_cast<std::size_t>(1)));
    expect(eq(decoded->channels[0].driver, std::string{"deepsuki"}));
    expect(eq(decoded->agents.size(), static_cast<std::size_t>(1)));
    expect(eq(decoded->agents[0].kind, std::string{"claude_cli"}));
}};

UTest boost_process_capture{"noema.process captures child stdout", tag{"process"}, [] {
    expect(gt(noema::process::current_pid(), static_cast<std::uint64_t>(0)));
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = "sh",
        .args = {"-c", "printf hello-noema-process"},
    });
    expect(fatal(res.has_value())) << "run_capture failed";
    expect(eq(res->exit_code, 0));
    expect(eq(res->stdout_text, std::string{"hello-noema-process"}));
}};

UTest router_and_agents{"Router resolves bindings and Agent CLI drivers inject system prompt", tag{"router"}, [] {
    noema::model::AppConfig cfg;
    cfg.agents.push_back(noema::model::AgentConfig{
        .id = "claude_main",
        .kind = "claude_cli",
        .command = "claude",
        .subos_name = "agent-claude",
        .bind_channels = {"qq_1"},
        .enabled = true,
    });
    cfg.agents.push_back(noema::model::AgentConfig{
        .id = "codex_main",
        .kind = "codex_cli",
        .command = "codex",
        .bind_channels = {"qq_2"},
        .enabled = true,
    });

    noema::router::Router router{cfg};
    auto resolved = router.resolve_agent("qq_1");
    expect(fatal(resolved.has_value()));
    expect(eq(*resolved, std::string{"claude_main"}));

    auto s1 = router.session_for("qq_1", "group_100");
    auto s2 = router.session_for("qq_1", "group_100");
    expect(eq(s1, s2));

    noema::agent::Registry reg;
    for (const auto& a : cfg.agents) {
        expect(reg.register_from_config(a).has_value());
    }
    auto* claude = reg.find("claude_main");
    expect(fatal(claude != nullptr));
    auto spec = claude->build_command(noema::agent::InvokeContext{
        .session_id = "sess_abc",
        .system_prompt = "You are a concise assistant.",
        .message = noema::model::IncomingMessage{.text = "ping"},
    });
    expect(eq(spec.executable, std::string{"xlings"}));
    expect(gt(spec.args.size(), static_cast<std::size_t>(5)));
}};

UTest restful_v1_control_plane{"RESTful /api/v1 endpoints support CRUD and OneBot channel builder", tag{"server"}, [] {
    auto action_json = noema::channel::build_onebot_send_json(
        noema::model::OutgoingMessage{
            .channel_id = "qq_1",
            .chat_id = "123456",
            .chat_type = "group",
            .text = "pong",
        },
        "deepsuki");
    expect(fatal(action_json.has_value()));
    expect(action_json->contains("send_group_msg"));
    expect(action_json->contains("pong"));

    noema::model::AppConfig cfg;
    cfg.agents.push_back(noema::model::AgentConfig{
        .id = "claude_main",
        .kind = "claude_cli",
        .bind_channels = {"qq_1"},
        .enabled = true,
    });
    noema::router::Router router{cfg};
    (void)router.session_for("qq_1", "g_42");
    noema::server::ControlServer srv{cfg, router};

    auto health = srv.handle_http_request({.method = "GET", .target = "/api/v1/health"});
    expect(eq(health.status, 200u));
    expect(health.body.contains("noema"));

    auto created = srv.handle_http_request({
        .method = "POST",
        .target = "/api/v1/channels",
        .body = R"({"id":"qq_1","protocol":"onebot_v11","driver":"deepsuki","endpoint":"ws://127.0.0.1:3001","enabled":true})",
    });
    expect(eq(created.status, 201u));

    auto fetched = srv.handle_http_request({.method = "GET", .target = "/api/v1/channels/qq_1"});
    expect(eq(fetched.status, 200u));
    expect(fetched.body.contains("deepsuki"));

    auto bindings = srv.handle_http_request({.method = "GET", .target = "/api/v1/bindings"});
    expect(eq(bindings.status, 200u));
    expect(bindings.body.contains("claude_main"));

    auto del_sess = srv.handle_http_request({.method = "DELETE", .target = "/api/v1/sessions/qq_1:g_42"});
    expect(eq(del_sess.status, 204u));

    auto del_ch = srv.handle_http_request({.method = "DELETE", .target = "/api/v1/channels/qq_1"});
    expect(eq(del_ch.status, 204u));

    auto missing = srv.handle_http_request({.method = "GET", .target = "/api/v1/channels/qq_1"});
    expect(eq(missing.status, 404u));
}};

UTest subos_wrap_and_resolve{"noema.subos wraps exec specs and resolves fallback xlings path", tag{"subos"}, [] {
    auto spec = noema::subos::wrap_exec_spec("noema-agent", "dsh", {"--profile", "acp"});
    expect(eq(spec.executable, std::string{"xlings"}));
    expect(fatal(spec.args.size() == 7u));
    expect(eq(spec.args[0], std::string{"subos"}));
    expect(eq(spec.args[1], std::string{"exec"}));
    expect(eq(spec.args[2], std::string{"noema-agent"}));
    expect(eq(spec.args[3], std::string{"--"}));
    expect(eq(spec.args[4], std::string{"dsh"}));
    expect(eq(spec.args[5], std::string{"--profile"}));
    expect(eq(spec.args[6], std::string{"acp"}));

    auto custom = noema::subos::resolve_run_spec(noema::process::RunSpec{
        .executable = "my-custom-bin",
        .args = {"--flag"},
    });
    expect(eq(custom.executable, std::string{"my-custom-bin"}));

    auto resolved_xlings = noema::subos::resolve_xlings_bin("xlings");
    expect(!resolved_xlings.empty());

    auto resolved_spec = noema::subos::resolve_run_spec(spec);
    expect(eq(resolved_spec.executable, resolved_xlings));
}};

UTest capabilities_and_persona_guard{
    "GET /api/v1/capabilities reports generic acp driver metadata and rejects unsupported kinds",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .agents = {
                {.id = "ag_acp", .kind = "acp", .command = "dsh", .args = {"--profile", "acp"}, .enabled = true},
                {.id = "ag_unknown", .kind = "legacy_custom", .enabled = true},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto caps = srv.handle_http_request({.method = "GET", .target = "/api/v1/capabilities"});
        expect(eq(caps.status, 200u));
        expect(caps.body.contains(R"("kind": "acp")"));
        expect(!caps.body.contains("miyu_forward"));
        expect(!caps.body.contains("miyu_cli"));
        expect(!caps.body.contains("dsh_rpc"));
        expect(caps.body.contains("supports_persona_file"));

        auto unknown_get = srv.handle_http_request({.method = "GET", .target = "/api/v1/agents/ag_unknown/persona"});
        expect(eq(unknown_get.status, 400u));
        expect(unknown_get.body.contains("persona_file_unsupported"));

        auto patched = srv.handle_http_request({
            .method = "PATCH",
            .target = "/api/v1/agents/ag_acp",
            .body = R"({"admin_url":"http://127.0.0.1:8300"})",
        });
        expect(eq(patched.status, 200u));
        expect(patched.body.contains("http://127.0.0.1:8300"));
    }};

UTest services_api_probe_and_actions{
    "REST /api/v1/services probes status_file/log_file, executes actions, and rejects invalid subos names",
    tag{"server"},
    [] {
        auto tmp = std::filesystem::temp_directory_path() / "noema_services_test";
        std::filesystem::remove_all(tmp);
        std::filesystem::create_directories(tmp);
        auto status_path = tmp / "status.json";
        auto log_path = tmp / "svc.log";
        {
            std::ofstream ofs(status_path);
            ofs << R"({"running":true,"napcat":{"connected":true,"implementation":"MockPeer","self_id":"12345","version":"1.0"}})";
        }
        {
            std::ofstream ofs(log_path);
            ofs << "line1\nline2\nline3\n";
        }

        noema::model::AppConfig cfg{
            .services = {
                {
                    .id = "mock_svc",
                    .label = "Mock Service",
                    .role = "agent",
                    .kind = "command",
                    .command = "/usr/bin/true",
                    .start_args = {},
                    .status_args = {},
                    .status_file = status_path.string(),
                    .log_file = log_path.string(),
                    .admin_url = "http://127.0.0.1:9999",
                },
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto list = srv.handle_http_request({.method = "GET", .target = "/api/v1/services"});
        expect(eq(list.status, 200u));
        expect(list.body.contains("MockPeer"));
        expect(list.body.contains("12345"));
        expect(list.body.contains(R"("running": true)"));
        expect(list.body.contains(R"("peer_connected": true)"));

        auto logs = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/mock_svc/logs?lines=2"});
        expect(eq(logs.status, 200u));
        expect(logs.body.contains("line2"));
        expect(logs.body.contains("line3"));
        expect(!logs.body.contains("line1"));

        auto unconf = srv.handle_http_request({.method = "POST", .target = "/api/v1/services/mock_svc/restart"});
        expect(eq(unconf.status, 500u));
        expect(unconf.body.contains("service_action_failed"));

        auto bad_subos = srv.handle_http_request({.method = "GET", .target = "/api/v1/subos/-bad/config"});
        expect(eq(bad_subos.status, 400u));
        expect(bad_subos.body.contains("invalid_subos_name"));

        std::filesystem::remove_all(tmp);
    }};

UTest setup_and_backend_guard{
    "REST /api/v1/setup/status, /probe, and backend proxy guards behave fail-fast",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .services = {
                {
                    .id = "plain_svc",
                    .label = "Plain",
                    .role = "channel",
                    .kind = "command",
                },
                {
                    .id = "wb_svc",
                    .label = "WebUI",
                    .role = "channel",
                    .kind = "command",
                    .backend_kind = "onebot_webui",
                    .backend_url = "http://127.0.0.1:6099",
                },
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto list = srv.handle_http_request({.method = "GET", .target = "/api/v1/services"});
        expect(eq(list.status, 200u));
        expect(list.body.contains(R"("has_backend": true)"));

        auto unsupported = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/plain_svc/backend/status"});
        expect(eq(unsupported.status, 400u));
        expect(unsupported.body.contains("backend_unsupported"));

        auto unknown_route = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/wb_svc/backend/nope"});
        expect(eq(unknown_route.status, 404u));

        auto status = srv.handle_http_request({.method = "GET", .target = "/api/v1/setup/status"});
        expect(eq(status.status, 200u));
        expect(status.body.contains(R"("running": false)"));

        auto bad_mode = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/setup/apply",
            .body = R"({"default_agent":"miyu","miyu_mode":"invalid"})",
        });
        expect(eq(bad_mode.status, 400u));
        expect(bad_mode.body.contains("invalid_miyu_mode"));
    }};

UTest service_multi_instance_and_binding{
    "Multi-instance OneBot backends support attach, independent native/channel binding, and unregister",
    tag{"server"},
    [] {
        auto tmp = std::filesystem::temp_directory_path() / "noema-multi-inst-test";
        std::filesystem::remove_all(tmp);
        std::filesystem::create_directories(tmp);
        auto cfg_path = tmp / "config.json";
        {
            std::ofstream ofs(cfg_path, std::ios::binary);
            ofs << R"({"onebot":{"endpoints":[{"name":"main","type":"http_ws","host":"0.0.0.0","port":5700,"access_token":"tok123"},{"name":"miyu","type":"reverse_ws","enabled":false,"url":"ws://127.0.0.1:8301/ws","access_token":"tok123"}]}})";
        }

        noema::model::AppConfig cfg{
            .agents = {
                {.id = "dsh", .kind = "acp", .command = "dsh", .args = {"--profile", "acp"}, .enabled = true},
            },
            .services = {
                {.id = "native_mock", .label = "Native Mock", .role = "native_agent", .kind = "command"},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto created = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/services",
            .body = std::string{R"({"id":"qq_alt","label":"QQ 小号","mode":"attach","backend_url":"http://127.0.0.1:6100","backend_config_file":")"} +
                    cfg_path.string() + R"("})",
        });
        expect(eq(created.status, 201u));
        expect(created.body.contains("qq_alt"));

        auto dup = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/services",
            .body = R"({"id":"qq_alt","mode":"attach","backend_url":"http://127.0.0.1:6100"})",
        });
        expect(eq(dup.status, 409u));

        // Bind to native_mock (enables reverse_ws in temp config.json and preserves access_token)
        auto bind_native = srv.handle_http_request({
            .method = "PUT",
            .target = "/api/v1/services/qq_alt/binding",
            .body = R"({"mode":"native","target":"native_mock","reverse_ws_port":8305})",
        });
        expect(eq(bind_native.status, 200u));
        expect(bind_native.body.contains(R"("bound_mode": "native")"));
        expect(bind_native.body.contains(R"("restart_required": true)"));
        {
            std::ifstream ifs(cfg_path, std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            expect(raw.contains("ws://127.0.0.1:8305/ws"));
            expect(raw.contains(R"("enabled": true)"));
            expect(raw.contains("tok123"));
        }

        // Rebind to bridged agent dsh (disables reverse_ws, creates/enables channel qq_alt, binds dsh)
        auto bind_ch = srv.handle_http_request({
            .method = "PUT",
            .target = "/api/v1/services/qq_alt/binding",
            .body = R"({"mode":"channel","target":"dsh","endpoint":"ws://127.0.0.1:5702"})",
        });
        expect(eq(bind_ch.status, 200u));
        expect(bind_ch.body.contains(R"("bound_mode": "channel")"));
        expect(bind_ch.body.contains(R"("bound_target": "dsh")"));
        {
            std::ifstream ifs(cfg_path, std::ios::binary);
            std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
            expect(raw.contains(R"("enabled": false)"));
        }
        auto channels = srv.handle_http_request({.method = "GET", .target = "/api/v1/channels"});
        expect(channels.body.contains("qq_alt"));
        expect(channels.body.contains("ws://127.0.0.1:5702"));
        auto bindings = srv.handle_http_request({.method = "GET", .target = "/api/v1/bindings"});
        expect(bindings.body.contains("qq_alt"));
        expect(bindings.body.contains("dsh"));

        // Clear binding
        auto bind_none = srv.handle_http_request({
            .method = "PUT",
            .target = "/api/v1/services/qq_alt/binding",
            .body = R"({"mode":"none"})",
        });
        expect(eq(bind_none.status, 200u));
        auto del = srv.handle_http_request({.method = "DELETE", .target = "/api/v1/services/qq_alt"});
        expect(eq(del.status, 204u));
        auto gone = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_alt"});
        expect(eq(gone.status, 404u));

        std::filesystem::remove_all(tmp);
    }};

UTest versions_api_guards_and_codec{
    "REST /api/v1/versions guards and JSON codecs behave fail-fast", tag{"server"}, [] {
        noema::model::AppConfig cfg{};
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto wrong_method = srv.handle_http_request({.method = "POST", .target = "/api/v1/versions"});
        expect(eq(wrong_method.status, 405u));

        auto unknown_comp = srv.handle_http_request({.method = "POST", .target = "/api/v1/versions/nope/update", .body = "{}"});
        expect(eq(unknown_comp.status, 404u));

        auto bad_json = srv.handle_http_request({.method = "POST", .target = "/api/v1/versions/miyu/update", .body = "{bad"});
        expect(eq(bad_json.status, 400u));

        auto get_only = srv.handle_http_request({.method = "GET", .target = "/api/v1/versions/miyu/update"});
        expect(eq(get_only.status, 405u));

        auto parsed = noema::model::parse_version_update_json(R"({"refresh_index":false,"upgrade_plugins":true})");
        expect(parsed.has_value());
        expect(!parsed->refresh_index);
        expect(parsed->upgrade_plugins);
        expect(parsed->restart_after_update);

        noema::model::VersionsSnapshot snap{
            .components = {
                {
                    .id = "deepsuki",
                    .label = "DeepSuki QQNT",
                    .source = "xlings",
                    .installed = true,
                    .current_version = "0.4.1",
                    .latest_version = "0.4.2",
                    .update_available = true,
                    .can_auto_update = true,
                },
            },
            .checked_at_ms = 123456,
        };
        auto encoded = noema::model::to_json(snap);
        expect(encoded.has_value());
        expect(encoded->contains(R"("latest_version": "0.4.2")"));
        expect(encoded->contains(R"("update_available": true)"));
    }};

UTest prereq_and_runtime_upgrade_guards{
    "SetupProbe exposes subos_prereq/miyu xlings fields and upgrade-runtime guards invalid targets",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .services = {
                {.id = "miyu_im", .label = "Miyu IM", .role = "native_agent", .kind = "command"},
                {.id = "qq_unmounted", .label = "QQ", .role = "channel", .kind = "systemd_user",
                 .backend_kind = "onebot_webui", .backend_url = "http://127.0.0.1:6199"},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto probe_resp = srv.handle_http_request({.method = "GET", .target = "/api/v1/setup/probe"});
        expect(eq(probe_resp.status, 200u));
        auto parsed_probe = noema::model::parse_setup_probe_json(probe_resp.body);
        expect(parsed_probe.has_value());
        expect(probe_resp.body.contains(R"("subos_prereq")"));
        expect(probe_resp.body.contains(R"("miyu_available")"));
        expect(probe_resp.body.contains(R"("install_source")"));

        auto wrong_method = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_unmounted/upgrade-runtime"});
        expect(eq(wrong_method.status, 405u));

        auto unsupported = srv.handle_http_request({.method = "POST", .target = "/api/v1/services/miyu_im/upgrade-runtime", .body = "{}"});
        expect(eq(unsupported.status, 400u));
        expect(unsupported.body.contains("unsupported_service"));

        auto unmounted = srv.handle_http_request({.method = "POST", .target = "/api/v1/services/qq_unmounted/upgrade-runtime", .body = "{}"});
        expect(eq(unmounted.status, 400u));
        expect(unmounted.body.contains("runtime_binary_not_found"));

        auto req_parsed = noema::model::parse_runtime_upgrade_json(R"({"version":"0.4.2","restart":false})");
        expect(req_parsed.has_value());
        expect(eq(req_parsed->version, std::string{"0.4.2"}));
        expect(!req_parsed->restart);
    }};

UTest fedora_subos_compat_helpers{
    "detect_host_ca_mounts handles Arch/Debian and Fedora/RHEL layouts and format_subos_net_error flags SELinux pasta denial",
    tag{"server"},
    [] {
        namespace fs = std::filesystem;
        auto tmp = fs::temp_directory_path() / "noema-ca-mounts-test";
        std::error_code ec;
        fs::remove_all(tmp, ec);

        fs::create_directories(tmp / "etc" / "pki" / "ca-trust");
        auto fedora_mounts = noema::server::detect_host_ca_mounts(tmp);
        expect(eq(fedora_mounts.size(), std::size_t{2}));
        expect(eq(fedora_mounts[0], std::string{"--mount"}));
        expect(eq(fedora_mounts[1], std::string{"/etc/pki/ca-trust:/etc/pki/ca-trust:ro"}));

        fs::create_directories(tmp / "etc" / "ca-certificates");
        auto both_mounts = noema::server::detect_host_ca_mounts(tmp);
        expect(eq(both_mounts.size(), std::size_t{4}));
        expect(eq(both_mounts[1], std::string{"/etc/ca-certificates:/etc/ca-certificates:ro"}));
        expect(eq(both_mounts[3], std::string{"/etc/pki/ca-trust:/etc/pki/ca-trust:ro"}));
        fs::remove_all(tmp, ec);

        const std::string raw =
            "[xlings:subos] net=nat: pasta could not set up the network "
            "(pasta could not join the namespace's network: netns dir open: Permission denied, exiting)";
        auto formatted = noema::server::format_subos_net_error(raw);
        expect(formatted.starts_with(raw));
        expect(formatted.contains("SELinux"));
        expect(formatted.contains("本机模式"));

        auto plain = noema::server::format_subos_net_error("network timeout");
        expect(eq(plain, std::string{"network timeout"}));

        expect(noema::server::is_miyu_im_status_starting("Connect Messaging is starting"));
        expect(noema::server::is_miyu_im_status_starting("接入通讯平台正在启动"));
        expect(!noema::server::is_miyu_im_status_starting("Connect Messaging is running"));
        expect(!noema::server::is_miyu_im_status_starting("接入通讯平台正在运行（进程 27）"));
    }};

UTest subos_miyu_home_and_publish_helpers{
    "miyu_home_for resolves private neutral home/user/.miyu and read_miyu_im_publish_specs reads config ports",
    tag{"server"},
    [] {
        namespace fs = std::filesystem;
        auto prev_xh = std::getenv("XLINGS_HOME");
        std::string saved_xh = prev_xh ? prev_xh : "";
        auto tmp_xh = fs::temp_directory_path() / "noema-subos-miyu-home-test";
        std::error_code ec;
        fs::remove_all(tmp_xh, ec);
        auto cfg_dir = tmp_xh / "subos" / "noema-miyu" / "home" / "user" / ".miyu" / "etc";
        fs::create_directories(cfg_dir);
        {
            std::ofstream ofs(cfg_dir / "config.toml");
            ofs << "[im.qq]\nhosts = [\"0.0.0.0\"]\nports = [8401]\n";
        }
        setenv("XLINGS_HOME", tmp_xh.c_str(), 1);
        auto mh = noema::server::miyu_home_for("noema-miyu");
        expect(eq(mh.string(), (tmp_xh / "subos" / "noema-miyu" / "home" / "user" / ".miyu").string()));

        auto pub = noema::server::read_miyu_im_publish_specs("noema-miyu", "http://127.0.0.1:8402", 8301);
        expect(eq(pub.size(), std::size_t{2}));
        expect(eq(pub[0], std::string{"127.0.0.1/8401:8401"}));
        expect(eq(pub[1], std::string{"127.0.0.1/8402:8402"}));

        if (prev_xh) setenv("XLINGS_HOME", saved_xh.c_str(), 1);
        else unsetenv("XLINGS_HOME");
        fs::remove_all(tmp_xh, ec);
    }};

UTest service_admin_url_endpoint{
    "GET /api/v1/services/{id}/admin-url handles static urls, missing urls, and method guards",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .services = {
                {.id = "qq_web", .label = "QQ Web", .role = "channel", .kind = "systemd_user",
                 .admin_url = "http://127.0.0.1:6099"},
                {.id = "qq_bare", .label = "QQ Bare", .role = "channel", .kind = "systemd_user"},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto ok = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_web/admin-url"});
        expect(eq(ok.status, 200u));
        expect(ok.body.contains(R"("url":"http://127.0.0.1:6099")"));
        expect(ok.body.contains(R"("dynamic":false)"));

        auto miss = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_bare/admin-url"});
        expect(eq(miss.status, 404u));
        expect(miss.body.contains("admin_url_unavailable"));

        auto bad_method = srv.handle_http_request({.method = "POST", .target = "/api/v1/services/qq_web/admin-url"});
        expect(eq(bad_method.status, 405u));
    }};

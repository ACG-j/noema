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

UTest boost_process_capture{"Boost.Process v2 captures child stdout", tag{"process"}, [] {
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
    "GET /api/v1/capabilities reports driver metadata and persona endpoint rejects unsupported kinds",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .agents = {
                {.id = "ag_dsh", .kind = "dsh_rpc", .enabled = true},
                {.id = "ag_miyu_cli", .kind = "miyu_cli", .enabled = true},
                {.id = "ag_miyu_fwd", .kind = "miyu_forward", .enabled = true},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto caps = srv.handle_http_request({.method = "GET", .target = "/api/v1/capabilities"});
        expect(eq(caps.status, 200u));
        expect(caps.body.contains("dsh_rpc"));
        expect(caps.body.contains("miyu_forward"));
        expect(caps.body.contains("supports_persona_file"));

        auto cli_get = srv.handle_http_request({.method = "GET", .target = "/api/v1/agents/ag_miyu_cli/persona"});
        expect(eq(cli_get.status, 400u));
        expect(cli_get.body.contains("persona_file_unsupported"));

        auto fwd_put = srv.handle_http_request({
            .method = "PUT",
            .target = "/api/v1/agents/ag_miyu_fwd/persona",
            .body = R"({"content":"should fail"})",
        });
        expect(eq(fwd_put.status, 400u));
        expect(fwd_put.body.contains("persona_file_unsupported"));

        auto patched = srv.handle_http_request({
            .method = "PATCH",
            .target = "/api/v1/agents/ag_miyu_fwd",
            .body = R"({"admin_url":"http://127.0.0.1:8300"})",
        });
        expect(eq(patched.status, 200u));
        expect(patched.body.contains("http://127.0.0.1:8300"));
    }};

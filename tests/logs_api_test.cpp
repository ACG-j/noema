import std;
import noema;
import mcpplibs.mtest;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

using namespace mcpplibs::mtest;
namespace net = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

namespace {

class TinyDriver final : public noema::agent::Driver {
public:
    std::string_view kind() const noexcept override { return "claude_cli"; }

    noema::process::RunSpec build_command(const noema::agent::InvokeContext&) const override {
        return noema::process::RunSpec{.executable = "mock"};
    }

    std::expected<noema::agent::InvokeReply, std::string> invoke(const noema::agent::InvokeContext& ctx) override {
        return noema::agent::InvokeReply{
            .text = "ok:" + ctx.message.text,
            .session_id = "sid_log_test",
        };
    }
};

}  // namespace

UTest log_buffer_ring_capacity_and_filters{
    "LogBuffer enforces ring capacity, monotonic seq, after_seq, limit, level filter, and clear",
    tag{"server"},
    [] {
        noema::server::LogBuffer buf{3};
        expect(eq(buf.capacity(), static_cast<std::size_t>(3)));
        expect(eq(buf.size(), static_cast<std::size_t>(0)));

        auto s1 = buf.push("info", "server", "first");
        auto s2 = buf.push("warn", "channel", "second");
        auto s3 = buf.push("error", "dispatcher", "third");
        auto s4 = buf.push("info", "control", "fourth");

        expect(eq(s1, static_cast<std::uint64_t>(1)));
        expect(eq(s4, static_cast<std::uint64_t>(4)));
        expect(eq(buf.size(), static_cast<std::size_t>(3)));

        // Oldest entry ("first", seq=1) must have been evicted.
        auto all = buf.list(0, 10);
        expect(fatal(all.size() == 3u));
        expect(eq(all[0].seq, static_cast<std::uint64_t>(2)));
        expect(eq(all[0].message, std::string{"second"}));
        expect(eq(all[2].seq, static_cast<std::uint64_t>(4)));
        expect(eq(all[2].message, std::string{"fourth"}));

        // Incremental after_seq=2 returns seq 3 and 4.
        auto inc = buf.list(2, 10);
        expect(fatal(inc.size() == 2u));
        expect(eq(inc[0].seq, static_cast<std::uint64_t>(3)));
        expect(eq(inc[1].seq, static_cast<std::uint64_t>(4)));

        // Limit keeps the latest N matching entries.
        auto tail1 = buf.list(0, 1);
        expect(fatal(tail1.size() == 1u));
        expect(eq(tail1[0].seq, static_cast<std::uint64_t>(4)));

        // Level filter matches only errors.
        auto errs = buf.list(0, 10, "error");
        expect(fatal(errs.size() == 1u));
        expect(eq(errs[0].message, std::string{"third"}));

        // Clear empties entries but sequence continues monotonically.
        buf.clear();
        expect(eq(buf.size(), static_cast<std::size_t>(0)));
        auto s5 = buf.push("info", "server", "after clear");
        expect(eq(s5, static_cast<std::uint64_t>(5)));
    }};

UTest rest_logs_and_encoded_session_delete{
    "REST /api/v1/logs streams mutation/dispatch logs with query filters and /api/v1/sessions decodes %3A keys",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .channels = {
                noema::model::ChannelConfig{
                    .id = "qq_log",
                    .endpoint = "ws://127.0.0.1:39005",
                    .enabled = true,
                },
            },
            .agents = {
                noema::model::AgentConfig{
                    .id = "ag_log",
                    .kind = "claude_cli",
                    .bind_channels = {"qq_log"},
                    .enabled = true,
                },
            },
        };

        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        expect(fatal(registry.register_driver("ag_log", std::make_unique<TinyDriver>(), cfg.agents[0]).has_value()));

        noema::runtime::Dispatcher dispatcher{cfg, router, registry, {.worker_threads = 1}};
        noema::server::ControlServer srv{cfg, router};
        srv.set_runtime_hooks(noema::server::RuntimeHooks{
            .on_dispatch = [&](const noema::model::DispatchRequest& req) {
                auto r = dispatcher.process_sync(
                    noema::model::IncomingMessage{
                        .channel_id = req.channel_id,
                        .chat_id = req.chat_id,
                        .chat_type = req.chat_type,
                        .text = req.text,
                        .mentioned_self = req.mentioned_self,
                    },
                    req.deliver);
                return noema::model::DispatchResponse{
                    .ok = r.error.empty() && !r.skipped,
                    .skipped = r.skipped,
                    .delivered = r.delivered,
                    .channel_id = std::move(r.channel_id),
                    .chat_id = std::move(r.chat_id),
                    .agent_id = std::move(r.agent_id),
                    .session_id = std::move(r.session_id),
                    .reply_text = std::move(r.reply_text),
                    .error = std::move(r.error),
                };
            },
        });

        srv.log("warn", "channel", "sample offline warning");

        // Trigger dispatch -> creates session "qq_log:chat_9" and writes info log.
        auto disp = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/messages/dispatch",
            .body = R"({"channel_id":"qq_log","chat_id":"chat_9","text":"ping logs"})",
        });
        expect(eq(disp.status, 200u));
        expect(router.find_session("qq_log", "chat_9").has_value());

        // Browser-style percent-encoded key ("qq_log%3Achat_9") must delete the session.
        auto del_sess = srv.handle_http_request({
            .method = "DELETE",
            .target = "/api/v1/sessions/qq_log%3Achat_9",
        });
        expect(eq(del_sess.status, 204u));
        expect(!router.find_session("qq_log", "chat_9").has_value());

        // GET /api/v1/logs returns all 3 entries (warn + dispatch + session reset).
        auto all_logs = srv.handle_http_request({
            .method = "GET",
            .target = "/api/v1/logs?limit=20",
        });
        expect(eq(all_logs.status, 200u));
        expect(all_logs.body.contains("sample offline warning"));
        expect(all_logs.body.contains("qq_log:chat_9"));
        expect(all_logs.body.contains("session reset: qq_log:chat_9"));

        // Filter by level=warn only returns the warning.
        auto warn_logs = srv.handle_http_request({
            .method = "GET",
            .target = "/api/v1/logs?level=warn",
        });
        expect(eq(warn_logs.status, 200u));
        expect(warn_logs.body.contains("sample offline warning"));
        expect(!warn_logs.body.contains("session reset"));

        // DELETE /api/v1/logs clears buffer.
        auto clear_res = srv.handle_http_request({.method = "DELETE", .target = "/api/v1/logs"});
        expect(eq(clear_res.status, 204u));
        auto empty_logs = srv.handle_http_request({.method = "GET", .target = "/api/v1/logs"});
        expect(eq(empty_logs.status, 200u));
        expect(eq(empty_logs.body, std::string{"[]"}));
    }};

UTest logging_redaction_rotation_and_diagnostics{
    "ControlServer redacts secrets, escapes ANSI/control chars, rotates log files, and exposes sanitized diagnostics",
    tag{"server"},
    [] {
        auto tmp_dir = std::filesystem::temp_directory_path() / "noema_diag_log_test";
        std::error_code ec;
        std::filesystem::remove_all(tmp_dir, ec);
        std::filesystem::create_directories(tmp_dir, ec);
        auto log_path = tmp_dir / "noema.log";

        noema::model::AppConfig cfg{
            .api_token = "SUPER_SECRET_API_TOKEN",
            .channels = {
                noema::model::ChannelConfig{
                    .id = "ch_diag",
                    .endpoint = "ws://127.0.0.1:39001",
                    .access_token = "SUPER_SECRET_CHANNEL_TOKEN",
                    .enabled = true,
                },
            },
            .services = {
                noema::model::ManagedServiceConfig{
                    .id = "svc_diag",
                    .label = "Mock Backend",
                    .role = "channel",
                    .backend_kind = "onebot_webui",
                    .backend_url = "http://127.0.0.1:65432",
                    .backend_env_file = (tmp_dir / "env").string(),
                },
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};
        srv.attach_log_file(log_path, 220);

        srv.log("error", "setup",
                "Bearer tok12345 DEEPSUKI_WEBUI_PASSWORD=pw999 \x1b[31mboom\x1b[0m line1");
        srv.log("warn", "backend", "token=abcDEF unreachable on svc_diag");
        srv.log("info", "control", "normal info line for rotation padding 12345678901234567890");

        // Secret redaction + source/query filtering
        auto filtered = srv.handle_http_request({
            .method = "GET",
            .target = "/api/v1/logs?source=setup&q=BOOM",
            .authorization = "Bearer SUPER_SECRET_API_TOKEN",
        });
        expect(eq(filtered.status, 200u));
        expect(filtered.body.contains("[REDACTED]"));
        expect(!filtered.body.contains("tok12345"));
        expect(!filtered.body.contains("pw999"));
        expect(!filtered.body.contains("\x1b"));

        // Log file persistence and rotation (.1 created)
        expect(std::filesystem::exists(log_path));
        auto rotated = log_path;
        rotated += ".1";
        expect(std::filesystem::exists(rotated));

        // Diagnostics endpoint omits raw secrets and includes request_id on errors
        auto diag = srv.handle_http_request({
            .method = "GET",
            .target = "/api/v1/diagnostics",
            .authorization = "Bearer SUPER_SECRET_API_TOKEN",
        });
        expect(eq(diag.status, 200u));
        expect(diag.body.contains(R"("api_token_set": true)"));
        expect(diag.body.contains(R"("access_token_set": true)"));
        expect(!diag.body.contains("SUPER_SECRET_API_TOKEN"));
        expect(!diag.body.contains("SUPER_SECRET_CHANNEL_TOKEN"));
        expect(!diag.body.contains("tok12345"));
        expect(!diag.body.contains("abcDEF"));

        // Error response carries request_id and valid JSON even with control chars in input
        auto err_resp = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/channels",
            .body = R"({"id":""})",
            .authorization = "Bearer SUPER_SECRET_API_TOKEN",
        });
        expect(eq(err_resp.status, 400u));
        expect(err_resp.body.contains(R"("request_id":"req-)"));
        expect(!err_resp.request_id.empty());

        std::filesystem::remove_all(tmp_dir, ec);
    }};

UTest events_ws_stream_and_426{
    "WS /api/v1/events rejects plain HTTP with 426 and streams hello, log, dispatch, and status frames",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .listen_host = "127.0.0.1",
            .listen_port = 0,
            .channels = {
                noema::model::ChannelConfig{
                    .id = "ch_ws",
                    .endpoint = "ws://127.0.0.1:39009",
                    .enabled = true,
                },
            },
            .agents = {
                noema::model::AgentConfig{
                    .id = "ag_ws",
                    .kind = "claude_cli",
                    .bind_channels = {"ch_ws"},
                    .enabled = true,
                },
            },
        };

        auto tmp_dir = std::filesystem::temp_directory_path() / "noema_ws_persona_test";
        std::error_code fs_ec;
        std::filesystem::remove_all(tmp_dir, fs_ec);
        std::filesystem::create_directories(tmp_dir, fs_ec);
        cfg.personas_dir = tmp_dir.string();

        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        expect(fatal(registry.register_driver("ag_ws", std::make_unique<TinyDriver>(), cfg.agents[0]).has_value()));
        noema::runtime::Dispatcher dispatcher{cfg, router, registry, {.worker_threads = 1}};
        noema::server::ControlServer srv{cfg, router};
        srv.set_runtime_hooks(noema::server::RuntimeHooks{
            .on_dispatch = [&](const noema::model::DispatchRequest& req) {
                auto r = dispatcher.process_sync(
                    noema::model::IncomingMessage{
                        .channel_id = req.channel_id,
                        .chat_id = req.chat_id,
                        .chat_type = req.chat_type,
                        .text = req.text,
                        .mentioned_self = req.mentioned_self,
                    },
                    req.deliver);
                return noema::model::DispatchResponse{
                    .ok = r.error.empty() && !r.skipped,
                    .skipped = r.skipped,
                    .delivered = r.delivered,
                    .channel_id = std::move(r.channel_id),
                    .chat_id = std::move(r.chat_id),
                    .agent_id = std::move(r.agent_id),
                    .session_id = std::move(r.session_id),
                    .reply_text = std::move(r.reply_text),
                    .error = std::move(r.error),
                };
            },
        });

        // Plain HTTP GET without Upgrade headers must return 426.
        auto plain = srv.handle_http_request({.method = "GET", .target = "/api/v1/events"});
        expect(eq(plain.status, 426u));
        expect(plain.body.contains("upgrade_required"));

        // Non-GET must return 405.
        auto bad_method = srv.handle_http_request({.method = "POST", .target = "/api/v1/events"});
        expect(eq(bad_method.status, 405u));

        // Persona PUT error check: unwritable config path must return 500 instead of swallowing error.
        srv.set_config_path("/proc/nonexistent_noema_dir/noema.json");
        auto persona_res = srv.handle_http_request({
            .method = "PUT",
            .target = "/api/v1/agents/ag_ws/persona",
            .body = R"({"agent_id":"ag_ws","path":"","content":"hello soul"})",
        });
        expect(eq(persona_res.status, 500u));
        expect(persona_res.body.contains("persona_commit_failed"));
        std::error_code rm_ec;
        std::filesystem::remove_all(tmp_dir, rm_ec);
        srv.set_config_path({});

        net::io_context io{1};
        auto port = srv.start_async(io);
        expect(fatal(port.has_value())) << (port ? "" : port.error());
        std::jthread server_thread([&io] { io.run(); });

        net::io_context client_io{1};
        websocket::stream<tcp::socket> ws{client_io};
        beast::error_code ec;
        ws.next_layer().connect(tcp::endpoint{net::ip::make_address("127.0.0.1"), *port}, ec);
        expect(fatal(!ec)) << ec.message();
        ws.handshake("127.0.0.1:" + std::to_string(*port), "/api/v1/events", ec);
        expect(fatal(!ec)) << ec.message();

        auto read_frame = [&]() -> std::string {
            beast::flat_buffer buf;
            beast::error_code rec;
            ws.read(buf, rec);
            expect(fatal(!rec)) << rec.message();
            return beast::buffers_to_string(buf.data());
        };

        auto hello = read_frame();
        expect(hello.contains(R"("type":"hello")"));
        expect(hello.contains("ch_ws"));

        srv.log("info", "ws_test", "live log pushed");
        auto log_frame = read_frame();
        expect(log_frame.contains(R"("type":"log")"));
        expect(log_frame.contains("live log pushed"));

        auto disp = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/messages/dispatch",
            .body = R"({"channel_id":"ch_ws","chat_id":"u_ws","text":"ws-ping"})",
        });
        expect(eq(disp.status, 200u));

        bool saw_dispatch_log = false;
        bool saw_dispatch = false;
        bool saw_status = false;
        for (int i = 0; i < 4 && !(saw_dispatch && saw_status); ++i) {
            auto frame = read_frame();
            if (frame.contains(R"("type":"log")") && frame.contains("ch_ws:u_ws")) saw_dispatch_log = true;
            if (frame.contains(R"("type":"dispatch")") && frame.contains("ok:ws-ping")) saw_dispatch = true;
            if (frame.contains(R"("type":"status")")) saw_status = true;
        }
        expect(saw_dispatch_log);
        expect(saw_dispatch);
        expect(saw_status);

        ws.close(websocket::close_code::normal, ec);
        srv.stop();
        server_thread.join();
    }};

UTest control_plane_auth_and_cors{
    "ControlServer enforces api_token on HTTP/WS endpoints and tightens CORS origins",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .listen_host = "127.0.0.1",
            .listen_port = 0,
            .api_token = "s3cr3t-tok",
            .cors_origins = {"https://console.example"},
            .channels = {
                noema::model::ChannelConfig{
                    .id = "ch_auth",
                    .endpoint = "wss://127.0.0.1:39443/ws",
                    .enabled = false,
                },
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        // Public health probe remains accessible without token.
        auto health = srv.handle_http_request({.method = "GET", .target = "/api/v1/health"});
        expect(eq(health.status, 200u));

        // OPTIONS preflight allowed; matching Origin reflected, unknown Origin omitted.
        auto opt_ok = srv.handle_http_request({
            .method = "OPTIONS",
            .target = "/api/v1/channels",
            .origin = "https://console.example",
        });
        expect(eq(opt_ok.status, 204u));
        expect(opt_ok.allow_origin.has_value() && *opt_ok.allow_origin == "https://console.example");

        auto opt_bad = srv.handle_http_request({
            .method = "OPTIONS",
            .target = "/api/v1/channels",
            .origin = "https://evil.example",
        });
        expect(eq(opt_bad.status, 204u));
        expect(!opt_bad.allow_origin.has_value());

        // Missing or wrong token returns 401.
        auto unauth = srv.handle_http_request({.method = "GET", .target = "/api/v1/channels"});
        expect(eq(unauth.status, 401u));
        auto wrong = srv.handle_http_request({
            .method = "GET",
            .target = "/api/v1/channels",
            .authorization = "Bearer wrong",
        });
        expect(eq(wrong.status, 401u));

        // Valid Bearer token succeeds.
        auto ok = srv.handle_http_request({
            .method = "GET",
            .target = "/api/v1/channels",
            .authorization = "Bearer s3cr3t-tok",
        });
        expect(eq(ok.status, 200u));
        expect(ok.body.contains("ch_auth"));

        // Live WS /api/v1/events rejects unauthenticated handshake with 401 and accepts ?token=.
        net::io_context io{1};
        auto port = srv.start_async(io);
        expect(fatal(port.has_value())) << (port ? "" : port.error());
        std::jthread server_thread([&io] { io.run(); });

        {
            net::io_context client_io{1};
            websocket::stream<tcp::socket> ws{client_io};
            beast::error_code ec;
            ws.next_layer().connect(tcp::endpoint{net::ip::make_address("127.0.0.1"), *port}, ec);
            expect(fatal(!ec)) << ec.message();
            ws.handshake("127.0.0.1:" + std::to_string(*port), "/api/v1/events", ec);
            expect(ec.failed());
        }
        {
            net::io_context client_io{1};
            websocket::stream<tcp::socket> ws{client_io};
            beast::error_code ec;
            ws.next_layer().connect(tcp::endpoint{net::ip::make_address("127.0.0.1"), *port}, ec);
            expect(fatal(!ec)) << ec.message();
            ws.handshake("127.0.0.1:" + std::to_string(*port), "/api/v1/events?token=s3cr3t-tok", ec);
            expect(fatal(!ec)) << ec.message();
            beast::flat_buffer buf;
            ws.read(buf, ec);
            expect(fatal(!ec)) << ec.message();
            expect(beast::buffers_to_string(buf.data()).contains(R"("type":"hello")"));
            ws.close(websocket::close_code::normal, ec);
        }

        srv.stop();
        server_thread.join();
    }};

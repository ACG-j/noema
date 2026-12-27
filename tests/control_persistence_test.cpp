import std;
import noema;
import mcpplibs.mtest;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

using namespace mcpplibs::mtest;
namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

namespace {

struct TempDirGuard {
    std::filesystem::path path{};

    explicit TempDirGuard(std::string_view tag) {
        auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() /
               ("noema_test_" + std::string{tag} + "_" + std::to_string(noema::process::current_pid()) + "_" +
                std::to_string(ticks));
        std::filesystem::create_directories(path);
    }

    ~TempDirGuard() {
        std::error_code ec;
        std::filesystem::remove_all(path, ec);
    }
};

class LocalEchoDriver final : public noema::agent::Driver {
public:
    explicit LocalEchoDriver(std::string sid) : issued_sid_(std::move(sid)) {}

    std::string_view kind() const noexcept override { return "claude_cli"; }

    noema::process::RunSpec build_command(const noema::agent::InvokeContext&) const override {
        return noema::process::RunSpec{.executable = "mock"};
    }

    std::expected<noema::agent::InvokeReply, std::string> invoke(const noema::agent::InvokeContext& ctx) override {
        std::scoped_lock lock{mu};
        seen_sessions.push_back(ctx.session_id);
        seen_prompts.push_back(ctx.system_prompt);
        std::string sid = ctx.session_id.empty() ? issued_sid_ : ctx.session_id;
        return noema::agent::InvokeReply{
            .text = "local:" + ctx.message.text + "|sid=" + sid,
            .session_id = std::move(sid),
        };
    }

    mutable std::mutex mu{};
    std::string issued_sid_;
    std::vector<std::string> seen_sessions{};
    std::vector<std::string> seen_prompts{};
};

noema::server::RuntimeHooks make_test_hooks(
    noema::runtime::Dispatcher& dispatcher,
    noema::agent::Registry& registry) {
    return noema::server::RuntimeHooks{
        .channel_states = [&dispatcher] { return dispatcher.channel_states(); },
        .connected_channels = [&dispatcher] { return dispatcher.connected_channel_count(); },
        .forward_bridges = [&dispatcher] { return dispatcher.forward_bridge_count(); },
        .on_config_changed = [&dispatcher](const noema::model::AppConfig& cfg) {
            return dispatcher.apply_config(cfg);
        },
        .on_agent_upserted = [&registry](const noema::model::AgentConfig& ag) {
            return registry.sync_agent(ag);
        },
        .on_agent_removed = [&registry](std::string_view id) { (void)registry.remove(id); },
        .on_dispatch = [&dispatcher](const noema::model::DispatchRequest& req) {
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

}  // namespace

UTest atomic_config_and_sessions_persistence{
    "Atomic config save and Router sessions.json persistence survive restart (isolated temp dir)",
    tag{"persistence"},
    [] {
        TempDirGuard tmp{"persist"};
        auto cfg_path = tmp.path / "noema.json";
        auto sessions_path = tmp.path / "sessions.json";

        noema::model::AppConfig cfg{
            .listen_host = "127.0.0.1",
            .listen_port = 9123,
            .sessions_file = sessions_path.string(),
            .channels = {
                noema::model::ChannelConfig{
                    .id = "qq_a",
                    .endpoint = "ws://127.0.0.1:39001",
                    .enabled = true,
                },
            },
        };

        expect(fatal(noema::model::save_config_file(cfg_path, cfg).has_value()));
        auto reloaded_cfg = noema::model::load_config_file(cfg_path);
        expect(fatal(reloaded_cfg.has_value()));
        expect(eq(reloaded_cfg->listen_port, static_cast<std::uint16_t>(9123)));
        expect(eq(reloaded_cfg->sessions_file, sessions_path.string()));

        // Verify no leftover .tmp files exist after atomic rename.
        for (const auto& entry : std::filesystem::directory_iterator(tmp.path)) {
            expect(!entry.path().filename().string().contains(".tmp."));
        }

        // First Router instance writes sessions.json automatically.
        {
            noema::router::Router r1{cfg};
            expect(fatal(r1.attach_sessions_file(sessions_path).has_value()));
            r1.update_session("qq_a", "group_1", "real_sid_100");
            r1.update_session("qq_a", "priv_2", "real_sid_200");
            expect(std::filesystem::exists(sessions_path));
        }

        // Second Router instance simulates process restart and restores both sessions.
        {
            noema::router::Router r2{cfg};
            expect(fatal(r2.attach_sessions_file(sessions_path).has_value()));
            expect(eq(r2.session_count(), static_cast<std::size_t>(2)));
            expect(eq(r2.find_session("qq_a", "group_1").value_or(""), std::string{"real_sid_100"}));
            expect(eq(r2.find_session("qq_a", "priv_2").value_or(""), std::string{"real_sid_200"}));

            expect(r2.delete_session_by_key("qq_a:group_1"));
        }

        // Third Router verifies deletion was persisted atomically.
        {
            noema::router::Router r3{cfg};
            expect(fatal(r3.attach_sessions_file(sessions_path).has_value()));
            expect(eq(r3.session_count(), static_cast<std::size_t>(1)));
            expect(!r3.find_session("qq_a", "group_1").has_value());
            expect(eq(r3.find_session("qq_a", "priv_2").value_or(""), std::string{"real_sid_200"}));
        }
    }};

UTest control_plane_crud_and_local_dispatch{
    "ControlServer CRUD persists atomically, hot-syncs Registry/Router, and serves /api/v1/messages/dispatch",
    tag{"server"},
    [] {
        TempDirGuard tmp{"ctrl"};
        auto cfg_path = tmp.path / "noema.json";
        auto sessions_path = tmp.path / "sessions.json";
        auto persona_path = tmp.path / "personas" / "echo.SOUL.md";

        noema::model::AppConfig cfg{
            .listen_host = "127.0.0.1",
            .listen_port = 0,
            .personas_dir = (tmp.path / "personas").string(),
            .sessions_file = sessions_path.string(),
        };
        noema::model::AgentConfig echo_cfg{
            .id = "echo_1",
            .kind = "claude_cli",
            .command = "claude",
            .persona_file = persona_path.string(),
            .bind_channels = {},
            .enabled = true,
        };
        cfg.agents.push_back(echo_cfg);

        noema::router::Router router{cfg};
        expect(fatal(router.attach_sessions_file(sessions_path).has_value()));

        noema::agent::Registry registry;
        auto mock_drv = std::make_unique<LocalEchoDriver>("sess_local_9");
        auto* mock_ptr = mock_drv.get();
        expect(fatal(registry.register_driver("echo_1", std::move(mock_drv), echo_cfg).has_value()));

        noema::runtime::Dispatcher dispatcher{cfg, router, registry, {.worker_threads = 1}};
        noema::server::ControlServer srv{cfg, router};
        srv.set_config_path(cfg_path);
        srv.set_runtime_hooks(make_test_hooks(dispatcher, registry));

        // 1. Add a channel via POST -> persisted on disk.
        auto ch_post = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/channels",
            .body = R"({"id":"qq_dev","protocol":"onebot_v11","driver":"deepsuki","endpoint":"ws://127.0.0.1:39991","enabled":false})",
        });
        expect(eq(ch_post.status, 201u));
        auto disk1 = noema::model::load_config_file(cfg_path);
        expect(fatal(disk1.has_value()));
        expect(eq(disk1->channels.size(), static_cast<std::size_t>(1)));

        // 2. Write persona via PUT /api/v1/agents/echo_1/persona.
        auto put_persona = srv.handle_http_request({
            .method = "PUT",
            .target = "/api/v1/agents/echo_1/persona",
            .body = R"({"agent_id":"echo_1","path":"","content":"SOUL:concise"})",
        });
        expect(eq(put_persona.status, 200u));

        // 3. Bind qq_dev to echo_1 via PATCH (preserves existing mock driver in Registry!).
        auto patch_ag = srv.handle_http_request({
            .method = "PATCH",
            .target = "/api/v1/agents/echo_1",
            .body = R"({"bind_channels":["qq_dev"]})",
        });
        expect(eq(patch_ag.status, 200u));
        expect(eq(router.resolve_agent("qq_dev").value_or(""), std::string{"echo_1"}));

        // 4. Local dispatch test endpoint (deliver=false) runs Turn 1 & Turn 2 without any QQ socket.
        auto d1 = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/messages/dispatch",
            .body = R"({"channel_id":"qq_dev","chat_id":"u_7","text":"hello local"})",
        });
        expect(eq(d1.status, 200u));
        expect(d1.body.contains(R"("ok": true)"));
        expect(d1.body.contains("local:hello local|sid=sess_local_9"));
        expect(d1.body.contains(R"("delivered": false)"));

        auto d2 = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/messages/dispatch",
            .body = R"({"channel_id":"qq_dev","chat_id":"u_7","text":"second turn"})",
        });
        expect(eq(d2.status, 200u));
        expect(d2.body.contains("local:second turn|sid=sess_local_9"));

        {
            std::scoped_lock lock{mock_ptr->mu};
            expect(fatal(mock_ptr->seen_sessions.size() == 2u));
            expect(mock_ptr->seen_sessions[0].empty());
            expect(eq(mock_ptr->seen_sessions[1], std::string{"sess_local_9"}));
            expect(eq(mock_ptr->seen_prompts[0], std::string{"SOUL:concise"}));
        }

        // Verify sessions.json captured the local dispatch session.
        auto saved_sessions = noema::model::load_sessions_file(sessions_path);
        expect(fatal(saved_sessions.has_value()));
        expect(eq(saved_sessions->size(), static_cast<std::size_t>(1)));
        expect(eq((*saved_sessions)[0].key, std::string{"qq_dev:u_7"}));
        expect(eq((*saved_sessions)[0].session_id, std::string{"sess_local_9"}));

        // 5. Add and delete a second agent via REST CRUD.
        auto add_ag2 = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/agents",
            .body = R"({"id":"codex_tmp","kind":"codex_cli","command":"codex","enabled":true})",
        });
        expect(eq(add_ag2.status, 201u));
        expect(registry.find("codex_tmp") != nullptr);

        auto del_ag2 = srv.handle_http_request({
            .method = "DELETE",
            .target = "/api/v1/agents/codex_tmp",
        });
        expect(eq(del_ag2.status, 204u));
        expect(registry.find("codex_tmp") == nullptr);
    }};

UTest hot_reload_live_ws_channel_and_status{
    "Hot-adding and disabling a OneBot WS channel via REST reflects live connection state (isolated loopback)",
    tag{"runtime"},
    [] {
        TempDirGuard tmp{"hotws"};
        auto cfg_path = tmp.path / "noema.json";

        // Ephemeral mock OneBot WS server on 127.0.0.1:0.
        net::io_context mock_io{1};
        tcp::acceptor ws_acceptor{mock_io, tcp::endpoint{net::ip::make_address("127.0.0.1"), 0}};
        auto ws_port = ws_acceptor.local_endpoint().port();

        std::atomic<bool> ws_accepted{false};
        std::atomic<bool> allow_close{false};
        std::jthread mock_ws([&] {
            try {
                tcp::socket sock{mock_io};
                ws_acceptor.accept(sock);
                websocket::stream<beast::tcp_stream> ws{std::move(sock)};
                ws.accept();
                ws_accepted.store(true, std::memory_order_release);
                auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
                while (!allow_close.load(std::memory_order_acquire) && std::chrono::steady_clock::now() < deadline) {
                    std::this_thread::sleep_for(std::chrono::milliseconds{10});
                }
                beast::error_code ec;
                ws.close(websocket::close_code::normal, ec);
            } catch (...) {
            }
        });

        noema::model::AppConfig cfg{.listen_host = "127.0.0.1", .listen_port = 0};
        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        net::io_context app_io{1};
        auto work_guard = net::make_work_guard(app_io);

        noema::runtime::Dispatcher dispatcher{cfg, router, registry, {.worker_threads = 1}};
        expect(fatal(dispatcher.start_channels(app_io).has_value()));

        noema::server::ControlServer srv{cfg, router};
        srv.set_config_path(cfg_path);
        srv.set_runtime_hooks(make_test_hooks(dispatcher, registry));

        std::jthread app_thread([&] { app_io.run(); });

        expect(eq(srv.snapshot().connected_channels, static_cast<std::size_t>(0)));

        // Invalid endpoint must fail and roll back without dirtying config.
        auto bad_post = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/channels",
            .body = R"({"id":"qq_bad","protocol":"onebot_v11","endpoint":"tcp://127.0.0.1:1","enabled":true})",
        });
        expect(eq(bad_post.status, 400u));
        expect(eq(srv.snapshot().channel_count, static_cast<std::size_t>(0)));

        // Hot-add valid channel while io_context is live.
        std::string payload = R"({"id":"qq_hot","protocol":"onebot_v11","driver":"deepsuki","endpoint":"ws://127.0.0.1:)" +
                              std::to_string(ws_port) + R"(/ws","enabled":true})";
        auto ok_post = srv.handle_http_request({
            .method = "POST",
            .target = "/api/v1/channels",
            .body = std::move(payload),
        });
        expect(eq(ok_post.status, 201u));

        // Wait until OneBotClient completes live handshake.
        auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (srv.snapshot().connected_channels == 0 && std::chrono::steady_clock::now() < deadline) {
            std::this_thread::sleep_for(std::chrono::milliseconds{10});
        }
        expect(ws_accepted.load(std::memory_order_acquire));

        auto live_snap = srv.snapshot();
        expect(eq(live_snap.connected_channels, static_cast<std::size_t>(1)));
        expect(fatal(live_snap.channel_states.size() == 1u));
        expect(live_snap.channel_states[0].active);
        expect(live_snap.channel_states[0].connected);

        auto rt_http = srv.handle_http_request({.method = "GET", .target = "/api/v1/runtime/channels"});
        expect(eq(rt_http.status, 200u));
        expect(rt_http.body.contains(R"("connected": true)"));

        // Disable via PATCH -> hot-stops client and persists enabled=false.
        auto patch_off = srv.handle_http_request({
            .method = "PATCH",
            .target = "/api/v1/channels/qq_hot",
            .body = R"({"enabled":false})",
        });
        expect(eq(patch_off.status, 200u));
        expect(eq(srv.snapshot().connected_channels, static_cast<std::size_t>(0)));

        auto persisted = noema::model::load_config_file(cfg_path);
        expect(fatal(persisted.has_value()));
        expect(fatal(persisted->channels.size() == 1u));
        expect(!persisted->channels[0].enabled);

        allow_close.store(true, std::memory_order_release);
        work_guard.reset();
        dispatcher.stop();
        app_io.stop();
        app_thread.join();
        mock_ws.join();
    }};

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

class MockEchoDriver final : public noema::agent::Driver {
public:
    explicit MockEchoDriver(std::string issued_session_id)
        : issued_session_id_(std::move(issued_session_id)) {}

    std::string_view kind() const noexcept override { return "mock_echo"; }

    noema::process::RunSpec build_command(const noema::agent::InvokeContext&) const override {
        return noema::process::RunSpec{.executable = "mock", .args = {}};
    }

    std::expected<noema::agent::InvokeReply, std::string> invoke(const noema::agent::InvokeContext& ctx) override {
        seen_sessions_.push_back(ctx.session_id);
        std::string sid = ctx.session_id.empty() ? issued_session_id_ : ctx.session_id;
        return noema::agent::InvokeReply{
            .text = "echo:" + ctx.message.text + " [sid=" + sid + "]",
            .session_id = std::move(sid),
        };
    }

    const std::vector<std::string>& seen_sessions() const noexcept { return seen_sessions_; }

private:
    std::string issued_session_id_;
    std::vector<std::string> seen_sessions_{};
};

}  // namespace

UTest onebot_endpoint_and_events{"OneBot v11 WS endpoint parser and inbound event parser", tag{"channel"}, [] {
    auto ep = noema::channel::parse_ws_endpoint("ws://127.0.0.1:3001/onebot?token=abc");
    expect(fatal(ep.has_value()));
    expect(eq(ep->host, std::string{"127.0.0.1"}));
    expect(eq(ep->port, std::string{"3001"}));
    expect(eq(ep->target, std::string{"/onebot?token=abc"}));
    expect(!ep->tls);

    auto ep_v6 = noema::channel::parse_ws_endpoint("wss://[::1]:8443/ws");
    expect(fatal(ep_v6.has_value()));
    expect(eq(ep_v6->host, std::string{"::1"}));
    expect(eq(ep_v6->port, std::string{"8443"}));
    expect(ep_v6->tls);

    expect(!noema::channel::parse_ws_endpoint("tcp://127.0.0.1:3001").has_value());

    // Group message using OneBot v11 segment array with @self and image attachment.
    constexpr std::string_view group_json = R"({
        "post_type": "message",
        "message_type": "group",
        "self_id": 90001,
        "group_id": 88888,
        "user_id": 12345,
        "time": 1735200000,
        "sender": {"nickname": "Alice", "card": "Alice-Dev"},
        "message": [
            {"type": "at", "data": {"qq": "90001"}},
            {"type": "text", "data": {"text": "  hello noema  "}},
            {"type": "image", "data": {"file": "a.png"}}
        ]
    })";
    auto parsed_group = noema::channel::parse_onebot_event("qq_1", group_json);
    expect(fatal(parsed_group.has_value()));
    expect(fatal(parsed_group->has_value()));
    expect(eq((*parsed_group)->chat_type, std::string{"group"}));
    expect(eq((*parsed_group)->chat_id, std::string{"88888"}));
    expect(eq((*parsed_group)->sender_id, std::string{"12345"}));
    expect(eq((*parsed_group)->sender_name, std::string{"Alice-Dev"}));
    expect(eq((*parsed_group)->text, std::string{"hello noema"}));
    expect((*parsed_group)->mentioned_self);
    expect(eq((*parsed_group)->attachments.size(), static_cast<std::size_t>(1)));
    expect(eq((*parsed_group)->attachments[0], std::string{"a.png"}));

    // Private message using CQ-code string.
    constexpr std::string_view private_json = R"({
        "post_type": "message",
        "message_type": "private",
        "self_id": 90001,
        "user_id": 54321,
        "message": "[CQ:image,file=pic.jpg] ping"
    })";
    auto parsed_priv = noema::channel::parse_onebot_event("qq_1", private_json);
    expect(fatal(parsed_priv.has_value()));
    expect(fatal(parsed_priv->has_value()));
    expect(eq((*parsed_priv)->chat_type, std::string{"private"}));
    expect(eq((*parsed_priv)->chat_id, std::string{"54321"}));
    expect(eq((*parsed_priv)->text, std::string{"ping"}));
    expect(eq((*parsed_priv)->attachments.size(), static_cast<std::size_t>(1)));

    // Heartbeat and self-sent messages are ignored (nullopt).
    auto hb = noema::channel::parse_onebot_event("qq_1", R"({"post_type":"meta_event","meta_event_type":"heartbeat"})");
    expect(fatal(hb.has_value()));
    expect(!hb->has_value());

    auto self_msg = noema::channel::parse_onebot_event(
        "qq_1", R"({"post_type":"message","message_type":"private","self_id":90001,"user_id":90001,"message":"hi"})");
    expect(fatal(self_msg.has_value()));
    expect(!self_msg->has_value());

    // Numeric chat_id serializes as integer per OneBot v11 spec.
    auto out_json = noema::channel::build_onebot_send_json(
        noema::model::OutgoingMessage{.channel_id = "qq_1", .chat_id = "88888", .chat_type = "group", .text = "ok"},
        "deepsuki");
    expect(fatal(out_json.has_value()));
    expect(out_json->contains(R"("group_id":88888)"));
}};

UTest agent_cli_output_parsers{"Claude JSON and Codex JSONL output parsers extract text and session IDs", tag{"agent"}, [] {
    constexpr std::string_view claude_ok =
        "warning: noisy startup log\n"
        R"({"type":"result","subtype":"success","is_error":false,"result":"Hello from Claude","session_id":"cl-sess-42"})";
    auto claude_reply = noema::agent::parse_claude_json_output(claude_ok);
    expect(fatal(claude_reply.has_value()));
    expect(eq(claude_reply->text, std::string{"Hello from Claude"}));
    expect(eq(claude_reply->session_id, std::string{"cl-sess-42"}));

    auto claude_err = noema::agent::parse_claude_json_output(
        R"({"type":"result","is_error":true,"result":"auth expired","session_id":"cl-sess-42"})");
    expect(!claude_err.has_value());
    expect(claude_err.error().contains("auth expired"));

    constexpr std::string_view codex_ok =
        R"({"type":"thread.started","thread_id":"thr_999"})" "\n"
        R"({"type":"turn.started"})" "\n"
        R"({"type":"item.completed","item":{"id":"item_1","type":"reasoning","text":"thinking"}})" "\n"
        R"({"type":"item.completed","item":{"id":"item_2","type":"agent_message","text":"Hello from Codex"}})" "\n"
        R"({"type":"turn.completed"})";
    auto codex_reply = noema::agent::parse_codex_jsonl_output(codex_ok);
    expect(fatal(codex_reply.has_value()));
    expect(eq(codex_reply->text, std::string{"Hello from Codex"}));
    expect(eq(codex_reply->session_id, std::string{"thr_999"}));

    auto codex_fail = noema::agent::parse_codex_jsonl_output(
        R"({"type":"thread.started","thread_id":"thr_fail"})" "\n"
        R"({"type":"turn.failed","error":{"message":"rate limit exceeded"}})");
    expect(!codex_fail.has_value());
    expect(codex_fail.error().contains("rate limit"));
}};

UTest dispatcher_session_and_mention{"Dispatcher preserves session continuity and enforces group mention filter", tag{"runtime"}, [] {
    noema::model::AppConfig cfg;
    cfg.agents.push_back(noema::model::AgentConfig{
        .id = "mock_agent",
        .kind = "claude_cli",
        .bind_channels = {"qq_1"},
        .enabled = true,
    });

    noema::router::Router router{cfg};
    noema::agent::Registry registry;
    auto driver = std::make_unique<MockEchoDriver>("real-sess-77");
    auto* raw_driver = driver.get();
    expect(fatal(registry.register_driver("mock_agent", std::move(driver), cfg.agents[0]).has_value()));

    noema::runtime::Dispatcher dispatcher{
        cfg,
        router,
        registry,
        noema::runtime::DispatchOptions{.worker_threads = 1, .require_mention_in_group = true},
    };

    std::vector<noema::model::OutgoingMessage> sent;
    dispatcher.set_reply_sink([&](const noema::model::OutgoingMessage& out) -> std::expected<void, std::string> {
        sent.push_back(out);
        return {};
    });

    // Unmentioned group message should be skipped.
    auto skipped = dispatcher.process_sync(noema::model::IncomingMessage{
        .channel_id = "qq_1",
        .chat_id = "g_10",
        .chat_type = "group",
        .text = "ignored chatter",
        .mentioned_self = false,
    });
    expect(skipped.skipped);
    expect(eq(sent.size(), static_cast<std::size_t>(0)));

    // Mentioned group message #1: starts with empty session_id, receives real-sess-77.
    auto turn1 = dispatcher.process_sync(noema::model::IncomingMessage{
        .channel_id = "qq_1",
        .chat_id = "g_10",
        .chat_type = "group",
        .text = "first",
        .mentioned_self = true,
    });
    expect(!turn1.skipped);
    expect(turn1.error.empty());
    expect(eq(turn1.session_id, std::string{"real-sess-77"}));
    expect(eq(raw_driver->seen_sessions().size(), static_cast<std::size_t>(1)));
    expect(raw_driver->seen_sessions()[0].empty());

    // Mentioned group message #2: automatically resumes real-sess-77.
    auto turn2 = dispatcher.process_sync(noema::model::IncomingMessage{
        .channel_id = "qq_1",
        .chat_id = "g_10",
        .chat_type = "group",
        .text = "second",
        .mentioned_self = true,
    });
    expect(!turn2.skipped);
    expect(eq(raw_driver->seen_sessions().size(), static_cast<std::size_t>(2)));
    expect(eq(raw_driver->seen_sessions()[1], std::string{"real-sess-77"}));
    expect(eq(sent.size(), static_cast<std::size_t>(2)));
}};

UTest loopback_ws_e2e_and_async_http{"End-to-end loopback OneBot WS dispatch and async HTTP control plane", tag{"e2e"}, [] {
    // 1. Bind an ephemeral local OneBot v11 WebSocket mock server.
    net::io_context mock_io{1};
    tcp::acceptor ws_acceptor{mock_io, tcp::endpoint{net::ip::make_address("127.0.0.1"), 0}};
    auto ws_port = ws_acceptor.local_endpoint().port();

    std::string captured_auth;
    std::string captured_outbound;
    std::string server_error;

    std::jthread mock_ws_thread([&] {
        try {
            tcp::socket sock{mock_io};
            ws_acceptor.accept(sock);

            beast::flat_buffer hs_buf;
            http::request<http::string_body> upgrade_req;
            http::read(sock, hs_buf, upgrade_req);
            captured_auth = std::string{upgrade_req[http::field::authorization]};

            websocket::stream<beast::tcp_stream> ws{std::move(sock)};
            beast::get_lowest_layer(ws).expires_after(std::chrono::seconds(5));
            ws.accept(upgrade_req);

            constexpr std::string_view inbound_event = R"({
                "post_type": "message",
                "message_type": "group",
                "self_id": 10000,
                "group_id": 202601,
                "user_id": 55555,
                "message": "ping-loopback"
            })";
            ws.text(true);
            ws.write(net::buffer(inbound_event));

            beast::flat_buffer reply_buf;
            ws.read(reply_buf);
            captured_outbound = beast::buffers_to_string(reply_buf.data());

            beast::error_code close_ec;
            ws.close(websocket::close_code::normal, close_ec);
        } catch (const std::exception& ex) {
            server_error = ex.what();
        }
    });

    // 2. Configure Noema runtime + async HTTP control server on a shared io_context.
    noema::model::AppConfig cfg{
        .listen_host = "127.0.0.1",
        .listen_port = 0,
        .channels = {
            noema::model::ChannelConfig{
                .id = "qq_loopback",
                .protocol = "onebot_v11",
                .driver = "deepsuki",
                .endpoint = "ws://127.0.0.1:" + std::to_string(ws_port) + "/onebot",
                .access_token = "tok-e2e",
                .enabled = true,
            },
        },
        .agents = {
            noema::model::AgentConfig{
                .id = "echo_agent",
                .kind = "claude_cli",
                .bind_channels = {"qq_loopback"},
                .enabled = true,
            },
        },
    };

    noema::router::Router router{cfg};
    noema::agent::Registry registry;
    expect(fatal(registry.register_driver("echo_agent", std::make_unique<MockEchoDriver>("sid-e2e"), cfg.agents[0]).has_value()));

    net::io_context app_io{1};
    noema::runtime::Dispatcher dispatcher{cfg, router, registry};
    noema::server::ControlServer server{cfg, router};

    auto started = dispatcher.start_channels(app_io);
    expect(fatal(started.has_value()));
    expect(eq(*started, static_cast<std::size_t>(1)));

    auto http_port = server.start_async(app_io);
    expect(fatal(http_port.has_value()));
    expect(gt(*http_port, static_cast<std::uint16_t>(0)));

    std::jthread app_thread([&] { app_io.run(); });

    // 3. Verify async HTTP /api/v1/health responds over live TCP while WS channel runs.
    net::io_context client_io{1};
    beast::tcp_stream http_stream{client_io};
    http_stream.expires_after(std::chrono::seconds(5));
    http_stream.connect(tcp::endpoint{net::ip::make_address("127.0.0.1"), *http_port});

    http::request<http::string_body> req{http::verb::get, "/api/v1/health", 11};
    req.set(http::field::host, "127.0.0.1");
    http::write(http_stream, req);

    beast::flat_buffer http_buf;
    http::response<http::string_body> res;
    http::read(http_stream, http_buf, res);
    expect(eq(res.result_int(), 200u));
    expect(res.body().contains("noema"));

    // 4. Wait for loopback WebSocket server to receive the outbound reply and shut down cleanly.
    mock_ws_thread.join();
    server.stop();
    dispatcher.stop();
    app_io.stop();
    app_thread.join();

    expect(server_error.empty()) << server_error;
    expect(eq(captured_auth, std::string{"Bearer tok-e2e"}));
    expect(captured_outbound.contains("send_group_msg"));
    expect(captured_outbound.contains(R"("group_id":202601)"));
    expect(captured_outbound.contains("echo:ping-loopback [sid=sid-e2e]"));

    auto saved_sid = router.find_session("qq_loopback", "202601");
    expect(fatal(saved_sid.has_value()));
    expect(eq(*saved_sid, std::string{"sid-e2e"}));
}};

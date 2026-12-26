import std;
import noema;
import mcpplibs.cmdline;
import mcpplibs.mtest;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

using namespace mcpplibs::mtest;
namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

UTest miyu_cli_command_and_json_parser{
    "Miyu CLI driver command builder and JSON parser (pure in-memory, isolated)", tag{"miyu"}, [] {
        noema::model::AgentConfig cfg{
            .id = "miyu_local",
            .kind = "miyu_cli",
            .command = "miyu",
            .subos_name = "agent-miyu",
            .persona_name = "engineer",
            .bind_channels = {"qq_1"},
            .enabled = true,
        };

        noema::agent::Registry reg;
        expect(fatal(reg.register_from_config(cfg).has_value()));
        auto* drv = reg.find("miyu_local");
        expect(fatal(drv != nullptr));
        expect(eq(drv->kind(), std::string_view{"miyu_cli"}));

        // Turn 1: new session includes --persona and wraps with xlings subos exec.
        auto turn1 = drv->build_command(noema::agent::InvokeContext{
            .session_id = "",
            .message = noema::model::IncomingMessage{.text = "hello miyu"},
        });
        expect(eq(turn1.executable, std::string{"xlings"}));
        expect(std::ranges::contains(turn1.args, std::string{"subos"}));
        expect(std::ranges::contains(turn1.args, std::string{"agent-miyu"}));
        expect(std::ranges::contains(turn1.args, std::string{"ask"}));
        expect(std::ranges::contains(turn1.args, std::string{"--persona"}));
        expect(std::ranges::contains(turn1.args, std::string{"engineer"}));
        expect(!std::ranges::contains(turn1.args, std::string{"-s"}));

        // Turn 2: resumed session passes -s <id> and omits --persona per miyu ask spec.
        auto turn2 = drv->build_command(noema::agent::InvokeContext{
            .session_id = "01a0d78c-ca52",
            .message = noema::model::IncomingMessage{.text = "follow up"},
        });
        expect(std::ranges::contains(turn2.args, std::string{"-s"}));
        expect(std::ranges::contains(turn2.args, std::string{"01a0d78c-ca52"}));
        expect(!std::ranges::contains(turn2.args, std::string{"--persona"}));

        // JSON response parsing: single turn, multi-turn with log prefix, and error object.
        constexpr std::string_view single_json =
            R"({"session":"01a0d78c-ca52","turns":[{"text":"Hello from Miyu","usage":{"input":10,"output":5}}]})";
        auto r1 = noema::agent::parse_miyu_json_output(single_json);
        expect(fatal(r1.has_value()));
        expect(eq(r1->session_id, std::string{"01a0d78c-ca52"}));
        expect(eq(r1->text, std::string{"Hello from Miyu"}));

        constexpr std::string_view multi_json =
            "debug: warming cache\n"
            R"({"session":"s-2","turns":[{"text":"Part 1"},{"text":"Part 2"}]})";
        auto r2 = noema::agent::parse_miyu_json_output(multi_json);
        expect(fatal(r2.has_value()));
        expect(eq(r2->session_id, std::string{"s-2"}));
        expect(eq(r2->text, std::string{"Part 1\n\nPart 2"}));

        constexpr std::string_view err_json =
            R"({"session":"s-3","turns":[],"error":{"class":"model","message":"quota exceeded"}})";
        auto r3 = noema::agent::parse_miyu_json_output(err_json);
        expect(!r3.has_value());
        expect(r3.error().contains("model: quota exceeded"));
    }};

UTest miyu_forward_transparent_ws_bridge_e2e{
    "Miyu transparent bidirectional OneBot v11 WebSocket bridge (isolated ephemeral loopback)", tag{"miyu"}, [] {
        // Two completely isolated ephemeral loopback mock servers:
        // 1) Mock QQ OneBot v11 WS server (port 0)
        // 2) Mock miyu-im Reverse WS server (port 0)
        net::io_context mock_io{1};
        tcp::acceptor qq_acceptor{mock_io, tcp::endpoint{net::ip::make_address("127.0.0.1"), 0}};
        tcp::acceptor miyu_acceptor{mock_io, tcp::endpoint{net::ip::make_address("127.0.0.1"), 0}};
        auto qq_port = qq_acceptor.local_endpoint().port();
        auto miyu_port = miyu_acceptor.local_endpoint().port();

        constexpr std::string_view kQqToMiyuFrame =
            R"({"post_type":"message","message_type":"group","self_id":10086,"group_id":778899,"user_id":42,"message":"[CQ:image,file=a.png] hi miyu"})";
        constexpr std::string_view kMiyuToQqFrame =
            R"({"action":"send_group_msg","params":{"group_id":778899,"message":"hi from mock miyu-im"},"echo":"miyu-echo-1"})";

        std::string qq_captured_auth;
        std::string qq_received_action;
        std::string qq_error;

        std::string miyu_captured_auth;
        std::string miyu_captured_role;
        std::string miyu_captured_self_id;
        std::string miyu_received_event;
        std::string miyu_error;

        std::jthread qq_thread([&] {
            try {
                tcp::socket sock{mock_io};
                qq_acceptor.accept(sock);
                beast::flat_buffer hs_buf;
                http::request<http::string_body> req;
                http::read(sock, hs_buf, req);
                qq_captured_auth = std::string{req[http::field::authorization]};

                websocket::stream<beast::tcp_stream> ws{std::move(sock)};
                beast::get_lowest_layer(ws).expires_after(std::chrono::seconds(5));
                ws.accept(req);
                ws.text(true);
                ws.write(net::buffer(kQqToMiyuFrame));

                beast::flat_buffer in_buf;
                ws.read(in_buf);
                qq_received_action = beast::buffers_to_string(in_buf.data());

                beast::error_code ec;
                ws.close(websocket::close_code::normal, ec);
            } catch (const std::exception& ex) {
                qq_error = ex.what();
            }
        });

        std::jthread miyu_thread([&] {
            try {
                tcp::socket sock{mock_io};
                miyu_acceptor.accept(sock);
                beast::flat_buffer hs_buf;
                http::request<http::string_body> req;
                http::read(sock, hs_buf, req);
                miyu_captured_auth = std::string{req[http::field::authorization]};
                miyu_captured_role = std::string{req["X-Client-Role"]};
                miyu_captured_self_id = std::string{req["X-Self-ID"]};

                websocket::stream<beast::tcp_stream> ws{std::move(sock)};
                beast::get_lowest_layer(ws).expires_after(std::chrono::seconds(5));
                ws.accept(req);

                beast::flat_buffer in_buf;
                ws.read(in_buf);
                miyu_received_event = beast::buffers_to_string(in_buf.data());

                ws.text(true);
                ws.write(net::buffer(kMiyuToQqFrame));

                beast::error_code ec;
                ws.close(websocket::close_code::normal, ec);
            } catch (const std::exception& ex) {
                miyu_error = ex.what();
            }
        });

        noema::model::AppConfig cfg{
            .listen_host = "127.0.0.1",
            .listen_port = 0,
            .channels = {
                noema::model::ChannelConfig{
                    .id = "qq_isolated",
                    .protocol = "onebot_v11",
                    .driver = "deepsuki",
                    .endpoint = "ws://127.0.0.1:" + std::to_string(qq_port) + "/onebot",
                    .access_token = "qq-isolated-tok",
                    .enabled = true,
                },
            },
            .agents = {
                noema::model::AgentConfig{
                    .id = "miyu_isolated",
                    .kind = "miyu_forward",
                    .command = "miyu",
                    .endpoint = "ws://127.0.0.1:" + std::to_string(miyu_port) + "/ws",
                    .access_token = "miyu-isolated-tok",
                    .self_id = "10086",
                    .bind_channels = {"qq_isolated"},
                    .enabled = true,
                },
            },
        };

        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        expect(fatal(registry.register_from_config(cfg.agents[0]).has_value()));

        net::io_context app_io{1};
        noema::runtime::Dispatcher dispatcher{cfg, router, registry};
        auto started = dispatcher.start_channels(app_io);
        expect(fatal(started.has_value()));
        expect(eq(*started, static_cast<std::size_t>(1)));
        expect(eq(dispatcher.forward_bridge_count(), static_cast<std::size_t>(1)));

        std::jthread app_thread([&] { app_io.run(); });

        qq_thread.join();
        miyu_thread.join();

        dispatcher.stop();
        app_io.stop();
        app_thread.join();

        expect(qq_error.empty()) << qq_error;
        expect(miyu_error.empty()) << miyu_error;
        expect(eq(qq_captured_auth, std::string{"Bearer qq-isolated-tok"}));
        expect(eq(miyu_captured_auth, std::string{"Bearer miyu-isolated-tok"}));
        expect(eq(miyu_captured_role, std::string{"Universal"}));
        expect(eq(miyu_captured_self_id, std::string{"10086"}));
        expect(eq(miyu_received_event, std::string{kQqToMiyuFrame}));
        expect(eq(qq_received_action, std::string{kMiyuToQqFrame}));
    }};

UTest mcpplibs_cmdline_parsing{"mcpplibs.cmdline parses noema CLI subcommands and passes lint", tag{"cli"}, [] {
    using namespace mcpplibs::cmdline;

    App app("noema");
    (void)app.version("0.1.0")
        .description("Channel-agnostic multi-IM and multi-AI Agent bridge")
        .help_options({.layout = HelpLayout::compact})
        .option(Option("config").short_name('c').value_hint(ValueHint::file).global().help("Path to config JSON file"));

    (void)app.subcommand(App("serve")
                             .group("Runtime")
                             .description("Start RESTful control plane and channels")
                             .arg(Arg("config").value_hint(ValueHint::file))
                             .option(Option("host").takes_value().help("Override HTTP listen host"))
                             .option(Option("port").short_name('p').value_type<std::uint16_t>().help("Override HTTP port"))
                             .option(Option("workers").short_name('w').value_type<std::size_t>().help("Worker threads"))
                             .option(Option("require-mention").help("Require @mention in group chats")));

    (void)app.subcommand(App("status")
                             .group("Inspect")
                             .description("Print parsed config and routing summary")
                             .arg(Arg("config").value_hint(ValueHint::file)));

    auto ok = app.parse_silent(Argv{"noema", "serve", "-c", "tmp.json", "-p", "9090", "-w", "4", "--require-mention"});
    expect(fatal(ok.has_value()));
    expect(eq(ok->subcommand_name(), std::string_view{"serve"}));
    auto sub = ok->subcommand();
    expect(fatal(sub.has_value()));
    expect(eq(sub->get().value("config").value_or(""), std::string{"tmp.json"}));
    expect(eq(sub->get().value_as<std::uint16_t>("port").value_or(0), static_cast<std::uint16_t>(9090)));
    expect(eq(sub->get().value_as<std::size_t>("workers").value_or(0), static_cast<std::size_t>(4)));
    expect(sub->get().is_flag_set("require-mention"));

    auto bad_port = app.parse_silent(Argv{"noema", "serve", "--port", "not-a-number"});
    expect(!bad_port.has_value());
    expect(bad_port.error().is_error());

    auto help_res = app.parse_silent(Argv{"noema", "--help"});
    expect(!help_res.has_value());
    expect(!help_res.error().is_error());

    auto issues = lint(app, {.max_description = 45, .max_option_help = 60, .ascii_only = true});
    expect(eq(issues.size(), static_cast<std::size_t>(0)));
}};

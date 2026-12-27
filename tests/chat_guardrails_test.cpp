import std;
import noema;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

class ScriptedDriver final : public noema::agent::Driver {
public:
    std::string_view kind() const noexcept override { return "claude_cli"; }

    noema::process::RunSpec build_command(const noema::agent::InvokeContext&) const override {
        return noema::process::RunSpec{.executable = "mock"};
    }

    std::expected<noema::agent::InvokeReply, std::string> invoke(const noema::agent::InvokeContext& ctx) override {
        std::scoped_lock lock{mu};
        seen_texts.push_back(ctx.message.text);
        seen_sessions.push_back(ctx.session_id);
        if (!fail_with.empty()) {
            return std::unexpected(fail_with);
        }
        if (!fixed_reply.empty()) {
            std::string sid = ctx.session_id.empty() ? "sid_long" : ctx.session_id;
            return noema::agent::InvokeReply{.text = fixed_reply, .session_id = sid};
        }
        std::string sid = ctx.session_id.empty() ? ("sid_" + std::to_string(++seq)) : ctx.session_id;
        return noema::agent::InvokeReply{
            .text = "reply:" + ctx.message.text,
            .session_id = sid,
        };
    }

    mutable std::mutex mu{};
    std::string fail_with{};
    std::string fixed_reply{};
    std::vector<std::string> seen_texts{};
    std::vector<std::string> seen_sessions{};
    int seq{0};
};

}  // namespace

UTest allowlists_prefixes_and_per_channel_mention{
    "ChannelConfig allow_groups, allow_users, trigger_prefixes, and per-channel @bot filter",
    tag{"policy"},
    [] {
        noema::model::ChannelConfig ch{
            .id = "qq_guarded",
            .require_mention_in_group = true,
            .allow_groups = {"g_100"},
            .allow_users = {"u_1", "u_2"},
            .trigger_prefixes = {"/ask", "!"},
        };

        // 1. Group not in allow_groups -> skipped even if mentioned.
        auto d1 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "g_999",
                .chat_type = "group",
                .sender_id = "u_1",
                .text = "/ask hi",
                .mentioned_self = true,
            },
            ch);
        expect(!d1.allowed);
        expect(eq(d1.skip_reason, std::string{"group_not_allowed"}));

        // 2. Sender not in allow_users -> skipped in both group and private.
        auto d2 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "u_9",
                .chat_type = "private",
                .sender_id = "u_9",
                .text = "/ask hi",
            },
            ch);
        expect(!d2.allowed);
        expect(eq(d2.skip_reason, std::string{"user_not_allowed"}));

        // 3. Allowed group + allowed user, neither @bot nor prefix -> skipped.
        auto d3 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "g_100",
                .chat_type = "group",
                .sender_id = "u_1",
                .text = "random chatter",
                .mentioned_self = false,
            },
            ch);
        expect(!d3.allowed);
        expect(eq(d3.skip_reason, std::string{"mention_or_prefix_required"}));

        // 4. Word-boundary prefix check: /asking must not match /ask.
        auto d4 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "g_100",
                .chat_type = "group",
                .sender_id = "u_1",
                .text = "/asking about weather",
                .mentioned_self = false,
            },
            ch);
        expect(!d4.allowed);

        // 5. Prefix /ask triggers in group without @bot and strips prefix.
        auto d5 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "g_100",
                .chat_type = "group",
                .sender_id = "u_1",
                .text = "  /ask   explain modules  ",
                .mentioned_self = false,
            },
            ch);
        expect(d5.allowed);
        expect(eq(d5.normalized_text, std::string{"explain modules"}));

        // 6. Symbol prefix '!' triggers immediately without mandatory space.
        auto d6 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "u_2",
                .chat_type = "private",
                .sender_id = "u_2",
                .text = "!ping",
            },
            ch);
        expect(d6.allowed);
        expect(eq(d6.normalized_text, std::string{"ping"}));

        // 7. @bot triggers in group even without prefix.
        auto d7 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "g_100",
                .chat_type = "group",
                .sender_id = "u_2",
                .text = "direct mention question",
                .mentioned_self = true,
            },
            ch);
        expect(d7.allowed);
        expect(eq(d7.normalized_text, std::string{"direct mention question"}));

        // 8. Empty body after stripping prefix is skipped.
        auto d8 = noema::runtime::evaluate_inbound_policy(
            noema::model::IncomingMessage{
                .channel_id = "qq_guarded",
                .chat_id = "u_2",
                .chat_type = "private",
                .sender_id = "u_2",
                .text = "/ask   ",
            },
            ch);
        expect(!d8.allowed);
        expect(eq(d8.skip_reason, std::string{"empty_after_prefix"}));
    }};

UTest builtin_chat_commands_and_hot_patch{
    "Built-in /status and /new commands reset sessions, honor hot-patched ChannelConfig, and bypass Agent CLI",
    tag{"runtime"},
    [] {
        noema::model::AppConfig cfg{
            .channels = {
                noema::model::ChannelConfig{
                    .id = "qq_cmd",
                    .endpoint = "ws://127.0.0.1:39002",
                    .enabled = true,
                    .require_mention_in_group = true,
                    .allow_groups = {"g_1"},
                    .trigger_prefixes = {"/ask"},
                },
            },
            .agents = {
                noema::model::AgentConfig{
                    .id = "agent_1",
                    .kind = "claude_cli",
                    .bind_channels = {"qq_cmd"},
                    .enabled = true,
                },
            },
        };

        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        auto drv = std::make_unique<ScriptedDriver>();
        auto* drv_ptr = drv.get();
        expect(fatal(registry.register_driver("agent_1", std::move(drv), cfg.agents[0]).has_value()));

        noema::runtime::Dispatcher dispatcher{cfg, router, registry, {.worker_threads = 1}};
        std::vector<noema::model::OutgoingMessage> sent;
        dispatcher.set_reply_sink([&](const noema::model::OutgoingMessage& out) -> std::expected<void, std::string> {
            sent.push_back(out);
            return {};
        });

        // Turn 1 via /ask creates sid_1 and strips "/ask ".
        auto t1 = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_cmd",
            .chat_id = "g_1",
            .chat_type = "group",
            .sender_id = "u_1",
            .text = "/ask hello",
        });
        expect(!t1.skipped);
        expect(t1.delivered);
        expect(eq(t1.session_id, std::string{"sid_1"}));
        expect(eq(drv_ptr->seen_texts.back(), std::string{"hello"}));

        // Unmentioned /status in require_mention_in_group channel is ignored.
        auto st_ignored = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_cmd",
            .chat_id = "g_1",
            .chat_type = "group",
            .sender_id = "u_1",
            .text = "/status",
            .mentioned_self = false,
        });
        expect(st_ignored.skipped);

        // Mentioned /status reports active agent & session without calling Agent driver.
        auto st_ok = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_cmd",
            .chat_id = "g_1",
            .chat_type = "group",
            .sender_id = "u_1",
            .text = "/status",
            .mentioned_self = true,
        });
        expect(st_ok.command_handled);
        expect(st_ok.delivered);
        expect(st_ok.reply_text.contains("agent_1"));
        expect(st_ok.reply_text.contains("sid_1"));
        expect(eq(drv_ptr->seen_texts.size(), static_cast<std::size_t>(1)));

        // Mentioned /new clears session; next turn starts fresh with empty session_id -> sid_2.
        auto reset = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_cmd",
            .chat_id = "g_1",
            .chat_type = "group",
            .sender_id = "u_1",
            .text = "/new",
            .mentioned_self = true,
        });
        expect(reset.command_handled);
        expect(reset.delivered);
        expect(reset.reply_text.contains("Session reset"));
        expect(!router.find_session("qq_cmd", "g_1").has_value());

        auto t2 = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_cmd",
            .chat_id = "g_1",
            .chat_type = "group",
            .sender_id = "u_1",
            .text = "/ask fresh start",
        });
        expect(eq(t2.session_id, std::string{"sid_2"}));
        expect(drv_ptr->seen_sessions.back().empty());

        // Hot-patch channel allow_groups via ControlServer without restarting Dispatcher.
        noema::server::ControlServer srv{cfg, router};
        srv.set_runtime_hooks(noema::server::RuntimeHooks{
            .on_config_changed = [&](const noema::model::AppConfig& next) { return dispatcher.apply_config(next); },
        });
        auto patch_res = srv.handle_http_request({
            .method = "PATCH",
            .target = "/api/v1/channels/qq_cmd",
            .body = R"({"allow_groups":["g_2"],"max_reply_chars":50})",
        });
        expect(eq(patch_res.status, 200u));

        // Now g_1 is rejected immediately after hot-patch.
        auto blocked = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_cmd",
            .chat_id = "g_1",
            .chat_type = "group",
            .sender_id = "u_1",
            .text = "/ask blocked now",
        });
        expect(blocked.skipped);
    }};

UTest utf8_chunking_and_error_reply{
    "Long UTF-8 replies split cleanly across paragraphs and Agent errors reply safely when enabled",
    tag{"runtime"},
    [] {
        // Pure UTF-8 chunker check (Chinese characters are 3 bytes each; never split mid-codepoint).
        std::string zh_long = "第一段落内容比较长。\n\n第二段落也有不少中文字符需要安全分段。\n\n第三段落收尾。";
        auto parts = noema::runtime::split_reply_chunks(zh_long, 16);
        expect(gt(parts.size(), static_cast<std::size_t>(2)));
        for (const auto& p : parts) {
            expect(!p.empty());
            // Verify UTF-8 validity: no dangling continuation byte at start.
            expect((static_cast<unsigned char>(p.front()) & 0xC0u) != 0x80u);
        }

        noema::model::AppConfig cfg{
            .channels = {
                noema::model::ChannelConfig{
                    .id = "qq_chunk",
                    .enabled = true,
                    .max_reply_chars = 24,
                    .reply_on_error = true,
                    .error_reply_prefix = "[err] ",
                },
            },
            .agents = {
                noema::model::AgentConfig{
                    .id = "agent_chunk",
                    .kind = "claude_cli",
                    .bind_channels = {"qq_chunk"},
                    .enabled = true,
                },
            },
        };

        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        auto drv = std::make_unique<ScriptedDriver>();
        auto* drv_ptr = drv.get();
        expect(fatal(registry.register_driver("agent_chunk", std::move(drv), cfg.agents[0]).has_value()));

        noema::runtime::Dispatcher dispatcher{cfg, router, registry, {.worker_threads = 1}};
        std::vector<noema::model::OutgoingMessage> sent;
        dispatcher.set_reply_sink([&](const noema::model::OutgoingMessage& out) -> std::expected<void, std::string> {
            sent.push_back(out);
            return {};
        });

        // 1. Long reply is auto-split into multiple outbound messages.
        drv_ptr->fixed_reply = "Paragraph one text.\n\nParagraph two text.\n\nParagraph three text.";
        auto r_long = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_chunk",
            .chat_id = "u_5",
            .chat_type = "private",
            .text = "write long",
        });
        expect(!r_long.skipped);
        expect(r_long.delivered);
        expect(eq(r_long.chunk_count, static_cast<std::size_t>(3)));
        expect(eq(sent.size(), static_cast<std::size_t>(3)));
        expect(eq(sent[0].text, std::string{"Paragraph one text."}));
        expect(eq(sent[1].text, std::string{"Paragraph two text."}));
        expect(eq(sent[2].text, std::string{"Paragraph three text."}));

        // 2. Agent failure sends formatted error reply back to chat when reply_on_error = true.
        sent.clear();
        cfg.channels[0].max_reply_chars = 120;
        expect(fatal(dispatcher.apply_config(cfg).has_value()));
        drv_ptr->fixed_reply.clear();
        drv_ptr->fail_with = "upstream timeout\n\tat line 42";
        auto r_err = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_chunk",
            .chat_id = "u_5",
            .chat_type = "private",
            .text = "trigger error",
        });
        expect(!r_err.error.empty());
        expect(r_err.delivered);
        expect(eq(sent.size(), static_cast<std::size_t>(1)));
        expect(eq(sent[0].text, std::string{"[err] upstream timeout at line 42"}));

        auto truncated = noema::runtime::format_error_reply("[err] ", "0123456789abcdef", 10);
        expect(eq(truncated, std::string{"[err] 0123456..."}));

        // 3. Disabling reply_on_error suppresses outbound error message.
        sent.clear();
        cfg.channels[0].reply_on_error = false;
        expect(fatal(dispatcher.apply_config(cfg).has_value()));
        auto r_silent = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_chunk",
            .chat_id = "u_5",
            .chat_type = "private",
            .text = "trigger silent error",
        });
        expect(!r_silent.error.empty());
        expect(!r_silent.delivered);
        expect(sent.empty());
    }};

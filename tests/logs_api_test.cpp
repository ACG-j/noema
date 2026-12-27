import std;
import noema;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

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

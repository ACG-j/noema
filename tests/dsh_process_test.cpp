import std;
import noema;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

constexpr std::string_view kMockAcpServerScript = R"PY(
import json, os, sys

pid = os.getpid()
initialized = False
active_sessions = set()
seq = 0
turn_in_proc = 0

def send(obj):
    sys.stdout.write(json.dumps(obj, separators=(",", ":")) + "\n")
    sys.stdout.flush()

for raw in sys.stdin:
    raw = raw.strip()
    if not raw:
        continue
    msg = json.loads(raw)
    mid = msg.get("id")
    method = msg.get("method")
    params = msg.get("params") or {}

    if method == "initialize":
        initialized = True
        send({"jsonrpc": "2.0", "id": mid, "result": {"protocolVersion": 1, "agentInfo": {"name": "mock-dsh-acp"}}})
    elif method == "session/new":
        if not initialized:
            send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32000, "message": "not initialized"}})
            continue
        seq += 1
        sid = f"acp_sess_{seq}"
        active_sessions.add(sid)
        send({"jsonrpc": "2.0", "id": mid, "result": {"sessionId": sid}})
    elif method == "session/resume":
        sid = params.get("sessionId", "")
        if sid.startswith("acp_sess_"):
            active_sessions.add(sid)
            send({"jsonrpc": "2.0", "id": mid, "result": {"sessionId": sid}})
        else:
            send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": "unknown session"}})
    elif method == "session/prompt":
        sid = params.get("sessionId", "")
        blocks = params.get("prompt") or []
        text = "".join(b.get("text", "") for b in blocks if isinstance(b, dict))
        if sid not in active_sessions:
            send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32602, "message": "session not active"}})
            continue

        turn_in_proc += 1

        # Emit thought chunk (must be ignored by driver).
        send({
            "jsonrpc": "2.0",
            "method": "session/update",
            "params": {
                "sessionId": sid,
                "update": {"sessionUpdate": "agent_thought_chunk", "content": {"type": "text", "text": "secret-cot"}}
            }
        })

        perm_tag = ""
        if "need-perm" in text:
            send({
                "jsonrpc": "2.0",
                "id": "perm-req-1",
                "method": "session/request_permission",
                "params": {
                    "sessionId": sid,
                    "options": [
                        {"optionId": "reject-once", "kind": "reject_once"},
                        {"optionId": "allow-once", "kind": "allow_once"}
                    ]
                }
            })
            ans = json.loads(sys.stdin.readline())
            outcome = (ans.get("result") or {}).get("outcome") or {}
            perm_tag = f"[perm={outcome.get('outcome')}:{outcome.get('optionId')}]"

        send({
            "jsonrpc": "2.0",
            "method": "session/update",
            "params": {
                "sessionId": sid,
                "update": {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": f"pid={pid}|t={turn_in_proc}|"}}
            }
        })
        send({
            "jsonrpc": "2.0",
            "method": "session/update",
            "params": {
                "sessionId": sid,
                "update": {"sessionUpdate": "agent_message_chunk", "content": {"type": "text", "text": text + perm_tag}}
            }
        })
        send({"jsonrpc": "2.0", "id": mid, "result": {"stopReason": "end_turn"}})

        if "exit-after" in text:
            sys.exit(0)
    else:
        send({"jsonrpc": "2.0", "id": mid, "error": {"code": -32601, "message": "method not found"}})
)PY";

}  // namespace

UTest child_process_bidirectional_pipes{
    "ChildProcess bidirectional stdin/stdout/stderr pipes, timeout, and graceful stop", tag{"process"}, [] {
        std::mutex err_mu;
        std::vector<std::string> err_lines;

        auto child = noema::process::ChildProcess::spawn(
            noema::process::RunSpec{
                .executable = "sh",
                .args = {"-c", "while IFS= read -r line; do printf 'out:%s\\n' \"$line\"; printf 'err:%s\\n' \"$line\" >&2; done"},
            },
            noema::process::ChildOptions{
                .on_stderr_line = [&](std::string line) {
                    std::scoped_lock lock{err_mu};
                    err_lines.push_back(std::move(line));
                },
            });
        expect(fatal(child.has_value())) << "failed to spawn sh child";
        expect(gt((*child)->pid(), static_cast<std::uint64_t>(0)));
        expect((*child)->running());

        expect(fatal((*child)->write_line("alpha").has_value()));
        auto l1 = (*child)->read_stdout_line(std::chrono::milliseconds{2000});
        expect(fatal(l1.has_value()));
        expect(eq(*l1, std::string{"out:alpha"}));

        expect(fatal((*child)->write_line("beta").has_value()));
        auto l2 = (*child)->read_stdout_line(std::chrono::milliseconds{2000});
        expect(fatal(l2.has_value()));
        expect(eq(*l2, std::string{"out:beta"}));

        // Idle timeout should return an error quickly without hanging.
        auto timed_out = (*child)->read_stdout_line(std::chrono::milliseconds{40});
        expect(!timed_out.has_value());
        expect(timed_out.error().contains("timed out"));

        int exit_code = (*child)->stop(std::chrono::milliseconds{1000});
        expect(eq(exit_code, 0));
        expect(!(*child)->running());

        auto tail = (*child)->stderr_tail();
        expect(tail.contains("err:alpha"));
        expect(tail.contains("err:beta"));

        std::scoped_lock lock{err_mu};
        expect(ge(err_lines.size(), static_cast<std::size_t>(2)));
    }};

UTest dsh_rpc_command_builder{"DshRpcDriver builds default ACP args and xlings subos wrapper", tag{"agent"}, [] {
    auto d1 = noema::agent::make_dsh_driver(noema::model::AgentConfig{
        .id = "dsh_default",
        .kind = "dsh_rpc",
        .command = "dsh",
    });
    auto spec1 = d1->build_command({});
    expect(eq(spec1.executable, std::string{"dsh"}));
    expect(fatal(spec1.args.size() == 2u));
    expect(eq(spec1.args[0], std::string{"--profile"}));
    expect(eq(spec1.args[1], std::string{"acp"}));

    auto d2 = noema::agent::make_dsh_driver(noema::model::AgentConfig{
        .id = "dsh_subos",
        .kind = "dsh_rpc",
        .command = "dsh",
        .subos_name = "agent-dsh",
    });
    auto spec2 = d2->build_command({});
    expect(eq(spec2.executable, std::string{"xlings"}));
    expect(std::ranges::contains(spec2.args, std::string{"agent-dsh"}));
    expect(std::ranges::contains(spec2.args, std::string{"acp"}));
}};

UTest dsh_rpc_persistent_acp_session_and_recovery{
    "DshRpcDriver persistent ACP JSON-RPC 2.0 session, permission auto-reply, respawn & Dispatcher E2E (isolated)",
    tag{"agent"},
    [] {
        noema::model::AppConfig cfg{
            .agents = {
                noema::model::AgentConfig{
                    .id = "dsh_mock",
                    .kind = "dsh_rpc",
                    .command = "python3",
                    .args = {"-u", "-c", std::string{kMockAcpServerScript}},
                    .bind_channels = {"qq_dsh"},
                    .enabled = true,
                },
            },
        };

        noema::router::Router router{cfg};
        noema::agent::Registry registry;
        expect(fatal(registry.register_from_config(cfg.agents[0]).has_value()));

        auto* driver = registry.find("dsh_mock");
        expect(fatal(driver != nullptr));

        // Turn 1: new session + persona + permission request + thought filtering.
        auto r1 = driver->invoke(noema::agent::InvokeContext{
            .session_id = "",
            .system_prompt = "SOUL:be-brief",
            .message = noema::model::IncomingMessage{.text = "hello need-perm"},
        });
        expect(fatal(r1.has_value())) << (r1 ? "" : r1.error());
        expect(eq(r1->session_id, std::string{"acp_sess_1"}));
        expect(r1->text.contains("t=1|"));
        expect(r1->text.contains("SOUL:be-brief"));
        expect(r1->text.contains("hello need-perm"));
        expect(r1->text.contains("[perm=selected:allow-once]"));
        expect(!r1->text.contains("secret-cot"));

        auto pid_pos_1 = r1->text.find('|');
        expect(fatal(pid_pos_1 != std::string::npos));
        std::string pid_tag_1 = r1->text.substr(0, pid_pos_1);

        // Turn 2: reuses the exact same persistent child process & active session, then mock exits after reply.
        auto r2 = driver->invoke(noema::agent::InvokeContext{
            .session_id = r1->session_id,
            .system_prompt = "SOUL:be-brief",
            .message = noema::model::IncomingMessage{.text = "second exit-after"},
        });
        expect(fatal(r2.has_value())) << (r2 ? "" : r2.error());
        expect(eq(r2->session_id, std::string{"acp_sess_1"}));
        expect(r2->text.starts_with(pid_tag_1 + "|t=2|"));
        expect(!r2->text.contains("SOUL:be-brief"));

        // Give the mock child a brief moment to complete exit(0) after flushing Turn 2.
        std::this_thread::sleep_for(std::chrono::milliseconds{40});

        // Turn 3: driver detects exited child, respawns a new process, and resumes acp_sess_1 via session/resume.
        auto r3 = driver->invoke(noema::agent::InvokeContext{
            .session_id = r1->session_id,
            .message = noema::model::IncomingMessage{.text = "after-restart"},
        });
        expect(fatal(r3.has_value())) << (r3 ? "" : r3.error());
        expect(eq(r3->session_id, std::string{"acp_sess_1"}));
        expect(r3->text.contains("|t=1|after-restart"));
        expect(!r3->text.starts_with(pid_tag_1 + "|"));

        // Turn 4: Dispatcher integration routes an incoming message and persists ACP session_id in Router.
        noema::runtime::Dispatcher dispatcher{
            cfg,
            router,
            registry,
            noema::runtime::DispatchOptions{.worker_threads = 1},
        };
        std::vector<noema::model::OutgoingMessage> sent;
        dispatcher.set_reply_sink([&](const noema::model::OutgoingMessage& out) -> std::expected<void, std::string> {
            sent.push_back(out);
            return {};
        });

        auto dispatched = dispatcher.process_sync(noema::model::IncomingMessage{
            .channel_id = "qq_dsh",
            .chat_id = "chat_900",
            .chat_type = "private",
            .text = "via-dispatcher",
        });
        expect(dispatched.error.empty()) << dispatched.error;
        expect(!dispatched.skipped);
        expect(eq(dispatched.agent_id, std::string{"dsh_mock"}));
        expect(dispatched.reply_text.contains("via-dispatcher"));
        expect(eq(sent.size(), static_cast<std::size_t>(1)));

        auto stored_sid = router.find_session("qq_dsh", "chat_900");
        expect(fatal(stored_sid.has_value()));
        expect(eq(*stored_sid, dispatched.session_id));
    }};

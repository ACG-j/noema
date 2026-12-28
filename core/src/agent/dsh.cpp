module noema.agent;

import std;
import noema.model;
import noema.process;
import noema.subos;

namespace noema::agent::detail {

using RpcId = std::variant<std::int64_t, std::string>;

enum class RpcLineKind {
    ignore,
    notification_chunk,
    server_request,
    response,
};

struct DecodedRpcLine {
    RpcLineKind kind{RpcLineKind::ignore};
    std::optional<RpcId> id{};
    std::string method{};
    std::string session_id{};
    std::string text{};
    std::string permission_option{};
    std::string error{};
};

std::expected<std::string, std::string> encode_dsh_initialize(std::int64_t id);
std::expected<std::string, std::string> encode_dsh_session_new(std::int64_t id, std::string cwd);
std::expected<std::string, std::string> encode_dsh_session_resume(
    std::int64_t id,
    std::string session_id,
    std::string cwd);
std::expected<std::string, std::string> encode_dsh_session_prompt(
    std::int64_t id,
    std::string session_id,
    std::string prompt_text);
std::optional<std::string> encode_dsh_permission_reply(const RpcId& req_id, std::string chosen_option);
std::optional<std::string> encode_dsh_method_not_found(const RpcId& req_id, std::string_view method);
DecodedRpcLine decode_dsh_rpc_line(std::string_view line);

}  // namespace noema::agent::detail

namespace noema::agent {

namespace {

bool id_matches(const std::optional<detail::RpcId>& id, std::int64_t expected) {
    return id.has_value() && std::holds_alternative<std::int64_t>(*id) &&
           std::get<std::int64_t>(*id) == expected;
}

class DshRpcDriver final : public Driver {
public:
    explicit DshRpcDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    ~DshRpcDriver() override {
        std::scoped_lock lock{mutex_};
        reset_process_locked();
    }

    std::string_view kind() const noexcept override { return "dsh_rpc"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        (void)ctx;
        std::string bin = config_.command.empty() ? "dsh" : config_.command;
        std::vector<std::string> args =
            config_.args.empty() ? std::vector<std::string>{"--profile", "acp"} : config_.args;

        if (!config_.subos_name.empty()) {
            return noema::subos::wrap_exec_spec(config_.subos_name, bin, args);
        }
        return noema::process::RunSpec{.executable = std::move(bin), .args = std::move(args)};
    }

    std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) override {
        std::scoped_lock lock{mutex_};
        bool had_live_child = child_ != nullptr && child_->running();
        auto res = invoke_once_locked(ctx);
        if (!res && had_live_child && (!child_ || !child_->running())) {
            reset_process_locked();
            res = invoke_once_locked(ctx);
        }
        return res;
    }

private:
    void reset_process_locked() {
        if (child_) {
            (void)child_->stop(std::chrono::milliseconds{400});
            child_.reset();
        }
        active_sessions_.clear();
        session_cwd_.clear();
    }

    std::expected<std::string, std::string> resolve_session_cwd_locked() const {
        if (config_.subos_name.empty()) {
            return std::filesystem::current_path().string();
        }
        auto res = noema::subos::Manager{}.exec_capture(config_.subos_name, "pwd", {});
        if (!res) {
            return std::unexpected("failed to probe subos cwd for '" + config_.subos_name + "': " + res.error());
        }
        if (res->exit_code != 0) {
            return std::unexpected("subos pwd failed for '" + config_.subos_name +
                                   "' (exit " + std::to_string(res->exit_code) + "): " + res->stderr_text);
        }
        std::string out = std::move(res->stdout_text);
        while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) {
            out.pop_back();
        }
        if (out.empty()) {
            return std::unexpected("subos pwd returned empty path for '" + config_.subos_name + "'");
        }
        return out;
    }

    std::expected<void, std::string> ensure_started_locked(const InvokeContext& ctx) {
        if (child_ && child_->running()) {
            return {};
        }
        reset_process_locked();

        auto spawned = noema::process::ChildProcess::spawn(noema::subos::resolve_run_spec(build_command(ctx)));
        if (!spawned) {
            return std::unexpected(spawned.error());
        }
        child_ = std::move(*spawned);

        std::string ignored_chunks;
        auto req_id = next_id_++;
        auto init_payload = detail::encode_dsh_initialize(req_id);
        if (!init_payload) {
            reset_process_locked();
            return std::unexpected(init_payload.error());
        }
        auto init_res = send_rpc_locked(
            req_id, "initialize", *init_payload, std::chrono::milliseconds{15000}, {}, ignored_chunks);
        if (!init_res) {
            auto tail = child_ ? child_->stderr_tail() : std::string{};
            reset_process_locked();
            if (!tail.empty()) {
                return std::unexpected(init_res.error() + " (stderr: " + tail + ")");
            }
            return std::unexpected(init_res.error());
        }
        auto cwd = resolve_session_cwd_locked();
        if (!cwd) {
            reset_process_locked();
            return std::unexpected(cwd.error());
        }
        session_cwd_ = std::move(*cwd);
        return {};
    }

    void handle_server_request_locked(const detail::DecodedRpcLine& frame) {
        if (!frame.id.has_value()) return;
        std::optional<std::string> reply;
        if (frame.method == "session/request_permission") {
            reply = detail::encode_dsh_permission_reply(*frame.id, frame.permission_option);
        } else {
            reply = detail::encode_dsh_method_not_found(*frame.id, frame.method);
        }
        if (reply && child_) {
            (void)child_->write_line(*reply);
        }
    }

    std::expected<detail::DecodedRpcLine, std::string> send_rpc_locked(
        std::int64_t req_id,
        std::string_view method,
        std::string_view encoded_request,
        std::chrono::milliseconds timeout,
        std::string_view watch_session_id,
        std::string& chunks_out) {
        if (!child_) {
            return std::unexpected("dsh_rpc child process is not running");
        }
        if (auto wr = child_->write_line(encoded_request); !wr) {
            reset_process_locked();
            return std::unexpected(wr.error());
        }

        auto deadline = std::chrono::steady_clock::now() + timeout;
        while (true) {
            auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                return std::unexpected("timed out waiting for dsh JSON-RPC response to " + std::string{method});
            }
            auto rem = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now);
            auto line = child_->read_stdout_line(rem);
            if (!line) {
                std::string err = line.error();
                if (child_ && !child_->running()) {
                    auto tail = child_->stderr_tail();
                    reset_process_locked();
                    if (!tail.empty()) {
                        err += " (stderr: " + tail + ")";
                    }
                }
                return std::unexpected(std::move(err));
            }

            auto frame = detail::decode_dsh_rpc_line(*line);
            if (frame.kind == detail::RpcLineKind::server_request) {
                handle_server_request_locked(frame);
                continue;
            }
            if (frame.kind == detail::RpcLineKind::notification_chunk) {
                if (watch_session_id.empty() || frame.session_id.empty() || frame.session_id == watch_session_id) {
                    chunks_out.append(frame.text);
                }
                continue;
            }
            if (frame.kind != detail::RpcLineKind::response || !id_matches(frame.id, req_id)) {
                continue;
            }
            if (!frame.error.empty()) {
                return std::unexpected(std::move(frame.error));
            }
            return frame;
        }
    }

    std::expected<std::pair<std::string, bool>, std::string> ensure_session_locked(
        const InvokeContext& ctx,
        const std::string& cwd) {
        std::string ignored;
        if (!ctx.session_id.empty()) {
            if (active_sessions_.contains(ctx.session_id)) {
                return std::pair{ctx.session_id, false};
            }
            auto resume_id = next_id_++;
            auto resume_payload = detail::encode_dsh_session_resume(resume_id, ctx.session_id, cwd);
            if (!resume_payload) {
                return std::unexpected(resume_payload.error());
            }
            auto resumed = send_rpc_locked(
                resume_id, "session/resume", *resume_payload, std::chrono::milliseconds{15000}, {}, ignored);
            if (resumed) {
                active_sessions_.insert(ctx.session_id);
                return std::pair{ctx.session_id, false};
            }
            if (!child_ || !child_->running()) {
                return std::unexpected(resumed.error());
            }
        }

        auto new_id = next_id_++;
        auto new_payload = detail::encode_dsh_session_new(new_id, cwd);
        if (!new_payload) {
            return std::unexpected(new_payload.error());
        }
        auto created = send_rpc_locked(
            new_id, "session/new", *new_payload, std::chrono::milliseconds{15000}, {}, ignored);
        if (!created) {
            return std::unexpected(created.error());
        }
        if (created->session_id.empty()) {
            return std::unexpected("dsh session/new response missing sessionId");
        }
        active_sessions_.insert(created->session_id);
        return std::pair{std::move(created->session_id), true};
    }

    std::expected<InvokeReply, std::string> invoke_once_locked(const InvokeContext& ctx) {
        if (auto started = ensure_started_locked(ctx); !started) {
            return std::unexpected(started.error());
        }

        auto session = ensure_session_locked(ctx, session_cwd_);
        if (!session) {
            return std::unexpected(session.error());
        }
        const auto& [session_id, is_new] = *session;

        std::string prompt_text = ctx.message.text;
        if (is_new && !ctx.system_prompt.empty()) {
            prompt_text = ctx.system_prompt + "\n\n" + ctx.message.text;
        }

        auto prompt_id = next_id_++;
        auto prompt_payload = detail::encode_dsh_session_prompt(prompt_id, session_id, std::move(prompt_text));
        if (!prompt_payload) {
            return std::unexpected(prompt_payload.error());
        }

        std::string reply_chunks;
        auto prompt_res = send_rpc_locked(
            prompt_id,
            "session/prompt",
            *prompt_payload,
            std::chrono::milliseconds{60000},
            session_id,
            reply_chunks);
        if (!prompt_res) {
            return std::unexpected(prompt_res.error());
        }

        if (reply_chunks.empty() && !prompt_res->text.empty()) {
            reply_chunks = std::move(prompt_res->text);
        }

        return InvokeReply{
            .text = std::move(reply_chunks),
            .session_id = session_id,
        };
    }

    noema::model::AgentConfig config_;
    std::mutex mutex_{};
    std::unique_ptr<noema::process::ChildProcess> child_{};
    std::unordered_set<std::string> active_sessions_{};
    std::string session_cwd_{};
    std::int64_t next_id_{1};
};

}  // namespace

std::unique_ptr<Driver> make_dsh_driver(noema::model::AgentConfig config) {
    return std::make_unique<DshRpcDriver>(std::move(config));
}

}  // namespace noema::agent

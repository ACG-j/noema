export module noema.runtime;

import std;
import noema.model;
import noema.channel;
import noema.agent;
import noema.router;
import mcpplibs.mwrap.boost.asio;

export namespace noema::runtime {

enum class BuiltinCommand {
    none,
    reset_session,
    status,
};

struct PolicyDecision {
    bool allowed{false};
    BuiltinCommand command{BuiltinCommand::none};
    std::string normalized_text{};
    std::string skip_reason{};
};

[[nodiscard]] PolicyDecision evaluate_inbound_policy(
    const noema::model::IncomingMessage& message,
    const noema::model::ChannelConfig& channel,
    bool global_require_mention = false);

[[nodiscard]] std::vector<std::string> split_reply_chunks(
    std::string_view text,
    std::size_t max_chars);

[[nodiscard]] std::string format_error_reply(
    std::string_view prefix,
    std::string_view raw_error,
    std::size_t max_chars = 240);

struct DispatchOptions {
    std::size_t worker_threads{2};
    bool require_mention_in_group{false};
};

struct DispatchResult {
    std::string channel_id{};
    std::string chat_id{};
    std::string agent_id{};
    std::string session_id{};
    std::string reply_text{};
    std::string error{};
    bool skipped{false};
    bool delivered{false};
    bool command_handled{false};
    std::size_t chunk_count{0};
};

class Dispatcher {
public:
    using ReplySink = std::function<std::expected<void, std::string>(const noema::model::OutgoingMessage&)>;
    using CompletionCallback = std::function<void(DispatchResult)>;

    Dispatcher(
        noema::model::AppConfig config,
        noema::router::Router& router,
        noema::agent::Registry& registry,
        DispatchOptions options = {});
    ~Dispatcher();

    Dispatcher(const Dispatcher&) = delete;
    Dispatcher& operator=(const Dispatcher&) = delete;

    void set_reply_sink(ReplySink sink);
    void set_on_complete(CompletionCallback cb);

    std::expected<std::size_t, std::string> start_channels(
        boost::asio::io_context& io,
        noema::channel::OneBotClient::StatusCallback on_status = {});
    std::expected<void, std::string> apply_config(const noema::model::AppConfig& config);
    void stop_channels();

    [[nodiscard]] DispatchResult process_sync(
        const noema::model::IncomingMessage& message,
        bool deliver = true);
    void enqueue(noema::model::IncomingMessage message);
    void stop();

    [[nodiscard]] std::size_t channel_count() const noexcept;
    [[nodiscard]] std::size_t connected_channel_count() const noexcept;
    [[nodiscard]] std::size_t forward_bridge_count() const noexcept;
    [[nodiscard]] std::vector<noema::model::ChannelRuntimeState> channel_states() const;

private:
    using WorkerStrand = boost::asio::strand<boost::asio::thread_pool::executor_type>;

    struct ForwardBridge {
        noema::model::AgentConfig agent_config{};
        std::unique_ptr<noema::channel::OneBotClient> upstream{};
    };

    WorkerStrand strand_for(std::string_view channel_id, std::string_view chat_id);
    [[nodiscard]] noema::model::ChannelConfig channel_config_for(std::string_view channel_id) const;
    std::expected<void, std::string> deliver_reply(const noema::model::OutgoingMessage& outgoing);
    void deliver_chunks(
        const noema::model::IncomingMessage& message,
        std::string_view text,
        std::size_t max_reply_chars,
        DispatchResult& result);
    DispatchResult handle_builtin_command(
        BuiltinCommand command,
        const noema::model::IncomingMessage& message,
        const noema::model::ChannelConfig& channel_cfg,
        bool deliver);
    [[nodiscard]] std::optional<noema::model::AgentConfig> resolve_miyu_forward_agent_for(
        const noema::model::AppConfig& cfg,
        std::string_view channel_id) const;
    std::expected<void, std::string> reconcile_channels_locked(
        const noema::model::AppConfig& target_cfg,
        std::vector<std::unique_ptr<noema::channel::OneBotClient>>& to_stop);

    noema::model::AppConfig config_;
    noema::router::Router& router_;
    noema::agent::Registry& registry_;
    DispatchOptions options_;

    std::unique_ptr<boost::asio::thread_pool> pool_{};
    mutable std::mutex mutex_{};
    boost::asio::io_context* io_{nullptr};
    noema::channel::OneBotClient::StatusCallback status_cb_{};
    std::unordered_map<std::string, std::unique_ptr<noema::channel::OneBotClient>> channels_{};
    std::unordered_map<std::string, noema::model::ChannelConfig> channel_configs_{};
    std::unordered_map<std::string, ForwardBridge> forward_bridges_{};
    std::unordered_map<std::string, WorkerStrand> chat_strands_{};
    ReplySink reply_sink_{};
    CompletionCallback on_complete_{};
    std::atomic<bool> stopping_{false};
};

}  // namespace noema::runtime

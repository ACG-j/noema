export module noema.model;

import std;

export namespace noema::model {

struct ChannelConfig {
    std::string id{};
    std::string protocol{"onebot_v11"};
    std::string driver{"deepsuki"};
    std::string subos_name{};
    std::string endpoint{};
    std::string access_token{};
    std::string tls_ca_file{};
    std::string admin_url{};
    bool enabled{true};
    bool require_mention_in_group{false};
    std::vector<std::string> allow_groups{};
    std::vector<std::string> allow_users{};
    std::vector<std::string> trigger_prefixes{};
    std::size_t max_reply_chars{2000};
    bool reply_on_error{true};
    std::string error_reply_prefix{"[noema] "};
};

struct AgentConfig {
    std::string id{};
    std::string kind{"claude_cli"};
    std::string command{};
    std::vector<std::string> args{};
    std::string subos_name{};
    std::string endpoint{};
    std::string access_token{};
    std::string self_id{};
    std::string persona_file{};
    std::string persona_name{};
    std::string admin_url{};
    std::vector<std::string> bind_channels{};
    bool enabled{true};
};

struct AppConfig {
    std::string listen_host{"127.0.0.1"};
    std::uint16_t listen_port{8787};
    std::string web_dist_dir{"apps/web/dist"};
    std::string personas_dir{"config/personas"};
    std::string sessions_file{};
    std::string api_token{};
    std::vector<std::string> cors_origins{};
    std::string default_agent_id{};
    std::vector<ChannelConfig> channels{};
    std::vector<AgentConfig> agents{};
};

struct IncomingMessage {
    std::string channel_id{};
    std::string chat_id{};
    std::string chat_type{"group"};
    std::string sender_id{};
    std::string sender_name{};
    std::string text{};
    std::vector<std::string> attachments{};
    bool mentioned_self{false};
    std::int64_t timestamp{0};
};

struct OutgoingMessage {
    std::string channel_id{};
    std::string chat_id{};
    std::string chat_type{"group"};
    std::string text{};
};

struct BindingView {
    std::string channel_id{};
    std::string agent_id{};
};

struct SessionView {
    std::string key{};
    std::string session_id{};
};

struct PersonaDocument {
    std::string agent_id{};
    std::string path{};
    std::string content{};
};

struct ChannelRuntimeState {
    std::string id{};
    bool enabled{false};
    bool active{false};
    bool connected{false};
    std::string mode{"agent"};
    std::string forward_agent_id{};
    bool upstream_connected{false};
};

struct DispatchRequest {
    std::string channel_id{};
    std::string agent_id{};
    std::string chat_id{"debug"};
    std::string chat_type{"private"};
    std::string sender_id{"local"};
    std::string sender_name{"local"};
    std::string text{};
    bool mentioned_self{true};
    bool deliver{false};
};

struct DispatchResponse {
    bool ok{false};
    bool skipped{false};
    bool delivered{false};
    std::string channel_id{};
    std::string chat_id{};
    std::string agent_id{};
    std::string session_id{};
    std::string reply_text{};
    std::string error{};
};

struct LogEntry {
    std::uint64_t seq{0};
    std::int64_t timestamp_ms{0};
    std::string level{"info"};
    std::string source{"noema"};
    std::string message{};
};

struct AgentCapabilitiesView {
    std::string kind{};
    std::string label{};
    std::string description{};
    bool supports_persona_file{false};
    bool supports_persona_name{false};
    bool is_relay{false};
    bool uses_command{false};
    bool uses_endpoint{false};
};

struct ChannelDriverView {
    std::string driver{};
    std::string label{};
    std::string description{};
    std::string default_endpoint{};
};

struct CapabilitiesSnapshot {
    std::vector<AgentCapabilitiesView> agent_kinds{};
    std::vector<ChannelDriverView> channel_drivers{};
};

struct RuntimeStats {
    std::uint64_t received{0};
    std::uint64_t replied{0};
    std::uint64_t errors{0};
    std::uint64_t skipped{0};
    std::int64_t started_at_ms{0};
};

struct SettingsSnapshot {
    std::string default_agent_id{};
    bool api_token_set{false};
    std::vector<std::string> cors_origins{};
};

struct StatusSnapshot {
    std::string service{"noema"};
    std::string version{"0.1.0"};
    std::string listen_host{};
    std::uint16_t listen_port{0};
    std::size_t channel_count{0};
    std::size_t agent_count{0};
    std::size_t active_sessions{0};
    std::size_t connected_channels{0};
    std::size_t forward_bridges{0};
    std::vector<std::string> enabled_channels{};
    std::vector<std::string> enabled_agents{};
    std::vector<ChannelRuntimeState> channel_states{};
    RuntimeStats stats{};
};

[[nodiscard]] std::expected<void, std::string> write_file_atomic(
    const std::filesystem::path& path,
    std::string_view content);

std::expected<std::string, std::string> to_json(const AppConfig& config);
std::expected<AppConfig, std::string> parse_config_json(std::string_view json_text);
std::expected<AppConfig, std::string> load_config_file(const std::filesystem::path& path);
std::expected<void, std::string> save_config_file(const std::filesystem::path& path, const AppConfig& config);

std::expected<std::vector<SessionView>, std::string> load_sessions_file(const std::filesystem::path& path);
std::expected<void, std::string> save_sessions_file(
    const std::filesystem::path& path,
    const std::vector<SessionView>& sessions);

std::expected<std::string, std::string> to_json(const ChannelConfig& channel);
std::expected<std::string, std::string> to_json(const std::vector<ChannelConfig>& channels);
std::expected<ChannelConfig, std::string> parse_channel_json(std::string_view json_text);

std::expected<std::string, std::string> to_json(const AgentConfig& agent);
std::expected<std::string, std::string> to_json(const std::vector<AgentConfig>& agents);
std::expected<AgentConfig, std::string> parse_agent_json(std::string_view json_text);

std::expected<std::string, std::string> to_json(const std::vector<BindingView>& bindings);
std::expected<std::string, std::string> to_json(const std::vector<SessionView>& sessions);
std::expected<std::string, std::string> to_json(const PersonaDocument& doc);
std::expected<PersonaDocument, std::string> parse_persona_json(std::string_view json_text);

std::expected<std::string, std::string> to_json(const std::vector<ChannelRuntimeState>& states);
std::expected<DispatchRequest, std::string> parse_dispatch_request_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const DispatchResponse& response);
std::expected<std::string, std::string> to_json(const LogEntry& entry);
std::expected<std::string, std::string> to_json(const std::vector<LogEntry>& entries);

std::expected<std::string, std::string> to_json(const CapabilitiesSnapshot& snapshot);
std::expected<std::string, std::string> to_json(const SettingsSnapshot& snapshot);
std::expected<std::string, std::string> to_json(const StatusSnapshot& snapshot);
std::expected<std::string, std::string> to_json(const IncomingMessage& msg);
std::expected<IncomingMessage, std::string> parse_incoming_json(std::string_view json_text);

}  // namespace noema::model

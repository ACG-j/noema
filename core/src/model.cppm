export module noema.model;

import std;

export namespace noema::model {

inline constexpr std::string_view kVersion = "0.0.1-rc2";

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
    std::string kind{"acp"};
    std::string command{};
    std::vector<std::string> args{};
    std::string subos_name{};
    std::string persona_file{};
    std::string admin_url{};
    std::vector<std::string> bind_channels{};
    bool enabled{true};
};

struct ManagedServiceConfig {
    std::string id{};
    std::string label{};
    std::string role{"service"};
    std::string kind{"command"};
    std::string deploy_mode{};
    std::string unit{};
    std::string subos_name{};
    std::string command{};
    std::vector<std::string> start_args{};
    std::vector<std::string> stop_args{};
    std::vector<std::string> restart_args{};
    std::vector<std::string> status_args{};
    std::vector<std::string> logs_args{};
    std::string status_file{};
    std::string log_file{};
    std::string admin_url{};
    std::string backend_kind{};
    std::string backend_url{};
    std::string backend_env_file{};
    std::string backend_config_file{};
    std::string bound_mode{};
    std::string bound_target{};
    std::string bound_channel_id{};
    std::string note{};
};

struct ManagedServiceState {
    std::string id{};
    std::string label{};
    std::string role{};
    std::string kind{};
    std::string deploy_mode{};
    std::string unit{};
    std::string subos_name{};
    std::string admin_url{};
    std::string backend_kind{};
    std::string backend_url{};
    bool has_backend{false};
    std::string bound_mode{};
    std::string bound_target{};
    std::string bound_channel_id{};
    bool has_config_file{false};
    std::uint16_t reverse_ws_port{0};
    std::string note{};
    bool running{false};
    bool can_start{false};
    bool can_stop{false};
    bool can_restart{false};
    bool peer_connected{false};
    std::string peer_id{};
    std::string peer_impl{};
    std::string peer_version{};
    std::string status_text{};
    std::string error{};
};

struct CreateServiceRequest {
    std::string id{};
    std::string label{};
    std::string driver{"deepsuki"};
    std::string mode{"deploy"};  // "deploy" | "attach"
    std::uint16_t webui_port{0};
    std::uint16_t qsign_port{18080};
    std::uint16_t onebot_port{0};
    std::string backend_url{};
    std::string backend_env_file{};
    std::string backend_config_file{};
    std::string endpoint_url{};
    std::string unit{};
    std::string subos_name{};
    std::string bind_mode{};  // "native" | "channel" | ""
    std::string bind_target{};
    std::uint16_t bind_port{8301};
    bool start_now{false};
};

struct ServiceBindingRequest {
    std::string mode{};  // "native" | "channel" | "none" | ""
    std::string target{};
    std::uint16_t reverse_ws_port{8301};
    std::string endpoint{};
    std::uint16_t onebot_port{0};
    bool restart{false};
};

struct ServiceBindingResponse {
    bool ok{false};
    std::string id{};
    std::string bound_mode{};
    std::string bound_target{};
    std::string bound_channel_id{};
    bool restart_required{false};
    bool restarted{false};
    std::string detail{};
};

struct SetupXlingsProbe {
    bool available{false};
    std::string path{};
    std::string version{};
    bool deepsuki_available{false};
    bool deepsuki_installed{false};
    std::string deepsuki_version{};
    bool miyu_available{false};
    bool miyu_installed{false};
    std::string miyu_version{};
};

struct SetupSubosPrereqProbe {
    bool bwrap_available{false};
    std::string bwrap_path{};
    bool pasta_available{false};
    std::string pasta_path{};
    bool ready{false};
    std::string missing_hint{};
};

struct SetupMiyuProbe {
    bool host_installed{false};
    std::string host_path{};
    std::string install_source{};  // "xlings" | "host" | "subos" | ""
    std::string version{};
    bool im_installed{false};
    bool im_running{false};
    bool im_peer_connected{false};
    std::vector<std::string> im_hosts{};
    std::vector<std::uint16_t> im_ports{};
    bool subos_exists{false};
    std::string subos_name{"noema-miyu"};
    bool subos_installed{false};
    std::string official_install_cmd{};
};

struct SetupBackendProbe {
    std::string id{"qq_deepsuki"};
    bool service_registered{false};
    bool subos_exists{false};
    std::string subos_name{"noema-qq-deepsuki"};
    bool systemd_unit_exists{false};
    bool running{false};
    bool webui_reachable{false};
    bool has_env_file{false};
    std::string backend_url{};
};

struct SetupCliAgentProbe {
    std::string id{};
    std::string label{};
    std::string command{};
    std::vector<std::string> args{};
    bool installed{false};
    std::string path{};
};

struct SetupProbe {
    SetupXlingsProbe xlings{};
    SetupSubosPrereqProbe subos_prereq{};
    SetupMiyuProbe miyu{};
    SetupBackendProbe deepsuki{};
    std::vector<SetupBackendProbe> backends{};
    std::vector<SetupCliAgentProbe> cli_agents{};
    std::string active_mode{};
    std::string active_agent{};
    bool ready{false};
};

struct SetupApplyRequest {
    std::string default_agent{"miyu"};
    std::string miyu_mode{"host"};
    std::string channel_platform{"qq"};
    std::string channel_backend{"deepsuki"};
    std::uint16_t deepsuki_port{8301};
    bool deploy_missing{true};
    bool start_services{true};
};

struct SetupStepResult {
    std::string step{};
    std::string status{"ok"};
    std::string detail{};
};

struct SetupJobStatus {
    bool running{false};
    bool ok{false};
    std::string phase{};
    std::string error{};
    std::string next_route{};
    std::vector<SetupStepResult> steps{};
};

struct ComponentVersionInfo {
    std::string id{};
    std::string label{};
    std::string source{};
    bool installed{false};
    std::string current_version{};
    std::string runtime_version{};
    std::string plugin_version{};
    std::string latest_version{};
    std::string index_version{};
    bool update_available{false};
    bool can_auto_update{false};
    std::string update_hint{};
    std::string release_url{};
    std::string release_notes{};
    std::string error{};
};

struct VersionsSnapshot {
    std::vector<ComponentVersionInfo> components{};
    std::int64_t checked_at_ms{0};
};

struct VersionUpdateRequest {
    bool refresh_index{true};
    bool upgrade_core{true};
    bool upgrade_plugins{false};
    bool restart_after_update{true};
};

struct VersionUpdateResult {
    bool ok{false};
    std::string id{};
    bool updated{false};
    std::string before_version{};
    std::string after_version{};
    bool restarted{false};
    std::string restart_detail{};
    std::string output{};
    std::string error{};
    std::vector<SetupStepResult> steps{};
};

struct ServiceLogsResponse {
    std::string id{};
    std::string source{};
    std::string content{};
};

struct RuntimeUpgradeRequest {
    std::string version{};
    bool restart{true};
};

struct RuntimeUpgradeResponse {
    bool ok{false};
    std::string id{};
    std::string target_version{};
    std::string binary_path{};
    std::string backup_path{};
    std::vector<std::string> restarted_services{};
    std::string detail{};
    std::string error{};
};

struct AppConfig {
    std::string listen_host{"127.0.0.1"};
    std::uint16_t listen_port{8787};
    std::string web_dist_dir{"apps/web/dist"};
    std::string personas_dir{"config/personas"};
    std::string sessions_file{};
    std::string log_file{};
    std::string api_token{};
    std::vector<std::string> cors_origins{};
    std::string default_agent_id{};
    std::vector<ChannelConfig> channels{};
    std::vector<AgentConfig> agents{};
    std::vector<ManagedServiceConfig> services{};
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
    bool uses_command{false};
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
    std::string version{std::string{kVersion}};
    std::string listen_host{};
    std::uint16_t listen_port{0};
    std::size_t channel_count{0};
    std::size_t agent_count{0};
    std::size_t active_sessions{0};
    std::size_t connected_channels{0};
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

std::expected<std::string, std::string> to_json(const std::vector<ManagedServiceConfig>& services);
std::expected<std::string, std::string> to_json(const ManagedServiceState& state);
std::expected<std::string, std::string> to_json(const std::vector<ManagedServiceState>& states);
std::expected<std::vector<ManagedServiceState>, std::string> parse_service_states_json(std::string_view json_text);
std::expected<CreateServiceRequest, std::string> parse_create_service_json(std::string_view json_text);
std::expected<ServiceBindingRequest, std::string> parse_service_binding_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const ServiceBindingRequest& req);
std::expected<std::string, std::string> to_json(const ServiceBindingResponse& resp);
std::expected<std::string, std::string> to_json(const ServiceLogsResponse& logs);
std::expected<ServiceLogsResponse, std::string> parse_service_logs_json(std::string_view json_text);
std::expected<RuntimeUpgradeRequest, std::string> parse_runtime_upgrade_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const RuntimeUpgradeResponse& resp);
std::expected<std::string, std::string> to_json(const SetupProbe& probe);
std::expected<SetupProbe, std::string> parse_setup_probe_json(std::string_view json_text);
std::expected<SetupApplyRequest, std::string> parse_setup_apply_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const SetupJobStatus& status);
std::expected<std::string, std::string> to_json(const VersionsSnapshot& snapshot);
std::expected<VersionsSnapshot, std::string> parse_versions_snapshot_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const VersionUpdateRequest& req);
std::expected<VersionUpdateRequest, std::string> parse_version_update_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const VersionUpdateResult& result);
std::expected<VersionUpdateResult, std::string> parse_version_update_result_json(std::string_view json_text);
std::expected<std::string, std::string> to_json(const CapabilitiesSnapshot& snapshot);
std::expected<std::string, std::string> to_json(const SettingsSnapshot& snapshot);
std::expected<std::string, std::string> to_json(const StatusSnapshot& snapshot);
std::expected<std::string, std::string> to_json(const IncomingMessage& msg);
std::expected<IncomingMessage, std::string> parse_incoming_json(std::string_view json_text);

[[nodiscard]] std::filesystem::path expand_home_path(std::string_view raw);
[[nodiscard]] std::filesystem::path xlings_home_dir();
[[nodiscard]] std::filesystem::path default_user_config_path();
[[nodiscard]] std::filesystem::path default_user_state_dir();
[[nodiscard]] std::filesystem::path detect_web_dist_dir(std::string_view argv0 = {});
[[nodiscard]] std::filesystem::path resolve_config_path(std::string_view explicit_path = {});
[[nodiscard]] AppConfig make_default_config(std::string_view argv0 = {});

}  // namespace noema::model

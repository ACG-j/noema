module noema.model;

import std;
import mcpplibs.mwrap.glaze;

namespace noema::model {

namespace {

std::atomic<std::uint64_t> g_atomic_write_seq{1};

template <class T>
std::expected<std::string, std::string> encode_pretty(const T& value) {
    auto out = glz::write<glz::opts{.prettify = true}>(value);
    if (!out) {
        return std::unexpected(std::string{"glaze serialize failed: "} + glz::format_error(out.error()));
    }
    return *out;
}

template <class T>
std::expected<T, std::string> decode_json(std::string_view json_text) {
    T obj{};
    auto ec = glz::read_json(obj, json_text);
    if (ec) {
        return std::unexpected(glz::format_error(ec));
    }
    return obj;
}

}  // namespace

std::expected<void, std::string> write_file_atomic(const std::filesystem::path& path, std::string_view content) {
    if (path.empty()) {
        return std::unexpected("atomic write path is empty");
    }

    if (path.has_parent_path()) {
        std::error_code dir_ec;
        std::filesystem::create_directories(path.parent_path(), dir_ec);
        if (dir_ec) {
            return std::unexpected("failed to create parent directory for " + path.string() + ": " + dir_ec.message());
        }
    }

    auto seq = g_atomic_write_seq.fetch_add(1, std::memory_order_relaxed);
    auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    std::filesystem::path tmp_path = path;
    tmp_path += ".tmp." + std::to_string(ticks) + "." + std::to_string(seq);

    {
        std::ofstream ofs(tmp_path, std::ios::binary | std::ios::trunc);
        if (!ofs) {
            return std::unexpected("failed to open temp file for atomic write: " + tmp_path.string());
        }
        ofs.write(content.data(), static_cast<std::streamsize>(content.size()));
        ofs.flush();
        if (!ofs.good()) {
            ofs.close();
            std::error_code rm_ec;
            std::filesystem::remove(tmp_path, rm_ec);
            return std::unexpected("failed to flush temp file for atomic write: " + tmp_path.string());
        }
    }

    std::error_code rename_ec;
    std::filesystem::rename(tmp_path, path, rename_ec);
    if (rename_ec) {
        std::error_code rm_ec;
        std::filesystem::remove(tmp_path, rm_ec);
        return std::unexpected("failed to atomically rename temp file to " + path.string() + ": " +
                               rename_ec.message());
    }
    return {};
}

std::expected<std::string, std::string> to_json(const AppConfig& config) {
    return encode_pretty(config);
}

std::expected<AppConfig, std::string> parse_config_json(std::string_view json_text) {
    return decode_json<AppConfig>(json_text);
}

std::expected<AppConfig, std::string> load_config_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return std::unexpected("failed to open config file: " + path.string());
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return parse_config_json(content);
}

std::expected<void, std::string> save_config_file(const std::filesystem::path& path, const AppConfig& config) {
    auto encoded = to_json(config);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    encoded->push_back('\n');
    return write_file_atomic(path, *encoded);
}

std::expected<std::vector<SessionView>, std::string> load_sessions_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return std::unexpected("failed to open sessions file: " + path.string());
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return decode_json<std::vector<SessionView>>(content);
}

std::expected<void, std::string> save_sessions_file(
    const std::filesystem::path& path,
    const std::vector<SessionView>& sessions) {
    auto encoded = to_json(sessions);
    if (!encoded) {
        return std::unexpected(encoded.error());
    }
    encoded->push_back('\n');
    return write_file_atomic(path, *encoded);
}

std::expected<std::string, std::string> to_json(const ChannelConfig& channel) {
    return encode_pretty(channel);
}

std::expected<std::string, std::string> to_json(const std::vector<ChannelConfig>& channels) {
    return encode_pretty(channels);
}

std::expected<ChannelConfig, std::string> parse_channel_json(std::string_view json_text) {
    return decode_json<ChannelConfig>(json_text);
}

std::expected<std::string, std::string> to_json(const AgentConfig& agent) {
    return encode_pretty(agent);
}

std::expected<std::string, std::string> to_json(const std::vector<AgentConfig>& agents) {
    return encode_pretty(agents);
}

std::expected<AgentConfig, std::string> parse_agent_json(std::string_view json_text) {
    return decode_json<AgentConfig>(json_text);
}

std::expected<std::string, std::string> to_json(const std::vector<BindingView>& bindings) {
    return encode_pretty(bindings);
}

std::expected<std::string, std::string> to_json(const std::vector<SessionView>& sessions) {
    return encode_pretty(sessions);
}

std::expected<std::string, std::string> to_json(const PersonaDocument& doc) {
    return encode_pretty(doc);
}

std::expected<PersonaDocument, std::string> parse_persona_json(std::string_view json_text) {
    return decode_json<PersonaDocument>(json_text);
}

std::expected<std::string, std::string> to_json(const std::vector<ChannelRuntimeState>& states) {
    return encode_pretty(states);
}

std::expected<DispatchRequest, std::string> parse_dispatch_request_json(std::string_view json_text) {
    return decode_json<DispatchRequest>(json_text);
}

std::expected<std::string, std::string> to_json(const DispatchResponse& response) {
    return encode_pretty(response);
}

std::expected<std::string, std::string> to_json(const LogEntry& entry) {
    return encode_pretty(entry);
}

std::expected<std::string, std::string> to_json(const std::vector<LogEntry>& entries) {
    return encode_pretty(entries);
}

std::expected<std::string, std::string> to_json(const std::vector<ManagedServiceConfig>& services) {
    return encode_pretty(services);
}

std::expected<std::string, std::string> to_json(const ManagedServiceState& state) {
    return encode_pretty(state);
}

std::expected<std::string, std::string> to_json(const std::vector<ManagedServiceState>& states) {
    return encode_pretty(states);
}

std::expected<std::vector<ManagedServiceState>, std::string> parse_service_states_json(std::string_view json_text) {
    return decode_json<std::vector<ManagedServiceState>>(json_text);
}

std::expected<CreateServiceRequest, std::string> parse_create_service_json(std::string_view json_text) {
    return decode_json<CreateServiceRequest>(json_text);
}

std::expected<ServiceBindingRequest, std::string> parse_service_binding_json(std::string_view json_text) {
    return decode_json<ServiceBindingRequest>(json_text);
}

std::expected<std::string, std::string> to_json(const ServiceBindingRequest& req) {
    return encode_pretty(req);
}

std::expected<std::string, std::string> to_json(const ServiceBindingResponse& resp) {
    return encode_pretty(resp);
}

std::expected<std::string, std::string> to_json(const ServiceLogsResponse& logs) {
    return encode_pretty(logs);
}

std::expected<ServiceLogsResponse, std::string> parse_service_logs_json(std::string_view json_text) {
    return decode_json<ServiceLogsResponse>(json_text);
}

std::expected<std::string, std::string> to_json(const SetupProbe& probe) {
    return encode_pretty(probe);
}

std::expected<SetupProbe, std::string> parse_setup_probe_json(std::string_view json_text) {
    return decode_json<SetupProbe>(json_text);
}

std::expected<SetupApplyRequest, std::string> parse_setup_apply_json(std::string_view json_text) {
    return decode_json<SetupApplyRequest>(json_text);
}

std::expected<std::string, std::string> to_json(const SetupJobStatus& status) {
    return encode_pretty(status);
}

std::expected<std::string, std::string> to_json(const VersionsSnapshot& snapshot) {
    return encode_pretty(snapshot);
}

std::expected<VersionsSnapshot, std::string> parse_versions_snapshot_json(std::string_view json_text) {
    return decode_json<VersionsSnapshot>(json_text);
}

std::expected<std::string, std::string> to_json(const VersionUpdateRequest& req) {
    return encode_pretty(req);
}

std::expected<VersionUpdateRequest, std::string> parse_version_update_json(std::string_view json_text) {
    return decode_json<VersionUpdateRequest>(json_text);
}

std::expected<std::string, std::string> to_json(const VersionUpdateResult& result) {
    return encode_pretty(result);
}

std::expected<VersionUpdateResult, std::string> parse_version_update_result_json(std::string_view json_text) {
    return decode_json<VersionUpdateResult>(json_text);
}

std::expected<RuntimeUpgradeRequest, std::string> parse_runtime_upgrade_json(std::string_view json_text) {
    return decode_json<RuntimeUpgradeRequest>(json_text);
}

std::expected<std::string, std::string> to_json(const RuntimeUpgradeResponse& resp) {
    return encode_pretty(resp);
}

std::expected<std::string, std::string> to_json(const CapabilitiesSnapshot& snapshot) {
    return encode_pretty(snapshot);
}

std::expected<std::string, std::string> to_json(const SettingsSnapshot& snapshot) {
    return encode_pretty(snapshot);
}

std::expected<std::string, std::string> to_json(const StatusSnapshot& snapshot) {
    return encode_pretty(snapshot);
}

std::expected<std::string, std::string> to_json(const IncomingMessage& msg) {
    return encode_pretty(msg);
}

std::expected<IncomingMessage, std::string> parse_incoming_json(std::string_view json_text) {
    return decode_json<IncomingMessage>(json_text);
}

}  // namespace noema::model

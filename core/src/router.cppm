export module noema.router;

import std;
import noema.model;

export namespace noema::router {

std::expected<std::string, std::string> load_persona_file(const std::filesystem::path& path);
std::expected<void, std::string> save_persona_file(const std::filesystem::path& path, std::string_view content);

class Router {
public:
    explicit Router(const noema::model::AppConfig& config);

    void rebuild_bindings(const noema::model::AppConfig& config);

    std::expected<void, std::string> attach_sessions_file(std::filesystem::path path);
    [[nodiscard]] std::expected<void, std::string> persist_sessions() const;

    [[nodiscard]] std::optional<std::string> resolve_agent(std::string_view channel_id) const;
    [[nodiscard]] std::vector<noema::model::BindingView> list_bindings() const;

    [[nodiscard]] std::optional<std::string> find_session(
        std::string_view channel_id,
        std::string_view chat_id) const;
    [[nodiscard]] std::string session_for(std::string_view channel_id, std::string_view chat_id);
    void update_session(std::string_view channel_id, std::string_view chat_id, std::string session_id);
    [[nodiscard]] bool delete_session_by_key(std::string_view key);
    [[nodiscard]] std::vector<noema::model::SessionView> list_sessions() const;
    [[nodiscard]] std::size_t session_count() const noexcept;

private:
    [[nodiscard]] std::vector<noema::model::SessionView> list_sessions_locked() const;

    mutable std::mutex mutex_{};
    std::filesystem::path sessions_file_{};
    std::unordered_map<std::string, std::string> channel_to_agent_{};
    std::unordered_map<std::string, std::string> sessions_{};
    std::uint64_t next_session_seq_{1};
};

}  // namespace noema::router

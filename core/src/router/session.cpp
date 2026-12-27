module noema.router;

import std;
import noema.model;

namespace noema::router {

namespace {

std::string make_session_key(std::string_view channel_id, std::string_view chat_id) {
    std::string key;
    key.reserve(channel_id.size() + chat_id.size() + 1);
    key.append(channel_id);
    key.push_back(':');
    key.append(chat_id);
    return key;
}

}  // namespace

Router::Router(const noema::model::AppConfig& config) {
    rebuild_bindings(config);
}

void Router::rebuild_bindings(const noema::model::AppConfig& config) {
    std::scoped_lock lock{mutex_};
    channel_to_agent_.clear();
    for (const auto& agent : config.agents) {
        if (!agent.enabled) continue;
        for (const auto& channel_id : agent.bind_channels) {
            channel_to_agent_[channel_id] = agent.id;
        }
    }
}

std::expected<void, std::string> Router::attach_sessions_file(std::filesystem::path path) {
    if (path.empty()) {
        std::scoped_lock lock{mutex_};
        sessions_file_.clear();
        return {};
    }

    std::vector<noema::model::SessionView> loaded;
    if (std::filesystem::exists(path)) {
        auto parsed = noema::model::load_sessions_file(path);
        if (!parsed) {
            return std::unexpected(parsed.error());
        }
        loaded = std::move(*parsed);
    }

    std::scoped_lock lock{mutex_};
    sessions_file_ = std::move(path);
    for (const auto& entry : loaded) {
        if (!entry.key.empty() && !entry.session_id.empty()) {
            sessions_[entry.key] = entry.session_id;
        }
    }
    return {};
}

std::vector<noema::model::SessionView> Router::list_sessions_locked() const {
    std::vector<noema::model::SessionView> out;
    out.reserve(sessions_.size());
    for (const auto& [k, sid] : sessions_) {
        out.push_back(noema::model::SessionView{.key = k, .session_id = sid});
    }
    std::ranges::sort(out, {}, &noema::model::SessionView::key);
    return out;
}

std::expected<void, std::string> Router::persist_sessions() const {
    std::filesystem::path target;
    std::vector<noema::model::SessionView> snapshot;
    {
        std::scoped_lock lock{mutex_};
        if (sessions_file_.empty()) {
            return {};
        }
        target = sessions_file_;
        snapshot = list_sessions_locked();
    }
    return noema::model::save_sessions_file(target, snapshot);
}

std::optional<std::string> Router::resolve_agent(std::string_view channel_id) const {
    std::scoped_lock lock{mutex_};
    auto it = channel_to_agent_.find(std::string{channel_id});
    if (it == channel_to_agent_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::vector<noema::model::BindingView> Router::list_bindings() const {
    std::scoped_lock lock{mutex_};
    std::vector<noema::model::BindingView> out;
    out.reserve(channel_to_agent_.size());
    for (const auto& [ch, ag] : channel_to_agent_) {
        out.push_back(noema::model::BindingView{.channel_id = ch, .agent_id = ag});
    }
    std::ranges::sort(out, {}, &noema::model::BindingView::channel_id);
    return out;
}

std::optional<std::string> Router::find_session(std::string_view channel_id, std::string_view chat_id) const {
    std::scoped_lock lock{mutex_};
    auto it = sessions_.find(make_session_key(channel_id, chat_id));
    if (it == sessions_.end()) {
        return std::nullopt;
    }
    return it->second;
}

std::string Router::session_for(std::string_view channel_id, std::string_view chat_id) {
    std::filesystem::path persist_path;
    std::vector<noema::model::SessionView> snapshot;
    std::string created;
    {
        std::scoped_lock lock{mutex_};
        auto key = make_session_key(channel_id, chat_id);
        if (auto it = sessions_.find(key); it != sessions_.end()) {
            return it->second;
        }
        created = "sess_" + std::to_string(next_session_seq_++);
        sessions_.emplace(std::move(key), created);
        if (!sessions_file_.empty()) {
            persist_path = sessions_file_;
            snapshot = list_sessions_locked();
        }
    }
    if (!persist_path.empty()) {
        (void)noema::model::save_sessions_file(persist_path, snapshot);
    }
    return created;
}

void Router::update_session(std::string_view channel_id, std::string_view chat_id, std::string session_id) {
    if (session_id.empty()) {
        return;
    }
    std::filesystem::path persist_path;
    std::vector<noema::model::SessionView> snapshot;
    {
        std::scoped_lock lock{mutex_};
        auto key = make_session_key(channel_id, chat_id);
        auto it = sessions_.find(key);
        if (it != sessions_.end() && it->second == session_id) {
            return;
        }
        sessions_[std::move(key)] = std::move(session_id);
        if (!sessions_file_.empty()) {
            persist_path = sessions_file_;
            snapshot = list_sessions_locked();
        }
    }
    if (!persist_path.empty()) {
        (void)noema::model::save_sessions_file(persist_path, snapshot);
    }
}

bool Router::delete_session_by_key(std::string_view key) {
    std::filesystem::path persist_path;
    std::vector<noema::model::SessionView> snapshot;
    bool removed = false;
    {
        std::scoped_lock lock{mutex_};
        removed = sessions_.erase(std::string{key}) > 0;
        if (removed && !sessions_file_.empty()) {
            persist_path = sessions_file_;
            snapshot = list_sessions_locked();
        }
    }
    if (!persist_path.empty()) {
        (void)noema::model::save_sessions_file(persist_path, snapshot);
    }
    return removed;
}

std::vector<noema::model::SessionView> Router::list_sessions() const {
    std::scoped_lock lock{mutex_};
    return list_sessions_locked();
}

std::size_t Router::session_count() const noexcept {
    std::scoped_lock lock{mutex_};
    return sessions_.size();
}

}  // namespace noema::router

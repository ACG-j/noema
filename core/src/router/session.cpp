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
    std::scoped_lock lock{mutex_};
    auto key = make_session_key(channel_id, chat_id);
    if (auto it = sessions_.find(key); it != sessions_.end()) {
        return it->second;
    }
    auto created = "sess_" + std::to_string(next_session_seq_++);
    sessions_.emplace(std::move(key), created);
    return created;
}

void Router::update_session(std::string_view channel_id, std::string_view chat_id, std::string session_id) {
    if (session_id.empty()) {
        return;
    }
    std::scoped_lock lock{mutex_};
    sessions_[make_session_key(channel_id, chat_id)] = std::move(session_id);
}

bool Router::delete_session_by_key(std::string_view key) {
    std::scoped_lock lock{mutex_};
    return sessions_.erase(std::string{key}) > 0;
}

std::vector<noema::model::SessionView> Router::list_sessions() const {
    std::scoped_lock lock{mutex_};
    std::vector<noema::model::SessionView> out;
    out.reserve(sessions_.size());
    for (const auto& [k, sid] : sessions_) {
        out.push_back(noema::model::SessionView{.key = k, .session_id = sid});
    }
    std::ranges::sort(out, {}, &noema::model::SessionView::key);
    return out;
}

std::size_t Router::session_count() const noexcept {
    std::scoped_lock lock{mutex_};
    return sessions_.size();
}

}  // namespace noema::router

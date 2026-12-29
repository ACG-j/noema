module noema.runtime;

import std;
import noema.model;
import noema.channel;
import noema.agent;
import noema.router;
import mcpplibs.mwrap.boost.asio;

namespace noema::runtime {

namespace net = boost::asio;

namespace {

bool same_channel_transport(const noema::model::ChannelConfig& a, const noema::model::ChannelConfig& b) {
    return a.id == b.id && a.protocol == b.protocol && a.driver == b.driver &&
           a.subos_name == b.subos_name && a.endpoint == b.endpoint &&
           a.access_token == b.access_token && a.tls_ca_file == b.tls_ca_file &&
           a.enabled == b.enabled;
}

std::expected<void, std::string> validate_ws_url(std::string_view endpoint, std::string_view owner_label) {
    auto ep = noema::channel::parse_ws_endpoint(endpoint);
    if (!ep) {
        return std::unexpected(std::string{owner_label} + ": " + ep.error());
    }
    return {};
}

}  // namespace

std::expected<void, std::string> Dispatcher::reconcile_channels_locked(
    const noema::model::AppConfig& target_cfg,
    std::vector<std::unique_ptr<noema::channel::OneBotClient>>& to_stop) {
    if (!io_) {
        config_ = target_cfg;
        return {};
    }

    // 1. Validate all enabled channels before mutating live clients.
    std::unordered_map<std::string, noema::model::ChannelConfig> desired;
    for (const auto& ch : target_cfg.channels) {
        if (!ch.enabled || ch.protocol != "onebot_v11") {
            continue;
        }
        if (auto ok = validate_ws_url(ch.endpoint, "channel '" + ch.id + "'"); !ok) {
            return std::unexpected(ok.error());
        }
        desired[ch.id] = ch;
    }

    // 2. Stop removed, disabled, or changed channels.
    std::vector<std::string> ids_to_remove;
    for (const auto& [ch_id, _] : channels_) {
        auto dit = desired.find(ch_id);
        if (dit == desired.end()) {
            ids_to_remove.push_back(ch_id);
            continue;
        }
        bool transport_same = false;
        if (auto cit = channel_configs_.find(ch_id); cit != channel_configs_.end()) {
            transport_same = same_channel_transport(cit->second, dit->second);
        }
        if (!transport_same) {
            ids_to_remove.push_back(ch_id);
        }
    }

    for (const auto& ch_id : ids_to_remove) {
        if (auto it = channels_.find(ch_id); it != channels_.end()) {
            to_stop.push_back(std::move(it->second));
            channels_.erase(it);
        }
        channel_configs_.erase(ch_id);
    }

    // 3. Start newly added or recreated channels.
    auto on_status = status_cb_;
    for (const auto& ch : target_cfg.channels) {
        auto dit = desired.find(ch.id);
        if (dit == desired.end() || channels_.contains(ch.id)) {
            continue;
        }

        auto client = std::make_unique<noema::channel::OneBotClient>(ch);
        auto res = client->start(
            *io_,
            [this](noema::model::IncomingMessage msg) { this->enqueue(std::move(msg)); },
            [ch_id = ch.id, on_status](bool connected, std::string reason) {
                if (on_status) on_status(connected, ch_id + ": " + reason);
            });
        if (!res) {
            return std::unexpected("failed to start channel '" + ch.id + "': " + res.error());
        }
        channels_[ch.id] = std::move(client);
        channel_configs_[ch.id] = ch;
    }

    config_ = target_cfg;
    return {};
}

std::expected<std::size_t, std::string> Dispatcher::start_channels(
    net::io_context& io,
    noema::channel::OneBotClient::StatusCallback on_status) {
    stop_channels();

    std::vector<std::unique_ptr<noema::channel::OneBotClient>> to_stop;
    std::expected<void, std::string> res;
    std::size_t started = 0;
    {
        std::scoped_lock lock{mutex_};
        io_ = &io;
        status_cb_ = std::move(on_status);
        res = reconcile_channels_locked(config_, to_stop);
        started = channels_.size();
    }
    for (auto& c : to_stop) {
        if (c) c->stop();
    }
    if (!res) {
        stop_channels();
        return std::unexpected(res.error());
    }
    return started;
}

std::expected<void, std::string> Dispatcher::apply_config(const noema::model::AppConfig& config) {
    std::vector<std::unique_ptr<noema::channel::OneBotClient>> to_stop;
    std::expected<void, std::string> res;
    {
        std::scoped_lock lock{mutex_};
        res = reconcile_channels_locked(config, to_stop);
    }
    for (auto& c : to_stop) {
        if (c) c->stop();
    }
    return res;
}

void Dispatcher::stop_channels() {
    std::unordered_map<std::string, std::unique_ptr<noema::channel::OneBotClient>> to_stop;
    {
        std::scoped_lock lock{mutex_};
        io_ = nullptr;
        to_stop.swap(channels_);
        channel_configs_.clear();
    }
    for (auto& [_, client] : to_stop) {
        if (client) client->stop();
    }
}

std::size_t Dispatcher::channel_count() const noexcept {
    std::scoped_lock lock{mutex_};
    return channels_.size();
}

std::size_t Dispatcher::connected_channel_count() const noexcept {
    std::scoped_lock lock{mutex_};
    std::size_t count = 0;
    for (const auto& [_, client] : channels_) {
        if (client && client->connected()) {
            ++count;
        }
    }
    return count;
}

std::vector<noema::model::ChannelRuntimeState> Dispatcher::channel_states() const {
    std::scoped_lock lock{mutex_};
    std::vector<noema::model::ChannelRuntimeState> out;
    out.reserve(config_.channels.size());
    for (const auto& ch : config_.channels) {
        noema::model::ChannelRuntimeState state{
            .id = ch.id,
            .enabled = ch.enabled,
        };
        if (auto it = channels_.find(ch.id); it != channels_.end() && it->second) {
            state.active = true;
            state.connected = it->second->connected();
        }
        out.push_back(std::move(state));
    }
    return out;
}

}  // namespace noema::runtime

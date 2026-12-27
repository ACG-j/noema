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
           a.access_token == b.access_token && a.enabled == b.enabled;
}

bool same_forward_spec(const noema::model::AgentConfig& a, const noema::model::AgentConfig& b) {
    return a.id == b.id && a.kind == b.kind && a.subos_name == b.subos_name &&
           a.endpoint == b.endpoint && a.access_token == b.access_token &&
           a.self_id == b.self_id && a.enabled == b.enabled;
}

std::expected<void, std::string> validate_ws_url(std::string_view endpoint, std::string_view owner_label) {
    auto ep = noema::channel::parse_ws_endpoint(endpoint);
    if (!ep) {
        return std::unexpected(std::string{owner_label} + ": " + ep.error());
    }
    if (ep->tls) {
        return std::unexpected(std::string{owner_label} + ": wss:// TLS transport is not enabled yet");
    }
    return {};
}

}  // namespace

std::optional<noema::model::AgentConfig> Dispatcher::resolve_miyu_forward_agent_for(
    const noema::model::AppConfig& cfg,
    std::string_view channel_id) const {
    auto agent_id = router_.resolve_agent(channel_id);
    if (!agent_id) {
        return std::nullopt;
    }
    for (const auto& ag : cfg.agents) {
        if (ag.enabled && ag.id == *agent_id && ag.kind == "miyu_forward") {
            return ag;
        }
    }
    if (auto reg_cfg = registry_.find_config(*agent_id); reg_cfg && reg_cfg->enabled && reg_cfg->kind == "miyu_forward") {
        return reg_cfg;
    }
    return std::nullopt;
}

std::expected<void, std::string> Dispatcher::reconcile_channels_locked(
    const noema::model::AppConfig& target_cfg,
    std::vector<std::unique_ptr<noema::channel::OneBotClient>>& to_stop) {
    if (!io_) {
        config_ = target_cfg;
        return {};
    }

    // 1. Validate all enabled channels and forward upstreams before mutating live clients.
    std::unordered_map<std::string, noema::model::ChannelConfig> desired;
    std::unordered_map<std::string, std::optional<noema::model::AgentConfig>> desired_forwards;
    for (const auto& ch : target_cfg.channels) {
        if (!ch.enabled || ch.protocol != "onebot_v11") {
            continue;
        }
        if (auto ok = validate_ws_url(ch.endpoint, "channel '" + ch.id + "'"); !ok) {
            return std::unexpected(ok.error());
        }
        auto fwd = resolve_miyu_forward_agent_for(target_cfg, ch.id);
        if (fwd) {
            if (fwd->endpoint.empty()) {
                return std::unexpected("miyu_forward agent '" + fwd->id + "' has empty endpoint");
            }
            if (auto ok = validate_ws_url(fwd->endpoint, "miyu_forward agent '" + fwd->id + "'"); !ok) {
                return std::unexpected(ok.error());
            }
        }
        desired[ch.id] = ch;
        desired_forwards[ch.id] = std::move(fwd);
    }

    // 2. Stop removed, disabled, or changed channels/bridges.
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
        const auto& want_fwd = desired_forwards[ch_id];
        auto bit = forward_bridges_.find(ch_id);
        bool had_fwd = bit != forward_bridges_.end();
        bool fwd_same = (!had_fwd && !want_fwd.has_value()) ||
                        (had_fwd && want_fwd.has_value() && same_forward_spec(bit->second.agent_config, *want_fwd));
        if (!transport_same || !fwd_same) {
            ids_to_remove.push_back(ch_id);
        }
    }

    for (const auto& ch_id : ids_to_remove) {
        if (auto it = channels_.find(ch_id); it != channels_.end()) {
            to_stop.push_back(std::move(it->second));
            channels_.erase(it);
        }
        channel_configs_.erase(ch_id);
        if (auto bit = forward_bridges_.find(ch_id); bit != forward_bridges_.end()) {
            to_stop.push_back(std::move(bit->second.upstream));
            forward_bridges_.erase(bit);
        }
    }

    // 3. Start newly added or recreated channels/bridges.
    auto on_status = status_cb_;
    for (const auto& ch : target_cfg.channels) {
        auto dit = desired.find(ch.id);
        if (dit == desired.end() || channels_.contains(ch.id)) {
            continue;
        }

        const auto& want_fwd = desired_forwards[ch.id];
        if (want_fwd) {
            noema::model::ChannelConfig upstream_cfg{
                .id = ch.id + "->" + want_fwd->id,
                .protocol = "onebot_v11",
                .driver = "miyu_im",
                .subos_name = want_fwd->subos_name,
                .endpoint = want_fwd->endpoint,
                .access_token = want_fwd->access_token,
                .enabled = true,
            };

            std::vector<noema::channel::WsHeader> upstream_headers{
                noema::channel::WsHeader{.name = "X-Client-Role", .value = "Universal"},
            };
            if (!want_fwd->self_id.empty()) {
                upstream_headers.push_back(noema::channel::WsHeader{
                    .name = "X-Self-ID",
                    .value = want_fwd->self_id,
                });
            }

            auto qq_client = std::make_unique<noema::channel::OneBotClient>(ch);
            auto miyu_client = std::make_unique<noema::channel::OneBotClient>(std::move(upstream_cfg));
            auto* qq_ptr = qq_client.get();
            auto* miyu_ptr = miyu_client.get();

            auto qq_res = qq_client->start_raw(
                *io_,
                [miyu_ptr](std::string frame) { miyu_ptr->send_raw(std::move(frame)); },
                [ch_id = ch.id, on_status](bool connected, std::string reason) {
                    if (on_status) on_status(connected, ch_id + ": " + reason);
                });
            if (!qq_res) {
                return std::unexpected("failed to start forward channel '" + ch.id + "': " + qq_res.error());
            }

            auto miyu_res = miyu_client->start_raw(
                *io_,
                [qq_ptr](std::string frame) { qq_ptr->send_raw(std::move(frame)); },
                [label = ch.id + "->" + want_fwd->id, on_status](bool connected, std::string reason) {
                    if (on_status) on_status(connected, label + ": " + reason);
                },
                std::move(upstream_headers));
            if (!miyu_res) {
                to_stop.push_back(std::move(qq_client));
                return std::unexpected("failed to start miyu_forward upstream '" + want_fwd->id +
                                       "': " + miyu_res.error());
            }

            channels_[ch.id] = std::move(qq_client);
            channel_configs_[ch.id] = ch;
            forward_bridges_[ch.id] = ForwardBridge{
                .agent_config = *want_fwd,
                .upstream = std::move(miyu_client),
            };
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
    std::unordered_map<std::string, ForwardBridge> bridges_to_stop;
    {
        std::scoped_lock lock{mutex_};
        io_ = nullptr;
        to_stop.swap(channels_);
        channel_configs_.clear();
        bridges_to_stop.swap(forward_bridges_);
    }
    for (auto& [_, client] : to_stop) {
        if (client) client->stop();
    }
    for (auto& [_, bridge] : bridges_to_stop) {
        if (bridge.upstream) bridge.upstream->stop();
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

std::size_t Dispatcher::forward_bridge_count() const noexcept {
    std::scoped_lock lock{mutex_};
    return forward_bridges_.size();
}

std::vector<noema::model::ChannelRuntimeState> Dispatcher::channel_states() const {
    std::scoped_lock lock{mutex_};
    std::vector<noema::model::ChannelRuntimeState> out;
    out.reserve(config_.channels.size());
    for (const auto& ch : config_.channels) {
        noema::model::ChannelRuntimeState state{
            .id = ch.id,
            .enabled = ch.enabled,
            .mode = "agent",
        };
        if (auto it = channels_.find(ch.id); it != channels_.end() && it->second) {
            state.active = true;
            state.connected = it->second->connected();
        }
        if (auto bit = forward_bridges_.find(ch.id); bit != forward_bridges_.end()) {
            state.mode = "miyu_forward";
            state.forward_agent_id = bit->second.agent_config.id;
            state.upstream_connected = bit->second.upstream != nullptr && bit->second.upstream->connected();
        }
        out.push_back(std::move(state));
    }
    return out;
}

}  // namespace noema::runtime

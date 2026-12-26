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

std::string make_chat_key(std::string_view channel_id, std::string_view chat_id) {
    std::string key;
    key.reserve(channel_id.size() + chat_id.size() + 1);
    key.append(channel_id);
    key.push_back(':');
    key.append(chat_id);
    return key;
}

}  // namespace

Dispatcher::Dispatcher(
    noema::model::AppConfig config,
    noema::router::Router& router,
    noema::agent::Registry& registry,
    DispatchOptions options)
    : config_(std::move(config)),
      router_(router),
      registry_(registry),
      options_(options),
      pool_(std::make_unique<net::thread_pool>(std::max<std::size_t>(1, options.worker_threads))) {}

Dispatcher::~Dispatcher() {
    stop();
}

void Dispatcher::set_reply_sink(ReplySink sink) {
    std::scoped_lock lock{mutex_};
    reply_sink_ = std::move(sink);
}

void Dispatcher::set_on_complete(CompletionCallback cb) {
    std::scoped_lock lock{mutex_};
    on_complete_ = std::move(cb);
}

std::expected<std::size_t, std::string> Dispatcher::start_channels(
    net::io_context& io,
    noema::channel::OneBotClient::StatusCallback on_status) {
    stop_channels();

    std::size_t started = 0;
    for (const auto& ch : config_.channels) {
        if (!ch.enabled) {
            continue;
        }
        if (ch.protocol != "onebot_v11") {
            continue;
        }
        auto client = std::make_unique<noema::channel::OneBotClient>(ch);
        auto status_cb = [ch_id = ch.id, on_status](bool connected, std::string reason) {
            if (on_status) {
                on_status(connected, ch_id + ": " + reason);
            }
        };
        auto res = client->start(
            io,
            [this](noema::model::IncomingMessage msg) { this->enqueue(std::move(msg)); },
            std::move(status_cb));
        if (!res) {
            stop_channels();
            return std::unexpected("failed to start channel '" + ch.id + "': " + res.error());
        }
        std::scoped_lock lock{mutex_};
        channels_[ch.id] = std::move(client);
        ++started;
    }
    return started;
}

void Dispatcher::stop_channels() {
    std::unordered_map<std::string, std::unique_ptr<noema::channel::OneBotClient>> to_stop;
    {
        std::scoped_lock lock{mutex_};
        to_stop.swap(channels_);
    }
    for (auto& [_, client] : to_stop) {
        if (client) {
            client->stop();
        }
    }
}

Dispatcher::WorkerStrand Dispatcher::strand_for(std::string_view channel_id, std::string_view chat_id) {
    auto key = make_chat_key(channel_id, chat_id);
    std::scoped_lock lock{mutex_};
    if (auto it = chat_strands_.find(key); it != chat_strands_.end()) {
        return it->second;
    }
    auto [it, _] = chat_strands_.emplace(std::move(key), net::make_strand(pool_->get_executor()));
    return it->second;
}

std::expected<void, std::string> Dispatcher::deliver_reply(const noema::model::OutgoingMessage& outgoing) {
    ReplySink custom_sink;
    {
        std::scoped_lock lock{mutex_};
        custom_sink = reply_sink_;
    }
    if (custom_sink) {
        return custom_sink(outgoing);
    }

    std::scoped_lock lock{mutex_};
    auto it = channels_.find(outgoing.channel_id);
    if (it == channels_.end() || !it->second) {
        return std::unexpected("no active channel client for id: " + outgoing.channel_id);
    }
    return it->second->send_message(outgoing);
}

DispatchResult Dispatcher::process_sync(const noema::model::IncomingMessage& message) {
    DispatchResult result{
        .channel_id = message.channel_id,
        .chat_id = message.chat_id,
    };

    if (options_.require_mention_in_group && message.chat_type == "group" && !message.mentioned_self) {
        result.skipped = true;
        return result;
    }

    auto agent_id = router_.resolve_agent(message.channel_id);
    if (!agent_id) {
        result.skipped = true;
        result.error = "no agent bound to channel: " + message.channel_id;
        return result;
    }
    result.agent_id = *agent_id;

    auto* driver = registry_.find(*agent_id);
    if (!driver) {
        result.error = "agent driver not registered: " + *agent_id;
        return result;
    }

    std::string system_prompt;
    if (auto cfg = registry_.find_config(*agent_id); cfg && !cfg->persona_file.empty()) {
        std::filesystem::path persona_path{cfg->persona_file};
        if (std::filesystem::exists(persona_path)) {
            if (auto loaded = noema::router::load_persona_file(persona_path)) {
                system_prompt = std::move(*loaded);
            }
        }
    }

    auto existing_session = router_.find_session(message.channel_id, message.chat_id);
    noema::agent::InvokeContext ctx{
        .session_id = existing_session.value_or(std::string{}),
        .system_prompt = std::move(system_prompt),
        .message = message,
    };

    auto reply = driver->invoke(ctx);
    if (!reply) {
        result.error = reply.error();
        return result;
    }

    if (!reply->session_id.empty()) {
        router_.update_session(message.channel_id, message.chat_id, reply->session_id);
        result.session_id = reply->session_id;
    } else if (existing_session) {
        result.session_id = *existing_session;
    }

    result.reply_text = reply->text;

    if (!reply->text.empty()) {
        auto sent = deliver_reply(noema::model::OutgoingMessage{
            .channel_id = message.channel_id,
            .chat_id = message.chat_id,
            .chat_type = message.chat_type,
            .text = reply->text,
        });
        if (!sent) {
            result.error = sent.error();
        }
    }

    return result;
}

void Dispatcher::enqueue(noema::model::IncomingMessage message) {
    if (stopping_.load(std::memory_order_acquire) || !pool_) {
        return;
    }
    auto strand = strand_for(message.channel_id, message.chat_id);
    net::post(strand, [this, msg = std::move(message)]() mutable {
        if (stopping_.load(std::memory_order_acquire)) {
            return;
        }
        auto res = process_sync(msg);
        CompletionCallback cb;
        {
            std::scoped_lock lock{mutex_};
            cb = on_complete_;
        }
        if (cb) {
            cb(std::move(res));
        }
    });
}

void Dispatcher::stop() {
    bool expected = false;
    if (!stopping_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        return;
    }
    stop_channels();
    if (pool_) {
        pool_->join();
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

}  // namespace noema::runtime

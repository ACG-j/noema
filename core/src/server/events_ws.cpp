module noema.server;

import std;
import noema.model;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

namespace noema::server {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

namespace {

constexpr std::size_t kMaxEventQueue = 256;

std::string make_event_envelope(std::string_view type, std::string_view data_json) {
    std::string out;
    out.reserve(type.size() + data_json.size() + 24);
    out.append(R"({"type":")");
    out.append(type);
    out.append(R"(","data":)");
    out.append(data_json);
    out.push_back('}');
    return out;
}

class EventSession final : public std::enable_shared_from_this<EventSession> {
public:
    EventSession(tcp::socket socket, std::string hello_payload)
        : ws_(std::move(socket)), pending_hello_(std::move(hello_payload)) {}

    void start(http::request<http::string_body> upgrade_req) {
        ws_.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
        ws_.set_option(websocket::stream_base::decorator([](websocket::response_type& res) {
            res.set(http::field::server, "noema/" + std::string{noema::model::kVersion});
        }));
        ws_.text(true);
        upgrade_req_ = std::move(upgrade_req);
        ws_.async_accept(
            *upgrade_req_,
            [self = shared_from_this()](beast::error_code ec) { self->on_accept(ec); });
    }

    void enqueue(std::string payload) {
        net::post(ws_.get_executor(), [self = shared_from_this(), msg = std::move(payload)]() mutable {
            if (self->closed_ || self->closing_) {
                return;
            }
            if (self->queue_.size() >= kMaxEventQueue) {
                self->queue_.pop_front();
            }
            self->queue_.push_back(std::move(msg));
            if (self->accepted_ && !self->writing_) {
                self->do_write();
            }
        });
    }

    void close() {
        net::post(ws_.get_executor(), [self = shared_from_this()] {
            if (self->closed_ || self->closing_) {
                return;
            }
            self->closing_ = true;
            self->queue_.clear();
            if (!self->accepted_) {
                beast::error_code ec;
                beast::get_lowest_layer(self->ws_).cancel();
                beast::get_lowest_layer(self->ws_).socket().close(ec);
                self->closed_ = true;
                return;
            }
            self->ws_.async_close(
                websocket::close_code::going_away,
                [self](beast::error_code ec) {
                    (void)ec;
                    self->closed_ = true;
                });
        });
    }

private:
    void on_accept(beast::error_code ec) {
        upgrade_req_.reset();
        if (ec || closing_) {
            closed_ = true;
            return;
        }
        accepted_ = true;
        if (!pending_hello_.empty()) {
            queue_.push_front(std::move(pending_hello_));
            pending_hello_.clear();
        }
        if (!queue_.empty() && !writing_) {
            do_write();
        }
        do_read();
    }

    void do_read() {
        if (closed_ || closing_) {
            return;
        }
        read_buf_.consume(read_buf_.size());
        ws_.async_read(
            read_buf_,
            [self = shared_from_this()](beast::error_code ec, std::size_t) {
                if (ec) {
                    self->closed_ = true;
                    self->queue_.clear();
                    return;
                }
                self->do_read();
            });
    }

    void do_write() {
        if (closed_ || closing_ || queue_.empty()) {
            writing_ = false;
            return;
        }
        writing_ = true;
        current_write_ = std::move(queue_.front());
        queue_.pop_front();
        ws_.async_write(
            net::buffer(current_write_),
            [self = shared_from_this()](beast::error_code ec, std::size_t) {
                if (ec) {
                    self->closed_ = true;
                    self->writing_ = false;
                    self->queue_.clear();
                    return;
                }
                self->do_write();
            });
    }

    websocket::stream<beast::tcp_stream> ws_;
    beast::flat_buffer read_buf_{};
    std::optional<http::request<http::string_body>> upgrade_req_{};
    std::string pending_hello_{};
    std::deque<std::string> queue_{};
    std::string current_write_{};
    bool accepted_{false};
    bool writing_{false};
    bool closing_{false};
    bool closed_{false};
};

}  // namespace

class ControlServer::EventHub final {
public:
    void accept(tcp::socket socket, http::request<http::string_body> req, std::string hello_payload) {
        auto session = std::make_shared<EventSession>(std::move(socket), std::move(hello_payload));
        {
            std::scoped_lock lock{mutex_};
            prune_locked();
            sessions_.push_back(session);
        }
        session->start(std::move(req));
    }

    void broadcast(const std::string& payload) {
        std::vector<std::shared_ptr<EventSession>> targets;
        {
            std::scoped_lock lock{mutex_};
            prune_locked();
            targets.reserve(sessions_.size());
            for (const auto& weak : sessions_) {
                if (auto live = weak.lock()) {
                    targets.push_back(std::move(live));
                }
            }
        }
        for (const auto& session : targets) {
            session->enqueue(payload);
        }
    }

    void close_all() {
        std::vector<std::shared_ptr<EventSession>> targets;
        {
            std::scoped_lock lock{mutex_};
            targets.reserve(sessions_.size());
            for (const auto& weak : sessions_) {
                if (auto live = weak.lock()) {
                    targets.push_back(std::move(live));
                }
            }
            sessions_.clear();
        }
        for (const auto& session : targets) {
            session->close();
        }
    }

private:
    void prune_locked() {
        std::erase_if(sessions_, [](const std::weak_ptr<EventSession>& w) { return w.expired(); });
    }

    std::mutex mutex_{};
    std::vector<std::weak_ptr<EventSession>> sessions_{};
};

namespace detail {

std::shared_ptr<ControlServer::EventHub> make_event_hub() {
    return std::make_shared<ControlServer::EventHub>();
}

void accept_event_ws(
    const std::shared_ptr<ControlServer::EventHub>& hub,
    tcp::socket socket,
    http::request<http::string_body> req,
    std::string hello_snapshot_json) {
    if (hub) {
        hub->accept(std::move(socket), std::move(req), make_event_envelope("hello", hello_snapshot_json));
    }
}

void close_event_hub(const std::shared_ptr<ControlServer::EventHub>& hub) {
    if (hub) {
        hub->close_all();
    }
}

}  // namespace detail

void ControlServer::emit_status_locked() {
    if (!events_) {
        return;
    }
    auto json = noema::model::to_json(snapshot_locked());
    if (json) {
        events_->broadcast(make_event_envelope("status", *json));
    }
}

void ControlServer::broadcast_status() {
    if (!events_) {
        return;
    }
    auto json = noema::model::to_json(snapshot());
    if (json) {
        events_->broadcast(make_event_envelope("status", *json));
    }
}

void ControlServer::broadcast_log(const noema::model::LogEntry& entry) {
    if (!events_) {
        return;
    }
    auto json = noema::model::to_json(entry);
    if (json) {
        events_->broadcast(make_event_envelope("log", *json));
    }
}

void ControlServer::broadcast_dispatch(const noema::model::DispatchResponse& response) {
    stat_received_.fetch_add(1, std::memory_order_relaxed);
    if (!response.error.empty()) {
        stat_errors_.fetch_add(1, std::memory_order_relaxed);
    } else if (response.skipped) {
        stat_skipped_.fetch_add(1, std::memory_order_relaxed);
    } else {
        stat_replied_.fetch_add(1, std::memory_order_relaxed);
    }
    if (!events_) {
        return;
    }
    auto json = noema::model::to_json(response);
    if (json) {
        events_->broadcast(make_event_envelope("dispatch", *json));
    }
}

}  // namespace noema::server

module noema.channel;

import std;
import noema.model;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;

namespace noema::channel {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
using tcp = net::ip::tcp;

class OneBotClient::Session final : public std::enable_shared_from_this<Session> {
public:
    Session(
        net::io_context& io,
        noema::model::ChannelConfig config,
        WsEndpoint endpoint,
        MessageCallback on_message,
        RawFrameCallback on_raw_frame,
        StatusCallback on_status,
        std::vector<WsHeader> extra_headers)
        : strand_(net::make_strand(io)),
          resolver_(strand_),
          reconnect_timer_(strand_),
          config_(std::move(config)),
          endpoint_(std::move(endpoint)),
          on_message_(std::move(on_message)),
          on_raw_frame_(std::move(on_raw_frame)),
          on_status_(std::move(on_status)),
          extra_headers_(std::move(extra_headers)) {}

    [[nodiscard]] bool connected() const noexcept {
        return connected_.load(std::memory_order_acquire);
    }

    void start() {
        net::post(strand_, [self = shared_from_this()] {
            self->stopped_ = false;
            self->begin_connect();
        });
    }

    void enqueue_send(std::string payload) {
        net::post(strand_, [self = shared_from_this(), payload = std::move(payload)]() mutable {
            if (self->stopped_) {
                return;
            }
            self->write_queue_.push_back(std::move(payload));
            if (self->connected_.load(std::memory_order_acquire) && !self->writing_) {
                self->do_write();
            }
        });
    }

    void stop() {
        net::post(strand_, [self = shared_from_this()] {
            self->stopped_ = true;
            self->reconnect_timer_.cancel();
            self->resolver_.cancel();
            self->set_connected(false, "stopped");
            if (self->ws_) {
                beast::error_code ec;
                beast::get_lowest_layer(*self->ws_).cancel();
                beast::get_lowest_layer(*self->ws_).socket().close(ec);
            }
        });
    }

private:
    void set_connected(bool state, std::string reason) {
        bool prev = connected_.exchange(state, std::memory_order_acq_rel);
        if (prev != state && on_status_) {
            on_status_(state, std::move(reason));
        }
    }

    void begin_connect() {
        if (stopped_) return;
        ws_ = std::make_unique<websocket::stream<beast::tcp_stream>>(strand_);
        writing_ = false;

        resolver_.async_resolve(
            endpoint_.host,
            endpoint_.port,
            [self = shared_from_this()](beast::error_code ec, tcp::resolver::results_type results) {
                self->on_resolve(ec, std::move(results));
            });
    }

    void on_resolve(beast::error_code ec, tcp::resolver::results_type results) {
        if (stopped_) return;
        if (ec) {
            schedule_reconnect("resolve failed: " + ec.message());
            return;
        }
        beast::get_lowest_layer(*ws_).expires_after(std::chrono::seconds(10));
        beast::get_lowest_layer(*ws_).async_connect(
            results,
            [self = shared_from_this()](beast::error_code connect_ec, tcp::resolver::results_type::endpoint_type) {
                self->on_connect(connect_ec);
            });
    }

    void on_connect(beast::error_code ec) {
        if (stopped_) return;
        if (ec) {
            schedule_reconnect("tcp connect failed: " + ec.message());
            return;
        }

        beast::get_lowest_layer(*ws_).expires_never();
        ws_->set_option(websocket::stream_base::timeout::suggested(beast::role_type::client));
        ws_->set_option(websocket::stream_base::decorator(
            [token = config_.access_token, headers = extra_headers_](websocket::request_type& req) {
                req.set(http::field::user_agent, "noema/0.1.0");
                if (!token.empty()) {
                    req.set(http::field::authorization, "Bearer " + token);
                }
                for (const auto& h : headers) {
                    if (!h.name.empty() && !h.value.empty()) {
                        req.set(h.name, h.value);
                    }
                }
            }));

        std::string host_header = endpoint_.host + ":" + endpoint_.port;
        ws_->async_handshake(
            host_header,
            endpoint_.target,
            [self = shared_from_this()](beast::error_code hs_ec) { self->on_handshake(hs_ec); });
    }

    void on_handshake(beast::error_code ec) {
        if (stopped_) return;
        if (ec) {
            schedule_reconnect("websocket handshake failed: " + ec.message());
            return;
        }

        backoff_ms_ = 500;
        set_connected(true, "connected");
        do_read();
        if (!write_queue_.empty() && !writing_) {
            do_write();
        }
    }

    void do_read() {
        if (stopped_ || !ws_) return;
        read_buffer_.consume(read_buffer_.size());
        ws_->async_read(
            read_buffer_,
            [self = shared_from_this()](beast::error_code ec, std::size_t) { self->on_read(ec); });
    }

    void on_read(beast::error_code ec) {
        if (stopped_) return;
        if (ec) {
            schedule_reconnect("websocket read closed: " + ec.message());
            return;
        }

        std::string raw = beast::buffers_to_string(read_buffer_.data());
        if (on_raw_frame_) {
            on_raw_frame_(std::move(raw));
        } else if (on_message_) {
            auto parsed = parse_onebot_event(config_.id, raw);
            if (parsed && parsed->has_value()) {
                on_message_(std::move(**parsed));
            }
        }

        do_read();
    }

    void do_write() {
        if (stopped_ || !ws_ || write_queue_.empty()) {
            writing_ = false;
            return;
        }
        writing_ = true;
        ws_->text(true);
        ws_->async_write(
            net::buffer(write_queue_.front()),
            [self = shared_from_this()](beast::error_code ec, std::size_t) { self->on_write(ec); });
    }

    void on_write(beast::error_code ec) {
        if (stopped_) return;
        if (ec) {
            writing_ = false;
            schedule_reconnect("websocket write failed: " + ec.message());
            return;
        }
        if (!write_queue_.empty()) {
            write_queue_.pop_front();
        }
        if (!write_queue_.empty()) {
            do_write();
        } else {
            writing_ = false;
        }
    }

    void schedule_reconnect(std::string reason) {
        writing_ = false;
        set_connected(false, std::move(reason));
        if (stopped_) return;

        auto delay = std::chrono::milliseconds(backoff_ms_);
        backoff_ms_ = std::min<std::int64_t>(backoff_ms_ * 2, 30000);
        reconnect_timer_.expires_after(delay);
        reconnect_timer_.async_wait([self = shared_from_this()](beast::error_code ec) {
            if (!ec && !self->stopped_) {
                self->begin_connect();
            }
        });
    }

    net::strand<net::io_context::executor_type> strand_;
    tcp::resolver resolver_;
    net::steady_timer reconnect_timer_;
    std::unique_ptr<websocket::stream<beast::tcp_stream>> ws_{};
    beast::flat_buffer read_buffer_{};
    std::deque<std::string> write_queue_{};

    noema::model::ChannelConfig config_;
    WsEndpoint endpoint_;
    MessageCallback on_message_{};
    RawFrameCallback on_raw_frame_{};
    StatusCallback on_status_{};
    std::vector<WsHeader> extra_headers_{};

    std::atomic<bool> connected_{false};
    bool stopped_{false};
    bool writing_{false};
    std::int64_t backoff_ms_{500};
};

OneBotClient::OneBotClient(noema::model::ChannelConfig config) : config_(std::move(config)) {}

OneBotClient::~OneBotClient() {
    stop();
}

OneBotClient::OneBotClient(OneBotClient&&) noexcept = default;
OneBotClient& OneBotClient::operator=(OneBotClient&&) noexcept = default;

const noema::model::ChannelConfig& OneBotClient::config() const noexcept {
    return config_;
}

DialectCapabilities OneBotClient::capabilities() const {
    return capabilities_for(config_.driver);
}

bool OneBotClient::connected() const noexcept {
    return session_ != nullptr && session_->connected();
}

std::expected<void, std::string> OneBotClient::start(
    boost::asio::io_context& io,
    MessageCallback on_message,
    StatusCallback on_status,
    std::vector<WsHeader> extra_headers) {
    auto ep = parse_ws_endpoint(config_.endpoint);
    if (!ep) {
        return std::unexpected(ep.error());
    }
    if (ep->tls) {
        return std::unexpected("wss:// TLS transport is not enabled yet for channel: " + config_.id);
    }

    stop();
    session_ = std::make_shared<Session>(
        io, config_, std::move(*ep), std::move(on_message), RawFrameCallback{}, std::move(on_status),
        std::move(extra_headers));
    session_->start();
    return {};
}

std::expected<void, std::string> OneBotClient::start_raw(
    boost::asio::io_context& io,
    RawFrameCallback on_raw_frame,
    StatusCallback on_status,
    std::vector<WsHeader> extra_headers) {
    auto ep = parse_ws_endpoint(config_.endpoint);
    if (!ep) {
        return std::unexpected(ep.error());
    }
    if (ep->tls) {
        return std::unexpected("wss:// TLS transport is not enabled yet for channel: " + config_.id);
    }

    stop();
    session_ = std::make_shared<Session>(
        io, config_, std::move(*ep), MessageCallback{}, std::move(on_raw_frame), std::move(on_status),
        std::move(extra_headers));
    session_->start();
    return {};
}

std::expected<void, std::string> OneBotClient::send_message(const noema::model::OutgoingMessage& outgoing) {
    if (!session_) {
        return std::unexpected("channel not started: " + config_.id);
    }
    auto json = build_onebot_send_json(outgoing, config_.driver);
    if (!json) {
        return std::unexpected(json.error());
    }
    session_->enqueue_send(std::move(*json));
    return {};
}

void OneBotClient::send_raw(std::string payload) {
    if (session_) {
        session_->enqueue_send(std::move(payload));
    }
}

void OneBotClient::stop() {
    if (session_) {
        session_->stop();
        session_.reset();
    }
}

}  // namespace noema::channel

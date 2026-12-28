module noema.channel:tls;

import std;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;
import mcpplibs.mwrap.openssl;

namespace noema::channel::tls {

namespace net = boost::asio;
namespace beast = boost::beast;
using tcp = net::ip::tcp;
using namespace mcpplibs::mwrap::openssl::macros;

using VoidHandler = net::any_completion_handler<void(beast::error_code)>;
using IoHandler = net::any_completion_handler<void(beast::error_code, std::size_t)>;

namespace {

std::string format_openssl_error(std::string_view prefix) {
    unsigned long code = ERR_get_error();
    if (code == 0) {
        return std::string{prefix};
    }
    char buf[256]{};
    ERR_error_string_n(code, buf, sizeof(buf));
    return std::string{prefix} + ": " + buf;
}

class TlsErrorCategory final : public boost::system::error_category {
public:
    const char* name() const noexcept override { return "noema.tls"; }
    std::string message(int ev) const override {
        switch (ev) {
            case 1: return "TLS context initialization failed";
            case 2: return "TLS handshake failed";
            case 3: return "TLS certificate verification failed";
            case 4: return "TLS read failed";
            case 5: return "TLS write failed";
            default: return "TLS error";
        }
    }
};

const TlsErrorCategory& tls_category() noexcept {
    static const TlsErrorCategory cat{};
    return cat;
}

inline beast::error_code make_tls_error(int code) noexcept {
    return beast::error_code{code, tls_category()};
}

}  // namespace

template <class BufferSeq>
inline std::pair<void*, std::size_t> first_mutable_buf(const BufferSeq& buffers) {
    for (auto it = net::buffer_sequence_begin(buffers), end = net::buffer_sequence_end(buffers);
         it != end; ++it) {
        net::mutable_buffer b{*it};
        if (b.size() > 0) {
            return {b.data(), b.size()};
        }
    }
    return {nullptr, 0};
}

template <class BufferSeq>
inline std::pair<const void*, std::size_t> first_const_buf(const BufferSeq& buffers) {
    for (auto it = net::buffer_sequence_begin(buffers), end = net::buffer_sequence_end(buffers);
         it != end; ++it) {
        net::const_buffer b{*it};
        if (b.size() > 0) {
            return {b.data(), b.size()};
        }
    }
    return {nullptr, 0};
}

// Beast-compatible AsyncStream layering OpenSSL 3.5 memory BIOs over beast::tcp_stream.
class TlsTcpStream {
public:
    using executor_type = beast::tcp_stream::executor_type;
    using next_layer_type = beast::tcp_stream;
    using lowest_layer_type = beast::lowest_layer_type<next_layer_type>;

    explicit TlsTcpStream(net::strand<net::io_context::executor_type> strand)
        : core_(std::make_shared<Core>(std::move(strand))) {}

    executor_type get_executor() const noexcept { return core_->tcp_.get_executor(); }
    next_layer_type& next_layer() noexcept { return core_->tcp_; }
    const next_layer_type& next_layer() const noexcept { return core_->tcp_; }
    lowest_layer_type& lowest_layer() noexcept { return beast::get_lowest_layer(core_->tcp_); }
    const lowest_layer_type& lowest_layer() const noexcept { return beast::get_lowest_layer(core_->tcp_); }

    [[nodiscard]] std::expected<void, std::string> init_client(
        std::string_view host,
        std::string_view ca_file = {}) {
        return core_->init_client(host, ca_file);
    }

    template <class HandshakeHandler>
    void async_handshake(HandshakeHandler&& handler) {
        core_->start_handshake(std::forward<HandshakeHandler>(handler));
    }

    template <class MutableBufferSequence, class ReadHandler>
    void async_read_some(const MutableBufferSequence& buffers, ReadHandler&& handler) {
        auto [ptr, len] = first_mutable_buf(buffers);
        core_->start_read(ptr, len, std::forward<ReadHandler>(handler));
    }

    template <class ConstBufferSequence, class WriteHandler>
    void async_write_some(const ConstBufferSequence& buffers, WriteHandler&& handler) {
        auto [ptr, len] = first_const_buf(buffers);
        core_->start_write(ptr, len, std::forward<WriteHandler>(handler));
    }

    [[nodiscard]] const std::string& last_error() const noexcept { return core_->last_error_; }

private:
    struct Core final : public std::enable_shared_from_this<Core> {
        explicit Core(net::strand<net::io_context::executor_type> strand)
            : tcp_(std::move(strand)), net_in_(16384) {}

        ~Core() {
            if (ssl_) {
                SSL_free(ssl_);  // Also frees rbio_ and wbio_.
                ssl_ = nullptr;
            }
            if (ctx_) {
                SSL_CTX_free(ctx_);
                ctx_ = nullptr;
            }
        }

        std::expected<void, std::string> init_client(std::string_view host, std::string_view ca_file) {
            ctx_ = SSL_CTX_new(TLS_client_method());
            if (!ctx_) {
                last_error_ = format_openssl_error("SSL_CTX_new failed");
                return std::unexpected(last_error_);
            }
            SSL_CTX_set_min_proto_version(ctx_, TLS1_2_VERSION);
            SSL_CTX_set_verify(ctx_, SSL_VERIFY_PEER, nullptr);

            if (!ca_file.empty()) {
                std::string ca_path{ca_file};
                if (SSL_CTX_load_verify_locations(ctx_, ca_path.c_str(), nullptr) != 1) {
                    last_error_ = format_openssl_error("failed to load CA file '" + ca_path + "'");
                    return std::unexpected(last_error_);
                }
            } else {
                if (SSL_CTX_set_default_verify_paths(ctx_) != 1) {
                    last_error_ = format_openssl_error("SSL_CTX_set_default_verify_paths failed");
                    return std::unexpected(last_error_);
                }
            }

            ssl_ = SSL_new(ctx_);
            if (!ssl_) {
                last_error_ = format_openssl_error("SSL_new failed");
                return std::unexpected(last_error_);
            }

            std::string host_str{host};
            boost::system::error_code ip_ec;
            (void)net::ip::make_address(host_str, ip_ec);
            if (!ip_ec) {
                if (X509_VERIFY_PARAM_set1_ip_asc(SSL_get0_param(ssl_), host_str.c_str()) != 1) {
                    last_error_ = format_openssl_error("X509 IP verification setup failed");
                    return std::unexpected(last_error_);
                }
            } else {
                if (SSL_set_tlsext_host_name(ssl_, host_str.c_str()) != 1) {
                    last_error_ = format_openssl_error("SNI setup failed");
                    return std::unexpected(last_error_);
                }
                if (SSL_set1_host(ssl_, host_str.c_str()) != 1) {
                    last_error_ = format_openssl_error("hostname verification setup failed");
                    return std::unexpected(last_error_);
                }
            }

            rbio_ = BIO_new(BIO_s_mem());
            wbio_ = BIO_new(BIO_s_mem());
            if (!rbio_ || !wbio_) {
                if (rbio_) BIO_free(rbio_);
                if (wbio_) BIO_free(wbio_);
                rbio_ = wbio_ = nullptr;
                last_error_ = "BIO_new(BIO_s_mem()) failed";
                return std::unexpected(last_error_);
            }
            SSL_set_bio(ssl_, rbio_, wbio_);
            SSL_set_connect_state(ssl_);
            return {};
        }

        void drain_wbio_into_queue() {
            char chunk[4096];
            while (BIO_ctrl_pending(wbio_) > 0) {
                int n = BIO_read(wbio_, chunk, static_cast<int>(sizeof(chunk)));
                if (n <= 0) break;
                net_out_.insert(net_out_.end(), chunk, chunk + n);
            }
        }

        void flush_wbio(VoidHandler done) {
            drain_wbio_into_queue();
            if (net_out_.empty() && !flushing_) {
                net::post(tcp_.get_executor(), [cb = std::move(done)]() mutable { cb(beast::error_code{}); });
                return;
            }
            flush_waiters_.push_back(std::move(done));
            if (flushing_) {
                return;
            }
            pump_write();
        }

        void pump_write() {
            drain_wbio_into_queue();
            if (net_out_.empty()) {
                flushing_ = false;
                auto waiters = std::move(flush_waiters_);
                flush_waiters_.clear();
                for (auto& cb : waiters) cb(beast::error_code{});
                return;
            }
            flushing_ = true;
            write_chunk_.assign(net_out_.begin(), net_out_.end());
            net_out_.clear();
            net::async_write(
                tcp_,
                net::buffer(write_chunk_),
                [self = shared_from_this()](beast::error_code ec, std::size_t) {
                    if (ec) {
                        self->flushing_ = false;
                        auto waiters = std::move(self->flush_waiters_);
                        self->flush_waiters_.clear();
                        for (auto& cb : waiters) cb(ec);
                        return;
                    }
                    self->pump_write();
                });
        }

        void pump_rbio(VoidHandler done) {
            read_waiters_.push_back(std::move(done));
            if (reading_net_) {
                return;
            }
            reading_net_ = true;
            tcp_.async_read_some(
                net::buffer(net_in_),
                [self = shared_from_this()](beast::error_code ec, std::size_t n) {
                    self->reading_net_ = false;
                    if (!ec && n > 0) {
                        (void)BIO_write(self->rbio_, self->net_in_.data(), static_cast<int>(n));
                    }
                    auto waiters = std::move(self->read_waiters_);
                    self->read_waiters_.clear();
                    for (auto& cb : waiters) cb(ec);
                });
        }

        void start_handshake(VoidHandler handler) {
            int rc = SSL_do_handshake(ssl_);
            if (rc == 1) {
                long verify = SSL_get_verify_result(ssl_);
                if (verify != X509_V_OK) {
                    last_error_ = std::string{"certificate verify failed: "} +
                                  X509_verify_cert_error_string(verify);
                    net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable {
                        cb(make_tls_error(3));
                    });
                    return;
                }
                flush_wbio(std::move(handler));
                return;
            }
            int err = SSL_get_error(ssl_, rc);
            if (err == SSL_ERROR_WANT_WRITE) {
                flush_wbio([self = shared_from_this(), cb = std::move(handler)](beast::error_code ec) mutable {
                    if (ec) { cb(ec); return; }
                    self->start_handshake(std::move(cb));
                });
                return;
            }
            if (err == SSL_ERROR_WANT_READ) {
                flush_wbio([self = shared_from_this(), cb = std::move(handler)](beast::error_code ec) mutable {
                    if (ec) { cb(ec); return; }
                    self->pump_rbio([self, cb = std::move(cb)](beast::error_code rec) mutable {
                        if (rec) { cb(rec); return; }
                        self->start_handshake(std::move(cb));
                    });
                });
                return;
            }
            long verify = SSL_get_verify_result(ssl_);
            if (verify != X509_V_OK) {
                last_error_ = std::string{"certificate verify failed: "} + X509_verify_cert_error_string(verify);
                net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable { cb(make_tls_error(3)); });
                return;
            }
            last_error_ = format_openssl_error("TLS handshake failed");
            net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable { cb(make_tls_error(2)); });
        }

        void start_read(void* ptr, std::size_t len, IoHandler handler) {
            if (!ptr || len == 0) {
                net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable {
                    cb(beast::error_code{}, std::size_t{0});
                });
                return;
            }
            int capped = static_cast<int>(std::min<std::size_t>(len, static_cast<std::size_t>(std::numeric_limits<int>::max())));
            int rc = SSL_read(ssl_, ptr, capped);
            if (rc > 0) {
                auto bytes = static_cast<std::size_t>(rc);
                if (BIO_ctrl_pending(wbio_) > 0) {
                    flush_wbio([bytes, cb = std::move(handler)](beast::error_code ec) mutable {
                        cb(ec, ec ? std::size_t{0} : bytes);
                    });
                } else {
                    net::post(tcp_.get_executor(), [bytes, cb = std::move(handler)]() mutable {
                        cb(beast::error_code{}, bytes);
                    });
                }
                return;
            }
            int err = SSL_get_error(ssl_, rc);
            if (err == SSL_ERROR_ZERO_RETURN) {
                net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable {
                    cb(beast::error_code{net::error::eof}, std::size_t{0});
                });
                return;
            }
            if (err == SSL_ERROR_WANT_WRITE) {
                flush_wbio([self = shared_from_this(), ptr, len, cb = std::move(handler)](beast::error_code ec) mutable {
                    if (ec) { cb(ec, std::size_t{0}); return; }
                    self->start_read(ptr, len, std::move(cb));
                });
                return;
            }
            if (err == SSL_ERROR_WANT_READ) {
                flush_wbio([self = shared_from_this(), ptr, len, cb = std::move(handler)](beast::error_code ec) mutable {
                    if (ec) { cb(ec, std::size_t{0}); return; }
                    self->pump_rbio([self, ptr, len, cb = std::move(cb)](beast::error_code rec) mutable {
                        if (rec) { cb(rec, std::size_t{0}); return; }
                        self->start_read(ptr, len, std::move(cb));
                    });
                });
                return;
            }
            last_error_ = format_openssl_error("TLS read failed");
            net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable {
                cb(make_tls_error(4), std::size_t{0});
            });
        }

        void start_write(const void* ptr, std::size_t len, IoHandler handler) {
            if (!ptr || len == 0) {
                net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable {
                    cb(beast::error_code{}, std::size_t{0});
                });
                return;
            }
            int capped = static_cast<int>(std::min<std::size_t>(len, static_cast<std::size_t>(std::numeric_limits<int>::max())));
            int rc = SSL_write(ssl_, ptr, capped);
            if (rc > 0) {
                auto bytes = static_cast<std::size_t>(rc);
                flush_wbio([bytes, cb = std::move(handler)](beast::error_code ec) mutable {
                    cb(ec, ec ? std::size_t{0} : bytes);
                });
                return;
            }
            int err = SSL_get_error(ssl_, rc);
            if (err == SSL_ERROR_WANT_WRITE) {
                flush_wbio([self = shared_from_this(), ptr, len, cb = std::move(handler)](beast::error_code ec) mutable {
                    if (ec) { cb(ec, std::size_t{0}); return; }
                    self->start_write(ptr, len, std::move(cb));
                });
                return;
            }
            if (err == SSL_ERROR_WANT_READ) {
                flush_wbio([self = shared_from_this(), ptr, len, cb = std::move(handler)](beast::error_code ec) mutable {
                    if (ec) { cb(ec, std::size_t{0}); return; }
                    self->pump_rbio([self, ptr, len, cb = std::move(cb)](beast::error_code rec) mutable {
                        if (rec) { cb(rec, std::size_t{0}); return; }
                        self->start_write(ptr, len, std::move(cb));
                    });
                });
                return;
            }
            last_error_ = format_openssl_error("TLS write failed");
            net::post(tcp_.get_executor(), [cb = std::move(handler)]() mutable {
                cb(make_tls_error(5), std::size_t{0});
            });
        }

        beast::tcp_stream tcp_;
        SSL_CTX* ctx_{nullptr};
        SSL* ssl_{nullptr};
        BIO* rbio_{nullptr};
        BIO* wbio_{nullptr};
        std::vector<char> net_in_;
        std::vector<char> net_out_{};
        std::vector<char> write_chunk_{};
        std::deque<VoidHandler> flush_waiters_{};
        std::deque<VoidHandler> read_waiters_{};
        bool flushing_{false};
        bool reading_net_{false};
        std::string last_error_{};
    };

    std::shared_ptr<Core> core_;
};

// ADL teardown hooks required by boost::beast::websocket::stream.
inline void teardown(
    beast::role_type,
    TlsTcpStream& stream,
    beast::error_code& ec) {
    stream.lowest_layer().socket().close(ec);
}

template <class TeardownHandler>
void async_teardown(
    beast::role_type,
    TlsTcpStream& stream,
    TeardownHandler&& handler) {
    beast::error_code ec;
    stream.lowest_layer().socket().close(ec);
    net::post(stream.get_executor(), [cb = std::forward<TeardownHandler>(handler), ec]() mutable {
        cb(ec);
    });
}

}  // namespace noema::channel::tls

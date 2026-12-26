module noema.process;

import std;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.process;

namespace noema::process {

namespace net = boost::asio;
namespace bp = boost::process::v2;

namespace {

void strip_trailing_cr(std::string& line) {
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
}

}  // namespace

struct ChildProcess::Impl {
    Impl(
        const std::filesystem::path& exe,
        const RunSpec& spec,
        ChildOptions options)
        : options_(std::move(options)),
          io_(1),
          out_r_(io_),
          err_r_(io_),
          in_w_(io_),
          child_(spawn_child(exe, spec)) {
        pid_ = static_cast<std::uint64_t>(child_.id());
        start_stdout_read();
        start_stderr_read();
        io_thread_ = std::thread([this] { io_.run(); });
    }

    ~Impl() {
        (void)stop(std::chrono::milliseconds{500});
    }

    bp::process spawn_child(const std::filesystem::path& exe, const RunSpec& spec) {
        net::writable_pipe out_w{io_};
        net::connect_pipe(out_r_, out_w);

        net::writable_pipe err_w{io_};
        net::connect_pipe(err_r_, err_w);

        net::readable_pipe in_r{io_};
        net::connect_pipe(in_r, in_w_);

        bp::process_stdio stdio_init{in_r, out_w, err_w};
        auto start_dir = spec.working_dir.has_value()
                             ? bp::process_start_dir{spec.working_dir->string()}
                             : bp::process_start_dir{std::filesystem::current_path().string()};

        bp::process proc{io_, exe.string(), spec.args, stdio_init, start_dir};
        in_r.close();
        out_w.close();
        err_w.close();
        return proc;
    }

    void start_stdout_read() {
        net::async_read_until(
            out_r_,
            net::dynamic_buffer(out_buf_),
            '\n',
            [this](const boost::system::error_code& ec, std::size_t bytes) {
                if (bytes > 0) {
                    std::size_t line_len = bytes;
                    if (line_len > 0 && out_buf_[line_len - 1] == '\n') {
                        --line_len;
                    }
                    std::string line = out_buf_.substr(0, line_len);
                    out_buf_.erase(0, bytes);
                    strip_trailing_cr(line);
                    {
                        std::scoped_lock lock{read_mutex_};
                        stdout_lines_.push_back(std::move(line));
                    }
                    read_cv_.notify_one();
                }

                if (!ec) {
                    start_stdout_read();
                    return;
                }

                if (!out_buf_.empty()) {
                    std::string rem = std::move(out_buf_);
                    out_buf_.clear();
                    strip_trailing_cr(rem);
                    std::scoped_lock lock{read_mutex_};
                    stdout_lines_.push_back(std::move(rem));
                }
                {
                    std::scoped_lock lock{read_mutex_};
                    stdout_eof_ = true;
                    if (ec != net::error::eof && ec != net::error::operation_aborted &&
                        ec != net::error::broken_pipe) {
                        stdout_error_ = ec.message();
                    }
                }
                read_cv_.notify_all();
            });
    }

    void start_stderr_read() {
        net::async_read_until(
            err_r_,
            net::dynamic_buffer(err_buf_),
            '\n',
            [this](const boost::system::error_code& ec, std::size_t bytes) {
                if (bytes > 0) {
                    std::size_t line_len = bytes;
                    if (line_len > 0 && err_buf_[line_len - 1] == '\n') {
                        --line_len;
                    }
                    std::string line = err_buf_.substr(0, line_len);
                    err_buf_.erase(0, bytes);
                    strip_trailing_cr(line);
                    push_stderr_line(std::move(line));
                }

                if (!ec) {
                    start_stderr_read();
                    return;
                }

                if (!err_buf_.empty()) {
                    std::string rem = std::move(err_buf_);
                    err_buf_.clear();
                    strip_trailing_cr(rem);
                    push_stderr_line(std::move(rem));
                }
            });
    }

    void push_stderr_line(std::string line) {
        std::function<void(std::string)> cb;
        {
            std::scoped_lock lock{stderr_mutex_};
            if (options_.max_stderr_lines > 0) {
                while (stderr_lines_.size() >= options_.max_stderr_lines) {
                    stderr_lines_.pop_front();
                }
                stderr_lines_.push_back(line);
            }
            cb = options_.on_stderr_line;
        }
        if (cb) {
            cb(std::move(line));
        }
    }

    bool running() const noexcept {
        std::scoped_lock lock{proc_mutex_};
        if (reaped_) {
            return false;
        }
        boost::system::error_code ec;
        return child_.running(ec) && !ec;
    }

    std::expected<void, std::string> write_stdin(std::string_view data) {
        std::scoped_lock lock{write_mutex_};
        if (!in_w_.is_open()) {
            return std::unexpected("child stdin is closed");
        }
        boost::system::error_code ec;
        net::write(in_w_, net::buffer(data.data(), data.size()), ec);
        if (ec) {
            return std::unexpected("child stdin write failed: " + ec.message());
        }
        return {};
    }

    void close_stdin() noexcept {
        std::scoped_lock lock{write_mutex_};
        if (in_w_.is_open()) {
            boost::system::error_code ec;
            in_w_.close(ec);
        }
    }

    std::expected<std::string, std::string> read_stdout_line(std::chrono::milliseconds timeout) {
        std::unique_lock lock{read_mutex_};
        bool ready = read_cv_.wait_for(lock, timeout, [this] {
            return !stdout_lines_.empty() || stdout_eof_;
        });
        if (!stdout_lines_.empty()) {
            std::string line = std::move(stdout_lines_.front());
            stdout_lines_.pop_front();
            return line;
        }
        if (!ready) {
            return std::unexpected("timed out waiting for child stdout line");
        }
        if (!stdout_error_.empty()) {
            return std::unexpected("child stdout read error: " + stdout_error_);
        }
        return std::unexpected("child stdout closed (EOF)");
    }

    std::string stderr_tail() const {
        std::scoped_lock lock{stderr_mutex_};
        std::string out;
        for (std::size_t i = 0; i < stderr_lines_.size(); ++i) {
            if (i > 0) out.push_back('\n');
            out.append(stderr_lines_[i]);
        }
        return out;
    }

    int stop(std::chrono::milliseconds grace) noexcept {
        close_stdin();

        auto wait_until_exited = [this](std::chrono::milliseconds budget) -> bool {
            auto deadline = std::chrono::steady_clock::now() + budget;
            while (true) {
                {
                    std::scoped_lock lock{proc_mutex_};
                    if (reaped_) {
                        return true;
                    }
                    boost::system::error_code ec;
                    if (!child_.running(ec) || ec) {
                        return true;
                    }
                }
                if (std::chrono::steady_clock::now() >= deadline) {
                    return false;
                }
                std::this_thread::sleep_for(std::chrono::milliseconds{5});
            }
        };

        if (!wait_until_exited(grace)) {
            {
                std::scoped_lock lock{proc_mutex_};
                if (!reaped_) {
                    boost::system::error_code ec;
                    child_.request_exit(ec);
                }
            }
            if (!wait_until_exited(std::chrono::milliseconds{300})) {
                std::scoped_lock lock{proc_mutex_};
                if (!reaped_) {
                    boost::system::error_code ec;
                    child_.terminate(ec);
                }
            }
        }

        int code = exit_code_;
        {
            std::scoped_lock lock{proc_mutex_};
            if (!reaped_) {
                boost::system::error_code ec;
                code = child_.wait(ec);
                exit_code_ = code;
                reaped_ = true;
            } else {
                code = exit_code_;
            }
        }

        net::post(io_, [this] {
            boost::system::error_code ec;
            if (out_r_.is_open()) out_r_.cancel(ec);
            if (err_r_.is_open()) err_r_.cancel(ec);
        });

        if (io_thread_.joinable()) {
            io_thread_.join();
        }

        boost::system::error_code ec;
        if (out_r_.is_open()) out_r_.close(ec);
        if (err_r_.is_open()) err_r_.close(ec);
        return code;
    }

    ChildOptions options_;
    net::io_context io_;
    net::readable_pipe out_r_;
    net::readable_pipe err_r_;
    net::writable_pipe in_w_;
    mutable std::mutex proc_mutex_{};
    mutable bp::process child_;
    std::uint64_t pid_{0};
    bool reaped_{false};
    int exit_code_{-1};

    std::string out_buf_{};
    std::string err_buf_{};
    std::mutex write_mutex_{};
    std::mutex read_mutex_{};
    std::condition_variable read_cv_{};
    std::deque<std::string> stdout_lines_{};
    bool stdout_eof_{false};
    std::string stdout_error_{};

    mutable std::mutex stderr_mutex_{};
    std::deque<std::string> stderr_lines_{};

    std::thread io_thread_{};
};

ChildProcess::ChildProcess(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}
ChildProcess::~ChildProcess() = default;
ChildProcess::ChildProcess(ChildProcess&&) noexcept = default;
ChildProcess& ChildProcess::operator=(ChildProcess&&) noexcept = default;

std::expected<std::unique_ptr<ChildProcess>, std::string> ChildProcess::spawn(
    const RunSpec& spec,
    ChildOptions options) {
    auto exe = find_executable(spec.executable);
    if (!exe) {
        return std::unexpected(exe.error());
    }
    try {
        auto impl = std::make_unique<Impl>(*exe, spec, std::move(options));
        return std::unique_ptr<ChildProcess>(new ChildProcess(std::move(impl)));
    } catch (const std::exception& ex) {
        return std::unexpected(std::string{"failed to spawn child process: "} + ex.what());
    }
}

std::uint64_t ChildProcess::pid() const noexcept {
    return impl_ ? impl_->pid_ : 0;
}

bool ChildProcess::running() const noexcept {
    return impl_ != nullptr && impl_->running();
}

std::expected<void, std::string> ChildProcess::write_stdin(std::string_view data) {
    if (!impl_) {
        return std::unexpected("child process handle is empty");
    }
    return impl_->write_stdin(data);
}

std::expected<void, std::string> ChildProcess::write_line(std::string_view line) {
    std::string framed;
    framed.reserve(line.size() + 1);
    framed.append(line);
    framed.push_back('\n');
    return write_stdin(framed);
}

void ChildProcess::close_stdin() noexcept {
    if (impl_) {
        impl_->close_stdin();
    }
}

std::expected<std::string, std::string> ChildProcess::read_stdout_line(std::chrono::milliseconds timeout) {
    if (!impl_) {
        return std::unexpected("child process handle is empty");
    }
    return impl_->read_stdout_line(timeout);
}

std::string ChildProcess::stderr_tail() const {
    return impl_ ? impl_->stderr_tail() : std::string{};
}

int ChildProcess::stop(std::chrono::milliseconds grace) noexcept {
    return impl_ ? impl_->stop(grace) : -1;
}

}  // namespace noema::process

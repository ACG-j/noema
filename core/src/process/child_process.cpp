module noema.process;

import std;
import mcpplibs.os.process;

namespace noema::process {

namespace osp = mcpplibs::os::process;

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
        ChildOptions options,
        osp::process proc)
        : options_(std::move(options)),
          proc_(std::move(proc)) {
        (void)exe;
        (void)spec;
        pid_ = proc_.id();
        out_thread_ = std::thread([this] { read_stdout_loop(); });
        err_thread_ = std::thread([this] { read_stderr_loop(); });
    }

    ~Impl() {
        (void)stop(std::chrono::milliseconds{500});
    }

    void read_stdout_loop() {
        std::string buf;
        while (!stop_readers_.load(std::memory_order_relaxed)) {
            auto chunk = proc_.read_output_for(std::chrono::milliseconds{50});
            if (!chunk) {
                std::scoped_lock lock{read_mutex_};
                stdout_error_ = chunk.error().message();
                break;
            }
            if (!chunk->has_value()) {
                continue;
            }
            if ((*chunk)->empty()) {
                break;
            }
            buf.append(**chunk);
            std::size_t pos = 0;
            while (true) {
                auto nl = buf.find('\n', pos);
                if (nl == std::string::npos) {
                    break;
                }
                std::string line = buf.substr(pos, nl - pos);
                strip_trailing_cr(line);
                {
                    std::scoped_lock lock{read_mutex_};
                    stdout_lines_.push_back(std::move(line));
                }
                read_cv_.notify_one();
                pos = nl + 1;
            }
            if (pos > 0) {
                buf.erase(0, pos);
            }
        }
        if (!buf.empty()) {
            strip_trailing_cr(buf);
            std::scoped_lock lock{read_mutex_};
            stdout_lines_.push_back(std::move(buf));
        }
        {
            std::scoped_lock lock{read_mutex_};
            stdout_eof_ = true;
        }
        read_cv_.notify_all();
    }

    void read_stderr_loop() {
        std::string buf;
        while (!stop_readers_.load(std::memory_order_relaxed)) {
            auto chunk = proc_.read_error_for(std::chrono::milliseconds{50});
            if (!chunk || !chunk->has_value()) {
                if (!chunk) {
                    break;
                }
                continue;
            }
            if ((*chunk)->empty()) {
                break;
            }
            buf.append(**chunk);
            std::size_t pos = 0;
            while (true) {
                auto nl = buf.find('\n', pos);
                if (nl == std::string::npos) {
                    break;
                }
                std::string line = buf.substr(pos, nl - pos);
                strip_trailing_cr(line);
                push_stderr_line(std::move(line));
                pos = nl + 1;
            }
            if (pos > 0) {
                buf.erase(0, pos);
            }
        }
        if (!buf.empty()) {
            strip_trailing_cr(buf);
            push_stderr_line(std::move(buf));
        }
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

    bool poll_exited_locked() noexcept {
        if (reaped_) {
            return true;
        }
        auto st = proc_.try_wait();
        if (!st) {
            reaped_ = true;
            return true;
        }
        if (st->has_value()) {
            exit_code_ = (*st)->shell_code();
            reaped_ = true;
            return true;
        }
        return false;
    }

    bool running() const noexcept {
        std::scoped_lock lock{proc_mutex_};
        return !const_cast<Impl*>(this)->poll_exited_locked();
    }

    std::expected<void, std::string> write_stdin(std::string_view data) {
        std::scoped_lock lock{write_mutex_};
        if (stdin_closed_) {
            return std::unexpected("child stdin is closed");
        }
        auto res = proc_.write(data);
        if (!res) {
            return std::unexpected("child stdin write failed: " + res.error().message());
        }
        return {};
    }

    void close_stdin() noexcept {
        std::scoped_lock lock{write_mutex_};
        if (!stdin_closed_) {
            stdin_closed_ = true;
            proc_.close_input();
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
                    if (poll_exited_locked()) {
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
                    proc_.terminate();
                }
            }
            if (!wait_until_exited(std::chrono::milliseconds{300})) {
                std::scoped_lock lock{proc_mutex_};
                if (!reaped_) {
                    proc_.kill();
                }
            }
        }

        int code = exit_code_;
        {
            std::scoped_lock lock{proc_mutex_};
            if (!reaped_) {
                auto st = proc_.wait();
                exit_code_ = st ? st->shell_code() : -1;
                reaped_ = true;
            }
            code = exit_code_;
        }

        {
            std::unique_lock lock{read_mutex_};
            read_cv_.wait_for(lock, std::chrono::milliseconds{100}, [this] { return stdout_eof_; });
        }
        stop_readers_.store(true, std::memory_order_relaxed);
        if (out_thread_.joinable()) {
            out_thread_.join();
        }
        if (err_thread_.joinable()) {
            err_thread_.join();
        }
        return code;
    }

    ChildOptions options_;
    mutable std::mutex proc_mutex_{};
    mutable osp::process proc_;
    std::uint64_t pid_{0};
    bool reaped_{false};
    int exit_code_{-1};

    std::mutex write_mutex_{};
    bool stdin_closed_{false};

    std::atomic<bool> stop_readers_{false};
    std::mutex read_mutex_{};
    std::condition_variable read_cv_{};
    std::deque<std::string> stdout_lines_{};
    bool stdout_eof_{false};
    std::string stdout_error_{};

    mutable std::mutex stderr_mutex_{};
    std::deque<std::string> stderr_lines_{};

    std::thread out_thread_{};
    std::thread err_thread_{};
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
    osp::spawn_options opts{
        .program = *exe,
        .args = spec.args,
        .cwd = spec.working_dir.has_value() ? *spec.working_dir : std::filesystem::path{},
        .in = osp::stdio::pipe,
        .out = osp::stdio::pipe,
        .err = osp::stdio::pipe,
        .own_unit = true,
    };
    auto spawned = osp::process::spawn(opts);
    if (!spawned) {
        return std::unexpected("failed to spawn child process: " + spawned.error().message());
    }
    auto impl = std::make_unique<Impl>(*exe, spec, std::move(options), std::move(*spawned));
    return std::unique_ptr<ChildProcess>(new ChildProcess(std::move(impl)));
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

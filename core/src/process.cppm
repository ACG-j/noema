export module noema.process;

import std;

export namespace noema::process {

struct RunSpec {
    std::string executable{};
    std::vector<std::string> args{};
    std::optional<std::filesystem::path> working_dir{};
    std::optional<std::string> stdin_data{};
};

struct RunResult {
    int exit_code{-1};
    std::string stdout_text{};
    std::string stderr_text{};
};

struct ChildOptions {
    std::function<void(std::string)> on_stderr_line{};
    std::size_t max_stderr_lines{128};
};

class ChildProcess {
public:
    ~ChildProcess();

    ChildProcess(const ChildProcess&) = delete;
    ChildProcess& operator=(const ChildProcess&) = delete;
    ChildProcess(ChildProcess&&) noexcept;
    ChildProcess& operator=(ChildProcess&&) noexcept;

    [[nodiscard]] static std::expected<std::unique_ptr<ChildProcess>, std::string> spawn(
        const RunSpec& spec,
        ChildOptions options = {});

    [[nodiscard]] std::uint64_t pid() const noexcept;
    [[nodiscard]] bool running() const noexcept;

    std::expected<void, std::string> write_stdin(std::string_view data);
    std::expected<void, std::string> write_line(std::string_view line);
    void close_stdin() noexcept;

    [[nodiscard]] std::expected<std::string, std::string> read_stdout_line(
        std::chrono::milliseconds timeout = std::chrono::milliseconds{30000});

    [[nodiscard]] std::string stderr_tail() const;

    // Staged graceful shutdown: close stdin -> wait grace -> request_exit -> terminate -> reap.
    int stop(std::chrono::milliseconds grace = std::chrono::milliseconds{1000}) noexcept;

private:
    struct Impl;
    explicit ChildProcess(std::unique_ptr<Impl> impl);

    std::unique_ptr<Impl> impl_{};
};

std::expected<std::filesystem::path, std::string> find_executable(std::string_view name);
std::expected<RunResult, std::string> run_capture(const RunSpec& spec);
std::uint64_t current_pid();

}  // namespace noema::process

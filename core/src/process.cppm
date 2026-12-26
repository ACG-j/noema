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

std::expected<std::filesystem::path, std::string> find_executable(std::string_view name);
std::expected<RunResult, std::string> run_capture(const RunSpec& spec);
std::uint64_t current_pid();

}  // namespace noema::process

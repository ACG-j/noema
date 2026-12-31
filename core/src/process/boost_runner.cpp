module noema.process;

import std;
import mcpplibs.os.env;
import mcpplibs.os.process;

namespace noema::process {

namespace osp = mcpplibs::os::process;

std::expected<std::filesystem::path, std::string> find_executable(std::string_view name) {
    if (name.empty()) {
        return std::unexpected("empty executable name");
    }
    std::filesystem::path direct{name};
    if (direct.is_absolute()) {
        std::error_code ec;
        if (std::filesystem::exists(direct, ec)) {
            return direct;
        }
        return std::unexpected("executable not found: " + std::string{name});
    }
    auto resolved = mcpplibs::os::env::find_executable(name);
    if (!resolved || resolved->empty()) {
        return std::unexpected("executable not found in PATH: " + std::string{name});
    }
    return *resolved;
}

std::expected<RunResult, std::string> run_capture(const RunSpec& spec) {
    auto exe = find_executable(spec.executable);
    if (!exe) {
        return std::unexpected(exe.error());
    }

    osp::spawn_options opts{
        .program = *exe,
        .args = spec.args,
        .cwd = spec.working_dir.has_value() ? *spec.working_dir : std::filesystem::path{},
        .in = (spec.stdin_data.has_value() && !spec.stdin_data->empty()) ? osp::stdio::pipe : osp::stdio::null,
        .out = osp::stdio::pipe,
        .err = osp::stdio::pipe,
    };

    std::string_view input = spec.stdin_data.has_value() ? std::string_view{*spec.stdin_data} : std::string_view{};
    auto res = osp::run(std::move(opts), input);
    if (!res) {
        return std::unexpected("process execution failed: " + res.error().message());
    }
    return RunResult{
        .exit_code = res->status.shell_code(),
        .stdout_text = std::move(res->out),
        .stderr_text = std::move(res->err),
    };
}

std::uint64_t current_pid() {
    auto me = osp::self();
    return me ? me->id : 0;
}

}  // namespace noema::process

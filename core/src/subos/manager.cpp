module noema.subos;

import std;
import noema.process;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.os.dirs;
import mcpplibs.os.env;
import mcpplibs.os.platform;

namespace noema::subos {

namespace net = boost::asio;
using tcp = net::ip::tcp;

std::string resolve_xlings_bin(std::string_view preferred) {
    std::string_view name = preferred.empty() ? std::string_view{"xlings"} : preferred;
    if (noema::process::find_executable(name).has_value()) {
        return std::string{name};
    }
    if (name == "xlings") {
        const char* bin_name = (mcpplibs::os::host() == mcpplibs::os::platform::windows) ? "xlings.exe" : "xlings";
        std::filesystem::path xlings_home;
        if (auto env_home = mcpplibs::os::env::get("XLINGS_HOME"); env_home && !env_home->empty()) {
            xlings_home = *env_home;
        } else if (auto home = mcpplibs::os::dirs::home()) {
            xlings_home = *home / ".xlings";
        }
        if (!xlings_home.empty()) {
            std::filesystem::path candidate = xlings_home / "bin" / bin_name;
            std::error_code ec;
            if (std::filesystem::exists(candidate, ec)) {
                return candidate.string();
            }
        }
    }
    return std::string{name};
}

noema::process::RunSpec wrap_exec_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args,
    std::string_view xlings_bin,
    std::optional<std::filesystem::path> working_dir) {
    std::vector<std::string> args;
    args.reserve(inner_args.size() + 5);
    args.emplace_back("subos");
    args.emplace_back("exec");
    args.emplace_back(subos_name);
    args.emplace_back("--");
    args.emplace_back(inner_command);
    for (const auto& item : inner_args) {
        args.push_back(item);
    }
    return noema::process::RunSpec{
        .executable = xlings_bin.empty() ? std::string{"xlings"} : std::string{xlings_bin},
        .args = std::move(args),
        .working_dir = std::move(working_dir),
    };
}

noema::process::RunSpec resolve_run_spec(noema::process::RunSpec spec) {
    if (spec.executable == "xlings") {
        spec.executable = resolve_xlings_bin(spec.executable);
    }
    return spec;
}

Manager::Manager(std::string xlings_bin) : xlings_bin_(std::move(xlings_bin)) {}

bool Manager::is_available() const {
    return noema::process::find_executable(resolve_xlings_bin(xlings_bin_)).has_value();
}

std::expected<std::string, std::string> Manager::version() const {
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = resolve_xlings_bin(xlings_bin_),
        .args = {"--version"},
    });
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->exit_code != 0) {
        return std::unexpected("xlings --version exited with code " + std::to_string(res->exit_code) + ": " +
                               res->stderr_text);
    }
    while (!res->stdout_text.empty() && (res->stdout_text.back() == '\n' || res->stdout_text.back() == '\r')) {
        res->stdout_text.pop_back();
    }
    return res->stdout_text;
}

std::expected<std::string, std::string> Manager::list_raw_json(const std::filesystem::path& project_dir) const {
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = resolve_xlings_bin(xlings_bin_),
        .args = {"subos", "list", "--json"},
        .working_dir = project_dir,
    });
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->exit_code != 0) {
        return std::unexpected("xlings subos list failed: " + res->stderr_text);
    }
    return res->stdout_text;
}

std::expected<std::string, std::string> Manager::ps_raw_json_array(std::string_view subos_name) const {
    std::vector<std::string> args = {"subos", "ps", "--json"};
    if (!subos_name.empty()) {
        args.emplace_back(subos_name);
    }
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = resolve_xlings_bin(xlings_bin_),
        .args = std::move(args),
    });
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->exit_code != 0) {
        return std::unexpected("xlings subos ps failed: " + res->stderr_text);
    }
    std::string out = "[";
    bool first = true;
    std::size_t pos = 0;
    while (pos < res->stdout_text.size()) {
        auto end = res->stdout_text.find('\n', pos);
        std::string_view line = end == std::string::npos
                                    ? std::string_view{res->stdout_text}.substr(pos)
                                    : std::string_view{res->stdout_text}.substr(pos, end - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t')) {
            line.remove_prefix(1);
        }
        if (!line.empty() && line.front() == '{') {
            if (!first) out.push_back(',');
            out.append(line);
            first = false;
        }
        if (end == std::string::npos) break;
        pos = end + 1;
    }
    out.push_back(']');
    return out;
}

std::expected<std::string, std::string> Manager::config_raw_json(std::string_view subos_name) const {
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = resolve_xlings_bin(xlings_bin_),
        .args = {"subos", "config", std::string{subos_name}, "--json"},
    });
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->exit_code != 0) {
        return std::unexpected("xlings subos config failed: " + res->stderr_text);
    }
    return res->stdout_text;
}

std::expected<bool, std::string> Manager::is_running(std::string_view subos_name) const {
    auto arr = ps_raw_json_array(subos_name);
    if (!arr) {
        return std::unexpected(arr.error());
    }
    return arr->find('{') != std::string::npos;
}

std::expected<std::string, std::string> Manager::stop(std::string_view subos_name) const {
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = resolve_xlings_bin(xlings_bin_),
        .args = {"subos", "stop", std::string{subos_name}},
    });
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->exit_code != 0) {
        return std::unexpected("xlings subos stop failed: " + res->stderr_text);
    }
    return res->stdout_text;
}

std::expected<std::string, std::string> Manager::logs_tail(std::string_view subos_name, std::size_t lines) const {
    std::size_t clamped = std::clamp<std::size_t>(lines, 1, 500);
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = resolve_xlings_bin(xlings_bin_),
        .args = {"subos", "log", std::string{subos_name}, "-n", std::to_string(clamped)},
    });
    if (!res) {
        return std::unexpected(res.error());
    }
    if (res->exit_code != 0) {
        return std::unexpected("xlings subos log failed: " + res->stderr_text);
    }
    return res->stdout_text;
}

noema::process::RunSpec Manager::build_exec_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args,
    const std::filesystem::path& project_dir) const {
    return wrap_exec_spec(subos_name, inner_command, inner_args, xlings_bin_, project_dir);
}

std::expected<noema::process::RunResult, std::string> Manager::exec_capture(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args,
    const std::filesystem::path& project_dir) const {
    return noema::process::run_capture(
        resolve_run_spec(build_exec_spec(subos_name, inner_command, inner_args, project_dir)));
}

std::uint16_t Manager::allocate_local_port(std::uint16_t start_port) const {
    net::io_context io;
    for (std::uint32_t p = start_port; p < 65535; ++p) {
        boost::system::error_code ec;
        tcp::acceptor acceptor{io};
        tcp::endpoint ep{net::ip::make_address("127.0.0.1"), static_cast<std::uint16_t>(p)};
        acceptor.open(ep.protocol(), ec);
        if (ec) continue;
        acceptor.set_option(net::socket_base::reuse_address(true), ec);
        acceptor.bind(ep, ec);
        if (!ec) {
            return static_cast<std::uint16_t>(p);
        }
    }
    return 0;
}

}  // namespace noema::subos

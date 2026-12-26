module noema.subos;

import std;
import noema.process;
import mcpplibs.mwrap.boost.asio;

namespace noema::subos {

namespace net = boost::asio;
using tcp = net::ip::tcp;

Manager::Manager(std::string xlings_bin) : xlings_bin_(std::move(xlings_bin)) {}

bool Manager::is_available() const {
    return noema::process::find_executable(xlings_bin_).has_value();
}

std::expected<std::string, std::string> Manager::version() const {
    auto res = noema::process::run_capture(noema::process::RunSpec{
        .executable = xlings_bin_,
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
        .executable = xlings_bin_,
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

noema::process::RunSpec Manager::build_exec_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args,
    const std::filesystem::path& project_dir) const {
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
        .executable = xlings_bin_,
        .args = std::move(args),
        .working_dir = project_dir,
    };
}

std::expected<noema::process::RunResult, std::string> Manager::exec_capture(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args,
    const std::filesystem::path& project_dir) const {
    return noema::process::run_capture(build_exec_spec(subos_name, inner_command, inner_args, project_dir));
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

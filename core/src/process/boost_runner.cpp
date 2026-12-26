module noema.process;

import std;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.process;

namespace noema::process {

namespace net = boost::asio;
namespace bp = boost::process::v2;

std::expected<std::filesystem::path, std::string> find_executable(std::string_view name) {
    if (name.empty()) {
        return std::unexpected("empty executable name");
    }
    std::filesystem::path direct{name};
    if (direct.is_absolute() && std::filesystem::exists(direct)) {
        return direct;
    }
    auto resolved = bp::environment::find_executable(std::string{name});
    if (resolved.empty()) {
        return std::unexpected("executable not found in PATH: " + std::string{name});
    }
    return std::filesystem::path{resolved.string()};
}

std::expected<RunResult, std::string> run_capture(const RunSpec& spec) {
    auto exe = find_executable(spec.executable);
    if (!exe) {
        return std::unexpected(exe.error());
    }

    try {
        net::io_context io;

        net::readable_pipe out_r{io};
        net::writable_pipe out_w{io};
        net::connect_pipe(out_r, out_w);

        net::readable_pipe err_r{io};
        net::writable_pipe err_w{io};
        net::connect_pipe(err_r, err_w);

        net::readable_pipe in_r{io};
        net::writable_pipe in_w{io};
        net::connect_pipe(in_r, in_w);

        bp::process_stdio stdio_init{in_r, out_w, err_w};

        auto start_dir = spec.working_dir.has_value()
                             ? bp::process_start_dir{spec.working_dir->string()}
                             : bp::process_start_dir{std::filesystem::current_path().string()};

        bp::process child{io, exe->string(), spec.args, stdio_init, start_dir};

        in_r.close();
        out_w.close();
        err_w.close();

        if (spec.stdin_data.has_value() && !spec.stdin_data->empty()) {
            boost::system::error_code write_ec;
            net::write(in_w, net::buffer(*spec.stdin_data), write_ec);
        }
        in_w.close();

        std::string stdout_buf;
        std::string stderr_buf;

        net::async_read(out_r, net::dynamic_buffer(stdout_buf),
                        [](const boost::system::error_code&, std::size_t) {});
        net::async_read(err_r, net::dynamic_buffer(stderr_buf),
                        [](const boost::system::error_code&, std::size_t) {});

        io.run();
        int exit_code = child.wait();

        return RunResult{
            .exit_code = exit_code,
            .stdout_text = std::move(stdout_buf),
            .stderr_text = std::move(stderr_buf),
        };
    } catch (const std::exception& ex) {
        return std::unexpected(std::string{"process execution failed: "} + ex.what());
    }
}

std::uint64_t current_pid() {
    return static_cast<std::uint64_t>(bp::current_pid());
}

}  // namespace noema::process

module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;

namespace noema::server::detail {

noema::process::RunSpec subos_exec_published_spec(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);
std::expected<void, std::string> ensure_subos_session_running(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs);
std::string trim_pv(std::string_view s);

namespace {

std::string extract_http_url(std::string_view text) {
    auto pos = text.find("http://");
    if (pos == std::string_view::npos) pos = text.find("https://");
    if (pos == std::string_view::npos) return {};
    auto end = pos;
    while (end < text.size() && text[end] != ' ' && text[end] != '\t' && text[end] != '\r' &&
           text[end] != '\n' && text[end] != '"' && text[end] != '\'' && text[end] != '>' && text[end] != ')') {
        ++end;
    }
    return std::string{text.substr(pos, end - pos)};
}

}  // namespace

std::expected<std::pair<std::string, bool>, std::string> resolve_service_admin_url_impl(
    const noema::model::ManagedServiceConfig& cfg) {
    bool is_miyu_im = cfg.role == "native_agent" || cfg.id == "miyu_im";
    if (!is_miyu_im) {
        if (cfg.admin_url.empty()) return std::unexpected("admin_url_unavailable");
        return std::pair{cfg.admin_url, false};
    }
    auto cmd = cfg.command.empty() ? std::string{"$HOME/.local/bin/miyu"} : cfg.command;
    noema::process::RunSpec spec{};
    if (!cfg.subos_name.empty()) {
        auto pub = read_miyu_im_publish_specs(cfg.subos_name, cfg.admin_url, 8301);
        if (auto started = ensure_subos_session_running(cfg.subos_name, pub); !started) {
            return std::unexpected(started.error());
        }
        std::string shell_cmd = "BROWSER=echo ";
        if (cmd.starts_with("$HOME/")) {
            shell_cmd += "\"$HOME/" + cmd.substr(6) + "\" im web";
        } else {
            shell_cmd += "\"" + cmd + "\" im web";
        }
        spec = subos_exec_published_spec(cfg.subos_name, pub, "sh", {"-c", std::move(shell_cmd)});
    } else {
        spec = {.executable = "sh", .args = {"-c", "BROWSER=echo \"$1\" im web", "--", cmd}};
    }
    auto res = noema::process::run_capture(spec);
    if (!res) return std::unexpected(res.error());
    auto url = extract_http_url(res->stdout_text + "\n" + res->stderr_text);
    if (!url.empty()) return std::pair{std::move(url), true};
    auto msg = trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text);
    return std::unexpected(msg.empty() ? "failed to obtain miyu im web login URL" : msg);
}

noema::process::RunSpec subos_exec_adaptive_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args) {
    noema::subos::Manager mgr;
    if (auto sr = mgr.is_running(subos_name); sr && *sr) {
        auto pub = read_miyu_im_publish_specs(subos_name, "http://127.0.0.1:8302", 8301);
        return subos_exec_published_spec(subos_name, pub, inner_command, inner_args);
    }
    return noema::subos::resolve_run_spec(
        noema::subos::wrap_exec_spec(subos_name, inner_command, inner_args));
}

std::expected<std::string, std::string> read_service_qr_png(
    const noema::model::ManagedServiceConfig& cfg) {
    if (cfg.backend_config_file.empty()) {
        return std::unexpected("qr_unavailable");
    }
    auto qr_path = noema::model::expand_home_path(cfg.backend_config_file).parent_path() / "qrcode.png";
    std::error_code ec;
    if (!std::filesystem::exists(qr_path, ec) || !std::filesystem::is_regular_file(qr_path, ec)) {
        return std::unexpected("qr_not_ready");
    }
    std::ifstream ifs(qr_path, std::ios::binary);
    if (!ifs) {
        return std::unexpected("qr_read_failed");
    }
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

}  // namespace noema::server::detail

module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

HttpResponseData make_json_response(unsigned int status, std::string body);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});
std::string trim_pv(std::string_view s);
std::filesystem::path expand_home_pv(std::string_view raw);
std::string find_host_binary(std::string_view name);
bool parse_miyu_hosts(std::string_view json_text, std::vector<std::string>& out);
bool parse_miyu_ports(std::string_view json_text, std::vector<std::uint16_t>& out);
bool subos_exists(std::string_view name);
void probe_xlings_deepsuki(const std::string& xlings_path, noema::model::SetupXlingsProbe& out);
void probe_xlings_miyu(const std::string& xlings_path, noema::model::SetupXlingsProbe& out);
noema::model::SetupSubosPrereqProbe probe_subos_prereq();
bool is_miyu_im_installed(const std::string& miyu_cmd, std::string_view subos_name = {});
noema::model::SetupProbe build_setup_probe(const noema::model::AppConfig& config);
std::expected<std::string, std::string> ensure_miyu_qq_token(
    const std::filesystem::path& miyu_home,
    std::uint16_t port,
    std::string_view preferred_token);
noema::process::RunSpec subos_exec_adaptive_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);
std::filesystem::path miyu_home_for(std::string_view subos_name);
std::expected<bool, std::string> start_and_verify_miyu_im(
    std::string_view subos_name,
    const std::string& run_miyu,
    std::uint16_t ws_port);
std::expected<void, std::string> write_deepsuki_binding_config_impl(
    const std::filesystem::path& config_path,
    std::string_view mode,
    std::uint16_t reverse_ws_port,
    std::string_view native_token_fallback);
struct StandaloneBootstrapResult {
    bool ok{false};
    bool unit_created{false};
    bool used_subos{false};
    bool systemd_available{false};
    std::string config_path{};
    std::string env_path{};
    std::string detail{};
};
StandaloneBootstrapResult bootstrap_deepsuki_standalone(
    const std::string& id,
    const std::string& subos_name,
    const std::string& unit_name,
    const std::filesystem::path& inst_dir,
    std::uint16_t onebot_port,
    std::uint16_t reverse_ws_port,
    std::string_view bind_mode,
    std::string_view ob_token);

}  // namespace noema::server::detail

namespace noema::server {

namespace {

constexpr std::string_view kMiyuInstallScript =
    "command -v curl >/dev/null 2>&1 || { echo 'curl is required to download Miyu' >&2; exit 127; }; "
    "tmp=\"$(mktemp)\" || exit 1; "
    "trap 'rm -f \"$tmp\"' EXIT; "
    "curl -fsSL https://shorin.xyz/miyusetup -o \"$tmp\" || exit $?; "
    "sh \"$tmp\" --home";

HttpResponseData pa_json(unsigned int status, std::string body) {
    return detail::make_json_response(status, std::move(body));
}

HttpResponseData pa_error(unsigned int status, std::string_view code, std::string_view message = {}) {
    return detail::make_error_response(status, code, message);
}

noema::process::RunSpec maybe_subos(
    std::string_view subos_name,
    std::string executable,
    std::vector<std::string> args) {
    if (subos_name.empty()) {
        return {.executable = std::move(executable), .args = std::move(args)};
    }
    return detail::subos_exec_adaptive_spec(subos_name, executable, args);
}

void upsert_service(noema::model::AppConfig& cfg, noema::model::ManagedServiceConfig item) {
    auto it = std::ranges::find_if(cfg.services, [&](const auto& s) { return s.id == item.id; });
    if (it == cfg.services.end()) {
        cfg.services.push_back(std::move(item));
    } else {
        *it = std::move(item);
    }
}

void ensure_agent(noema::model::AppConfig& cfg, const noema::model::AgentConfig& item) {
    auto it = std::ranges::find_if(cfg.agents, [&](const auto& a) { return a.id == item.id; });
    if (it == cfg.agents.end()) {
        cfg.agents.push_back(item);
    } else {
        it->enabled = true;
        if (it->command.empty()) it->command = item.command;
        if (it->args.empty()) it->args = item.args;
    }
}

}  // namespace

class ControlServer::SetupState {
public:
    noema::model::SetupJobStatus snapshot() const {
        std::scoped_lock lock{mutex_};
        return status_;
    }

    bool try_begin(std::string phase) {
        std::scoped_lock lock{mutex_};
        if (status_.running) {
            return false;
        }
        status_ = noema::model::SetupJobStatus{
            .running = true,
            .ok = false,
            .phase = std::move(phase),
        };
        return true;
    }

    void push_step(std::string step, std::string status, std::string detail) {
        std::scoped_lock lock{mutex_};
        status_.steps.push_back(noema::model::SetupStepResult{
            .step = std::move(step),
            .status = std::move(status),
            .detail = std::move(detail),
        });
    }

    void finish(bool ok, std::string error = {}, std::string next_route = {}) {
        std::scoped_lock lock{mutex_};
        status_.running = false;
        status_.ok = ok;
        status_.phase = ok ? "done" : "failed";
        status_.error = std::move(error);
        status_.next_route = std::move(next_route);
    }

    void replace_worker(std::jthread t) {
        std::scoped_lock lock{mutex_};
        worker_ = std::move(t);
    }

private:
    mutable std::mutex mutex_{};
    noema::model::SetupJobStatus status_{};
    std::jthread worker_{};
};

namespace detail {

std::shared_ptr<ControlServer::SetupState> make_setup_state() {
    return std::make_shared<ControlServer::SetupState>();
}

}  // namespace detail

HttpResponseData ControlServer::handle_setup(const HttpRequestData& request, const RouteMatch& match) {
    const auto& segs = match.segments;  // ["api", "v1", "setup", ...]

    if (segs.size() == 4 && segs[3] == "probe") {
        if (request.method != "GET") return pa_error(405, "method_not_allowed");
        noema::model::AppConfig cfg_copy;
        {
            std::scoped_lock lock{mutex_};
            cfg_copy = config_;
        }
        auto encoded = noema::model::to_json(detail::build_setup_probe(cfg_copy));
        if (!encoded) return pa_error(500, "serialize_failed");
        return pa_json(200, std::move(*encoded));
    }

    if (segs.size() == 4 && segs[3] == "status") {
        if (request.method != "GET") return pa_error(405, "method_not_allowed");
        auto encoded = noema::model::to_json(setup_->snapshot());
        if (!encoded) return pa_error(500, "serialize_failed");
        return pa_json(200, std::move(*encoded));
    }

    if (segs.size() == 5 && segs[3] == "miyu" && segs[4] == "install-im") {
        if (request.method != "POST") return pa_error(405, "method_not_allowed");
        std::string miyu_cmd;
        std::string subos_name;
        {
            std::scoped_lock lock{mutex_};
            for (const auto& s : config_.services) {
                if (s.id == "miyu_im" || s.role == "native_agent") {
                    miyu_cmd = s.command;
                    subos_name = s.subos_name;
                    break;
                }
            }
        }
        if (miyu_cmd.empty()) {
            miyu_cmd = detail::find_host_binary("miyu");
        }
        if (miyu_cmd.empty()) {
            return pa_error(400, "miyu_not_installed", "未检测到 miyu 命令，请先通过官方脚本或开箱向导部署");
        }
        noema::process::RunSpec spec{};
        if (subos_name.empty()) {
            spec = {.executable = miyu_cmd, .args = {"pkg", "install", "--yes", "im"}};
        } else {
            spec = detail::subos_exec_adaptive_spec(subos_name, "sh", {"-c", "\"$HOME/.local/bin/miyu\" pkg install --yes im"});
        }
        auto res = noema::process::run_capture(spec);
        if (!res) {
            log("error", "setup", "miyu pkg install im failed: " + res.error());
            return pa_error(500, "install_im_failed", res.error());
        }
        if (res->exit_code != 0) {
            auto err = detail::trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text);
            auto formatted = subos_name.empty() ? err : format_subos_net_error(err);
            log("error", "setup", "miyu pkg install im exited " + std::to_string(res->exit_code) + ": " + formatted);
            return pa_error(500, "install_im_failed", formatted);
        }
        log("info", "setup", "miyu pkg install im succeeded");
        return pa_json(200, R"({"ok":true,"plugin":"im"})");
    }

    if (segs.size() == 4 && segs[3] == "apply") {
        if (request.method != "POST") return pa_error(405, "method_not_allowed");
        auto req = noema::model::parse_setup_apply_json(request.body.empty() ? "{}" : request.body);
        if (!req) {
            return pa_error(400, "invalid_request", req.error());
        }
        if (req->miyu_mode != "host" && req->miyu_mode != "subos") {
            return pa_error(400, "invalid_miyu_mode", "miyu_mode must be host or subos");
        }
        if (req->deepsuki_port == 0) {
            req->deepsuki_port = 8301;
        }
        if (!setup_->try_begin("applying")) {
            return pa_error(409, "setup_busy", "another setup job is already running");
        }

        auto state = setup_;
        auto apply_req = *req;
        state->replace_worker(std::jthread{[this, state, apply_req] {
            auto fail = [&](std::string step, std::string msg) {
                state->push_step(step, "error", msg);
                log("error", "setup", step + ": " + msg);
                state->finish(false, std::move(msg));
            };
            auto xlings = noema::subos::resolve_xlings_bin("xlings");
            bool has_xlings = noema::process::find_executable(xlings).has_value();

            noema::model::AppConfig cfg_copy;
            {
                std::scoped_lock lock{mutex_};
                cfg_copy = config_;
            }

            // Step 1: DeepSuki backend
            std::string next_route = "#/services";
            bool start_ds_later = false;
            bool ds_unit_ok = false;
            if (apply_req.channel_platform == "qq" && apply_req.channel_backend == "deepsuki") {
                bool subos_ok = detail::subos_exists("noema-qq-deepsuki");
                noema::model::SetupXlingsProbe xlings_probe{};
                if (has_xlings) detail::probe_xlings_deepsuki(xlings, xlings_probe);
                std::error_code ec;
                ds_unit_ok = std::filesystem::exists(detail::expand_home_pv("~/.config/systemd/user/noema-qq-deepsuki.service"), ec);
                std::string env_path = "~/.local/state/noema/subos/qq-deepsuki/env";
                bool has_env = std::filesystem::exists(detail::expand_home_pv(env_path), ec);
                std::string cfg_path = "~/.local/state/noema/subos/qq-deepsuki/qqnt/data/config.json";
                bool has_cfg = std::filesystem::exists(detail::expand_home_pv(cfg_path), ec);

                if (subos_ok) {
                    state->push_step("deepsuki", "ok", "检测到已部署 noema-qq-deepsuki SubOS，直接纳管");
                } else if (xlings_probe.deepsuki_installed) {
                    state->push_step("deepsuki", "ok", "检测到已通过 xlings 安装 deepsuki-qqnt " + xlings_probe.deepsuki_version);
                } else if (apply_req.deploy_missing) {
                    if (!has_xlings) return fail("deepsuki", "未找到 xlings，无法自动安装 deepsuki-qqnt");
                    state->push_step("deepsuki", "running", "正在通过 xlings 安装 deepsuki-qqnt...");
                    log("info", "setup", "running xlings install deepsuki-qqnt --yes");
                    auto inst = noema::process::run_capture(
                        {.executable = xlings, .args = {"install", "-g", "xim:deepsuki-qqnt", "--yes"}, .working_dir = detail::expand_home_pv("~")});
                    if (!inst || inst->exit_code != 0) {
                        std::string err = !inst ? inst.error() : detail::trim_pv(inst->stderr_text.empty() ? inst->stdout_text : inst->stderr_text);
                        return fail("deepsuki", "xlings 安装 deepsuki-qqnt 失败: " + err);
                    }
                    state->push_step("deepsuki", "ok", "已通过 xlings 安装 deepsuki-qqnt");
                } else {
                    state->push_step("deepsuki", "warn", "未检测到 noema-qq-deepsuki，已登记服务项（待部署）");
                }

                if (!subos_ok && !has_cfg && (xlings_probe.deepsuki_installed || apply_req.deploy_missing)) {
                    auto boot = detail::bootstrap_deepsuki_standalone(
                        "qq_deepsuki", "noema-qq-deepsuki", "noema-qq-deepsuki.service",
                        detail::expand_home_pv("~/.local/state/noema/subos/qq-deepsuki"),
                        5700, apply_req.deepsuki_port, apply_req.default_agent == "miyu" ? "native" : "channel", "");
                    if (boot.ok) {
                        has_env = true;
                        has_cfg = true;
                        ds_unit_ok = ds_unit_ok || boot.unit_created;
                        state->push_step("deepsuki_bootstrap", "ok", boot.detail);
                    } else {
                        state->push_step("deepsuki_bootstrap", "warn", boot.detail);
                    }
                }

                auto existing_it = std::ranges::find_if(cfg_copy.services, [](const auto& s) { return s.id == "qq_deepsuki"; });
                if (existing_it == cfg_copy.services.end()) {
                    bool has_webui = std::filesystem::exists(detail::expand_home_pv("~/.local/state/noema/subos/qq-deepsuki/webui/app/server.py"), ec);
                    upsert_service(cfg_copy, noema::model::ManagedServiceConfig{
                        .id = "qq_deepsuki", .label = "DeepSuki QQ", .role = "channel",
                        .kind = ds_unit_ok ? "systemd_user" : (subos_ok ? "subos" : "command"),
                        .deploy_mode = subos_ok ? "subos" : "host",
                        .unit = ds_unit_ok ? "noema-qq-deepsuki.service" : "",
                        .subos_name = subos_ok ? "noema-qq-deepsuki" : "",
                        .admin_url = has_webui ? "http://127.0.0.1:6099" : "",
                        .backend_kind = has_env ? (has_webui ? "onebot_webui" : "onebot_management") : "",
                        .backend_url = has_env ? (has_webui ? "http://127.0.0.1:6099" : "http://127.0.0.1:6098") : "",
                        .backend_env_file = has_env ? env_path : "",
                        .backend_config_file = has_cfg ? cfg_path : "",
                        .bound_mode = apply_req.default_agent == "miyu" ? "native" : "channel",
                        .bound_target = apply_req.default_agent == "miyu" ? "miyu_im" : apply_req.default_agent,
                        .note = has_webui ? "默认 QQ 协议端（SubOS 隔离）" : "默认 QQ 协议端（standalone）",
                    });
                } else {
                    if (existing_it->backend_kind.empty() && has_env) {
                        existing_it->backend_kind = "onebot_management";
                        existing_it->backend_url = "http://127.0.0.1:6098";
                    }
                    if (existing_it->backend_config_file.empty() && has_cfg) existing_it->backend_config_file = cfg_path;
                    if (existing_it->kind != "systemd_user" && ds_unit_ok) { existing_it->kind = "systemd_user"; existing_it->unit = "noema-qq-deepsuki.service"; }
                    if (existing_it->bound_mode.empty()) {
                        existing_it->bound_mode = apply_req.default_agent == "miyu" ? "native" : "channel";
                        existing_it->bound_target = apply_req.default_agent == "miyu" ? "miyu_im" : apply_req.default_agent;
                    }
                }
                if (has_env) next_route = "#/services/qq_deepsuki";
                start_ds_later = apply_req.start_services && ds_unit_ok;
            }

            // Step 2: Primary agent (Miyu native or ACP/CLI)
            if (apply_req.default_agent == "miyu") {
                std::string miyu_cmd = "miyu";
                std::string subos_name;
                if (apply_req.miyu_mode == "subos") {
                    subos_name = "noema-miyu";
                    if (!has_xlings) {
                        return fail("miyu", "未找到 xlings，无法创建 noema-miyu SubOS");
                    }
                    if (auto pre = detail::probe_subos_prereq(); !pre.ready) {
                        return fail("miyu_subos", "无法运行隔离 SubOS：" + pre.missing_hint);
                    }
                    if (!detail::subos_exists(subos_name)) {
                        state->push_step("miyu_subos", "running", "正在创建 SubOS: noema-miyu...");
                        auto cr = noema::process::run_capture(
                            {.executable = xlings, .args = {"subos", "new", subos_name, "--sandbox", "private"}});
                        if (!cr || cr->exit_code != 0) {
                            std::string err = !cr ? cr.error() : detail::trim_pv(cr->stderr_text.empty() ? cr->stdout_text : cr->stderr_text);
                            return fail("miyu_subos", "创建 noema-miyu 失败: " + err);
                        }
                        std::vector<std::string> cfg_args = {
                            "subos", "config", subos_name,
                            "--net", "nat",
                            "--allow", "host-loopback",
                            "--fetch", "ask",
                        };
                        auto ca_mounts = detect_host_ca_mounts();
                        cfg_args.insert(cfg_args.end(), ca_mounts.begin(), ca_mounts.end());
                        auto cf = noema::process::run_capture({.executable = xlings, .args = std::move(cfg_args)});
                        if (!cf || cf->exit_code != 0) {
                            std::string err = !cf ? cf.error() : detail::trim_pv(cf->stderr_text.empty() ? cf->stdout_text : cf->stderr_text);
                            return fail("miyu_subos", "配置 noema-miyu 策略失败: " + format_subos_net_error(err));
                        }
                        state->push_step("miyu_subos", "ok", "已创建并配置 noema-miyu SubOS");
                    }
                    auto chk = noema::process::run_capture(
                        maybe_subos(subos_name, "sh", {"-c", "test -x \"$HOME/.local/bin/miyu\""}));
                    if ((!chk || chk->exit_code != 0) && apply_req.deploy_missing) {
                        state->push_step("miyu_install", "running", "正在 SubOS 内执行官方脚本安装 Miyu (--home)...");
                        auto inst = noema::process::run_capture(
                            maybe_subos(subos_name, "sh", {"-c", std::string{kMiyuInstallScript}}));
                        if (!inst || inst->exit_code != 0) {
                            std::string err = !inst ? inst.error() : detail::trim_pv(inst->stderr_text.empty() ? inst->stdout_text : inst->stderr_text);
                            return fail("miyu_install", "SubOS 安装 Miyu 失败: " + format_subos_net_error(err));
                        }
                        state->push_step("miyu_install", "ok", "已在 SubOS 内安装 Miyu");
                    }
                    miyu_cmd = "sh";
                } else {
                    auto host_miyu = detail::find_host_binary("miyu");
                    if (host_miyu.empty()) {
                        if (!apply_req.deploy_missing) {
                            return fail("miyu", "本机未找到 miyu，请选择自动部署或 SubOS 部署");
                        }
                        noema::model::SetupXlingsProbe mi_probe{};
                        if (has_xlings) detail::probe_xlings_miyu(xlings, mi_probe);
                        if (has_xlings && mi_probe.miyu_available) {
                            state->push_step("miyu_install", "running", "正在通过 xlings 安装 miyu-agent:miyu...");
                            auto inst = noema::process::run_capture(
                                {.executable = xlings,
                                 .args = {"install", "-g", "miyu-agent:miyu", "--yes"},
                                 .working_dir = detail::expand_home_pv("~")});
                            if (!inst || inst->exit_code != 0) {
                                std::string err = !inst ? inst.error() : detail::trim_pv(inst->stderr_text.empty() ? inst->stdout_text : inst->stderr_text);
                                return fail("miyu_install", "xlings 安装 miyu-agent:miyu 失败: " + err);
                            }
                            state->push_step("miyu_install", "ok", "已通过 xlings 安装 miyu-agent:miyu");
                        } else {
                            state->push_step("miyu_install", "running", "正在执行官方脚本安装 Miyu (--home)...");
                            auto inst = noema::process::run_capture(
                                {.executable = "sh", .args = {"-c", std::string{kMiyuInstallScript}}});
                            if (!inst || inst->exit_code != 0) {
                                std::string err = !inst ? inst.error() : detail::trim_pv(inst->stderr_text.empty() ? inst->stdout_text : inst->stderr_text);
                                return fail("miyu_install", "安装 Miyu 失败: " + err);
                            }
                        }
                        host_miyu = detail::find_host_binary("miyu");
                    }
                    if (host_miyu.empty()) {
                        return fail("miyu", "未找到安装后的 miyu 可执行文件");
                    }
                    miyu_cmd = host_miyu;
                    state->push_step("miyu", "ok", "使用本机 Miyu: " + miyu_cmd);
                }

                // Ensure im plugin is installed
                std::string run_miyu = subos_name.empty() ? miyu_cmd : std::string{"miyu"};
                if (subos_name.empty()) {
                    if (!detail::is_miyu_im_installed(run_miyu)) {
                        state->push_step("miyu_im_pkg", "running", "正在执行 miyu pkg install im...");
                        auto pi = noema::process::run_capture(
                            {.executable = run_miyu, .args = {"pkg", "install", "--yes", "im"}});
                        if (!pi || pi->exit_code != 0) {
                            std::string err = !pi ? pi.error() : detail::trim_pv(pi->stderr_text.empty() ? pi->stdout_text : pi->stderr_text);
                            return fail("miyu_im_pkg", "安装 im 插件失败: " + err);
                        }
                        state->push_step("miyu_im_pkg", "ok", "已安装 Miyu im 插件");
                    } else {
                        state->push_step("miyu_im_pkg", "ok", "Miyu im 插件已安装");
                    }

                    // Align host & port without clobbering existing tokens!
                    std::vector<std::string> hosts;
                    if (auto h = noema::process::run_capture({.executable = run_miyu, .args = {"config", "get", "im.qq.hosts", "--format", "json"}}); h && h->exit_code == 0) {
                        detail::parse_miyu_hosts(h->stdout_text, hosts);
                    }
                    if (!std::ranges::contains(hosts, std::string{"127.0.0.1"})) {
                        (void)noema::process::run_capture({.executable = run_miyu, .args = {"config", "set", "im.qq.hosts", R"(["127.0.0.1"])"}});
                    }
                    std::vector<std::uint16_t> ports;
                    if (auto p = noema::process::run_capture({.executable = run_miyu, .args = {"config", "get", "im.qq.ports", "--format", "json"}}); p && p->exit_code == 0) {
                        detail::parse_miyu_ports(p->stdout_text, ports);
                    }
                    if (!std::ranges::contains(ports, apply_req.deepsuki_port)) {
                        std::string port_json = "[" + std::to_string(apply_req.deepsuki_port) + "]";
                        (void)noema::process::run_capture({.executable = run_miyu, .args = {"config", "set", "im.qq.ports", port_json}});
                    }
                    state->push_step("miyu_config", "ok", "已对齐 im.qq 监听配置（127.0.0.1:" + std::to_string(apply_req.deepsuki_port) + "）");
                } else {
                    if (!detail::is_miyu_im_installed("", subos_name)) {
                        state->push_step("miyu_im_pkg", "running", "正在 SubOS 内安装 im 插件...");
                        auto im_inst = noema::process::run_capture(
                            maybe_subos(subos_name, "sh", {"-c", "\"$HOME/.local/bin/miyu\" pkg install --yes im"}));
                        if (!im_inst || im_inst->exit_code != 0) {
                            std::string err = !im_inst ? im_inst.error() : detail::trim_pv(im_inst->stderr_text.empty() ? im_inst->stdout_text : im_inst->stderr_text);
                            return fail("miyu_im_pkg", "SubOS 内安装 im 插件失败: " + format_subos_net_error(err));
                        }
                        state->push_step("miyu_im_pkg", "ok", "已在 SubOS 内安装 im 插件");
                    } else {
                        state->push_step("miyu_im_pkg", "ok", "SubOS 内 Miyu im 插件已安装");
                    }
                    std::string port_json = "[" + std::to_string(apply_req.deepsuki_port) + "]";
                    // pasta --publish forwards into the sandbox's 0.0.0.0 listener; host exposure stays 127.0.0.1.
                    (void)noema::process::run_capture(maybe_subos(
                        subos_name, "sh",
                        {"-c", "\"$HOME/.local/bin/miyu\" config set im.qq.hosts '[\"0.0.0.0\"]' && "
                               "\"$HOME/.local/bin/miyu\" config set im.qq.ports '" + port_json + "' && "
                               "\"$HOME/.local/bin/miyu\" config set im.web.listen '\"0.0.0.0\"'"}));
                    state->push_step("miyu_config", "ok", "已在 SubOS 内配置 im.qq（0.0.0.0:" + std::to_string(apply_req.deepsuki_port) + "，宿主 127.0.0.1）");
                }

                auto mh = detail::miyu_home_for(subos_name);
                if (auto aligned_tok = detail::ensure_miyu_qq_token(mh, apply_req.deepsuki_port, ""); aligned_tok) {
                    if (apply_req.channel_platform == "qq" && apply_req.channel_backend == "deepsuki") {
                        auto ds_cfg = detail::expand_home_pv("~/.local/state/noema/subos/qq-deepsuki/qqnt/data/config.json");
                        std::error_code cfg_ec;
                        if (std::filesystem::exists(ds_cfg, cfg_ec)) {
                            if (auto wr = detail::write_deepsuki_binding_config_impl(ds_cfg, "native", apply_req.deepsuki_port, *aligned_tok); !wr) {
                                state->push_step("miyu_token", "warn", "写入 DeepSuki reverse_ws 失败: " + wr.error());
                            } else {
                                state->push_step("miyu_token", "ok", "已对齐 Miyu 与 DeepSuki 的 reverse_ws 及 token");
                            }
                        }
                    }
                } else {
                    state->push_step("miyu_token", "warn", "未能自动对齐 token: " + aligned_tok.error());
                }

                if (apply_req.start_services) {
                    auto started = detail::start_and_verify_miyu_im(subos_name, run_miyu, apply_req.deepsuki_port);
                    if (!started) {
                        state->push_step("miyu_start", "warn", started.error());
                    } else {
                        state->push_step("miyu_start", "ok", *started ? "已启动 miyu-im" : "miyu-im 已在运行");
                    }
                }
                upsert_service(cfg_copy, noema::model::ManagedServiceConfig{
                    .id = "miyu_im",
                    .label = "Miyu IM",
                    .role = "native_agent",
                    .kind = "command",
                    .deploy_mode = apply_req.miyu_mode,
                    .subos_name = subos_name,
                    .command = subos_name.empty() ? miyu_cmd : "$HOME/.local/bin/miyu",
                    .start_args = {"im", "start"},
                    .stop_args = {"im", "stop"},
                    .restart_args = {"im", "restart"},
                    .status_args = {"im", "status"},
                    .logs_args = {"im", "logs"},
                    .status_file = subos_name.empty() ? "~/.miyu/var/lib/im/status.json" : (mh / "var" / "lib" / "im" / "status.json").string(),
                    .log_file = subos_name.empty() ? "~/.miyu/var/log/im/im.log" : (mh / "var" / "log" / "im" / "im.log").string(),
                    .admin_url = "http://127.0.0.1:8302",
                    .note = subos_name.empty() ? "本机原生多平台助手" : "SubOS 隔离原生多平台助手",
                });
            } else {
                std::string cmd = apply_req.default_agent;
                std::vector<std::string> args;
                std::string kind = "acp";
                if (apply_req.default_agent == "dsh") {
                    args = {"--profile", "acp"};
                } else if (apply_req.default_agent == "agy") {
                    args = {"acp"};
                } else if (apply_req.default_agent == "claude_cli" || apply_req.default_agent == "claude") {
                    cmd = "claude";
                    kind = "claude_cli";
                } else if (apply_req.default_agent == "codex_cli" || apply_req.default_agent == "codex") {
                    cmd = "codex";
                    kind = "codex_cli";
                }
                auto found = detail::find_host_binary(cmd);
                ensure_agent(cfg_copy, noema::model::AgentConfig{
                    .id = apply_req.default_agent,
                    .kind = kind,
                    .command = found.empty() ? cmd : found,
                    .args = args,
                    .enabled = true,
                });
                cfg_copy.default_agent_id = apply_req.default_agent;
                state->push_step("agent", "ok", "已将默认助手切换为 " + apply_req.default_agent);
                next_route = "#/agents";
            }

            // Step 3: Start DeepSuki after WS endpoints & tokens are aligned
            if (start_ds_later) {
                auto act = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "is-active", "noema-qq-deepsuki.service"}});
                if (!act || act->exit_code != 0) {
                    auto st = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "start", "noema-qq-deepsuki.service"}});
                    state->push_step("deepsuki_start", (st && st->exit_code == 0) ? "ok" : "warn",
                                     (st && st->exit_code == 0) ? "已启动 noema-qq-deepsuki.service" : "启动 noema-qq-deepsuki.service 失败，可在服务页重试");
                } else {
                    state->push_step("deepsuki_start", "ok", "noema-qq-deepsuki.service 已在运行");
                }
            }

            // Persist config cleanly
            {
                std::scoped_lock lock{mutex_};
                auto prev = config_;
                config_ = cfg_copy;
                if (auto saved = commit_config_locked(prev); !saved) {
                    return fail("save_config", "保存配置失败: " + saved.error());
                }
            }
            state->push_step("save_config", "ok", "已更新并保存 Noema 配置");
            log("info", "setup", "setup wizard completed");
            state->finish(true, {}, next_route);
        }});

        auto encoded = noema::model::to_json(state->snapshot());
        if (!encoded) return pa_error(500, "serialize_failed");
        return pa_json(202, std::move(*encoded));
    }

    return pa_error(404, "not_found");
}

}  // namespace noema::server

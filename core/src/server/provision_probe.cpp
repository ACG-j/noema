module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.glaze;
import mcpplibs.os.dirs;

namespace noema::server::detail {

noema::process::RunSpec subos_exec_adaptive_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);

struct MiyuConfigLeafStrVec {
    std::vector<std::string> value{};
};

struct MiyuConfigLeafPortVec {
    std::vector<std::uint16_t> value{};
};

struct MiyuHostsResp {
    std::optional<MiyuConfigLeafStrVec> hosts{};
};

struct MiyuImStatusFile {
    std::optional<bool> running{};
    std::optional<std::int64_t> pid{};
    struct Peer {
        std::optional<bool> connected{};
    };
    std::optional<Peer> napcat{};
};

std::string trim_pv(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) {
        s.remove_suffix(1);
    }
    return std::string{s};
}

std::filesystem::path expand_home_pv(std::string_view raw) {
    return noema::model::expand_home_path(raw);
}

std::string find_host_binary(std::string_view name) {
    if (auto found = noema::process::find_executable(name); found.has_value()) {
        return found->string();
    }
    std::vector<std::filesystem::path> extras;
    if (auto xh = noema::model::xlings_home_dir(); !xh.empty()) {
        extras.push_back(xh / "subos" / "default" / "bin" / name);
    }
    if (auto home = mcpplibs::os::dirs::home()) {
        extras.push_back(*home / ".local" / "bin" / name);
        extras.push_back(*home / ".npm-global" / "bin" / name);
    }
    extras.push_back(std::filesystem::path{"/usr/bin"} / name);
    for (const auto& p : extras) {
        std::error_code ec;
        if (std::filesystem::exists(p, ec)) {
            return p.string();
        }
    }
    return {};
}

bool tcp_reachable(std::string_view host, std::uint16_t port) {
    try {
        boost::asio::io_context ioc{1};
        boost::asio::ip::tcp::socket sock{ioc};
        boost::system::error_code ec;
        auto addr = boost::asio::ip::make_address(std::string{host}, ec);
        if (ec) return false;
        sock.connect({addr, port}, ec);
        return !ec;
    } catch (...) {
        return false;
    }
}

bool parse_miyu_hosts(std::string_view json_text, std::vector<std::string>& out) {
    auto pos = json_text.find("\"value\"");
    if (pos == std::string_view::npos) return false;
    auto lb = json_text.find('[', pos);
    auto rb = lb == std::string_view::npos ? std::string_view::npos : json_text.find(']', lb);
    if (lb == std::string_view::npos || rb == std::string_view::npos) return false;
    std::string arr{json_text.substr(lb, rb - lb + 1)};
    std::vector<std::string> parsed;
    if (glz::read_json(parsed, arr)) return false;
    out = std::move(parsed);
    return true;
}

bool parse_miyu_ports(std::string_view json_text, std::vector<std::uint16_t>& out) {
    auto pos = json_text.find("\"value\"");
    if (pos == std::string_view::npos) return false;
    auto lb = json_text.find('[', pos);
    auto rb = lb == std::string_view::npos ? std::string_view::npos : json_text.find(']', lb);
    if (lb == std::string_view::npos || rb == std::string_view::npos) return false;
    std::string arr{json_text.substr(lb, rb - lb + 1)};
    std::vector<std::uint16_t> parsed;
    if (glz::read_json(parsed, arr)) return false;
    out = std::move(parsed);
    return true;
}

bool subos_exists(std::string_view name) {
    auto xh = noema::model::xlings_home_dir();
    if (xh.empty()) return false;
    std::error_code ec;
    return std::filesystem::is_directory(xh / "subos" / name, ec);
}

struct XlingsPkgStatus {
    bool available{false};
    bool installed{false};
    std::string version{};
};

XlingsPkgStatus probe_xlings_package(const std::string& xlings_path, std::string_view pkg_id) {
    XlingsPkgStatus out{};
    auto info = noema::process::run_capture(
        {.executable = xlings_path, .args = {"info", std::string{pkg_id}}, .working_dir = expand_home_pv("~")});
    if (!info || info->exit_code != 0) return out;
    std::istringstream iss{info->stdout_text};
    std::string line;
    while (std::getline(iss, line)) {
        auto t = trim_pv(line);
        if (t.starts_with("available ")) {
            auto val = trim_pv(t.substr(10));
            auto end = val.find_first_of(", \t");
            out.available = true;
            out.version = end == std::string::npos ? val : val.substr(0, end);
        } else if (t.starts_with("aliases ") && t.find("latest -> ") != std::string::npos) {
            auto pos = t.find("latest -> ") + 10;
            auto val = trim_pv(t.substr(pos));
            auto end = val.find_first_of(", \t");
            out.available = true;
            out.version = end == std::string::npos ? val : val.substr(0, end);
        } else if (t.starts_with("selected installed") && t.find("yes") != std::string::npos) {
            out.installed = true;
        }
    }
    return out;
}

void probe_xlings_deepsuki(const std::string& xlings_path, noema::model::SetupXlingsProbe& out) {
    auto ds = probe_xlings_package(xlings_path, "xim:deepsuki-qqnt");
    out.deepsuki_available = ds.available;
    out.deepsuki_installed = ds.installed;
    out.deepsuki_version = std::move(ds.version);
}

void probe_xlings_miyu(const std::string& xlings_path, noema::model::SetupXlingsProbe& out) {
    auto mi = probe_xlings_package(xlings_path, "miyu-agent:miyu");
    out.miyu_available = mi.available;
    out.miyu_installed = mi.installed;
    out.miyu_version = std::move(mi.version);
}

noema::model::SetupSubosPrereqProbe probe_subos_prereq() {
    noema::model::SetupSubosPrereqProbe out{};
    out.bwrap_path = find_host_binary("bwrap");
    out.bwrap_available = !out.bwrap_path.empty();
    out.pasta_path = find_host_binary("pasta");
    out.pasta_available = !out.pasta_path.empty();
    out.ready = out.bwrap_available && out.pasta_available;
    if (!out.ready) {
        std::vector<std::string> missing;
        std::vector<std::string> apt_pkgs;
        std::vector<std::string> pac_pkgs;
        if (!out.bwrap_available) {
            missing.emplace_back("bwrap");
            apt_pkgs.emplace_back("bubblewrap");
            pac_pkgs.emplace_back("bubblewrap");
        }
        if (!out.pasta_available) {
            missing.emplace_back("pasta");
            apt_pkgs.emplace_back("passt");
            pac_pkgs.emplace_back("passt");
        }
        auto join = [](const std::vector<std::string>& v, std::string_view sep) {
            std::string s;
            for (std::size_t i = 0; i < v.size(); ++i) {
                if (i > 0) s += sep;
                s += v[i];
            }
            return s;
        };
        out.missing_hint = "缺少 " + join(missing, "、") +
                           "（Ubuntu/Debian: sudo apt install " + join(apt_pkgs, " ") +
                           "；Fedora/RHEL: sudo dnf install " + join(apt_pkgs, " ") +
                           "；Arch: sudo pacman -S " + join(pac_pkgs, " ") + "）";
    }
    return out;
}

bool is_xlings_miyu_path(std::string_view path) {
    return path.find("miyu-agent-x-miyu") != std::string_view::npos ||
           path.find("subos/default/bin/miyu") != std::string_view::npos ||
           path.find(".xlings/") != std::string_view::npos;
}

bool is_miyu_im_installed(const std::string& miyu_cmd, std::string_view subos_name = {}) {
    noema::process::RunSpec spec{
        .executable = miyu_cmd,
        .args = {"pkg", "list"},
    };
    if (!subos_name.empty()) {
        spec = subos_exec_adaptive_spec(subos_name, "sh", {"-c", "\"$HOME/.local/bin/miyu\" pkg list"});
    }
    auto res = noema::process::run_capture(spec);
    if (!res || res->exit_code != 0) return false;
    std::string_view out = res->stdout_text;
    while (!out.empty()) {
        auto nl = out.find('\n');
        auto line = nl == std::string_view::npos ? out : out.substr(0, nl);
        if (line.starts_with("im:") || line.starts_with("im ")) {
            return true;
        }
        if (nl == std::string_view::npos) break;
        out.remove_prefix(nl + 1);
    }
    return false;
}

noema::model::SetupProbe build_setup_probe(const noema::model::AppConfig& config) {
    noema::model::SetupProbe probe{};

    // 1. xlings, xim:deepsuki-qqnt, miyu-agent:miyu & SubOS prereqs
    probe.subos_prereq = probe_subos_prereq();
    auto xlings_path = noema::subos::resolve_xlings_bin("xlings");
    if (noema::process::find_executable(xlings_path).has_value()) {
        probe.xlings.available = true;
        probe.xlings.path = xlings_path;
        if (auto ver = noema::process::run_capture({.executable = xlings_path, .args = {"--version"}}); ver && ver->exit_code == 0) {
            probe.xlings.version = trim_pv(ver->stdout_text);
        }
        probe_xlings_deepsuki(xlings_path, probe.xlings);
        probe_xlings_miyu(xlings_path, probe.xlings);
    }

    // 2. Miyu (host + subos)
    probe.miyu.official_install_cmd = "curl -fsSL https://shorin.xyz/miyusetup | sh -s -- --home";
    probe.miyu.host_path = find_host_binary("miyu");
    probe.miyu.host_installed = !probe.miyu.host_path.empty();
    if (probe.miyu.host_installed) {
        if (auto ver = noema::process::run_capture({.executable = probe.miyu.host_path, .args = {"--version"}}); ver && ver->exit_code == 0) {
            probe.miyu.version = trim_pv(ver->stdout_text);
        }
        probe.miyu.im_installed = is_miyu_im_installed(probe.miyu.host_path);
        if (auto hosts = noema::process::run_capture(
                {.executable = probe.miyu.host_path, .args = {"config", "get", "im.qq.hosts", "--format", "json"}});
            hosts && hosts->exit_code == 0) {
            parse_miyu_hosts(hosts->stdout_text, probe.miyu.im_hosts);
        }
        if (auto ports = noema::process::run_capture(
                {.executable = probe.miyu.host_path, .args = {"config", "get", "im.qq.ports", "--format", "json"}});
            ports && ports->exit_code == 0) {
            parse_miyu_ports(ports->stdout_text, probe.miyu.im_ports);
        }
    }

    auto load_im_status = [&](const std::filesystem::path& path, bool trust_subos_session) {
        std::error_code ec;
        if (!std::filesystem::exists(path, ec)) return;
        std::ifstream ifs(path, std::ios::binary);
        std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
        MiyuImStatusFile st{};
        constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
        if (glz::read<kOpts>(st, content)) return;
        if (st.running.has_value()) {
            probe.miyu.im_running = *st.running;
        } else if (st.pid.has_value() && *st.pid > 0) {
            probe.miyu.im_running = trust_subos_session
                                        ? true
                                        : std::filesystem::exists("/proc/" + std::to_string(*st.pid), ec);
        }
        if (st.napcat.has_value()) {
            probe.miyu.im_peer_connected = st.napcat->connected.value_or(false);
        }
    };
    load_im_status(expand_home_pv("~/.miyu/var/lib/im/status.json"), false);
    std::error_code ec;

    probe.miyu.subos_exists = subos_exists(probe.miyu.subos_name);
    if (probe.miyu.subos_exists && probe.xlings.available) {
        noema::subos::Manager mgr;
        auto subos_running = mgr.is_running(probe.miyu.subos_name);
        bool running_now = subos_running && *subos_running;
        if (!probe.miyu.im_running && running_now) {
            load_im_status(noema::server::miyu_home_for(probe.miyu.subos_name) / "var" / "lib" / "im" / "status.json", true);
        }
        auto subos_exec = [&](std::string_view cmd) {
            if (running_now) {
                auto pub = noema::server::read_miyu_im_publish_specs(probe.miyu.subos_name);
                std::vector<std::string> args = {"subos", "exec", probe.miyu.subos_name};
                for (const auto& p : pub) {
                    args.emplace_back("--publish");
                    args.push_back(p);
                }
                args.emplace_back("--");
                args.emplace_back("sh");
                args.emplace_back("-c");
                args.emplace_back(cmd);
                return noema::process::run_capture(noema::subos::resolve_run_spec({.executable = "xlings", .args = std::move(args)}));
            }
            return noema::process::run_capture(
                noema::subos::resolve_run_spec(noema::subos::wrap_exec_spec(probe.miyu.subos_name, "sh", {"-c", std::string{cmd}})));
        };
        auto chk = subos_exec("test -x \"$HOME/.local/bin/miyu\"");
        probe.miyu.subos_installed = chk && chk->exit_code == 0;
        if (probe.miyu.subos_installed && !probe.miyu.im_installed) {
            auto pl = subos_exec("\"$HOME/.local/bin/miyu\" pkg list");
            if (pl && pl->exit_code == 0) {
                std::string_view out = pl->stdout_text;
                while (!out.empty()) {
                    auto nl = out.find('\n');
                    auto line = nl == std::string_view::npos ? out : out.substr(0, nl);
                    if (line.starts_with("im:") || line.starts_with("im ")) {
                        probe.miyu.im_installed = true;
                        break;
                    }
                    if (nl == std::string_view::npos) break;
                    out.remove_prefix(nl + 1);
                }
            }
        }
    }
    if (probe.xlings.miyu_installed && (probe.miyu.host_path.empty() || is_xlings_miyu_path(probe.miyu.host_path))) {
        probe.miyu.install_source = "xlings";
    } else if (probe.miyu.host_installed) {
        probe.miyu.install_source = "host";
    } else if (probe.miyu.subos_installed) {
        probe.miyu.install_source = "subos";
    }

    // 3. OneBot / DeepSuki backends (multi-instance aware)
    for (const auto& svc : config.services) {
        if (svc.role != "channel" && svc.backend_kind != "onebot_webui") continue;
        noema::model::SetupBackendProbe bp{
            .id = svc.id,
            .service_registered = true,
            .subos_exists = !svc.subos_name.empty() && subos_exists(svc.subos_name),
            .subos_name = svc.subos_name,
            .systemd_unit_exists = !svc.unit.empty() &&
                std::filesystem::exists(expand_home_pv("~/.config/systemd/user/" + svc.unit), ec),
            .has_env_file = !svc.backend_env_file.empty() &&
                std::filesystem::exists(expand_home_pv(svc.backend_env_file), ec),
            .backend_url = svc.backend_url.empty() ? svc.admin_url : svc.backend_url,
        };
        if (bp.systemd_unit_exists) {
            auto act = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "is-active", svc.unit}});
            bp.running = act && act->exit_code == 0 && trim_pv(act->stdout_text) == "active";
        }
        if (!bp.backend_url.empty()) {
            auto scheme = bp.backend_url.find("://");
            auto rest = scheme == std::string::npos ? std::string_view{bp.backend_url} : std::string_view{bp.backend_url}.substr(scheme + 3);
            auto slash = rest.find('/');
            auto auth = slash == std::string_view::npos ? rest : rest.substr(0, slash);
            auto colon = auth.rfind(':');
            std::uint16_t port = 6099;
            if (colon != std::string_view::npos) {
                auto pstr = auth.substr(colon + 1);
                std::uint16_t parsed_port = 0;
                if (auto [ptr, pec] = std::from_chars(pstr.data(), pstr.data() + pstr.size(), parsed_port);
                    pec == std::errc{} && parsed_port > 0) {
                    port = parsed_port;
                }
            }
            bp.webui_reachable = tcp_reachable("127.0.0.1", port);
        }
        probe.backends.push_back(std::move(bp));
    }

    if (!probe.backends.empty()) {
        probe.deepsuki = probe.backends.front();
    } else {
        probe.deepsuki.subos_exists = subos_exists(probe.deepsuki.subos_name);
        probe.deepsuki.systemd_unit_exists =
            std::filesystem::exists(expand_home_pv("~/.config/systemd/user/noema-qq-deepsuki.service"), ec);
        probe.deepsuki.has_env_file =
            std::filesystem::exists(expand_home_pv("~/.local/state/noema/subos/qq-deepsuki/env"), ec);
        probe.deepsuki.backend_url = "http://127.0.0.1:6099";
        if (probe.deepsuki.systemd_unit_exists) {
            auto act = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "is-active", "noema-qq-deepsuki.service"}});
            probe.deepsuki.running = act && act->exit_code == 0 && trim_pv(act->stdout_text) == "active";
        }
        probe.deepsuki.webui_reachable = tcp_reachable("127.0.0.1", 6099);
    }

    // 4. Local CLI/ACP agents
    struct Spec {
        std::string_view id;
        std::string_view label;
        std::string_view cmd;
        std::vector<std::string> args;
    };
    const std::array<Spec, 4> specs{{
        {"dsh", "DSH (ACP)", "dsh", {"--profile", "acp"}},
        {"agy", "Agy (ACP)", "agy", {"acp"}},
        {"claude", "Claude Code", "claude", {}},
        {"codex", "Codex", "codex", {}},
    }};
    for (const auto& s : specs) {
        auto p = find_host_binary(s.cmd);
        probe.cli_agents.push_back(noema::model::SetupCliAgentProbe{
            .id = std::string{s.id},
            .label = std::string{s.label},
            .command = std::string{s.cmd},
            .args = s.args,
            .installed = !p.empty(),
            .path = std::move(p),
        });
    }

    // 5. Overall active mode / readiness
    bool has_miyu_svc = std::ranges::any_of(config.services, [](const auto& s) {
        return s.id == "miyu_im" || s.role == "native_agent";
    });
    if (has_miyu_svc && probe.miyu.im_installed) {
        probe.active_mode = "miyu";
        probe.active_agent = "miyu";
        bool any_backend_running = std::ranges::any_of(probe.backends, [](const auto& b) { return b.running; }) || probe.deepsuki.running;
        probe.ready = probe.miyu.im_running && any_backend_running;
    } else if (!config.default_agent_id.empty()) {
        probe.active_mode = "acp";
        probe.active_agent = config.default_agent_id;
        probe.ready = !config.agents.empty();
    }

    return probe;
}

}  // namespace noema::server::detail

namespace noema::server {

std::vector<std::string> detect_host_ca_mounts(const std::filesystem::path& root) {
    std::vector<std::string> args;
    // Arch/Debian/Ubuntu store extracted bundles under /etc/ca-certificates;
    // Fedora/RHEL/Rocky/Alma use /etc/pki/ca-trust.
    for (std::string_view rel : {"etc/ca-certificates", "etc/pki/ca-trust"}) {
        std::error_code ec;
        if (std::filesystem::is_directory(root / rel, ec)) {
            std::string abs = "/" + std::string{rel};
            args.emplace_back("--mount");
            args.emplace_back(abs + ":" + abs + ":ro");
        }
    }
    return args;
}

std::string format_subos_net_error(std::string_view raw_err) {
    bool is_pasta_perm =
        raw_err.find("netns dir open: Permission denied") != std::string_view::npos ||
        (raw_err.find("pasta") != std::string_view::npos &&
         raw_err.find("Permission denied") != std::string_view::npos);
    if (!is_pasta_perm) {
        return std::string{raw_err};
    }
    return std::string{raw_err} +
           "（检测到 pasta 权限被拒，常见于开启 SELinux Enforcing 的 Fedora/RHEL 系统阻止 pasta_t 打开 "
           "/proc/<pid>/ns；可先切回「本机模式」安装 Miyu，或排查 journalctl -t audit | grep pasta）";
}

}  // namespace noema::server

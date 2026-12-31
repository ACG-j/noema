module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;

namespace noema::server::detail {

std::string trim_pv(std::string_view s);
std::filesystem::path expand_home_pv(std::string_view raw);
std::string find_host_binary(std::string_view name);
bool subos_exists(std::string_view name);
noema::model::SetupSubosPrereqProbe probe_subos_prereq();

std::string sb_json_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

std::optional<std::uint16_t> extract_url_port(std::string_view url) {
    auto scheme = url.find("://");
    auto rest = scheme == std::string_view::npos ? url : url.substr(scheme + 3);
    auto slash = rest.find('/');
    auto auth = slash == std::string_view::npos ? rest : rest.substr(0, slash);
    auto colon = auth.rfind(':');
    if (colon == std::string_view::npos) return std::nullopt;
    std::uint16_t port = 0;
    auto pstr = auth.substr(colon + 1);
    auto [ptr, ec] = std::from_chars(pstr.data(), pstr.data() + pstr.size(), port);
    if (ec == std::errc{} && ptr == pstr.data() + pstr.size() && port > 0) return port;
    return std::nullopt;
}

std::uint16_t pick_free_webui_port(const noema::model::AppConfig& cfg) {
    std::set<std::uint16_t> used{6099};
    for (const auto& s : cfg.services) {
        if (auto p = extract_url_port(s.backend_url)) used.insert(*p);
        if (auto p = extract_url_port(s.admin_url)) used.insert(*p);
    }
    for (std::uint16_t p = 6100; p < 6500; ++p) {
        if (!used.contains(p)) return p;
    }
    return 6100;
}

std::uint16_t pick_free_onebot_port(const noema::model::AppConfig& cfg) {
    std::set<std::uint16_t> used{5700, 5701};
    for (const auto& c : cfg.channels) {
        if (auto p = extract_url_port(c.endpoint)) used.insert(*p);
    }
    for (std::uint16_t p = 5702; p < 5900; ++p) {
        if (!used.contains(p)) return p;
    }
    return 5702;
}

namespace {

std::string subos_slug(std::string_view id) {
    std::string out{"noema-"};
    for (char c : id) {
        out.push_back(c == '_' ? '-' : static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return out;
}

std::string random_hex(std::size_t bytes) {
    std::random_device rd;
    std::mt19937_64 rng{rd()};
    static constexpr std::string_view kHex = "0123456789abcdef";
    std::string out;
    out.reserve(bytes * 2);
    for (std::size_t i = 0; i < bytes; ++i) {
        auto v = static_cast<unsigned>(rng() & 0xffu);
        out.push_back(kHex[(v >> 4) & 0xfu]);
        out.push_back(kHex[v & 0xfu]);
    }
    return out;
}

std::expected<void, std::string> write_systemd_unit(
    const std::string& unit_name,
    const std::string& subos_name,
    const std::filesystem::path& instance_dir,
    std::uint16_t webui_port,
    std::uint16_t qsign_port,
    std::uint16_t publish_onebot_port) {
    auto xlings = noema::subos::resolve_xlings_bin("xlings");
    if (xlings.find('/') == std::string::npos) {
        if (auto abs = find_host_binary(xlings); !abs.empty()) xlings = std::move(abs);
    }
    auto unit_path = expand_home_pv("~/.config/systemd/user/" + unit_name);
    std::string publish_ob;
    if (publish_onebot_port > 0) {
        publish_ob = " \\\n  --publish 127.0.0.1/" + std::to_string(publish_onebot_port) + ":5700";
    }
    std::string text =
        "[Unit]\n"
        "Description=DeepSukiQQNT instance (" + subos_name + ")\n"
        "After=network-online.target\n"
        "Wants=network-online.target\n\n"
        "[Service]\n"
        "Type=simple\n"
        "ExecStart=" + xlings + " subos exec " + subos_name + " \\\n"
        "  --publish 127.0.0.1/" + std::to_string(webui_port) + ":6099" + publish_ob + " \\\n"
        "  --mount " + (instance_dir / "webui" / "data").string() + ":/opt/deepsuki/webui/data:rw \\\n"
        "  -- bash /opt/deepsuki/run/stack.sh --mode live --qsign-port " + std::to_string(qsign_port) +
        " --webui-port 6099 --webui-data /opt/deepsuki/webui/data\n"
        "ExecStop=" + xlings + " subos stop " + subos_name + "\n"
        "KillMode=control-group\n"
        "Restart=on-failure\n"
        "RestartSec=5s\n"
        "TimeoutStopSec=20s\n\n"
        "[Install]\n"
        "WantedBy=default.target\n";
    if (auto res = noema::model::write_file_atomic(unit_path, text); !res) return res;
    auto reload = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "daemon-reload"}});
    if (!reload || reload->exit_code != 0) {
        return std::unexpected("systemctl --user daemon-reload failed");
    }
    return {};
}

}  // namespace

std::expected<void, std::string> ensure_unit_publishes_onebot(
    const std::string& unit_name,
    std::uint16_t onebot_port) {
    auto unit_path = expand_home_pv("~/.config/systemd/user/" + unit_name);
    std::ifstream ifs(unit_path, std::ios::binary);
    if (!ifs) return {};
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    std::string desired = "127.0.0.1/" + std::to_string(onebot_port) + ":5700";
    if (content.find(desired) != std::string::npos) return {};
    auto pos = content.find(":5700");
    if (pos != std::string::npos) {
        auto pub = content.rfind("--publish ", pos);
        if (pub != std::string::npos) {
            auto end = content.find_first_of(" \\\n", pub + 10);
            content.replace(pub + 10, (end == std::string::npos ? content.size() : end) - (pub + 10), desired);
        }
    } else {
        auto sep = content.find(" \\\n  --mount ");
        if (sep == std::string::npos) return {};
        content.insert(sep, " \\\n  --publish " + desired);
    }
    if (auto w = noema::model::write_file_atomic(unit_path, content); !w) return w;
    auto reload = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "daemon-reload"}});
    if (!reload || reload->exit_code != 0) return std::unexpected("systemctl --user daemon-reload failed");
    return {};
}

std::expected<noema::model::ManagedServiceConfig, std::string> provision_deepsuki_instance(
    const noema::model::CreateServiceRequest& req,
    const noema::model::AppConfig& cfg) {
    auto template_dir = expand_home_pv("~/.local/state/noema/subos/qq-deepsuki");
    std::error_code ec;
    if (!std::filesystem::exists(template_dir / "bin" / "qqnt_onebot", ec)) {
        return std::unexpected("template DeepSuki binaries not found at ~/.local/state/noema/subos/qq-deepsuki");
    }
    auto xlings = noema::subos::resolve_xlings_bin("xlings");
    if (!noema::process::find_executable(xlings).has_value()) {
        return std::unexpected("xlings not found");
    }
    if (auto pre = probe_subos_prereq(); !pre.ready) {
        return std::unexpected("SubOS 运行环境不完整：" + pre.missing_hint);
    }

    std::string subos_name = req.subos_name.empty() ? subos_slug(req.id) : req.subos_name;
    std::string unit_name = req.unit.empty() ? (subos_name + ".service") : req.unit;
    std::uint16_t webui_port = req.webui_port > 0 ? req.webui_port : pick_free_webui_port(cfg);
    std::uint16_t qsign_port = req.qsign_port > 0 ? req.qsign_port : 18080;
    std::uint16_t onebot_port = req.onebot_port > 0 ? req.onebot_port : pick_free_onebot_port(cfg);
    auto inst_dir = expand_home_pv("~/.local/state/noema/subos/" + req.id);

    std::filesystem::create_directories(inst_dir / "qqnt" / "data", ec);
    std::filesystem::create_directories(inst_dir / "webui" / "data", ec);
    std::filesystem::create_directories(inst_dir / "qsign" / "data", ec);
    std::filesystem::create_directories(inst_dir / "qsign" / "logs", ec);
    std::filesystem::create_directories(inst_dir / "logs", ec);
    std::filesystem::create_directories(inst_dir / "run", ec);
    std::filesystem::permissions(inst_dir, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);

    auto cp_qsign = noema::process::run_capture({
        .executable = "sh",
        .args = {"-c", "cp -a --reflink=auto \"$1/.\" \"$2/\" && rm -rf \"$2/data\"/* \"$2/logs\"/*",
                 "_", (template_dir / "qsign").string(), (inst_dir / "qsign").string()},
    });
    if (!cp_qsign || cp_qsign->exit_code != 0) {
        return std::unexpected("failed to clone qsign runtime for new instance");
    }
    std::filesystem::copy_file(
        template_dir / "run" / "stack.sh", inst_dir / "run" / "stack.sh",
        std::filesystem::copy_options::overwrite_existing, ec);
    std::filesystem::permissions(
        inst_dir / "run" / "stack.sh",
        std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);

    std::string ob_token = random_hex(24);
    std::string qsign_token = random_hex(16);
    std::string env_content =
        "DEEPSUKI_QSIGN_API_TOKEN=" + qsign_token + "\n"
        "DEEPSUKI_QSIGN_MANAGEMENT_TOKEN=" + random_hex(16) + "\n"
        "DEEPSUKI_QQNT_MANAGEMENT_TOKEN=" + random_hex(16) + "\n"
        "DEEPSUKI_WEBUI_PASSWORD=" + random_hex(16) + "\n"
        "DEEPSUKI_ONEBOT_TOKEN=" + ob_token + "\n"
        "QQNT_BIND=127.0.0.1\n"
        "WEBUI_BIND=127.0.0.1\n";
    auto env_path = inst_dir / "env";
    if (auto res = noema::model::write_file_atomic(env_path, env_content); !res) return std::unexpected(res.error());
    std::filesystem::permissions(
        env_path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
        std::filesystem::perm_options::replace, ec);

    std::string guid = random_hex(16);
    auto cfg_path = inst_dir / "qqnt" / "data" / "config.json";
    std::string rws_block;
    if (req.bind_mode == "native") {
        std::uint16_t rport = req.bind_port > 0 ? req.bind_port : 8301;
        rws_block = ",\n      {\n        \"access_token\": \"" + ob_token +
                    "\",\n        \"enabled\": true,\n        \"name\": \"" +
                    sb_json_escape(req.bind_target.empty() ? "native" : req.bind_target) +
                    "\",\n        \"post_format\": \"array\",\n        \"type\": \"reverse_ws\",\n        \"url\": \"ws://127.0.0.1:" +
                    std::to_string(rport) + "/ws\"\n      }";
    }
    std::string qq_cfg =
        "{\n  \"onebot\": {\n    \"endpoints\": [\n      {\n        \"access_token\": \"" + ob_token +
        "\",\n        \"enable_heartbeats\": true,\n        \"heartbeat_ms\": 30000,\n        \"host\": \"0.0.0.0\",\n        \"name\": \"main\",\n        \"port\": 5700,\n        \"post_format\": \"array\",\n        \"report_self_message\": false,\n        \"type\": \"http_ws\"\n      }" +
        rws_block + "\n    ]\n  },\n"
        "  \"qq\": {\n    \"auto_login\": true,\n    \"device_name\": \"DeepSuki-" + sb_json_escape(req.id) +
        "\",\n    \"guid\": \"" + guid + "\",\n    \"heartbeat_seconds\": 270,\n    \"msf_host\": \"msfwifi.3g.qq.com\",\n    \"msf_port\": 8080,\n    \"platform\": \"linux-latest\",\n    \"proxy\": \"\",\n    \"qr_lifetime_seconds\": 120,\n    \"qr_poll_interval_seconds\": 2,\n    \"sign_api_key\": \"" + qsign_token +
        "\",\n    \"sign_url\": \"http://127.0.0.1:" + std::to_string(qsign_port) + "/sign\",\n    \"suki_command\": false\n  }\n}\n";
    if (auto res = noema::model::write_file_atomic(cfg_path, qq_cfg); !res) return std::unexpected(res.error());

    if (!subos_exists(subos_name)) {
        auto cr = noema::process::run_capture({.executable = xlings, .args = {"subos", "new", subos_name, "--sandbox", "private"}});
        if (!cr || cr->exit_code != 0) {
            return std::unexpected("failed to create SubOS " + subos_name + ": " +
                                   (cr ? trim_pv(cr->stderr_text.empty() ? cr->stdout_text : cr->stderr_text) : cr.error()));
        }
    }
    auto cf = noema::process::run_capture({
        .executable = xlings,
        .args = {"subos", "config", subos_name,
                 "--net", "nat", "--allow", "host-loopback", "--fetch", "deny", "--no-degrade",
                 "--mount", (template_dir / "bin").string() + ":/opt/deepsuki/bin:ro",
                 "--mount", (template_dir / "webui" / "app").string() + ":/opt/deepsuki/webui/app:ro",
                 "--mount", (template_dir / "webui" / ".venv").string() + ":/opt/deepsuki/webui/.venv:ro",
                 "--mount", (inst_dir / "qsign").string() + ":/opt/deepsuki/qsign:rw",
                 "--mount", (inst_dir / "qqnt").string() + ":/opt/deepsuki/qqnt:rw",
                 "--mount", (inst_dir / "logs").string() + ":/opt/deepsuki/logs:rw",
                 "--mount", (inst_dir / "run").string() + ":/opt/deepsuki/run:ro",
                 "--mount", env_path.string() + ":/opt/deepsuki/env:ro"},
    });
    if (!cf || cf->exit_code != 0) {
        return std::unexpected("failed to configure SubOS " + subos_name);
    }

    std::uint16_t publish_ob = (req.bind_mode == "channel") ? onebot_port : 0;
    if (auto u = write_systemd_unit(unit_name, subos_name, inst_dir, webui_port, qsign_port, publish_ob); !u) {
        return std::unexpected(u.error());
    }

    std::string url = "http://127.0.0.1:" + std::to_string(webui_port);
    return noema::model::ManagedServiceConfig{
        .id = req.id,
        .label = req.label.empty() ? req.id : req.label,
        .role = "channel",
        .kind = "systemd_user",
        .deploy_mode = "subos",
        .unit = unit_name,
        .subos_name = subos_name,
        .admin_url = url,
        .backend_kind = "onebot_webui",
        .backend_url = url,
        .backend_env_file = "~/.local/state/noema/subos/" + req.id + "/env",
        .backend_config_file = "~/.local/state/noema/subos/" + req.id + "/qqnt/data/config.json",
        .note = "OneBot 协议端实例（SubOS 隔离）",
    };
}

}  // namespace noema::server::detail

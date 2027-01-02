module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

std::filesystem::path expand_home_pv(std::string_view raw);
std::string trim_pv(std::string_view s);
std::string find_host_binary(std::string_view name);
bool subos_exists(std::string_view name);
noema::model::SetupSubosPrereqProbe probe_subos_prereq();
std::string sb_json_escape(std::string_view text);

struct StandaloneBootstrapResult {
    bool ok{false};
    bool unit_created{false};
    bool used_subos{false};
    bool systemd_available{false};
    std::string config_path{};
    std::string env_path{};
    std::string detail{};
};

namespace {

std::string random_hex_wire(std::size_t bytes) {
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

std::string read_text_file(const std::filesystem::path& path) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

std::string unquote_toml_str(std::string_view raw) {
    auto s = trim_pv(raw);
    if (s.size() >= 2 && s.front() == '"' && s.back() == '"') {
        s = s.substr(1, s.size() - 2);
    } else if (s.size() >= 2 && s.front() == '\'' && s.back() == '\'') {
        s = s.substr(1, s.size() - 2);
    }
    return s;
}

std::string escape_toml_str(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (char c : raw) {
        if (c == '\\' || c == '"') out.push_back('\\');
        out.push_back(c);
    }
    return out;
}

std::vector<std::uint16_t> parse_toml_ports(std::string_view rhs) {
    std::vector<std::uint16_t> out;
    auto l = rhs.find('[');
    auto r = rhs.rfind(']');
    if (l == std::string_view::npos || r == std::string_view::npos || r <= l) return out;
    auto body = rhs.substr(l + 1, r - l - 1);
    while (!body.empty()) {
        auto comma = body.find(',');
        auto part = trim_pv(comma == std::string_view::npos ? body : body.substr(0, comma));
        std::uint16_t val = 0;
        auto [ptr, ec] = std::from_chars(part.data(), part.data() + part.size(), val);
        if (ec == std::errc{} && ptr == part.data() + part.size() && val > 0) out.push_back(val);
        if (comma == std::string_view::npos) break;
        body.remove_prefix(comma + 1);
    }
    return out;
}

struct TomlTokenRef {
    bool is_secret{false};
    std::string value{};
};

std::vector<TomlTokenRef> parse_toml_tokens(std::string_view rhs) {
    std::vector<TomlTokenRef> out;
    auto l = rhs.find('[');
    auto r = rhs.rfind(']');
    if (l == std::string_view::npos || r == std::string_view::npos || r <= l) return out;
    std::string_view body = rhs.substr(l + 1, r - l - 1);
    std::size_t pos = 0;
    while (pos < body.size()) {
        while (pos < body.size() && (body[pos] == ' ' || body[pos] == '\t' || body[pos] == ',' || body[pos] == '\r' || body[pos] == '\n')) {
            ++pos;
        }
        if (pos >= body.size()) break;
        if (body[pos] == '{') {
            auto end = body.find('}', pos + 1);
            if (end == std::string_view::npos) break;
            auto inner = body.substr(pos + 1, end - pos - 1);
            auto eq = inner.find('=');
            if (eq != std::string_view::npos && trim_pv(inner.substr(0, eq)) == "secret") {
                out.push_back({.is_secret = true, .value = unquote_toml_str(inner.substr(eq + 1))});
            }
            pos = end + 1;
        } else {
            auto comma = body.find(',', pos);
            auto part = body.substr(pos, comma == std::string_view::npos ? body.size() - pos : comma - pos);
            out.push_back({.is_secret = false, .value = unquote_toml_str(part)});
            if (comma == std::string_view::npos) break;
            pos = comma + 1;
        }
    }
    return out;
}

std::string lookup_secret_toml(const std::filesystem::path& secrets_path, std::string_view key) {
    auto raw = read_text_file(secrets_path);
    std::size_t pos = 0;
    while (pos < raw.size()) {
        auto nl = raw.find('\n', pos);
        auto line = std::string_view{raw}.substr(pos, nl == std::string::npos ? raw.size() - pos : nl - pos);
        pos = nl == std::string::npos ? raw.size() : nl + 1;
        auto trimmed = trim_pv(line);
        if (trimmed.empty() || trimmed.front() == '#') continue;
        auto eq = trimmed.find('=');
        if (eq == std::string::npos) continue;
        if (trim_pv(std::string_view{trimmed}.substr(0, eq)) == key) {
            return unquote_toml_str(std::string_view{trimmed}.substr(eq + 1));
        }
    }
    return {};
}

std::pair<std::size_t, std::size_t> find_section_bounds(std::string_view toml, std::string_view header) {
    std::size_t pos = 0;
    std::size_t start = std::string_view::npos;
    while (pos < toml.size()) {
        auto nl = toml.find('\n', pos);
        auto line_end = nl == std::string_view::npos ? toml.size() : nl;
        auto trimmed = trim_pv(toml.substr(pos, line_end - pos));
        if (!trimmed.empty() && trimmed.front() == '[' && trimmed.back() == ']') {
            if (start != std::string_view::npos) return {start, pos};
            if (trimmed == header) start = pos;
        }
        pos = nl == std::string_view::npos ? toml.size() : nl + 1;
    }
    return {start, toml.size()};
}

std::string resolve_deepsuki_cmd() {
    auto found = find_host_binary("deepsuki-qqnt");
    if (!found.empty()) return found;
    auto cand = noema::model::xlings_home_dir() / "subos" / "default" / "bin" / "deepsuki-qqnt";
    std::error_code ec;
    if (std::filesystem::exists(cand, ec)) return cand.string();
    return {};
}

bool has_systemd_user() {
    if (find_host_binary("systemctl").empty()) return false;
    auto res = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "show-environment"}});
    return res && res->exit_code == 0;
}

}  // namespace

std::string read_miyu_qq_token(const std::filesystem::path& miyu_home, std::uint16_t port) {
    auto cfg_text = read_text_file(miyu_home / "etc" / "config.toml");
    if (cfg_text.empty()) return {};
    auto [start, end] = find_section_bounds(cfg_text, "[im.qq]");
    if (start == std::string_view::npos) return {};
    auto sec = std::string_view{cfg_text}.substr(start, end - start);

    std::vector<std::uint16_t> ports;
    std::vector<TomlTokenRef> tokens;
    std::size_t pos = 0;
    while (pos < sec.size()) {
        auto nl = sec.find('\n', pos);
        auto line = trim_pv(sec.substr(pos, nl == std::string_view::npos ? sec.size() - pos : nl - pos));
        pos = nl == std::string_view::npos ? sec.size() : nl + 1;
        if (line.empty() || line.front() == '#' || line.front() == '[') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        auto k = trim_pv(std::string_view{line}.substr(0, eq));
        auto v = std::string_view{line}.substr(eq + 1);
        if (k == "ports") ports = parse_toml_ports(v);
        else if (k == "tokens") tokens = parse_toml_tokens(v);
    }
    if (tokens.empty()) return {};
    std::size_t idx = 0;
    for (std::size_t i = 0; i < ports.size(); ++i) {
        if (ports[i] == port) { idx = i; break; }
    }
    if (idx >= tokens.size()) idx = 0;
    if (!tokens[idx].is_secret) return tokens[idx].value;
    return lookup_secret_toml(miyu_home / "etc" / "private" / "secrets.toml", tokens[idx].value);
}

std::expected<std::string, std::string> ensure_miyu_qq_token(
    const std::filesystem::path& miyu_home,
    std::uint16_t port,
    std::string_view preferred_token) {
    if (auto existing = read_miyu_qq_token(miyu_home, port); !existing.empty()) {
        return existing;
    }
    auto cfg_path = miyu_home / "etc" / "config.toml";
    std::error_code cfg_ec;
    if (!std::filesystem::exists(cfg_path, cfg_ec)) {
        return std::unexpected("miyu config.toml not initialized yet: " + cfg_path.string());
    }
    std::string token = preferred_token.empty() ? random_hex_wire(20) : std::string{preferred_token};
    std::string sec_key = "im-qq-token-" + std::to_string(port) + "-" + random_hex_wire(4);
    auto secrets_path = miyu_home / "etc" / "private" / "secrets.toml";
    auto secrets_raw = read_text_file(secrets_path);
    if (!secrets_raw.empty() && secrets_raw.back() != '\n') secrets_raw.push_back('\n');
    secrets_raw += sec_key + " = \"" + escape_toml_str(token) + "\"\n";
    if (auto ws = noema::model::write_file_atomic(secrets_path, secrets_raw); !ws) {
        return std::unexpected("failed to write miyu secrets.toml: " + ws.error());
    }
    std::error_code ec;
    std::filesystem::permissions(
        secrets_path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
        std::filesystem::perm_options::replace, ec);

    auto cfg_raw = read_text_file(cfg_path);
    std::string token_line = "tokens = [{ secret = \"" + sec_key + "\" }]";
    auto [start, end] = find_section_bounds(cfg_raw, "[im.qq]");
    if (start == std::string_view::npos) {
        if (!cfg_raw.empty() && cfg_raw.back() != '\n') cfg_raw.push_back('\n');
        if (!cfg_raw.empty()) cfg_raw.push_back('\n');
        cfg_raw += "[im.qq]\nhosts = [\"127.0.0.1\"]\nports = [" + std::to_string(port) + "]\n" + token_line + "\n";
    } else {
        auto sec = std::string_view{cfg_raw}.substr(start, end - start);
        bool replaced = false;
        std::string next_sec;
        std::size_t pos = 0;
        while (pos < sec.size()) {
            auto nl = sec.find('\n', pos);
            auto raw_line = sec.substr(pos, nl == std::string_view::npos ? sec.size() - pos : nl - pos);
            auto trimmed = trim_pv(raw_line);
            auto eq = trimmed.find('=');
            if (eq != std::string::npos && trim_pv(std::string_view{trimmed}.substr(0, eq)) == "tokens") {
                next_sec += token_line;
                replaced = true;
            } else {
                next_sec.append(raw_line);
            }
            if (nl != std::string_view::npos) next_sec.push_back('\n');
            pos = nl == std::string_view::npos ? sec.size() : nl + 1;
        }
        if (!replaced) {
            if (!next_sec.empty() && next_sec.back() != '\n') next_sec.push_back('\n');
            next_sec += token_line + "\n";
        }
        cfg_raw = cfg_raw.substr(0, start) + next_sec + cfg_raw.substr(end);
    }
    if (auto wc = noema::model::write_file_atomic(cfg_path, cfg_raw); !wc) {
        return std::unexpected("failed to update miyu config.toml: " + wc.error());
    }
    return token;
}

std::filesystem::path miyu_home_for(std::string_view subos_name) {
    return noema::server::miyu_home_for(subos_name);
}

std::vector<std::string> read_miyu_im_publish_specs(
    std::string_view subos_name,
    std::string_view admin_url,
    std::uint16_t fallback_ws_port) {
    return noema::server::read_miyu_im_publish_specs(subos_name, admin_url, fallback_ws_port);
}

noema::process::RunSpec subos_exec_published_spec(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args) {
    std::vector<std::string> args = {"subos", "exec", std::string{subos_name}};
    for (const auto& pub : publish_specs) {
        args.emplace_back("--publish");
        args.push_back(pub);
    }
    args.emplace_back("--");
    args.emplace_back(inner_command);
    for (const auto& item : inner_args) {
        args.push_back(item);
    }
    return noema::subos::resolve_run_spec({.executable = "xlings", .args = std::move(args)});
}

std::expected<void, std::string> ensure_subos_session_running(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs) {
    if (subos_name.empty()) return {};
    noema::subos::Manager mgr;
    if (auto running = mgr.is_running(subos_name); running && *running) {
        return {};
    }
    std::vector<std::string> args = {"subos", "start", std::string{subos_name}};
    for (const auto& pub : publish_specs) {
        args.emplace_back("--publish");
        args.push_back(pub);
    }
    auto res = noema::process::run_capture(noema::subos::resolve_run_spec({
        .executable = "xlings",
        .args = std::move(args),
    }));
    if (!res) {
        return std::unexpected(noema::server::format_subos_net_error(res.error()));
    }
    if (res->exit_code != 0) {
        auto err = trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text);
        return std::unexpected(noema::server::format_subos_net_error(err));
    }
    return {};
}

struct MiyuImPidOnly {
    std::optional<std::int64_t> pid{};
};

bool is_miyu_im_process_alive(
    std::string_view subos_name,
    const std::filesystem::path& status_json_path,
    const std::vector<std::string>& publish_specs) {
    auto raw = read_text_file(status_json_path);
    if (raw.empty()) return false;
    MiyuImPidOnly parsed{};
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (glz::read<kOpts>(parsed, raw) || !parsed.pid.has_value() || *parsed.pid <= 0) {
        return false;
    }
    if (subos_name.empty()) {
        std::error_code ec;
        return std::filesystem::exists("/proc/" + std::to_string(*parsed.pid), ec);
    }
    noema::subos::Manager mgr;
    if (auto sr = mgr.is_running(subos_name); !sr || !*sr) {
        return false;
    }
    auto chk = noema::process::run_capture(subos_exec_published_spec(
        subos_name, publish_specs, "sh", {"-c", "kill -0 " + std::to_string(*parsed.pid)}));
    return chk && chk->exit_code == 0;
}

std::expected<bool, std::string> start_and_verify_miyu_im(
    std::string_view subos_name,
    const std::string& run_miyu,
    std::uint16_t ws_port) {
    auto mh = noema::server::miyu_home_for(subos_name);
    auto status_path = mh / "var" / "lib" / "im" / "status.json";
    auto pub = subos_name.empty()
                   ? std::vector<std::string>{}
                   : noema::server::read_miyu_im_publish_specs(subos_name, "http://127.0.0.1:8302", ws_port);
    if (!subos_name.empty()) {
        if (auto started = ensure_subos_session_running(subos_name, pub); !started) {
            return std::unexpected("启动 SubOS 会话失败: " + started.error());
        }
    }
    auto run_im = [&](const std::string& subcmd) {
        if (subos_name.empty()) {
            return noema::process::run_capture({.executable = run_miyu, .args = {"im", subcmd}});
        }
        return noema::process::run_capture(subos_exec_published_spec(
            subos_name, pub, "sh", {"-c", "\"$HOME/.local/bin/miyu\" im " + subcmd}));
    };
    if (is_miyu_im_process_alive(subos_name, status_path, pub)) {
        return false;
    }
    auto sr = run_im("start");
    if (!sr || sr->exit_code != 0) {
        std::string err = !sr ? sr.error() : trim_pv(sr->stderr_text.empty() ? sr->stdout_text : sr->stderr_text);
        return std::unexpected(noema::server::format_subos_net_error(err));
    }
    for (int i = 0; i < 16; ++i) {
        if (is_miyu_im_process_alive(subos_name, status_path, pub)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds{500});
    }
    auto st = run_im("status");
    std::string detail = st ? trim_pv(st->stdout_text.empty() ? st->stderr_text : st->stdout_text) : st.error();
    return std::unexpected("miyu-im 尚未就绪: " + detail);
}

StandaloneBootstrapResult bootstrap_deepsuki_standalone(
    const std::string& id,
    const std::string& subos_name,
    const std::string& unit_name,
    const std::filesystem::path& inst_dir,
    std::uint16_t onebot_port,
    std::uint16_t reverse_ws_port,
    std::string_view bind_mode,
    std::string_view ob_token) {
    StandaloneBootstrapResult out{};
    auto ds_bin = resolve_deepsuki_cmd();
    if (ds_bin.empty()) {
        out.detail = "未找到 deepsuki-qqnt 可执行文件";
        return out;
    }

    std::error_code ec;
    auto data_dir = inst_dir / "qqnt" / "data";
    std::filesystem::create_directories(data_dir, ec);
    std::filesystem::create_directories(inst_dir / "logs", ec);
    std::filesystem::permissions(inst_dir, std::filesystem::perms::owner_all, std::filesystem::perm_options::replace, ec);

    std::string tok = ob_token.empty() ? random_hex_wire(20) : std::string{ob_token};
    auto env_path = inst_dir / "env";
    if (!std::filesystem::exists(env_path, ec)) {
        std::string env_content =
            "DEEPSUKI_ONEBOT_TOKEN=" + tok + "\n"
            "DEEPSUKI_QQNT_MANAGEMENT_TOKEN=" + random_hex_wire(16) + "\n"
            "DEEPSUKI_WEBUI_PASSWORD=" + random_hex_wire(16) + "\n"
            "QQNT_BIND=0.0.0.0\n"
            "WEBUI_BIND=0.0.0.0\n";
        if (auto res = noema::model::write_file_atomic(env_path, env_content); !res) {
            out.detail = "写入 env 失败: " + res.error();
            return out;
        }
        std::filesystem::permissions(
            env_path, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write,
            std::filesystem::perm_options::replace, ec);
    }

    auto cfg_path = data_dir / "config.json";
    if (!std::filesystem::exists(cfg_path, ec)) {
        std::string rws_block;
        if (bind_mode == "native" && reverse_ws_port > 0) {
            rws_block = ",\n      {\n        \"access_token\": \"" + sb_json_escape(tok) +
                        "\",\n        \"enabled\": true,\n        \"name\": \"miyu\",\n        \"post_format\": \"array\",\n        \"type\": \"reverse_ws\",\n        \"url\": \"ws://127.0.0.1:" +
                        std::to_string(reverse_ws_port) + "/ws\"\n      }";
        }
        std::string qq_cfg =
            "{\n  \"onebot\": {\n    \"endpoints\": [\n      {\n        \"access_token\": \"" + sb_json_escape(tok) +
            "\",\n        \"enable_heartbeats\": true,\n        \"heartbeat_ms\": 30000,\n        \"host\": \"127.0.0.1\",\n        \"name\": \"main\",\n        \"port\": " +
            std::to_string(onebot_port > 0 ? onebot_port : 5700) +
            ",\n        \"post_format\": \"array\",\n        \"report_self_message\": false,\n        \"type\": \"http_ws\"\n      }" +
            rws_block + "\n    ]\n  },\n"
            "  \"qq\": {\n    \"auto_login\": true,\n    \"device_name\": \"DeepSuki-" + sb_json_escape(id) +
            "\",\n    \"guid\": \"" + random_hex_wire(16) +
            "\",\n    \"heartbeat_seconds\": 270,\n    \"msf_host\": \"msfwifi.3g.qq.com\",\n    \"msf_port\": 8080,\n    \"platform\": \"linux-latest\",\n    \"proxy\": \"\",\n    \"qr_lifetime_seconds\": 120,\n    \"qr_poll_interval_seconds\": 2,\n    \"suki_command\": false\n  }\n}\n";
        if (auto res = noema::model::write_file_atomic(cfg_path, qq_cfg); !res) {
            out.detail = "写入 config.json 失败: " + res.error();
            return out;
        }
    }

    out.config_path = cfg_path.string();
    out.env_path = env_path.string();
    out.systemd_available = has_systemd_user();

    auto unit_path = expand_home_pv("~/.config/systemd/user/" + unit_name);
    if (out.systemd_available && !std::filesystem::exists(unit_path, ec)) {
        std::string exec_start = ds_bin + " --config " + cfg_path.string() +
                                 " --qr-file " + (data_dir / "qrcode.png").string();
        std::string text =
            "[Unit]\nDescription=DeepSukiQQNT (" + id + ")\nAfter=network-online.target\nWants=network-online.target\n\n"
            "[Service]\nType=simple\nEnvironmentFile=" + env_path.string() + "\n"
            "WorkingDirectory=" + data_dir.string() + "\n"
            "ExecStart=" + exec_start + "\n"
            "Restart=on-failure\nRestartSec=5s\n\n[Install]\nWantedBy=default.target\n";
        if (auto w = noema::model::write_file_atomic(unit_path, text); !w) {
            out.detail = "写入 systemd 单元失败: " + w.error();
            return out;
        }
        (void)noema::process::run_capture({.executable = "systemctl", .args = {"--user", "daemon-reload"}});
        out.unit_created = true;
    }

    out.ok = true;
    out.detail = out.unit_created
        ? ("已生成 standalone DeepSuki 实例（二维码保存至 " + (data_dir / "qrcode.png").string() + "）")
        : "已准备 standalone DeepSuki 配置与目录";
    return out;
}

}  // namespace noema::server::detail

namespace noema::server {

std::filesystem::path miyu_home_for(std::string_view subos_name) {
    if (subos_name.empty()) return detail::expand_home_pv("~/.miyu");
    // xlings private sandboxes use neutral HOME=/home/user.
    auto base = noema::model::xlings_home_dir() / "subos" / subos_name / "home";
    std::error_code ec;
    if (std::filesystem::is_directory(base / "user", ec) || !std::filesystem::is_directory(base / ".miyu", ec)) {
        return base / "user" / ".miyu";
    }
    return base / ".miyu";
}

bool is_miyu_im_status_starting(std::string_view status_text) {
    return status_text.find("is starting") != std::string_view::npos ||
           status_text.find("正在启动") != std::string_view::npos ||
           status_text.find("not running") != std::string_view::npos ||
           status_text.find("未运行") != std::string_view::npos ||
           status_text.find("stopped") != std::string_view::npos ||
           status_text.find("已停止") != std::string_view::npos;
}

std::vector<std::string> read_miyu_im_publish_specs(
    std::string_view subos_name,
    std::string_view admin_url,
    std::uint16_t fallback_ws_port) {
    std::vector<std::uint16_t> ports;
    auto push_port = [&](std::uint16_t p) {
        if (p == 0) return;
        if (!std::ranges::contains(ports, p)) ports.push_back(p);
    };
    auto cfg_raw = detail::read_text_file(miyu_home_for(subos_name) / "etc" / "config.toml");
    auto [start, end] = detail::find_section_bounds(cfg_raw, "[im.qq]");
    if (start != std::string_view::npos) {
        auto sec = std::string_view{cfg_raw}.substr(start, end - start);
        std::size_t pos = 0;
        while (pos < sec.size()) {
            auto nl = sec.find('\n', pos);
            auto line = detail::trim_pv(sec.substr(pos, nl == std::string_view::npos ? sec.size() - pos : nl - pos));
            pos = nl == std::string_view::npos ? sec.size() : nl + 1;
            if (line.empty() || line.front() == '#') continue;
            auto eq = line.find('=');
            if (eq == std::string::npos) continue;
            if (detail::trim_pv(std::string_view{line}.substr(0, eq)) == "ports") {
                for (auto p : detail::parse_toml_ports(std::string_view{line}.substr(eq + 1))) {
                    push_port(p);
                }
            }
        }
    }
    if (ports.empty()) push_port(fallback_ws_port > 0 ? fallback_ws_port : 8301);

    std::uint16_t web_port = 8302;
    if (!admin_url.empty()) {
        auto colon = admin_url.rfind(':');
        if (colon != std::string_view::npos && colon + 1 < admin_url.size()) {
            auto tail = admin_url.substr(colon + 1);
            auto slash = tail.find('/');
            if (slash != std::string_view::npos) tail = tail.substr(0, slash);
            std::uint16_t parsed = 0;
            auto [ptr, ec] = std::from_chars(tail.data(), tail.data() + tail.size(), parsed);
            if (ec == std::errc{} && ptr == tail.data() + tail.size() && parsed > 0) {
                web_port = parsed;
            }
        }
    }
    push_port(web_port);

    std::vector<std::string> out;
    out.reserve(ports.size());
    for (auto p : ports) {
        auto ps = std::to_string(p);
        out.push_back("127.0.0.1/" + ps + ":" + ps);
    }
    return out;
}

}  // namespace noema::server

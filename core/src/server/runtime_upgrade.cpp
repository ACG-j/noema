module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

std::string trim_pv(std::string_view s);
std::filesystem::path expand_home_pv(std::string_view raw);
std::string find_host_binary(std::string_view name);

struct SubosMountEntry {
    std::optional<std::string> dst{};
    std::optional<std::string> src{};
    std::optional<std::string> mode{};
};

struct SubosConfigDoc {
    std::optional<std::vector<SubosMountEntry>> mounts{};
};

struct GhReleaseTag {
    std::optional<std::string> tag_name{};
};

namespace {

struct TempDirGuard {
    std::filesystem::path path{};
    ~TempDirGuard() {
        if (!path.empty()) {
            std::error_code ec;
            std::filesystem::remove_all(path, ec);
        }
    }
};

std::string json_esc_ru(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        if (c == '"') out.append("\\\"");
        else if (c == '\\') out.append("\\\\");
        else if (c == '\n') out.append("\\n");
        else if (c == '\r') out.append("\\r");
        else if (c == '\t') out.append("\\t");
        else out.push_back(c);
    }
    return out;
}

HttpResponseData ru_json(unsigned int status, std::string body) {
    return {.status = status, .content_type = "application/json; charset=utf-8", .body = std::move(body)};
}

HttpResponseData ru_error(unsigned int status, std::string_view code, std::string_view message = {}) {
    std::string body = R"({"error":")" + json_esc_ru(code) + "\"";
    if (!message.empty()) body += R"(,"message":")" + json_esc_ru(message) + "\"";
    return ru_json(status, body + "}");
}

std::string strip_v(std::string_view raw) {
    auto s = trim_pv(raw);
    if (!s.empty() && (s.front() == 'v' || s.front() == 'V')) s.erase(s.begin());
    return s;
}

bool is_safe_version(std::string_view v) {
    if (v.empty() || v.size() > 64) return false;
    return std::ranges::all_of(v, [](unsigned char c) {
        return std::isalnum(c) || c == '.' || c == '-' || c == '_';
    });
}

std::expected<std::string, std::string> detect_deepsuki_archive() {
    auto uname = find_host_binary("uname");
    if (uname.empty()) return std::unexpected("未找到 uname，无法识别宿主机架构");
    auto res = noema::process::run_capture({.executable = uname, .args = {"-sm"}});
    if (!res || res->exit_code != 0) return std::unexpected("执行 uname -sm 失败");
    auto out = trim_pv(res->stdout_text);
    if (out.starts_with("Linux ")) {
        auto arch = trim_pv(std::string_view{out}.substr(6));
        if (arch == "x86_64" || arch == "amd64") return std::string{"qqnt_onebot-linux-x64.tar.gz"};
        if (arch == "aarch64" || arch == "arm64") return std::string{"qqnt_onebot-linux-arm64.tar.gz"};
    }
    return std::unexpected("当前平台暂不支持自动升级 DeepSuki 运行副本（" + out + "）");
}

std::optional<std::filesystem::path> resolve_subos_bin_mount(std::string_view subos_name) {
    if (subos_name.empty()) return std::nullopt;
    noema::subos::Manager mgr;
    auto raw = mgr.config_raw_json(subos_name);
    if (!raw) return std::nullopt;
    SubosConfigDoc doc{};
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (glz::read<kOpts>(doc, *raw) || !doc.mounts) return std::nullopt;
    for (const auto& m : *doc.mounts) {
        if (m.dst && *m.dst == "/opt/deepsuki/bin" && m.src && !m.src->empty()) {
            return std::filesystem::path{*m.src} / "qqnt_onebot";
        }
    }
    return std::nullopt;
}

std::optional<std::filesystem::path> resolve_service_runtime_binary(const noema::model::ManagedServiceConfig& svc) {
    if (auto p = resolve_subos_bin_mount(svc.subos_name)) return p;
    if (!svc.backend_config_file.empty()) {
        auto cfg_path = expand_home_pv(svc.backend_config_file);
        // <inst_dir>/qqnt/data/config.json -> <inst_dir>/bin/qqnt_onebot
        auto candidate = cfg_path.parent_path().parent_path().parent_path() / "bin" / "qqnt_onebot";
        std::error_code ec;
        if (std::filesystem::exists(candidate, ec)) return candidate;
    }
    return std::nullopt;
}

std::expected<std::string, std::string> fetch_latest_deepsuki_version(const std::string& curl) {
    auto res = noema::process::run_capture({
        .executable = curl,
        .args = {"-fsSL", "--max-time", "10",
                 "-H", "Accept: application/vnd.github+json",
                 "-H", "User-Agent: noema",
                 "https://api.github.com/repos/xiaojiang233/DeepSukiQQNT/releases/latest"},
    });
    if (!res) return std::unexpected(res.error());
    if (res->exit_code != 0) {
        return std::unexpected("查询 DeepSuki 最新版本失败: " +
                               trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text));
    }
    GhReleaseTag tag{};
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (glz::read<kOpts>(tag, res->stdout_text) || !tag.tag_name || tag.tag_name->empty()) {
        return std::unexpected("无法解析 DeepSuki Release 版本号");
    }
    return strip_v(*tag.tag_name);
}

std::expected<std::string, std::string> parse_sha256_for_asset(std::string_view sums_text, std::string_view asset_name) {
    std::istringstream iss{std::string{sums_text}};
    std::string line;
    while (std::getline(iss, line)) {
        auto t = trim_pv(line);
        auto sp = t.find_first_of(" \t");
        if (sp == std::string::npos) continue;
        std::string_view hash = std::string_view{t}.substr(0, sp);
        auto rest = trim_pv(std::string_view{t}.substr(sp + 1));
        if (!rest.empty() && rest.front() == '*') rest.erase(rest.begin());
        if (rest == asset_name && hash.size() == 64) {
            return std::string{hash};
        }
    }
    return std::unexpected("SHA256SUMS.txt 中未找到 " + std::string{asset_name});
}

std::expected<std::string, std::string> compute_file_sha256(const std::filesystem::path& file) {
    auto tool = find_host_binary("sha256sum");
    if (tool.empty()) return std::unexpected("未找到 sha256sum，无法校验下载产物");
    auto res = noema::process::run_capture({.executable = tool, .args = {file.string()}});
    if (!res || res->exit_code != 0) {
        return std::unexpected("sha256sum 计算失败");
    }
    auto t = trim_pv(res->stdout_text);
    auto sp = t.find_first_of(" \t");
    return sp == std::string::npos ? t : t.substr(0, sp);
}

bool is_unit_active(const std::string& unit) {
    auto act = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "is-active", unit}});
    return act && act->exit_code == 0 && trim_pv(act->stdout_text) == "active";
}

}  // namespace

std::expected<void, std::string> install_deepsuki_binary(
    const std::filesystem::path& target_bin,
    const std::string& version,
    std::filesystem::path& out_backup) {
    if (!is_safe_version(version)) {
        return std::unexpected("非法版本号: " + version);
    }
    auto archive = detect_deepsuki_archive();
    if (!archive) return std::unexpected(archive.error());

    auto curl = find_host_binary("curl");
    auto tar = find_host_binary("tar");
    if (curl.empty() || tar.empty()) {
        return std::unexpected("缺少 curl 或 tar，无法下载和解压运行副本");
    }
    std::error_code ec;
    auto bin_dir = target_bin.parent_path();
    if (!std::filesystem::is_directory(bin_dir, ec)) {
        return std::unexpected("运行副本目录不存在: " + bin_dir.string());
    }

    auto base_url = "https://github.com/xiaojiang233/DeepSukiQQNT/releases/download/v" + version;
    auto sums_res = noema::process::run_capture({
        .executable = curl,
        .args = {"-fsSL", "--max-time", "15", base_url + "/SHA256SUMS.txt"},
    });
    if (!sums_res || sums_res->exit_code != 0) {
        return std::unexpected("下载 SHA256SUMS.txt 失败: " +
                               (!sums_res ? sums_res.error() : trim_pv(sums_res->stderr_text)));
    }
    auto expected_hash = parse_sha256_for_asset(sums_res->stdout_text, *archive);
    if (!expected_hash) return std::unexpected(expected_hash.error());

    auto tmp_dir = std::filesystem::temp_directory_path() /
                   ("noema-ds-up-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(tmp_dir, ec);
    if (ec) return std::unexpected("创建临时目录失败: " + ec.message());
    TempDirGuard guard{.path = tmp_dir};

    auto tarball = tmp_dir / *archive;
    auto dl = noema::process::run_capture({
        .executable = curl,
        .args = {"-fsSL", "--max-time", "120", "-o", tarball.string(), base_url + "/" + *archive},
    });
    if (!dl || dl->exit_code != 0) {
        return std::unexpected("下载 " + *archive + " 失败: " + (!dl ? dl.error() : trim_pv(dl->stderr_text)));
    }
    auto actual_hash = compute_file_sha256(tarball);
    if (!actual_hash) return std::unexpected(actual_hash.error());
    if (*actual_hash != *expected_hash) {
        return std::unexpected("SHA-256 校验失败: expected " + *expected_hash + ", got " + *actual_hash);
    }

    auto ex = noema::process::run_capture({
        .executable = tar,
        .args = {"-xzf", tarball.string(), "-C", tmp_dir.string(), "--strip-components=1"},
    });
    if (!ex || ex->exit_code != 0) {
        return std::unexpected("解压 " + *archive + " 失败: " + (!ex ? ex.error() : trim_pv(ex->stderr_text)));
    }
    auto extracted_bin = tmp_dir / "qqnt_onebot";
    if (!std::filesystem::exists(extracted_bin, ec)) {
        return std::unexpected("压缩包内未找到 qqnt_onebot");
    }
    std::filesystem::permissions(
        extracted_bin,
        std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec |
            std::filesystem::perms::others_read | std::filesystem::perms::others_exec,
        std::filesystem::perm_options::replace, ec);

    // Smoke-check before touching the live binary.
    auto smoke = noema::process::run_capture({.executable = extracted_bin.string(), .args = {"--help"}});
    if (!smoke || smoke->exit_code != 0) {
        return std::unexpected("新二进制冒烟检查（--help）失败，已中止替换");
    }

    auto staged = bin_dir / ".qqnt_onebot.new";
    std::filesystem::copy_file(extracted_bin, staged, std::filesystem::copy_options::overwrite_existing, ec);
    if (ec) return std::unexpected("写入暂存二进制失败: " + ec.message());
    std::filesystem::permissions(
        staged,
        std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec |
            std::filesystem::perms::others_read | std::filesystem::perms::others_exec,
        std::filesystem::perm_options::replace, ec);

    out_backup = bin_dir / "qqnt_onebot.bak";
    if (std::filesystem::exists(target_bin, ec)) {
        std::filesystem::copy_file(target_bin, out_backup, std::filesystem::copy_options::overwrite_existing, ec);
        if (ec) {
            std::filesystem::remove(staged, ec);
            return std::unexpected("备份旧二进制失败: " + ec.message());
        }
    }
    std::filesystem::rename(staged, target_bin, ec);
    if (ec) {
        std::filesystem::remove(staged, ec);
        return std::unexpected("原子替换 qqnt_onebot 失败: " + ec.message());
    }
    return {};
}

}  // namespace noema::server::detail

namespace noema::server {

HttpResponseData ControlServer::handle_service_upgrade_runtime(
    const noema::model::ManagedServiceConfig& svc,
    const HttpRequestData& request) {
    if (request.method != "POST") return detail::ru_error(405, "method_not_allowed");
    if (svc.role != "channel" && svc.backend_kind != "onebot_webui") {
        return detail::ru_error(400, "unsupported_service", "仅支持升级 DeepSuki OneBot 协议端运行副本");
    }
    auto req = noema::model::parse_runtime_upgrade_json(request.body.empty() ? "{}" : request.body);
    if (!req) return detail::ru_error(400, "invalid_request", req.error());

    auto target_bin = detail::resolve_service_runtime_binary(svc);
    if (!target_bin) {
        return detail::ru_error(400, "runtime_binary_not_found", "未定位到该实例的 /opt/deepsuki/bin/qqnt_onebot 挂载路径");
    }

    auto curl = detail::find_host_binary("curl");
    std::string target_ver = detail::strip_v(req->version);
    if (target_ver.empty()) {
        if (curl.empty()) return detail::ru_error(400, "curl_unavailable", "未找到 curl，无法查询最新版本");
        auto fetched = detail::fetch_latest_deepsuki_version(curl);
        if (!fetched) return detail::ru_error(500, "fetch_latest_failed", fetched.error());
        target_ver = std::move(*fetched);
    }

    noema::model::RuntimeUpgradeResponse resp{
        .id = svc.id,
        .target_version = target_ver,
        .binary_path = target_bin->string(),
    };
    std::filesystem::path backup_path;
    if (auto res = detail::install_deepsuki_binary(*target_bin, target_ver, backup_path); !res) {
        resp.error = res.error();
        log("error", "service", svc.id + " runtime upgrade failed: " + resp.error);
        auto enc = noema::model::to_json(resp);
        return enc ? detail::ru_json(500, std::move(*enc)) : detail::ru_error(500, "upgrade_failed", resp.error);
    }
    resp.backup_path = backup_path.string();

    if (req->restart) {
        std::error_code ec;
        auto canon_target = std::filesystem::weakly_canonical(*target_bin, ec);
        std::vector<noema::model::ManagedServiceConfig> all_svcs;
        {
            std::scoped_lock lock{mutex_};
            all_svcs = config_.services;
        }
        for (const auto& s : all_svcs) {
            if (s.kind != "systemd_user" || s.unit.empty()) continue;
            bool match = (s.id == svc.id);
            if (!match && (s.role == "channel" || s.backend_kind == "onebot_webui")) {
                if (auto sb = detail::resolve_service_runtime_binary(s)) {
                    auto canon_s = std::filesystem::weakly_canonical(*sb, ec);
                    match = (canon_s == canon_target);
                }
            }
            if (!match || !detail::is_unit_active(s.unit)) continue;
            auto rs = noema::process::run_capture({.executable = "systemctl", .args = {"--user", "restart", s.unit}});
            if (rs && rs->exit_code == 0) {
                resp.restarted_services.push_back(s.unit);
            } else {
                resp.detail += "重启 " + s.unit + " 失败; ";
            }
        }
    }

    resp.ok = true;
    resp.detail += "已升级运行副本至 v" + target_ver + "（未改动 data/ 和登录态，旧版已备份至 " + resp.backup_path + "）";
    log("info", "service", svc.id + ": " + resp.detail);
    auto enc = noema::model::to_json(resp);
    return enc ? detail::ru_json(200, std::move(*enc)) : detail::ru_error(500, "serialize_failed");
}

}  // namespace noema::server

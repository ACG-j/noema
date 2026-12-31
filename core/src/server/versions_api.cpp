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
bool subos_exists(std::string_view name);
bool is_xlings_miyu_path(std::string_view path);

int compare_versions(std::string_view a, std::string_view b);

struct MiyuUpgradeCheck {
    std::optional<std::string> channel{};
    std::optional<std::string> command{};
    std::optional<std::string> current{};
    std::optional<std::string> latest{};
};

bool parse_miyu_upgrade_check(std::string_view json_text, MiyuUpgradeCheck& out) {
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    return !glz::read<kOpts>(out, json_text);
}

struct XlingsDeepsukiDetail {
    bool installed{false};
    std::string current_version{};
    std::string index_version{};
};

XlingsDeepsukiDetail parse_xlings_deepsuki_info(std::string_view text) {
    auto first_token = [](std::string_view raw) {
        auto val = trim_pv(raw);
        auto end = val.find_first_of(", \t");
        return end == std::string::npos ? val : val.substr(0, end);
    };
    XlingsDeepsukiDetail out{};
    std::istringstream iss{std::string{text}};
    std::string line;
    while (std::getline(iss, line)) {
        auto t = trim_pv(line);
        if (t.starts_with("available ")) {
            out.index_version = first_token(t.substr(10));
        } else if (auto p = t.find("latest -> "); t.starts_with("aliases ") && p != std::string::npos) {
            out.index_version = first_token(t.substr(p + 10));
        } else if (t.starts_with("selected installed") && t.find("yes") != std::string::npos) {
            out.installed = true;
        } else if (t.starts_with("installed ")) {
            auto ver = first_token(t.substr(10));
            if (auto c = ver.find(':'); c != std::string::npos) ver = ver.substr(c + 1);
            out.current_version = std::move(ver);
            out.installed = true;
        }
    }
    return out;
}

struct PostUpdateRestartOutcome {
    bool restarted{false};
    std::string detail{};
};
PostUpdateRestartOutcome run_post_update_restart(
    std::string_view component_id,
    const noema::model::AppConfig& cfg);
noema::process::RunSpec miyu_run_spec(
    const std::string& cmd,
    const std::string& subos,
    std::string_view shell_args,
    std::vector<std::string> direct_args);
void run_miyu_update(
    noema::model::VersionUpdateResult& result,
    const noema::model::AppConfig& cfg,
    const noema::model::VersionUpdateRequest& req,
    const std::string& cmd,
    const std::string& subos,
    const std::function<std::string()>& probe_core_version,
    const std::function<std::expected<std::string, std::string>()>& upgrade_core_override);

struct GhLatestRelease {
    std::optional<std::string> tag_name{};
    std::optional<std::string> html_url{};
    std::optional<std::string> body{};
    std::optional<bool> prerelease{};
    std::optional<bool> draft{};
};

struct ImStatusPeerVersion {
    struct Peer {
        std::optional<std::string> version{};
    };
    std::optional<Peer> napcat{};
};

}  // namespace noema::server::detail

namespace noema::server {

namespace {

std::string json_escape_va(std::string_view text) {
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
HttpResponseData va_json(unsigned int status, std::string body) {
    return {.status = status, .content_type = "application/json; charset=utf-8", .body = std::move(body)};
}
HttpResponseData va_error(unsigned int status, std::string_view code, std::string_view message = {}) {
    std::string body = R"({"error":")" + json_escape_va(code) + "\"";
    if (!message.empty()) body += R"(,"message":")" + json_escape_va(message) + "\"";
    return va_json(status, body + "}");
}

std::string strip_leading_v(std::string_view raw) {
    auto s = detail::trim_pv(raw);
    if (!s.empty() && (s.front() == 'v' || s.front() == 'V')) {
        s.erase(s.begin());
    }
    return s;
}

std::int64_t now_ms_va() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(system_clock::now().time_since_epoch()).count();
}

std::string cap_notes(std::string_view raw, std::size_t max_bytes = 4000) {
    auto s = detail::trim_pv(raw);
    if (s.size() <= max_bytes) return s;
    std::size_t cut = max_bytes;
    while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80) --cut;
    s.resize(cut);
    s += "\n…（已截断，完整内容请点发布页）";
    return s;
}

std::expected<detail::GhLatestRelease, std::string> fetch_github_release(std::string_view repo, bool include_prerelease = false) {
    auto curl = detail::find_host_binary("curl");
    if (curl.empty()) {
        return std::unexpected("未找到 curl，无法查询 GitHub 最新版本");
    }
    std::string url = include_prerelease
                          ? ("https://api.github.com/repos/" + std::string{repo} + "/releases?per_page=10")
                          : ("https://api.github.com/repos/" + std::string{repo} + "/releases/latest");
    auto res = noema::process::run_capture({
        .executable = curl,
        .args = {"-fsSL", "--max-time", "8",
                 "-H", "Accept: application/vnd.github+json",
                 "-H", "User-Agent: noema",
                 url},
    });
    if (!res) return std::unexpected(res.error());
    if (res->exit_code != 0) {
        return std::unexpected(detail::trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text));
    }
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (include_prerelease) {
        std::vector<detail::GhLatestRelease> list;
        if (glz::read<kOpts>(list, res->stdout_text)) {
            return std::unexpected("无法解析 GitHub Releases 列表");
        }
        for (auto& item : list) {
            if (!item.draft.value_or(false) && item.tag_name && !item.tag_name->empty()) {
                return std::move(item);
            }
        }
        return std::unexpected("未找到可用的 GitHub Release");
    }
    detail::GhLatestRelease rel{};
    if (glz::read<kOpts>(rel, res->stdout_text)) {
        return std::unexpected("无法解析 GitHub Release 响应");
    }
    return rel;
}

std::expected<detail::GhLatestRelease, std::string> fetch_github_latest(std::string_view repo) {
    return fetch_github_release(repo, false);
}

std::pair<std::string, std::string> find_miyu_target(const noema::model::AppConfig& cfg) {
    for (const auto& s : cfg.services) {
        if (s.id == "miyu_im") {
            return {s.command, s.subos_name};
        }
    }
    return {detail::find_host_binary("miyu"), {}};
}

std::string read_runtime_deepsuki_version() {
    std::error_code ec;
    auto path = detail::expand_home_pv("~/.miyu/var/lib/im/status.json");
    if (!std::filesystem::exists(path, ec)) return {};
    std::ifstream ifs(path, std::ios::binary);
    std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    detail::ImStatusPeerVersion st{};
    constexpr auto kOpts = glz::opts{.error_on_unknown_keys = false};
    if (glz::read<kOpts>(st, text) || !st.napcat || !st.napcat->version) return {};
    return *st.napcat->version;
}

noema::process::RunSpec xlings_spec(const std::string& xlings, std::vector<std::string> args) {
    return {.executable = xlings, .args = std::move(args), .working_dir = detail::expand_home_pv("~")};
}

noema::model::ComponentVersionInfo probe_miyu_version(
    const noema::model::AppConfig& cfg, bool fetch_remote = true, bool refresh_index = false) {
    noema::model::ComponentVersionInfo info{
        .id = "miyu",
        .label = "Miyu",
        .release_url = "https://github.com/miyu-agent/miyu/releases",
    };
    auto [cmd, subos] = find_miyu_target(cfg);
    if (subos.empty()) {
        auto resolved = (cmd.empty() || cmd == "miyu") ? detail::find_host_binary("miyu") : cmd;
        if (!resolved.empty()) cmd = resolved;
        auto xlings = noema::subos::resolve_xlings_bin("xlings");
        if (noema::process::find_executable(xlings).has_value() && (cmd.empty() || detail::is_xlings_miyu_path(cmd))) {
            if (refresh_index) (void)noema::process::run_capture(xlings_spec(xlings, {"update"}));
            if (auto raw = noema::process::run_capture(xlings_spec(xlings, {"info", "miyu-agent:miyu"}));
                raw && raw->exit_code == 0) {
                auto parsed = detail::parse_xlings_deepsuki_info(raw->stdout_text);
                info.index_version = strip_leading_v(parsed.index_version);
                if (parsed.installed) {
                    info.installed = true;
                    info.source = "xlings";
                    info.current_version = strip_leading_v(parsed.current_version);
                    info.can_auto_update = true;
                    info.update_hint = "xlings 管理（miyu-agent:miyu）";
                }
            }
        }
    }
    bool has_target = !subos.empty() ? detail::subos_exists(subos) : !cmd.empty();
    if (!info.installed && has_target) {
        auto chk = noema::process::run_capture(
            detail::miyu_run_spec(cmd, subos, "upgrade --check --format json", {"upgrade", "--check", "--format", "json"}));
        if (chk && chk->exit_code == 0) {
            detail::MiyuUpgradeCheck parsed{};
            if (detail::parse_miyu_upgrade_check(chk->stdout_text, parsed)) {
                info.installed = true;
                info.source = subos.empty() ? parsed.channel.value_or("host") : "subos";
                info.current_version = strip_leading_v(parsed.current.value_or(""));
                if (parsed.latest && !parsed.latest->empty()) {
                    info.latest_version = strip_leading_v(*parsed.latest);
                }
                if (info.source == "aur") {
                    info.can_auto_update = false;
                    info.update_hint = "由 AUR 管理，请使用包管理器更新";
                } else if (info.source == "homebrew") {
                    info.can_auto_update = false;
                    info.update_hint = "由 Homebrew 管理，请用 brew 更新";
                } else if (info.source == "manual") {
                    info.can_auto_update = false;
                    info.update_hint = "手动安装，请从 Release 下载新版";
                } else {
                    info.can_auto_update = true;
                    info.update_hint = "miyu upgrade --yes";
                }
            }
        } else {
            auto ver = noema::process::run_capture(detail::miyu_run_spec(cmd, subos, "--version", {"--version"}));
            if (ver && ver->exit_code == 0) {
                info.installed = true;
                info.source = subos.empty() ? "host" : "subos";
                auto v = detail::trim_pv(ver->stdout_text);
                if (v.starts_with("miyu ")) v = detail::trim_pv(v.substr(5));
                info.current_version = strip_leading_v(v);
                info.can_auto_update = true;
            }
        }
    }
    if (info.installed && fetch_remote) {
        auto imv = noema::process::run_capture(detail::miyu_run_spec(cmd, subos, "im -V", {"im", "-V"}));
        if (imv && imv->exit_code == 0) {
            auto t = detail::trim_pv(imv->stdout_text);
            if (t.starts_with("miyu ")) t = detail::trim_pv(t.substr(5));
            info.plugin_version = t;
        }
    }
    if (fetch_remote) {
        if (auto gh = fetch_github_latest("miyu-agent/miyu"); gh && gh->tag_name) {
            if (info.latest_version.empty()) info.latest_version = strip_leading_v(*gh->tag_name);
            if (gh->html_url) info.release_url = *gh->html_url;
            if (gh->body) info.release_notes = cap_notes(*gh->body);
        } else if (!gh && info.latest_version.empty()) {
            if (!info.index_version.empty()) info.latest_version = info.index_version;
            else info.error = gh.error();
        }
    }
    if (info.installed && !info.current_version.empty() && !info.latest_version.empty()) {
        info.update_available = detail::compare_versions(info.latest_version, info.current_version) > 0;
    }
    if (info.source == "xlings" && !info.index_version.empty() && !info.latest_version.empty() &&
        detail::compare_versions(info.latest_version, info.index_version) > 0) {
        info.update_hint = "xlings 索引当前为 " + info.index_version + "，更新前会先刷新索引";
    }
    return info;
}

noema::model::ComponentVersionInfo probe_deepsuki_version(bool refresh_index) {
    noema::model::ComponentVersionInfo info{
        .id = "deepsuki",
        .label = "DeepSuki QQNT",
        .source = "xlings",
        .release_url = "https://github.com/xiaojiang233/DeepSukiQQNT/releases",
    };
    info.runtime_version = read_runtime_deepsuki_version();

    auto xlings = noema::subos::resolve_xlings_bin("xlings");
    bool has_xlings = noema::process::find_executable(xlings).has_value();
    if (has_xlings) {
        if (refresh_index) {
            (void)noema::process::run_capture(xlings_spec(xlings, {"update"}));
        }
        auto raw = noema::process::run_capture(xlings_spec(xlings, {"info", "xim:deepsuki-qqnt"}));
        if (raw && raw->exit_code == 0) {
            auto parsed = detail::parse_xlings_deepsuki_info(raw->stdout_text);
            info.installed = parsed.installed;
            info.current_version = strip_leading_v(parsed.current_version);
            info.index_version = strip_leading_v(parsed.index_version);
            info.can_auto_update = true;
        } else {
            info.error = !raw ? raw.error() : detail::trim_pv(raw->stderr_text.empty() ? raw->stdout_text : raw->stderr_text);
        }
    } else {
        info.can_auto_update = false;
        info.update_hint = "未检测到 xlings";
    }

    if (auto gh = fetch_github_latest("xiaojiang233/DeepSukiQQNT"); gh && gh->tag_name) {
        info.latest_version = strip_leading_v(*gh->tag_name);
        if (gh->html_url) info.release_url = *gh->html_url;
        if (gh->body) info.release_notes = cap_notes(*gh->body);
    } else {
        if (!info.index_version.empty()) {
            info.latest_version = info.index_version;
        }
        if (!gh && info.error.empty()) {
            info.error = gh.error();
        }
    }

    std::string ref = !info.current_version.empty() ? info.current_version : info.runtime_version;
    if (!ref.empty() && !info.latest_version.empty()) {
        info.update_available = detail::compare_versions(info.latest_version, ref) > 0;
    }
    if (has_xlings) {
        if (!info.runtime_version.empty() && !info.current_version.empty() &&
            strip_leading_v(info.runtime_version) != info.current_version) {
            info.update_hint = "运行副本 " + info.runtime_version + " 与 xlings 包独立管理";
        } else if (!info.index_version.empty() && !info.latest_version.empty() &&
                   detail::compare_versions(info.latest_version, info.index_version) > 0) {
            info.update_hint = "xlings 索引当前为 " + info.index_version + "，更新前会先刷新索引";
        }
    }
    return info;
}

noema::model::ComponentVersionInfo probe_noema_version(bool refresh_index) {
    noema::model::ComponentVersionInfo info{
        .id = "noema",
        .label = "Noema",
        .source = "source",
        .installed = true,
        .current_version = std::string{noema::model::kVersion},
        .release_url = "https://github.com/ACG-j/noema/releases",
    };
    auto xlings = noema::subos::resolve_xlings_bin("xlings");
    if (noema::process::find_executable(xlings).has_value()) {
        if (refresh_index) {
            (void)noema::process::run_capture(xlings_spec(xlings, {"update"}));
        }
        auto raw = noema::process::run_capture(xlings_spec(xlings, {"info", "acg-j:noema"}));
        if (raw && raw->exit_code == 0) {
            auto parsed = detail::parse_xlings_deepsuki_info(raw->stdout_text);
            info.index_version = strip_leading_v(parsed.index_version);
            if (parsed.installed) {
                info.source = "xlings";
                info.can_auto_update = true;
            }
        }
    }
    bool include_pre = info.current_version.find('-') != std::string::npos;
    if (auto gh = fetch_github_release("ACG-j/noema", include_pre); gh && gh->tag_name) {
        info.latest_version = strip_leading_v(*gh->tag_name);
        if (gh->html_url) info.release_url = *gh->html_url;
        if (gh->body) info.release_notes = cap_notes(*gh->body);
    } else {
        if (!info.index_version.empty()) info.latest_version = info.index_version;
        if (!gh) info.error = gh.error();
    }
    if (!info.current_version.empty() && !info.latest_version.empty()) {
        info.update_available = detail::compare_versions(info.latest_version, info.current_version) > 0;
    }
    if (!info.can_auto_update) {
        info.update_hint = "源码或本地部署，请拉取更新或从 Release 下载";
    } else if (!info.index_version.empty() && !info.latest_version.empty() &&
               detail::compare_versions(info.latest_version, info.index_version) > 0) {
        info.update_hint = "xlings 索引当前为 " + info.index_version + "，更新前会先刷新索引";
    }
    return info;
}

}  // namespace

HttpResponseData ControlServer::handle_versions(const HttpRequestData& request, const RouteMatch& match) {
    const auto& segs = match.segments;  // ["api", "v1", "versions", ...]

    if (segs.size() == 3) {
        if (request.method != "GET") return va_error(405, "method_not_allowed");
        bool refresh = match.query.find("refresh=1") != std::string::npos ||
                       match.query.find("refresh=true") != std::string::npos;
        noema::model::AppConfig cfg_copy;
        {
            std::scoped_lock lock{mutex_};
            cfg_copy = config_;
        }
        noema::model::VersionsSnapshot snap{
            .components = {
                probe_noema_version(refresh),
                probe_miyu_version(cfg_copy, true, refresh),
                probe_deepsuki_version(refresh),
            },
            .checked_at_ms = now_ms_va(),
        };
        auto encoded = noema::model::to_json(snap);
        if (!encoded) return va_error(500, "serialize_failed");
        return va_json(200, std::move(*encoded));
    }

    if (segs.size() == 5 && segs[4] == "update") {
        if (request.method != "POST") return va_error(405, "method_not_allowed");
        const auto& id = segs[3];
        if (id != "noema" && id != "miyu" && id != "deepsuki") {
            return va_error(404, "unknown_component", "supported components: noema, miyu, deepsuki");
        }
        auto req = noema::model::parse_version_update_json(request.body.empty() ? "{}" : request.body);
        if (!req) return va_error(400, "invalid_request", req.error());

        noema::model::AppConfig cfg_copy;
        {
            std::scoped_lock lock{mutex_};
            cfg_copy = config_;
        }

        noema::model::VersionUpdateResult result{.id = id};
        if (id == "noema") {
            auto before = probe_noema_version(false);
            result.before_version = before.current_version;
            if (!before.can_auto_update) {
                return va_error(400, "external_install", before.update_hint);
            }
            auto xlings = noema::subos::resolve_xlings_bin("xlings");
            if (req->refresh_index) {
                (void)noema::process::run_capture(xlings_spec(xlings, {"update"}));
            }
            auto target_probe = probe_noema_version(false);
            std::string pkg = target_probe.index_version.empty()
                                  ? "acg-j:noema@latest"
                                  : ("acg-j:noema@" + target_probe.index_version);
            auto inst = noema::process::run_capture(xlings_spec(xlings, {"install", "-g", "-u", pkg, "--yes"}));
            if (!inst || inst->exit_code != 0) {
                result.error = !inst ? inst.error() : detail::trim_pv(inst->stderr_text.empty() ? inst->stdout_text : inst->stderr_text);
                log("error", "versions", "noema update failed: " + result.error);
                auto encoded = noema::model::to_json(result);
                return encoded ? va_json(500, std::move(*encoded)) : va_error(500, "update_failed", result.error);
            }
            result.output = detail::trim_pv(inst->stdout_text);
            result.after_version = probe_noema_version(false).index_version;
            if (req->restart_after_update && result.after_version != result.before_version) {
                auto hook = detail::run_post_update_restart("noema", cfg_copy);
                result.restarted = hook.restarted;
                result.restart_detail = std::move(hook.detail);
            }
            result.ok = true;
            log("info", "versions", "noema updated: " + result.before_version + " -> " + result.after_version +
                                    (result.restart_detail.empty() ? "" : " (" + result.restart_detail + ")"));
        } else if (id == "miyu") {
            if (!req->upgrade_core && !req->upgrade_plugins) {
                return va_error(400, "invalid_request", "upgrade_core and upgrade_plugins cannot both be false");
            }
            auto before = probe_miyu_version(cfg_copy, false);
            result.before_version = before.current_version;
            if (!before.installed) {
                return va_error(400, "not_installed", "未检测到 Miyu，请先在开箱配置中安装");
            }
            if (req->upgrade_core && !before.can_auto_update) {
                return va_error(400, "external_package_manager",
                                before.update_hint.empty() ? "请使用外部包管理器更新 Miyu" : before.update_hint);
            }
            auto [cmd, subos] = find_miyu_target(cfg_copy);
            std::function<std::expected<std::string, std::string>()> xlings_upgrade{};
            if (before.source == "xlings") {
                xlings_upgrade = [&]() -> std::expected<std::string, std::string> {
                    auto xlings = noema::subos::resolve_xlings_bin("xlings");
                    if (req->refresh_index) (void)noema::process::run_capture(xlings_spec(xlings, {"update"}));
                    auto target_ver = probe_miyu_version(cfg_copy, false).index_version;
                    std::string pkg = target_ver.empty() ? "miyu-agent:miyu@latest" : ("miyu-agent:miyu@" + target_ver);
                    auto up = noema::process::run_capture(xlings_spec(xlings, {"install", "-g", "-u", pkg, "--yes"}));
                    if (!up || up->exit_code != 0) {
                        return std::unexpected(!up ? up.error() : detail::trim_pv(up->stderr_text.empty() ? up->stdout_text : up->stderr_text));
                    }
                    return detail::trim_pv(up->stdout_text);
                };
            }
            detail::run_miyu_update(result, cfg_copy, *req, cmd, subos, [&] {
                return probe_miyu_version(cfg_copy, false).current_version;
            }, xlings_upgrade);
            if (!result.ok) {
                log("error", "versions", "miyu update failed: " + result.error);
                auto encoded = noema::model::to_json(result);
                return encoded ? va_json(500, std::move(*encoded)) : va_error(500, "update_failed", result.error);
            }
            log("info", "versions", "miyu updated: " + result.before_version + " -> " + result.after_version +
                                    (result.restart_detail.empty() ? "" : " (" + result.restart_detail + ")"));
        } else {
            auto before = probe_deepsuki_version(false);
            result.before_version = before.current_version;
            auto xlings = noema::subos::resolve_xlings_bin("xlings");
            if (!noema::process::find_executable(xlings).has_value()) {
                return va_error(400, "xlings_unavailable", "未检测到 xlings，无法更新 deepsuki-qqnt");
            }
            std::string out_buf;
            if (req->refresh_index) {
                auto idx = noema::process::run_capture(xlings_spec(xlings, {"update"}));
                if (idx && idx->exit_code == 0 && !idx->stdout_text.empty()) {
                    out_buf += detail::trim_pv(idx->stdout_text) + "\n";
                }
            }
            auto target_probe = probe_deepsuki_version(false);
            std::string target_ver = target_probe.index_version;
            std::string pkg = target_ver.empty() ? "xim:deepsuki-qqnt@latest" : ("xim:deepsuki-qqnt@" + target_ver);
            auto inst = noema::process::run_capture(xlings_spec(xlings, {"install", "-g", "-u", pkg, "--yes"}));
            if (!inst || inst->exit_code != 0) {
                result.error = !inst ? inst.error() : detail::trim_pv(inst->stderr_text.empty() ? inst->stdout_text : inst->stderr_text);
                log("error", "versions", "deepsuki update failed: " + result.error);
                auto encoded = noema::model::to_json(result);
                return encoded ? va_json(500, std::move(*encoded)) : va_error(500, "update_failed", result.error);
            }
            out_buf += detail::trim_pv(inst->stdout_text);
            result.output = detail::trim_pv(out_buf);
            auto after = probe_deepsuki_version(false);
            result.after_version = after.current_version;
            if (!target_ver.empty() && !after.current_version.empty() &&
                detail::compare_versions(target_ver, after.current_version) > 0) {
                result.error = "xlings 未能切换到 " + target_ver + "（当前仍为 " + after.current_version + "）：" + result.output;
                log("error", "versions", result.error);
                auto encoded = noema::model::to_json(result);
                return encoded ? va_json(500, std::move(*encoded)) : va_error(500, "update_failed", result.error);
            }
            if (req->restart_after_update && result.after_version != result.before_version) {
                auto hook = detail::run_post_update_restart("deepsuki", cfg_copy);
                result.restarted = hook.restarted;
                result.restart_detail = std::move(hook.detail);
            }
            result.ok = true;
            log("info", "versions", "deepsuki updated: " + result.before_version + " -> " + result.after_version +
                                    (result.restart_detail.empty() ? "" : " (" + result.restart_detail + ")"));
        }

        auto encoded = noema::model::to_json(result);
        if (!encoded) return va_error(500, "serialize_failed");
        return va_json(200, std::move(*encoded));
    }

    return va_error(404, "not_found");
}

}  // namespace noema::server

module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

std::string trim_pv(std::string_view s);
noema::process::RunSpec subos_exec_adaptive_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);
noema::process::RunSpec subos_exec_published_spec(
    std::string_view subos_name,
    const std::vector<std::string>& publish_specs,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);
std::string find_host_binary(std::string_view name);

struct PostUpdateRestartOutcome {
    bool restarted{false};
    std::string detail{};
};

int compare_versions(std::string_view a, std::string_view b) {
    auto norm = [](std::string_view s) -> std::string {
        std::string t = trim_pv(s);
        if (!t.empty() && (t.front() == 'v' || t.front() == 'V')) {
            t.erase(t.begin());
        }
        return t;
    };
    auto split_pre = [](std::string_view s) -> std::pair<std::string_view, std::string_view> {
        auto dash = s.find('-');
        if (dash == std::string_view::npos) return {s, {}};
        return {s.substr(0, dash), s.substr(dash + 1)};
    };
    auto split_dots = [](std::string_view s) {
        std::vector<std::string_view> parts;
        std::size_t pos = 0;
        while (pos <= s.size()) {
            auto dot = s.find('.', pos);
            if (dot == std::string_view::npos) {
                parts.push_back(s.substr(pos));
                break;
            }
            parts.push_back(s.substr(pos, dot - pos));
            pos = dot + 1;
        }
        return parts;
    };
    auto cmp_part = [](std::string_view x, std::string_view y) -> int {
        if (x == y) return 0;
        std::uint64_t nx = 0, ny = 0;
        auto [px, ex] = std::from_chars(x.data(), x.data() + x.size(), nx);
        auto [py, ey] = std::from_chars(y.data(), y.data() + y.size(), ny);
        bool x_num = !x.empty() && ex == std::errc{} && px == x.data() + x.size();
        bool y_num = !y.empty() && ey == std::errc{} && py == y.data() + y.size();
        if (x_num && y_num) {
            return nx < ny ? -1 : (nx > ny ? 1 : 0);
        }
        return x < y ? -1 : 1;
    };

    std::string na = norm(a);
    std::string nb = norm(b);
    auto [ac, ap] = split_pre(na);
    auto [bc, bp] = split_pre(nb);
    auto pa = split_dots(ac);
    auto pb = split_dots(bc);
    std::size_t n = std::max(pa.size(), pb.size());
    for (std::size_t i = 0; i < n; ++i) {
        std::string_view xa = i < pa.size() ? pa[i] : "0";
        std::string_view xb = i < pb.size() ? pb[i] : "0";
        if (int c = cmp_part(xa, xb); c != 0) return c;
    }
    if (ap.empty() && bp.empty()) return 0;
    if (ap.empty()) return 1;
    if (bp.empty()) return -1;
    auto ppa = split_dots(ap);
    auto ppb = split_dots(bp);
    std::size_t m = std::max(ppa.size(), ppb.size());
    for (std::size_t i = 0; i < m; ++i) {
        if (i >= ppa.size()) return -1;
        if (i >= ppb.size()) return 1;
        if (int c = cmp_part(ppa[i], ppb[i]); c != 0) return c;
    }
    return 0;
}

noema::process::RunSpec miyu_run_spec(
    const std::string& cmd,
    const std::string& subos,
    std::string_view shell_args,
    std::vector<std::string> direct_args) {
    if (!subos.empty()) {
        return subos_exec_adaptive_spec(subos, "sh", {"-c", "\"$HOME/.local/bin/miyu\" " + std::string{shell_args}});
    }
    return {.executable = cmd.empty() ? find_host_binary("miyu") : cmd, .args = std::move(direct_args)};
}

namespace {

struct MiyuPkgEntry {
    std::string package{};
    std::string version{};
    std::string status{};
};

struct MiyuPkgSnapshot {
    bool ok{false};
    std::vector<MiyuPkgEntry> entries{};
    std::string error{};
};

std::string join_strings(const std::vector<std::string>& items, std::string_view sep) {
    std::string s;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i > 0) s.append(sep);
        s.append(items[i]);
    }
    return s;
}

std::string process_error_text(const std::expected<noema::process::RunResult, std::string>& res) {
    if (!res) return res.error();
    return trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text);
}

void append_output(std::string& out, std::string_view text) {
    auto t = trim_pv(text);
    if (t.empty()) return;
    if (!out.empty()) out.push_back('\n');
    out.append(t);
}

bool version_changed(std::string_view before, std::string_view after) {
    auto b = trim_pv(before);
    auto a = trim_pv(after);
    return !b.empty() && !a.empty() && b != a;
}

bool is_systemd_unit_active(const std::string& unit) {
    if (unit.empty()) return false;
    auto act = noema::process::run_capture({
        .executable = "systemctl",
        .args = {"--user", "is-active", unit},
    });
    return act && act->exit_code == 0 && trim_pv(act->stdout_text) == "active";
}

noema::process::RunSpec service_command_spec(
    const noema::model::ManagedServiceConfig& svc,
    const std::vector<std::string>& args) {
    if (!svc.subos_name.empty()) {
        std::string shell_cmd = svc.command.empty() ? "\"$HOME/.local/bin/miyu\"" : svc.command;
        if (svc.command.starts_with("$HOME/")) {
            shell_cmd = "\"$HOME/" + svc.command.substr(6) + "\"";
        }
        for (const auto& arg : args) {
            shell_cmd.push_back(' ');
            shell_cmd.push_back('\'');
            for (char c : arg) {
                if (c == '\'') shell_cmd.append("'\\''");
                else shell_cmd.push_back(c);
            }
            shell_cmd.push_back('\'');
        }
        auto pub = (svc.role == "native_agent" || svc.id == "miyu_im")
                       ? read_miyu_im_publish_specs(svc.subos_name, svc.admin_url, 8301)
                       : std::vector<std::string>{};
        return subos_exec_published_spec(svc.subos_name, pub, "sh", {"-c", std::move(shell_cmd)});
    }
    return {.executable = svc.command.empty() ? find_host_binary("miyu") : svc.command, .args = args};
}

const MiyuPkgEntry* find_miyu_pkg(const MiyuPkgSnapshot& snap, std::string_view package_id) {
    if (!snap.ok) return nullptr;
    for (const auto& entry : snap.entries) {
        if (entry.package == package_id) return &entry;
    }
    return nullptr;
}

std::optional<std::vector<MiyuPkgEntry>> parse_miyu_pkg_list(std::string_view json_text) {
    glz::generic doc{};
    if (glz::read_json(doc, json_text) || !doc.is_array()) {
        return std::nullopt;
    }
    std::vector<MiyuPkgEntry> out;
    for (const auto& item : doc.get_array()) {
        if (!item.is_object()) continue;
        const auto& obj = item.get_object();
        if (auto it = obj.find("shadowed"); it != obj.end() && !it->second.is_null()) continue;
        if (auto it = obj.find("removed"); it != obj.end() && it->second.is_boolean() && it->second.get_boolean()) continue;
        auto pkg_it = obj.find("package");
        if (pkg_it == obj.end() || !pkg_it->second.is_string()) continue;
        auto pkg = trim_pv(pkg_it->second.get_string());
        if (pkg.empty()) continue;
        MiyuPkgEntry entry{.package = std::move(pkg)};
        if (auto it = obj.find("version"); it != obj.end() && it->second.is_string()) {
            entry.version = trim_pv(it->second.get_string());
        }
        if (auto it = obj.find("status"); it != obj.end() && it->second.is_string()) {
            entry.status = trim_pv(it->second.get_string());
        }
        auto existing = std::ranges::find_if(out, [&](const auto& e) { return e.package == entry.package; });
        if (existing == out.end()) {
            out.push_back(std::move(entry));
        } else {
            if (existing->version.empty() && !entry.version.empty()) existing->version = std::move(entry.version);
            if (existing->status.empty() && !entry.status.empty()) existing->status = std::move(entry.status);
        }
    }
    return out;
}

MiyuPkgSnapshot capture_miyu_pkg_snapshot(const std::string& cmd, const std::string& subos) {
    auto res = noema::process::run_capture(
        miyu_run_spec(cmd, subos, "pkg list --format json", {"pkg", "list", "--format", "json"}));
    if (!res || res->exit_code != 0) {
        return {.ok = false, .error = process_error_text(res)};
    }
    auto parsed = parse_miyu_pkg_list(res->stdout_text);
    if (!parsed) {
        return {.ok = false, .error = "无法解析 miyu pkg list --format json 输出"};
    }
    return {.ok = true, .entries = std::move(*parsed)};
}

std::vector<std::string> diff_miyu_pkg_versions(
    const MiyuPkgSnapshot& before,
    const MiyuPkgSnapshot& after,
    bool& im_updated) {
    im_updated = false;
    if (!before.ok || !after.ok) return {};
    std::vector<std::string> changed;
    for (const auto& a : after.entries) {
        const auto* b = find_miyu_pkg(before, a.package);
        if (!b || !version_changed(b->version, a.version)) continue;
        if (a.package == "im") im_updated = true;
        changed.push_back(a.package + " " + b->version + " -> " + a.version);
    }
    return changed;
}

std::string build_update_error_summary(const std::vector<noema::model::SetupStepResult>& steps) {
    auto label = [](std::string_view step) -> std::string {
        if (step == "core") return "主程序";
        if (step == "plugin_index") return "插件索引";
        if (step == "plugins") return "插件";
        if (step == "restart") return "重启";
        return std::string{step};
    };
    std::vector<std::string> parts;
    for (const auto& st : steps) {
        if (st.status == "error") parts.push_back(label(st.step) + "失败: " + st.detail);
        else if (st.step == "core" && st.status == "ok") parts.push_back("主程序已更新: " + st.detail);
        else if (st.step == "plugins" && st.status == "ok") parts.push_back("插件已更新: " + st.detail);
        else if (st.step == "plugins" && st.status == "skipped" && !st.detail.empty()) parts.push_back("插件未执行: " + st.detail);
        else if (st.step == "restart" && st.status == "ok") parts.push_back("重启: " + st.detail);
    }
    return join_strings(parts, "；");
}

}  // namespace

PostUpdateRestartOutcome run_post_update_restart(
    std::string_view component_id,
    const noema::model::AppConfig& cfg) {
    PostUpdateRestartOutcome out{};
    std::vector<std::string> ok_items;
    std::vector<std::string> err_items;

    if (component_id == "noema") {
        if (!is_systemd_unit_active("noema.service")) {
            out.detail = "未检测到运行中的 noema.service，跳过重启";
            return out;
        }
        auto sched = noema::process::run_capture({
            .executable = "systemd-run",
            .args = {"--user", "--collect", "--on-active=1s", "systemctl", "--user", "restart", "noema.service"},
        });
        if (sched && sched->exit_code == 0) {
            out.restarted = true;
            out.detail = "已安排 1 秒后重启 noema.service";
        } else {
            out.detail = "安排重启 noema.service 失败: " + process_error_text(sched);
        }
        return out;
    }

    if (component_id == "deepsuki") {
        for (const auto& svc : cfg.services) {
            if (svc.role != "channel" && svc.backend_kind != "onebot_webui") continue;
            if (svc.kind != "systemd_user" || svc.unit.empty()) continue;
            if (!is_systemd_unit_active(svc.unit)) continue;
            auto res = noema::process::run_capture({
                .executable = "systemctl",
                .args = {"--user", "restart", svc.unit},
            });
            if (res && res->exit_code == 0) ok_items.push_back(svc.unit);
            else err_items.push_back(svc.unit + ": " + process_error_text(res));
        }
    }

    if (!ok_items.empty()) {
        out.restarted = true;
        out.detail = "已重启 " + join_strings(ok_items, ", ");
    }
    if (!err_items.empty()) {
        if (!out.detail.empty()) out.detail += "；";
        out.detail += "重启失败: " + join_strings(err_items, ", ");
    }
    if (out.detail.empty()) {
        out.detail = "没有需要重启的运行中服务";
    }
    return out;
}

void run_miyu_update(
    noema::model::VersionUpdateResult& result,
    const noema::model::AppConfig& cfg,
    const noema::model::VersionUpdateRequest& req,
    const std::string& cmd,
    const std::string& subos,
    const std::function<std::string()>& probe_core_version,
    const std::function<std::expected<std::string, std::string>()>& upgrade_core_override = {}) {
    bool has_cmd_miyu_im = std::ranges::any_of(cfg.services, [](const auto& s) {
        return s.id == "miyu_im" && s.kind == "command" && !s.restart_args.empty();
    });
    MiyuPkgSnapshot pkg_before{};
    if (req.upgrade_plugins || (req.restart_after_update && has_cmd_miyu_im)) {
        pkg_before = capture_miyu_pkg_snapshot(cmd, subos);
    }

    std::vector<std::size_t> active_indices;
    std::string skip_reason;
    if (req.restart_after_update) {
        for (std::size_t i = 0; i < cfg.services.size(); ++i) {
            const auto& svc = cfg.services[i];
            if (svc.id != "miyu_im") continue;
            if (svc.kind == "systemd_user" && !svc.unit.empty()) {
                if (is_systemd_unit_active(svc.unit)) active_indices.push_back(i);
            } else if (svc.kind == "command" && !svc.restart_args.empty()) {
                if (!pkg_before.ok) {
                    skip_reason = "未能确认 miyu_im 更新前运行状态，跳过重启";
                } else if (const auto* im = find_miyu_pkg(pkg_before, "im"); im && im->status == "running") {
                    active_indices.push_back(i);
                }
            }
        }
    }

    bool core_ok = true;
    bool core_updated = false;
    if (req.upgrade_core) {
        std::string core_out;
        if (upgrade_core_override) {
            auto up = upgrade_core_override();
            if (!up) {
                result.steps.push_back({.step = "core", .status = "error", .detail = up.error()});
                result.error = build_update_error_summary(result.steps);
                return;
            }
            core_out = std::move(*up);
        } else {
            auto up = noema::process::run_capture(miyu_run_spec(cmd, subos, "upgrade --yes", {"upgrade", "--yes"}));
            if (!up || up->exit_code != 0) {
                result.steps.push_back({.step = "core", .status = "error", .detail = process_error_text(up)});
                result.error = build_update_error_summary(result.steps);
                return;
            }
            core_out = std::move(up->stdout_text);
        }
        append_output(result.output, core_out);
        result.after_version = probe_core_version();
        bool before_empty = trim_pv(result.before_version).empty();
        bool after_empty = trim_pv(result.after_version).empty();
        core_updated = version_changed(result.before_version, result.after_version);
        if (before_empty || after_empty) {
            core_ok = false;
            std::string core_detail = (before_empty && after_empty)
                                          ? "未能确认更新前后版本"
                                          : (before_empty ? "未能确认更新前版本" : "未能确认更新后版本");
            result.steps.push_back({.step = "core", .status = "error", .detail = std::move(core_detail)});
        } else {
            std::string core_detail = core_updated
                                          ? (result.before_version + " -> " + result.after_version)
                                          : ("已是最新版本 " + result.after_version);
            result.steps.push_back({.step = "core", .status = core_updated ? "ok" : "unchanged", .detail = std::move(core_detail)});
        }
    } else {
        result.after_version = result.before_version;
        result.steps.push_back({.step = "core", .status = "skipped", .detail = "未请求升级主程序"});
    }

    bool plugins_ok = true;
    bool plugins_updated = false;
    bool im_updated = false;
    if (req.upgrade_plugins) {
        if (!pkg_before.ok) {
            plugins_ok = false;
            result.steps.push_back({.step = "plugin_index", .status = "skipped", .detail = "无法读取更新前插件列表，已跳过"});
            result.steps.push_back({.step = "plugins", .status = "error", .detail = "无法读取更新前插件列表: " + pkg_before.error});
        } else {
            bool index_ok = true;
            if (req.refresh_index) {
                auto idx = noema::process::run_capture(miyu_run_spec(cmd, subos, "pkg update --yes", {"pkg", "update", "--yes"}));
                if (!idx || idx->exit_code != 0) {
                    index_ok = plugins_ok = false;
                    result.steps.push_back({.step = "plugin_index", .status = "error", .detail = process_error_text(idx)});
                    result.steps.push_back({.step = "plugins", .status = "skipped", .detail = "索引刷新失败，已跳过插件升级"});
                } else {
                    append_output(result.output, idx->stdout_text);
                    append_output(result.output, idx->stderr_text);
                    result.steps.push_back({.step = "plugin_index", .status = "ok", .detail = "索引已刷新"});
                }
            } else {
                result.steps.push_back({.step = "plugin_index", .status = "skipped", .detail = "未请求刷新插件索引"});
            }
            if (index_ok) {
                auto pkg = noema::process::run_capture(miyu_run_spec(cmd, subos, "pkg upgrade --yes", {"pkg", "upgrade", "--yes"}));
                if (!pkg || pkg->exit_code != 0) {
                    plugins_ok = false;
                    result.steps.push_back({.step = "plugins", .status = "error", .detail = process_error_text(pkg)});
                } else {
                    append_output(result.output, pkg->stdout_text);
                    append_output(result.output, pkg->stderr_text);
                    auto pkg_after = capture_miyu_pkg_snapshot(cmd, subos);
                    if (!pkg_after.ok) {
                        plugins_ok = false;
                        result.steps.push_back({.step = "plugins", .status = "error", .detail = "无法读取更新后插件列表: " + pkg_after.error});
                    } else {
                        auto upgraded = diff_miyu_pkg_versions(pkg_before, pkg_after, im_updated);
                        plugins_updated = !upgraded.empty();
                        result.steps.push_back({.step = "plugins",
                                                .status = plugins_updated ? "ok" : "unchanged",
                                                .detail = plugins_updated ? join_strings(upgraded, "; ") : "插件版本未变化"});
                    }
                }
            }
        }
    }

    result.updated = core_updated || plugins_updated;
    bool should_restart = core_updated || im_updated;
    bool restart_ok = true;
    if (!req.restart_after_update) {
        result.restart_detail = "已关闭更新后自动重启";
        result.steps.push_back({.step = "restart", .status = "skipped", .detail = result.restart_detail});
    } else if (!should_restart) {
        result.restart_detail = plugins_updated ? "仅非 IM 插件更新，无需重启 miyu_im" : "未确认有更新，跳过重启";
        result.steps.push_back({.step = "restart", .status = "skipped", .detail = result.restart_detail});
    } else {
        std::vector<std::string> ok_items;
        std::vector<std::string> err_items;
        for (std::size_t idx : active_indices) {
            const auto& svc = cfg.services[idx];
            if (svc.kind == "systemd_user" && !svc.unit.empty()) {
                auto res = noema::process::run_capture({
                    .executable = "systemctl",
                    .args = {"--user", "restart", svc.unit},
                });
                if (res && res->exit_code == 0) ok_items.push_back(svc.unit);
                else err_items.push_back(svc.unit + ": " + process_error_text(res));
            } else if (svc.kind == "command" && !svc.restart_args.empty()) {
                auto res = noema::process::run_capture(service_command_spec(svc, svc.restart_args));
                if (res && res->exit_code == 0) ok_items.push_back(svc.id);
                else err_items.push_back(svc.id + ": " + process_error_text(res));
            }
        }
        result.restarted = !ok_items.empty();
        restart_ok = err_items.empty();
        if (!ok_items.empty()) result.restart_detail = "已重启 " + join_strings(ok_items, ", ");
        if (!err_items.empty()) {
            if (!result.restart_detail.empty()) result.restart_detail += "；";
            result.restart_detail += "重启失败: " + join_strings(err_items, ", ");
        }
        if (result.restart_detail.empty()) {
            result.restart_detail = skip_reason.empty() ? "没有需要重启的运行中服务" : skip_reason;
        }
        result.steps.push_back({.step = "restart",
                                .status = !restart_ok ? "error" : (result.restarted ? "ok" : "skipped"),
                                .detail = result.restart_detail});
    }

    result.ok = core_ok && plugins_ok && restart_ok;
    if (!result.ok) {
        result.error = build_update_error_summary(result.steps);
    }
}

}  // namespace noema::server::detail

module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;

namespace noema::server::detail {

std::string trim_pv(std::string_view s);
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

namespace {

bool is_systemd_unit_active(const std::string& unit) {
    if (unit.empty()) return false;
    auto act = noema::process::run_capture({
        .executable = "systemctl",
        .args = {"--user", "is-active", unit},
    });
    return act && act->exit_code == 0 && trim_pv(act->stdout_text) == "active";
}

noema::process::RunSpec service_restart_spec(const noema::model::ManagedServiceConfig& svc) {
    if (!svc.subos_name.empty()) {
        std::string shell_cmd = svc.command.empty() ? "\"$HOME/.local/bin/miyu\"" : svc.command;
        for (const auto& arg : svc.restart_args) {
            shell_cmd.push_back(' ');
            shell_cmd.append(arg);
        }
        return noema::subos::resolve_run_spec(
            noema::subos::wrap_exec_spec(svc.subos_name, "sh", {"-c", std::move(shell_cmd)}));
    }
    std::string exe = svc.command.empty() ? find_host_binary("miyu") : svc.command;
    return {.executable = std::move(exe), .args = svc.restart_args};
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
            std::string err = !sched ? sched.error() : trim_pv(sched->stderr_text.empty() ? sched->stdout_text : sched->stderr_text);
            out.detail = "安排重启 noema.service 失败: " + err;
        }
        return out;
    }

    if (component_id == "miyu") {
        for (const auto& svc : cfg.services) {
            if (svc.id != "miyu_im" && svc.role != "native_agent") continue;
            if (svc.kind == "systemd_user" && !svc.unit.empty()) {
                if (!is_systemd_unit_active(svc.unit)) continue;
                auto res = noema::process::run_capture({
                    .executable = "systemctl",
                    .args = {"--user", "restart", svc.unit},
                });
                if (res && res->exit_code == 0) ok_items.push_back(svc.unit);
                else err_items.push_back(svc.unit + ": " + (!res ? res.error() : trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text)));
            } else if (!svc.restart_args.empty()) {
                auto res = noema::process::run_capture(service_restart_spec(svc));
                if (res && res->exit_code == 0) ok_items.push_back(svc.id);
                else err_items.push_back(svc.id + ": " + (!res ? res.error() : trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text)));
            }
        }
    } else if (component_id == "deepsuki") {
        for (const auto& svc : cfg.services) {
            if (svc.role != "channel" && svc.backend_kind != "onebot_webui") continue;
            if (svc.kind != "systemd_user" || svc.unit.empty()) continue;
            if (!is_systemd_unit_active(svc.unit)) continue;
            auto res = noema::process::run_capture({
                .executable = "systemctl",
                .args = {"--user", "restart", svc.unit},
            });
            if (res && res->exit_code == 0) ok_items.push_back(svc.unit);
            else err_items.push_back(svc.unit + ": " + (!res ? res.error() : trim_pv(res->stderr_text.empty() ? res->stdout_text : res->stderr_text)));
        }
    }

    auto join_vec = [](const std::vector<std::string>& items) {
        std::string s;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (i > 0) s += ", ";
            s += items[i];
        }
        return s;
    };
    if (!ok_items.empty()) {
        out.restarted = true;
        out.detail = "已重启 " + join_vec(ok_items);
    }
    if (!err_items.empty()) {
        if (!out.detail.empty()) out.detail += "；";
        out.detail += "重启失败: " + join_vec(err_items);
    }
    if (out.detail.empty()) {
        out.detail = "没有需要重启的运行中服务";
    }
    return out;
}

}  // namespace noema::server::detail

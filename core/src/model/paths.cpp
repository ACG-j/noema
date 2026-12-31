module noema.model;

import std;
import mcpplibs.os.dirs;
import mcpplibs.os.env;

namespace noema::model {

namespace {

std::optional<std::string> non_empty_env(std::string_view name) {
    auto value = mcpplibs::os::env::get(name);
    if (!value || value->empty()) {
        return std::nullopt;
    }
    return value;
}

bool is_valid_web_dist(const std::filesystem::path& dir) {
    std::error_code ec;
    return !dir.empty() && std::filesystem::is_regular_file(dir / "index.html", ec);
}

std::filesystem::path normalize_existing_dir(const std::filesystem::path& dir) {
    std::error_code ec;
    auto resolved = std::filesystem::weakly_canonical(dir, ec);
    return ec ? dir : resolved;
}

std::optional<std::filesystem::path> find_xlings_web_dist(const std::filesystem::path& xlings_home) {
    std::filesystem::path pkg_root = xlings_home / "data" / "xpkgs" / "acg-j-x-noema";
    std::error_code ec;
    if (!std::filesystem::is_directory(pkg_root, ec)) {
        return std::nullopt;
    }
    std::vector<std::filesystem::path> versions;
    for (const auto& entry : std::filesystem::directory_iterator(pkg_root, ec)) {
        if (ec) break;
        if (!entry.is_directory(ec)) continue;
        std::filesystem::path candidate = entry.path() / "web" / "dist";
        if (is_valid_web_dist(candidate)) {
            versions.push_back(std::move(candidate));
        }
    }
    if (versions.empty()) {
        return std::nullopt;
    }
    std::ranges::sort(versions);
    return normalize_existing_dir(versions.back());
}

}  // namespace

std::filesystem::path expand_home_path(std::string_view raw) {
    if (raw == "~") {
        if (auto home = mcpplibs::os::dirs::home()) {
            return *home;
        }
    }
    if (raw.starts_with("~/") || raw.starts_with("~\\")) {
        if (auto home = mcpplibs::os::dirs::home()) {
            return *home / raw.substr(2);
        }
    }
    return std::filesystem::path{raw};
}

std::filesystem::path xlings_home_dir() {
    if (auto xlings_home = non_empty_env("XLINGS_HOME")) {
        return std::filesystem::path{*xlings_home};
    }
    if (auto home = mcpplibs::os::dirs::home()) {
        return *home / ".xlings";
    }
    return {};
}

std::filesystem::path default_user_config_path() {
    if (auto cfg = mcpplibs::os::dirs::config()) {
        return *cfg / "noema" / "config.json";
    }
    return "config/noema.json";
}

std::filesystem::path default_user_state_dir() {
    if (auto state = mcpplibs::os::dirs::state()) {
        return *state / "noema";
    }
    return ".";
}

std::filesystem::path detect_web_dist_dir(std::string_view argv0) {
    const std::vector<std::filesystem::path> local_candidates{
        "apps/web/dist",
        "web/dist",
    };
    for (const auto& dir : local_candidates) {
        if (is_valid_web_dist(dir)) {
            return normalize_existing_dir(dir);
        }
    }

    std::filesystem::path exe_path;
    if (auto img = mcpplibs::os::env::image(); img && !img->empty()) {
        exe_path = *img;
    } else if (!argv0.empty()) {
        exe_path = std::filesystem::path{argv0};
    }
    if (exe_path.has_parent_path()) {
        std::error_code ec;
        auto exe_dir = std::filesystem::weakly_canonical(exe_path.parent_path(), ec);
        if (!ec) {
            for (const auto& rel : {std::filesystem::path{"web/dist"},
                                    std::filesystem::path{"../web/dist"},
                                    std::filesystem::path{"../apps/web/dist"}}) {
                auto candidate = exe_dir / rel;
                if (is_valid_web_dist(candidate)) {
                    return candidate;
                }
            }
        }
    }

    if (auto xh = xlings_home_dir(); !xh.empty()) {
        if (auto found = find_xlings_web_dist(xh)) {
            return *found;
        }
    }
    return "apps/web/dist";
}

std::filesystem::path resolve_config_path(std::string_view explicit_path) {
    if (!explicit_path.empty()) {
        return std::filesystem::path{explicit_path};
    }
    std::error_code ec;
    if (std::filesystem::exists("config/noema.json", ec)) {
        return "config/noema.json";
    }
    auto user_cfg = default_user_config_path();
    if (std::filesystem::exists(user_cfg, ec)) {
        return user_cfg;
    }
    if (std::filesystem::exists("config/noema.example.json", ec)) {
        return "config/noema.example.json";
    }
    return {};
}

AppConfig make_default_config(std::string_view argv0) {
    auto cfg_path = default_user_config_path();
    auto state_dir = default_user_state_dir();
    return AppConfig{
        .listen_host = "127.0.0.1",
        .listen_port = 8787,
        .web_dist_dir = detect_web_dist_dir(argv0).string(),
        .personas_dir = (cfg_path.parent_path() / "personas").string(),
        .sessions_file = (state_dir / "sessions.json").string(),
    };
}

}  // namespace noema::model

module noema.server;

import std;

namespace noema::server {

RouteMatch parse_request_target(std::string_view target) {
    RouteMatch match{};
    std::string_view path = target;
    if (auto q = target.find('?'); q != std::string_view::npos) {
        path = target.substr(0, q);
        match.query = std::string{target.substr(q + 1)};
    }
    while (!path.empty()) {
        if (path.front() == '/') {
            path.remove_prefix(1);
            continue;
        }
        auto slash = path.find('/');
        auto part = slash == std::string_view::npos ? path : path.substr(0, slash);
        if (!part.empty()) {
            match.segments.emplace_back(part);
        }
        if (slash == std::string_view::npos) {
            break;
        }
        path.remove_prefix(slash + 1);
    }
    return match;
}

std::string mime_type_for_extension(std::string_view ext) {
    if (ext == ".html" || ext == ".htm") return "text/html; charset=utf-8";
    if (ext == ".js" || ext == ".mjs") return "application/javascript; charset=utf-8";
    if (ext == ".css") return "text/css; charset=utf-8";
    if (ext == ".json") return "application/json; charset=utf-8";
    if (ext == ".svg") return "image/svg+xml";
    if (ext == ".png") return "image/png";
    if (ext == ".ico") return "image/x-icon";
    return "application/octet-stream";
}

std::expected<HttpResponseData, std::string> load_static_asset(
    const std::filesystem::path& dist_root,
    std::string_view request_target) {
    if (request_target.contains("..")) {
        return std::unexpected("invalid path traversal in request target");
    }

    std::string_view clean = request_target;
    if (auto q = clean.find('?'); q != std::string_view::npos) {
        clean = clean.substr(0, q);
    }
    if (clean.empty() || clean == "/") {
        clean = "/index.html";
    }
    if (!clean.empty() && clean.front() == '/') {
        clean.remove_prefix(1);
    }

    std::filesystem::path candidate = dist_root / std::filesystem::path{clean};
    if (!std::filesystem::exists(candidate) || std::filesystem::is_directory(candidate)) {
        candidate = dist_root / "index.html";
        if (!std::filesystem::exists(candidate)) {
            return std::unexpected("static asset not found: " + candidate.string());
        }
    }

    std::ifstream ifs(candidate, std::ios::binary);
    if (!ifs) {
        return std::unexpected("failed to open static asset: " + candidate.string());
    }
    std::string content((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    return HttpResponseData{
        .status = 200,
        .content_type = mime_type_for_extension(candidate.extension().string()),
        .body = std::move(content),
    };
}

}  // namespace noema::server

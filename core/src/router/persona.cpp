module noema.router;

import std;

namespace noema::router {

std::expected<std::string, std::string> load_persona_file(const std::filesystem::path& path) {
    if (path.empty()) {
        return std::string{};
    }
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) {
        return std::unexpected("failed to read persona file: " + path.string());
    }
    return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
}

std::expected<void, std::string> save_persona_file(const std::filesystem::path& path, std::string_view content) {
    if (path.has_parent_path()) {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
    if (!ofs) {
        return std::unexpected("failed to write persona file: " + path.string());
    }
    ofs << content;
    return {};
}

}  // namespace noema::router

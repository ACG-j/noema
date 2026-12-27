module noema.router;

import std;
import noema.model;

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
    return noema::model::write_file_atomic(path, content);
}

}  // namespace noema::router

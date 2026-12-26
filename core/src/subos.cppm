export module noema.subos;

import std;
import noema.process;

export namespace noema::subos {

struct SubOsSpec {
    std::string name{};
    std::filesystem::path project_dir{"."};
    std::string sandbox{"private"};
};

class Manager {
public:
    explicit Manager(std::string xlings_bin = "xlings");

    [[nodiscard]] bool is_available() const;
    [[nodiscard]] std::expected<std::string, std::string> version() const;
    [[nodiscard]] std::expected<std::string, std::string> list_raw_json(
        const std::filesystem::path& project_dir = ".") const;

    [[nodiscard]] noema::process::RunSpec build_exec_spec(
        std::string_view subos_name,
        std::string_view inner_command,
        const std::vector<std::string>& inner_args,
        const std::filesystem::path& project_dir = ".") const;

    [[nodiscard]] std::expected<noema::process::RunResult, std::string> exec_capture(
        std::string_view subos_name,
        std::string_view inner_command,
        const std::vector<std::string>& inner_args,
        const std::filesystem::path& project_dir = ".") const;

    [[nodiscard]] std::uint16_t allocate_local_port(std::uint16_t start_port = 3001) const;

private:
    std::string xlings_bin_;
};

}  // namespace noema::subos

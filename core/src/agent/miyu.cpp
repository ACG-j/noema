module noema.agent;

import std;
import noema.model;
import noema.process;
import mcpplibs.mwrap.glaze;

namespace noema::agent {

namespace {

std::string_view trim_view(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) {
        s.remove_prefix(1);
    }
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) {
        s.remove_suffix(1);
    }
    return s;
}

const glz::generic* field_ptr(const glz::generic::object_t& obj, std::string_view key) {
    auto it = obj.find(std::string{key});
    return it == obj.end() ? nullptr : &it->second;
}

std::string field_string(const glz::generic::object_t& obj, std::string_view key) {
    const auto* val = field_ptr(obj, key);
    return (val && val->is_string()) ? val->get_string() : std::string{};
}

class MiyuForwardDriver final : public Driver {
public:
    explicit MiyuForwardDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "miyu_forward"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        (void)ctx;
        std::string bin = config_.command.empty() ? "miyu" : config_.command;
        std::vector<std::string> args{"im", "status"};
        if (!config_.subos_name.empty()) {
            std::vector<std::string> wrapped{"subos", "exec", config_.subos_name, "--", bin};
            wrapped.insert(wrapped.end(), args.begin(), args.end());
            return noema::process::RunSpec{.executable = "xlings", .args = std::move(wrapped)};
        }
        return noema::process::RunSpec{.executable = std::move(bin), .args = std::move(args)};
    }

    std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) override {
        (void)ctx;
        return std::unexpected(
            "miyu_forward uses transparent channel WebSocket forwarding via noema.runtime::Dispatcher");
    }

private:
    noema::model::AgentConfig config_;
};

class MiyuCliDriver final : public Driver {
public:
    explicit MiyuCliDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "miyu_cli"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        std::vector<std::string> args{
            "ask",
            "--format",
            "json",
            "--from",
            "noema",
        };
        if (!ctx.session_id.empty()) {
            args.emplace_back("-s");
            args.push_back(ctx.session_id);
        } else if (!config_.persona_name.empty()) {
            args.emplace_back("--persona");
            args.push_back(config_.persona_name);
        }
        args.push_back(ctx.message.text);

        std::string bin = config_.command.empty() ? "miyu" : config_.command;
        if (!config_.subos_name.empty()) {
            std::vector<std::string> wrapped{"subos", "exec", config_.subos_name, "--", bin};
            wrapped.insert(wrapped.end(), args.begin(), args.end());
            return noema::process::RunSpec{.executable = "xlings", .args = std::move(wrapped)};
        }
        return noema::process::RunSpec{.executable = std::move(bin), .args = std::move(args)};
    }

    std::expected<InvokeReply, std::string> invoke(const InvokeContext& ctx) override {
        auto res = noema::process::run_capture(build_command(ctx));
        if (!res) {
            return std::unexpected(res.error());
        }
        if (res->exit_code != 0) {
            auto parsed = parse_miyu_json_output(res->stdout_text, ctx.session_id);
            if (!parsed) {
                std::string detail = res->stderr_text.empty() ? parsed.error() : res->stderr_text;
                return std::unexpected("miyu exited with code " + std::to_string(res->exit_code) + ": " + detail);
            }
            // Exit code 4 means turn ended with skipped confirmation steps; still return reply if present.
            if (res->exit_code == 4) {
                return parsed;
            }
            return std::unexpected("miyu exited with code " + std::to_string(res->exit_code) + ": " +
                                   res->stderr_text);
        }
        return parse_miyu_json_output(res->stdout_text, ctx.session_id);
    }

private:
    noema::model::AgentConfig config_;
};

}  // namespace

std::expected<InvokeReply, std::string> parse_miyu_json_output(
    std::string_view stdout_text,
    std::string_view fallback_session_id) {
    auto trimmed = trim_view(stdout_text);
    if (trimmed.empty()) {
        return std::unexpected("miyu CLI produced empty stdout");
    }

    glz::generic doc{};
    auto ec = glz::read_json(doc, trimmed);
    if (ec) {
        bool parsed_line = false;
        std::size_t end = trimmed.size();
        while (end > 0) {
            auto nl = trimmed.rfind('\n', end - 1);
            std::size_t start = nl == std::string_view::npos ? 0 : nl + 1;
            auto line = trim_view(trimmed.substr(start, end - start));
            if (!line.empty() && line.front() == '{') {
                glz::generic candidate{};
                if (!glz::read_json(candidate, line)) {
                    doc = std::move(candidate);
                    parsed_line = true;
                    break;
                }
            }
            if (nl == std::string_view::npos) break;
            end = nl;
        }
        if (!parsed_line) {
            return std::unexpected("failed to parse miyu JSON output: " + glz::format_error(ec, trimmed));
        }
    }

    if (!doc.is_object()) {
        return std::unexpected("miyu JSON output is not an object");
    }

    const auto& obj = doc.get_object();
    std::string sid = field_string(obj, "session");
    if (sid.empty()) {
        sid = std::string{fallback_session_id};
    }

    if (const auto* err_val = field_ptr(obj, "error")) {
        if (err_val->is_object()) {
            const auto& err_obj = err_val->get_object();
            std::string cls = field_string(err_obj, "class");
            std::string msg = field_string(err_obj, "message");
            if (!cls.empty() && !msg.empty()) {
                return std::unexpected(cls + ": " + msg);
            }
            if (!msg.empty()) {
                return std::unexpected(std::move(msg));
            }
            return std::unexpected("miyu returned an error object");
        }
        if (err_val->is_string() && !err_val->get_string().empty()) {
            return std::unexpected(err_val->get_string());
        }
    }

    std::vector<std::string> texts;
    if (const auto* turns_val = field_ptr(obj, "turns"); turns_val && turns_val->is_array()) {
        for (const auto& turn : turns_val->get_array()) {
            if (!turn.is_object()) continue;
            auto piece = trim_view(field_string(turn.get_object(), "text"));
            if (!piece.empty()) {
                texts.emplace_back(piece);
            }
        }
    }

    if (texts.empty()) {
        if (auto direct = trim_view(field_string(obj, "text")); !direct.empty()) {
            texts.emplace_back(direct);
        }
    }

    if (texts.empty()) {
        return std::unexpected("miyu JSON response contained no reply text");
    }

    std::string combined;
    for (std::size_t i = 0; i < texts.size(); ++i) {
        if (i > 0) combined.append("\n\n");
        combined.append(texts[i]);
    }

    return InvokeReply{
        .text = std::move(combined),
        .session_id = std::move(sid),
    };
}

std::unique_ptr<Driver> make_miyu_driver(noema::model::AgentConfig config) {
    return std::make_unique<MiyuForwardDriver>(std::move(config));
}

std::unique_ptr<Driver> make_miyu_cli_driver(noema::model::AgentConfig config) {
    return std::make_unique<MiyuCliDriver>(std::move(config));
}

}  // namespace noema::agent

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

bool field_bool(const glz::generic::object_t& obj, std::string_view key) {
    const auto* val = field_ptr(obj, key);
    return (val && val->is_boolean()) ? val->get_boolean() : false;
}

std::expected<InvokeReply, std::string> extract_claude_object(
    const glz::generic::object_t& obj,
    std::string_view fallback_session_id) {
    std::string sid = field_string(obj, "session_id");
    if (sid.empty()) {
        sid = std::string{fallback_session_id};
    }

    std::string result_text = field_string(obj, "result");
    if (field_bool(obj, "is_error")) {
        std::string err = result_text.empty() ? field_string(obj, "error") : result_text;
        if (err.empty()) {
            err = "claude CLI returned is_error=true";
        }
        return std::unexpected(std::move(err));
    }

    if (result_text.empty()) {
        return std::unexpected("claude JSON response missing 'result' text");
    }

    return InvokeReply{
        .text = std::move(result_text),
        .session_id = std::move(sid),
    };
}

class ClaudeCliDriver final : public Driver {
public:
    explicit ClaudeCliDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "claude_cli"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        std::vector<std::string> args{
            "-p",
            ctx.message.text,
            "--output-format",
            "json",
        };
        if (!ctx.system_prompt.empty()) {
            args.emplace_back("--system-prompt");
            args.push_back(ctx.system_prompt);
        }
        if (!ctx.session_id.empty()) {
            args.emplace_back("--resume");
            args.push_back(ctx.session_id);
        }
        std::string bin = config_.command.empty() ? "claude" : config_.command;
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
            return std::unexpected("claude exited with code " + std::to_string(res->exit_code) + ": " +
                                   res->stderr_text);
        }
        return parse_claude_json_output(res->stdout_text, ctx.session_id);
    }

private:
    noema::model::AgentConfig config_;
};

}  // namespace

std::expected<InvokeReply, std::string> parse_claude_json_output(
    std::string_view stdout_text,
    std::string_view fallback_session_id) {
    auto trimmed = trim_view(stdout_text);
    if (trimmed.empty()) {
        return std::unexpected("claude CLI produced empty stdout");
    }

    glz::generic doc{};
    auto ec = glz::read_json(doc, trimmed);
    if (ec) {
        // Fallback: scan from the last line in case stderr/startup logs leaked into stdout.
        bool parsed_line = false;
        std::size_t end = trimmed.size();
        while (end > 0) {
            auto nl = trimmed.rfind('\n', end - 1);
            std::size_t start = nl == std::string_view::npos ? 0 : nl + 1;
            auto line = trim_view(trimmed.substr(start, end - start));
            if (!line.empty() && (line.front() == '{' || line.front() == '[')) {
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
            return std::unexpected("failed to parse claude JSON output: " + glz::format_error(ec, trimmed));
        }
    }

    if (doc.is_object()) {
        return extract_claude_object(doc.get_object(), fallback_session_id);
    }

    if (doc.is_array()) {
        std::string discovered_sid{fallback_session_id};
        const glz::generic::object_t* result_obj = nullptr;
        for (const auto& elem : doc.get_array()) {
            if (!elem.is_object()) continue;
            const auto& obj = elem.get_object();
            if (auto sid = field_string(obj, "session_id"); !sid.empty()) {
                discovered_sid = std::move(sid);
            }
            if (field_string(obj, "type") == "result" || field_ptr(obj, "result") != nullptr) {
                result_obj = &obj;
            }
        }
        if (result_obj != nullptr) {
            return extract_claude_object(*result_obj, discovered_sid);
        }
        return std::unexpected("claude JSON array contained no result event");
    }

    return std::unexpected("claude JSON output is neither object nor array");
}

std::unique_ptr<Driver> make_claude_driver(noema::model::AgentConfig config) {
    return std::make_unique<ClaudeCliDriver>(std::move(config));
}

}  // namespace noema::agent

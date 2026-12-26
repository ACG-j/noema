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

std::string extract_item_text(const glz::generic::object_t& item) {
    if (auto direct = field_string(item, "text"); !direct.empty()) {
        return direct;
    }
    const auto* content = field_ptr(item, "content");
    if (!content || !content->is_array()) {
        return {};
    }
    std::string combined;
    for (const auto& part : content->get_array()) {
        if (!part.is_object()) continue;
        auto text = field_string(part.get_object(), "text");
        if (!text.empty()) {
            if (!combined.empty()) combined.push_back('\n');
            combined.append(text);
        }
    }
    return combined;
}

class CodexCliDriver final : public Driver {
public:
    explicit CodexCliDriver(noema::model::AgentConfig config) : config_(std::move(config)) {}

    std::string_view kind() const noexcept override { return "codex_cli"; }

    noema::process::RunSpec build_command(const InvokeContext& ctx) const override {
        std::vector<std::string> args{"exec"};
        if (!ctx.session_id.empty()) {
            args.emplace_back("resume");
            args.push_back(ctx.session_id);
        }
        args.emplace_back("--json");
        if (!ctx.system_prompt.empty()) {
            args.emplace_back("-c");
            args.push_back("developer_instructions=" + ctx.system_prompt);
        }
        args.push_back(ctx.message.text);

        std::string bin = config_.command.empty() ? "codex" : config_.command;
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
            return std::unexpected("codex exited with code " + std::to_string(res->exit_code) + ": " +
                                   res->stderr_text);
        }
        return parse_codex_jsonl_output(res->stdout_text, ctx.session_id);
    }

private:
    noema::model::AgentConfig config_;
};

}  // namespace

std::expected<InvokeReply, std::string> parse_codex_jsonl_output(
    std::string_view stdout_text,
    std::string_view fallback_session_id) {
    if (trim_view(stdout_text).empty()) {
        return std::unexpected("codex CLI produced empty stdout");
    }

    std::string session_id{fallback_session_id};
    std::vector<std::string> messages;
    std::string last_error;
    std::size_t parsed_events = 0;

    std::size_t pos = 0;
    while (pos <= stdout_text.size()) {
        auto nl = stdout_text.find('\n', pos);
        auto raw_line = nl == std::string_view::npos ? stdout_text.substr(pos) : stdout_text.substr(pos, nl - pos);
        auto line = trim_view(raw_line);

        if (!line.empty() && line.front() == '{') {
            glz::generic ev{};
            if (!glz::read_json(ev, line) && ev.is_object()) {
                ++parsed_events;
                const auto& obj = ev.get_object();

                if (auto tid = field_string(obj, "thread_id"); !tid.empty()) {
                    session_id = std::move(tid);
                } else if (auto sid = field_string(obj, "session_id"); !sid.empty()) {
                    session_id = std::move(sid);
                }

                std::string ev_type = field_string(obj, "type");
                if (ev_type == "item.completed") {
                    if (const auto* item_val = field_ptr(obj, "item"); item_val && item_val->is_object()) {
                        const auto& item = item_val->get_object();
                        std::string item_type = field_string(item, "type");
                        if (item_type == "agent_message" ||
                            (item_type == "message" && field_string(item, "role") == "assistant")) {
                            auto text = extract_item_text(item);
                            if (!text.empty()) {
                                messages.push_back(std::move(text));
                            }
                        }
                    }
                } else if (ev_type == "error") {
                    if (auto msg = field_string(obj, "message"); !msg.empty()) {
                        last_error = std::move(msg);
                    }
                } else if (ev_type == "turn.failed") {
                    if (const auto* err_val = field_ptr(obj, "error"); err_val && err_val->is_object()) {
                        if (auto msg = field_string(err_val->get_object(), "message"); !msg.empty()) {
                            last_error = std::move(msg);
                        }
                    }
                    if (last_error.empty()) {
                        last_error = "codex turn failed";
                    }
                }
            }
        }

        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }

    if (parsed_events == 0) {
        return std::unexpected("failed to parse any JSONL events from codex output");
    }

    if (messages.empty()) {
        if (!last_error.empty()) {
            return std::unexpected(std::move(last_error));
        }
        return std::unexpected("codex JSONL output contained no agent_message");
    }

    std::string combined;
    for (std::size_t i = 0; i < messages.size(); ++i) {
        if (i > 0) combined.append("\n\n");
        combined.append(messages[i]);
    }
    return InvokeReply{
        .text = std::move(combined),
        .session_id = std::move(session_id),
    };
}

std::unique_ptr<Driver> make_codex_driver(noema::model::AgentConfig config) {
    return std::make_unique<CodexCliDriver>(std::move(config));
}

}  // namespace noema::agent

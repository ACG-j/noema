module noema.runtime;

import std;
import noema.model;

namespace noema::runtime {

namespace {

bool is_ascii_space(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

bool is_word_char(char c) noexcept {
    auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

std::string_view trim_ascii(std::string_view s) noexcept {
    while (!s.empty() && is_ascii_space(s.front())) s.remove_prefix(1);
    while (!s.empty() && is_ascii_space(s.back())) s.remove_suffix(1);
    return s;
}

std::string_view trim_left_ascii(std::string_view s) noexcept {
    while (!s.empty() && is_ascii_space(s.front())) s.remove_prefix(1);
    return s;
}

std::string_view trim_right_newlines(std::string_view s) noexcept {
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

bool iequals_ascii(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        auto ca = static_cast<unsigned char>(a[i]);
        auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) return false;
    }
    return true;
}

bool contains_exact(const std::vector<std::string>& list, std::string_view value) noexcept {
    return std::ranges::any_of(list, [&](const std::string& item) { return item == value; });
}

BuiltinCommand detect_builtin_command(std::string_view trimmed) noexcept {
    if (trimmed.empty() || trimmed.front() != '/') {
        return BuiltinCommand::none;
    }
    std::size_t end = 0;
    while (end < trimmed.size() && !is_ascii_space(trimmed[end])) {
        ++end;
    }
    auto cmd = trimmed.substr(0, end);
    if (iequals_ascii(cmd, "/new")) {
        return BuiltinCommand::reset_session;
    }
    if (iequals_ascii(cmd, "/status")) {
        return BuiltinCommand::status;
    }
    return BuiltinCommand::none;
}

std::optional<std::string> strip_matching_prefix(
    std::string_view trimmed,
    const std::vector<std::string>& prefixes) {
    std::size_t best_len = 0;
    bool matched = false;
    for (const auto& prefix : prefixes) {
        if (prefix.empty() || prefix.size() > trimmed.size()) continue;
        if (!trimmed.starts_with(prefix)) continue;
        if (trimmed.size() > prefix.size() && is_word_char(prefix.back()) && !is_ascii_space(trimmed[prefix.size()])) {
            continue;
        }
        if (!matched || prefix.size() > best_len) {
            matched = true;
            best_len = prefix.size();
        }
    }
    if (!matched) {
        return std::nullopt;
    }
    return std::string{trim_left_ascii(trimmed.substr(best_len))};
}

std::size_t utf8_char_width(unsigned char lead) noexcept {
    if ((lead & 0x80u) == 0u) return 1;
    if ((lead & 0xE0u) == 0xC0u) return 2;
    if ((lead & 0xF0u) == 0xE0u) return 3;
    if ((lead & 0xF8u) == 0xF0u) return 4;
    return 1;
}

std::size_t advance_utf8_chars(std::string_view text, std::size_t max_chars) noexcept {
    std::size_t pos = 0;
    std::size_t count = 0;
    while (pos < text.size() && count < max_chars) {
        std::size_t step = utf8_char_width(static_cast<unsigned char>(text[pos]));
        if (pos + step > text.size()) {
            pos = text.size();
            break;
        }
        pos += step;
        ++count;
    }
    return pos;
}

}  // namespace

PolicyDecision evaluate_inbound_policy(
    const noema::model::IncomingMessage& message,
    const noema::model::ChannelConfig& channel,
    bool global_require_mention) {
    if (message.chat_type == "group" && !channel.allow_groups.empty() &&
        !contains_exact(channel.allow_groups, message.chat_id)) {
        return PolicyDecision{.allowed = false, .skip_reason = "group_not_allowed"};
    }
    if (!channel.allow_users.empty() && !contains_exact(channel.allow_users, message.sender_id)) {
        return PolicyDecision{.allowed = false, .skip_reason = "user_not_allowed"};
    }

    auto trimmed = trim_ascii(message.text);
    if (trimmed.empty()) {
        return PolicyDecision{.allowed = false, .skip_reason = "empty_message"};
    }

    bool need_mention = global_require_mention || channel.require_mention_in_group;

    if (auto cmd = detect_builtin_command(trimmed); cmd != BuiltinCommand::none) {
        if (message.chat_type == "group" && need_mention && !message.mentioned_self) {
            return PolicyDecision{.allowed = false, .skip_reason = "mention_required"};
        }
        return PolicyDecision{
            .allowed = true,
            .command = cmd,
            .normalized_text = std::string{trimmed},
        };
    }

    bool has_prefixes = std::ranges::any_of(
        channel.trigger_prefixes,
        [](const std::string& p) { return !p.empty(); });
    auto stripped = has_prefixes ? strip_matching_prefix(trimmed, channel.trigger_prefixes) : std::nullopt;

    if (message.chat_type == "group") {
        if (need_mention && has_prefixes) {
            if (!message.mentioned_self && !stripped.has_value()) {
                return PolicyDecision{.allowed = false, .skip_reason = "mention_or_prefix_required"};
            }
        } else if (need_mention) {
            if (!message.mentioned_self) {
                return PolicyDecision{.allowed = false, .skip_reason = "mention_required"};
            }
        } else if (has_prefixes) {
            if (!stripped.has_value()) {
                return PolicyDecision{.allowed = false, .skip_reason = "prefix_required"};
            }
        }
    } else if (has_prefixes && !stripped.has_value()) {
        return PolicyDecision{.allowed = false, .skip_reason = "prefix_required"};
    }

    std::string final_text = stripped.has_value() ? std::move(*stripped) : std::string{trimmed};
    if (final_text.empty()) {
        return PolicyDecision{.allowed = false, .skip_reason = "empty_after_prefix"};
    }
    return PolicyDecision{
        .allowed = true,
        .command = BuiltinCommand::none,
        .normalized_text = std::move(final_text),
    };
}

std::vector<std::string> split_reply_chunks(std::string_view text, std::size_t max_chars) {
    std::vector<std::string> chunks;
    if (text.empty()) {
        return chunks;
    }
    if (max_chars == 0) {
        chunks.emplace_back(text);
        return chunks;
    }

    std::string_view remaining = text;
    while (!remaining.empty()) {
        std::size_t limit = advance_utf8_chars(remaining, max_chars);
        if (limit >= remaining.size()) {
            chunks.emplace_back(remaining);
            break;
        }

        std::string_view window = remaining.substr(0, limit);
        std::size_t min_para_or_line = limit / 3;
        std::size_t min_space = limit / 2;

        std::size_t cut = limit;
        std::size_t advance_to = limit;

        if (auto para = window.rfind("\n\n"); para != std::string_view::npos && para >= min_para_or_line) {
            cut = para;
            advance_to = para + 2;
            while (advance_to < remaining.size() &&
                   (remaining[advance_to] == '\n' || remaining[advance_to] == '\r')) {
                ++advance_to;
            }
        } else if (auto nl = window.rfind('\n'); nl != std::string_view::npos && nl >= min_para_or_line) {
            cut = nl;
            advance_to = nl + 1;
            while (advance_to < remaining.size() &&
                   (remaining[advance_to] == '\n' || remaining[advance_to] == '\r')) {
                ++advance_to;
            }
        } else if (auto sp = window.find_last_of(" \t"); sp != std::string_view::npos && sp >= min_space) {
            cut = sp;
            advance_to = sp + 1;
            while (advance_to < remaining.size() &&
                   (remaining[advance_to] == ' ' || remaining[advance_to] == '\t')) {
                ++advance_to;
            }
        }

        auto piece = trim_right_newlines(remaining.substr(0, cut));
        if (!piece.empty()) {
            chunks.emplace_back(piece);
        }
        if (advance_to == 0) {
            advance_to = limit;
        }
        remaining.remove_prefix(std::min(advance_to, remaining.size()));
    }
    return chunks;
}

std::string format_error_reply(std::string_view prefix, std::string_view raw_error, std::size_t max_chars) {
    std::string collapsed;
    collapsed.reserve(raw_error.size());
    bool prev_space = true;
    for (char c : raw_error) {
        if (is_ascii_space(c)) {
            if (!prev_space) {
                collapsed.push_back(' ');
                prev_space = true;
            }
        } else {
            collapsed.push_back(c);
            prev_space = false;
        }
    }
    while (!collapsed.empty() && collapsed.back() == ' ') {
        collapsed.pop_back();
    }
    if (collapsed.empty()) {
        collapsed = "agent invocation failed";
    }

    if (max_chars > 3) {
        std::size_t cut = advance_utf8_chars(collapsed, max_chars);
        if (cut < collapsed.size()) {
            std::size_t body_cut = advance_utf8_chars(collapsed, max_chars - 3);
            collapsed.resize(body_cut);
            collapsed.append("...");
        }
    }

    std::string out;
    out.reserve(prefix.size() + collapsed.size());
    out.append(prefix);
    out.append(collapsed);
    return out;
}

}  // namespace noema::runtime

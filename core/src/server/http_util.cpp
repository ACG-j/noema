module noema.server;

import std;

namespace noema::server::detail {

namespace {

std::atomic<std::uint64_t> g_req_seq{1};

constexpr char kHexDigits[] = "0123456789abcdef";

int hex_val(char c) noexcept {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

bool ascii_iequal(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

std::string strip_ansi(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        unsigned char c = static_cast<unsigned char>(text[i]);
        if (c == 0x1b && i + 1 < text.size() && text[i + 1] == '[') {
            i += 2;
            while (i < text.size()) {
                unsigned char seq = static_cast<unsigned char>(text[i]);
                if (seq >= 0x40 && seq <= 0x7e) break;
                ++i;
            }
            continue;
        }
        out.push_back(static_cast<char>(c));
    }
    return out;
}

void redact_key_value_pattern(std::string& text, std::string_view key, char delim_eq) {
    std::size_t pos = 0;
    while (pos < text.size()) {
        auto found = text.find(key, pos);
        if (found == std::string::npos) break;
        std::size_t val_start = found + key.size();
        if (val_start >= text.size() || text[val_start] != delim_eq) {
            pos = val_start;
            continue;
        }
        // Ensure match is on a key boundary (not substring of unrelated word).
        if (found > 0) {
            unsigned char prev = static_cast<unsigned char>(text[found - 1]);
            if (std::isalnum(prev) || prev == '_') {
                pos = val_start + 1;
                continue;
            }
        }
        ++val_start;
        while (val_start < text.size() && (text[val_start] == ' ' || text[val_start] == '\t')) {
            ++val_start;
        }
        if (val_start < text.size() && (text[val_start] == '"' || text[val_start] == '\'')) {
            char q = text[val_start++];
            auto end = text.find(q, val_start);
            if (end == std::string::npos) end = text.size();
            if (end > val_start) {
                text.replace(val_start, end - val_start, "[REDACTED]");
                pos = val_start + 10;
            } else {
                pos = end + 1;
            }
            continue;
        }
        std::size_t end = val_start;
        while (end < text.size()) {
            char ch = text[end];
            if (ch == '&' || ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
                ch == ';' || ch == ',' || ch == '"' || ch == '\'' || ch == ')' || ch == '}') {
                break;
            }
            ++end;
        }
        if (end > val_start) {
            text.replace(val_start, end - val_start, "[REDACTED]");
            pos = val_start + 10;
        } else {
            pos = end + 1;
        }
    }
}

void redact_bearer(std::string& text) {
    constexpr std::string_view kBearer = "Bearer ";
    std::size_t pos = 0;
    while (pos + kBearer.size() < text.size()) {
        bool matched = false;
        for (std::size_t i = pos; i + kBearer.size() <= text.size(); ++i) {
            if (ascii_iequal(std::string_view{text.data() + i, kBearer.size()}, kBearer)) {
                pos = i;
                matched = true;
                break;
            }
        }
        if (!matched) break;
        std::size_t val_start = pos + kBearer.size();
        while (val_start < text.size() && text[val_start] == ' ') ++val_start;
        std::size_t end = val_start;
        while (end < text.size()) {
            char ch = text[end];
            if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' ||
                ch == '"' || ch == '\'' || ch == ';' || ch == ',') {
                break;
            }
            ++end;
        }
        if (end > val_start) {
            text.replace(val_start, end - val_start, "[REDACTED]");
            pos = val_start + 10;
        } else {
            pos = end + 1;
        }
    }
}

}  // namespace

std::string percent_decode_util(std::string_view input) {
    std::string out;
    out.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] == '%' && i + 2 < input.size()) {
            int hi = hex_val(input[i + 1]);
            int lo = hex_val(input[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out.push_back(static_cast<char>((hi << 4) | lo));
                i += 2;
                continue;
            }
        }
        out.push_back(input[i]);
    }
    return out;
}

std::unordered_map<std::string, std::string> parse_query_params_util(std::string_view query) {
    std::unordered_map<std::string, std::string> params;
    while (!query.empty()) {
        auto amp = query.find('&');
        auto pair = amp == std::string_view::npos ? query : query.substr(0, amp);
        if (!pair.empty()) {
            auto eq = pair.find('=');
            if (eq == std::string_view::npos) {
                params[percent_decode_util(pair)] = {};
            } else {
                params[percent_decode_util(pair.substr(0, eq))] = percent_decode_util(pair.substr(eq + 1));
            }
        }
        if (amp == std::string_view::npos) break;
        query.remove_prefix(amp + 1);
    }
    return params;
}

std::string json_escape_safe(std::string_view raw) {
    auto cleaned = strip_ansi(raw);
    std::string out;
    out.reserve(cleaned.size() + 8);
    for (unsigned char c : cleaned) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\b': out.append("\\b"); break;
            case '\f': out.append("\\f"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default:
                if (c < 0x20) {
                    out.append("\\u00");
                    out.push_back(kHexDigits[(c >> 4) & 0x0f]);
                    out.push_back(kHexDigits[c & 0x0f]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    return out;
}

std::string redact_secrets(std::string_view text) {
    std::string out = strip_ansi(text);
    redact_bearer(out);
    for (std::string_view key : {"token", "api_token", "access_token", "password", "DEEPSUKI_WEBUI_PASSWORD"}) {
        redact_key_value_pattern(out, key, '=');
    }
    for (std::string_view key : {R"("api_token")", R"("access_token")", R"("password")", R"("DEEPSUKI_WEBUI_PASSWORD")"}) {
        redact_key_value_pattern(out, key, ':');
    }
    return out;
}

std::string make_request_id() {
    auto seq = g_req_seq.fetch_add(1, std::memory_order_relaxed);
    return "req-" + std::to_string(seq);
}

std::string format_iso_utc(std::int64_t epoch_ms) {
    auto secs = epoch_ms / 1000;
    auto ms = std::abs(epoch_ms % 1000);
    std::time_t tt = static_cast<std::time_t>(secs);
    std::tm utc_tm{};
    if (auto* p = std::gmtime(&tt)) {
        utc_tm = *p;
    }
    return std::format(
        "{:04d}-{:02d}-{:02d}T{:02d}:{:02d}:{:02d}.{:03d}Z",
        utc_tm.tm_year + 1900, utc_tm.tm_mon + 1, utc_tm.tm_mday,
        utc_tm.tm_hour, utc_tm.tm_min, utc_tm.tm_sec, ms);
}

HttpResponseData make_json_response(unsigned int status, std::string body) {
    return HttpResponseData{
        .status = status,
        .content_type = "application/json; charset=utf-8",
        .body = std::move(body),
    };
}

HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message,
    std::string_view request_id) {
    std::string body = R"({"error":")" + json_escape_safe(code) + "\"";
    if (!message.empty()) {
        body += R"(,"message":")" + json_escape_safe(redact_secrets(message)) + "\"";
    }
    if (!request_id.empty()) {
        body += R"(,"request_id":")" + json_escape_safe(request_id) + "\"";
    }
    body += "}";
    return HttpResponseData{
        .status = status,
        .content_type = "application/json; charset=utf-8",
        .body = std::move(body),
        .request_id = std::string{request_id},
    };
}

void append_rotated_log_line(
    const std::filesystem::path& path,
    std::size_t max_bytes,
    std::string_view line) {
    if (path.empty()) return;
    std::error_code ec;
    if (path.has_parent_path()) {
        std::filesystem::create_directories(path.parent_path(), ec);
        if (ec) return;
    }
    if (max_bytes > 0 && std::filesystem::exists(path, ec)) {
        auto sz = std::filesystem::file_size(path, ec);
        if (!ec && sz + line.size() + 1 > max_bytes) {
            std::filesystem::path rotated = path;
            rotated += ".1";
            std::filesystem::rename(path, rotated, ec);
        }
    }
    std::ofstream ofs(path, std::ios::binary | std::ios::app);
    if (!ofs) return;
    ofs.write(line.data(), static_cast<std::streamsize>(line.size()));
    ofs.put('\n');
}

std::string tail_text_file(const std::filesystem::path& path, std::size_t max_lines) {
    std::ifstream ifs(path, std::ios::binary);
    if (!ifs) return {};
    std::deque<std::string> ring;
    std::string line;
    while (std::getline(ifs, line)) {
        if (ring.size() >= max_lines) ring.pop_front();
        ring.push_back(std::move(line));
    }
    std::string out;
    for (const auto& l : ring) {
        out.append(l);
        out.push_back('\n');
    }
    return out;
}

bool contains_ci(std::string_view haystack, std::string_view needle) noexcept {
    if (needle.empty()) return true;
    if (needle.size() > haystack.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= haystack.size(); ++i) {
        if (ascii_iequal(haystack.substr(i, needle.size()), needle)) {
            return true;
        }
    }
    return false;
}

}  // namespace noema::server::detail

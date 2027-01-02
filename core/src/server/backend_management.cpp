module noema.server;

import std;
import noema.model;
import mcpplibs.mwrap.boost.asio;
import mcpplibs.mwrap.boost.beast;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

HttpResponseData make_json_response(unsigned int status, std::string body);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});

namespace {

namespace net = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
using tcp = net::ip::tcp;

std::string clean_mgmt_err(std::string_view raw) {
    if (auto idx = raw.find(" [system:"); idx != std::string_view::npos) return std::string{raw.substr(0, idx)};
    if (auto idx = raw.find(" [boost."); idx != std::string_view::npos) return std::string{raw.substr(0, idx)};
    return std::string{raw};
}

std::expected<std::pair<std::string, std::string>, std::string> parse_mgmt_url(std::string_view raw) {
    if (!raw.starts_with("http://")) return std::unexpected("backend_url must use http://");
    raw.remove_prefix(7);
    auto slash = raw.find('/');
    auto auth = slash == std::string_view::npos ? raw : raw.substr(0, slash);
    auto colon = auth.rfind(':');
    if (colon == std::string_view::npos || auth.find(']') != std::string_view::npos) {
        return std::pair{std::string{auth}, std::string{"80"}};
    }
    return std::pair{std::string{auth.substr(0, colon)}, std::string{auth.substr(colon + 1)}};
}

std::expected<std::string, std::string> read_env_token(const std::string& raw_path, std::string_view key) {
    if (raw_path.empty()) return std::unexpected("backend_env_file is not configured");
    std::ifstream ifs(noema::model::expand_home_path(raw_path), std::ios::binary);
    if (!ifs) return std::unexpected("failed to open backend_env_file");
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        auto eq = line.find('=');
        if (eq == std::string::npos || line.starts_with('#')) continue;
        std::string_view k{line.data(), eq};
        while (!k.empty() && (k.front() == ' ' || k.front() == '\t')) k.remove_prefix(1);
        while (!k.empty() && (k.back() == ' ' || k.back() == '\t')) k.remove_suffix(1);
        if (k == key) {
            std::string_view v{line.data() + eq + 1, line.size() - eq - 1};
            if (v.size() >= 2 && ((v.front() == '"' && v.back() == '"') || (v.front() == '\'' && v.back() == '\''))) {
                v = v.substr(1, v.size() - 2);
            }
            return std::string{v};
        }
    }
    return std::unexpected(std::string{"missing key "} + std::string{key} + " in backend_env_file");
}

struct MgmtReply {
    unsigned int status{0};
    std::string body{};
};

std::expected<MgmtReply, std::string> mgmt_http(
    const std::string& host,
    const std::string& port,
    http::verb verb,
    std::string_view path,
    std::string_view bearer,
    std::string_view body = {}) {
    try {
        net::io_context ioc{1};
        tcp::resolver resolver{ioc};
        beast::tcp_stream stream{ioc};
        stream.expires_after(std::chrono::seconds{5});
        stream.connect(resolver.resolve(host, port));

        http::request<http::string_body> req{verb, path, 11};
        req.set(http::field::host, host + ":" + port);
        req.set(http::field::user_agent, "noema/" + std::string{noema::model::kVersion});
        req.set(http::field::connection, "close");
        if (!bearer.empty()) req.set(http::field::authorization, "Bearer " + std::string{bearer});
        if (verb == http::verb::post) {
            req.set(http::field::content_type, "application/json");
            req.body() = std::string{body.empty() ? std::string_view{"{}"} : body};
            req.prepare_payload();
        }
        http::write(stream, req);
        beast::flat_buffer buffer;
        http::response<http::string_body> res;
        http::read(stream, buffer, res);
        beast::error_code ec;
        stream.socket().shutdown(tcp::socket::shutdown_both, ec);
        return MgmtReply{.status = res.result_int(), .body = std::move(res.body())};
    } catch (const std::exception& ex) {
        return std::unexpected("backend request failed: " + clean_mgmt_err(ex.what()));
    }
}

std::expected<std::string, std::string> decode_base64(std::string_view input) {
    static constexpr std::array<int, 256> kTable = [] {
        std::array<int, 256> t{};
        t.fill(-1);
        for (int i = 'A'; i <= 'Z'; ++i) t[i] = i - 'A';
        for (int i = 'a'; i <= 'z'; ++i) t[i] = i - 'a' + 26;
        for (int i = '0'; i <= '9'; ++i) t[i] = i - '0' + 52;
        t['+'] = 62;
        t['/'] = 63;
        return t;
    }();
    std::string out;
    out.reserve((input.size() * 3) / 4);
    int val = 0;
    int bits = -8;
    for (unsigned char c : input) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        if (c == '=') break;
        int d = kTable[c];
        if (d < 0) return std::unexpected("invalid base64 character");
        val = (val << 6) + d;
        bits += 6;
        if (bits >= 0) {
            out.push_back(static_cast<char>((val >> bits) & 0xFF));
            bits -= 8;
        }
    }
    return out;
}

std::pair<std::string, std::string> read_onebot_http_endpoint(const noema::model::ManagedServiceConfig& svc) {
    if (svc.backend_config_file.empty()) return {"5700", ""};
    std::ifstream ifs(noema::model::expand_home_path(svc.backend_config_file), std::ios::binary);
    if (!ifs) return {"5700", ""};
    std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    glz::generic doc{};
    if (glz::read_json(doc, raw) || !doc.is_object()) return {"5700", ""};
    auto& root = doc.get_object();
    auto ob = root.find("onebot");
    if (ob == root.end() || !ob->second.is_object()) return {"5700", ""};
    auto eps = ob->second.get_object().find("endpoints");
    if (eps == ob->second.get_object().end() || !eps->second.is_array()) return {"5700", ""};
    for (const auto& item : eps->second.get_array()) {
        if (!item.is_object()) continue;
        const auto& ep = item.get_object();
        auto t = ep.find("type");
        if (t == ep.end() || !t->second.is_string() || t->second.get_string() != "http_ws") continue;
        std::string port = "5700";
        if (auto p = ep.find("port"); p != ep.end() && p->second.is_number()) {
            port = std::to_string(static_cast<int>(p->second.get_number()));
        }
        std::string tok;
        if (auto a = ep.find("access_token"); a != ep.end() && a->second.is_string()) {
            tok = a->second.get_string();
        }
        return {port, tok};
    }
    return {"5700", ""};
}

}  // namespace

HttpResponseData handle_onebot_management_backend(
    const noema::model::ManagedServiceConfig& svc,
    const HttpRequestData& request,
    std::string_view sub) {
    auto hp = parse_mgmt_url(svc.backend_url);
    if (!hp) return make_error_response(400, "invalid_backend_url", hp.error());
    auto tok = read_env_token(svc.backend_env_file, "DEEPSUKI_QQNT_MANAGEMENT_TOKEN");
    if (!tok) return make_error_response(502, "backend_auth_failed", tok.error());

    auto [host, port] = *hp;
    if (sub == "qsign" && request.method == "GET") {
        return make_json_response(200, R"({"ok":false,"configured":true,"worker_count":0,"detail":"standalone"})");
    }
    if (sub == "contacts" && request.method == "GET") {
        auto [ob_port, ob_tok] = read_onebot_http_endpoint(svc);
        glz::generic out_obj = glz::generic::object_t{};
        auto& o = out_obj.get_object();
        o["friends"] = glz::generic::array_t{};
        o["groups"] = glz::generic::array_t{};
        if (auto fr = mgmt_http("127.0.0.1", ob_port, http::verb::get, "/get_friend_list", ob_tok); fr && fr->status == 200) {
            glz::generic d{};
            if (!glz::read_json(d, fr->body) && d.is_object() && d.get_object().contains("data") && d.get_object()["data"].is_array()) {
                o["friends"] = std::move(d.get_object()["data"]);
            }
        }
        if (auto gr = mgmt_http("127.0.0.1", ob_port, http::verb::get, "/get_group_list", ob_tok); gr && gr->status == 200) {
            glz::generic d{};
            if (!glz::read_json(d, gr->body) && d.is_object() && d.get_object().contains("data") && d.get_object()["data"].is_array()) {
                o["groups"] = std::move(d.get_object()["data"]);
            }
        }
        std::string encoded;
        (void)glz::write_json(out_obj, encoded);
        return make_json_response(200, std::move(encoded));
    }

    if (sub == "status" && request.method == "GET") {
        auto st = mgmt_http(host, port, http::verb::get, "/management/status", *tok);
        if (!st) return make_error_response(502, "backend_unreachable", st.error());
        if (st->status == 401 || st->status == 403) return make_error_response(502, "backend_auth_failed", "management token rejected");
        glz::generic doc{};
        if (glz::read_json(doc, st->body) || !doc.is_object() || !doc.get_object().contains("data") || !doc.get_object()["data"].is_object()) {
            return make_error_response(502, "backend_invalid_response", "invalid /management/status payload");
        }
        auto& data = doc.get_object()["data"].get_object();
        bool online = data.contains("online") && data["online"].is_boolean() && data["online"].get_boolean();
        glz::generic adapted = glz::generic::object_t{};
        auto& a = adapted.get_object();
        a["qq"] = online ? "online" : (data.contains("state") && data["state"].is_string() ? data["state"].get_string() : "offline");
        a["onebot"] = "available";
        a["qsign"] = "-";
        if (data.contains("self_id") || data.contains("uin") || data.contains("nickname")) {
            glz::generic acct = glz::generic::object_t{};
            auto& ac = acct.get_object();
            if (data.contains("self_id")) ac["user_id"] = data["self_id"];
            else if (data.contains("uin")) ac["uin"] = data["uin"];
            if (data.contains("nickname")) ac["nickname"] = data["nickname"];
            a["account"] = std::move(acct);
        }
        if (auto cap = mgmt_http(host, port, http::verb::get, "/management/capabilities", *tok); cap && cap->status == 200) {
            glz::generic cd{};
            if (!glz::read_json(cd, cap->body) && cd.is_object() && cd.get_object().contains("data") && cd.get_object()["data"].is_object()) {
                auto& cdata = cd.get_object()["data"].get_object();
                if (cdata.contains("app_version")) {
                    glz::generic ver = glz::generic::object_t{};
                    ver.get_object()["app_version"] = cdata["app_version"];
                    a["version"] = std::move(ver);
                }
            }
        }
        std::string encoded;
        (void)glz::write_json(adapted, encoded);
        return make_json_response(200, std::move(encoded));
    }

    if (sub == "qr" && request.method == "GET") {
        auto qr = mgmt_http(host, port, http::verb::get, "/management/qr", *tok);
        if (!qr) return make_error_response(502, "backend_unreachable", qr.error());
        glz::generic doc{};
        if (glz::read_json(doc, qr->body) || !doc.is_object()) {
            return make_error_response(502, "backend_invalid_response", "invalid /management/qr payload");
        }
        auto& root = doc.get_object();
        if (!root.contains("data") || !root["data"].is_object()) {
            std::string msg = root.contains("message") && root["message"].is_string()
                                  ? root["message"].get_string()
                                  : "二维码尚未生成";
            return make_error_response(404, "qr_not_ready", msg + "（请点「获取二维码」或查看后端日志确认网络/DNS）");
        }
        auto& d = root["data"].get_object();
        if (!d.contains("png_base64") || !d["png_base64"].is_string()) {
            return make_error_response(404, "qr_not_ready", "二维码数据为空");
        }
        auto png = decode_base64(d["png_base64"].get_string());
        if (!png) return make_error_response(502, "backend_invalid_response", png.error());
        return HttpResponseData{.status = 200, .content_type = "image/png", .body = std::move(*png)};
    }

    if (sub == "logs" && request.method == "GET") {
        auto lr = mgmt_http(host, port, http::verb::get, "/management/logs?limit=100", *tok);
        if (!lr) return make_error_response(502, "backend_unreachable", lr.error());
        return HttpResponseData{.status = lr->status, .content_type = "application/json; charset=utf-8", .body = std::move(lr->body)};
    }
    if (sub == "login/start" && request.method == "POST") {
        auto rr = mgmt_http(host, port, http::verb::post, "/management/login/start", *tok, "{}");
        if (!rr) return make_error_response(502, "backend_unreachable", rr.error());
        return HttpResponseData{.status = rr->status, .content_type = "application/json; charset=utf-8", .body = std::move(rr->body)};
    }
    if (sub == "logout" && request.method == "POST") {
        auto rr = mgmt_http(host, port, http::verb::post, "/management/logout", *tok, "{}");
        if (!rr) return make_error_response(502, "backend_unreachable", rr.error());
        return HttpResponseData{.status = rr->status, .content_type = "application/json; charset=utf-8", .body = std::move(rr->body)};
    }
    return make_error_response(404, "backend_route_not_found");
}

}  // namespace noema::server::detail

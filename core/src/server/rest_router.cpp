module noema.server;

import std;
import noema.model;
import noema.router;
import noema.subos;

namespace noema::server {

namespace {

HttpResponseData json_response(unsigned int status, std::string body) {
    return HttpResponseData{
        .status = status,
        .content_type = "application/json; charset=utf-8",
        .body = std::move(body),
    };
}

HttpResponseData error_response(unsigned int status, std::string_view code, std::string_view message = {}) {
    std::string body = R"({"error":")" + std::string{code} + "\"";
    if (!message.empty()) {
        body += R"(,"message":")" + std::string{message} + "\"";
    }
    body += "}";
    return json_response(status, std::move(body));
}

HttpResponseData from_json_expected(std::expected<std::string, std::string> encoded, unsigned int ok_status = 200) {
    if (!encoded) {
        return error_response(500, "serialize_failed");
    }
    return json_response(ok_status, std::move(*encoded));
}

}  // namespace

HttpResponseData ControlServer::handle_channels(const HttpRequestData& request, const RouteMatch& match) {
    std::scoped_lock lock{mutex_};
    const auto& segs = match.segments;  // ["api", "v1", "channels", ...]
    if (segs.size() == 3) {
        if (request.method == "GET") {
            return from_json_expected(noema::model::to_json(config_.channels));
        }
        if (request.method == "POST") {
            auto parsed = noema::model::parse_channel_json(request.body);
            if (!parsed || parsed->id.empty()) {
                return error_response(400, "invalid_channel_payload");
            }
            auto exists = std::ranges::any_of(config_.channels, [&](const auto& c) { return c.id == parsed->id; });
            if (exists) {
                return error_response(409, "channel_already_exists");
            }
            config_.channels.push_back(*parsed);
            router_.rebuild_bindings(config_);
            return from_json_expected(noema::model::to_json(*parsed), 201);
        }
        return error_response(405, "method_not_allowed");
    }

    if (segs.size() == 4) {
        const auto& id = segs[3];
        auto it = std::ranges::find_if(config_.channels, [&](const auto& c) { return c.id == id; });
        if (it == config_.channels.end()) {
            return error_response(404, "channel_not_found");
        }
        if (request.method == "GET") {
            return from_json_expected(noema::model::to_json(*it));
        }
        if (request.method == "DELETE") {
            config_.channels.erase(it);
            for (auto& agent : config_.agents) {
                std::erase(agent.bind_channels, id);
            }
            router_.rebuild_bindings(config_);
            return json_response(204, {});
        }
        return error_response(405, "method_not_allowed");
    }

    return error_response(404, "not_found");
}

HttpResponseData ControlServer::handle_agents(const HttpRequestData& request, const RouteMatch& match) {
    std::scoped_lock lock{mutex_};
    const auto& segs = match.segments;  // ["api", "v1", "agents", ...]
    if (segs.size() == 3) {
        if (request.method == "GET") {
            return from_json_expected(noema::model::to_json(config_.agents));
        }
        return error_response(405, "method_not_allowed");
    }

    const auto& id = segs[3];
    auto it = std::ranges::find_if(config_.agents, [&](const auto& a) { return a.id == id; });
    if (it == config_.agents.end()) {
        return error_response(404, "agent_not_found");
    }

    if (segs.size() == 4) {
        if (request.method == "GET") {
            return from_json_expected(noema::model::to_json(*it));
        }
        return error_response(405, "method_not_allowed");
    }

    if (segs.size() == 5 && segs[4] == "persona") {
        std::filesystem::path path = it->persona_file.empty()
                                         ? (std::filesystem::path{config_.personas_dir} / (id + ".SOUL.md"))
                                         : std::filesystem::path{it->persona_file};
        if (request.method == "GET") {
            auto text = noema::router::load_persona_file(path);
            if (!text) {
                return error_response(404, "persona_not_found");
            }
            return from_json_expected(noema::model::to_json(noema::model::PersonaDocument{
                .agent_id = id,
                .path = path.string(),
                .content = std::move(*text),
            }));
        }
        if (request.method == "PUT") {
            auto parsed = noema::model::parse_persona_json(request.body);
            std::string new_content = parsed ? parsed->content : request.body;
            auto saved = noema::router::save_persona_file(path, new_content);
            if (!saved) {
                return error_response(500, "persona_save_failed");
            }
            it->persona_file = path.string();
            return from_json_expected(noema::model::to_json(noema::model::PersonaDocument{
                .agent_id = id,
                .path = path.string(),
                .content = std::move(new_content),
            }));
        }
        return error_response(405, "method_not_allowed");
    }

    return error_response(404, "not_found");
}

HttpResponseData ControlServer::handle_sessions(const HttpRequestData& request, const RouteMatch& match) {
    const auto& segs = match.segments;  // ["api", "v1", "sessions", ...]
    if (segs.size() == 3) {
        if (request.method == "GET") {
            return from_json_expected(noema::model::to_json(router_.list_sessions()));
        }
        return error_response(405, "method_not_allowed");
    }
    if (segs.size() == 4) {
        if (request.method == "DELETE") {
            return router_.delete_session_by_key(segs[3]) ? json_response(204, {})
                                                          : error_response(404, "session_not_found");
        }
        return error_response(405, "method_not_allowed");
    }
    return error_response(404, "not_found");
}

HttpResponseData ControlServer::route_v1_api(const HttpRequestData& request, const RouteMatch& match) {
    if (request.method == "OPTIONS") {
        return json_response(204, {});
    }

    const auto& segs = match.segments;
    if (segs.size() < 3) {
        return error_response(404, "not_found");
    }

    const auto& resource = segs[2];
    if (resource == "health" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        return json_response(200, R"({"ok":true,"service":"noema","version":"0.1.0"})");
    }
    if (resource == "status" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        return from_json_expected(noema::model::to_json(snapshot()));
    }
    if (resource == "config" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        std::scoped_lock lock{mutex_};
        return from_json_expected(noema::model::to_json(config_));
    }
    if (resource == "bindings" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        return from_json_expected(noema::model::to_json(router_.list_bindings()));
    }
    if (resource == "subos" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        noema::subos::Manager mgr;
        auto raw = mgr.list_raw_json();
        if (!raw) return error_response(503, "xlings_unavailable");
        return json_response(200, std::move(*raw));
    }
    if (resource == "channels") {
        return handle_channels(request, match);
    }
    if (resource == "agents") {
        return handle_agents(request, match);
    }
    if (resource == "sessions") {
        return handle_sessions(request, match);
    }

    return error_response(404, "not_found");
}

}  // namespace noema::server

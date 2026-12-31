module noema.server;

import std;
import noema.agent;
import noema.model;
import noema.router;
import noema.subos;

namespace noema::server::detail {

std::expected<noema::model::ChannelConfig, std::string> patch_channel_json(
    const noema::model::ChannelConfig& base,
    std::string_view patch_json);

std::expected<noema::model::AgentConfig, std::string> patch_agent_json(
    const noema::model::AgentConfig& base,
    std::string_view patch_json);

}  // namespace noema::server::detail

namespace noema::server {

namespace {

std::string json_escape(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (char c : text) {
        switch (c) {
            case '"': out.append("\\\""); break;
            case '\\': out.append("\\\\"); break;
            case '\n': out.append("\\n"); break;
            case '\r': out.append("\\r"); break;
            case '\t': out.append("\\t"); break;
            default: out.push_back(c); break;
        }
    }
    return out;
}

HttpResponseData json_response(unsigned int status, std::string body) {
    return HttpResponseData{
        .status = status,
        .content_type = "application/json; charset=utf-8",
        .body = std::move(body),
    };
}

HttpResponseData error_response(unsigned int status, std::string_view code, std::string_view message = {}) {
    std::string body = R"({"error":")" + json_escape(code) + "\"";
    if (!message.empty()) {
        body += R"(,"message":")" + json_escape(message) + "\"";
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

std::expected<void, std::string> ControlServer::commit_config_locked(const noema::model::AppConfig& prev_config) {
    router_.rebuild_bindings(config_);
    if (hooks_.on_config_changed) {
        if (auto applied = hooks_.on_config_changed(config_); !applied) {
            config_ = prev_config;
            router_.rebuild_bindings(config_);
            return std::unexpected(applied.error());
        }
    }
    if (!config_path_.empty()) {
        if (auto saved = noema::model::save_config_file(config_path_, config_); !saved) {
            config_ = prev_config;
            router_.rebuild_bindings(config_);
            if (hooks_.on_config_changed) {
                (void)hooks_.on_config_changed(config_);
            }
            return std::unexpected(saved.error());
        }
    }
    emit_status_locked();
    return {};
}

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
            if (std::ranges::any_of(config_.channels, [&](const auto& c) { return c.id == parsed->id; })) {
                return error_response(409, "channel_already_exists");
            }
            auto prev = config_;
            config_.channels.push_back(*parsed);
            if (auto committed = commit_config_locked(prev); !committed) {
                log("error", "control", "create channel '" + parsed->id + "' failed: " + committed.error());
                return error_response(400, "channel_apply_failed", committed.error());
            }
            log("info", "control", "channel created: " + parsed->id);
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
        if (request.method == "PUT" || request.method == "PATCH") {
            std::expected<noema::model::ChannelConfig, std::string> updated =
                request.method == "PATCH" ? detail::patch_channel_json(*it, request.body)
                                          : noema::model::parse_channel_json(request.body);
            if (!updated) {
                return error_response(400, "invalid_channel_payload", updated.error());
            }
            if (updated->id.empty()) {
                updated->id = id;
            } else if (updated->id != id) {
                return error_response(400, "channel_id_mismatch");
            }
            auto prev = config_;
            *it = *updated;
            if (auto committed = commit_config_locked(prev); !committed) {
                log("error", "control", "update channel '" + id + "' failed: " + committed.error());
                return error_response(400, "channel_apply_failed", committed.error());
            }
            log("info", "control", "channel updated: " + id + (updated->enabled ? " (enabled)" : " (disabled)"));
            return from_json_expected(noema::model::to_json(*updated));
        }
        if (request.method == "DELETE") {
            auto prev = config_;
            config_.channels.erase(it);
            for (auto& agent : config_.agents) {
                std::erase(agent.bind_channels, id);
            }
            if (auto committed = commit_config_locked(prev); !committed) {
                return error_response(500, "channel_delete_failed", committed.error());
            }
            log("info", "control", "channel deleted: " + id);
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
        if (request.method == "POST") {
            auto parsed = noema::model::parse_agent_json(request.body);
            if (!parsed || parsed->id.empty()) {
                return error_response(400, "invalid_agent_payload");
            }
            if (std::ranges::any_of(config_.agents, [&](const auto& a) { return a.id == parsed->id; })) {
                return error_response(409, "agent_already_exists");
            }
            auto prev = config_;
            if (hooks_.on_agent_upserted) {
                if (auto synced = hooks_.on_agent_upserted(*parsed); !synced) {
                    return error_response(400, "invalid_agent_driver", synced.error());
                }
            }
            config_.agents.push_back(*parsed);
            if (auto committed = commit_config_locked(prev); !committed) {
                if (hooks_.on_agent_removed) hooks_.on_agent_removed(parsed->id);
                return error_response(400, "agent_apply_failed", committed.error());
            }
            log("info", "control", "agent created: " + parsed->id + " (" + parsed->kind + ")");
            return from_json_expected(noema::model::to_json(*parsed), 201);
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
        if (request.method == "PUT" || request.method == "PATCH") {
            std::expected<noema::model::AgentConfig, std::string> updated =
                request.method == "PATCH" ? detail::patch_agent_json(*it, request.body)
                                          : noema::model::parse_agent_json(request.body);
            if (!updated) {
                return error_response(400, "invalid_agent_payload", updated.error());
            }
            if (updated->id.empty()) {
                updated->id = id;
            } else if (updated->id != id) {
                return error_response(400, "agent_id_mismatch");
            }
            auto prev = config_;
            auto prev_agent = *it;
            if (hooks_.on_agent_upserted) {
                if (auto synced = hooks_.on_agent_upserted(*updated); !synced) {
                    return error_response(400, "invalid_agent_driver", synced.error());
                }
            }
            *it = *updated;
            if (auto committed = commit_config_locked(prev); !committed) {
                if (hooks_.on_agent_upserted) (void)hooks_.on_agent_upserted(prev_agent);
                return error_response(400, "agent_apply_failed", committed.error());
            }
            log("info", "control", "agent updated: " + id + (updated->enabled ? " (enabled)" : " (disabled)"));
            return from_json_expected(noema::model::to_json(*updated));
        }
        if (request.method == "DELETE") {
            auto prev = config_;
            auto prev_agent = *it;
            config_.agents.erase(it);
            if (hooks_.on_agent_removed) {
                hooks_.on_agent_removed(id);
            }
            if (auto committed = commit_config_locked(prev); !committed) {
                if (hooks_.on_agent_upserted) (void)hooks_.on_agent_upserted(prev_agent);
                return error_response(500, "agent_delete_failed", committed.error());
            }
            log("info", "control", "agent deleted: " + id);
            return json_response(204, {});
        }
        return error_response(405, "method_not_allowed");
    }

    if (segs.size() == 5 && segs[4] == "persona") {
        auto cap = noema::agent::agent_capabilities_for(it->kind);
        if (!cap || !cap->supports_persona_file) {
            return error_response(
                400,
                "persona_file_unsupported",
                "agent kind '" + it->kind + "' does not use SOUL.md persona files");
        }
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
                return error_response(500, "persona_save_failed", saved.error());
            }
            if (it->persona_file != path.string()) {
                auto prev = config_;
                auto prev_agent = *it;
                it->persona_file = path.string();
                if (hooks_.on_agent_upserted) {
                    if (auto synced = hooks_.on_agent_upserted(*it); !synced) {
                        *it = prev_agent;
                        return error_response(500, "persona_apply_failed", synced.error());
                    }
                }
                if (auto committed = commit_config_locked(prev); !committed) {
                    if (hooks_.on_agent_upserted) (void)hooks_.on_agent_upserted(prev_agent);
                    return error_response(500, "persona_commit_failed", committed.error());
                }
            }
            log("info", "control", "persona saved for agent: " + id);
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
        return json_response(200, std::string{R"({"ok":true,"service":"noema","version":")"} +
                                      std::string{noema::model::kVersion} + R"("})");
    }
    if (!is_authorized(request, match.query)) {
        return error_response(401, "unauthorized", "valid Bearer token or ?token= required");
    }
    if (resource == "capabilities" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        noema::model::CapabilitiesSnapshot caps{
            .agent_kinds = noema::agent::all_agent_capabilities(),
            .channel_drivers = {
                {"deepsuki", "QQ (DeepSuki)", "OneBot v11 协议端（DeepSukiQQNT）", "ws://127.0.0.1:5701"},
                {"napcat", "QQ (NapCat)", "OneBot v11 协议端（NapCat）", "ws://127.0.0.1:3002"},
                {"onebot", "通用 OneBot v11", "兼容任何标准 OneBot v11 WebSocket 服务", "ws://127.0.0.1:3001"},
            },
        };
        return from_json_expected(noema::model::to_json(caps));
    }
    if (resource == "status" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        return from_json_expected(noema::model::to_json(snapshot()));
    }
    if (resource == "runtime" && segs.size() == 4 && segs[3] == "channels") {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        return from_json_expected(noema::model::to_json(snapshot().channel_states));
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
    if (resource == "setup") {
        return handle_setup(request, match);
    }
    if (resource == "versions") {
        return handle_versions(request, match);
    }
    if (resource == "subos") {
        return handle_subos(request, match);
    }
    if (resource == "services") {
        return handle_services(request, match);
    }
    if (resource == "logs") {
        return handle_logs(request, match);
    }
    if (resource == "settings") {
        return handle_settings(request, match);
    }
    if (resource == "events" && segs.size() == 3) {
        if (request.method != "GET") return error_response(405, "method_not_allowed");
        return error_response(426, "upgrade_required", "connect via WebSocket to /api/v1/events");
    }
    if (resource == "messages" && segs.size() == 4 && segs[3] == "dispatch") {
        return handle_messages_dispatch(request);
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

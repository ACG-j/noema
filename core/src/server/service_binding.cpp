module noema.server;

import std;
import noema.model;
import noema.process;
import noema.subos;
import mcpplibs.mwrap.glaze;

namespace noema::server::detail {

std::string json_escape_safe(std::string_view raw);
HttpResponseData make_json_response(unsigned int status, std::string body);
HttpResponseData make_error_response(
    unsigned int status,
    std::string_view code,
    std::string_view message = {},
    std::string_view request_id = {});
std::filesystem::path expand_home_pv(std::string_view raw);
noema::process::RunSpec subos_exec_adaptive_spec(
    std::string_view subos_name,
    std::string_view inner_command,
    const std::vector<std::string>& inner_args);
std::string trim_pv(std::string_view s);
std::string find_host_binary(std::string_view name);
bool parse_miyu_hosts(std::string_view json_text, std::vector<std::string>& out);
bool parse_miyu_ports(std::string_view json_text, std::vector<std::uint16_t>& out);
std::string sb_json_escape(std::string_view text);
std::optional<std::uint16_t> extract_url_port(std::string_view url);
std::uint16_t pick_free_onebot_port(const noema::model::AppConfig& cfg);
std::expected<void, std::string> ensure_unit_publishes_onebot(
    const std::string& unit_name,
    std::uint16_t onebot_port);
std::expected<noema::model::ManagedServiceConfig, std::string> provision_deepsuki_instance(
    const noema::model::CreateServiceRequest& req,
    const noema::model::AppConfig& cfg);
std::expected<void, std::string> run_service_action_impl(
    const noema::model::ManagedServiceConfig& cfg,
    std::string_view action);
std::string read_miyu_qq_token(const std::filesystem::path& miyu_home, std::uint16_t port);
std::expected<std::string, std::string> ensure_miyu_qq_token(
    const std::filesystem::path& miyu_home,
    std::uint16_t port,
    std::string_view preferred_token);
std::filesystem::path miyu_home_for(std::string_view subos_name);

std::expected<void, std::string> write_deepsuki_binding_config_impl(
    const std::filesystem::path& config_path,
    std::string_view mode,
    std::uint16_t reverse_ws_port,
    std::string_view native_token_fallback);

}  // namespace noema::server::detail

namespace noema::server {

namespace {

HttpResponseData sb_json(unsigned int status, std::string body) {
    return detail::make_json_response(status, std::move(body));
}

HttpResponseData sb_error(unsigned int status, std::string_view code, std::string_view message = {}) {
    return detail::make_error_response(status, code, message);
}

bool is_safe_service_id(std::string_view id) {
    if (id.empty() || id.size() > 48 || !std::isalnum(static_cast<unsigned char>(id.front()))) return false;
    return std::ranges::all_of(id, [](unsigned char c) {
        return std::isalnum(c) || c == '_' || c == '-';
    });
}

std::string read_env_value(const std::filesystem::path& env_path, std::string_view key) {
    std::ifstream ifs(env_path, std::ios::binary);
    if (!ifs) return {};
    std::string line;
    while (std::getline(ifs, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty() || line.front() == '#') continue;
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        if (detail::trim_pv(std::string_view{line.data(), eq}) == key) {
            return detail::trim_pv(std::string_view{line.data() + eq + 1, line.size() - eq - 1});
        }
    }
    return {};
}

std::expected<void, std::string> write_deepsuki_binding_config(
    const std::filesystem::path& config_path,
    std::string_view mode,
    std::uint16_t reverse_ws_port,
    std::string_view native_token_fallback) {
    return detail::write_deepsuki_binding_config_impl(config_path, mode, reverse_ws_port, native_token_fallback);
}

}  // namespace

namespace detail {

std::expected<void, std::string> write_deepsuki_binding_config_impl(
    const std::filesystem::path& config_path,
    std::string_view mode,
    std::uint16_t reverse_ws_port,
    std::string_view native_token_fallback) {
    std::ifstream ifs(config_path, std::ios::binary);
    if (!ifs) return std::unexpected("failed to open backend_config_file: " + config_path.string());
    std::string raw((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    glz::generic doc{};
    if (auto ec = glz::read_json(doc, raw); ec || !doc.is_object()) {
        return std::unexpected("invalid JSON in backend_config_file: " + config_path.string());
    }
    auto& root = doc.get_object();
    if (!root.contains("onebot") || !root["onebot"].is_object()) root["onebot"] = glz::generic::object_t{};
    auto& onebot = root["onebot"].get_object();
    if (!onebot.contains("endpoints") || !onebot["endpoints"].is_array()) onebot["endpoints"] = glz::generic::array_t{};
    auto& eps = onebot["endpoints"].get_array();

    std::string target_url = "ws://127.0.0.1:" + std::to_string(reverse_ws_port) + "/ws";
    bool found_rws = false;
    for (auto& item : eps) {
        if (!item.is_object()) continue;
        auto& ep = item.get_object();
        auto type_it = ep.find("type");
        if (type_it == ep.end() || !type_it->second.is_string() || type_it->second.get_string() != "reverse_ws") continue;
        if (mode == "native") {
            ep["enabled"] = true;
            ep["url"] = target_url;
            if (!native_token_fallback.empty()) {
                ep["access_token"] = std::string{native_token_fallback};
            }
            found_rws = true;
        } else {
            ep["enabled"] = false;
        }
    }
    if (mode == "native" && !found_rws) {
        glz::generic::object_t rws;
        rws["name"] = std::string{"native"};
        rws["type"] = std::string{"reverse_ws"};
        rws["enabled"] = true;
        rws["url"] = target_url;
        rws["post_format"] = std::string{"array"};
        rws["access_token"] = std::string{native_token_fallback};
        eps.push_back(glz::generic{std::move(rws)});
    }
    auto out = glz::write<glz::opts{.prettify = true}>(doc);
    if (!out) return std::unexpected("failed to serialize backend_config_file");
    out->push_back('\n');
    return noema::model::write_file_atomic(config_path, *out);
}

}  // namespace detail

namespace {

std::expected<void, std::string> align_miyu_im_port(
    const noema::model::ManagedServiceConfig& native_svc,
    std::uint16_t port) {
    std::string miyu_cmd = native_svc.command.empty() ? detail::find_host_binary("miyu") : native_svc.command;
    if (miyu_cmd.empty()) return std::unexpected("miyu binary not found");
    if (!native_svc.subos_name.empty()) {
        std::string port_json = "[" + std::to_string(port) + "]";
        auto r = noema::process::run_capture(detail::subos_exec_adaptive_spec(
            native_svc.subos_name, "sh",
            {"-c", "\"$HOME/.local/bin/miyu\" config set im.qq.hosts '[\"0.0.0.0\"]' && "
                   "\"$HOME/.local/bin/miyu\" config set im.qq.ports '" + port_json + "' && "
                   "\"$HOME/.local/bin/miyu\" config set im.web.listen '\"0.0.0.0\"'"}));
        if (!r || r->exit_code != 0) {
            std::string err = !r ? r.error() : detail::trim_pv(r->stderr_text.empty() ? r->stdout_text : r->stderr_text);
            return std::unexpected("failed to align SubOS miyu im.qq config" + (err.empty() ? "" : ": " + err));
        }
        return {};
    }
    std::vector<std::string> hosts;
    if (auto h = noema::process::run_capture({.executable = miyu_cmd, .args = {"config", "get", "im.qq.hosts", "--format", "json"}}); h && h->exit_code == 0) {
        detail::parse_miyu_hosts(h->stdout_text, hosts);
    }
    if (!std::ranges::contains(hosts, std::string{"127.0.0.1"})) {
        (void)noema::process::run_capture({.executable = miyu_cmd, .args = {"config", "set", "im.qq.hosts", R"(["127.0.0.1"])"}});
    }
    std::vector<std::uint16_t> ports;
    if (auto p = noema::process::run_capture({.executable = miyu_cmd, .args = {"config", "get", "im.qq.ports", "--format", "json"}}); p && p->exit_code == 0) {
        detail::parse_miyu_ports(p->stdout_text, ports);
    }
    if (!std::ranges::contains(ports, port)) {
        std::string port_json = "[" + std::to_string(port) + "]";
        auto s = noema::process::run_capture({.executable = miyu_cmd, .args = {"config", "set", "im.qq.ports", port_json}});
        if (!s || s->exit_code != 0) return std::unexpected("failed to set im.qq.ports");
    }
    return {};
}

}  // namespace

HttpResponseData ControlServer::handle_create_service(const HttpRequestData& request) {
    auto req = noema::model::parse_create_service_json(request.body);
    if (!req || !is_safe_service_id(req->id)) {
        return sb_error(400, "invalid_service_request", "valid id (alnum/_/-) is required");
    }

    noema::model::AppConfig cfg_copy;
    {
        std::scoped_lock lock{mutex_};
        if (std::ranges::any_of(config_.services, [&](const auto& s) { return s.id == req->id; })) {
            return sb_error(409, "service_already_exists");
        }
        cfg_copy = config_;
    }

    noema::model::ManagedServiceConfig svc{};
    if (req->mode == "attach") {
        if (req->backend_url.empty()) {
            return sb_error(400, "backend_url_missing", "backend_url is required in attach mode");
        }
        svc = noema::model::ManagedServiceConfig{
            .id = req->id,
            .label = req->label.empty() ? req->id : req->label,
            .role = "channel",
            .kind = req->unit.empty() ? (req->subos_name.empty() ? "command" : "subos") : "systemd_user",
            .deploy_mode = req->subos_name.empty() ? "host" : "subos",
            .unit = req->unit,
            .subos_name = req->subos_name,
            .admin_url = req->backend_url,
            .backend_kind = "onebot_webui",
            .backend_url = req->backend_url,
            .backend_env_file = req->backend_env_file,
            .backend_config_file = req->backend_config_file,
            .note = "纳管的 OneBot 协议端实例",
        };
    } else if (req->mode == "deploy") {
        if (req->onebot_port == 0) req->onebot_port = detail::pick_free_onebot_port(cfg_copy);
        auto built = detail::provision_deepsuki_instance(*req, cfg_copy);
        if (!built) {
            log("error", "service", "provision failed for " + req->id + ": " + built.error());
            return sb_error(500, "provision_failed", built.error());
        }
        svc = std::move(*built);
    } else {
        return sb_error(400, "invalid_mode", "mode must be deploy or attach");
    }

    {
        std::scoped_lock lock{mutex_};
        auto prev = config_;
        config_.services.push_back(svc);
        if (auto saved = commit_config_locked(prev); !saved) {
            return sb_error(500, "config_save_failed", saved.error());
        }
    }

    if (req->bind_mode == "native" || req->bind_mode == "channel") {
        std::string bind_body = R"({"mode":")" + detail::sb_json_escape(req->bind_mode) +
                                R"(","target":")" + detail::sb_json_escape(req->bind_target) +
                                R"(","reverse_ws_port":)" + std::to_string(req->bind_port > 0 ? req->bind_port : 8301) +
                                R"(,"endpoint":")" + detail::sb_json_escape(req->endpoint_url) +
                                R"(","onebot_port":)" + std::to_string(req->onebot_port) + "}";
        auto bind_res = handle_service_binding(svc.id, HttpRequestData{.method = "PUT", .body = bind_body});
        if (bind_res.status >= 400) return bind_res;
    }

    if (req->start_now && svc.kind == "systemd_user") {
        if (auto started = detail::run_service_action_impl(svc, "start"); !started) {
            log("error", "service", "created " + svc.id + " but failed to start: " + started.error());
            return sb_error(500, "service_start_failed", started.error());
        }
    }
    log("info", "service", "created service instance: " + svc.id);
    return sb_json(201, R"({"ok":true,"id":")" + detail::sb_json_escape(svc.id) + R"(","admin_url":")" + detail::sb_json_escape(svc.admin_url) + R"("})");
}

HttpResponseData ControlServer::handle_service_binding(const std::string& id, const HttpRequestData& request) {
    auto req = noema::model::parse_service_binding_json(request.body);
    if (!req) return sb_error(400, "invalid_binding_payload", req.error());
    std::string mode = req->mode == "none" ? std::string{} : req->mode;
    if (!mode.empty() && mode != "native" && mode != "channel") {
        return sb_error(400, "invalid_binding_mode", "mode must be native, channel, or none");
    }

    noema::model::ManagedServiceConfig svc_copy;
    noema::model::ManagedServiceConfig native_svc_copy;
    bool restart_required = false;
    std::string detail_msg;
    std::string linked_ch_id;

    {
        std::scoped_lock lock{mutex_};
        auto it = std::ranges::find_if(config_.services, [&](const auto& s) { return s.id == id; });
        if (it == config_.services.end()) return sb_error(404, "service_not_found");
        if (mode == "native") {
            auto nit = std::ranges::find_if(config_.services, [&](const auto& s) { return s.id == req->target && s.role == "native_agent"; });
            if (nit == config_.services.end()) return sb_error(400, "unknown_native_target", "native agent service not found: " + req->target);
            native_svc_copy = *nit;
        } else if (mode == "channel") {
            auto ait = std::ranges::find_if(config_.agents, [&](const auto& a) { return a.id == req->target; });
            if (ait == config_.agents.end()) return sb_error(400, "unknown_agent_target", "agent not found: " + req->target);
        }

        auto prev = config_;
        std::uint16_t rws_port = req->reverse_ws_port > 0 ? req->reverse_ws_port : 8301;
        std::uint16_t ob_port = req->onebot_port > 0 ? req->onebot_port : detail::pick_free_onebot_port(config_);
        std::string old_ch_id = it->bound_channel_id;

        if (!it->backend_config_file.empty()) {
            std::filesystem::path cfg_p = detail::expand_home_pv(it->backend_config_file);
            std::error_code ec;
            if (std::filesystem::exists(cfg_p, ec)) {
                std::string token_fb;
                if (!it->backend_env_file.empty()) {
                    token_fb = read_env_value(detail::expand_home_pv(it->backend_env_file), "DEEPSUKI_ONEBOT_TOKEN");
                }
                if (mode == "native" && native_svc_copy.id == "miyu_im") {
                    auto miyu_home = detail::miyu_home_for(native_svc_copy.subos_name);
                    if (auto tok = detail::ensure_miyu_qq_token(miyu_home, rws_port, token_fb); tok) {
                        token_fb = *tok;
                    }
                }
                if (auto upd = write_deepsuki_binding_config(cfg_p, mode, rws_port, token_fb); !upd) {
                    return sb_error(500, "backend_config_update_failed", upd.error());
                }
                restart_required = true;
            }
        }

        if (mode == "native") {
            if (!old_ch_id.empty()) {
                if (auto cit = std::ranges::find_if(config_.channels, [&](const auto& c) { return c.id == old_ch_id; }); cit != config_.channels.end()) {
                    cit->enabled = false;
                }
            }
            it->bound_mode = "native";
            it->bound_target = req->target;
            it->bound_channel_id.clear();
            detail_msg = "已绑定至原生助手 " + req->target + "（127.0.0.1:" + std::to_string(rws_port) + "）";
        } else if (mode == "channel") {
            linked_ch_id = old_ch_id.empty() ? it->id : old_ch_id;
            std::string ep = req->endpoint.empty() ? ("ws://127.0.0.1:" + std::to_string(ob_port)) : req->endpoint;
            std::string ob_token;
            if (!it->backend_env_file.empty()) {
                ob_token = read_env_value(detail::expand_home_pv(it->backend_env_file), "DEEPSUKI_ONEBOT_TOKEN");
            }
            auto cit = std::ranges::find_if(config_.channels, [&](const auto& c) { return c.id == linked_ch_id; });
            if (cit == config_.channels.end()) {
                config_.channels.push_back(noema::model::ChannelConfig{
                    .id = linked_ch_id,
                    .protocol = "onebot_v11",
                    .driver = "deepsuki",
                    .endpoint = ep,
                    .access_token = ob_token,
                    .admin_url = it->admin_url,
                    .enabled = true,
                    .require_mention_in_group = true,
                });
            } else {
                cit->enabled = true;
                if (!req->endpoint.empty() || cit->endpoint.empty()) cit->endpoint = ep;
                if (cit->access_token.empty() && !ob_token.empty()) cit->access_token = ob_token;
                if (cit->admin_url.empty()) cit->admin_url = it->admin_url;
            }
            for (auto& ag : config_.agents) {
                std::erase(ag.bind_channels, linked_ch_id);
                if (ag.id == req->target) ag.bind_channels.push_back(linked_ch_id);
            }
            it->bound_mode = "channel";
            it->bound_target = req->target;
            it->bound_channel_id = linked_ch_id;
            detail_msg = "已绑定至桥接助手 " + req->target + "（" + ep + "）";
        } else {
            if (!old_ch_id.empty()) {
                if (auto cit = std::ranges::find_if(config_.channels, [&](const auto& c) { return c.id == old_ch_id; }); cit != config_.channels.end()) {
                    cit->enabled = false;
                }
            }
            it->bound_mode.clear();
            it->bound_target.clear();
            it->bound_channel_id.clear();
            detail_msg = "已解除绑定";
        }

        svc_copy = *it;
        if (auto saved = commit_config_locked(prev); !saved) {
            return sb_error(500, "binding_commit_failed", saved.error());
        }
    }

    if (mode == "native" && native_svc_copy.id == "miyu_im") {
        if (auto al = align_miyu_im_port(native_svc_copy, req->reverse_ws_port > 0 ? req->reverse_ws_port : 8301); !al) {
            return sb_error(500, "native_align_failed", al.error());
        }
    } else if (mode == "channel" && svc_copy.kind == "systemd_user" && !svc_copy.unit.empty()) {
        std::uint16_t ob_port = req->onebot_port > 0 ? req->onebot_port : 5701;
        if (!req->endpoint.empty()) {
            if (auto ep_port = detail::extract_url_port(req->endpoint)) ob_port = *ep_port;
        }
        if (auto pu = detail::ensure_unit_publishes_onebot(svc_copy.unit, ob_port); !pu) {
            return sb_error(500, "unit_update_failed", pu.error());
        }
    }

    bool restarted = false;
    if (req->restart && svc_copy.kind == "systemd_user") {
        if (auto r = detail::run_service_action_impl(svc_copy, "restart"); r) {
            restarted = true;
            restart_required = false;
        } else {
            return sb_error(500, "service_restart_failed", r.error());
        }
    }

    log("info", "service", id + " binding updated: " + (mode.empty() ? "none" : mode + ":" + req->target));
    auto encoded = noema::model::to_json(noema::model::ServiceBindingResponse{
        .ok = true,
        .id = id,
        .bound_mode = svc_copy.bound_mode,
        .bound_target = svc_copy.bound_target,
        .bound_channel_id = svc_copy.bound_channel_id,
        .restart_required = restart_required,
        .restarted = restarted,
        .detail = std::move(detail_msg),
    });
    return encoded ? sb_json(200, std::move(*encoded)) : sb_error(500, "serialize_failed");
}

HttpResponseData ControlServer::handle_delete_service(const std::string& id) {
    std::scoped_lock lock{mutex_};
    auto it = std::ranges::find_if(config_.services, [&](const auto& s) { return s.id == id; });
    if (it == config_.services.end()) return sb_error(404, "service_not_found");
    auto prev = config_;
    std::string old_ch_id = it->bound_channel_id;
    config_.services.erase(it);
    if (!old_ch_id.empty()) {
        if (auto cit = std::ranges::find_if(config_.channels, [&](const auto& c) { return c.id == old_ch_id; }); cit != config_.channels.end()) {
            cit->enabled = false;
        }
    }
    if (auto saved = commit_config_locked(prev); !saved) {
        return sb_error(500, "service_delete_failed", saved.error());
    }
    log("info", "service", "unregistered service: " + id);
    return sb_json(204, {});
}

}  // namespace noema::server

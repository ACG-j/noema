export module noema.cli;

import std;
import noema;
import mcpplibs.cmdline;
import mcpplibs.cmdline.agent_skills;
import noema.skills;

export namespace noema::cli {

using ActionFn = std::function<int(const mcpplibs::cmdline::ParsedArgs&)>;

struct CliHandlers {
    ActionFn init{};
    ActionFn serve{};
    ActionFn open{};
    ActionFn status{};
    ActionFn doctor{};
    ActionFn update{};
    ActionFn version{};
    ActionFn service_list{};
    ActionFn service_start{};
    ActionFn service_stop{};
    ActionFn service_restart{};
    ActionFn service_logs{};
    ActionFn service_bind{};
    ActionFn service_remove{};
    ActionFn config_path{};
    ActionFn config_show{};
    ActionFn config_validate{};
    ActionFn subos_check{};
    ActionFn subos_list{};
    ActionFn subos_ps{};
    ActionFn subos_logs{};
    ActionFn subos_stop{};
};

inline std::vector<std::string> skill_topics() {
    return {"configuration"};
}

inline std::vector<std::string> root_skill_commands() {
    return {"init", "serve", "open", "status", "doctor", "update", "service", "version", "config", "subos-check", "subos"};
}

inline void attach_action(mcpplibs::cmdline::App& cmd, const ActionFn& fn) {
    if (fn) {
        (void)cmd.action(fn);
    }
}

[[nodiscard]] inline mcpplibs::cmdline::App build_cli(const CliHandlers& handlers = {}) {
    using namespace mcpplibs::cmdline;

    App app(noema::kName);
    (void)app.version(noema::kVersion)
        .description("Multi-IM and multi-AI Agent bridge")
        .help_options({.groups_as_sections = true, .help_command = true, .layout = HelpLayout::compact})
        .completion({.command = "completions", .entry = "__complete", .group = "Tools"})
        .synonyms({{"up", "serve"}, {"check", "doctor"}, {"uninstall", "service remove"}})
        .option(Option("config").short_name('c').value_hint(ValueHint::file).global()
                    .help("Path to config JSON file"));

    App init_cmd("init");
    (void)init_cmd.group("Start").description("Create a default user config")
        .option(Option("force").help("Overwrite existing config file"))
        .option(Option("port").short_name('p').value_type<std::uint16_t>().level(Level::more)
                    .help("Default HTTP listen port"))
        .option(Option("host").takes_value().level(Level::expert).help("Default HTTP listen host"))
        .example("noema init")
        .related({"serve", "doctor"});
    attach_action(init_cmd, handlers.init);
    (void)app.subcommand(std::move(init_cmd));

    App serve_cmd("serve");
    (void)serve_cmd.alias("start").group("Start").description("Start web console and runtime")
        .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
        .option(Option("port").short_name('p').value_type<std::uint16_t>().help("Override HTTP listen port"))
        .option(Option("host").takes_value().level(Level::more).help("Override HTTP listen host"))
        .option(Option("require-mention").level(Level::more).help("Require @mention in group chats"))
        .option(Option("workers").short_name('w').value_type<std::size_t>().level(Level::expert)
                    .help("Dispatcher worker thread count"))
        .example("noema serve")
        .example("noema serve --port 8787")
        .related({"init", "open", "status", "service"});
    attach_action(serve_cmd, handlers.serve);
    (void)app.subcommand(std::move(serve_cmd));

    App open_cmd("open");
    (void)open_cmd.group("Start").description("Open web console in default browser")
        .option(Option("print-only").help("Print URL without launching browser"))
        .example("noema open")
        .example("noema open --print-only")
        .related({"serve", "status"});
    attach_action(open_cmd, handlers.open);
    (void)app.subcommand(std::move(open_cmd));

    App status_cmd("status");
    (void)status_cmd.group("Manage").description("Show status JSON or text summary")
        .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
        .option(Option("format").values({"json", "text"}).help("Output format"))
        .example("noema status --format text")
        .related({"serve", "doctor"});
    attach_action(status_cmd, handlers.status);
    (void)app.subcommand(std::move(status_cmd));

    App doctor_cmd("doctor");
    (void)doctor_cmd.group("Manage").description("Check backends, xlings, and agents")
        .option(Option("json").help("Print raw probe JSON"))
        .example("noema doctor")
        .related({"init", "service", "update"});
    attach_action(doctor_cmd, handlers.doctor);
    (void)app.subcommand(std::move(doctor_cmd));

    App update_cmd("update");
    (void)update_cmd.group("Manage").description("Check or update noema, miyu, deepsuki")
        .arg(Arg("id").help("Optional component id"))
        .option(Option("check").help("Check versions without updating"))
        .option(Option("plugins").help("Update Miyu plugins only"))
        .option(Option("no-restart").help("Skip automatic service restart"))
        .option(Option("json").help("Print raw JSON output"))
        .example("noema update --check")
        .example("noema update deepsuki")
        .related({"version", "doctor", "service"});
    attach_action(update_cmd, handlers.update);
    (void)app.subcommand(std::move(update_cmd));

    App svc_list("list");
    (void)svc_list.alias("ls").description("List configured services");
    attach_action(svc_list, handlers.service_list);

    App svc_start("start");
    (void)svc_start.description("Start a managed service").arg(Arg("id").required());
    attach_action(svc_start, handlers.service_start);

    App svc_stop("stop");
    (void)svc_stop.description("Stop a managed service").arg(Arg("id").required());
    attach_action(svc_stop, handlers.service_stop);

    App svc_restart("restart");
    (void)svc_restart.description("Restart a managed service").arg(Arg("id").required());
    attach_action(svc_restart, handlers.service_restart);

    App svc_logs("logs");
    (void)svc_logs.description("Tail logs for a service").arg(Arg("id").required())
        .option(Option("lines").short_name('n').value_type<std::size_t>().help("Number of lines"))
        .option(Option("follow").short_name('f').help("Stream new log lines"));
    attach_action(svc_logs, handlers.service_logs);

    App svc_bind("bind");
    (void)svc_bind.level(Level::more).description("Bind service to native or channel")
        .arg(Arg("id").required())
        .option(Option("mode").values({"native", "channel", "none"}).help("Binding mode"))
        .option(Option("target").takes_value().help("Target agent id"))
        .option(Option("port").value_type<std::uint16_t>().help("Reverse WS port"))
        .option(Option("restart").help("Restart after saving"));
    attach_action(svc_bind, handlers.service_bind);

    App svc_remove("remove");
    (void)svc_remove.alias("rm").level(Level::expert).description("Remove service from config")
        .arg(Arg("id").required());
    attach_action(svc_remove, handlers.service_remove);

    App service_cmd("service");
    (void)service_cmd.alias("svc").group("Manage").description("Manage backends and services")
        .subcommand(std::move(svc_list))
        .subcommand(std::move(svc_start))
        .subcommand(std::move(svc_stop))
        .subcommand(std::move(svc_restart))
        .subcommand(std::move(svc_logs))
        .subcommand(std::move(svc_bind))
        .subcommand(std::move(svc_remove))
        .example("noema service list")
        .example("noema service restart qq_deepsuki");
    (void)app.subcommand(std::move(service_cmd));

    App version_cmd("version");
    (void)version_cmd.group("Manage").description("Show version and process PID");
    attach_action(version_cmd, handlers.version);
    (void)app.subcommand(std::move(version_cmd));

    App cfg_path("path");
    (void)cfg_path.description("Print resolved config path");
    attach_action(cfg_path, handlers.config_path);

    App cfg_show("show");
    (void)cfg_show.description("Print parsed config JSON");
    attach_action(cfg_show, handlers.config_show);

    App cfg_validate("validate");
    (void)cfg_validate.description("Validate config JSON file");
    attach_action(cfg_validate, handlers.config_validate);

    App config_cmd("config");
    (void)config_cmd.group("Config").level(Level::more).description("Inspect or validate config JSON")
        .subcommand(std::move(cfg_path))
        .subcommand(std::move(cfg_show))
        .subcommand(std::move(cfg_validate));
    (void)app.subcommand(std::move(config_cmd));

    App subos_check_cmd("subos-check");
    (void)subos_check_cmd.group("Diagnostics").level(Level::more)
        .description("Check xlings and probe a free port")
        .option(Option("start-port").value_type<std::uint16_t>().help("Starting port for probe"));
    attach_action(subos_check_cmd, handlers.subos_check);
    (void)app.subcommand(std::move(subos_check_cmd));

    App subos_list("list");
    (void)subos_list.alias("ls").description("List xlings SubOS environments");
    attach_action(subos_list, handlers.subos_list);

    App subos_ps("ps");
    (void)subos_ps.description("List running SubOS sessions").arg(Arg("name"));
    attach_action(subos_ps, handlers.subos_ps);

    App subos_logs("logs");
    (void)subos_logs.description("Tail SubOS exec logs").arg(Arg("name").required())
        .option(Option("lines").short_name('n').value_type<std::size_t>().help("Number of lines"));
    attach_action(subos_logs, handlers.subos_logs);

    App subos_stop("stop");
    (void)subos_stop.description("Stop a running SubOS session").arg(Arg("name").required());
    attach_action(subos_stop, handlers.subos_stop);

    App subos_cmd("subos");
    (void)subos_cmd.group("Diagnostics").level(Level::expert).description("Manage xlings SubOS sandboxes")
        .subcommand(std::move(subos_list))
        .subcommand(std::move(subos_ps))
        .subcommand(std::move(subos_logs))
        .subcommand(std::move(subos_stop));
    (void)app.subcommand(std::move(subos_cmd));

    agent_skills::install_default(app, noema::skills::sheets, {
        .help = "Print the command's skill for agents",
        .root_commands = root_skill_commands(),
        .topics = skill_topics(),
    });

    return app;
}

[[nodiscard]] inline std::vector<std::string> check_agent_skills(const mcpplibs::cmdline::App& app) {
    return mcpplibs::cmdline::agent_skills::check(app, noema::skills::sheets, {
        .ascii_only = true,
        .max_lines = 100,
        .options_named = true,
        .topics = skill_topics(),
    });
}

}  // namespace noema::cli

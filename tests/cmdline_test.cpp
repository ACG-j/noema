import std;
import noema;
import mcpplibs.cmdline;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

mcpplibs::cmdline::App build_test_cli() {
    using namespace mcpplibs::cmdline;

    App app(noema::kName);
    (void)app.version(noema::kVersion)
        .description("Multi-IM and multi-AI Agent bridge")
        .help_options({.groups_as_sections = true, .help_command = true, .layout = HelpLayout::compact})
        .completion({.command = "completions", .entry = "__complete", .group = "Tools"})
        .synonyms({{"up", "serve"}, {"check", "doctor"}, {"uninstall", "service remove"}})
        .option(Option("config").short_name('c').value_hint(ValueHint::file).global()
                    .help("Path to config JSON file"));

    (void)app.subcommand(App("init").group("Start").description("Create a default user config")
        .option(Option("force").help("Overwrite existing config file"))
        .option(Option("port").short_name('p').value_type<std::uint16_t>().level(Level::more)
                    .help("Default HTTP listen port"))
        .option(Option("host").takes_value().level(Level::expert).help("Default HTTP listen host"))
        .example("noema init")
        .related({"serve", "doctor"}));

    (void)app.subcommand(App("serve").alias("start").group("Start").description("Start web console and runtime")
        .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
        .option(Option("port").short_name('p').value_type<std::uint16_t>().help("Override HTTP listen port"))
        .option(Option("host").takes_value().level(Level::more).help("Override HTTP listen host"))
        .option(Option("require-mention").level(Level::more).help("Require @mention in group chats"))
        .option(Option("workers").short_name('w').value_type<std::size_t>().level(Level::expert)
                    .help("Dispatcher worker thread count"))
        .example("noema serve")
        .example("noema serve --port 8787")
        .related({"init", "status", "service"}));

    (void)app.subcommand(App("status").group("Manage").description("Show status JSON or text summary")
        .arg(Arg("config").value_hint(ValueHint::file).help("Optional config JSON file"))
        .option(Option("format").values({"json", "text"}).help("Output format"))
        .example("noema status --format text")
        .related({"serve", "doctor"}));

    (void)app.subcommand(App("doctor").group("Manage").description("Check backends, xlings, and agents")
        .option(Option("json").help("Print raw probe JSON"))
        .example("noema doctor")
        .related({"init", "service"}));

    App service_cmd("service");
    (void)service_cmd.alias("svc").group("Manage").description("Manage backends and services")
        .subcommand(App("list").alias("ls").description("List configured services"))
        .subcommand(App("start").description("Start a managed service").arg(Arg("id").required()))
        .subcommand(App("stop").description("Stop a managed service").arg(Arg("id").required()))
        .subcommand(App("restart").description("Restart a managed service").arg(Arg("id").required()))
        .subcommand(App("logs").description("Tail logs for a service").arg(Arg("id").required())
            .option(Option("lines").short_name('n').value_type<std::size_t>().help("Number of lines")))
        .subcommand(App("bind").level(Level::more).description("Bind service to native or channel")
            .arg(Arg("id").required())
            .option(Option("mode").values({"native", "channel", "none"}).help("Binding mode"))
            .option(Option("target").takes_value().help("Target agent id"))
            .option(Option("port").value_type<std::uint16_t>().help("Reverse WS port"))
            .option(Option("restart").help("Restart after saving")))
        .subcommand(App("remove").alias("rm").level(Level::expert).description("Remove service from config")
            .arg(Arg("id").required()))
        .example("noema service list")
        .example("noema service restart qq_deepsuki");
    (void)app.subcommand(std::move(service_cmd));

    (void)app.subcommand(App("version").group("Manage").description("Show version and process PID"));

    App config_cmd("config");
    (void)config_cmd.group("Config").level(Level::more).description("Inspect or validate config JSON")
        .subcommand(App("path").description("Print resolved config path"))
        .subcommand(App("show").description("Print parsed config JSON"))
        .subcommand(App("validate").description("Validate config JSON file"));
    (void)app.subcommand(std::move(config_cmd));

    (void)app.subcommand(App("subos-check").group("Diagnostics").level(Level::more)
        .description("Check xlings and probe a free port")
        .option(Option("start-port").value_type<std::uint16_t>().help("Starting port for probe")));

    App subos_cmd("subos");
    (void)subos_cmd.group("Diagnostics").level(Level::expert).description("Manage xlings SubOS sandboxes")
        .subcommand(App("list").alias("ls").description("List xlings SubOS environments"))
        .subcommand(App("ps").description("List running SubOS sessions").arg(Arg("name")))
        .subcommand(App("logs").description("Tail SubOS exec logs").arg(Arg("name").required())
            .option(Option("lines").short_name('n').value_type<std::size_t>().help("Number of lines")))
        .subcommand(App("stop").description("Stop a running SubOS session").arg(Arg("name").required()));
    (void)app.subcommand(std::move(subos_cmd));

    return app;
}

}  // namespace

UTest mcpplibs_cmdline_layered{"mcpplibs.cmdline layered CLI separates common, more, and expert levels", tag{"cli"}, [] {
    using namespace mcpplibs::cmdline;

    auto app = build_test_cli();

    auto common_help = app.help_text("noema", Level::common);
    expect(common_help.contains("init"));
    expect(common_help.contains("serve"));
    expect(common_help.contains("doctor"));
    expect(common_help.contains("service"));
    expect(!common_help.contains("subos-check"));
    expect(!common_help.contains("subos "));

    auto more_help = app.help_text("noema", Level::more);
    expect(more_help.contains("config"));
    expect(more_help.contains("subos-check"));

    auto expert_help = app.help_text("noema", Level::expert);
    expect(expert_help.contains("subos"));

    auto serve_alias = app.parse_silent(Argv{"noema", "start", "-c", "tmp.json", "-p", "9090", "-w", "4", "--require-mention"});
    expect(fatal(serve_alias.has_value()));
    expect(eq(serve_alias->subcommand_name(), std::string_view{"serve"}));
    auto sub = serve_alias->subcommand();
    expect(fatal(sub.has_value()));
    expect(eq(sub->get().value("config").value_or(""), std::string{"tmp.json"}));
    expect(eq(sub->get().value_as<std::uint16_t>("port").value_or(0), static_cast<std::uint16_t>(9090)));
    expect(eq(sub->get().value_as<std::size_t>("workers").value_or(0), static_cast<std::size_t>(4)));
    expect(sub->get().is_flag_set("require-mention"));

    auto svc_ls = app.parse_silent(Argv{"noema", "svc", "ls"});
    expect(fatal(svc_ls.has_value()));
    expect(eq(svc_ls->subcommand_name(), std::string_view{"service"}));

    auto status_text = app.parse_silent(Argv{"noema", "status", "--format", "text"});
    expect(fatal(status_text.has_value()));
    auto bad_fmt = app.parse_silent(Argv{"noema", "status", "--format", "xml"});
    expect(!bad_fmt.has_value());
    expect(bad_fmt.error().is_error());

    auto bad_port = app.parse_silent(Argv{"noema", "serve", "--port", "not-a-number"});
    expect(!bad_port.has_value());
    expect(bad_port.error().is_error());

    auto syn_up = app.parse_silent(Argv{"noema", "up"});
    expect(!syn_up.has_value());
    expect(syn_up.error().hint.contains("serve"));

    auto help_res = app.parse_silent(Argv{"noema", "--help"});
    expect(!help_res.has_value());
    expect(!help_res.error().is_error());

    auto issues = lint(app, {.max_description = 48, .max_option_help = 60, .ascii_only = true});
    expect(eq(issues.size(), static_cast<std::size_t>(0)));
}};

UTest model_path_defaults{"noema.model resolves explicit config paths and builds default config", tag{"cli"}, [] {
    auto explicit_path = noema::model::resolve_config_path("custom/noema.json");
    expect(eq(explicit_path.string(), std::string{"custom/noema.json"}));

    auto defaults = noema::model::make_default_config();
    expect(eq(defaults.listen_host, std::string{"127.0.0.1"}));
    expect(eq(defaults.listen_port, static_cast<std::uint16_t>(8787)));
    expect(!defaults.web_dist_dir.empty());
    expect(!defaults.sessions_file.empty());
}};

import std;
import noema;
import mcpplibs.cmdline;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

UTest mcpplibs_cmdline_parsing{"mcpplibs.cmdline parses noema CLI subcommands and passes lint", tag{"cli"}, [] {
    using namespace mcpplibs::cmdline;

    App app("noema");
    (void)app.version("0.0.1-rc1")
        .description("Channel-agnostic multi-IM and multi-AI Agent bridge")
        .help_options({.layout = HelpLayout::compact})
        .option(Option("config").short_name('c').value_hint(ValueHint::file).global().help("Path to config JSON file"));

    (void)app.subcommand(App("serve")
                             .group("Runtime")
                             .description("Start RESTful control plane and channels")
                             .arg(Arg("config").value_hint(ValueHint::file))
                             .option(Option("host").takes_value().help("Override HTTP listen host"))
                             .option(Option("port").short_name('p').value_type<std::uint16_t>().help("Override HTTP port"))
                             .option(Option("workers").short_name('w').value_type<std::size_t>().help("Worker threads"))
                             .option(Option("require-mention").help("Require @mention in group chats")));

    (void)app.subcommand(App("status")
                             .group("Inspect")
                             .description("Print parsed config and routing summary")
                             .arg(Arg("config").value_hint(ValueHint::file)));

    auto ok = app.parse_silent(Argv{"noema", "serve", "-c", "tmp.json", "-p", "9090", "-w", "4", "--require-mention"});
    expect(fatal(ok.has_value()));
    expect(eq(ok->subcommand_name(), std::string_view{"serve"}));
    auto sub = ok->subcommand();
    expect(fatal(sub.has_value()));
    expect(eq(sub->get().value("config").value_or(""), std::string{"tmp.json"}));
    expect(eq(sub->get().value_as<std::uint16_t>("port").value_or(0), static_cast<std::uint16_t>(9090)));
    expect(eq(sub->get().value_as<std::size_t>("workers").value_or(0), static_cast<std::size_t>(4)));
    expect(sub->get().is_flag_set("require-mention"));

    auto bad_port = app.parse_silent(Argv{"noema", "serve", "--port", "not-a-number"});
    expect(!bad_port.has_value());
    expect(bad_port.error().is_error());

    auto help_res = app.parse_silent(Argv{"noema", "--help"});
    expect(!help_res.has_value());
    expect(!help_res.error().is_error());

    auto issues = lint(app, {.max_description = 45, .max_option_help = 60, .ascii_only = true});
    expect(eq(issues.size(), static_cast<std::size_t>(0)));
}};

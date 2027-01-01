import std;
import noema;
import noema.cli;
import mcpplibs.cmdline;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

UTest mcpplibs_cmdline_layered{"mcpplibs.cmdline layered CLI separates common, more, and expert levels", tag{"cli"}, [] {
    using namespace mcpplibs::cmdline;

    auto app = noema::cli::build_cli();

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

    auto svc_follow = app.parse_silent(Argv{"noema", "service", "logs", "qq_deepsuki", "-f", "-n", "40"});
    expect(fatal(svc_follow.has_value()));
    auto open_cmd = app.parse_silent(Argv{"noema", "open", "--print-only"});
    expect(fatal(open_cmd.has_value()));
    auto upd_cmd = app.parse_silent(Argv{"noema", "update", "--check"});
    expect(fatal(upd_cmd.has_value()));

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

UTest agent_skill_sheets_agree_with_cli{"embedded --agent-skill-doc sheets agree with CLI tree", tag{"cli"}, [] {
    auto app = noema::cli::build_cli();
    auto problems = noema::cli::check_agent_skills(app);
    if (!problems.empty()) {
        for (const auto& line : problems) {
            std::println(std::cerr, "skill check: {}", line);
        }
    }
    expect(eq(problems.size(), static_cast<std::size_t>(0)));

    auto root_help = app.help_text("noema", mcpplibs::cmdline::Level::common);
    expect(root_help.contains("--agent-skill-doc"));
    auto serve_help = app.help_text_at("serve");
    expect(fatal(serve_help.has_value()));
    expect(serve_help->contains("--agent-skill-doc"));

    auto topic_res = app.parse_silent(mcpplibs::cmdline::Argv{"noema", "--agent-skill-doc", "configuration"});
    expect(fatal(topic_res.has_value()));
    expect(topic_res->is_flag_set("agent-skill-doc"));
    expect(eq(topic_res->positional(0), std::string{"configuration"}));

    auto unknown_word = app.parse_silent(mcpplibs::cmdline::Argv{"noema", "not-a-real-cmd"});
    expect(!unknown_word.has_value());
    expect(unknown_word.error().is_error());
}};

UTest model_path_defaults{"noema.model resolves explicit config paths and builds default config", tag{"cli"}, [] {
    auto explicit_path = noema::model::resolve_config_path("custom/noema.json");
    expect(eq(explicit_path.string(), std::string{"custom/noema.json"}));

    auto expanded = noema::model::expand_home_path("~/noema-test.json");
    expect(!expanded.empty());
    expect(expanded.filename() == "noema-test.json");

    auto defaults = noema::model::make_default_config();
    expect(eq(defaults.listen_host, std::string{"127.0.0.1"}));
    expect(eq(defaults.listen_port, static_cast<std::uint16_t>(8787)));
    expect(!defaults.web_dist_dir.empty());
    expect(!defaults.sessions_file.empty());
}};

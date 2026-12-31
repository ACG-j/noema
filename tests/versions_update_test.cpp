import std;
import noema;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

namespace {

struct FakeMiyuFixture {
    std::filesystem::path dir{};
    std::filesystem::path miyu_bin{};
    std::filesystem::path other_bin{};
    std::filesystem::path log_file{};
    std::filesystem::path version_file{};
    std::filesystem::path status_file{};
    std::filesystem::path pkg_list_file{};

    explicit FakeMiyuFixture(std::string_view name) {
        auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::temp_directory_path() /
              ("noema_ver_test_" + std::string{name} + "_" + std::to_string(ticks));
        std::filesystem::create_directories(dir);
        miyu_bin = dir / "fake_miyu.sh";
        other_bin = dir / "fake_other.sh";
        log_file = dir / "calls.log";
        version_file = dir / "version.txt";
        status_file = dir / "status.json";
        pkg_list_file = dir / "pkg_list.json";
        write_text(version_file, "1.0.0\n");
        write_text(pkg_list_file, R"([{"package":"im","version":"0.3.39","status":"running"}])");
    }

    ~FakeMiyuFixture() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }

    static void write_text(const std::filesystem::path& p, std::string_view text) {
        std::ofstream ofs(p, std::ios::binary | std::ios::trunc);
        ofs << text;
    }

    static std::string read_text(const std::filesystem::path& p) {
        std::ifstream ifs(p, std::ios::binary);
        return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
    }

    static void make_exec(const std::filesystem::path& p, std::string_view content) {
        write_text(p, content);
        std::filesystem::permissions(
            p,
            std::filesystem::perms::owner_all | std::filesystem::perms::group_read | std::filesystem::perms::group_exec,
            std::filesystem::perm_options::replace);
    }

    void install_script(std::string_view body) const {
        std::string script = "#!/usr/bin/env sh\n";
        script += "echo \"$*\" >> \"" + log_file.string() + "\"\n";
        script += body;
        make_exec(miyu_bin, script);
    }

    void install_other_agent() const {
        std::string script = "#!/usr/bin/env sh\n";
        script += "echo \"other:$*\" >> \"" + log_file.string() + "\"\n";
        script += "case \"$*\" in\n  status) exit 0 ;;\n  restart) exit 0 ;;\n  *) exit 2 ;;\nesac\n";
        make_exec(other_bin, script);
    }

    std::string calls() const { return read_text(log_file); }

    int count_calls(std::string_view needle) const {
        int count = 0;
        std::istringstream iss{calls()};
        std::string line;
        while (std::getline(iss, line)) {
            if (line == needle) ++count;
        }
        return count;
    }

    noema::model::AppConfig make_config(
        std::vector<std::string> status_args = {"im", "status"},
        std::string custom_status_file = {},
        bool with_other_native_before = false) const {
        noema::model::AppConfig cfg{};
        auto make_other = [&] {
            return noema::model::ManagedServiceConfig{
                .id = "other_native",
                .label = "Other Native",
                .role = "native_agent",
                .kind = "command",
                .command = other_bin.string(),
                .restart_args = {"restart"},
                .status_args = {"status"},
            };
        };
        if (with_other_native_before) cfg.services.push_back(make_other());
        cfg.services.push_back(noema::model::ManagedServiceConfig{
            .id = "miyu_im",
            .label = "Miyu IM",
            .role = "native_agent",
            .kind = "command",
            .command = miyu_bin.string(),
            .start_args = {"im", "start"},
            .stop_args = {"im", "stop"},
            .restart_args = {"im", "restart"},
            .status_args = std::move(status_args),
            .status_file = std::move(custom_status_file),
        });
        return cfg;
    }
};

std::string common_stub(
    const FakeMiyuFixture& fx,
    std::string_view channel = "script",
    std::string_view pkg_update_block = "echo '已更新 official：1 个软件包'; exit 0",
    std::string_view pkg_upgrade_block = "echo '没有可升级的软件包'; exit 0",
    std::string_view im_status_block = "exit 0",
    std::string_view im_restart_block = "echo 'restarted'; exit 0",
    std::string_view upgrade_block = "echo '已是最新版本 1.0.0'; exit 0",
    std::string_view pkg_list_block = {}) {
    std::string list_cmd = pkg_list_block.empty()
                               ? ("cat \"" + fx.pkg_list_file.string() + "\"; exit 0")
                               : std::string{pkg_list_block};
    std::string s;
    s += "VER=\"$(tr -d '\\n' < \"" + fx.version_file.string() + "\")\"\n";
    s += "case \"$*\" in\n";
    s += "  'upgrade --check --format json')\n";
    s += "    printf '{\"current\":\"%s\",\"latest\":\"1.0.1\",\"channel\":\"" + std::string{channel} + "\",\"self\":true,\"command\":null}\\n' \"$VER\"\n";
    s += "    exit 0 ;;\n";
    s += "  'im -V') echo 'im 0.3.39'; exit 0 ;;\n";
    s += "  'upgrade --yes') " + std::string{upgrade_block} + " ;;\n";
    s += "  'pkg list --format json') " + list_cmd + " ;;\n";
    s += "  'pkg update --yes') " + std::string{pkg_update_block} + " ;;\n";
    s += "  'pkg upgrade --yes') " + std::string{pkg_upgrade_block} + " ;;\n";
    s += "  'im status') " + std::string{im_status_block} + " ;;\n";
    s += "  'im restart') " + std::string{im_restart_block} + " ;;\n";
    s += "  *) echo \"unexpected: $*\" >&2; exit 2 ;;\n";
    s += "esac\n";
    return s;
}

std::string write_pkg_list_cmd(const FakeMiyuFixture& fx, std::string_view json) {
    return "printf '%s' '" + std::string{json} + "' > \"" + fx.pkg_list_file.string() + "\"";
}

noema::server::HttpResponseData post_update(noema::model::AppConfig cfg, std::string_view body) {
    noema::router::Router router{cfg};
    noema::server::ControlServer srv{cfg, router};
    return srv.handle_http_request({
        .method = "POST",
        .target = "/api/v1/versions/miyu/update",
        .body = std::string{body},
    });
}

}  // namespace

UTest miyu_plugin_index_and_upgrade_failures{
    "Miyu plugin update fails cleanly and does not restart on index refresh or pkg upgrade failure",
    tag{"versions"},
    [] {
        FakeMiyuFixture idx_fx{"idx_fail"};
        idx_fx.install_script(common_stub(
            idx_fx, "script",
            "echo '无法更新 official：unreachable' >&2; exit 1",
            write_pkg_list_cmd(idx_fx, R"([{"package":"im","version":"0.3.40","status":"running"}])") + "; exit 0"));
        auto idx_res = post_update(
            idx_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(idx_res.status, 500u)) << idx_res.body;
        expect(idx_res.body.contains(R"("ok": false)"));
        expect(idx_res.body.contains(R"("restarted": false)"));
        expect(idx_res.body.contains(R"("plugin_index")"));
        expect(eq(idx_fx.count_calls("upgrade --yes"), 0));
        expect(eq(idx_fx.count_calls("pkg upgrade --yes"), 0));
        expect(eq(idx_fx.count_calls("im restart"), 0));

        FakeMiyuFixture pkg_fx{"pkg_fail"};
        pkg_fx.install_script(common_stub(
            pkg_fx, "script",
            "echo '已更新 official：1 个软件包'; exit 0",
            "echo 'permission denied' >&2; exit 1"));
        auto pkg_res = post_update(
            pkg_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(pkg_res.status, 500u)) << pkg_res.body;
        expect(pkg_res.body.contains(R"("ok": false)"));
        expect(pkg_res.body.contains(R"("restarted": false)"));
        expect(pkg_res.body.contains("permission denied"));
        expect(eq(pkg_fx.count_calls("upgrade --yes"), 0));
        expect(eq(pkg_fx.count_calls("im restart"), 0));
    }};

UTest miyu_pkg_list_version_diff_truth{
    "Plugin update trusts pkg list JSON version diff over localized stdout text",
    tag{"versions"},
    [] {
        // Fake localized 'upgraded' stdout with unchanged JSON version -> unchanged, no restart
        FakeMiyuFixture fake_fx{"fake_stdout"};
        fake_fx.install_script(common_stub(
            fake_fx, "script",
            "exit 0",
            "echo '已升级 im 0.3.39 → 0.3.40'; exit 0"));
        auto fake_res = post_update(
            fake_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(fake_res.status, 200u)) << fake_res.body;
        expect(fake_res.body.contains(R"("ok": true)"));
        expect(fake_res.body.contains(R"("updated": false)"));
        expect(fake_res.body.contains(R"("restarted": false)"));
        expect(fake_res.body.contains(R"("unchanged")"));
        expect(eq(fake_fx.count_calls("im restart"), 0));

        // Silent stdout with changed JSON version -> updated, running IM restarted, im status never trusted
        FakeMiyuFixture real_fx{"real_json_diff"};
        real_fx.install_other_agent();
        real_fx.install_script(common_stub(
            real_fx, "script",
            "exit 0",
            write_pkg_list_cmd(real_fx, R"([{"package":"im","version":"0.3.40","status":"running"}])") + "; exit 0",
            "exit 0"));
        auto real_res = post_update(
            real_fx.make_config({"im", "status"}, {}, true),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(real_res.status, 200u)) << real_res.body;
        expect(real_res.body.contains(R"("ok": true)"));
        expect(real_res.body.contains(R"("updated": true)"));
        expect(real_res.body.contains(R"("restarted": true)"));
        expect(real_res.body.contains("im 0.3.39 -> 0.3.40"));
        expect(eq(real_fx.count_calls("im status"), 0));
        expect(eq(real_fx.count_calls("im restart"), 1));
        expect(eq(real_fx.count_calls("other:restart"), 0));

        // Shadowed duplicate entry ignored; active entry drives status & version
        FakeMiyuFixture sh_fx{"shadowed"};
        FakeMiyuFixture::write_text(
            sh_fx.pkg_list_file,
            R"([{"package":"im","shadowed":{"by":"distro","version":"0.3.38"}},{"package":"im","version":"0.3.39","status":"running"}])");
        sh_fx.install_script(common_stub(
            sh_fx, "script",
            "exit 0",
            write_pkg_list_cmd(
                sh_fx,
                R"([{"package":"im","shadowed":{"by":"distro","version":"0.3.38"}},{"package":"im","version":"0.3.40","status":"running"}])") +
                "; exit 0"));
        auto sh_res = post_update(
            sh_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(sh_res.status, 200u)) << sh_res.body;
        expect(sh_res.body.contains(R"("updated": true)"));
        expect(sh_res.body.contains(R"("restarted": true)"));
        expect(eq(sh_fx.count_calls("im restart"), 1));
    }};

UTest miyu_stopped_stale_status_and_opt_out{
    "Stopped IM in pkg list JSON is never woken even when im status exits 0 and stale status.json claims running",
    tag{"versions"},
    [] {
        // Stopped in pkg list + exit 0 from im status + stale status.json{"running":true}
        FakeMiyuFixture fx{"stopped_stale"};
        FakeMiyuFixture::write_text(fx.pkg_list_file, R"([{"package":"im","version":"0.3.39","status":"stopped"}])");
        FakeMiyuFixture::write_text(fx.status_file, R"({"running":true})");
        fx.install_script(common_stub(
            fx, "script",
            "exit 0",
            write_pkg_list_cmd(fx, R"([{"package":"im","version":"0.3.40","status":"stopped"}])") + "; exit 0",
            "exit 0"));
        auto res = post_update(
            fx.make_config({"im", "status"}, fx.status_file.string()),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(res.status, 200u)) << res.body;
        expect(res.body.contains(R"("ok": true)"));
        expect(res.body.contains(R"("updated": true)"));
        expect(res.body.contains(R"("restarted": false)"));
        expect(eq(fx.count_calls("im status"), 0));
        expect(eq(fx.count_calls("im restart"), 0));

        // restart_after_update=false skips restart even when IM is running and upgraded
        FakeMiyuFixture opt_fx{"opt_out"};
        opt_fx.install_script(common_stub(
            opt_fx, "script",
            "exit 0",
            write_pkg_list_cmd(opt_fx, R"([{"package":"im","version":"0.3.40","status":"running"}])") + "; exit 0",
            "exit 0"));
        auto opt_res = post_update(
            opt_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":false})");
        expect(eq(opt_res.status, 200u)) << opt_res.body;
        expect(opt_res.body.contains(R"("updated": true)"));
        expect(opt_res.body.contains(R"("restarted": false)"));
        expect(eq(opt_fx.count_calls("im status"), 0));
        expect(eq(opt_fx.count_calls("im restart"), 0));
    }};

UTest miyu_non_im_plugin_and_unrelated_native_agent{
    "Non-IM plugin updates do not restart miyu_im, and unrelated native_agent is never restarted",
    tag{"versions"},
    [] {
        FakeMiyuFixture fx{"non_im"};
        fx.install_other_agent();
        FakeMiyuFixture::write_text(
            fx.pkg_list_file,
            R"([{"package":"im","version":"0.3.39","status":"running"},{"package":"foo","version":"1.0.0","status":"running"}])");
        fx.install_script(common_stub(
            fx, "script",
            "exit 0",
            write_pkg_list_cmd(
                fx,
                R"([{"package":"im","version":"0.3.39","status":"running"},{"package":"foo","version":"1.1.0","status":"running"}])") +
                "; exit 0"));
        auto res = post_update(
            fx.make_config({"im", "status"}, {}, true),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(res.status, 200u)) << res.body;
        expect(res.body.contains(R"("ok": true)"));
        expect(res.body.contains(R"("updated": true)"));
        expect(res.body.contains(R"("restarted": false)"));
        expect(res.body.contains("foo 1.0.0 -> 1.1.0"));
        expect(eq(fx.count_calls("im restart"), 0));
        expect(eq(fx.count_calls("other:restart"), 0));

        // Core updated still does NOT restart unrelated native_agent
        FakeMiyuFixture core_fx{"core_no_other"};
        core_fx.install_other_agent();
        std::string up = "echo '1.0.1' > \"" + core_fx.version_file.string() + "\"; exit 0";
        core_fx.install_script(common_stub(core_fx, "script", "exit 0", "exit 0", "exit 0", "exit 0", up));
        auto core_res = post_update(
            core_fx.make_config({"im", "status"}, {}, true),
            R"({"refresh_index":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(core_res.status, 200u)) << core_res.body;
        expect(core_res.body.contains(R"("restarted": true)"));
        expect(eq(core_fx.count_calls("im restart"), 1));
        expect(eq(core_fx.count_calls("other:restart"), 0));
    }};

UTest miyu_pkg_list_detection_failures_are_conservative{
    "Failures or invalid output from pkg list JSON fail conservatively and never wake stopped services",
    tag{"versions"},
    [] {
        // Pre-update pkg list failure -> plugin update fails HTTP 500, no pkg upgrade, no restart
        FakeMiyuFixture pre_fx{"pre_fail"};
        pre_fx.install_script(common_stub(
            pre_fx, "script", "exit 0",
            write_pkg_list_cmd(pre_fx, R"([{"package":"im","version":"0.3.40","status":"running"}])") + "; exit 0",
            "exit 0", "exit 0", "exit 0",
            "echo 'core offline' >&2; exit 1"));
        auto pre_res = post_update(
            pre_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(pre_res.status, 500u)) << pre_res.body;
        expect(pre_res.body.contains(R"("ok": false)"));
        expect(pre_res.body.contains(R"("restarted": false)"));
        expect(eq(pre_fx.count_calls("pkg update --yes"), 0));
        expect(eq(pre_fx.count_calls("pkg upgrade --yes"), 0));
        expect(eq(pre_fx.count_calls("im restart"), 0));

        // Post-update pkg list invalid JSON -> HTTP 500, updated=false, no restart
        FakeMiyuFixture post_fx{"post_bad_json"};
        post_fx.install_script(common_stub(
            post_fx, "script", "exit 0",
            "printf '{not-json' > \"" + post_fx.pkg_list_file.string() + "\"; exit 0"));
        auto post_res = post_update(
            post_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(post_res.status, 500u)) << post_res.body;
        expect(post_res.body.contains(R"("ok": false)"));
        expect(post_res.body.contains(R"("updated": false)"));
        expect(post_res.body.contains(R"("restarted": false)"));
        expect(eq(post_fx.count_calls("im restart"), 0));

        // Core updated while pre-update pkg list fails -> core ok, IM NOT woken (conservative)
        FakeMiyuFixture core_fail_fx{"core_pre_fail"};
        std::string up = "echo '1.0.1' > \"" + core_fail_fx.version_file.string() + "\"; exit 0";
        core_fail_fx.install_script(common_stub(
            core_fail_fx, "script", "exit 0", "exit 0", "exit 0", "exit 0", up,
            "echo 'list broken' >&2; exit 1"));
        auto core_fail_res = post_update(
            core_fail_fx.make_config(),
            R"({"refresh_index":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(core_fail_res.status, 200u)) << core_fail_res.body;
        expect(core_fail_res.body.contains(R"("updated": true)"));
        expect(core_fail_res.body.contains(R"("restarted": false)"));
        expect(eq(core_fail_fx.count_calls("im restart"), 0));

        // Missing im entry in valid JSON -> conservative, not woken
        FakeMiyuFixture miss_fx{"missing_im"};
        FakeMiyuFixture::write_text(miss_fx.pkg_list_file, R"([{"package":"other","version":"1.0","status":"running"}])");
        std::string up2 = "echo '1.0.1' > \"" + miss_fx.version_file.string() + "\"; exit 0";
        miss_fx.install_script(common_stub(miss_fx, "script", "exit 0", "exit 0", "exit 0", "exit 0", up2));
        auto miss_res = post_update(
            miss_fx.make_config(),
            R"({"refresh_index":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(miss_res.status, 200u)) << miss_res.body;
        expect(miss_res.body.contains(R"("restarted": false)"));
        expect(eq(miss_fx.count_calls("im restart"), 0));
    }};

UTest miyu_partial_failures_and_aur_compat{
    "Legacy API reports partial failures per step, skips restart when core unchanged, and keeps AUR policy",
    tag{"versions"},
    [] {
        // Core updated + plugin upgrade failed -> HTTP 500, core ok, plugins error, running IM restarted
        FakeMiyuFixture pf1{"core_ok_pkg_fail"};
        std::string up1 = "echo '1.0.1' > \"" + pf1.version_file.string() + "\"; exit 0";
        pf1.install_script(common_stub(pf1, "script", "exit 0", "echo 'plugin boom' >&2; exit 1", "exit 0", "exit 0", up1));
        auto r1 = post_update(
            pf1.make_config(),
            R"({"refresh_index":true,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(r1.status, 500u)) << r1.body;
        expect(r1.body.contains(R"("ok": false)"));
        expect(r1.body.contains(R"("updated": true)"));
        expect(r1.body.contains(R"("restarted": true)"));
        expect(r1.body.contains("plugin boom"));
        expect(eq(pf1.count_calls("upgrade --yes"), 1));
        expect(eq(pf1.count_calls("im restart"), 1));

        // Core updated + restart failed -> HTTP 500, updated=true, restarted=false
        FakeMiyuFixture pf2{"core_ok_restart_fail"};
        std::string up2 = "echo '1.0.1' > \"" + pf2.version_file.string() + "\"; exit 0";
        pf2.install_script(common_stub(pf2, "script", "exit 0", "exit 0", "exit 0", "echo 'restart denied' >&2; exit 1", up2));
        auto r2 = post_update(
            pf2.make_config(),
            R"({"refresh_index":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(r2.status, 500u)) << r2.body;
        expect(r2.body.contains(R"("ok": false)"));
        expect(r2.body.contains(R"("updated": true)"));
        expect(r2.body.contains(R"("restarted": false)"));
        expect(r2.body.contains("restart denied"));
        expect(eq(pf2.count_calls("im restart"), 1));

        // Core unchanged -> no restart
        FakeMiyuFixture uc{"core_unchanged"};
        uc.install_script(common_stub(uc));
        auto r3 = post_update(
            uc.make_config(),
            R"({"refresh_index":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(r3.status, 200u)) << r3.body;
        expect(r3.body.contains(R"("updated": false)"));
        expect(r3.body.contains(R"("restarted": false)"));
        expect(eq(uc.count_calls("im restart"), 0));

        // Legacy {"upgrade_plugins":true} (omitting upgrade_core) still runs both core and plugins
        FakeMiyuFixture leg{"legacy_both"};
        std::string leg_up = "echo '1.0.1' > \"" + leg.version_file.string() + "\"; exit 0";
        leg.install_script(common_stub(leg, "script", "exit 0", "echo '没有可升级的软件包'; exit 0", "exit 0", "exit 0", leg_up));
        auto lr = post_update(leg.make_config(), R"({"upgrade_plugins":true})");
        expect(eq(lr.status, 200u)) << lr.body;
        expect(lr.body.contains(R"("updated": true)"));
        expect(lr.body.contains(R"("restarted": true)"));
        expect(eq(leg.count_calls("upgrade --yes"), 1));
        expect(eq(leg.count_calls("pkg upgrade --yes"), 1));
        expect(eq(leg.count_calls("im restart"), 1));

        // Core after-version unreadable -> error, HTTP 500, never claims "已是最新版本", never restarts IM
        FakeMiyuFixture unk{"core_after_empty"};
        std::string unk_up = ": > \"" + unk.version_file.string() + "\"; exit 0";
        unk.install_script(common_stub(unk, "script", "exit 0", "exit 0", "exit 0", "exit 0", unk_up));
        auto ur = post_update(
            unk.make_config(),
            R"({"refresh_index":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(ur.status, 500u)) << ur.body;
        expect(ur.body.contains(R"("ok": false)"));
        expect(ur.body.contains(R"("updated": false)"));
        expect(ur.body.contains(R"("restarted": false)"));
        expect(!ur.body.contains("已是最新版本"));
        expect(ur.body.contains("未能确认更新后版本"));
        expect(ur.body.contains(R"("step": "core")"));
        expect(ur.body.contains(R"("status": "error")"));
        expect(eq(unk.count_calls("im restart"), 0));

        // AUR rejects core upgrade and both-false, allows plugin-only update
        FakeMiyuFixture aur{"aur"};
        aur.install_script(common_stub(aur, "aur", "exit 0", "echo '没有可升级的软件包'; exit 0"));
        expect(eq(post_update(aur.make_config(), R"({"upgrade_core":true,"upgrade_plugins":false})").status, 400u));
        expect(eq(post_update(aur.make_config(), R"({"upgrade_core":false,"upgrade_plugins":false})").status, 400u));
        auto ap = post_update(
            aur.make_config(),
            R"({"refresh_index":false,"upgrade_core":false,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(ap.status, 200u)) << ap.body;
        expect(eq(aur.count_calls("upgrade --yes"), 0));
        expect(eq(aur.count_calls("pkg update --yes"), 0));
        expect(eq(aur.count_calls("pkg upgrade --yes"), 1));
        expect(eq(aur.count_calls("im restart"), 0));
    }};

UTest miyu_core_corrupt_after_check{
    "Corrupted post-upgrade check JSON marks core error and returns HTTP 500 without spurious restart",
    tag{"versions"},
    [] {
        auto make_corrupt_stub = [](const FakeMiyuFixture& fx, std::string_view pkg_upgrade_block) {
            auto marker = fx.dir / "upgraded";
            std::string list_cmd = "cat \"" + fx.pkg_list_file.string() + "\"; exit 0";
            std::string s;
            s += "case \"$*\" in\n";
            s += "  'upgrade --check --format json')\n";
            s += "    if [ -f \"" + marker.string() + "\" ]; then echo '{corrupted json'; exit 0; fi\n";
            s += "    echo '{\"current\":\"1.0\",\"latest\":\"1.1\",\"channel\":\"script\",\"self\":true,\"command\":null}'\n";
            s += "    exit 0 ;;\n";
            s += "  'upgrade --yes') touch \"" + marker.string() + "\"; echo 'upgraded'; exit 0 ;;\n";
            s += "  'pkg list --format json') " + list_cmd + " ;;\n";
            s += "  'pkg update --yes') echo 'index ok'; exit 0 ;;\n";
            s += "  'pkg upgrade --yes') " + std::string{pkg_upgrade_block} + " ;;\n";
            s += "  'im restart') echo 'restarted'; exit 0 ;;\n";
            s += "  *) echo \"unexpected: $*\" >&2; exit 2 ;;\n";
            s += "esac\n";
            return s;
        };

        // Core-only: before=1.0, upgrade --yes exits 0, post-check returns corrupt JSON -> HTTP 500, no restart
        FakeMiyuFixture core_fx{"corrupt_core_only"};
        core_fx.install_script(make_corrupt_stub(core_fx, "echo '没有可升级的软件包'; exit 0"));
        auto cr = post_update(
            core_fx.make_config(),
            R"({"refresh_index":false,"upgrade_core":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(cr.status, 500u)) << cr.body;
        expect(cr.body.contains(R"("ok": false)"));
        expect(cr.body.contains(R"("updated": false)"));
        expect(cr.body.contains(R"("restarted": false)"));
        expect(cr.body.contains("未能确认更新后版本"));
        expect(cr.body.contains("主程序失败"));
        expect(!cr.body.contains("已是最新版本"));
        expect(cr.body.contains(R"("step": "core")"));
        expect(cr.body.contains(R"("status": "error")"));
        expect(eq(core_fx.count_calls("im restart"), 0));

        // Combined: core post-check corrupt, but IM deterministically updated 0.3.39 -> 0.3.40 -> still HTTP 500, reports all steps, restarts running IM
        FakeMiyuFixture combo_fx{"corrupt_core_im_ok"};
        combo_fx.install_script(make_corrupt_stub(
            combo_fx,
            write_pkg_list_cmd(combo_fx, R"([{"package":"im","version":"0.3.40","status":"running"}])") + "; exit 0"));
        auto mr = post_update(
            combo_fx.make_config(),
            R"({"refresh_index":true,"upgrade_core":true,"upgrade_plugins":true,"restart_after_update":true})");
        expect(eq(mr.status, 500u)) << mr.body;
        expect(mr.body.contains(R"("ok": false)"));
        expect(mr.body.contains(R"("updated": true)"));
        expect(mr.body.contains(R"("restarted": true)"));
        expect(mr.body.contains("未能确认更新后版本"));
        expect(mr.body.contains("主程序失败"));
        expect(mr.body.contains("im 0.3.39 -> 0.3.40"));
        expect(mr.body.contains("插件已更新"));
        expect(mr.body.contains("已重启 miyu_im"));
        expect(eq(combo_fx.count_calls("im restart"), 1));

        // Missing before-version -> also core error, HTTP 500, no restart
        FakeMiyuFixture bef_fx{"missing_before_ver"};
        FakeMiyuFixture::write_text(bef_fx.version_file, "\n");
        std::string bef_up = "echo '1.0.1' > \"" + bef_fx.version_file.string() + "\"; exit 0";
        bef_fx.install_script(common_stub(bef_fx, "script", "exit 0", "exit 0", "exit 0", "exit 0", bef_up));
        auto br = post_update(
            bef_fx.make_config(),
            R"({"refresh_index":false,"upgrade_core":true,"upgrade_plugins":false,"restart_after_update":true})");
        expect(eq(br.status, 500u)) << br.body;
        expect(br.body.contains(R"("ok": false)"));
        expect(br.body.contains(R"("updated": false)"));
        expect(br.body.contains(R"("restarted": false)"));
        expect(br.body.contains("未能确认更新前版本"));
        expect(br.body.contains("主程序失败"));
        expect(br.body.contains(R"("status": "error")"));
        expect(eq(bef_fx.count_calls("im restart"), 0));
    }};

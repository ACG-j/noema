import std;
import noema;
import mcpplibs.mtest;

using namespace mcpplibs::mtest;

UTest service_admin_url_endpoint{
    "GET /api/v1/services/{id}/admin-url handles static urls, missing urls, and method guards",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .services = {
                {.id = "qq_web", .label = "QQ Web", .role = "channel", .kind = "systemd_user",
                 .admin_url = "http://127.0.0.1:6099"},
                {.id = "qq_bare", .label = "QQ Bare", .role = "channel", .kind = "systemd_user"},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto ok = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_web/admin-url"});
        expect(eq(ok.status, 200u));
        expect(ok.body.contains(R"("url":"http://127.0.0.1:6099")"));
        expect(ok.body.contains(R"("dynamic":false)"));

        auto miss = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_bare/admin-url"});
        expect(eq(miss.status, 404u));
        expect(miss.body.contains("admin_url_unavailable"));

        auto bad_method = srv.handle_http_request({.method = "POST", .target = "/api/v1/services/qq_web/admin-url"});
        expect(eq(bad_method.status, 405u));
    }};

UTest service_standalone_qr_endpoint{
    "GET /api/v1/services/{id}/qr serves qrcode.png beside config.json and fails fast when missing",
    tag{"server"},
    [] {
        namespace fs = std::filesystem;
        auto tmp = fs::temp_directory_path() / "noema-standalone-qr-test";
        std::error_code ec;
        fs::remove_all(tmp, ec);
        fs::create_directories(tmp);
        auto cfg_path = tmp / "config.json";
        { std::ofstream(cfg_path) << "{}"; }
        auto qr_path = tmp / "qrcode.png";
        const std::string fake_png = "\x89PNG\r\n\x1a\nTEST";

        noema::model::AppConfig cfg{
            .services = {
                {.id = "qq_solo", .label = "QQ Solo", .role = "channel", .kind = "systemd_user",
                 .backend_config_file = cfg_path.string()},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto missing = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_solo/qr"});
        expect(eq(missing.status, 404u));
        expect(missing.body.contains("qr_not_ready"));

        { std::ofstream(qr_path, std::ios::binary) << fake_png; }
        auto ok = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_solo/qr"});
        expect(eq(ok.status, 200u));
        expect(eq(ok.content_type, std::string{"image/png"}));
        expect(eq(ok.body, fake_png));
        fs::remove_all(tmp, ec);
    }};

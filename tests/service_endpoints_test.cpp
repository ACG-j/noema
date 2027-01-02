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

UTest service_onebot_management_guards{
    "onebot_management backend validates url, auth env file, and qsign/route behavior fail-fast",
    tag{"server"},
    [] {
        noema::model::AppConfig cfg{
            .services = {
                {.id = "qq_mgmt", .label = "QQ Mgmt", .role = "channel", .kind = "systemd_user",
                 .backend_kind = "onebot_management", .backend_url = "http://127.0.0.1:6098"},
                {.id = "qq_bad", .label = "QQ Bad", .role = "channel", .kind = "systemd_user",
                 .backend_kind = "onebot_management", .backend_url = "https://127.0.0.1:6098"},
            },
        };
        noema::router::Router router{cfg};
        noema::server::ControlServer srv{cfg, router};

        auto no_env = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_mgmt/backend/status"});
        expect(eq(no_env.status, 502u));
        expect(no_env.body.contains("backend_auth_failed"));

        auto bad_url = srv.handle_http_request({.method = "GET", .target = "/api/v1/services/qq_bad/backend/status"});
        expect(eq(bad_url.status, 400u));
        expect(bad_url.body.contains("invalid_backend_url"));
    }};

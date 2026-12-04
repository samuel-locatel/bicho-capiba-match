#include <string>

#include "Test.hpp"
#include "http/HttpError.hpp"
#include "http/Middleware.hpp"
#include "http/Router.hpp"

using namespace bc::http;

namespace {

CorsConfig cfg() { return CorsConfig{{"https://bichocapiba.trackr.fm"}}; }

struct Fixture {
  Router router;
  Handler pipeline;
  Fixture() {
    router.add("GET", "/health", [](Request&) { return Response::json(200, true); });
    router.add("POST", "/match", [](Request&) -> Response {
      throw HttpError(422, "VALIDATION_ERROR", "Perfil inválido");
    });
    pipeline = compose({cors_middleware(cfg(), router), errors_middleware()},
                       [this](Request& q) { return router.dispatch(q); });
  }
  Response run(const std::string& method, const std::string& path, const std::string& origin = "",
               bool preflight = false) {
    Request q;
    q.method = method;
    q.path = path;
    q.target = path;
    if (!origin.empty()) q.headers["origin"] = origin;
    if (preflight) q.headers["access-control-request-method"] = "POST";
    return pipeline(q);
  }
};

}  // namespace

TEST(cors_allowed_origins) {
  CHECK(cors_origin_allowed("http://localhost:3000", cfg()));
  CHECK(cors_origin_allowed("http://localhost", cfg()));
  CHECK(cors_origin_allowed("http://127.0.0.1", cfg()));
  CHECK(cors_origin_allowed("http://127.0.0.1:8080", cfg()));
  CHECK(cors_origin_allowed("https://bichocapiba.trackr.fm", cfg()));
}

TEST(cors_denied_origins) {
  CHECK(!cors_origin_allowed("http://localhost.evil.com", cfg()));
  CHECK(!cors_origin_allowed("https://localhost:3000", cfg()));
  CHECK(!cors_origin_allowed("http://localhost:abc", cfg()));
  CHECK(!cors_origin_allowed("http://localhost:", cfg()));
  CHECK(!cors_origin_allowed("http://localhost:99999", cfg()));
  CHECK(!cors_origin_allowed("https://bichocapiba.trackr.fm/", cfg()));
  CHECK(!cors_origin_allowed("http://evil.com", cfg()));
  CHECK(!cors_origin_allowed("", cfg()));
}

TEST(cors_preflight_ok) {
  Fixture f;
  Response r = f.run("OPTIONS", "/match", "http://localhost:3000", true);
  CHECK_EQ(r.status, 204);
  CHECK_EQ(*r.get_header("Access-Control-Allow-Origin"), std::string("http://localhost:3000"));
  CHECK_EQ(*r.get_header("Vary"), std::string("Origin"));
  CHECK_EQ(*r.get_header("Access-Control-Allow-Methods"), std::string("POST, OPTIONS"));
  CHECK_EQ(*r.get_header("Access-Control-Allow-Headers"), std::string("Content-Type, X-Admin-Token"));
  CHECK_EQ(*r.get_header("Access-Control-Max-Age"), std::string("600"));
  CHECK(!r.get_header("Access-Control-Allow-Credentials"));
}

TEST(cors_preflight_forbidden_and_404) {
  Fixture f;
  CHECK_EQ(f.run("OPTIONS", "/match", "http://evil.com", true).status, 403);
  CHECK_EQ(f.run("OPTIONS", "/nada", "http://localhost:3000", true).status, 404);
  Response plain = f.run("OPTIONS", "/health");
  CHECK_EQ(plain.status, 204);
  CHECK_EQ(*plain.get_header("Allow"), std::string("GET, OPTIONS"));
}

TEST(cors_on_errors_and_normal) {
  Fixture f;
  Response e = f.run("POST", "/match", "http://localhost:3000");
  CHECK_EQ(e.status, 422);
  CHECK_EQ(*e.get_header("Access-Control-Allow-Origin"), std::string("http://localhost:3000"));
  Response n = f.run("GET", "/health", "http://evil.com");
  CHECK_EQ(n.status, 200);
  CHECK(!n.get_header("Access-Control-Allow-Origin"));
  CHECK_EQ(*n.get_header("Vary"), std::string("Origin"));
  Response none = f.run("GET", "/health");
  CHECK(!none.get_header("Access-Control-Allow-Origin"));
  CHECK_EQ(*none.get_header("Vary"), std::string("Origin"));
  CHECK_EQ(*f.run("OPTIONS", "/match", "http://evil.com", true).get_header("Vary"), std::string("Origin"));
  Response nf = f.run("GET", "/nada", "http://localhost:3000");
  CHECK_EQ(nf.status, 404);
  CHECK(nf.get_header("Access-Control-Allow-Origin").has_value());
}

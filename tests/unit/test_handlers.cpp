#include <memory>
#include <mutex>
#include <string>

#include "Test.hpp"
#include "app/Catalog.hpp"
#include "app/Config.hpp"
#include "app/Handlers.hpp"
#include "http/HttpError.hpp"
#include "http/Middleware.hpp"
#include "http/Router.hpp"
#include "ml/matcher.hpp"

using namespace bc;

namespace {

std::string fixture(const std::string& name) { return bctest::option("fixtures", "tests/fixtures") + "/" + name; }

struct Env {
  app::CatalogStore store;
  match::Matcher matcher;
  app::Config cfg;
  http::Router router;
  std::unique_ptr<app::AppContext> ctx;
  http::Handler pipeline;

  explicit Env(const std::string& catalog) {
    cfg.catalog_path = fixture(catalog);
    store.replace(app::load_catalog(cfg.catalog_path));
    ctx.reset(new app::AppContext{store, matcher, cfg});
    app::register_routes(router, *ctx);
    pipeline = http::compose({http::errors_middleware()}, [this](http::Request& r) { return router.dispatch(r); });
  }

  http::Response post(const std::string& path, const std::string& body) {
    http::Request r;
    r.method = "POST";
    r.path = r.target = path;
    r.headers["content-type"] = "application/json";
    r.body = body;
    return pipeline(r);
  }
};

std::string code_of(const http::Response& r) {
  return json::parse(r.body).find("error")->find("code")->as_string();
}

}  // namespace

TEST(handlers_reload_in_progress_409) {
  Env e("catalog_5.json");
  {
    std::lock_guard<std::mutex> hold(e.store.reload_mutex());
    http::Response r = e.post("/catalog/reload", "");
    CHECK_EQ(r.status, 409);
    CHECK_EQ(code_of(r), std::string("RELOAD_IN_PROGRESS"));
  }
  CHECK_EQ(e.post("/catalog/reload", "").status, 200);
}

TEST(handlers_catalog_empty_503) {
  Env e("catalog_all_adotado.json");
  CHECK_EQ(e.store.snapshot()->pets.size(), 0u);
  CHECK_EQ(e.store.snapshot()->skipped, 1u);
  http::Response r = e.post("/match", R"({"sonho":{}})");
  CHECK_EQ(r.status, 503);
  CHECK_EQ(code_of(r), std::string("CATALOG_EMPTY"));
  CHECK_EQ(e.post("/match", "{}").status, 422);
}

TEST(handlers_missing_pet_is_500_not_null) {
  Env e("catalog_5.json");
  auto cat = std::make_shared<app::Catalog>(*e.store.snapshot());
  match::Pet ghost = cat->ml_pets[0];
  ghost.id = "fantasma";
  cat->ml_pets = {ghost};
  e.store.replace(cat);
  http::Response r = e.post("/match", R"({"sonho":{}})");
  CHECK_EQ(r.status, 500);
  CHECK_EQ(code_of(r), std::string("INTERNAL_ERROR"));
  CHECK(r.body.find("fantasma") == std::string::npos);
}

TEST(handlers_errors_middleware_500_generic) {
  http::Handler h = http::compose({http::errors_middleware()},
                                  [](http::Request&) -> http::Response { throw std::runtime_error("segredo interno"); });
  http::Request r;
  r.method = "GET";
  r.path = "/x";
  http::Response resp = h(r);
  CHECK_EQ(resp.status, 500);
  CHECK_EQ(code_of(resp), std::string("INTERNAL_ERROR"));
  CHECK(resp.body.find("segredo") == std::string::npos);
  http::Handler odd = http::compose({http::errors_middleware()}, [](http::Request&) -> http::Response { throw 42; });
  CHECK_EQ(odd(r).status, 500);
}

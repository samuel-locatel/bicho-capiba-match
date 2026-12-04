#include <map>
#include <string>

#include "Test.hpp"
#include "app/Config.hpp"

using namespace bc::app;

namespace {

ConfigResult run(std::vector<std::string> args, std::map<std::string, std::string> env = {}) {
  return parse_config(
      args,
      [env](const char* k) -> std::optional<std::string> {
        auto it = env.find(k);
        if (it == env.end()) return std::nullopt;
        return it->second;
      },
      8);
}

}  // namespace

TEST(config_defaults) {
  ConfigResult r = run({});
  REQUIRE(r.errors.empty());
  CHECK_EQ(r.config.host, std::string("127.0.0.1"));
  CHECK_EQ(r.config.port, 8080);
  CHECK_EQ(r.config.catalog_path, std::string("data/catalog.json"));
  CHECK_EQ(r.config.model_path, std::string("models/match_model.txt"));
  CHECK_EQ(r.config.threads, 8u);
  CHECK_EQ(r.config.queue, 64u);
  CHECK_EQ(r.config.max_body, 65536u);
  REQUIRE(r.config.cors_origins.size() == 1);
  CHECK_EQ(r.config.cors_origins[0], std::string("https://bichocapiba.trackr.fm"));
  CHECK(r.config.admin_token.empty());
  CHECK_EQ(parse_config({}, [](const char*) { return std::optional<std::string>(); }, 0).config.threads, 2u);
  CHECK_EQ(parse_config({}, [](const char*) { return std::optional<std::string>(); }, 500).config.threads, 64u);
}

TEST(config_precedence_arg_over_env) {
  ConfigResult r = run({"--port", "9000", "--catalog=x.json"}, {{"MATCH_PORT", "7000"}, {"MATCH_HOST", "0.0.0.0"}});
  REQUIRE(r.errors.empty());
  CHECK_EQ(r.config.port, 9000);
  CHECK_EQ(r.config.host, std::string("0.0.0.0"));
  CHECK_EQ(r.config.catalog_path, std::string("x.json"));
  CHECK_EQ(run({}, {{"MATCH_PORT", "7000"}}).config.port, 7000);
  CHECK_EQ(run({"--port", "0"}).config.port, 0);
}

TEST(config_collects_all_errors) {
  ConfigResult r = run({"--port", "70000", "--threads", "0", "--queue", "5000", "--host", "localhost", "--bogus", "1"},
                       {{"MATCH_ADMIN_TOKEN", "curto"}, {"MATCH_CORS_ORIGINS", "http://ok.com,ftp://x,https://y.com/"}});
  CHECK_EQ(r.errors.size(), 8u);
  CHECK(!run({"--max-body", "100"}).errors.empty());
  CHECK(!run({"--catalog", ""}).errors.empty());
  CHECK(!run({"--port"}).errors.empty());
  CHECK(!run({"--port", "-1"}).errors.empty());
  CHECK(!run({"solto"}).errors.empty());
}

TEST(config_env_lists) {
  ConfigResult r = run({}, {{"MATCH_CORS_ORIGINS", "https://a.com, http://b.com:3000"},
                            {"MATCH_ADMIN_TOKEN", "segredo123"}});
  REQUIRE(r.errors.empty());
  REQUIRE(r.config.cors_origins.size() == 2);
  CHECK_EQ(r.config.cors_origins[1], std::string("http://b.com:3000"));
  CHECK_EQ(r.config.admin_token, std::string("segredo123"));
  CHECK(run({"--help"}).help);
}

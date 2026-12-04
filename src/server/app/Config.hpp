#pragma once

#include <cstddef>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace bc::app {

struct Config {
  std::string host = "127.0.0.1";
  int port = 8080;
  std::string catalog_path = "data/catalog.json";
  std::string model_path = "models/match_model.txt";
  std::size_t threads = 0;
  std::size_t queue = 64;
  std::vector<std::string> cors_origins{"https://bichocapiba.trackr.fm"};
  std::string admin_token;
  std::size_t max_body = 65536;
};

struct ConfigResult {
  Config config;
  std::vector<std::string> errors;
  bool help = false;
};

using EnvLookup = std::function<std::optional<std::string>(const char*)>;

ConfigResult parse_config(const std::vector<std::string>& args, const EnvLookup& env, unsigned hardware_threads);

std::string usage();

}  // namespace bc::app

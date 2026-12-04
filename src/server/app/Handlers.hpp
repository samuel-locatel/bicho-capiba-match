#pragma once

#include <chrono>
#include <string>

#include "app/Catalog.hpp"
#include "app/Config.hpp"
#include "http/Router.hpp"
#include "ml/matcher.hpp"

namespace bc::app {

struct AppContext {
  CatalogStore& store;
  const match::Matcher& matcher;
  const Config& config;
  std::chrono::steady_clock::time_point started = std::chrono::steady_clock::now();
};

void register_routes(http::Router& router, AppContext& ctx);

// Comparação em tempo constante (o tamanho do token esperado não vaza pelo laço).
bool constant_time_equals(const std::string& a, const std::string& b);

}  // namespace bc::app

#pragma once

#include <functional>
#include <string>
#include <vector>

#include "http/Request.hpp"
#include "http/Response.hpp"
#include "http/Router.hpp"

namespace bc::http {

using Middleware = std::function<Response(Request&, const Handler& next)>;

Handler compose(std::vector<Middleware> chain, Handler final_handler);

struct CorsConfig {
  std::vector<std::string> origins;
};

bool cors_origin_allowed(const std::string& origin, const CorsConfig& cfg);
void cors_decorate(const std::optional<std::string>& origin, const CorsConfig& cfg, Response& resp);

Middleware logging_middleware();
Middleware cors_middleware(CorsConfig cfg, const Router& router);
Middleware errors_middleware();

std::string access_line(const std::string& peer, const std::string& method, const std::string& target, int status,
                        double ms, std::size_t bytes);

}  // namespace bc::http

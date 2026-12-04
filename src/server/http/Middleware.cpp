#include "http/Middleware.hpp"

#include <chrono>
#include <cstdio>
#include <memory>

#include "app/Logger.hpp"
#include "http/HttpError.hpp"
#include "json/Json.hpp"

namespace bc::http {

Handler compose(std::vector<Middleware> chain, Handler final_handler) {
  Handler h = std::move(final_handler);
  for (auto it = chain.rbegin(); it != chain.rend(); ++it) {
    Middleware mw = *it;
    Handler next = h;
    h = [mw, next](Request& req) { return mw(req, next); };
  }
  return h;
}

namespace {

bool local_origin(const std::string& origin, const std::string& base) {
  if (origin.compare(0, base.size(), base) != 0) return false;
  if (origin.size() == base.size()) return true;
  if (origin[base.size()] != ':') return false;
  std::string port = origin.substr(base.size() + 1);
  if (port.empty() || port.size() > 5) return false;
  for (char c : port) {
    if (c < '0' || c > '9') return false;
  }
  long p = std::stol(port);
  return p >= 1 && p <= 65535;
}

}  // namespace

bool cors_origin_allowed(const std::string& origin, const CorsConfig& cfg) {
  if (origin.empty()) return false;
  for (const auto& o : cfg.origins) {
    if (o == origin) return true;
  }
  return local_origin(origin, "http://localhost") || local_origin(origin, "http://127.0.0.1");
}

void cors_decorate(const std::optional<std::string>& origin, const CorsConfig& cfg, Response& resp) {
  // A resposta depende do Origin (permitida ou não): caches precisam de Vary sempre.
  resp.header("Vary", "Origin");
  if (!origin || !cors_origin_allowed(*origin, cfg)) return;
  resp.header("Access-Control-Allow-Origin", *origin);
}

Middleware cors_middleware(CorsConfig cfg, const Router& router) {
  auto shared = std::make_shared<const CorsConfig>(std::move(cfg));
  const Router* r = &router;
  return [shared, r](Request& req, const Handler& next) -> Response {
    std::optional<std::string> origin = req.header("origin");
    if (req.method == "OPTIONS") {
      std::string allow = r->allowed_methods(req.path);
      if (allow.empty()) {
        Response resp = error_response(404, "NOT_FOUND", "Rota não encontrada");
        cors_decorate(origin, *shared, resp);
        return resp;
      }
      if (req.header("access-control-request-method")) {
        if (!origin || !cors_origin_allowed(*origin, *shared)) {
          Response forbidden = error_response(403, "FORBIDDEN_ORIGIN", "Origem não permitida");
          forbidden.header("Vary", "Origin");
          return forbidden;
        }
        Response resp = Response::no_content(204);
        cors_decorate(origin, *shared, resp);
        resp.header("Access-Control-Allow-Methods", allow);
        resp.header("Access-Control-Allow-Headers", "Content-Type, X-Admin-Token");
        resp.header("Access-Control-Max-Age", "600");
        return resp;
      }
      Response resp = Response::no_content(204);
      resp.header("Allow", allow);
      cors_decorate(origin, *shared, resp);
      return resp;
    }
    Response resp = next(req);
    cors_decorate(origin, *shared, resp);
    return resp;
  };
}

Middleware errors_middleware() {
  return [](Request& req, const Handler& next) -> Response {
    try {
      return next(req);
    } catch (const HttpError& e) {
      return error_response(e);
    } catch (const json::ParseError& e) {
      json::Value extra = json::Value::object();
      extra.set("linha", e.line);
      extra.set("coluna", e.column);
      return error_response(400, "INVALID_JSON", std::string("JSON inválido: ") + e.what(), nullptr, extra);
    } catch (const std::exception& e) {
      app::log_error(std::string("exceção no handler ") + req.method + " " + req.path + ": " + e.what());
      return error_response(500, "INTERNAL_ERROR", "Erro interno");
    } catch (...) {
      app::log_error("exceção desconhecida no handler " + req.method + " " + req.path);
      return error_response(500, "INTERNAL_ERROR", "Erro interno");
    }
  };
}

std::string access_line(const std::string& peer, const std::string& method, const std::string& target, int status,
                        double ms, std::size_t bytes) {
  char msbuf[32];
  std::snprintf(msbuf, sizeof msbuf, "%.1fms", ms);
  return app::iso_utc_now() + " " + peer + " " + method + " " + target + " " + std::to_string(status) + " " +
         msbuf + " " + std::to_string(bytes) + "B";
}

Middleware logging_middleware() {
  return [](Request& req, const Handler& next) -> Response {
    auto t0 = std::chrono::steady_clock::now();
    Response resp = next(req);
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    if (app::Logger::instance().enabled(app::Level::Info)) {
      app::Logger::instance().write_raw(access_line(req.peer, req.method, req.target, resp.status, ms,
                                                    resp.body.size()));
    }
    return resp;
  };
}

}  // namespace bc::http

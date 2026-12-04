#include "app/Handlers.hpp"

#include <mutex>
#include <stdexcept>

#include "app/Errors.hpp"
#include "app/Logger.hpp"
#include "app/MlAdapter.hpp"
#include "app/Normalize.hpp"
#include "app/Validation.hpp"
#include "http/HttpError.hpp"
#include "http/Response.hpp"

namespace bc::app {

using http::HttpError;
using http::Request;
using http::Response;
using json::Value;

bool constant_time_equals(const std::string& a, const std::string& b) {
  unsigned diff = static_cast<unsigned>(a.size() ^ b.size());
  for (std::size_t i = 0; i < b.size(); ++i) {
    unsigned char ca = i < a.size() ? static_cast<unsigned char>(a[i]) : 0;
    diff |= static_cast<unsigned>(ca ^ static_cast<unsigned char>(b[i]));
  }
  return diff == 0 && !b.empty();
}

namespace {

Value or_null(const std::string& s) { return s.empty() ? Value(nullptr) : Value(s); }

bool parse_query_int(const std::string& s, unsigned long long lo, unsigned long long hi, unsigned long long* out) {
  if (s.empty() || s.size() > 10) return false;
  unsigned long long v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<unsigned long long>(c - '0');
  }
  if (v < lo || v > hi) return false;
  *out = v;
  return true;
}

std::shared_ptr<const Catalog> require_snapshot(const CatalogStore& store) {
  auto cat = store.snapshot();
  if (!cat) throw HttpError(503, "CATALOG_EMPTY", "Catálogo não carregado");
  return cat;
}

Response health(AppContext& ctx, Request&) {
  auto cat = ctx.store.snapshot();
  auto up = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now() - ctx.started).count();
  Value r = Value::object();
  r.set("ok", true);
  r.set("uptimeSegundos", static_cast<long long>(up));
  r.set("pets", cat ? cat->pets.size() : 0u);
  r.set("catalogoCarregadoEm", cat ? or_null(cat->loaded_at) : Value(nullptr));
  r.set("catalogoGeradoEm", cat ? or_null(cat->generated_at) : Value(nullptr));
  r.set("modeloTreinado", ctx.matcher.model().treinado);
  return http::ok_response(std::move(r));
}

Response list_pets(AppContext& ctx, Request& req) {
  ErrorList errs;
  std::optional<std::string> especie;
  unsigned long long limite = 20, offset = 0;
  if (auto it = req.query.find("especie"); it != req.query.end() && !it->second.empty()) {
    std::string n = normalize(it->second);
    if (it->second.size() > 50 || n.empty()) errs.add("especie", "deve ser string de 1 a 50 caracteres");
    else especie = n;
  }
  if (auto it = req.query.find("limite"); it != req.query.end()) {
    if (!parse_query_int(it->second, 1, 100, &limite)) errs.add("limite", "deve ser inteiro entre 1 e 100");
  }
  if (auto it = req.query.find("offset"); it != req.query.end()) {
    if (!parse_query_int(it->second, 0, 1000000000ULL, &offset)) errs.add("offset", "deve ser inteiro >= 0");
  }
  if (!errs.empty()) throw HttpError(422, "VALIDATION_ERROR", "Query inválida", errs.to_json(), errs.extra());

  auto cat = require_snapshot(ctx.store);
  Value pets = Value::array();
  std::size_t total = 0;
  for (std::size_t i = 0; i < cat->pets.size(); ++i) {
    if (especie && cat->ml_pets[i].especie != *especie) continue;
    if (total >= offset && total < offset + limite) pets.push(cat->pets[i].json);
    ++total;
  }
  Value r = Value::object();
  r.set("pets", std::move(pets));
  r.set("total", total);
  r.set("limite", limite);
  r.set("offset", offset);
  return http::ok_response(std::move(r));
}

Response get_pet(AppContext& ctx, Request& req) {
  auto cat = require_snapshot(ctx.store);
  auto it = cat->by_id.find(req.params["id"]);
  if (it == cat->by_id.end()) throw HttpError(404, "PET_NOT_FOUND", "Pet não encontrado");
  return http::ok_response(cat->pets[it->second].json);
}

Response match_handler(AppContext& ctx, Request& req) {
  std::string ct = req.header("content-type").value_or("");
  for (char& ch : ct) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  if (ct.rfind("application/json", 0) != 0) {
    throw HttpError(415, "UNSUPPORTED_MEDIA_TYPE", "Content-Type deve ser application/json");
  }
  Value body = json::parse(req.body, json::kRequestParseOptions);
  MatchValidation v = validate_match_request(body);
  if (!v.request) throw HttpError(422, "VALIDATION_ERROR", "Perfil inválido", v.errors.to_json(), v.errors.extra());
  MatchRequest& mr = *v.request;

  auto cat = ctx.store.snapshot();
  if (!cat || cat->pets.empty()) throw HttpError(503, "CATALOG_EMPTY", "Catálogo sem pets");
  if (mr.query.sonho.especieObrigatoria) {
    ErrorList errs;
    std::string permitidas;
    for (const auto& e : cat->especies) permitidas += (permitidas.empty() ? "" : ", ") + e;
    for (std::size_t i = 0; i < mr.query.sonho.especies.size(); ++i) {
      if (!cat->especies.count(mr.query.sonho.especies[i])) {
        errs.add("sonho.especies[" + std::to_string(i) + "]",
                 "espécie '" + mr.especies_originais[i] + "' não existe no catálogo; permitidas: " + permitidas);
      }
    }
    if (!errs.empty()) throw HttpError(422, "VALIDATION_ERROR", "Perfil inválido", errs.to_json(), errs.extra());
  }

  const match::Model& model = ctx.matcher.model();
  match::MatchConfig cfg{model.k, mr.limite, model.alpha};
  std::vector<match::MatchResult> rs;
  try {
    rs = ctx.matcher.rank(cat->ml_pets, mr.query, cfg);
  } catch (const std::invalid_argument& e) {
    log_warn(std::string("Matcher::rank rejeitou uma consulta que o validador aceitou: ") + e.what());
    throw HttpError(422, "VALIDATION_ERROR", std::string("Perfil inválido: ") + e.what());
  }

  Value r = Value::object();
  r.set("avaliados", cat->ml_pets.size());
  r.set("modeloTreinado", model.treinado);
  r.set("catalogoGeradoEm", or_null(cat->generated_at));
  r.set("resultados", results_to_json(rs, *cat, model));
  return http::ok_response(std::move(r));
}

Response reload(AppContext& ctx, Request& req) {
  if (!ctx.config.admin_token.empty()) {
    auto tok = req.header("x-admin-token");
    if (!tok || !constant_time_equals(*tok, ctx.config.admin_token)) {
      throw HttpError(401, "UNAUTHORIZED", "Token de administração ausente ou inválido");
    }
  }
  std::unique_lock<std::mutex> lk(ctx.store.reload_mutex(), std::try_to_lock);
  if (!lk.owns_lock()) throw HttpError(409, "RELOAD_IN_PROGRESS", "Já existe um reload em andamento");
  std::shared_ptr<const Catalog> fresh;
  try {
    fresh = load_catalog(ctx.config.catalog_path);
  } catch (const HttpError& e) {
    log_warn(std::string("reload do catálogo falhou (mantido o anterior): ") + e.code + " " + e.what());
    throw;
  }
  ctx.store.replace(fresh);
  log_info("catálogo recarregado: " + std::to_string(fresh->pets.size()) + " pets, " +
           std::to_string(fresh->skipped) + " ignorados");
  Value r = Value::object();
  r.set("pets", fresh->pets.size());
  r.set("ignorados", fresh->skipped);
  r.set("carregadoEm", or_null(fresh->loaded_at));
  r.set("geradoEm", or_null(fresh->generated_at));
  return http::ok_response(std::move(r));
}

Response model_handler(AppContext& ctx, Request&) { return http::ok_response(model_to_json(ctx.matcher.model())); }

}  // namespace

void register_routes(http::Router& router, AppContext& ctx) {
  AppContext* c = &ctx;
  router.add("GET", "/health", [c](Request& r) { return health(*c, r); });
  router.add("GET", "/pets", [c](Request& r) { return list_pets(*c, r); });
  router.add("GET", "/pets/:id", [c](Request& r) { return get_pet(*c, r); });
  router.add("POST", "/match", [c](Request& r) { return match_handler(*c, r); });
  router.add("POST", "/catalog/reload", [c](Request& r) { return reload(*c, r); });
  router.add("GET", "/model", [c](Request& r) { return model_handler(*c, r); });
}

}  // namespace bc::app

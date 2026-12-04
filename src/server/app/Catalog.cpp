#include "app/Catalog.hpp"

#include <sys/stat.h>

#include <cerrno>
#include <cstring>
#include <algorithm>
#include <fstream>
#include <unordered_set>

#include "app/Errors.hpp"
#include "app/Logger.hpp"
#include "app/MlAdapter.hpp"
#include "app/Normalize.hpp"
#include "http/HttpError.hpp"

namespace bc::app {

using json::Value;

namespace {

[[noreturn]] void invalid(const std::string& message, Value details = Value::array(), Value extra = nullptr) {
  throw http::HttpError(422, "CATALOG_INVALID", message, std::move(details), std::move(extra));
}

bool absent_or_null(const Value* v) { return v == nullptr || v->is_null(); }

bool is_http_url(const std::string& s) {
  return s.rfind("http://", 0) == 0 || s.rfind("https://", 0) == 0;
}

void check_string(const Value& item, const char* key, const std::string& at, std::size_t min, std::size_t max,
                  bool nullable, ErrorList& errs) {
  const Value* v = item.find(key);
  if (absent_or_null(v)) {
    if (!nullable) errs.add(at + "." + key, "obrigatório (string de " + std::to_string(min) + " a " + std::to_string(max) + " caracteres)");
    return;
  }
  if (!v->is_string() || v->as_string().size() < min || v->as_string().size() > max) {
    errs.add(at + "." + key, std::string("deve ser string de ") + std::to_string(min) + " a " + std::to_string(max) +
                                 " caracteres" + (nullable ? " ou null" : ""));
  }
}

void check_enum(const Value& item, const char* key, const std::string& at, std::initializer_list<const char*> allowed,
                ErrorList& errs) {
  const Value* v = item.find(key);
  bool ok = false;
  if (v && v->is_string()) {
    for (const char* a : allowed) ok = ok || v->as_string() == a;
  }
  if (!ok) {
    std::string list;
    for (const char* a : allowed) list += (list.empty() ? "" : ", ") + std::string(a);
    errs.add(at + "." + key, "valor deve ser um de: " + list);
  }
}

void check_opt_bool(const Value& item, const char* key, const std::string& at, ErrorList& errs) {
  const Value* v = item.find(key);
  if (!absent_or_null(v) && !v->is_bool()) errs.add(at + "." + key, "deve ser booleano ou null");
}

void check_opt_number(const Value* v, const std::string& campo, double lo, double hi, ErrorList& errs) {
  if (absent_or_null(v)) return;
  if (!v->is_number() || v->as_number() < lo || v->as_number() > hi) {
    errs.add(campo, "deve ser número entre " + json::dump(Value(lo)) + " e " + json::dump(Value(hi)) + " ou null");
  }
}

void check_string_array(const Value* v, const std::string& campo, std::size_t max_items, std::size_t max_len,
                        bool urls, ErrorList& errs) {
  if (absent_or_null(v)) return;
  if (!v->is_array() || v->as_array().size() > max_items) {
    errs.add(campo, "deve ser array com no máximo " + std::to_string(max_items) + " itens");
    return;
  }
  const auto& arr = v->as_array();
  for (std::size_t i = 0; i < arr.size(); ++i) {
    const Value& s = arr[i];
    if (!s.is_string() || s.as_string().empty() || s.as_string().size() > max_len ||
        (urls && !is_http_url(s.as_string()))) {
      errs.add(campo + "[" + std::to_string(i) + "]",
               urls ? "deve ser URL http(s):// com até " + std::to_string(max_len) + " caracteres"
                    : "deve ser string de 1 a " + std::to_string(max_len) + " caracteres");
      return;
    }
  }
}

void validate_pet(const Value& item, std::size_t index, std::unordered_set<std::string>& ids, ErrorList& errs) {
  std::string at = "pets[" + std::to_string(index) + "]";
  if (!item.is_object()) {
    errs.add(at, "deve ser objeto");
    return;
  }
  const Value* id = item.find("id");
  if (!id || !id->is_string() || id->as_string().empty() || id->as_string().size() > 64) {
    errs.add(at + ".id", "obrigatório (string de 1 a 64 caracteres)");
  } else if (!ids.insert(id->as_string()).second) {
    errs.add(at + ".id", "id duplicado '" + id->as_string() + "'");
  }
  check_string(item, "nome", at, 1, 100, false, errs);
  check_string(item, "especie", at, 1, 50, false, errs);
  check_string(item, "raca", at, 0, 50, true, errs);
  check_string(item, "cor", at, 0, 50, true, errs);
  check_enum(item, "sexo", at, {"M", "F"}, errs);
  check_enum(item, "porte", at, {"Pequeno", "Medio", "Grande"}, errs);
  check_opt_number(item.find("idadeAnos"), at + ".idadeAnos", 0, 40, errs);
  check_opt_bool(item, "castrado", at, errs);
  check_opt_bool(item, "sociavelAnimal", at, errs);
  check_opt_bool(item, "sociavelPessoa", at, errs);
  check_string(item, "necessidadesEspeciais", at, 0, 200, true, errs);
  check_enum(item, "statusAnimal", at, {"Disponivel", "Adotado", "Pendente"}, errs);
  check_string_array(item.find("images"), at + ".images", 10, 2048, true, errs);
  check_string_array(item.find("vacinas"), at + ".vacinas", 50, 100, false, errs);
  const Value* ong = item.find("ong");
  if (!absent_or_null(ong)) {
    if (!ong->is_object()) {
      errs.add(at + ".ong", "deve ser objeto ou null");
    } else {
      check_string(*ong, "nome", at + ".ong", 0, 200, true, errs);
      check_string(*ong, "bairro", at + ".ong", 0, 200, true, errs);
      check_string(*ong, "cidade", at + ".ong", 0, 200, true, errs);
      check_opt_number(ong->find("latitude"), at + ".ong.latitude", -90, 90, errs);
      check_opt_number(ong->find("longitude"), at + ".ong.longitude", -180, 180, errs);
    }
  }
}

std::optional<std::string> opt_string(const Value& o, const char* key) {
  const Value* v = o.find(key);
  if (absent_or_null(v)) return std::nullopt;
  return v->as_string();
}
std::optional<bool> opt_bool(const Value& o, const char* key) {
  const Value* v = o.find(key);
  if (absent_or_null(v)) return std::nullopt;
  return v->as_bool();
}
std::optional<double> opt_number(const Value& o, const char* key) {
  const Value* v = o.find(key);
  if (absent_or_null(v)) return std::nullopt;
  return v->as_number();
}
std::vector<std::string> string_list(const Value& o, const char* key) {
  std::vector<std::string> out;
  const Value* v = o.find(key);
  if (absent_or_null(v)) return out;
  for (const Value& s : v->as_array()) out.push_back(s.as_string());
  return out;
}

Value opt_json(const std::optional<std::string>& s) { return s ? Value(*s) : Value(nullptr); }
Value opt_json(const std::optional<bool>& b) { return b ? Value(*b) : Value(nullptr); }
Value opt_json(const std::optional<double>& d) { return d ? Value(*d) : Value(nullptr); }

Value pet_to_json(const PetRecord& p) {
  Value o = Value::object();
  o.set("id", p.id);
  o.set("nome", p.nome);
  o.set("especie", p.especie);
  o.set("raca", opt_json(p.raca));
  o.set("cor", opt_json(p.cor));
  o.set("sexo", p.sexo);
  o.set("porte", p.porte);
  o.set("idadeAnos", opt_json(p.idadeAnos));
  o.set("castrado", opt_json(p.castrado));
  o.set("sociavelAnimal", opt_json(p.sociavelAnimal));
  o.set("sociavelPessoa", opt_json(p.sociavelPessoa));
  o.set("necessidadesEspeciais", opt_json(p.necessidadesEspeciais));
  o.set("statusAnimal", p.statusAnimal);
  Value images = Value::array();
  for (const auto& s : p.images) images.push(s);
  o.set("images", std::move(images));
  Value vacinas = Value::array();
  for (const auto& s : p.vacinas) vacinas.push(s);
  o.set("vacinas", std::move(vacinas));
  if (p.ong) {
    Value ong = Value::object();
    ong.set("nome", opt_json(p.ong->nome));
    ong.set("bairro", opt_json(p.ong->bairro));
    ong.set("cidade", opt_json(p.ong->cidade));
    ong.set("latitude", opt_json(p.ong->latitude));
    ong.set("longitude", opt_json(p.ong->longitude));
    o.set("ong", std::move(ong));
  } else {
    o.set("ong", nullptr);
  }
  return o;
}

PetRecord build_pet(const Value& item) {
  PetRecord p;
  p.id = item.find("id")->as_string();
  p.nome = item.find("nome")->as_string();
  p.especie = item.find("especie")->as_string();
  p.raca = opt_string(item, "raca");
  p.cor = opt_string(item, "cor");
  p.sexo = item.find("sexo")->as_string();
  p.porte = item.find("porte")->as_string();
  p.idadeAnos = opt_number(item, "idadeAnos");
  p.castrado = opt_bool(item, "castrado");
  p.sociavelAnimal = opt_bool(item, "sociavelAnimal");
  p.sociavelPessoa = opt_bool(item, "sociavelPessoa");
  p.necessidadesEspeciais = opt_string(item, "necessidadesEspeciais");
  p.statusAnimal = item.find("statusAnimal")->as_string();
  p.images = string_list(item, "images");
  p.vacinas = string_list(item, "vacinas");
  const Value* ong = item.find("ong");
  if (!absent_or_null(ong)) {
    OngInfo o;
    o.nome = opt_string(*ong, "nome");
    o.bairro = opt_string(*ong, "bairro");
    o.cidade = opt_string(*ong, "cidade");
    o.latitude = opt_number(*ong, "latitude");
    o.longitude = opt_number(*ong, "longitude");
    p.ong = std::move(o);
  }
  p.json = pet_to_json(p);
  return p;
}

}  // namespace

std::shared_ptr<const Catalog> build_catalog(const Value& root, const std::string& loaded_at) {
  if (!root.is_object()) invalid("Catálogo inválido: a raiz deve ser um objeto");
  const Value* version = root.find("version");
  if (!version || !version->is_number() || version->as_number() != 1) invalid("Catálogo inválido: version deve ser 1");
  const Value* pets = root.find("pets");
  if (!pets || !pets->is_array()) invalid("Catálogo inválido: pets deve ser um array");
  if (pets->as_array().size() > kMaxCatalogPets) {
    invalid("Catálogo inválido: no máximo " + std::to_string(kMaxCatalogPets) + " pets");
  }
  const Value* gen = root.find("generatedAt");
  const Value* src = root.find("source");
  ErrorList errs(kMaxCatalogErrors);
  if (!absent_or_null(gen) && !gen->is_string()) errs.add("generatedAt", "deve ser string");
  if (!absent_or_null(src) && !src->is_string()) errs.add("source", "deve ser string");

  std::unordered_set<std::string> ids;
  const auto& arr = pets->as_array();
  for (std::size_t i = 0; i < arr.size() && !errs.truncated(); ++i) validate_pet(arr[i], i, ids, errs);
  if (!errs.empty()) {
    invalid("Catálogo inválido: " + std::to_string(errs.size()) + " problema(s)", errs.to_json(), errs.extra());
  }

  auto cat = std::make_shared<Catalog>();
  cat->generated_at = absent_or_null(gen) ? "" : gen->as_string();
  cat->source = absent_or_null(src) ? "" : src->as_string();
  cat->loaded_at = loaded_at;
  cat->pets.reserve(arr.size());
  for (const Value& item : arr) {
    if (item.find("statusAnimal")->as_string() == "Adotado") {
      ++cat->skipped;
      continue;
    }
    cat->pets.push_back(build_pet(item));
  }
  cat->ml_pets.reserve(cat->pets.size());
  for (std::size_t i = 0; i < cat->pets.size(); ++i) {
    const PetRecord& p = cat->pets[i];
    cat->by_id.emplace(p.id, i);
    cat->ml_pets.push_back(to_ml_pet(p));
    cat->especies.insert(cat->ml_pets.back().especie);
  }
  return cat;
}

std::shared_ptr<const Catalog> load_catalog(const std::string& path) {
  struct stat st {};
  if (::stat(path.c_str(), &st) != 0) {
    throw http::HttpError(500, "CATALOG_IO", "Não foi possível acessar o catálogo '" + path + "': " + std::strerror(errno));
  }
  if (!S_ISREG(st.st_mode)) throw http::HttpError(500, "CATALOG_IO", "Catálogo '" + path + "' não é um arquivo regular");
  if (static_cast<unsigned long long>(st.st_size) > kMaxCatalogBytes) {
    invalid("Catálogo grande demais (máximo 16 MiB)");
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) throw http::HttpError(500, "CATALOG_IO", "Não foi possível abrir o catálogo '" + path + "'");
  // Leitura limitada: para em cap+1 bytes mesmo que o arquivo tenha crescido depois do stat.
  std::string text;
  char chunk[65536];
  while (in && text.size() <= kMaxCatalogBytes) {
    std::size_t want = std::min(sizeof chunk, kMaxCatalogBytes + 1 - text.size());
    in.read(chunk, static_cast<std::streamsize>(want));
    text.append(chunk, static_cast<std::size_t>(in.gcount()));
  }
  if (in.bad()) throw http::HttpError(500, "CATALOG_IO", "Erro de leitura no catálogo '" + path + "'");
  if (text.size() > kMaxCatalogBytes) invalid("Catálogo grande demais (máximo 16 MiB)");

  Value root;
  try {
    root = json::parse(text);
  } catch (const json::ParseError& e) {
    Value details = Value::array();
    Value d = Value::object();
    d.set("campo", "(arquivo)");
    d.set("problema", e.what());
    details.push(std::move(d));
    Value extra = Value::object();
    extra.set("linha", e.line);
    extra.set("coluna", e.column);
    invalid("Catálogo com JSON inválido", std::move(details), std::move(extra));
  }
  return build_catalog(root, iso_utc_now());
}

}  // namespace bc::app

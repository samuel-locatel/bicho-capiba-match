#include "app/Validation.hpp"

#include <cmath>
#include <initializer_list>

#include "app/Normalize.hpp"

namespace bc::app {

using json::Value;

namespace {

bool absent_or_null(const Value* v) { return v == nullptr || v->is_null(); }

void check_keys(const Value& obj, const std::string& prefix, std::initializer_list<const char*> allowed,
                ErrorList& errs) {
  for (const auto& m : obj.as_object()) {
    bool ok = false;
    for (const char* a : allowed) ok = ok || m.key == a;
    if (!ok) errs.add(prefix + m.key, "chave desconhecida");
  }
}

std::optional<bool> get_bool(const Value& obj, const char* key, const std::string& campo, ErrorList& errs) {
  const Value* v = obj.find(key);
  if (absent_or_null(v)) return std::nullopt;
  if (!v->is_bool()) {
    errs.add(campo, "deve ser booleano ou null");
    return std::nullopt;
  }
  return v->as_bool();
}

std::optional<double> get_number(const Value& obj, const char* key, const std::string& campo, double lo, double hi,
                                 ErrorList& errs, bool* ok = nullptr) {
  const Value* v = obj.find(key);
  if (ok) *ok = true;
  if (absent_or_null(v)) return std::nullopt;
  if (!v->is_number() || v->as_number() < lo || v->as_number() > hi) {
    errs.add(campo, "deve ser número entre " + json::dump(Value(lo)) + " e " + json::dump(Value(hi)) + " ou null");
    if (ok) *ok = false;
    return std::nullopt;
  }
  return v->as_number();
}

std::vector<std::string> get_string_list(const Value& obj, const char* key, const std::string& campo,
                                         std::size_t max_items, ErrorList& errs,
                                         std::vector<std::string>* originals = nullptr) {
  std::vector<std::string> out;
  const Value* v = obj.find(key);
  if (absent_or_null(v)) return out;
  if (!v->is_array()) {
    errs.add(campo, "deve ser array de strings ou null");
    return out;
  }
  const auto& arr = v->as_array();
  if (arr.size() > max_items) {
    errs.add(campo, "no máximo " + std::to_string(max_items) + " itens");
    return out;
  }
  for (std::size_t i = 0; i < arr.size(); ++i) {
    const Value& s = arr[i];
    std::string at = campo + "[" + std::to_string(i) + "]";
    if (!s.is_string() || s.as_string().empty() || s.as_string().size() > 50) {
      errs.add(at, "deve ser string de 1 a 50 caracteres");
      continue;
    }
    std::string n = normalize(s.as_string());
    if (n.empty()) {
      errs.add(at, "não pode ser só espaços");
      continue;
    }
    out.push_back(std::move(n));
    if (originals) originals->push_back(s.as_string());
  }
  return out;
}

const Value* get_object(const Value& obj, const char* key, const std::string& campo, bool required, ErrorList& errs) {
  const Value* v = obj.find(key);
  if (absent_or_null(v)) {
    if (required) errs.add(campo, "obrigatório (objeto)");
    return nullptr;
  }
  if (!v->is_object()) {
    errs.add(campo, "deve ser objeto");
    return nullptr;
  }
  return v;
}

std::optional<std::string> get_short_string(const Value& obj, const char* key, const std::string& campo,
                                            ErrorList& errs) {
  const Value* v = obj.find(key);
  if (absent_or_null(v)) return std::nullopt;
  if (!v->is_string() || v->as_string().size() > 100) {
    errs.add(campo, "deve ser string de até 100 caracteres ou null");
    return std::nullopt;
  }
  return v->as_string();
}

}  // namespace

std::optional<match::Residencia> map_residencia(const std::string& s) {
  std::string n = normalize(s);
  if (n == "casa") return match::Residencia::Casa;
  if (n == "apartamento") return match::Residencia::Apartamento;
  if (n == "sitio" || n == "chacara") return match::Residencia::Sitio;
  return std::nullopt;
}

std::optional<match::Tempo> map_tempo(const std::string& s) {
  std::string n = normalize(s);
  if (n == "fins-de-semana") return match::Tempo::FinsDeSemana;
  if (n == "poucas-horas") return match::Tempo::PoucasHoras;
  if (n == "meio-periodo") return match::Tempo::MeioPeriodo;
  if (n == "periodo-integral") return match::Tempo::PeriodoIntegral;
  return std::nullopt;
}

MatchValidation validate_match_request(const Value& body) {
  MatchValidation res;
  ErrorList& errs = res.errors;
  MatchRequest req;
  match::DreamProfile& s = req.query.sonho;
  match::UserContext& c = req.query.contexto;

  if (!body.is_object()) {
    errs.add("(raiz)", "deve ser um objeto JSON");
    return res;
  }
  check_keys(body, "", {"sonho", "contexto", "limite"}, errs);

  bool raio_informado = false;
  if (const Value* so = get_object(body, "sonho", "sonho", true, errs)) {
    check_keys(*so, "sonho.",
               {"especies", "especieObrigatoria", "racas", "cores", "portes", "sexo", "idadeMin", "idadeMax",
                "castrado", "querVacinado", "aceitaNecessidadesEspeciais", "raioKm"},
               errs);
    s.especies = get_string_list(*so, "especies", "sonho.especies", 10, errs, &req.especies_originais);
    s.especieObrigatoria = get_bool(*so, "especieObrigatoria", "sonho.especieObrigatoria", errs).value_or(false);
    s.racas = get_string_list(*so, "racas", "sonho.racas", 20, errs);
    s.cores = get_string_list(*so, "cores", "sonho.cores", 20, errs);

    const Value* portes = so->find("portes");
    if (!absent_or_null(portes)) {
      if (!portes->is_array() || portes->as_array().size() > 3) {
        errs.add("sonho.portes", "deve ser array (subconjunto de Pequeno, Medio, Grande) ou null");
      } else {
        const auto& arr = portes->as_array();
        for (std::size_t i = 0; i < arr.size(); ++i) {
          std::string at = "sonho.portes[" + std::to_string(i) + "]";
          const std::string* v = arr[i].is_string() ? &arr[i].as_string() : nullptr;
          std::optional<match::Porte> p;
          if (v && *v == "Pequeno") p = match::Porte::Pequeno;
          else if (v && *v == "Medio") p = match::Porte::Medio;
          else if (v && *v == "Grande") p = match::Porte::Grande;
          if (!p) {
            errs.add(at, "valor deve ser um de: Pequeno, Medio, Grande");
            continue;
          }
          bool dup = false;
          for (auto q : s.portes) dup = dup || q == *p;
          if (dup) errs.add(at, "valor repetido '" + *v + "'");
          else s.portes.push_back(*p);
        }
      }
    }

    const Value* sexo = so->find("sexo");
    if (!absent_or_null(sexo)) {
      if (sexo->is_string() && sexo->as_string() == "M") s.sexo = match::Sexo::M;
      else if (sexo->is_string() && sexo->as_string() == "F") s.sexo = match::Sexo::F;
      else errs.add("sonho.sexo", "valor deve ser um de: M, F (ou null)");
    }

    s.idadeMin = get_number(*so, "idadeMin", "sonho.idadeMin", 0, 40, errs);
    s.idadeMax = get_number(*so, "idadeMax", "sonho.idadeMax", 0, 40, errs);
    if (s.idadeMin && s.idadeMax && *s.idadeMin > *s.idadeMax) {
      errs.add("sonho.idadeMin", "idadeMin deve ser menor ou igual a idadeMax");
    }

    const Value* cast = so->find("castrado");
    if (!absent_or_null(cast)) {
      const std::string* v = cast->is_string() ? &cast->as_string() : nullptr;
      if (v && *v == "TantoFaz") s.castrado = match::Preferencia::TantoFaz;
      else if (v && *v == "Quero") s.castrado = match::Preferencia::Quero;
      else if (v && *v == "NaoQuero") s.castrado = match::Preferencia::NaoQuero;
      else errs.add("sonho.castrado", "valor deve ser um de: TantoFaz, Quero, NaoQuero");
    }
    s.querVacinado = get_bool(*so, "querVacinado", "sonho.querVacinado", errs).value_or(false);
    s.aceitaNecessidadesEspeciais =
        get_bool(*so, "aceitaNecessidadesEspeciais", "sonho.aceitaNecessidadesEspeciais", errs).value_or(true);
    s.raioKm = get_number(*so, "raioKm", "sonho.raioKm", 0, 20000, errs);
    raio_informado = !absent_or_null(so->find("raioKm"));
  }

  bool lat_present = false, lon_present = false;
  if (const Value* co = get_object(body, "contexto", "contexto", false, errs)) {
    check_keys(*co, "contexto.",
               {"possuiCriancas", "possuiAnimais", "areaExterna", "experienciaComAnimais", "tipoResidencia",
                "tempoDisponivel", "lat", "lon"},
               errs);
    c.possuiCriancas = get_bool(*co, "possuiCriancas", "contexto.possuiCriancas", errs);
    c.possuiAnimais = get_bool(*co, "possuiAnimais", "contexto.possuiAnimais", errs);
    c.areaExterna = get_bool(*co, "areaExterna", "contexto.areaExterna", errs);
    c.experienciaComAnimais = get_bool(*co, "experienciaComAnimais", "contexto.experienciaComAnimais", errs);
    if (auto r = get_short_string(*co, "tipoResidencia", "contexto.tipoResidencia", errs)) c.residencia = map_residencia(*r);
    if (auto t = get_short_string(*co, "tempoDisponivel", "contexto.tempoDisponivel", errs)) c.tempo = map_tempo(*t);
    lat_present = !absent_or_null(co->find("lat"));
    lon_present = !absent_or_null(co->find("lon"));
    c.lat = get_number(*co, "lat", "contexto.lat", -90, 90, errs);
    c.lon = get_number(*co, "lon", "contexto.lon", -180, 180, errs);
    if (lat_present != lon_present) errs.add("contexto.lat", "lat e lon devem vir juntos (ou nenhum dos dois)");
  }
  if (raio_informado && !(lat_present && lon_present)) {
    errs.add("sonho.raioKm", "raioKm exige contexto.lat e contexto.lon");
  }

  const Value* lim = body.find("limite");
  if (!absent_or_null(lim)) {
    if (!lim->is_number() || lim->as_number() != std::floor(lim->as_number()) || lim->as_number() < 1 ||
        lim->as_number() > 50) {
      errs.add("limite", "deve ser inteiro entre 1 e 50");
    } else {
      req.limite = static_cast<std::size_t>(lim->as_number());
    }
  }

  if (errs.empty()) res.request = std::move(req);
  return res;
}

}  // namespace bc::app

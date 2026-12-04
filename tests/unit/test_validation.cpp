#include <stdexcept>
#include <string>

#include "Test.hpp"
#include "app/MlAdapter.hpp"
#include "app/Normalize.hpp"
#include "app/Validation.hpp"
#include "json/Json.hpp"

using namespace bc::app;
using bc::json::parse;

namespace {

MatchValidation val(const std::string& body) { return validate_match_request(parse(body)); }

bool invalid(const std::string& body) { return !val(body).request.has_value(); }

std::string first_campo(const MatchValidation& v) {
  if (v.errors.to_json().as_array().empty()) return "";
  return v.errors.to_json().as_array()[0].find("campo")->as_string();
}

}  // namespace

TEST(validation_requires_sonho) {
  MatchValidation v = val("{}");
  CHECK(!v.request);
  CHECK_EQ(first_campo(v), std::string("sonho"));
  CHECK(invalid(R"({"sonho":null})"));
  CHECK(invalid(R"({"sonho":[]})"));
  CHECK(invalid("[]"));
}

TEST(validation_everything_optional) {
  MatchValidation v = val(R"({"sonho":{}})");
  REQUIRE(v.request.has_value());
  CHECK_EQ(v.request->limite, 10u);
  CHECK(v.request->query.sonho.castrado == match::Preferencia::TantoFaz);
  CHECK(v.request->query.sonho.aceitaNecessidadesEspeciais);
  CHECK(!v.request->query.sonho.querVacinado);
}

TEST(validation_full_valid_body) {
  MatchValidation v = val(R"({"sonho":{"especies":["Cachorro"," GATO "],"especieObrigatoria":false,"racas":["SRD"],
    "cores":[],"portes":["Medio","Grande"],"sexo":"F","idadeMin":1,"idadeMax":5,"castrado":"Quero",
    "querVacinado":true,"aceitaNecessidadesEspeciais":false,"raioKm":10},
    "contexto":{"possuiCriancas":true,"possuiAnimais":false,"areaExterna":null,"experienciaComAnimais":null,
    "tipoResidencia":"Apartamento","tempoDisponivel":"poucas-horas","lat":-8.05,"lon":-34.9},"limite":5})");
  REQUIRE(v.request.has_value());
  const auto& q = v.request->query;
  REQUIRE(q.sonho.especies.size() == 2);
  CHECK_EQ(q.sonho.especies[0], std::string("cachorro"));
  CHECK_EQ(q.sonho.especies[1], std::string("gato"));
  CHECK_EQ(q.sonho.racas[0], std::string("srd"));
  CHECK_EQ(q.sonho.portes.size(), 2u);
  CHECK(q.sonho.sexo == match::Sexo::F);
  CHECK(q.sonho.castrado == match::Preferencia::Quero);
  CHECK(q.contexto.residencia == match::Residencia::Apartamento);
  CHECK(q.contexto.tempo == match::Tempo::PoucasHoras);
  CHECK(!q.contexto.areaExterna.has_value());
  CHECK_EQ(*q.sonho.raioKm, 10.0);
  CHECK_EQ(v.request->limite, 5u);
}

TEST(validation_each_rule_422) {
  const char* bad[] = {
      R"({"sonho":{"portes":["medio"]}})",
      R"({"sonho":{"portes":["Medio","Medio"]}})",
      R"({"sonho":{"idadeMin":-1}})",
      R"({"sonho":{"idadeMax":41}})",
      R"({"sonho":{"idadeMin":"3"}})",
      R"({"sonho":{"idadeMin":5,"idadeMax":2}})",
      R"({"sonho":{"castrado":"sim"}})",
      R"({"sonho":{"raioKm":10}})",
      R"({"sonho":{"raioKm":-1},"contexto":{"lat":1,"lon":1}})",
      R"({"sonho":{},"contexto":{"lat":-8}})",
      R"({"sonho":{},"contexto":{"lat":91,"lon":0}})",
      R"({"sonho":{},"contexto":{"lat":0,"lon":181}})",
      R"({"sonho":{},"limite":0})",
      R"({"sonho":{},"limite":51})",
      R"({"sonho":{},"limite":2.5})",
      R"({"sonho":{},"limite":"3"})",
      R"({"sonho":{"porte":["Medio"]}})",
      R"({"sonho":{},"extra":1})",
      R"({"sonho":{"especies":"Gato"}})",
      R"({"sonho":{"especies":[""]}})",
      R"({"sonho":{"especies":["   "]}})",
      R"({"sonho":{"sexo":"X"}})",
      R"({"sonho":{"querVacinado":"sim"}})",
      R"({"sonho":{},"contexto":[]})",
      R"({"sonho":{},"contexto":{"possuiCriancas":1}})",
      R"({"sonho":{},"contexto":{"tipo":"casa"}})",
      R"({"sonho":{"especies":["a","b","c","d","e","f","g","h","i","j","k"]}})",
  };
  for (const char* b : bad) {
    if (!invalid(b)) bctest::fail(__FILE__, __LINE__, std::string("deveria ser 422: ") + b);
  }
  CHECK(!invalid(R"({"sonho":{"raioKm":10},"contexto":{"lat":-8.05,"lon":-34.9}})"));
  CHECK(!invalid(R"({"sonho":{"raioKm":null}})"));
  CHECK(!invalid(R"({"sonho":{},"limite":50})"));
}

TEST(validation_unknown_strings_become_nullopt) {
  MatchValidation v = val(R"({"sonho":{},"contexto":{"tipoResidencia":"outros","tempoDisponivel":"xyz"}})");
  REQUIRE(v.request.has_value());
  CHECK(!v.request->query.contexto.residencia.has_value());
  CHECK(!v.request->query.contexto.tempo.has_value());
  CHECK(map_residencia("Chácara") == match::Residencia::Sitio);
  CHECK(map_residencia("sitio") == match::Residencia::Sitio);
  CHECK(map_tempo("periodo-integral") == match::Tempo::PeriodoIntegral);
}

TEST(validation_collects_all_errors) {
  MatchValidation v = val(R"({"sonho":{"portes":["x"],"idadeMin":-1,"castrado":"sim"}})");
  CHECK(!v.request);
  CHECK_EQ(v.errors.size(), 3u);
  CHECK_EQ(first_campo(v), std::string("sonho.portes[0]"));
}

TEST(normalize_strings) {
  CHECK_EQ(normalize("Cão Médio"), std::string("cao medio"));
  CHECK_EQ(normalize("  GATO "), std::string("gato"));
  CHECK_EQ(normalize("Ação"), std::string("acao"));
  CHECK_EQ(normalize("ÀÉÎÕÜÇÑÝ àéîõüçñýÿ"), std::string("aeioucny aeioucnyy"));
  CHECK_EQ(normalize("Porquinho-da-índia"), std::string("porquinho-da-india"));
  CHECK_EQ(normalize("straße"), std::string("straße"));
  CHECK_EQ(normalize(""), std::string(""));
}

TEST(adapter_detalhes_only_delta) {
  Catalog cat;
  PetRecord p;
  p.id = "p1";
  p.json = bc::json::Value::object().set("id", "p1");
  cat.pets.push_back(p);
  cat.by_id["p1"] = 0;
  match::Model model;
  match::MatchResult r{};
  r.petId = "p1";
  r.score = 92;
  r.scoreExato = 0.92134;
  r.probRL = -1;
  r.similaridade = 0.853333;
  r.distanciaGower = 0.146667;
  r.pesoComparado = 7.5;
  r.parciais.delta[match::PORTE] = true;
  r.parciais.d[match::PORTE] = 0.5;
  r.parciais.delta[match::IDADE] = true;
  r.parciais.d[match::IDADE] = 0.066666;
  r.contribuicao[match::PORTE] = -0.61;
  bc::json::Value j = result_to_json(r, cat, model);
  const auto& det = j.find("detalhes")->as_array();
  REQUIRE(det.size() == 2);
  CHECK_EQ(det[0].find("campo")->as_string(), std::string("porte"));
  CHECK_EQ(det[1].find("campo")->as_string(), std::string("idade"));
  CHECK_EQ(det[0].find("peso")->as_number(), model.pesos[match::PORTE]);
  CHECK_EQ(det[1].find("distanciaParcial")->as_number(), 0.0667);
  CHECK_EQ(det[0].find("contribuicao")->as_number(), -0.61);
  CHECK_EQ(j.find("scoreExato")->as_number(), 0.9213);
  CHECK_EQ(j.find("score")->as_number(), 92.0);
  CHECK_EQ(j.find("probRL")->as_number(), -1.0);
  CHECK_EQ(j.find("pet")->find("id")->as_string(), std::string("p1"));
  CHECK_EQ(std::string(kFeatureJsonNames[match::NECESSIDADES]), std::string("necessidadesEspeciais"));
  CHECK_EQ(std::string(kFeatureJsonNames[match::OUTROS_ANIMAIS]), std::string("outrosAnimais"));
}

TEST(adapter_missing_pet_throws) {
  Catalog cat;
  match::Model model;
  match::MatchResult r{};
  r.petId = "fantasma";
  CHECK_THROWS_AS(result_to_json(r, cat, model), std::logic_error);
}

TEST(validation_details_cap_truncated) {
  std::string body = R"({"sonho":{)";
  for (int i = 0; i < 60; ++i) body += std::string(i ? "," : "") + "\"x" + std::to_string(i) + "\":1";
  body += "}}";
  MatchValidation v = val(body);
  CHECK(!v.request);
  CHECK_EQ(v.errors.size(), 50u);
  CHECK(v.errors.truncated());
  CHECK(v.errors.extra().find("truncated")->as_bool());
  MatchValidation few = val(R"({"sonho":{"x":1}})");
  CHECK(!few.errors.truncated());
  CHECK(few.errors.extra().is_null());
}

TEST(adapter_model_json) {
  match::Model m;
  bc::json::Value j = model_to_json(m);
  CHECK_EQ(j.find("features")->as_array().size(), 15u);
  CHECK_EQ(j.find("features")->as_array()[0].find("campo")->as_string(), std::string("especie"));
  CHECK(j.find("treinado")->as_bool() == false);
  CHECK(j.find("metricas")->is_object());
}

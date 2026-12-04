#include "app/MlAdapter.hpp"

#include <cmath>
#include <stdexcept>

#include "app/Normalize.hpp"

namespace bc::app {

const std::array<const char*, match::kNumFeatures> kFeatureJsonNames = {
    "especie",  "raca",      "cor",      "porte",         "sexo",   "idade", "castrado",   "vacinas",
    "necessidadesEspeciais", "distancia", "criancas", "outrosAnimais", "espaco", "tempo", "experiencia"};

double round4(double v) {
  if (!std::isfinite(v)) return v;
  return std::round(v * 10000.0) / 10000.0;
}

match::Pet to_ml_pet(const PetRecord& p) {
  match::Pet m;
  m.id = p.id;
  m.especie = normalize(p.especie);
  m.raca = p.raca ? normalize(*p.raca) : "";
  m.cor = p.cor ? normalize(*p.cor) : "";
  m.porte = p.porte == "Pequeno" ? match::Porte::Pequeno
            : p.porte == "Medio" ? match::Porte::Medio
                                 : match::Porte::Grande;
  m.sexo = p.sexo == "M" ? match::Sexo::M : match::Sexo::F;
  m.idadeAnos = p.idadeAnos;
  m.castrado = p.castrado;
  m.sociavelAnimal = p.sociavelAnimal;
  m.sociavelPessoa = p.sociavelPessoa;
  m.necessidadesEspeciais = p.necessidadesEspeciais && !trim_ascii(*p.necessidadesEspeciais).empty();
  m.numVacinas = static_cast<int>(p.vacinas.size());
  m.status = p.statusAnimal == "Disponivel" ? match::Status::Disponivel
             : p.statusAnimal == "Pendente" ? match::Status::Pendente
                                            : match::Status::Adotado;
  if (p.ong) {
    m.lat = p.ong->latitude;
    m.lon = p.ong->longitude;
  }
  return m;
}

json::Value result_to_json(const match::MatchResult& r, const Catalog& cat, const match::Model& model) {
  auto it = cat.by_id.find(r.petId);
  if (it == cat.by_id.end()) {
    // Invariante quebrada (a ML devolveu um id que não está no snapshot usado): nunca responder 200 com pet null.
    throw std::logic_error("MatchResult com petId '" + r.petId + "' ausente do catálogo");
  }
  json::Value item = json::Value::object();
  item.set("pet", cat.pets[it->second].json);
  item.set("score", r.score);
  item.set("scoreExato", round4(r.scoreExato));
  item.set("probRL", round4(r.probRL));
  item.set("similaridade", round4(r.similaridade));
  item.set("distanciaGower", round4(r.distanciaGower));
  item.set("pesoComparado", round4(r.pesoComparado));
  json::Value detalhes = json::Value::array();
  for (std::size_t f = 0; f < match::kNumFeatures; ++f) {
    if (!r.parciais.delta[f]) continue;
    json::Value d = json::Value::object();
    d.set("campo", kFeatureJsonNames[f]);
    d.set("distanciaParcial", round4(r.parciais.d[f]));
    d.set("peso", round4(model.pesos[f]));
    d.set("contribuicao", round4(r.contribuicao[f]));
    detalhes.push(std::move(d));
  }
  item.set("detalhes", std::move(detalhes));
  return item;
}

json::Value results_to_json(const std::vector<match::MatchResult>& rs, const Catalog& cat,
                            const match::Model& model) {
  json::Value arr = json::Value::array();
  for (const auto& r : rs) arr.push(result_to_json(r, cat, model));
  return arr;
}

json::Value model_to_json(const match::Model& model) {
  json::Value out = json::Value::object();
  out.set("versao", model.versao);
  out.set("treinado", model.treinado);
  out.set("alpha", model.alpha);
  out.set("k", model.k);
  out.set("bias", model.bias);
  json::Value feats = json::Value::array();
  for (std::size_t f = 0; f < match::kNumFeatures; ++f) {
    json::Value o = json::Value::object();
    o.set("campo", kFeatureJsonNames[f]);
    o.set("theta", model.theta[f]);
    o.set("peso", model.pesos[f]);
    feats.push(std::move(o));
  }
  out.set("features", std::move(feats));
  json::Value met = json::Value::object();
  for (const auto& kv : model.metricas) met.set(kv.first, kv.second);
  out.set("metricas", std::move(met));
  return out;
}

}  // namespace bc::app

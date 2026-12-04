#include "ml/matcher.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

#include "ml/features.hpp"
#include "ml/knn.hpp"
#include "ml/logreg.hpp"

namespace match {

namespace {

void reject(const std::string& msg) { throw std::invalid_argument("match::rank: " + msg); }

// Comparações escritas como !(ok) para que NaN também seja rejeitado.
void validateCoord(const std::optional<double>& lat, const std::optional<double>& lon) {
    if (lat.has_value() && !(*lat >= -90.0 && *lat <= 90.0)) reject("lat fora de [-90, 90]");
    if (lon.has_value() && !(*lon >= -180.0 && *lon <= 180.0)) reject("lon fora de [-180, 180]");
}

// Enums podem receber valores fora do intervalo via static_cast: rejeita antes de indexar/subtrair.
bool inRange(int v, int lo, int hi) { return v >= lo && v <= hi; }
bool okPorte(Porte v) { return inRange(static_cast<int>(v), 0, 2); }
bool okSexo(Sexo v) { return inRange(static_cast<int>(v), 0, 1); }
bool okStatus(Status v) { return inRange(static_cast<int>(v), 0, 2); }
bool okPreferencia(Preferencia v) { return inRange(static_cast<int>(v), 0, 2); }
bool okResidencia(Residencia v) { return inRange(static_cast<int>(v), 0, 2); }
bool okTempo(Tempo v) { return inRange(static_cast<int>(v), 0, 3); }

void validateConfig(const MatchConfig& cfg) {
    if (cfg.k == 0) reject("k == 0");
    if (cfg.limite == 0) reject("limite == 0");
    if (!(cfg.alpha >= 0.0 && cfg.alpha <= 1.0)) reject("alpha fora de [0, 1]");
}

void validateQuery(const MatchQuery& q) {
    const DreamProfile& s = q.sonho;
    if (s.idadeMin.has_value() && !(*s.idadeMin >= 0.0)) reject("idadeMin < 0");
    if (s.idadeMax.has_value() && std::isnan(*s.idadeMax)) reject("idadeMax invalida");
    if (s.idadeMin.has_value() && s.idadeMax.has_value() && *s.idadeMin > *s.idadeMax)
        reject("idadeMin > idadeMax");
    if (s.raioKm.has_value() && !(*s.raioKm >= 0.0)) reject("raioKm < 0");
    for (Porte p : s.portes)
        if (!okPorte(p)) reject("sonho.portes com valor invalido");
    if (s.sexo.has_value() && !okSexo(*s.sexo)) reject("sonho.sexo invalido");
    if (!okPreferencia(s.castrado)) reject("sonho.castrado invalido");
    if (q.contexto.residencia.has_value() && !okResidencia(*q.contexto.residencia))
        reject("contexto.residencia invalida");
    if (q.contexto.tempo.has_value() && !okTempo(*q.contexto.tempo))
        reject("contexto.tempo invalido");
    validateCoord(q.contexto.lat, q.contexto.lon);
}

void validatePets(const std::vector<Pet>& pets) {
    for (std::size_t i = 0; i < pets.size(); ++i) {
        if (pets[i].id.empty()) reject("pet[" + std::to_string(i) + "] com id vazio");
        if (pets[i].numVacinas < 0) reject("pet " + pets[i].id + " com numVacinas < 0");
        const std::string quem = "pet " + pets[i].id;
        if (!okPorte(pets[i].porte)) reject(quem + " com porte invalido");
        if (!okSexo(pets[i].sexo)) reject(quem + " com sexo invalido");
        if (!okStatus(pets[i].status)) reject(quem + " com status invalido");
        const auto& la = pets[i].lat;
        const auto& lo = pets[i].lon;
        if (la.has_value() && std::isfinite(*la) && !(*la >= -90.0 && *la <= 90.0))
            reject(quem + " com lat fora de [-90, 90]");
        if (lo.has_value() && std::isfinite(*lo) && !(*lo >= -180.0 && *lo <= 180.0))
            reject(quem + " com lon fora de [-180, 180]");
    }
}

}  // namespace

double blendScore(double p, double similaridade, double alpha) {
    return alpha * p + (1.0 - alpha) * similaridade;
}

double rescaleProb(double p, double pMax) {
    if (!(pMax > 0.0 && pMax <= 1.0)) return p;
    return std::min(1.0, p / pMax);
}

int toScore(double scoreExato) {
    if (std::isnan(scoreExato)) return 0;
    const double c = std::min(1.0, std::max(0.0, scoreExato));
    return static_cast<int>(std::lround(100.0 * c));
}

Matcher::Matcher() = default;

Matcher::Matcher(Model modelo) : model_(std::move(modelo)) {}

bool Matcher::load(const std::string& path, std::string* erro) {
    Model tmp;
    if (!loadModel(path, &tmp, erro)) return false;
    model_ = std::move(tmp);
    return true;
}

const Model& Matcher::model() const { return model_; }

std::vector<MatchResult> Matcher::rank(const std::vector<Pet>& pets, const MatchQuery& q,
                                       std::optional<MatchConfig> cfgOpt) const {
    const MatchConfig cfg = cfgOpt.has_value() ? *cfgOpt : MatchConfig{model_.k, 10, model_.alpha};
    validateConfig(cfg);
    validateQuery(q);
    validatePets(pets);

    const std::vector<Neighbor> viz = knnSelect(pets, q, model_.pesos, cfg.k);

    std::vector<MatchResult> out;
    out.reserve(viz.size());
    for (const Neighbor& n : viz) {
        MatchResult r{};
        r.petId = pets[n.indicePet].id;
        r.parciais = n.parciais;
        r.distanciaGower = n.g.distancia;
        r.pesoComparado = n.g.pesoComparado;
        r.similaridade = 1.0 - n.g.distancia;
        const Vec x = toLrInput(n.parciais);
        if (model_.treinado) {
            double soma = 0.0;
            for (std::size_t f = 0; f < kNumFeatures; ++f) {
                r.contribuicao[f] = model_.theta[f] * x[f];
                soma += r.contribuicao[f];
            }
            r.probRL = sigmoid(model_.bias + soma);
            r.scoreExato = blendScore(rescaleProb(r.probRL, model_.pMax), r.similaridade, cfg.alpha);
        } else {
            r.contribuicao = Vec{};
            r.probRL = -1.0;
            r.scoreExato = r.similaridade;
        }
        r.score = toScore(r.scoreExato);
        out.push_back(std::move(r));
    }

    std::stable_sort(out.begin(), out.end(), [](const MatchResult& a, const MatchResult& b) {
        if (a.scoreExato != b.scoreExato) return a.scoreExato > b.scoreExato;
        if (a.pesoComparado != b.pesoComparado) return a.pesoComparado > b.pesoComparado;
        return a.petId < b.petId;
    });
    if (out.size() > cfg.limite) out.resize(cfg.limite);
    return out;
}

}  // namespace match

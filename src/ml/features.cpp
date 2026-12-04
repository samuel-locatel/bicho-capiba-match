#include "ml/features.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace match {

const std::array<const char*, kNumFeatures> kFeatureNames = {
    "ESPECIE", "RACA",     "COR",          "PORTE",    "SEXO",
    "IDADE",   "CASTRADO", "VACINAS",      "NECESSIDADES", "DISTANCIA",
    "CRIANCAS", "OUTROS_ANIMAIS", "ESPACO", "TEMPO",   "EXPERIENCIA"};

namespace {

constexpr double kPi = 3.14159265358979323846;
constexpr double kRaioTerraKm = 6371.0;
constexpr double kRangeIdade = 15.0;
constexpr double kRangeDistancia = 50.0;

double clamp01(double v) { return std::min(1.0, std::max(0.0, v)); }

bool contains(const std::vector<std::string>& conjunto, const std::string& v) {
    return std::find(conjunto.begin(), conjunto.end(), v) != conjunto.end();
}

bool usable(const std::optional<double>& v) { return v.has_value() && std::isfinite(*v); }

void set(Partials& p, Feature f, double d) {
    p.delta[f] = true;
    p.d[f] = d;
}

}  // namespace

double haversineKm(double lat1, double lon1, double lat2, double lon2) {
    const double rad = kPi / 180.0;
    const double dLat = (lat2 - lat1) * rad;
    const double dLon = (lon2 - lon1) * rad;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) +
                     std::cos(lat1 * rad) * std::cos(lat2 * rad) * std::sin(dLon / 2) *
                         std::sin(dLon / 2);
    const double c = 2.0 * std::atan2(std::sqrt(a), std::sqrt(std::max(0.0, 1.0 - a)));
    return kRaioTerraKm * c;
}

int userSpace(Residencia r, const std::optional<bool>& areaExterna) {
    const bool area = areaExterna.value_or(false);
    switch (r) {
        case Residencia::Apartamento: return area ? 1 : 0;
        case Residencia::Casa: return area ? 2 : 1;
        case Residencia::Sitio: return 3;
    }
    return 0;
}

int petSpaceNeed(const Pet& pet) {
    if (pet.especie == "equino") return 3;
    return static_cast<int>(pet.porte);
}

int petTimeNeed(const Pet& pet) {
    const bool filhote = usable(pet.idadeAnos) && *pet.idadeAnos < 1.0;
    const int nec = 1 + (filhote ? 1 : 0) + (pet.necessidadesEspeciais ? 1 : 0);
    return std::min(3, std::max(0, nec));
}

Partials computePartials(const Pet& pet, const MatchQuery& q) {
    Partials p{};
    const DreamProfile& s = q.sonho;
    const UserContext& c = q.contexto;

    if (!s.especies.empty() && !pet.especie.empty())
        set(p, ESPECIE, contains(s.especies, pet.especie) ? 0.0 : 1.0);
    if (!s.racas.empty() && !pet.raca.empty())
        set(p, RACA, contains(s.racas, pet.raca) ? 0.0 : 1.0);
    if (!s.cores.empty() && !pet.cor.empty())
        set(p, COR, contains(s.cores, pet.cor) ? 0.0 : 1.0);
    if (!s.portes.empty()) {
        int melhor = 2;
        for (Porte v : s.portes)
            melhor = std::min(melhor, std::abs(static_cast<int>(pet.porte) - static_cast<int>(v)));
        set(p, PORTE, melhor / 2.0);
    }
    if (s.sexo.has_value()) set(p, SEXO, pet.sexo == *s.sexo ? 0.0 : 1.0);
    if ((s.idadeMin.has_value() || s.idadeMax.has_value()) && usable(pet.idadeAnos)) {
        const double idade = *pet.idadeAnos;
        double fora = 0.0;
        if (s.idadeMin.has_value() && idade < *s.idadeMin) fora = *s.idadeMin - idade;
        else if (s.idadeMax.has_value() && idade > *s.idadeMax) fora = idade - *s.idadeMax;
        set(p, IDADE, clamp01(fora / kRangeIdade));
    }
    if (s.castrado != Preferencia::TantoFaz && pet.castrado.has_value()) {
        const bool quer = s.castrado == Preferencia::Quero;
        set(p, CASTRADO, (*pet.castrado == quer) ? 0.0 : 1.0);
    }
    if (s.querVacinado) {
        const int n = std::max(0, std::min(pet.numVacinas, 3));
        set(p, VACINAS, 1.0 - n / 3.0);
    }
    if (!s.aceitaNecessidadesEspeciais) set(p, NECESSIDADES, pet.necessidadesEspeciais ? 1.0 : 0.0);
    if (s.raioKm.has_value() && usable(c.lat) && usable(c.lon) && usable(pet.lat) &&
        usable(pet.lon)) {
        const double km = haversineKm(*c.lat, *c.lon, *pet.lat, *pet.lon);
        set(p, DISTANCIA, clamp01((km - *s.raioKm) / kRangeDistancia));
    }

    if (c.possuiCriancas == true && pet.sociavelPessoa.has_value())
        set(p, CRIANCAS, *pet.sociavelPessoa ? 0.0 : 1.0);
    if (c.possuiAnimais == true && pet.sociavelAnimal.has_value())
        set(p, OUTROS_ANIMAIS, *pet.sociavelAnimal ? 0.0 : 1.0);
    if (c.residencia.has_value()) {
        const int falta = petSpaceNeed(pet) - userSpace(*c.residencia, c.areaExterna);
        set(p, ESPACO, std::max(0, falta) / 3.0);
    }
    if (c.tempo.has_value()) {
        const int falta = petTimeNeed(pet) - static_cast<int>(*c.tempo);
        set(p, TEMPO, std::max(0, falta) / 3.0);
    }
    if (c.experienciaComAnimais.has_value()) {
        double d = 0.0;
        if (!*c.experienciaComAnimais)
            d = (pet.necessidadesEspeciais || pet.especie == "equino") ? 1.0 : 0.0;
        set(p, EXPERIENCIA, d);
    }
    return p;
}

Vec toLrInput(const Partials& p) {
    Vec x{};
    for (std::size_t f = 0; f < kNumFeatures; ++f) x[f] = p.delta[f] ? p.d[f] : 0.0;
    return x;
}

}  // namespace match

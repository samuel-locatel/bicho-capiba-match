#include "ml/knn.hpp"

#include <algorithm>

#include "ml/features.hpp"

namespace match {

bool passesHardFilters(const Pet& pet, const MatchQuery& q) {
    if (pet.status != Status::Disponivel) return false;
    if (q.sonho.especieObrigatoria) {
        const auto& esp = q.sonho.especies;
        if (std::find(esp.begin(), esp.end(), pet.especie) == esp.end()) return false;
    }
    // Quem recusou necessidades especiais não as vê no ranking.
    if (!q.sonho.aceitaNecessidadesEspeciais && pet.necessidadesEspeciais) return false;
    return true;
}

std::vector<Neighbor> knnSelect(const std::vector<Pet>& pets, const MatchQuery& q,
                                const Vec& pesos, std::size_t k) {
    std::vector<Neighbor> cand;
    if (k == 0) return cand;
    cand.reserve(pets.size());
    for (std::size_t i = 0; i < pets.size(); ++i) {
        if (!passesHardFilters(pets[i], q)) continue;
        Partials parc = computePartials(pets[i], q);
        GowerResult g = gower(parc, pesos);
        cand.push_back(Neighbor{i, parc, g});
    }
    auto menor = [&pets](const Neighbor& a, const Neighbor& b) {
        if (a.g.distancia != b.g.distancia) return a.g.distancia < b.g.distancia;
        if (a.g.pesoComparado != b.g.pesoComparado) return a.g.pesoComparado > b.g.pesoComparado;
        const std::string& ia = pets[a.indicePet].id;
        const std::string& ib = pets[b.indicePet].id;
        if (ia != ib) return ia < ib;
        return a.indicePet < b.indicePet;
    };
    if (k < cand.size()) {
        std::partial_sort(cand.begin(), cand.begin() + static_cast<std::ptrdiff_t>(k), cand.end(),
                          menor);
        cand.resize(k);
    } else {
        std::sort(cand.begin(), cand.end(), menor);
    }
    return cand;
}

}  // namespace match

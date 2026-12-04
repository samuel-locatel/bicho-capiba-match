#pragma once

#include <cstddef>
#include <vector>

#include "ml/gower.hpp"
#include "ml/types.hpp"

namespace match {

struct Neighbor {
    std::size_t indicePet;
    Partials parciais;
    GowerResult g;
};

bool passesHardFilters(const Pet&, const MatchQuery&);

std::vector<Neighbor> knnSelect(const std::vector<Pet>&, const MatchQuery&, const Vec& pesos,
                                std::size_t k);

}  // namespace match

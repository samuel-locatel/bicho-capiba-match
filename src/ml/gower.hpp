#pragma once

#include "ml/types.hpp"

namespace match {

struct GowerResult {
    double distancia, pesoComparado;
};

Vec defaultWeights();
GowerResult gower(const Partials&, const Vec& pesos);

}  // namespace match

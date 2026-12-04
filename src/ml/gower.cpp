#include "ml/gower.hpp"

namespace match {

Vec defaultWeights() {
    // ESPECIE RACA COR PORTE SEXO IDADE CASTRADO VACINAS NECESSIDADES DISTANCIA
    // CRIANCAS OUTROS_ANIMAIS ESPACO TEMPO EXPERIENCIA
    return Vec{3.0, 0.5, 0.5, 2.0, 0.5, 1.5, 1.0, 1.0, 2.0, 1.0, 3.0, 2.5, 2.0, 1.5, 1.5};
}

GowerResult gower(const Partials& p, const Vec& pesos) {
    double num = 0.0, den = 0.0;
    for (std::size_t f = 0; f < kNumFeatures; ++f) {
        if (!p.delta[f]) continue;
        num += pesos[f] * p.d[f];
        den += pesos[f];
    }
    if (den <= 0.0) return GowerResult{0.0, 0.0};
    return GowerResult{num / den, den};
}

} 

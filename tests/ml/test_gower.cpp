#include "fixtures.hpp"
#include "mini_test.hpp"
#include "ml/features.hpp"
#include "ml/gower.hpp"

using namespace match;

TEST_CASE("gower: G1 com pesos padrao") {
    const Partials p = computePartials(fx::petG1(), fx::queryG1());
    CHECK(p.delta[ESPECIE]);
    CHECK(p.delta[PORTE]);
    CHECK(p.delta[IDADE]);
    CHECK(p.delta[CASTRADO]);
    CHECK_NEAR(p.d[ESPECIE], 0.0, 1e-6);
    CHECK_NEAR(p.d[PORTE], 0.5, 1e-6);
    CHECK_NEAR(p.d[IDADE], 0.0666667, 1e-6);
    CHECK_NEAR(p.d[CASTRADO], 0.0, 1e-6);
    int comparados = 0;
    for (std::size_t f = 0; f < kNumFeatures; ++f) comparados += p.delta[f] ? 1 : 0;
    CHECK(comparados == 4);
    const GowerResult g = gower(p, defaultWeights());
    CHECK_NEAR(g.distancia, 0.1466667, 1e-6);
    CHECK_NEAR(1.0 - g.distancia, 0.8533333, 1e-6);
    CHECK_NEAR(g.pesoComparado, 7.5, 1e-6);
}

TEST_CASE("gower: G1 com todos os pesos = 1") {
    Vec um{};
    um.fill(1.0);
    const GowerResult g = gower(computePartials(fx::petG1(), fx::queryG1()), um);
    CHECK_NEAR(g.distancia, 0.1416667, 1e-6);
}

TEST_CASE("gower: G1 com castrado = nullopt") {
    Pet pet = fx::petG1();
    pet.castrado = std::nullopt;
    const Partials p = computePartials(pet, fx::queryG1());
    CHECK(!p.delta[CASTRADO]);
    const GowerResult g = gower(p, defaultWeights());
    CHECK_NEAR(g.distancia, 0.1692308, 1e-6);
    CHECK_NEAR(g.pesoComparado, 6.5, 1e-6);
}

TEST_CASE("gower: sonho e contexto todos curinga") {
    const MatchQuery q;
    const Partials p = computePartials(fx::petG1(), q);
    for (std::size_t f = 0; f < kNumFeatures; ++f) CHECK(!p.delta[f]);
    const GowerResult g = gower(p, defaultWeights());
    CHECK_NEAR(g.distancia, 0.0, 1e-12);
    CHECK_NEAR(g.pesoComparado, 0.0, 1e-12);
}

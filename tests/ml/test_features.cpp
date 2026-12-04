#include <limits>

#include "mini_test.hpp"
#include "ml/features.hpp"
#include "ml/gower.hpp"

using namespace match;

namespace {

Pet cachorroG2() {
    Pet p;
    p.id = "g2";
    p.especie = "cachorro";
    p.porte = Porte::Grande;
    p.idadeAnos = 0.5;
    p.sociavelPessoa = false;
    p.necessidadesEspeciais = false;
    return p;
}

}  // namespace

TEST_CASE("features: G2 contexto (criancas, espaco, tempo)") {
    MatchQuery q;
    q.contexto.possuiCriancas = true;
    q.contexto.residencia = Residencia::Apartamento;
    q.contexto.areaExterna = false;
    q.contexto.tempo = Tempo::PoucasHoras;
    const Pet pet = cachorroG2();
    CHECK(petTimeNeed(pet) == 2);
    const Partials p = computePartials(pet, q);
    CHECK(p.delta[CRIANCAS]);
    CHECK_NEAR(p.d[CRIANCAS], 1.0, 1e-6);
    CHECK(p.delta[ESPACO]);
    CHECK_NEAR(p.d[ESPACO], 2.0 / 3.0, 1e-6);
    CHECK(p.delta[TEMPO]);
    CHECK_NEAR(p.d[TEMPO], 1.0 / 3.0, 1e-6);
    CHECK(!p.delta[OUTROS_ANIMAIS]);
    CHECK(!p.delta[EXPERIENCIA]);
    const GowerResult g = gower(p, defaultWeights());
    CHECK_NEAR(g.distancia, 0.7435897, 1e-6);
}

TEST_CASE("features: haversine") {
    CHECK_NEAR(haversineKm(-8.05, -34.9, -8.05, -34.8), 11.009924, 1e-4);
    CHECK_NEAR(haversineKm(-8.05, -34.9, -8.05, -34.9), 0.0, 1e-12);
}

TEST_CASE("features: distancia com raioKm = 5") {
    Pet pet;
    pet.id = "d";
    pet.lat = -8.05;
    pet.lon = -34.8;
    MatchQuery q;
    q.sonho.raioKm = 5.0;
    q.contexto.lat = -8.05;
    q.contexto.lon = -34.9;
    const Partials p = computePartials(pet, q);
    CHECK(p.delta[DISTANCIA]);
    CHECK_NEAR(p.d[DISTANCIA], 0.1201985, 1e-6);

    q.contexto.lat = std::nullopt;
    CHECK(!computePartials(pet, q).delta[DISTANCIA]);
}

TEST_CASE("features: equino x Casa com area") {
    Pet pet;
    pet.id = "e";
    pet.especie = "equino";
    pet.porte = Porte::Grande;
    MatchQuery q;
    q.contexto.residencia = Residencia::Casa;
    q.contexto.areaExterna = true;
    const Partials p = computePartials(pet, q);
    CHECK(p.delta[ESPACO]);
    CHECK_NEAR(p.d[ESPACO], 0.3333333, 1e-6);
}

TEST_CASE("features: Sitio da espaco 3 com porte G") {
    Pet pet;
    pet.id = "s";
    pet.especie = "cachorro";
    pet.porte = Porte::Grande;
    MatchQuery q;
    q.contexto.residencia = Residencia::Sitio;
    CHECK(userSpace(Residencia::Sitio, std::nullopt) == 3);
    const Partials p = computePartials(pet, q);
    CHECK(p.delta[ESPACO]);
    CHECK_NEAR(p.d[ESPACO], 0.0, 1e-12);
}

TEST_CASE("features: escalas de espaco e areaExterna nula") {
    CHECK(userSpace(Residencia::Apartamento, std::nullopt) == 0);
    CHECK(userSpace(Residencia::Apartamento, true) == 1);
    CHECK(userSpace(Residencia::Casa, false) == 1);
    CHECK(userSpace(Residencia::Casa, true) == 2);
}

TEST_CASE("features: raca e cor comparadas como string") {
    Pet pet;
    pet.id = "r";
    pet.raca = "vira-lata";
    pet.cor = "caramelo";
    MatchQuery q;
    q.sonho.racas = {"vira-lata", "poodle"};
    q.sonho.cores = {"preto"};
    const Partials p = computePartials(pet, q);
    CHECK(p.delta[RACA]);
    CHECK_NEAR(p.d[RACA], 0.0, 1e-12);
    CHECK(p.delta[COR]);
    CHECK_NEAR(p.d[COR], 1.0, 1e-12);
    pet.raca.clear();
    CHECK(!computePartials(pet, q).delta[RACA]);
}

TEST_CASE("features: idade/lat nao finitas viram ausentes") {
    Pet pet;
    pet.id = "n";
    pet.idadeAnos = std::numeric_limits<double>::quiet_NaN();
    pet.lat = std::numeric_limits<double>::infinity();
    pet.lon = -34.9;
    MatchQuery q;
    q.sonho.idadeMin = 1.0;
    q.sonho.raioKm = 10.0;
    q.contexto.lat = -8.0;
    q.contexto.lon = -34.9;
    const Partials p = computePartials(pet, q);
    CHECK(!p.delta[IDADE]);
    CHECK(!p.delta[DISTANCIA]);
}

TEST_CASE("features: idade com um lado aberto, vacinas e necessidades") {
    Pet pet;
    pet.id = "i";
    pet.idadeAnos = 10.0;
    pet.numVacinas = 1;
    pet.necessidadesEspeciais = true;
    MatchQuery q;
    q.sonho.idadeMax = 2.0;
    q.sonho.querVacinado = true;
    q.sonho.aceitaNecessidadesEspeciais = false;
    const Partials p = computePartials(pet, q);
    CHECK_NEAR(p.d[IDADE], 8.0 / 15.0, 1e-12);
    CHECK_NEAR(p.d[VACINAS], 2.0 / 3.0, 1e-12);
    CHECK_NEAR(p.d[NECESSIDADES], 1.0, 1e-12);
    const Vec x = toLrInput(p);
    CHECK_NEAR(x[IDADE], 8.0 / 15.0, 1e-12);
    CHECK_NEAR(x[ESPECIE], 0.0, 1e-12);
}

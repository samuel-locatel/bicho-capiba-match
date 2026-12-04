#include "fixtures.hpp"
#include "mini_test.hpp"
#include "ml/gower.hpp"
#include "ml/knn.hpp"

using namespace match;

TEST_CASE("knn: ordem por D e petId; Adotado excluido") {
    std::vector<Pet> pets = {fx::petG1("b"), fx::petG1("a"), fx::petG1("c")};
    pets[2].status = Status::Adotado;
    const std::vector<Neighbor> v = knnSelect(pets, fx::queryG1(), defaultWeights(), 20);
    CHECK(v.size() == 2);
    if (v.size() == 2) {
        CHECK(pets[v[0].indicePet].id == "a");
        CHECK(pets[v[1].indicePet].id == "b");
        CHECK_NEAR(v[0].g.distancia, 0.1466667, 1e-6);
        CHECK_NEAR(v[1].g.distancia, 0.1466667, 1e-6);
    }
}

TEST_CASE("knn: especieObrigatoria {gato}") {
    std::vector<Pet> pets = {fx::petG1("c1"), fx::petG1("c2"), fx::petG1("g1")};
    pets[2].especie = "gato";
    MatchQuery q = fx::queryG1();
    q.sonho.especies = {"gato"};
    q.sonho.especieObrigatoria = true;
    const std::vector<Neighbor> v = knnSelect(pets, q, defaultWeights(), 20);
    CHECK(v.size() == 1);
    if (!v.empty()) CHECK(pets[v[0].indicePet].id == "g1");
}

TEST_CASE("knn: aceitaNecessidadesEspeciais = false exclui pets com necessidades") {
    std::vector<Pet> pets = {fx::petG1("a"), fx::petG1("b"), fx::petG1("c")};
    pets[1].necessidadesEspeciais = true;
    MatchQuery q = fx::queryG1();
    q.sonho.aceitaNecessidadesEspeciais = false;
    CHECK(!passesHardFilters(pets[1], q));
    CHECK(passesHardFilters(pets[0], q));
    const std::vector<Neighbor> v = knnSelect(pets, q, defaultWeights(), 20);
    CHECK(v.size() == 2);
    for (const Neighbor& n : v) CHECK(pets[n.indicePet].id != "b");

    q.sonho.aceitaNecessidadesEspeciais = true;
    CHECK(passesHardFilters(pets[1], q));
    const std::vector<Neighbor> w = knnSelect(pets, q, defaultWeights(), 20);
    CHECK(w.size() == 3);
    for (const Neighbor& n : w) CHECK(!n.parciais.delta[NECESSIDADES]);
}

TEST_CASE("knn: k = 1 com 3 candidatos") {
    std::vector<Pet> pets = {fx::petG1("x"), fx::petG1("y"), fx::petG1("z")};
    pets[1].porte = Porte::Pequeno;
    const std::vector<Neighbor> v = knnSelect(pets, fx::queryG1(), defaultWeights(), 1);
    CHECK(v.size() == 1);
    if (!v.empty()) CHECK(pets[v[0].indicePet].id == "y");
}

TEST_CASE("knn: desempate por maior pesoComparado") {
    std::vector<Pet> pets = {fx::petG1("n"), fx::petG1("m")};
    pets[0].castrado = std::nullopt;
    MatchQuery q;
    q.sonho.especies = {"cachorro"};
    q.sonho.castrado = Preferencia::Quero;
    const std::vector<Neighbor> v = knnSelect(pets, q, defaultWeights(), 20);
    CHECK(v.size() == 2);
    if (v.size() == 2) {
        CHECK(pets[v[0].indicePet].id == "m");
        CHECK(v[0].g.pesoComparado > v[1].g.pesoComparado);
    }
}

TEST_CASE("knn: lista vazia sem candidatos") {
    std::vector<Pet> pets = {fx::petG1("a")};
    pets[0].status = Status::Pendente;
    CHECK(knnSelect(pets, fx::queryG1(), defaultWeights(), 20).empty());
    CHECK(knnSelect({}, fx::queryG1(), defaultWeights(), 20).empty());
}

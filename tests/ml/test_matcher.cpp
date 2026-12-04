#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <thread>
#include <vector>

#include "fixtures.hpp"
#include "mini_test.hpp"
#include "ml/features.hpp"
#include "ml/logreg.hpp"
#include "ml/matcher.hpp"
#include "ml/synth.hpp"

using namespace match;

namespace {

Model modeloTreinado() {
    Model m;
    m.treinado = true;
    m.theta = Vec{-3.0, -0.4, -0.6, -1.5, -0.2, -2.0, -0.5, -1.0, -0.8, -1.2,
                  -2.5, -1.8, -1.1, -1.7, -0.3};
    m.bias = 1.1;
    m.pesos = weightsFromTheta(m.theta);
    m.alpha = 0.7;
    m.k = 20;
    return m;
}

bool mesmoResultado(const std::vector<MatchResult>& a, const std::vector<MatchResult>& b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        const MatchResult& x = a[i];
        const MatchResult& y = b[i];
        if (x.petId != y.petId || x.score != y.score || x.scoreExato != y.scoreExato ||
            x.probRL != y.probRL || x.similaridade != y.similaridade ||
            x.distanciaGower != y.distanciaGower || x.pesoComparado != y.pesoComparado ||
            x.parciais.d != y.parciais.d || x.parciais.delta != y.parciais.delta ||
            x.contribuicao != y.contribuicao)
            return false;
    }
    return true;
}

bool ordenado(const std::vector<MatchResult>& r) {
    for (std::size_t i = 1; i < r.size(); ++i) {
        if (r[i - 1].score < r[i].score) return false;
        if (r[i - 1].scoreExato < r[i].scoreExato) return false;
        if (r[i - 1].scoreExato == r[i].scoreExato) {
            if (r[i - 1].pesoComparado < r[i].pesoComparado) return false;
            if (r[i - 1].pesoComparado == r[i].pesoComparado && !(r[i - 1].petId < r[i].petId))
                return false;
        }
    }
    return true;
}

}  // namespace

TEST_CASE("matcher: validacao lanca invalid_argument") {
    const Matcher m;
    const std::vector<Pet> pets = {fx::petG1("a")};
    MatchQuery q = fx::queryG1();
    q.sonho.idadeMin = 5.0;
    q.sonho.idadeMax = 2.0;
    CHECK_THROWS(m.rank(pets, q), std::invalid_argument);

    q = fx::queryG1();
    q.sonho.idadeMin = -1.0;
    CHECK_THROWS(m.rank(pets, q), std::invalid_argument);
    q = fx::queryG1();
    q.sonho.raioKm = -0.5;
    CHECK_THROWS(m.rank(pets, q), std::invalid_argument);
    q = fx::queryG1();
    q.contexto.lat = 91.0;
    CHECK_THROWS(m.rank(pets, q), std::invalid_argument);
    q = fx::queryG1();
    q.contexto.lon = -180.5;
    CHECK_THROWS(m.rank(pets, q), std::invalid_argument);
    q = fx::queryG1();
    q.contexto.lat = std::numeric_limits<double>::quiet_NaN();
    CHECK_THROWS(m.rank(pets, q), std::invalid_argument);

    q = fx::queryG1();
    CHECK_THROWS(m.rank(pets, q, MatchConfig{0, 10, 0.7}), std::invalid_argument);
    CHECK_THROWS(m.rank(pets, q, MatchConfig{20, 0, 0.7}), std::invalid_argument);
    CHECK_THROWS(m.rank(pets, q, MatchConfig{20, 10, 1.5}), std::invalid_argument);
    CHECK_THROWS(m.rank(pets, q, MatchConfig{20, 10, -0.1}), std::invalid_argument);

    std::vector<Pet> ruins = {fx::petG1("a"), fx::petG1("b"), fx::petG1("")};
    CHECK_THROWS(m.rank(ruins, q), std::invalid_argument);
    ruins.back().id = "c";
    ruins.back().numVacinas = -1;
    CHECK_THROWS(m.rank(ruins, q), std::invalid_argument);

    CHECK(m.rank(pets, fx::queryG1()).size() == 1);
    CHECK(m.rank({}, fx::queryG1()).empty());
}

TEST_CASE("matcher: sem modelo -> score = lround(100*S), probRL = -1") {
    const Matcher m;
    CHECK(!m.model().treinado);
    const auto r = m.rank({fx::petG1("a")}, fx::queryG1());
    CHECK(r.size() == 1);
    if (r.size() == 1) {
        CHECK_NEAR(r[0].similaridade, 0.8533333, 1e-6);
        CHECK(r[0].score == 85);
        CHECK(r[0].probRL == -1.0);
        CHECK_NEAR(r[0].scoreExato, r[0].similaridade, 1e-15);
        for (double c : r[0].contribuicao) CHECK(c == 0.0);
    }
}

TEST_CASE("matcher: modelo treinado mistura p e S") {
    const Model mod = modeloTreinado();
    const Matcher m(mod);
    const auto r = m.rank({fx::petG1("a")}, fx::queryG1());
    CHECK(r.size() == 1);
    if (r.size() == 1) {
        LogisticRegression lr;
        lr.theta = mod.theta;
        lr.bias = mod.bias;
        const double p = lr.predictProba(toLrInput(r[0].parciais));
        CHECK(r[0].probRL == p);
        CHECK_NEAR(r[0].scoreExato, 0.7 * p + 0.3 * r[0].similaridade, 1e-12);
        CHECK(r[0].score == toScore(r[0].scoreExato));
        CHECK_NEAR(r[0].contribuicao[PORTE], mod.theta[PORTE] * 0.5, 1e-12);
    }
}

TEST_CASE("matcher: ordenacao (scores nao crescentes; empate por petId)") {
    const SynthData s = generateSynth(SynthConfig{42, 200, 5, 20, 0.08, 0.03});
    std::vector<Pet> pets = s.pets;
    for (int i = 0; i < 5; ++i) {
        Pet dup = pets[static_cast<std::size_t>(i)];
        dup.id = "a" + std::to_string(i);
        pets.push_back(dup);
    }
    for (const Matcher& m : {Matcher(), Matcher(modeloTreinado())}) {
        for (const MatchQuery& q : s.consultas) {
            const auto r = m.rank(pets, q, MatchConfig{50, 50, 0.7});
            CHECK(!r.empty());
            CHECK(ordenado(r));
            CHECK(r.size() <= 50);
        }
    }
    const auto r = Matcher().rank(pets, MatchQuery{}, MatchConfig{300, 300, 0.7});
    CHECK(r.size() == pets.size());
    CHECK(ordenado(r));
    if (!r.empty()) CHECK(r.front().petId == "a0");
}

TEST_CASE("matcher: empate de scoreExato desempata por maior pesoComparado, depois petId") {
    Pet a = fx::petG1("a");
    a.castrado = std::nullopt;
    Pet z = fx::petG1("z");
    Pet b = fx::petG1("b");
    MatchQuery q;
    q.sonho.especies = {"cachorro"};
    q.sonho.castrado = Preferencia::Quero;
    for (const Matcher& m : {Matcher(), Matcher(modeloTreinado())}) {
        const auto r = m.rank({a, z, b}, q);
        CHECK(r.size() == 3);
        if (r.size() != 3) continue;
        CHECK(r[0].scoreExato == r[1].scoreExato && r[1].scoreExato == r[2].scoreExato);
        CHECK(r[0].petId == "b");
        CHECK(r[1].petId == "z");
        CHECK(r[2].petId == "a");
        CHECK(r[1].pesoComparado > r[2].pesoComparado);
        CHECK(ordenado(r));
    }
}

TEST_CASE("matcher: reescala de p pelo pMax do treino") {
    CHECK_NEAR(rescaleProb(0.46, 0.92), 0.5, 1e-12);
    CHECK(rescaleProb(0.95, 0.92) == 1.0);
    CHECK(rescaleProb(0.3, 1.0) == 0.3);
    CHECK(rescaleProb(0.3, 0.0) == 0.3);
    CHECK(rescaleProb(0.3, 1.5) == 0.3);
    CHECK(rescaleProb(0.3, std::numeric_limits<double>::quiet_NaN()) == 0.3);

    Model mod = modeloTreinado();
    const Matcher semEscala(mod);
    mod.pMax = 0.8;
    const Matcher comEscala(mod);
    const auto r1 = semEscala.rank({fx::petG1("a")}, fx::queryG1());
    const auto r2 = comEscala.rank({fx::petG1("a")}, fx::queryG1());
    CHECK(r1.size() == 1 && r2.size() == 1);
    if (r1.size() == 1 && r2.size() == 1) {
        CHECK(r2[0].probRL == r1[0].probRL);
        CHECK_NEAR(r2[0].scoreExato,
                   0.7 * std::min(1.0, r1[0].probRL / 0.8) + 0.3 * r1[0].similaridade, 1e-12);
        CHECK(r2[0].scoreExato > r1[0].scoreExato);
    }
}

TEST_CASE("matcher: limite corta e Pendente/Adotado ficam fora") {
    std::vector<Pet> pets;
    for (int i = 0; i < 30; ++i) pets.push_back(fx::petG1("p" + std::to_string(100 + i)));
    pets[0].status = Status::Pendente;
    pets[1].status = Status::Adotado;
    const auto r = Matcher().rank(pets, fx::queryG1(), MatchConfig{20, 5, 0.7});
    CHECK(r.size() == 5);
    for (const auto& x : r) CHECK(x.petId != "p100" && x.petId != "p101");
    CHECK(Matcher().rank(pets, fx::queryG1()).size() == 10);
}

TEST_CASE("matcher: rank concorrente == sequencial") {
    const SynthData s = generateSynth(SynthConfig{7, 400, 12, 20, 0.08, 0.03});
    const Matcher m(modeloTreinado());
    std::vector<std::vector<MatchResult>> esperado;
    for (const MatchQuery& q : s.consultas) esperado.push_back(m.rank(s.pets, q));

    const int nThreads = 8;
    const int iteracoes = 25;
    std::vector<int> divergencias(nThreads, 0);
    std::vector<std::thread> ts;
    for (int t = 0; t < nThreads; ++t) {
        ts.emplace_back([&, t] {
            for (int it = 0; it < iteracoes; ++it) {
                for (std::size_t u = 0; u < s.consultas.size(); ++u) {
                    const std::size_t qi = (u + static_cast<std::size_t>(t)) % s.consultas.size();
                    if (!mesmoResultado(m.rank(s.pets, s.consultas[qi]), esperado[qi]))
                        ++divergencias[static_cast<std::size_t>(t)];
                }
            }
        });
    }
    for (auto& th : ts) th.join();
    int total = 0;
    for (int d : divergencias) total += d;
    CHECK(total == 0);
}

TEST_CASE("matcher: enums e coordenadas do pet fora do intervalo lancam") {
    const Matcher m;
    const MatchQuery q0 = fx::queryG1();
    const std::vector<Pet> bom = {fx::petG1("a")};
    CHECK(m.rank(bom, q0).size() == 1);

    auto ruim = [&](auto mut) {
        std::vector<Pet> v = {fx::petG1("a"), fx::petG1("b"), fx::petG1("c")};
        mut(v.back());
        CHECK_THROWS(m.rank(v, q0), std::invalid_argument);
    };
    ruim([](Pet& p) { p.porte = static_cast<Porte>(7); });
    ruim([](Pet& p) { p.porte = static_cast<Porte>(-1); });
    ruim([](Pet& p) { p.sexo = static_cast<Sexo>(5); });
    ruim([](Pet& p) { p.status = static_cast<Status>(9); });
    ruim([](Pet& p) { p.lat = 90.5; });
    ruim([](Pet& p) { p.lat = -91.0; });
    ruim([](Pet& p) { p.lon = 180.5; });
    ruim([](Pet& p) { p.lon = -200.0; });

    auto q = q0;
    q.sonho.portes = {static_cast<Porte>(3)};
    CHECK_THROWS(m.rank(bom, q), std::invalid_argument);
    q = q0;
    q.sonho.sexo = static_cast<Sexo>(2);
    CHECK_THROWS(m.rank(bom, q), std::invalid_argument);
    q = q0;
    q.sonho.castrado = static_cast<Preferencia>(3);
    CHECK_THROWS(m.rank(bom, q), std::invalid_argument);
    q = q0;
    q.contexto.residencia = static_cast<Residencia>(3);
    CHECK_THROWS(m.rank(bom, q), std::invalid_argument);
    q = q0;
    q.contexto.tempo = static_cast<Tempo>(4);
    CHECK_THROWS(m.rank(bom, q), std::invalid_argument);
}

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "mini_test.hpp"
#include "ml/rng.hpp"
#include "ml/synth.hpp"

using namespace match;

TEST_CASE("synth: generateDataset deterministico com seed 42") {
    const SynthConfig cfg;
    const std::vector<SynthPair> a = generateDataset(cfg);
    const std::vector<SynthPair> b = generateDataset(cfg);
    CHECK(a.size() == 12000);
    CHECK(a.size() == b.size());
    bool iguais = a.size() == b.size();
    for (std::size_t i = 0; iguais && i < a.size(); ++i) {
        iguais = a[i].usuario == b[i].usuario && a[i].petId == b[i].petId && a[i].x == b[i].x &&
                 a[i].y == b[i].y && a[i].oraculo == b[i].oraculo;
    }
    CHECK(iguais);
}

TEST_CASE("synth: taxa de positivos em [0.45, 0.55]") {
    const std::vector<SynthPair> d = generateDataset(SynthConfig{});
    double pos = 0.0;
    for (const SynthPair& p : d) pos += p.y;
    const double taxa = pos / static_cast<double>(d.size());
    if (!(taxa >= 0.45 && taxa <= 0.55)) std::fprintf(stderr, "  taxa observada %.6f\n", taxa);
    CHECK(taxa >= 0.45 && taxa <= 0.55);
    CHECK(taxa > 0.0 && taxa < 1.0);
}

TEST_CASE("synth: estrutura (20 pets distintos por usuario, x em [0,1], U em [0,1])") {
    const SynthData s = generateSynth(SynthConfig{});
    CHECK(s.pets.size() == 1500);
    CHECK(s.consultas.size() == 600);
    bool ok = true;
    for (const auto& idx : s.petsDoUsuario) {
        ok = ok && idx.size() == 20;
        for (std::size_t i = 0; i < idx.size(); ++i)
            for (std::size_t j = i + 1; j < idx.size(); ++j) ok = ok && idx[i] != idx[j];
    }
    CHECK(ok);
    bool faixa = true;
    for (const SynthPair& p : s.pairs) {
        for (double v : p.x) faixa = faixa && v >= 0.0 && v <= 1.0;
        faixa = faixa && p.oraculo >= 0.0 && p.oraculo <= 1.0;
    }
    CHECK(faixa);
}

TEST_CASE("synth: candidatos alinhados com o uso") {
    const SynthData s = generateSynth(SynthConfig{});
    std::size_t comEspecie = 0;
    bool ok = true;
    for (std::size_t u = 0; u < s.consultas.size(); ++u) {
        const auto& esp = s.consultas[u].sonho.especies;
        if (esp.empty()) continue;
        ++comEspecie;
        std::size_t dentro = 0;
        for (std::size_t i : s.petsDoUsuario[u])
            dentro += std::find(esp.begin(), esp.end(), s.pets[i].especie) != esp.end() ? 1 : 0;
        ok = ok && dentro == 16;
    }
    CHECK(comEspecie > 0);
    CHECK(ok);

    const SynthData p = generateSynth(SynthConfig{42, 30, 40, 20, 0.08, 0.03});
    bool total = true;
    for (const auto& idx : p.petsDoUsuario) {
        total = total && idx.size() == 20;
        for (std::size_t i = 0; i < idx.size(); ++i)
            for (std::size_t j = i + 1; j < idx.size(); ++j) total = total && idx[i] != idx[j];
    }
    CHECK(total);
}

TEST_CASE("synth: Rng(42) uniform01 e normal") {
    Rng r(42);
    const int n = 100000;
    double soma = 0.0;
    for (int i = 0; i < n; ++i) {
        const double u = r.uniform01();
        CHECK(u >= 0.0 && u < 1.0);
        soma += u;
    }
    CHECK_NEAR(soma / n, 0.5, 0.01);

    Rng g(42);
    double s1 = 0.0, s2 = 0.0;
    for (int i = 0; i < n; ++i) {
        const double z = g.normal(0.0, 1.0);
        s1 += z;
        s2 += z * z;
    }
    const double media = s1 / n;
    const double dp = std::sqrt(s2 / n - media * media);
    CHECK_NEAR(media, 0.0, 0.02);
    CHECK_NEAR(dp, 1.0, 0.02);
}

TEST_CASE("synth: uniformInt, choice e amostra sem reposicao") {
    Rng r(7);
    for (int i = 0; i < 1000; ++i) CHECK(r.uniformInt(5) < 5);
    CHECK(r.choice({0.0, 1.0}) == 1);
    const auto a = r.sampleWithoutReplacement(10, 10);
    std::vector<int> visto(10, 0);
    for (std::size_t v : a) visto[v]++;
    bool perm = true;
    for (int c : visto) perm = perm && c == 1;
    CHECK(perm);
}

TEST_CASE("synth: oraculo aplica multiplicadores") {
    Pet pet;
    pet.id = "o";
    pet.especie = "cachorro";
    pet.porte = Porte::Grande;
    pet.sociavelPessoa = false;
    MatchQuery q;
    CHECK_NEAR(oracleScore(pet, q), 1.0, 1e-12);
    q.contexto.possuiCriancas = true;
    CHECK_NEAR(oracleScore(pet, q), 0.0, 1e-12);
    MatchQuery q2;
    q2.contexto.residencia = Residencia::Apartamento;
    CHECK_NEAR(oracleScore(pet, q2), (1.0 / 3.0) * 0.4, 1e-12);
}

// Afirma ordem relativa com margem, nunca números exatos: o modelo pode ser retreinado.
#include <cstdio>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

#include "mini_test.hpp"
#include "ml/matcher.hpp"

#ifndef MATCH_MODEL_DEFAULT_PATH
#define MATCH_MODEL_DEFAULT_PATH "models/match_model.txt"
#endif

using namespace match;

namespace {

std::string modelPath() {
    const char* env = std::getenv("MATCH_MODEL_PATH");
    if (env != nullptr && env[0] != '\0') return env;
    return MATCH_MODEL_DEFAULT_PATH;
}

bool carregar(Matcher* m) {
    std::string erro;
    const std::string path = modelPath();
    const bool ok = m->load(path, &erro);
    if (!ok) std::fprintf(stderr, "  modelo nao carregou (%s): %s\n", path.c_str(), erro.c_str());
    CHECK(ok);
    CHECK(m->model().treinado);
    return ok;
}

Pet base(const std::string& id, const std::string& especie, Porte porte) {
    Pet p;
    p.id = id;
    p.especie = especie;
    p.raca = "srd";
    p.cor = "caramelo";
    p.porte = porte;
    p.sexo = Sexo::F;
    p.idadeAnos = 3.0;
    p.castrado = true;
    p.sociavelPessoa = true;
    p.sociavelAnimal = true;
    p.numVacinas = 3;
    p.lat = -8.05;
    p.lon = -34.90;
    return p;
}

int scoreDe(const std::vector<MatchResult>& r, const std::string& id) {
    for (const MatchResult& x : r)
        if (x.petId == id) return x.score;
    std::fprintf(stderr, "  pet ausente do ranking: %s\n", id.c_str());
    CHECK(false);
    return -1000;
}

std::vector<MatchResult> rankTodos(const Matcher& m, const std::vector<Pet>& pets, const MatchQuery& q) {
    return m.rank(pets, q, MatchConfig{pets.size(), pets.size(), m.model().alpha});
}

void checkGap(int maior, int menor, int margem, const char* caso) {
    const bool ok = maior - menor >= margem;
    std::printf("  %s: %d vs %d (gap %d, minimo %d)\n", caso, maior, menor, maior - menor, margem);
    CHECK(ok);
}

}  // namespace

TEST_CASE("regressao (a): apto sem area e sem experiencia -> cao G e equino abaixo do gato P") {
    Matcher m;
    if (!carregar(&m)) return;
    MatchQuery q;
    q.contexto.residencia = Residencia::Apartamento;
    q.contexto.areaExterna = false;
    q.contexto.experienciaComAnimais = false;
    const std::vector<Pet> pets = {base("gatoP", "gato", Porte::Pequeno),
                                   base("caoG", "cachorro", Porte::Grande),
                                   base("equino", "equino", Porte::Grande)};
    const auto r = rankTodos(m, pets, q);
    checkGap(scoreDe(r, "gatoP"), scoreDe(r, "caoG"), 8, "(a) gato P vs cao G");
    checkGap(scoreDe(r, "gatoP"), scoreDe(r, "equino"), 8, "(a) gato P vs equino");
}

TEST_CASE("regressao (b): com criancas -> cao nao sociavel com pessoas bem abaixo") {
    Matcher m;
    if (!carregar(&m)) return;
    MatchQuery q;
    q.sonho.especies = {"cachorro"};
    q.contexto.possuiCriancas = true;
    q.contexto.residencia = Residencia::Casa;
    q.contexto.areaExterna = true;
    q.contexto.tempo = Tempo::MeioPeriodo;
    q.contexto.experienciaComAnimais = true;
    Pet ok = base("sociavel", "cachorro", Porte::Medio);
    Pet ruim = ok;
    ruim.id = "arisco";
    ruim.sociavelPessoa = false;
    const auto r = rankTodos(m, {ok, ruim}, q);
    checkGap(scoreDe(r, "sociavel"), scoreDe(r, "arisco"), 8, "(b) sociavelPessoa");
}

TEST_CASE("regressao (c): pediu porte Grande -> cao G vence o cao P") {
    Matcher m;
    if (!carregar(&m)) return;
    MatchQuery q;
    q.sonho.especies = {"cachorro"};
    q.sonho.portes = {Porte::Grande};
    q.contexto.residencia = Residencia::Casa;
    q.contexto.areaExterna = true;
    q.contexto.tempo = Tempo::MeioPeriodo;
    q.contexto.experienciaComAnimais = true;
    const auto r = rankTodos(m, {base("G", "cachorro", Porte::Grande), base("P", "cachorro", Porte::Pequeno)}, q);
    checkGap(scoreDe(r, "G"), scoreDe(r, "P"), 5, "(c) porte pedido");
}

TEST_CASE("regressao (d): sem experiencia -> pet com necessidades especiais abaixo (tempo nao pesa)") {
    Matcher m;
    if (!carregar(&m)) return;
    const std::optional<Tempo> tempos[] = {Tempo::MeioPeriodo, Tempo::PeriodoIntegral, std::nullopt};
    for (const auto& t : tempos) {
        MatchQuery q;
        q.sonho.aceitaNecessidadesEspeciais = true;
        q.contexto.experienciaComAnimais = false;
        q.contexto.residencia = Residencia::Casa;
        q.contexto.areaExterna = true;
        q.contexto.tempo = t;
        Pet sem = base("sem", "cachorro", Porte::Medio);
        Pet com = sem;
        com.id = "com";
        com.necessidadesEspeciais = true;
        const auto r = rankTodos(m, {sem, com}, q);
        checkGap(scoreDe(r, "sem"), scoreDe(r, "com"), 5, "(d) necessidades sem experiencia");
    }
}

TEST_CASE("regressao (e): match perfeito chega a >= 98") {
    Matcher m;
    if (!carregar(&m)) return;
    MatchQuery q;
    q.sonho.especies = {"cachorro"};
    q.sonho.racas = {"srd"};
    q.sonho.cores = {"caramelo"};
    q.sonho.portes = {Porte::Medio};
    q.sonho.sexo = Sexo::F;
    q.sonho.idadeMin = 1.0;
    q.sonho.idadeMax = 5.0;
    q.sonho.castrado = Preferencia::Quero;
    q.sonho.querVacinado = true;
    q.sonho.aceitaNecessidadesEspeciais = false;
    q.sonho.raioKm = 10.0;
    q.contexto.possuiCriancas = true;
    q.contexto.possuiAnimais = true;
    q.contexto.residencia = Residencia::Casa;
    q.contexto.areaExterna = true;
    q.contexto.tempo = Tempo::PeriodoIntegral;
    q.contexto.experienciaComAnimais = true;
    q.contexto.lat = -8.05;
    q.contexto.lon = -34.90;
    const auto r = rankTodos(m, {base("perfeito", "cachorro", Porte::Medio)}, q);
    const int s = scoreDe(r, "perfeito");
    std::printf("  (e) score do match perfeito = %d (minimo 98)\n", s);
    CHECK(s >= 98);
    CHECK(s <= 100);
}

#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

#include "mini_test.hpp"
#include "ml/matcher.hpp"
#include "ml/model_io.hpp"

using namespace match;

namespace {

const double kPi = 3.14159265358979323846;

Model modeloIrracional() {
    Model m;
    for (std::size_t f = 0; f < kNumFeatures; ++f) {
        m.theta[f] = -kPi / (7.0 + static_cast<double>(f));
        m.pesos[f] = std::sqrt(2.0) / (3.0 + static_cast<double>(f));
    }
    m.bias = std::exp(1.0) / 11.0;
    m.alpha = 1.0 / 3.0;
    m.k = 17;
    m.seed = 1234567890123ULL;
    m.pMax = kPi / 4.0;
    m.metricas["auc_teste"] = kPi / 4.0;
    m.metricas["logloss"] = 0.1 + 0.2;
    return m;
}

std::string lerArquivo(const std::string& p) {
    std::ifstream in(p);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

void escreverArquivo(const std::string& p, const std::string& txt) {
    std::ofstream out(p, std::ios::trunc);
    out << txt;
}

std::string substituir(std::string s, const std::string& de, const std::string& para) {
    const auto pos = s.find(de);
    if (pos != std::string::npos) s.replace(pos, de.size(), para);
    return s;
}

std::string removerLinha(const std::string& s, const std::string& prefixo) {
    std::istringstream in(s);
    std::string out, l;
    while (std::getline(in, l))
        if (l.rfind(prefixo, 0) != 0) out += l + "\n";
    return out;
}

}  // namespace

TEST_CASE("model_io: save -> load com igualdade exata") {
    const std::string path = "mt_model_roundtrip.txt";
    const Model m = modeloIrracional();
    std::string erro;
    CHECK(saveModel(m, path, &erro));
    Model lido;
    CHECK(loadModel(path, &lido, &erro));
    for (std::size_t f = 0; f < kNumFeatures; ++f) {
        CHECK(lido.theta[f] == m.theta[f]);
        CHECK(lido.pesos[f] == m.pesos[f]);
    }
    CHECK(lido.bias == m.bias);
    CHECK(lido.alpha == m.alpha);
    CHECK(lido.k == m.k);
    CHECK(lido.seed == m.seed);
    CHECK(lido.pMax == m.pMax);
    CHECK(lido.versao == 1);
    CHECK(lido.treinado);
    CHECK(lido.metricas == m.metricas);
    std::remove(path.c_str());
}

TEST_CASE("model_io: arquivos invalidos -> false e Matcher mantem o anterior") {
    const std::string bom = "mt_model_bom.txt";
    const std::string ruim = "mt_model_ruim.txt";
    const Model m = modeloIrracional();
    std::string erro;
    CHECK(saveModel(m, bom, &erro));
    const std::string texto = lerArquivo(bom);

    Matcher mt;
    CHECK(mt.load(bom, &erro));
    CHECK(mt.model().treinado);
    CHECK(mt.model().k == 17);

    const std::string casos[] = {
        removerLinha(texto, "theta TEMPO "),                                   // theta faltando
        substituir(texto, "versao 1", "versao 2"),                             // versão 2
        substituir(texto, "features ESPECIE RACA", "features RACA ESPECIE"),   // feature trocada
        removerLinha(texto, "alpha ") + "alpha 1.5\n",                        // alpha fora da faixa
        removerLinha(texto, "peso COR ") + "peso COR -1\n",                    // peso negativo
        texto + "theta ESPECIE 1\n",                                           // theta duplicado
        removerLinha(texto, "bias ") + "bias abc\n",                          // número inválido
        removerLinha(texto, "p_max ") + "p_max 0\n",                         // p_max fora de (0,1]
        removerLinha(texto, "p_max ") + "p_max 1.5\n",
        removerLinha(texto, "p_max ") + "p_max abc\n",
    };
    for (const std::string& c : casos) {
        escreverArquivo(ruim, c);
        std::string e;
        CHECK(!mt.load(ruim, &e));
        CHECK(!e.empty());
        CHECK(mt.model().k == 17);
        CHECK(mt.model().theta[TEMPO] == m.theta[TEMPO]);
        CHECK(mt.model().alpha == m.alpha);
    }
    std::string e;
    CHECK(!mt.load("mt_nao_existe.txt", &e));
    CHECK(mt.model().k == 17);
    std::remove(bom.c_str());
    std::remove(ruim.c_str());
}

TEST_CASE("model_io: arquivo antigo sem p_max carrega com pMax = 1 e scores identicos") {
    const std::string path = "mt_model_sem_pmax.txt";
    Model m = modeloIrracional();
    m.pMax = 1.0;
    std::string erro;
    CHECK(saveModel(m, path, &erro));
    escreverArquivo(path, removerLinha(lerArquivo(path), "p_max "));
    CHECK(lerArquivo(path).find("p_max") == std::string::npos);
    Matcher antigo;
    CHECK(antigo.load(path, &erro));
    CHECK(antigo.model().pMax == 1.0);
    m.treinado = true;
    const Matcher novo(m);
    Pet p;
    p.id = "x";
    p.especie = "gato";
    MatchQuery q;
    q.sonho.especies = {"cachorro"};
    const auto ra = antigo.rank({p}, q);
    const auto rn = novo.rank({p}, q);
    CHECK(ra.size() == 1 && rn.size() == 1);
    if (ra.size() == 1 && rn.size() == 1) {
        CHECK(ra[0].scoreExato == rn[0].scoreExato);
        CHECK_NEAR(ra[0].scoreExato, m.alpha * ra[0].probRL + (1 - m.alpha) * ra[0].similaridade, 1e-12);
    }
    std::remove(path.c_str());
}

TEST_CASE("model_io: comentarios e chaves desconhecidas") {
    const std::string path = "mt_model_extra.txt";
    const Model m = modeloIrracional();
    std::string erro;
    CHECK(saveModel(m, path, &erro));
    escreverArquivo(path, "# comentario\nchave_nova 1 2 3\n\n" + lerArquivo(path));
    Model lido;
    CHECK(loadModel(path, &lido, &erro));
    CHECK(lido.bias == m.bias);
    std::remove(path.c_str());
}

TEST_CASE("model_io: save atomico (sem .tmp, substitui arquivo existente)") {
    const std::string path = "mt_model_atomic.txt";
    escreverArquivo(path, "lixo antigo\n");
    const Model m = modeloIrracional();
    std::string erro;
    CHECK(saveModel(m, path, &erro));
    CHECK(!std::ifstream(path + ".tmp").good());
    Model lido;
    CHECK(loadModel(path, &lido, &erro));
    CHECK(lido.bias == m.bias);
    CHECK(lerArquivo(path).find("lixo") == std::string::npos);
    std::remove(path.c_str());

    erro.clear();
    CHECK(!saveModel(m, "dir_inexistente_mt/modelo.txt", &erro));
    CHECK(!erro.empty());
    CHECK(!std::ifstream("dir_inexistente_mt/modelo.txt.tmp").good());
}

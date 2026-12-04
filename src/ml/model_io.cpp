#include "ml/model_io.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <locale>
#include <sstream>
#include <vector>

namespace match {

namespace {

bool fail(std::string* erro, const std::string& msg) {
    if (erro) *erro = msg;
    return false;
}

int featureIndex(const std::string& nome) {
    for (std::size_t f = 0; f < kNumFeatures; ++f)
        if (nome == kFeatureNames[f]) return static_cast<int>(f);
    return -1;
}

template <typename T>
bool parseNumber(const std::string& tok, T* out) {
    std::istringstream is(tok);
    is.imbue(std::locale::classic());
    T v{};
    is >> v;
    if (is.fail()) return false;
    char extra = 0;
    if (is >> extra) return false;
    *out = v;
    return true;
}

std::vector<std::string> tokens(const std::string& linha) {
    std::istringstream is(linha);
    is.imbue(std::locale::classic());
    std::vector<std::string> t;
    std::string s;
    while (is >> s) t.push_back(s);
    return t;
}

}  // namespace

bool saveModel(const Model& m, const std::string& path, std::string* erro) {
    std::ostringstream os;
    os.imbue(std::locale::classic());
    os.precision(std::numeric_limits<double>::max_digits10);
    os << "# bicho-capiba match model\n";
    os << "versao " << m.versao << "\n";
    os << "features";
    for (const char* n : kFeatureNames) os << ' ' << n;
    os << "\n";
    os << "bias " << m.bias << "\n";
    for (std::size_t f = 0; f < kNumFeatures; ++f)
        os << "theta " << kFeatureNames[f] << ' ' << m.theta[f] << "\n";
    for (std::size_t f = 0; f < kNumFeatures; ++f)
        os << "peso " << kFeatureNames[f] << ' ' << m.pesos[f] << "\n";
    os << "alpha " << m.alpha << "\n";
    os << "k " << m.k << "\n";
    os << "seed " << m.seed << "\n";
    os << "p_max " << m.pMax << "\n";
    for (const auto& kv : m.metricas) os << "metrica " << kv.first << ' ' << kv.second << "\n";

    const std::string tmp = path + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) return fail(erro, "nao foi possivel abrir para escrita: " + tmp);
        const std::string texto = os.str();
        out.write(texto.data(), static_cast<std::streamsize>(texto.size()));
        out.flush();
        if (!out) {
            out.close();
            std::remove(tmp.c_str());
            return fail(erro, "falha ao escrever: " + tmp);
        }
    }
    if (std::rename(tmp.c_str(), path.c_str()) != 0) {
        std::remove(tmp.c_str());
        return fail(erro, "falha ao renomear para: " + path);
    }
    return true;
}

bool loadModel(const std::string& path, Model* saida, std::string* erro) {
    if (!saida) return fail(erro, "saida nula");
    std::ifstream in(path, std::ios::binary);
    if (!in) return fail(erro, "nao foi possivel abrir: " + path);

    Model tmp;
    bool temVersao = false, temFeatures = false, temBias = false;
    std::array<bool, kNumFeatures> temTheta{}, temPeso{};

    std::string linha;
    std::size_t nLinha = 0;
    while (std::getline(in, linha)) {
        ++nLinha;
        const std::string onde = "linha " + std::to_string(nLinha) + ": ";
        const std::vector<std::string> t = tokens(linha);
        if (t.empty() || t[0][0] == '#') continue;
        const std::string& chave = t[0];

        if (chave == "versao") {
            if (t.size() != 2 || !parseNumber(t[1], &tmp.versao)) return fail(erro, onde + "versao invalida");
            temVersao = true;
        } else if (chave == "features") {
            if (t.size() != kNumFeatures + 1) return fail(erro, onde + "features nao confere com kFeatureNames");
            for (std::size_t f = 0; f < kNumFeatures; ++f)
                if (t[f + 1] != kFeatureNames[f])
                    return fail(erro, onde + "features nao confere com kFeatureNames");
            temFeatures = true;
        } else if (chave == "bias") {
            if (t.size() != 2 || !parseNumber(t[1], &tmp.bias)) return fail(erro, onde + "bias invalido");
            temBias = true;
        } else if (chave == "theta" || chave == "peso") {
            const bool theta = chave == "theta";
            if (t.size() != 3) return fail(erro, onde + chave + " mal formado");
            const int f = featureIndex(t[1]);
            if (f < 0) return fail(erro, onde + chave + " com feature desconhecida: " + t[1]);
            const auto fi = static_cast<std::size_t>(f);
            auto& tem = theta ? temTheta : temPeso;
            if (tem[fi]) return fail(erro, onde + chave + " duplicado: " + t[1]);
            double v = 0.0;
            if (!parseNumber(t[2], &v)) return fail(erro, onde + chave + " nao numerico");
            (theta ? tmp.theta : tmp.pesos)[fi] = v;
            tem[fi] = true;
        } else if (chave == "alpha") {
            if (t.size() != 2 || !parseNumber(t[1], &tmp.alpha)) return fail(erro, onde + "alpha invalido");
        } else if (chave == "k") {
            long long k = 0;
            if (t.size() != 2 || !parseNumber(t[1], &k) || k < 1) return fail(erro, onde + "k invalido (>= 1)");
            tmp.k = static_cast<std::size_t>(k);
        } else if (chave == "seed") {
            unsigned long long s = 0;
            if (t.size() != 2 || t[1][0] == '-' || !parseNumber(t[1], &s)) return fail(erro, onde + "seed invalida");
            tmp.seed = static_cast<std::uint64_t>(s);
        } else if (chave == "p_max") {
            if (t.size() != 2 || !parseNumber(t[1], &tmp.pMax)) return fail(erro, onde + "p_max invalido");
        } else if (chave == "metrica") {
            double v = 0.0;
            if (t.size() != 3 || !parseNumber(t[2], &v)) return fail(erro, onde + "metrica mal formada");
            tmp.metricas[t[1]] = v;
        }
    }
    if (in.bad()) return fail(erro, "erro de leitura: " + path);

    if (!temVersao) return fail(erro, "versao ausente");
    if (tmp.versao != 1) return fail(erro, "versao nao suportada: " + std::to_string(tmp.versao));
    if (!temFeatures) return fail(erro, "linha features ausente");
    if (!temBias || !std::isfinite(tmp.bias)) return fail(erro, "bias ausente ou nao finito");
    for (std::size_t f = 0; f < kNumFeatures; ++f) {
        if (!temTheta[f]) return fail(erro, std::string("theta ausente: ") + kFeatureNames[f]);
        if (!temPeso[f]) return fail(erro, std::string("peso ausente: ") + kFeatureNames[f]);
        if (!std::isfinite(tmp.theta[f])) return fail(erro, std::string("theta nao finito: ") + kFeatureNames[f]);
        if (!std::isfinite(tmp.pesos[f])) return fail(erro, std::string("peso nao finito: ") + kFeatureNames[f]);
        if (tmp.pesos[f] < 0.0) return fail(erro, std::string("peso negativo: ") + kFeatureNames[f]);
    }
    if (!(tmp.alpha >= 0.0 && tmp.alpha <= 1.0)) return fail(erro, "alpha fora de [0,1]");
    if (tmp.k < 1) return fail(erro, "k < 1");
    if (!(tmp.pMax > 0.0 && tmp.pMax <= 1.0)) return fail(erro, "p_max fora de (0,1]");

    tmp.treinado = true;
    *saida = std::move(tmp);
    return true;
}

}  // namespace match

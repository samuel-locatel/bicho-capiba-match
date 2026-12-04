#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <locale>
#include <sstream>
#include <string>
#include <vector>

#include "ml/features.hpp"
#include "ml/gower.hpp"
#include "ml/logreg.hpp"
#include "ml/matcher.hpp"
#include "ml/metrics.hpp"
#include "ml/model_io.hpp"
#include "ml/rng.hpp"
#include "ml/synth.hpp"

using namespace match;

namespace {

struct Args {
    std::uint64_t seed = 42;
    std::string out = "models/match_model.txt";
    std::string real;
};

bool parseU64(const std::string& s, std::uint64_t* v) {
    if (s.empty() || s[0] == '-') return false;
    std::istringstream is(s);
    is.imbue(std::locale::classic());
    unsigned long long x = 0;
    is >> x;
    char extra = 0;
    if (is.fail() || (is >> extra)) return false;
    *v = static_cast<std::uint64_t>(x);
    return true;
}

bool parseDouble(const std::string& s, double* v) {
    std::istringstream is(s);
    is.imbue(std::locale::classic());
    double x = 0;
    is >> x;
    char extra = 0;
    if (is.fail() || (is >> extra)) return false;
    *v = x;
    return true;
}

bool parseArgs(int argc, char** argv, Args* a, std::string* erro) {
    for (int i = 1; i < argc; ++i) {
        const std::string k = argv[i];
        if (k == "--seed" || k == "--out" || k == "--real") {
            if (i + 1 >= argc) {
                *erro = k + " exige um valor";
                return false;
            }
            const std::string v = argv[++i];
            if (k == "--seed") {
                if (!parseU64(v, &a->seed)) {
                    *erro = "--seed invalida: " + v;
                    return false;
                }
            } else if (k == "--out") {
                if (v.empty()) {
                    *erro = "--out vazio";
                    return false;
                }
                a->out = v;
            } else {
                a->real = v;
            }
        } else {
            *erro = "argumento desconhecido: " + k;
            return false;
        }
    }
    return true;
}

bool readRealEvents(const std::string& path, std::vector<Sample>* out, std::string* erro) {
    std::ifstream in(path);
    if (!in) {
        *erro = "nao foi possivel abrir " + path;
        return false;
    }
    std::vector<Sample> tmp;
    std::string linha;
    std::size_t n = 0;
    while (std::getline(in, linha)) {
        ++n;
        if (!linha.empty() && linha.back() == '\r') linha.pop_back();
        if (linha.empty() || linha[0] == '#') continue;
        std::vector<std::string> campos;
        std::string c;
        std::istringstream ls(linha);
        while (std::getline(ls, c, '\t')) campos.push_back(c);
        const std::string onde = path + ":" + std::to_string(n) + ": ";
        if (campos.size() != 2 + kNumFeatures) {
            *erro = onde + "esperados 17 campos";
            return false;
        }
        Sample s{};
        double y = 0, w = 0;
        if (!parseDouble(campos[0], &y) || (y != 0.0 && y != 1.0)) {
            *erro = onde + "y deve ser 0 ou 1";
            return false;
        }
        if (!parseDouble(campos[1], &w) || !std::isfinite(w) || !(w > 0.0)) {
            *erro = onde + "s deve ser finito e > 0";
            return false;
        }
        for (std::size_t f = 0; f < kNumFeatures; ++f) {
            double x = 0;
            if (!parseDouble(campos[2 + f], &x) || !(x >= 0.0 && x <= 1.0)) {
                *erro = onde + "x" + std::to_string(f) + " deve estar em [0,1]";
                return false;
            }
            s.x[f] = x;
        }
        s.y = static_cast<int>(y);
        s.peso = 2.0 * w;
        tmp.push_back(s);
    }
    *out = std::move(tmp);
    return true;
}

double meanSkipNaN(const std::vector<double>& v) {
    double s = 0.0;
    std::size_t n = 0;
    for (double x : v)
        if (!std::isnan(x)) {
            s += x;
            ++n;
        }
    return n ? s / static_cast<double>(n) : std::numeric_limits<double>::quiet_NaN();
}

struct RankEval {
    double p5 = 0, spearman = 0, tauB = 0;
};

RankEval evalRank(const Matcher& m, std::size_t k, const SynthData& d,
                  const std::vector<std::size_t>& usuarios,
                  const std::vector<std::vector<std::size_t>>& paresDoUsuario) {
    std::vector<double> p5, sp, tb;
    for (std::size_t u : usuarios) {
        std::vector<Pet> pets;
        std::vector<double> U;
        std::vector<int> y;
        std::vector<std::string> ids;
        for (std::size_t pi : paresDoUsuario[u]) {
            const SynthPair& par = d.pairs[pi];
            pets.push_back(d.pets[d.petsDoUsuario[u][pets.size()]]);
            U.push_back(par.oraculo);
            y.push_back(par.y);
            ids.push_back(par.petId);
        }
        const std::vector<MatchResult> r = m.rank(pets, d.consultas[u], MatchConfig{k, k, m.model().alpha});
        std::vector<double> score(pets.size(), 0.0);
        for (const MatchResult& x : r)
            for (std::size_t i = 0; i < pets.size(); ++i)
                if (pets[i].id == x.petId) score[i] = x.scoreExato;
        p5.push_back(precisionAtK(score, y, ids, 5));
        sp.push_back(spearman(score, U));
        tb.push_back(kendallTauB(score, U));
    }
    return RankEval{meanSkipNaN(p5), meanSkipNaN(sp), meanSkipNaN(tb)};
}

std::string fmt(double v) {
    if (std::isnan(v)) return "     -";
    char b[32];
    std::snprintf(b, sizeof b, "%6.4f", v);
    return b;
}

}  // namespace

int main(int argc, char** argv) {
    Args args;
    std::string erro;
    if (!parseArgs(argc, argv, &args, &erro)) {
        std::cerr << "match_train: " << erro << "\n"
                  << "uso: match_train [--seed N] [--out caminho] [--real eventos.tsv]\n";
        return 2;
    }
    std::vector<Sample> reais;
    if (!args.real.empty() && !readRealEvents(args.real, &reais, &erro)) {
        std::cerr << "match_train: " << erro << "\n";
        return 2;
    }

    SynthConfig sc;
    sc.seed = args.seed;
    const SynthData d = generateSynth(sc);
    const std::size_t nU = d.consultas.size();

    std::vector<std::size_t> ordem(nU);
    for (std::size_t i = 0; i < nU; ++i) ordem[i] = i;
    Rng rngSplit(args.seed);
    rngSplit.shuffle(ordem);
    const auto nTreino = static_cast<std::size_t>(std::llround(0.70 * static_cast<double>(nU)));
    const auto nVal = static_cast<std::size_t>(std::llround(0.15 * static_cast<double>(nU)));
    std::vector<int> grupo(nU, 2);
    std::vector<std::size_t> usuariosTeste;
    for (std::size_t i = 0; i < nU; ++i) {
        const std::size_t u = ordem[i];
        grupo[u] = i < nTreino ? 0 : (i < nTreino + nVal ? 1 : 2);
        if (grupo[u] == 2) usuariosTeste.push_back(u);
    }

    std::vector<std::vector<std::size_t>> paresDoUsuario(nU);
    std::vector<Sample> treino, val;
    std::vector<std::size_t> paresTeste;
    for (std::size_t i = 0; i < d.pairs.size(); ++i) {
        const SynthPair& p = d.pairs[i];
        paresDoUsuario[p.usuario].push_back(i);
        const Sample s{p.x, p.y, 1.0};
        if (grupo[p.usuario] == 0) treino.push_back(s);
        else if (grupo[p.usuario] == 1) val.push_back(s);
        else paresTeste.push_back(i);
    }

    double nPos = 0.0;
    for (const Sample& s : treino) nPos += s.y;
    const double N = static_cast<double>(treino.size());
    const double taxaPos = N > 0 ? nPos / N : 0.0;
    const bool balancear = taxaPos < 0.4 || taxaPos > 0.6;
    auto balance = [](std::vector<Sample>& v) {
        double pos = 0.0;
        for (const Sample& s : v) pos += s.y;
        const double n = static_cast<double>(v.size());
        if (pos <= 0.0 || pos >= n) return;
        for (Sample& s : v) s.peso = n / (2.0 * (s.y == 1 ? pos : n - pos));
    };
    if (balancear) {
        balance(treino);
        balance(val);
    }

    if (!args.real.empty()) {
        std::size_t pos = 0;
        for (const Sample& s : reais) pos += s.y == 1 ? 1 : 0;
        const std::size_t neg = reais.size() - pos;
        if (reais.size() >= 200 && pos >= 50 && neg >= 50) {
            treino.insert(treino.end(), reais.begin(), reais.end());
            std::printf("refit: %zu eventos reais adicionados ao treino (%zu+, %zu-)\n", reais.size(), pos, neg);
        } else {
            std::printf("refit ignorado: %zu eventos (%zu+, %zu-); exige >= 200, >= 50+ e >= 50-\n",
                        reais.size(), pos, neg);
        }
    }

    LogisticRegression lr;
    const TrainConfig tc;
    const int epocas = lr.fit(treino, val, tc);

    Model model;
    model.theta = lr.theta;
    model.bias = lr.bias;
    // O Gower/KNN usa os pesos padrão, não weightsFromTheta(θ).
    // Com os θ aprendidos, EXPERIENCIA (e outras) quase não pesavam na régua.
    model.pesos = defaultWeights();
    model.alpha = 0.7;
    model.k = 20;
    model.treinado = true;
    model.seed = args.seed;
    double pMax = 0.0;
    for (const Sample& s : treino) pMax = std::max(pMax, lr.predictProba(s.x));
    model.pMax = pMax > 0.0 ? pMax : 1.0;

    Vec um{};
    um.fill(1.0);
    const Vec padrao = defaultWeights();
    std::vector<double> sRL, pRL, sB0, sB1, sU;
    std::vector<int> yT;
    for (std::size_t i : paresTeste) {
        const SynthPair& par = d.pairs[i];
        const std::size_t u = par.usuario;
        std::size_t petIdx = 0;
        for (std::size_t j = 0; j < paresDoUsuario[u].size(); ++j)
            if (paresDoUsuario[u][j] == i) petIdx = d.petsDoUsuario[u][j];
        const Partials parc = computePartials(d.pets[petIdx], d.consultas[u]);
        const double p = lr.predictProba(toLrInput(parc));
        const double S = 1.0 - gower(parc, model.pesos).distancia;
        pRL.push_back(p);
        sRL.push_back(blendScore(rescaleProb(p, model.pMax), S, model.alpha));
        sB0.push_back(1.0 - gower(parc, um).distancia);
        sB1.push_back(1.0 - gower(parc, padrao).distancia);
        sU.push_back(par.oraculo);
        yT.push_back(par.y);
    }
    const double aucRL = auc(sRL, yT), aucP = auc(pRL, yT), aucB0 = auc(sB0, yT),
                 aucB1 = auc(sB1, yT), aucTeto = auc(sU, yT);
    const double acc = accuracy(pRL, yT), ll = logLoss(pRL, yT);

    const Matcher mRL(model);
    Model b0m;
    b0m.pesos = um;
    const Matcher mB0(b0m);
    const Matcher mB1{Model{}};
    const RankEval rl10 = evalRank(mRL, 10, d, usuariosTeste, paresDoUsuario);
    const RankEval rl20 = evalRank(mRL, 20, d, usuariosTeste, paresDoUsuario);
    const RankEval b010 = evalRank(mB0, 10, d, usuariosTeste, paresDoUsuario);
    const RankEval b020 = evalRank(mB0, 20, d, usuariosTeste, paresDoUsuario);
    const RankEval b110 = evalRank(mB1, 10, d, usuariosTeste, paresDoUsuario);
    const RankEval b120 = evalRank(mB1, 20, d, usuariosTeste, paresDoUsuario);
    std::vector<double> p5teto;
    for (std::size_t u : usuariosTeste) {
        std::vector<double> U;
        std::vector<int> y;
        std::vector<std::string> ids;
        for (std::size_t pi : paresDoUsuario[u]) {
            U.push_back(d.pairs[pi].oraculo);
            y.push_back(d.pairs[pi].y);
            ids.push_back(d.pairs[pi].petId);
        }
        p5teto.push_back(precisionAtK(U, y, ids, 5));
    }
    const double p5Teto = meanSkipNaN(p5teto);
    const double nan = std::numeric_limits<double>::quiet_NaN();

    std::printf("match_train seed=%llu | pares=%zu | usuarios treino/val/teste=%zu/%zu/%zu | tau=%.6f\n",
                static_cast<unsigned long long>(args.seed), d.pairs.size(), nTreino, nVal,
                usuariosTeste.size(), d.tau);
    std::printf("taxa de positivos no treino=%.4f (balanceamento %s) | epocas=%d | loss val=%.6f\n\n",
                taxaPos, balancear ? "ATIVO" : "nao", epocas, lr.loss(val, false));
    std::printf("%-26s %10s %8s %8s %8s %8s\n", "metrica (teste)", "RL(score)", "RL(p)", "B0", "B1", "teto");
    auto linha = [](const char* nome, double a, double b, double c, double e, double f) {
        std::printf("%-26s %10s %8s %8s %8s %8s\n", nome, fmt(a).c_str(), fmt(b).c_str(), fmt(c).c_str(),
                    fmt(e).c_str(), fmt(f).c_str());
    };
    linha("AUC (todos os pares)", aucRL, aucP, aucB0, aucB1, aucTeto);
    linha("acuracia (p>=0.5)", nan, acc, nan, nan, nan);
    linha("log-loss", nan, ll, nan, nan, nan);
    linha("P@5 (rank k=10)", rl10.p5, nan, b010.p5, b110.p5, p5Teto);
    linha("Spearman medio (k=10)", rl10.spearman, nan, b010.spearman, b110.spearman, nan);
    linha("tau-b medio (k=10)", rl10.tauB, nan, b010.tauB, b110.tauB, nan);
    linha("P@5 (reordenar 20)", rl20.p5, nan, b020.p5, b120.p5, p5Teto);
    linha("Spearman medio (k=20)", rl20.spearman, nan, b020.spearman, b120.spearman, nan);
    linha("tau-b medio (k=20)", rl20.tauB, nan, b020.tauB, b120.tauB, nan);

    std::printf("\ntheta aprendido / peso do Gower (bias=%.6f, p_max treino=%.6f):\n", lr.bias, model.pMax);
    for (std::size_t f = 0; f < kNumFeatures; ++f)
        std::printf("  %-15s theta=%9.4f  peso=%7.4f\n", kFeatureNames[f], lr.theta[f], model.pesos[f]);

    struct Crit {
        const char* nome;
        bool ok;
        double lhs, rhs;
    };
    const Crit crits[] = {
        {"AUC_RL >= 0.9*AUC_teto", aucRL >= 0.9 * aucTeto, aucRL, 0.9 * aucTeto},
        {"AUC_RL >= AUC_B0 + 0.02", aucRL >= aucB0 + 0.02, aucRL, aucB0 + 0.02},
        {"P@5_RL >= P@5_B0 (k=10)", rl10.p5 >= b010.p5, rl10.p5, b010.p5},
        {"tau-b medio >= 0.5 (k=10)", rl10.tauB >= 0.5, rl10.tauB, 0.5},
        {"AUC_RL >= 0.75", aucRL >= 0.75, aucRL, 0.75},
    };
    bool aceito = true;
    std::printf("\nAceite:\n");
    for (const Crit& c : crits) {
        aceito = aceito && c.ok;
        std::printf("  [%s] %-28s (%.4f vs %.4f)\n", c.ok ? "PASSOU" : "FALHOU", c.nome, c.lhs, c.rhs);
    }
    std::printf("%s\n", aceito ? "ACEITE: PASSOU" : "ACEITE: FALHOU (modelo gravado mesmo assim)");

    auto& mt = model.metricas;
    mt["auc_teste"] = aucRL;
    mt["auc_p_teste"] = aucP;
    mt["acuracia_teste"] = acc;
    mt["logloss_teste"] = ll;
    mt["auc_b0"] = aucB0;
    mt["auc_b1"] = aucB1;
    mt["auc_teto"] = aucTeto;
    mt["p_at_5_k10"] = rl10.p5;
    mt["spearman_k10"] = rl10.spearman;
    mt["tau_b_k10"] = rl10.tauB;
    mt["p_at_5_k20"] = rl20.p5;
    mt["spearman_k20"] = rl20.spearman;
    mt["tau_b_k20"] = rl20.tauB;
    mt["p_at_5_b0_k10"] = b010.p5;
    mt["p_at_5_b1_k10"] = b110.p5;
    mt["tau_b_b0_k10"] = b010.tauB;
    mt["tau_b_b1_k10"] = b110.tauB;
    mt["p_at_5_teto"] = p5Teto;
    mt["epocas"] = epocas;
    mt["tau_oraculo"] = d.tau;
    mt["taxa_positivos_treino"] = taxaPos;
    mt["aceite"] = aceito ? 1.0 : 0.0;
    for (auto it = mt.begin(); it != mt.end();) {
        if (!std::isfinite(it->second)) it = mt.erase(it);
        else ++it;
    }

    const std::filesystem::path outPath(args.out);
    std::error_code ec;
    if (outPath.has_parent_path()) std::filesystem::create_directories(outPath.parent_path(), ec);
    if (!saveModel(model, args.out, &erro)) {
        std::cerr << "match_train: " << erro << "\n";
        return 1;
    }
    Matcher verificacao;
    if (!verificacao.load(args.out, &erro)) {
        std::cerr << "match_train: o modelo gravado nao recarrega: " << erro << "\n";
        return 1;
    }
    if (verificacao.model().theta != model.theta || verificacao.model().bias != model.bias ||
        verificacao.model().pesos != model.pesos || verificacao.model().pMax != model.pMax) {
        std::cerr << "match_train: o modelo recarregado difere do treinado\n";
        return 1;
    }
    std::printf("\nmodelo gravado e reverificado em %s\n", args.out.c_str());
    return 0;
}

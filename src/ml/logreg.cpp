#include "ml/logreg.hpp"

#include <algorithm>
#include <cmath>

namespace match {

namespace {

constexpr double kEpsProb = 1e-12;

double dot(const Vec& a, const Vec& b) {
    double s = 0.0;
    for (std::size_t f = 0; f < kNumFeatures; ++f) s += a[f] * b[f];
    return s;
}

}  // namespace

double sigmoid(double z) {
    if (z >= 0.0) return 1.0 / (1.0 + std::exp(-z));
    const double e = std::exp(z);
    return e / (1.0 + e);
}

double LogisticRegression::predictProba(const Vec& x) const { return sigmoid(bias + dot(theta, x)); }

double LogisticRegression::loss(const std::vector<Sample>& amostras, bool comL2,
                                double lambda) const {
    double soma = 0.0, somaPesos = 0.0;
    for (const Sample& s : amostras) {
        const double p = std::min(1.0 - kEpsProb, std::max(kEpsProb, predictProba(s.x)));
        const double bce = s.y == 1 ? -std::log(p) : -std::log(1.0 - p);
        soma += s.peso * bce;
        somaPesos += s.peso;
    }
    double j = somaPesos > 0.0 ? soma / somaPesos : 0.0;
    if (comL2) j += 0.5 * lambda * dot(theta, theta);
    return j;
}

void LogisticRegression::gradient(const std::vector<Sample>& amostras, double lambda,
                                  Vec* gTheta, double* gBias) const {
    Vec g{};
    double gb = 0.0, somaPesos = 0.0;
    for (const Sample& s : amostras) {
        const double r = s.peso * (predictProba(s.x) - static_cast<double>(s.y));
        for (std::size_t f = 0; f < kNumFeatures; ++f) g[f] += r * s.x[f];
        gb += r;
        somaPesos += s.peso;
    }
    const double inv = somaPesos > 0.0 ? 1.0 / somaPesos : 0.0;
    for (std::size_t f = 0; f < kNumFeatures; ++f) g[f] = g[f] * inv + lambda * theta[f];
    *gTheta = g;
    *gBias = gb * inv;
}

void LogisticRegression::gradientStep(const std::vector<Sample>& amostras, double lr,
                                      double lambda) {
    Vec g{};
    double gb = 0.0;
    gradient(amostras, lambda, &g, &gb);
    for (std::size_t f = 0; f < kNumFeatures; ++f) theta[f] -= lr * g[f];
    bias -= lr * gb;
}

int LogisticRegression::fit(const std::vector<Sample>& treino, const std::vector<Sample>& val,
                            const TrainConfig& cfg) {
    theta = Vec{};
    bias = 0.0;
    const std::vector<Sample>& alvo = val.empty() ? treino : val;

    Vec melhorTheta = theta;
    double melhorBias = bias;
    double melhorPerda = loss(alvo, false);
    int semMelhora = 0;
    int epocas = 0;
    for (int e = 0; e < cfg.maxEpocas; ++e) {
        gradientStep(treino, cfg.lr, cfg.lambda);
        ++epocas;
        const double perda = loss(alvo, false);
        if (perda < melhorPerda) {
            const bool melhoraReal = (melhorPerda - perda) >= cfg.minMelhora;
            melhorPerda = perda;
            melhorTheta = theta;
            melhorBias = bias;
            semMelhora = melhoraReal ? 0 : semMelhora + 1;
        } else {
            ++semMelhora;
        }
        if (semMelhora >= cfg.paciencia) break;
    }
    theta = melhorTheta;
    bias = melhorBias;
    return epocas;
}

Vec weightsFromTheta(const Vec& t) {
    Vec w{};
    for (std::size_t f = 0; f < kNumFeatures; ++f) w[f] = std::max(0.05, -t[f]);
    return w;
}

}  // namespace match

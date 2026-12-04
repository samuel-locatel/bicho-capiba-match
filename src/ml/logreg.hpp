#pragma once

#include <vector>

#include "ml/types.hpp"

namespace match {

struct TrainConfig {
    double lr = 0.5, lambda = 1e-3;
    int maxEpocas = 5000, paciencia = 200;
    double minMelhora = 1e-6;
};

struct Sample {
    Vec x;
    int y;
    double peso = 1.0;
};

double sigmoid(double z);

class LogisticRegression {
public:
    double predictProba(const Vec& x) const;
    double loss(const std::vector<Sample>&, bool comL2, double lambda = 1e-3) const;
    void gradient(const std::vector<Sample>&, double lambda, Vec* gTheta, double* gBias) const;
    void gradientStep(const std::vector<Sample>&, double lr, double lambda);
    int fit(const std::vector<Sample>& treino, const std::vector<Sample>& val, const TrainConfig&);

    Vec theta{};
    double bias = 0.0;
};

Vec weightsFromTheta(const Vec& theta);

}  // namespace match

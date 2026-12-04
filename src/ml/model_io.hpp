#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

#include "ml/gower.hpp"
#include "ml/types.hpp"

namespace match {

struct Model {
    int versao = 1;
    Vec theta{};
    double bias = 0;
    Vec pesos = defaultWeights();
    double alpha = 0.7;
    std::size_t k = 20;
    bool treinado = false;
    std::map<std::string, double> metricas;
    std::uint64_t seed = 42;
    // Maior p da RL no treino; o score usa min(1, p/pMax). Chave `p_max` opcional: ausente = 1.
    double pMax = 1.0;
};

bool saveModel(const Model&, const std::string& path, std::string* erro);
bool loadModel(const std::string& path, Model* saida, std::string* erro);

}  // namespace match

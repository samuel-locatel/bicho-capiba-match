#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "ml/types.hpp"

namespace match {

struct SynthConfig {
    std::uint64_t seed = 42;
    std::size_t nPets = 1500, nUsuarios = 600, petsPorUsuario = 20;
    double ruido = 0.08, taxaInversao = 0.03;
};

struct SynthPair {
    std::size_t usuario;
    std::string petId;
    Vec x;
    double oraculo;
    int y;
};

struct SynthData {
    std::vector<Pet> pets;
    std::vector<MatchQuery> consultas;
    std::vector<std::vector<std::size_t>> petsDoUsuario;
    std::vector<SynthPair> pairs;
    double tau = 0.0;
};

SynthData generateSynth(const SynthConfig&);
std::vector<SynthPair> generateDataset(const SynthConfig&);
double oracleScore(const Pet&, const MatchQuery&);

Vec oracleWeights();

}  // namespace match

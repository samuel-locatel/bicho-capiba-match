// Proibido usar std::*_distribution e std::shuffle (o stream muda entre libc++ e libstdc++).
#pragma once

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace match {

class Rng {
public:
    explicit Rng(std::uint64_t seed);
    double uniform01();
    std::size_t uniformInt(std::size_t n);
    double normal(double mu, double sigma);
    std::size_t choice(const std::vector<double>& probs);

    void shuffle(std::vector<std::size_t>& v);
    std::vector<std::size_t> sampleWithoutReplacement(std::size_t n, std::size_t m);

private:
    std::mt19937_64 eng_;
};

}  // namespace match

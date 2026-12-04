#include "ml/rng.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <utility>

namespace match {

namespace {
constexpr double kPi = 3.14159265358979323846;
}

Rng::Rng(std::uint64_t seed) : eng_(seed) {}

double Rng::uniform01() { return static_cast<double>(eng_() >> 11) * 0x1.0p-53; }

std::size_t Rng::uniformInt(std::size_t n) {
    if (n == 0) throw std::invalid_argument("Rng::uniformInt: n == 0");
    const auto v = static_cast<std::size_t>(std::floor(uniform01() * static_cast<double>(n)));
    return std::min(n - 1, v);
}

double Rng::normal(double mu, double sigma) {
    const double u1 = 1.0 - uniform01();
    const double u2 = uniform01();
    return mu + sigma * std::sqrt(-2.0 * std::log(u1)) * std::cos(2.0 * kPi * u2);
}

std::size_t Rng::choice(const std::vector<double>& probs) {
    if (probs.empty()) throw std::invalid_argument("Rng::choice: probs vazio");
    const double u = uniform01();
    double acc = 0.0;
    for (std::size_t i = 0; i < probs.size(); ++i) {
        acc += probs[i];
        if (u < acc) return i;
    }
    return probs.size() - 1;
}

void Rng::shuffle(std::vector<std::size_t>& v) {
    const std::size_t n = v.size();
    for (std::size_t i = 0; i + 1 < n; ++i) {
        const std::size_t j = i + uniformInt(n - i);
        std::swap(v[i], v[j]);
    }
}

std::vector<std::size_t> Rng::sampleWithoutReplacement(std::size_t n, std::size_t m) {
    if (m > n) throw std::invalid_argument("Rng::sampleWithoutReplacement: m > n");
    std::vector<std::size_t> idx(n);
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    for (std::size_t i = 0; i < m; ++i) {
        const std::size_t j = i + uniformInt(n - i);
        std::swap(idx[i], idx[j]);
    }
    idx.resize(m);
    return idx;
}

}  // namespace match

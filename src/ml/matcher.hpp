// rank é const e reentrante (sem estado mutável nem RNG): várias threads, sem lock.
// load não é seguro durante um rank: carregar uma vez na inicialização.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "ml/gower.hpp"
#include "ml/model_io.hpp"
#include "ml/types.hpp"

namespace match {

class Matcher {
public:
    Matcher();
    explicit Matcher(Model modelo);
    bool load(const std::string& path, std::string* erro);
    std::vector<MatchResult> rank(const std::vector<Pet>&, const MatchQuery&,
                                  std::optional<MatchConfig> cfg = std::nullopt) const;
    const Model& model() const;

private:
    Model model_;
};

double blendScore(double p, double similaridade, double alpha);
double rescaleProb(double p, double pMax);
int toScore(double scoreExato);

}  // namespace match

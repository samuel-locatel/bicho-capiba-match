#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace match {

double auc(const std::vector<double>& s, const std::vector<int>& y);
double accuracy(const std::vector<double>& p, const std::vector<int>& y, double limiar = 0.5);
double logLoss(const std::vector<double>& p, const std::vector<int>& y);
double precisionAtK(const std::vector<double>& s, const std::vector<int>& y,
                    const std::vector<std::string>& ids, std::size_t k);
double spearman(const std::vector<double>& a, const std::vector<double>& b);
double kendallTauB(const std::vector<double>& a, const std::vector<double>& b);

}  // namespace match

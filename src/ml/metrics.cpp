#include "ml/metrics.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>

namespace match {

namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();

bool hasNaN(const std::vector<double>& v) {
    return std::any_of(v.begin(), v.end(), [](double x) { return std::isnan(x); });
}

std::vector<double> averageRanks(const std::vector<double>& v) {
    const std::size_t n = v.size();
    if (hasNaN(v)) return std::vector<double>(n, kNaN);
    std::vector<std::size_t> idx(n);
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::sort(idx.begin(), idx.end(), [&v](std::size_t a, std::size_t b) {
        if (v[a] != v[b]) return v[a] < v[b];
        return a < b;
    });
    std::vector<double> r(n, 0.0);
    std::size_t i = 0;
    while (i < n) {
        std::size_t j = i;
        while (j + 1 < n && v[idx[j + 1]] == v[idx[i]]) ++j;
        const double media = (static_cast<double>(i) + static_cast<double>(j)) / 2.0 + 1.0;
        for (std::size_t t = i; t <= j; ++t) r[idx[t]] = media;
        i = j + 1;
    }
    return r;
}

double pearson(const std::vector<double>& a, const std::vector<double>& b) {
    const std::size_t n = a.size();
    if (n < 2 || b.size() != n) return kNaN;
    const double ma = std::accumulate(a.begin(), a.end(), 0.0) / static_cast<double>(n);
    const double mb = std::accumulate(b.begin(), b.end(), 0.0) / static_cast<double>(n);
    double cov = 0.0, va = 0.0, vb = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        cov += (a[i] - ma) * (b[i] - mb);
        va += (a[i] - ma) * (a[i] - ma);
        vb += (b[i] - mb) * (b[i] - mb);
    }
    if (va <= 0.0 || vb <= 0.0) return kNaN;
    return cov / std::sqrt(va * vb);
}

}  // namespace

double auc(const std::vector<double>& s, const std::vector<int>& y) {
    if (s.size() != y.size() || hasNaN(s)) return kNaN;
    const std::vector<double> r = averageRanks(s);
    double somaPos = 0.0, nPos = 0.0, nNeg = 0.0;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (y[i] == 1) {
            somaPos += r[i];
            nPos += 1.0;
        } else {
            nNeg += 1.0;
        }
    }
    if (nPos == 0.0 || nNeg == 0.0) return kNaN;
    return (somaPos - nPos * (nPos + 1.0) / 2.0) / (nPos * nNeg);
}

double accuracy(const std::vector<double>& p, const std::vector<int>& y, double limiar) {
    if (p.empty() || p.size() != y.size()) return kNaN;
    std::size_t certos = 0;
    for (std::size_t i = 0; i < p.size(); ++i)
        if ((p[i] >= limiar ? 1 : 0) == y[i]) ++certos;
    return static_cast<double>(certos) / static_cast<double>(p.size());
}

double logLoss(const std::vector<double>& p, const std::vector<int>& y) {
    if (p.empty() || p.size() != y.size()) return kNaN;
    double soma = 0.0;
    for (std::size_t i = 0; i < p.size(); ++i) {
        const double q = std::min(1.0 - 1e-12, std::max(1e-12, p[i]));
        soma += y[i] == 1 ? -std::log(q) : -std::log(1.0 - q);
    }
    return soma / static_cast<double>(p.size());
}

double precisionAtK(const std::vector<double>& s, const std::vector<int>& y,
                    const std::vector<std::string>& ids, std::size_t k) {
    const std::size_t n = s.size();
    if (n == 0 || k == 0 || y.size() != n || ids.size() != n) return kNaN;
    if (hasNaN(s)) return kNaN;
    std::vector<std::size_t> idx(n);
    std::iota(idx.begin(), idx.end(), std::size_t{0});
    std::sort(idx.begin(), idx.end(), [&](std::size_t a, std::size_t b) {
        if (s[a] != s[b]) return s[a] > s[b];
        if (ids[a] != ids[b]) return ids[a] < ids[b];
        return a < b;
    });
    const std::size_t top = std::min(k, n);
    std::size_t pos = 0;
    for (std::size_t i = 0; i < top; ++i)
        if (y[idx[i]] == 1) ++pos;
    return static_cast<double>(pos) / static_cast<double>(top);
}

double spearman(const std::vector<double>& a, const std::vector<double>& b) {
    if (a.size() != b.size() || a.size() < 2) return kNaN;
    return pearson(averageRanks(a), averageRanks(b));
}

double kendallTauB(const std::vector<double>& a, const std::vector<double>& b) {
    const std::size_t n = a.size();
    if (b.size() != n || n < 2) return kNaN;
    double concord = 0.0, discord = 0.0, empA = 0.0, empB = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        for (std::size_t j = i + 1; j < n; ++j) {
            const double da = a[i] - a[j];
            const double db = b[i] - b[j];
            const bool tA = da == 0.0;
            const bool tB = db == 0.0;
            if (tA) empA += 1.0;
            if (tB) empB += 1.0;
            if (tA || tB) continue;
            if ((da > 0.0) == (db > 0.0)) concord += 1.0;
            else discord += 1.0;
        }
    }
    const double n0 = static_cast<double>(n) * static_cast<double>(n - 1) / 2.0;
    const double den = std::sqrt((n0 - empA) * (n0 - empB));
    if (!(den > 0.0)) return kNaN;
    return (concord - discord) / den;
}

}  // namespace match

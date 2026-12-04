#include <cmath>

#include "mini_test.hpp"
#include "ml/matcher.hpp"
#include "ml/metrics.hpp"

using namespace match;

TEST_CASE("metrics: auc") {
    CHECK_NEAR(auc({.1, .4, .35, .8}, {0, 0, 1, 1}), 0.75, 1e-12);
}

TEST_CASE("metrics: auc com empate") {
    CHECK_NEAR(auc({.1, .4, .4, .8}, {0, 0, 1, 1}), 0.875, 1e-12);
    CHECK(std::isnan(auc({.1, .2}, {1, 1})));
}

TEST_CASE("metrics: spearman e kendall tau-b sem empates") {
    CHECK_NEAR(spearman({1, 2, 3}, {1, 3, 2}), 0.5, 1e-6);
    CHECK_NEAR(kendallTauB({1, 2, 3}, {1, 3, 2}), 0.3333333, 1e-6);
}

TEST_CASE("metrics: spearman e kendall tau-b com empates") {
    CHECK_NEAR(spearman({1, 2, 2, 3}, {1, 2, 3, 3}), 0.8333333, 1e-6);
    CHECK_NEAR(kendallTauB({1, 2, 2, 3}, {1, 2, 3, 3}), 0.8, 1e-6);
    CHECK(std::isnan(spearman({1, 1, 1}, {1, 2, 3})));
    CHECK(std::isnan(kendallTauB({1, 1, 1}, {1, 2, 3})));
}

TEST_CASE("metrics: precisionAtK") {
    CHECK_NEAR(precisionAtK({.9, .8, .7, .6}, {1, 0, 1, 1}, {"a", "b", "c", "d"}, 2), 0.5, 1e-12);
    CHECK_NEAR(precisionAtK({.5, .5}, {0, 1}, {"b", "a"}, 1), 1.0, 1e-12);
}

TEST_CASE("metrics: accuracy e logLoss") {
    CHECK_NEAR(accuracy({.2, .7, .5}, {0, 1, 0}), 2.0 / 3.0, 1e-12);
    CHECK_NEAR(logLoss({.5, .5}, {0, 1}), std::log(2.0), 1e-12);
    CHECK(std::isfinite(logLoss({0.0, 1.0}, {1, 0})));
}

TEST_CASE("metrics: score final p = 0.8, S = 0.6, alpha = 0.7") {
    CHECK(toScore(blendScore(0.8, 0.6, 0.7)) == 74);
    CHECK(toScore(std::nan("")) == 0);
    CHECK(toScore(1.0) == 100);
}

TEST_CASE("metrics: NaN em scores devolve NaN (auc, precisionAtK, spearman)") {
    const double nan = std::nan("");
    CHECK(std::isnan(auc({.1, nan, .35, .8}, {0, 0, 1, 1})));
    CHECK(std::isnan(precisionAtK({.9, nan, .7, .6}, {1, 0, 1, 1}, {"a", "b", "c", "d"}, 2)));
    CHECK(std::isnan(spearman({1, nan, 3}, {1, 2, 3})));
}

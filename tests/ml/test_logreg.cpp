#include <cmath>

#include "mini_test.hpp"
#include "ml/logreg.hpp"
#include "ml/metrics.hpp"

using namespace match;

namespace {

Sample s1d(double x0, int y) {
    Sample s{};
    s.x = Vec{};
    s.x[0] = x0;
    s.y = y;
    return s;
}

std::vector<Sample> dados1d() { return {s1d(0.0, 0), s1d(1.0, 1)}; }

Sample s2d(double a, double b, int y) {
    Sample s{};
    s.x = Vec{};
    s.x[0] = a;
    s.x[1] = b;
    s.y = y;
    return s;
}

}  // namespace

TEST_CASE("logreg: loss inicial e gradiente") {
    LogisticRegression lr;
    const auto d = dados1d();
    CHECK_NEAR(lr.loss(d, false), 0.6931472, 1e-6);
    Vec g{};
    double gb = 1.0;
    lr.gradient(d, 0.0, &g, &gb);
    CHECK_NEAR(g[0], -0.25, 1e-6);
    CHECK_NEAR(gb, 0.0, 1e-12);
    for (std::size_t f = 1; f < kNumFeatures; ++f) CHECK_NEAR(g[f], 0.0, 1e-12);
}

TEST_CASE("logreg: 1 passo, lr = 1, lambda = 0") {
    LogisticRegression lr;
    const auto d = dados1d();
    lr.gradientStep(d, 1.0, 0.0);
    CHECK_NEAR(lr.theta[0], 0.25, 1e-6);
    CHECK_NEAR(lr.bias, 0.0, 1e-12);
    CHECK_NEAR(lr.loss(d, false), 0.6345433, 1e-6);
}

TEST_CASE("logreg: 2 passos, lr = 1, lambda = 0.1") {
    LogisticRegression lr;
    const auto d = dados1d();
    lr.gradientStep(d, 1.0, 0.1);
    CHECK_NEAR(lr.theta[0], 0.25, 1e-6);
    CHECK_NEAR(lr.loss(d, true, 0.1), 0.6376683, 1e-6);
    lr.gradientStep(d, 1.0, 0.1);
    CHECK_NEAR(lr.theta[0], 0.4439117, 1e-6);
    CHECK_NEAR(lr.bias, -0.0310883, 1e-6);
    CHECK_NEAR(lr.loss(d, true, 0.1), 0.6026592, 1e-6);
}

TEST_CASE("logreg: 5000 passos em laco (sem fit)") {
    LogisticRegression lr;
    const auto d = dados1d();
    for (int i = 0; i < 5000; ++i) lr.gradientStep(d, 0.5, 1e-3);
    Vec x1{};
    x1[0] = 1.0;
    CHECK(lr.theta[0] > 5.0);
    CHECK(lr.predictProba(x1) > 0.95);
    CHECK(lr.predictProba(Vec{}) < 0.05);
}

TEST_CASE("logreg: 2D separavel com fit (parada antecipada)") {
    const std::vector<Sample> d = {s2d(0, 0, 0),     s2d(.2, .1, 0), s2d(.1, .3, 0),
                                   s2d(1, 1, 1),     s2d(.9, .8, 1), s2d(.8, 1, 1)};
    LogisticRegression lr;
    const int epocas = lr.fit(d, d, TrainConfig{});
    CHECK(epocas > 0);
    std::vector<double> p;
    std::vector<int> y;
    for (const Sample& s : d) {
        p.push_back(lr.predictProba(s.x));
        y.push_back(s.y);
    }
    CHECK_NEAR(accuracy(p, y), 1.0, 1e-12);
    CHECK(lr.theta[0] > 0.0);
    CHECK(lr.theta[1] > 0.0);
    for (double v : p) CHECK(v > 0.0 && v < 1.0);
}

TEST_CASE("logreg: 2D separavel, 5000 gradientStep (lr 0.5, lambda 1e-3)") {
    const std::vector<Sample> d = {s2d(0, 0, 0),     s2d(.2, .1, 0), s2d(.1, .3, 0),
                                   s2d(1, 1, 1),     s2d(.9, .8, 1), s2d(.8, 1, 1)};
    LogisticRegression lr;
    for (int i = 0; i < 5000; ++i) lr.gradientStep(d, 0.5, 1e-3);
    std::vector<double> p;
    std::vector<int> y;
    for (const Sample& s : d) {
        p.push_back(lr.predictProba(s.x));
        y.push_back(s.y);
    }
    CHECK_NEAR(accuracy(p, y), 1.0, 1e-12);
    CHECK(lr.theta[0] > 0.0);
    CHECK(lr.theta[1] > 0.0);
    for (double v : p) CHECK(v >= 0.003 && v <= 0.995);
}

TEST_CASE("logreg: weightsFromTheta") {
    Vec t{};
    t[0] = -2.0;
    t[1] = 1.0;
    const Vec w = weightsFromTheta(t);
    CHECK_NEAR(w[0], 2.0, 1e-12);
    CHECK_NEAR(w[1], 0.05, 1e-12);
    for (std::size_t f = 2; f < kNumFeatures; ++f) CHECK_NEAR(w[f], 0.05, 1e-12);
}

TEST_CASE("logreg: sigmoid(+-800) finito") {
    const double a = sigmoid(800.0);
    const double b = sigmoid(-800.0);
    CHECK(std::isfinite(a) && !std::isnan(a));
    CHECK(std::isfinite(b) && !std::isnan(b));
    CHECK_NEAR(a, 1.0, 1e-12);
    CHECK_NEAR(b, 0.0, 1e-12);
    LogisticRegression lr;
    lr.bias = 800.0;
    const std::vector<Sample> d = {s1d(0.0, 0)};
    CHECK(std::isfinite(lr.loss(d, false)));
}

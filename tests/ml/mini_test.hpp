#pragma once

#include <cmath>
#include <cstdio>
#include <exception>
#include <functional>
#include <string>
#include <vector>

namespace mini_test {

struct Case {
    const char* nome;
    std::function<void()> fn;
};

inline std::vector<Case>& registry() {
    static std::vector<Case> r;
    return r;
}

inline int& failures() {
    static int f = 0;
    return f;
}

inline int& xfails() {
    static int x = 0;
    return x;
}

inline int& checks() {
    static int c = 0;
    return c;
}

struct Registrar {
    Registrar(const char* nome, std::function<void()> fn) { registry().push_back({nome, std::move(fn)}); }
};

inline void report(bool ok, const char* expr, const char* file, int line, const std::string& extra = {}) {
    ++checks();
    if (ok) return;
    ++failures();
    std::fprintf(stderr, "  FALHA %s:%d: %s %s\n", file, line, expr, extra.c_str());
}

inline void reportXfail(bool ok, const char* expr, const char* file, int line, const std::string& motivo) {
    ++checks();
    if (ok) {
        ++failures();
        std::fprintf(stderr, "  XPASS %s:%d: %s (era falha esperada: %s)\n", file, line, expr, motivo.c_str());
        return;
    }
    ++xfails();
    std::fprintf(stderr, "  XFAIL %s:%d: %s -- %s\n", file, line, expr, motivo.c_str());
}

inline std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.12g", v);
    return buf;
}

inline int runAll() {
    int casosFalhos = 0;
    for (const Case& c : registry()) {
        const int antes = failures();
        try {
            c.fn();
        } catch (const std::exception& e) {
            ++failures();
            std::fprintf(stderr, "  EXCECAO em %s: %s\n", c.nome, e.what());
        } catch (...) {
            ++failures();
            std::fprintf(stderr, "  EXCECAO desconhecida em %s\n", c.nome);
        }
        const bool ok = failures() == antes;
        if (!ok) ++casosFalhos;
        std::printf("[%s] %s\n", ok ? " OK " : "FAIL", c.nome);
    }
    std::printf("\n%zu casos, %d checks, %d casos falharam, %d checks falharam, %d XFAIL (falhas esperadas)\n",
                registry().size(), checks(), casosFalhos, failures(), xfails());
    return failures() == 0 ? 0 : 1;
}

}  // namespace mini_test

#define MT_CAT2(a, b) a##b
#define MT_CAT(a, b) MT_CAT2(a, b)

#define TEST_CASE(nome)                                                              \
    static void MT_CAT(mt_fn_, __LINE__)();                                          \
    static ::mini_test::Registrar MT_CAT(mt_reg_, __LINE__)(nome, &MT_CAT(mt_fn_, __LINE__)); \
    static void MT_CAT(mt_fn_, __LINE__)()

#define CHECK(cond) ::mini_test::report(static_cast<bool>(cond), #cond, __FILE__, __LINE__)

#define CHECK_NEAR(a, b, eps)                                                                   \
    do {                                                                                        \
        const double mt_a = static_cast<double>(a);                                             \
        const double mt_b = static_cast<double>(b);                                             \
        const bool mt_ok = std::fabs(mt_a - mt_b) <= (eps);                                     \
        ::mini_test::report(mt_ok, #a " ~= " #b, __FILE__, __LINE__,                            \
                            "(" + ::mini_test::num(mt_a) + " vs " + ::mini_test::num(mt_b) + ")"); \
    } while (0)

#define CHECK_XFAIL(cond, motivo) ::mini_test::reportXfail(static_cast<bool>(cond), #cond, __FILE__, __LINE__, (motivo))

#define CHECK_THROWS(expr, Exc)                                                   \
    do {                                                                          \
        bool mt_thrown = false;                                                   \
        try {                                                                     \
            (void)(expr);                                                         \
        } catch (const Exc&) {                                                    \
            mt_thrown = true;                                                     \
        } catch (...) {                                                           \
        }                                                                         \
        ::mini_test::report(mt_thrown, "throws " #Exc ": " #expr, __FILE__, __LINE__); \
    } while (0)

#pragma once

#include <atomic>
#include <cmath>
#include <iostream>
#include <map>
#include <mutex>
#include <sstream>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace bctest {

struct AbortTest {};

struct Case {
  const char* name;
  void (*fn)();
};

inline std::vector<Case>& registry() {
  static std::vector<Case> r;
  return r;
}

struct Registrar {
  Registrar(const char* name, void (*fn)()) { registry().push_back({name, fn}); }
};

inline std::atomic<int>& current_failures() {
  static std::atomic<int> n{0};
  return n;
}

inline std::mutex& out_mutex() {
  static std::mutex m;
  return m;
}

inline std::map<std::string, std::string>& options() {
  static std::map<std::string, std::string> o;
  return o;
}

inline std::string option(const std::string& key, const std::string& def = "") {
  auto it = options().find(key);
  return it == options().end() ? def : it->second;
}

template <class T, class = void>
struct Printable : std::false_type {};
template <class T>
struct Printable<T, std::void_t<decltype(std::declval<std::ostream&>() << std::declval<const T&>())>>
    : std::true_type {};

template <class T>
std::string show(const T& v) {
  if constexpr (Printable<T>::value) {
    std::ostringstream os;
    if constexpr (std::is_same_v<T, bool>) {
      os << (v ? "true" : "false");
    } else {
      os << v;
    }
    return os.str();
  } else {
    return "<não imprimível>";
  }
}

inline void fail(const char* file, int line, const std::string& msg) {
  current_failures()++;
  std::lock_guard<std::mutex> lk(out_mutex());
  std::cerr << "    " << file << ":" << line << ": " << msg << "\n";
}

}  // namespace bctest

#define BC_TEST_CAT2(a, b) a##b
#define BC_TEST_CAT(a, b) BC_TEST_CAT2(a, b)

#define TEST(name)                                                         \
  static void name();                                                      \
  static ::bctest::Registrar BC_TEST_CAT(bc_registrar_, name)(#name, &name); \
  static void name()

#define CHECK(expr)                                                  \
  do {                                                               \
    if (!(expr)) ::bctest::fail(__FILE__, __LINE__, "CHECK(" #expr ")"); \
  } while (0)

#define CHECK_EQ(a, b)                                                                        \
  do {                                                                                        \
    const auto bc_a_ = (a);                     \
    const auto bc_b_ = (b);                                                                  \
    if (!(bc_a_ == bc_b_)) {                                                                  \
      ::bctest::fail(__FILE__, __LINE__,                                                      \
                     "CHECK_EQ(" #a ", " #b "): " + ::bctest::show(bc_a_) + " != " + ::bctest::show(bc_b_)); \
    }                                                                                         \
  } while (0)

#define CHECK_NEAR(a, b, eps)                                                                  \
  do {                                                                                         \
    double bc_a_ = (a), bc_b_ = (b);                                                           \
    if (!(std::fabs(bc_a_ - bc_b_) <= (eps))) {                                                \
      ::bctest::fail(__FILE__, __LINE__,                                                       \
                     "CHECK_NEAR(" #a ", " #b "): " + ::bctest::show(bc_a_) + " vs " + ::bctest::show(bc_b_)); \
    }                                                                                          \
  } while (0)

#define REQUIRE(expr)                                                    \
  do {                                                                   \
    if (!(expr)) {                                                       \
      ::bctest::fail(__FILE__, __LINE__, "REQUIRE(" #expr ")");          \
      throw ::bctest::AbortTest{};                                       \
    }                                                                    \
  } while (0)

#define CHECK_THROWS_AS(expr, Type)                                                         \
  do {                                                                                      \
    bool bc_ok_ = false;                                                                    \
    try {                                                                                   \
      (void)(expr);                                                                         \
    } catch (const Type&) {                                                                 \
      bc_ok_ = true;                                                                        \
    } catch (...) {                                                                         \
      ::bctest::fail(__FILE__, __LINE__, "CHECK_THROWS_AS(" #expr ", " #Type "): outra exceção"); \
      bc_ok_ = true;                                                                        \
    }                                                                                       \
    if (!bc_ok_) ::bctest::fail(__FILE__, __LINE__, "CHECK_THROWS_AS(" #expr ", " #Type "): não lançou"); \
  } while (0)

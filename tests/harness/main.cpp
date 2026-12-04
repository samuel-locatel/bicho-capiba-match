#include <chrono>
#include <csignal>
#include <cstring>
#include <exception>

#include "Test.hpp"

int main(int argc, char** argv) {
  std::signal(SIGPIPE, SIG_IGN);
  std::string filter;
  for (int i = 1; i < argc; ++i) {
    std::string a = argv[i];
    if (a.rfind("--", 0) == 0) {
      auto eq = a.find('=');
      if (eq == std::string::npos) {
        bctest::options()[a.substr(2)] = "1";
      } else {
        bctest::options()[a.substr(2, eq - 2)] = a.substr(eq + 1);
      }
    } else if (filter.empty()) {
      filter = a;
    } else {
      std::cerr << "argumento extra ignorado: " << a << "\n";
    }
  }

  int ran = 0, failed = 0;
  for (const bctest::Case& c : bctest::registry()) {
    if (!filter.empty() && std::strstr(c.name, filter.c_str()) == nullptr) continue;
    ++ran;
    bctest::current_failures() = 0;
    auto t0 = std::chrono::steady_clock::now();
    bool aborted = false;
    try {
      c.fn();
    } catch (const bctest::AbortTest&) {
      aborted = true;
    } catch (const std::exception& e) {
      bctest::fail("?", 0, std::string("exceção não tratada: ") + e.what());
    } catch (...) {
      bctest::fail("?", 0, "exceção desconhecida");
    }
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    bool ok = bctest::current_failures() == 0 && !aborted;
    if (!ok) ++failed;
    std::lock_guard<std::mutex> lk(bctest::out_mutex());
    std::cout << (ok ? "[OK]     " : "[FALHOU] ") << c.name << " (" << static_cast<long>(ms) << " ms)"
              << std::endl;
  }
  std::cout << "\n" << ran << " testes, " << (ran - failed) << " ok, " << failed << " falharam" << std::endl;
  if (ran == 0) {
    std::cout << "nenhum teste rodou (filtro '" << filter << "')" << std::endl;
    return 1;
  }
  return failed == 0 ? 0 : 1;
}

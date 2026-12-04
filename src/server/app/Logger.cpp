#include "app/Logger.hpp"

#include <cstdio>
#include <ctime>

namespace bc::app {

Logger& Logger::instance() {
  static Logger l;
  return l;
}

std::string iso_utc_now() {
  std::time_t t = std::time(nullptr);
  std::tm tm{};
  gmtime_r(&t, &tm);
  char buf[32];
  std::strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%SZ", &tm);
  return buf;
}

void Logger::write(Level l, const std::string& msg) {
  if (!enabled(l)) return;
  static const char* names[] = {"DEBUG", "INFO", "WARN", "ERRO"};
  std::string line = iso_utc_now() + " [" + names[static_cast<int>(l)] + "] " + msg;
  write_raw(line);
}

void Logger::write_raw(const std::string& line) {
  std::lock_guard<std::mutex> lk(m_);
  std::fwrite(line.data(), 1, line.size(), stderr);
  std::fputc('\n', stderr);
  std::fflush(stderr);
}

}  // namespace bc::app

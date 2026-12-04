#pragma once

#include <atomic>
#include <mutex>
#include <string>

namespace bc::app {

enum class Level { Debug = 0, Info = 1, Warn = 2, Error = 3 };

class Logger {
 public:
  static Logger& instance();
  void set_level(Level l) { level_.store(static_cast<int>(l)); }
  bool enabled(Level l) const { return static_cast<int>(l) >= level_.load(); }
  void write(Level l, const std::string& msg);
  void write_raw(const std::string& line);

 private:
  std::mutex m_;
  std::atomic<int> level_{static_cast<int>(Level::Info)};
};

std::string iso_utc_now();

inline void log_debug(const std::string& m) { Logger::instance().write(Level::Debug, m); }
inline void log_info(const std::string& m) { Logger::instance().write(Level::Info, m); }
inline void log_warn(const std::string& m) { Logger::instance().write(Level::Warn, m); }
inline void log_error(const std::string& m) { Logger::instance().write(Level::Error, m); }

}  // namespace bc::app

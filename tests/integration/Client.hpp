// posix_spawn, não fork: o processo de teste é multithread e o TSan não gosta de fork.
// A stderr do servidor vai para um arquivo: um pipe não drenado encheria e travaria o Logger.
#pragma once

#include <arpa/inet.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/wait.h>
#include <unistd.h>

#include <atomic>
#include <cctype>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <chrono>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "Test.hpp"
#include "json/Json.hpp"

extern char** environ;

namespace it {

inline std::string tmp_dir() { return bctest::option("tmp", "/tmp"); }
inline std::string fixture(const std::string& name) { return bctest::option("fixtures", "tests/fixtures") + "/" + name; }

inline std::string read_file(const std::string& path) {
  std::ifstream in(path, std::ios::binary);
  std::ostringstream ss;
  ss << in.rdbuf();
  return ss.str();
}
inline void write_file(const std::string& path, const std::string& data) {
  std::string tmp = path + ".tmp";
  {
    std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
    out << data;
  }
  std::rename(tmp.c_str(), path.c_str());  // troca atômica: o servidor nunca lê um arquivo pela metade
}
inline std::string unique_path(const std::string& stem, const std::string& ext) {
  static std::atomic<int> n{0};
  return tmp_dir() + "/" + stem + "_" + std::to_string(::getpid()) + "_" + std::to_string(n++) + ext;
}

struct HttpReply {
  bool ok = false;
  bool got_bytes = false;
  int status = 0;
  std::map<std::string, std::string> headers;
  std::string body, raw;
  bool interim_continue = false;

  std::string header(const std::string& lower) const {
    auto i = headers.find(lower);
    return i == headers.end() ? "" : i->second;
  }
  bool has_header(const std::string& lower) const { return headers.count(lower) > 0; }
  bc::json::Value json() const { return bc::json::parse(body); }
};

// Porta local explícita fora da faixa efêmera, usada só quando o SO não tem porta efêmera livre
// (EADDRNOTAVAIL: outro processo da máquina esgotou a faixa 49152-65535). Gira por 20000-47999.
inline int connect_with_private_port(const sockaddr_in& dst) {
  static std::atomic<unsigned> next{static_cast<unsigned>(::getpid()) * 7919u};
  for (int attempt = 0; attempt < 200; ++attempt) {
    int fd = ::socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
#ifdef SO_NOSIGPIPE
    int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
    sockaddr_in src{};
    src.sin_family = AF_INET;
    src.sin_port = htons(static_cast<uint16_t>(20000 + (next++ % 28000)));
    ::inet_pton(AF_INET, "127.0.0.1", &src.sin_addr);
    if (::bind(fd, reinterpret_cast<const sockaddr*>(&src), sizeof src) == 0 &&
        ::connect(fd, reinterpret_cast<const sockaddr*>(&dst), sizeof dst) == 0) {
      return fd;
    }
    ::close(fd);
  }
  return -1;
}

inline int connect_to(int port) {
  int fd = ::socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) return -1;
#ifdef SO_NOSIGPIPE
  int one = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  sockaddr_in a{};
  a.sin_family = AF_INET;
  a.sin_port = htons(static_cast<uint16_t>(port));
  ::inet_pton(AF_INET, "127.0.0.1", &a.sin_addr);
  if (::connect(fd, reinterpret_cast<sockaddr*>(&a), sizeof a) < 0) {
    int e = errno;
    ::close(fd);
    if (e == EADDRNOTAVAIL) return connect_with_private_port(a);
    return -1;
  }
  return fd;
}

inline bool send_raw(int fd, const std::string& data) {
#ifdef MSG_NOSIGNAL
  int flags = MSG_NOSIGNAL;
#else
  int flags = 0;
#endif
  std::size_t sent = 0;
  while (sent < data.size()) {
    ssize_t r = ::send(fd, data.data() + sent, data.size() - sent, flags);
    if (r < 0 && errno == EINTR) continue;
    if (r <= 0) return false;
    sent += static_cast<std::size_t>(r);
  }
  return true;
}

inline HttpReply parse_reply(const std::string& raw_in) {
  HttpReply r;
  r.raw = raw_in;
  r.got_bytes = !raw_in.empty();
  std::string raw = raw_in;
  if (raw.rfind("HTTP/1.1 100 ", 0) == 0) {
    auto e = raw.find("\r\n\r\n");
    if (e == std::string::npos) return r;
    r.interim_continue = true;
    raw = raw.substr(e + 4);
  }
  auto he = raw.find("\r\n\r\n");
  if (he == std::string::npos || raw.rfind("HTTP/1.1 ", 0) != 0 || raw.size() < 12) return r;
  r.status = std::atoi(raw.substr(9, 3).c_str());
  std::string head = raw.substr(0, he);
  std::size_t pos = head.find("\r\n");
  while (pos != std::string::npos) {
    std::size_t next = head.find("\r\n", pos + 2);
    std::string line = head.substr(pos + 2, next == std::string::npos ? std::string::npos : next - pos - 2);
    auto c = line.find(':');
    if (c != std::string::npos) {
      std::string name = line.substr(0, c);
      for (auto& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
      std::string val = line.substr(c + 1);
      while (!val.empty() && val.front() == ' ') val.erase(0, 1);
      r.headers[name] = val;
    }
    pos = next;
  }
  r.body = raw.substr(he + 4);
  r.ok = r.status >= 100 && r.status <= 599 && r.has_header("content-length") &&
         std::to_string(r.body.size()) == r.header("content-length");
  return r;
}

inline HttpReply read_reply(int fd, int timeout_ms) {
  std::string raw;
  char buf[8192];
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  while (true) {
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
    if (left <= 0) break;
    pollfd p{fd, POLLIN, 0};
    int pr = ::poll(&p, 1, static_cast<int>(left));
    if (pr < 0 && errno == EINTR) continue;
    if (pr <= 0) break;
    ssize_t n = ::recv(fd, buf, sizeof buf, 0);
    if (n < 0 && errno == EINTR) continue;
    if (n <= 0) break;
    raw.append(buf, static_cast<std::size_t>(n));
  }
  return parse_reply(raw);
}

inline HttpReply roundtrip(int port, const std::string& request, int timeout_ms = 10000, bool half_close = false) {
  int fd = connect_to(port);
  if (fd < 0) return HttpReply{};
  send_raw(fd, request);
  if (half_close) ::shutdown(fd, SHUT_WR);
  HttpReply r = read_reply(fd, timeout_ms);
  ::close(fd);
  return r;
}

inline std::string get_req(const std::string& path, const std::string& extra = "") {
  return "GET " + path + " HTTP/1.1\r\nHost: localhost\r\n" + extra + "\r\n";
}
inline std::string post_req(const std::string& path, const std::string& body,
                            const std::string& content_type = "application/json", const std::string& extra = "") {
  return "POST " + path + " HTTP/1.1\r\nHost: localhost\r\nContent-Type: " + content_type +
         "\r\nContent-Length: " + std::to_string(body.size()) + "\r\n" + extra + "\r\n" + body;
}

class Server {
 public:
  static std::unique_ptr<Server> start(std::vector<std::string> args,
                                       std::vector<std::pair<std::string, std::string>> env = {}) {
    auto has = [&](const char* k) {
      for (const auto& a : args) {
        if (a == k || a.rfind(std::string(k) + "=", 0) == 0) return true;
      }
      return false;
    };
    if (!has("--port")) args.insert(args.end(), {"--port", "0"});
    if (!has("--model")) args.insert(args.end(), {"--model", bctest::option("model", "models/match_model.txt")});
    if (!has("--catalog")) args.insert(args.end(), {"--catalog", fixture("catalog_5.json")});
    std::unique_ptr<Server> s(new Server());
    if (!s->spawn(args, env)) return nullptr;
    s->port = s->read_port(30000);
    if (s->port <= 0) {
      s->kill_hard();
      return nullptr;
    }
    return s;
  }

  static int run_to_exit(std::vector<std::string> args, std::vector<std::pair<std::string, std::string>> env = {},
                         int timeout_ms = 15000) {
    Server s;
    if (!s.spawn(args, env)) return -1;
    return s.wait_exit(timeout_ms);
  }

  ~Server() { kill_hard(); }

  int stop(int sig = SIGINT, int timeout_ms = 15000) {
    if (pid_ <= 0) return exit_code_;
    ::kill(pid_, sig);
    return wait_exit(timeout_ms);
  }

  int wait_exit(int timeout_ms) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (pid_ > 0) {
      int st = 0;
      pid_t r = ::waitpid(pid_, &st, WNOHANG);
      if (r == pid_) {
        pid_ = -1;
        exit_code_ = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + WTERMSIG(st);
        break;
      }
      if (std::chrono::steady_clock::now() > deadline) {
        kill_hard();
        return -1;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    if (out_fd_ >= 0) {
      ::close(out_fd_);
      out_fd_ = -1;
    }
    return exit_code_;
  }

  std::string log() const { return read_file(log_path_); }

  bool sanitizer_clean() const {
    std::string l = log();
    for (const char* marker : {"ThreadSanitizer", "AddressSanitizer", "runtime error:", "LeakSanitizer"}) {
      auto p = l.find(marker);
      if (p != std::string::npos) {
        std::lock_guard<std::mutex> lk(bctest::out_mutex());
        std::cerr << "    relatório de sanitizer no servidor:\n" << l.substr(p > 200 ? p - 200 : 0, 4000) << "\n";
        return false;
      }
    }
    return true;
  }

  int port = 0;
  pid_t pid() const { return pid_; }

 private:
  Server() = default;

  bool spawn(const std::vector<std::string>& args, const std::vector<std::pair<std::string, std::string>>& env) {
    std::string bin = bctest::option("server");
    if (bin.empty()) {
      bctest::fail(__FILE__, __LINE__, "faltou --server=<caminho do match_server>");
      return false;
    }
    log_path_ = unique_path("server", ".log");
    int p[2];
    if (::pipe(p) < 0) return false;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addclose(&fa, p[0]);
    posix_spawn_file_actions_addclose(&fa, p[1]);
    posix_spawn_file_actions_addopen(&fa, 2, log_path_.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644);

    std::vector<std::string> argv_s{bin};
    argv_s.insert(argv_s.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (auto& a : argv_s) argv.push_back(const_cast<char*>(a.c_str()));
    argv.push_back(nullptr);

    std::vector<std::string> env_s;
    for (char** e = environ; *e; ++e) {
      if (std::strncmp(*e, "MATCH_", 6) != 0) env_s.emplace_back(*e);
    }
    for (const auto& kv : env) env_s.push_back(kv.first + "=" + kv.second);
    std::vector<char*> envp;
    for (auto& e : env_s) envp.push_back(const_cast<char*>(e.c_str()));
    envp.push_back(nullptr);

    int rc = posix_spawn(&pid_, bin.c_str(), &fa, nullptr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    ::close(p[1]);
    if (rc != 0) {
      ::close(p[0]);
      pid_ = -1;
      return false;
    }
    out_fd_ = p[0];
    return true;
  }

  int read_port(int timeout_ms) {
    std::string line;
    auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    while (line.find('\n') == std::string::npos) {
      auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
      if (left <= 0) return -1;
      pollfd pf{out_fd_, POLLIN, 0};
      int pr = ::poll(&pf, 1, static_cast<int>(left));
      if (pr < 0 && errno == EINTR) continue;
      if (pr <= 0) return -1;
      char c;
      ssize_t n = ::read(out_fd_, &c, 1);
      if (n <= 0) return -1;
      line += c;
    }
    auto colon = line.rfind(':');
    if (line.rfind("ouvindo em http://", 0) != 0 || colon == std::string::npos) return -1;
    return std::atoi(line.substr(colon + 1).c_str());
  }

  void kill_hard() {
    if (pid_ > 0) {
      ::kill(pid_, SIGKILL);
      int st;
      ::waitpid(pid_, &st, 0);
      pid_ = -1;
    }
    if (out_fd_ >= 0) {
      ::close(out_fd_);
      out_fd_ = -1;
    }
  }

  pid_t pid_ = -1;
  int out_fd_ = -1;
  int exit_code_ = -1;
  std::string log_path_;
};

inline void finish(Server& s) {
  int code = s.stop(SIGINT);
  if (code != 0) {
    bctest::fail(__FILE__, __LINE__, "servidor saiu com código " + std::to_string(code) + "; log:\n" + s.log());
  }
  if (!s.sanitizer_clean()) bctest::fail(__FILE__, __LINE__, "sanitizer reportou problema no servidor");
}

}  // namespace it

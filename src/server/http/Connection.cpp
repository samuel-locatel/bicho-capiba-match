#include "http/Connection.hpp"

#include <sys/socket.h>

#include <chrono>

#include "app/Logger.hpp"
#include "http/Parser.hpp"
#include "net/Socket.hpp"

namespace bc::http {

void graceful_close(int fd, int max_ms) {
  ::shutdown(fd, SHUT_WR);
  char sink[4096];
  auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(max_ms);
  std::size_t total = 0;
  while (total < (1u << 20)) {
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(until - std::chrono::steady_clock::now());
    if (left.count() <= 0) break;
    long n = net::recv_some(fd, sink, sizeof sink, static_cast<int>(left.count()));
    if (n <= 0) break;
    total += static_cast<std::size_t>(n);
  }
}

const std::string& canned_busy_response() {
  static const std::string resp = [] {
    std::string body =
        R"({"status":503,"result":null,"error":{"code":"SERVER_BUSY","message":"Servidor ocupado, tente novamente"}})";
    return "HTTP/1.1 503 Service Unavailable\r\nContent-Type: application/json; charset=utf-8\r\nContent-Length: " +
           std::to_string(body.size()) +
           "\r\nRetry-After: 1\r\nConnection: close\r\nServer: bicho-capiba-match/1.0\r\n\r\n" + body;
  }();
  return resp;
}

void handle_connection(net::Fd fd, const std::string& peer, const ConnectionContext& ctx) {
  auto t0 = std::chrono::steady_clock::now();
  ReadResult rr = read_request(fd.get(), ctx.limits);
  if (rr.kind == ReadResult::Kind::Closed) {
    app::log_debug(peer + " fechou antes de completar a requisição");
    return;
  }
  if (rr.kind == ReadResult::Kind::Error) {
    Response resp = error_response(rr.error_status, rr.error_code, rr.error_message);
    if (rr.headers_parsed) cors_decorate(rr.request.header("origin"), ctx.cors, resp);
    net::send_all(fd.get(), resp.serialize());
    double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::string method = rr.headers_parsed ? rr.request.method : "-";
    std::string target = rr.headers_parsed ? rr.request.target : "-";
    if (app::Logger::instance().enabled(app::Level::Info)) {
      app::Logger::instance().write_raw(access_line(peer, method, target, resp.status, ms, resp.body.size()) +
                                        " (" + rr.error_code + ")");
    }
    graceful_close(fd.get());
    return;
  }
  rr.request.peer = peer;
  Response resp = ctx.pipeline(rr.request);
  net::send_all(fd.get(), resp.serialize());
}

}  // namespace bc::http

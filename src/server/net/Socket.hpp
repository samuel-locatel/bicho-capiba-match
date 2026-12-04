#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "net/Fd.hpp"

namespace bc::net {

constexpr long kRecvTimeout = -1;
constexpr long kRecvError = -2;

class TcpListener {
 public:
  static TcpListener bind(const std::string& host, int port, int backlog = 128);

  Fd accept(std::string* peer, int recv_timeout_ms, int send_timeout_ms) const;

  int port() const;
  int fd() const { return fd_.get(); }
  void close() { fd_.reset(); }

 private:
  Fd fd_;
};

void set_socket_timeouts(int fd, int recv_timeout_ms, int send_timeout_ms);
void set_nosigpipe(int fd);

long recv_some(int fd, char* buf, std::size_t n, int timeout_ms);
bool send_all(int fd, std::string_view data);

std::string peer_name(int fd);

}  // namespace bc::net

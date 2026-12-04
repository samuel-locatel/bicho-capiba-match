#include "net/Socket.hpp"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>

#include <cerrno>
#include <system_error>

namespace bc::net {

namespace {

[[noreturn]] void throw_errno(const char* what) {
  throw std::system_error(errno, std::generic_category(), what);
}

timeval to_timeval(int ms) {
  timeval tv{};
  tv.tv_sec = ms / 1000;
  tv.tv_usec = static_cast<decltype(tv.tv_usec)>((ms % 1000) * 1000);
  return tv;
}

}  // namespace

TcpListener TcpListener::bind(const std::string& host, int port, int backlog) {
  sockaddr_in addr{};
  addr.sin_family = AF_INET;
  addr.sin_port = htons(static_cast<uint16_t>(port));
  if (::inet_pton(AF_INET, host.c_str(), &addr.sin_addr) != 1) {
    errno = EINVAL;
    throw_errno("inet_pton");
  }
  TcpListener l;
  l.fd_.reset(::socket(AF_INET, SOCK_STREAM, 0));
  if (!l.fd_) throw_errno("socket");
  int one = 1;
  if (::setsockopt(l.fd_.get(), SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) < 0) throw_errno("setsockopt");
  if (::bind(l.fd_.get(), reinterpret_cast<sockaddr*>(&addr), sizeof addr) < 0) throw_errno("bind");
  if (::listen(l.fd_.get(), backlog) < 0) throw_errno("listen");
  return l;
}

int TcpListener::port() const {
  sockaddr_in addr{};
  socklen_t len = sizeof addr;
  if (::getsockname(fd_.get(), reinterpret_cast<sockaddr*>(&addr), &len) < 0) throw_errno("getsockname");
  return ntohs(addr.sin_port);
}

void set_socket_timeouts(int fd, int recv_timeout_ms, int send_timeout_ms) {
  timeval rtv = to_timeval(recv_timeout_ms);
  timeval stv = to_timeval(send_timeout_ms);
  ::setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &rtv, sizeof rtv);
  ::setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &stv, sizeof stv);
}

void set_nosigpipe(int fd) {
#ifdef SO_NOSIGPIPE
  int one = 1;
  ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#else
  (void)fd;
#endif
}

std::string peer_name(int fd) {
  sockaddr_in addr{};
  socklen_t len = sizeof addr;
  if (::getpeername(fd, reinterpret_cast<sockaddr*>(&addr), &len) < 0 || addr.sin_family != AF_INET) {
    return "?";
  }
  char ip[INET_ADDRSTRLEN] = {0};
  ::inet_ntop(AF_INET, &addr.sin_addr, ip, sizeof ip);
  return std::string(ip) + ":" + std::to_string(ntohs(addr.sin_port));
}

Fd TcpListener::accept(std::string* peer, int recv_timeout_ms, int send_timeout_ms) const {
  while (true) {
    int c = ::accept(fd_.get(), nullptr, nullptr);
    if (c >= 0) {
      Fd conn(c);
      set_socket_timeouts(c, recv_timeout_ms, send_timeout_ms);
      set_nosigpipe(c);
      if (peer) *peer = peer_name(c);
      return conn;
    }
    if (errno == EINTR) continue;
    return Fd();
  }
}

long recv_some(int fd, char* buf, std::size_t n, int timeout_ms) {
  while (true) {
    pollfd p{fd, POLLIN, 0};
    int pr = ::poll(&p, 1, timeout_ms < 0 ? 0 : timeout_ms);
    if (pr < 0) {
      if (errno == EINTR) continue;
      return kRecvError;
    }
    if (pr == 0) return kRecvTimeout;
    ssize_t r = ::recv(fd, buf, n, 0);
    if (r >= 0) return static_cast<long>(r);
    if (errno == EINTR) continue;
    if (errno == EAGAIN || errno == EWOULDBLOCK) return kRecvTimeout;
    return kRecvError;
  }
}

bool send_all(int fd, std::string_view data) {
#ifdef MSG_NOSIGNAL
  constexpr int kFlags = MSG_NOSIGNAL;
#else
  constexpr int kFlags = 0;
#endif
  std::size_t sent = 0;
  while (sent < data.size()) {
    ssize_t r = ::send(fd, data.data() + sent, data.size() - sent, kFlags);
    if (r > 0) {
      sent += static_cast<std::size_t>(r);
      continue;
    }
    if (r < 0 && errno == EINTR) continue;
    return false;
  }
  return true;
}

}  // namespace bc::net

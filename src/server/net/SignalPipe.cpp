#include "net/SignalPipe.hpp"

#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <unistd.h>

#include <cerrno>
#include <system_error>

namespace bc::net {

namespace {

volatile sig_atomic_t g_write_fd = -1;

extern "C" void on_signal(int) {
  int saved = errno;
  if (g_write_fd >= 0) {
    ssize_t r = ::write(g_write_fd, "x", 1);
    (void)r;
  }
  errno = saved;
}

void set_flags(int fd) {
  int fl = ::fcntl(fd, F_GETFL);
  ::fcntl(fd, F_SETFL, fl | O_NONBLOCK);
  int fdfl = ::fcntl(fd, F_GETFD);
  ::fcntl(fd, F_SETFD, fdfl | FD_CLOEXEC);
}

}  // namespace

SignalPipe& SignalPipe::install() {
  static SignalPipe sp;
  if (sp.read_fd_ >= 0) return sp;
  int p[2];
  if (::pipe(p) < 0) throw std::system_error(errno, std::generic_category(), "pipe");
  set_flags(p[0]);
  set_flags(p[1]);
  sp.read_fd_ = p[0];
  g_write_fd = p[1];
  struct sigaction sa {};
  sa.sa_handler = on_signal;
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = 0;  // sem SA_RESTART: poll() volta com EINTR e o laço confere o pipe
  if (::sigaction(SIGINT, &sa, nullptr) < 0 || ::sigaction(SIGTERM, &sa, nullptr) < 0) {
    throw std::system_error(errno, std::generic_category(), "sigaction");
  }
  return sp;
}

void block_termination_signals(bool block) {
  sigset_t set;
  sigemptyset(&set);
  sigaddset(&set, SIGINT);
  sigaddset(&set, SIGTERM);
  ::pthread_sigmask(block ? SIG_BLOCK : SIG_UNBLOCK, &set, nullptr);
}

}  // namespace bc::net

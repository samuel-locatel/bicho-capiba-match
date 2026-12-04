#pragma once

namespace bc::net {

class SignalPipe {
 public:
  static SignalPipe& install();
  int read_fd() const { return read_fd_; }

 private:
  SignalPipe() = default;
  int read_fd_ = -1;
};

// Bloquear antes de criar os workers faz com que só a thread principal receba os sinais.
void block_termination_signals(bool block);

}  // namespace bc::net

#pragma once

#include <condition_variable>
#include <cstddef>
#include <deque>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

#include "net/Fd.hpp"

namespace bc::net {

class ThreadPool {
 public:
  ThreadPool(std::size_t threads, std::size_t queue_cap, std::function<void(Fd)> work);
  ~ThreadPool();
  ThreadPool(const ThreadPool&) = delete;
  ThreadPool& operator=(const ThreadPool&) = delete;

  bool try_submit(Fd&& fd);
  void shutdown();

 private:
  void worker_loop();

  std::function<void(Fd)> work_;
  std::size_t cap_;
  std::mutex m_;
  std::condition_variable cv_;
  std::deque<Fd> queue_;
  bool stopping_ = false;
  std::vector<std::thread> workers_;
};

}  // namespace bc::net

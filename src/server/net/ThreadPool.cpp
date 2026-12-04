#include "net/ThreadPool.hpp"

#include <exception>

#include "app/Logger.hpp"

namespace bc::net {

ThreadPool::ThreadPool(std::size_t threads, std::size_t queue_cap, std::function<void(Fd)> work)
    : work_(std::move(work)), cap_(queue_cap) {
  try {
    workers_.reserve(threads);
    for (std::size_t i = 0; i < threads; ++i) workers_.emplace_back([this] { worker_loop(); });
  } catch (...) {
    shutdown();  // junta as threads já criadas antes de propagar (o destrutor não roda se o ctor lança)
    throw;
  }
}

ThreadPool::~ThreadPool() { shutdown(); }

bool ThreadPool::try_submit(Fd&& fd) {
  {
    std::lock_guard<std::mutex> lk(m_);
    if (stopping_ || queue_.size() >= cap_) return false;
    queue_.push_back(std::move(fd));
  }
  cv_.notify_one();
  return true;
}

void ThreadPool::shutdown() {
  {
    std::lock_guard<std::mutex> lk(m_);
    stopping_ = true;
  }
  cv_.notify_all();
  for (auto& t : workers_) {
    if (t.joinable()) t.join();
  }
  workers_.clear();
}

void ThreadPool::worker_loop() {
  while (true) {
    Fd fd;
    {
      std::unique_lock<std::mutex> lk(m_);
      cv_.wait(lk, [this] { return stopping_ || !queue_.empty(); });
      if (queue_.empty()) return;
      fd = std::move(queue_.front());
      queue_.pop_front();
    }
    try {
      work_(std::move(fd));
    } catch (const std::exception& e) {
      app::log_error(std::string("exceção no worker: ") + e.what());
    } catch (...) {
      app::log_error("exceção desconhecida no worker");
    }
  }
}

}  // namespace bc::net

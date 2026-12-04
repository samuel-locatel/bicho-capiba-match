#pragma once

#include <cstddef>
#include <string>

#include "json/Json.hpp"

namespace bc::app {

class ErrorList {
 public:
  explicit ErrorList(std::size_t max = 50) : max_(max) {}
  void add(std::string campo, std::string problema) {
    if (count_ >= max_) {
      truncated_ = true;
      return;
    }
    ++count_;
    json::Value d = json::Value::object();
    d.set("campo", std::move(campo));
    d.set("problema", std::move(problema));
    items_.push(std::move(d));
  }
  bool empty() const { return count_ == 0; }
  bool full() const { return count_ >= max_; }
  std::size_t size() const { return count_; }
  bool truncated() const { return truncated_; }
  const json::Value& to_json() const { return items_; }
  json::Value extra() const {
    if (!truncated_) return nullptr;
    json::Value e = json::Value::object();
    e.set("truncated", true);
    return e;
  }

 private:
  std::size_t max_;
  std::size_t count_ = 0;
  bool truncated_ = false;
  json::Value items_ = json::Value::array();
};

}  // namespace bc::app

#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace bc::http {

struct Request {
  std::string method, target, path, version;
  std::map<std::string, std::string> query;
  std::map<std::string, std::string> headers;
  std::map<std::string, std::string> params;
  std::string body;
  std::string peer;

  std::optional<std::string> header(std::string_view lower_name) const {
    auto it = headers.find(std::string(lower_name));
    if (it == headers.end()) return std::nullopt;
    return it->second;
  }
};

struct Limits {
  std::size_t max_request_line = 8192, max_head = 16384, max_headers = 64, max_body = 65536;
  int recv_timeout_ms = 5000, total_timeout_ms = 10000;
};

}  // namespace bc::http

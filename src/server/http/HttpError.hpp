#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include "json/Json.hpp"

namespace bc::http {

struct HttpError : std::runtime_error {
  HttpError(int st, std::string c, const std::string& message, json::Value det = nullptr,
            json::Value ext = nullptr)
      : std::runtime_error(message), status(st), code(std::move(c)), details(std::move(det)),
        extra(std::move(ext)) {}

  HttpError& with_header(std::string name, std::string value) {
    headers.emplace_back(std::move(name), std::move(value));
    return *this;
  }

  int status;
  std::string code;
  json::Value details;
  json::Value extra;
  std::vector<std::pair<std::string, std::string>> headers;
};

}  // namespace bc::http

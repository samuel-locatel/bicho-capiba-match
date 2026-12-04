#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "http/HttpError.hpp"
#include "json/Json.hpp"

namespace bc::http {

class Response {
 public:
  static Response json(int status, const json::Value& body);
  static Response no_content(int status = 204);

  Response& header(std::string name, std::string value);
  std::optional<std::string> get_header(const std::string& name) const;
  std::string serialize() const;

  int status = 200;
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
};

json::Value ok_envelope(json::Value result);
json::Value error_envelope(int status, const std::string& code, const std::string& message,
                           const json::Value& details = nullptr, const json::Value& extra = nullptr);
Response error_response(int status, const std::string& code, const std::string& message,
                        const json::Value& details = nullptr, const json::Value& extra = nullptr);
Response error_response(const HttpError& e);
Response ok_response(json::Value result, int status = 200);

bool iequals(const std::string& a, const std::string& b);

}  // namespace bc::http

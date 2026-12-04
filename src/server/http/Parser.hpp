#pragma once

#include <cstddef>
#include <string>
#include <string_view>

#include "http/Request.hpp"

namespace bc::http {

struct HeadResult {
  Request request;
  int error_status = 0;
  std::string error_code, error_message;
  std::size_t content_length = 0;
  bool expect_continue = false;
  bool headers_parsed = false;
  bool ok() const { return error_status == 0; }
};

HeadResult parse_head(std::string_view head, const Limits& limits);

HeadResult head_overflow(std::string_view partial, const Limits& limits);

struct ReadResult {
  enum class Kind { Ok, Error, Closed } kind = Kind::Closed;
  Request request;
  int error_status = 0;
  std::string error_code, error_message;
  bool headers_parsed = false;
};

ReadResult read_request(int fd, const Limits& limits);

bool percent_decode(std::string_view in, bool plus_as_space, std::string* out);

}  // namespace bc::http

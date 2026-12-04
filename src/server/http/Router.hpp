#pragma once

#include <functional>
#include <string>
#include <vector>

#include "http/Request.hpp"
#include "http/Response.hpp"

namespace bc::http {

using Handler = std::function<Response(Request&)>;

class Router {
 public:
  void add(std::string method, const std::string& pattern, Handler handler);

  Response dispatch(Request& req) const;

  std::string allowed_methods(const std::string& path) const;

 private:
  struct Route {
    std::string method;
    std::vector<std::string> segments;
    std::size_t param_count = 0;
    Handler handler;
  };
  static std::vector<std::string> split(const std::string& path);
  static bool matches(const Route& r, const std::vector<std::string>& segs);

  std::vector<Route> routes_;
};

}  // namespace bc::http

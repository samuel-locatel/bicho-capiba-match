#include "http/Router.hpp"

#include "http/HttpError.hpp"

namespace bc::http {

std::vector<std::string> Router::split(const std::string& path) {
  std::vector<std::string> segs;
  std::size_t i = 0;
  if (!path.empty() && path[0] == '/') i = 1;
  if (i >= path.size()) return segs;
  while (true) {
    std::size_t slash = path.find('/', i);
    segs.push_back(path.substr(i, slash == std::string::npos ? std::string::npos : slash - i));
    if (slash == std::string::npos) break;
    i = slash + 1;
  }
  return segs;
}

bool Router::matches(const Route& r, const std::vector<std::string>& segs) {
  if (r.segments.size() != segs.size()) return false;
  for (std::size_t i = 0; i < segs.size(); ++i) {
    const std::string& p = r.segments[i];
    if (!p.empty() && p[0] == ':') {
      if (segs[i].empty()) return false;
    } else if (p != segs[i]) {
      return false;
    }
  }
  return true;
}

void Router::add(std::string method, const std::string& pattern, Handler handler) {
  Route r;
  r.method = std::move(method);
  r.segments = split(pattern);
  for (const auto& s : r.segments) {
    if (!s.empty() && s[0] == ':') ++r.param_count;
  }
  r.handler = std::move(handler);
  routes_.push_back(std::move(r));
}

std::string Router::allowed_methods(const std::string& path) const {
  auto segs = split(path);
  std::vector<std::string> methods;
  for (const Route& r : routes_) {
    if (!matches(r, segs)) continue;
    bool seen = false;
    for (const auto& m : methods) seen = seen || m == r.method;
    if (!seen) methods.push_back(r.method);
  }
  if (methods.empty()) return "";
  std::string out;
  for (const auto& m : methods) {
    out += m;
    out += ", ";
  }
  out += "OPTIONS";
  return out;
}

Response Router::dispatch(Request& req) const {
  auto segs = split(req.path);
  const Route* best = nullptr;
  bool path_matched = false;
  for (const Route& r : routes_) {
    if (!matches(r, segs)) continue;
    path_matched = true;
    if (r.method != req.method) continue;
    if (!best || r.param_count < best->param_count) best = &r;
  }
  if (!best) {
    if (!path_matched) throw HttpError(404, "NOT_FOUND", "Rota não encontrada");
    throw HttpError(405, "METHOD_NOT_ALLOWED", "Método não permitido")
        .with_header("Allow", allowed_methods(req.path));
  }
  req.params.clear();
  for (std::size_t i = 0; i < segs.size(); ++i) {
    const std::string& p = best->segments[i];
    if (!p.empty() && p[0] == ':') req.params[p.substr(1)] = segs[i];
  }
  return best->handler(req);
}

}  // namespace bc::http

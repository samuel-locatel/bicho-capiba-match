#include "http/Response.hpp"

#include <cctype>

#include "http/Status.hpp"

namespace bc::http {

bool iequals(const std::string& a, const std::string& b) {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

Response Response::json(int status, const json::Value& body) {
  Response r;
  r.status = status;
  r.body = json::dump(body);
  return r;
}

Response Response::no_content(int status) {
  Response r;
  r.status = status;
  return r;
}

Response& Response::header(std::string name, std::string value) {
  for (auto& h : headers) {
    if (iequals(h.first, name)) {
      h.second = std::move(value);
      return *this;
    }
  }
  headers.emplace_back(std::move(name), std::move(value));
  return *this;
}

std::optional<std::string> Response::get_header(const std::string& name) const {
  for (const auto& h : headers) {
    if (iequals(h.first, name)) return h.second;
  }
  return std::nullopt;
}

std::string Response::serialize() const {
  std::string out;
  out.reserve(256 + body.size());
  out += "HTTP/1.1 ";
  out += std::to_string(status);
  out += ' ';
  out += reason_phrase(status);
  out += "\r\n";
  bool has_ct = false;
  for (const auto& h : headers) {
    // Estes três são sempre gerados aqui; ignorar duplicatas vindas de handlers.
    if (iequals(h.first, "Content-Length") || iequals(h.first, "Connection") || iequals(h.first, "Server")) {
      continue;
    }
    if (iequals(h.first, "Content-Type")) has_ct = true;
    out += h.first;
    out += ": ";
    out += h.second;
    out += "\r\n";
  }
  if (!body.empty() && !has_ct) out += "Content-Type: application/json; charset=utf-8\r\n";
  out += "Content-Length: ";
  out += std::to_string(body.size());
  out += "\r\nConnection: close\r\nServer: bicho-capiba-match/1.0\r\n\r\n";
  out += body;
  return out;
}

json::Value ok_envelope(json::Value result) {
  json::Value env = json::Value::object();
  env.set("status", "OK");
  env.set("result", std::move(result));
  env.set("error", nullptr);
  return env;
}

json::Value error_envelope(int status, const std::string& code, const std::string& message,
                           const json::Value& details, const json::Value& extra) {
  json::Value err = json::Value::object();
  err.set("code", code);
  err.set("message", message);
  if (!details.is_null()) err.set("details", details);
  if (extra.is_object()) {
    for (const auto& m : extra.as_object()) err.set(m.key, m.value);
  }
  json::Value env = json::Value::object();
  env.set("status", status);
  env.set("result", nullptr);
  env.set("error", std::move(err));
  return env;
}

Response error_response(int status, const std::string& code, const std::string& message,
                        const json::Value& details, const json::Value& extra) {
  return Response::json(status, error_envelope(status, code, message, details, extra));
}

Response error_response(const HttpError& e) {
  Response r = error_response(e.status, e.code, e.what(), e.details, e.extra);
  for (const auto& h : e.headers) r.header(h.first, h.second);
  return r;
}

Response ok_response(json::Value result, int status) {
  return Response::json(status, ok_envelope(std::move(result)));
}

}  // namespace bc::http

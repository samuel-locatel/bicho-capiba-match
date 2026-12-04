#include <string>

#include "Test.hpp"
#include "http/HttpError.hpp"
#include "http/Middleware.hpp"
#include "http/Router.hpp"

using namespace bc::http;

namespace {

Router make_router() {
  Router r;
  r.add("GET", "/health", [](Request&) { return Response::json(200, "health"); });
  r.add("GET", "/pets", [](Request&) { return Response::json(200, "list"); });
  r.add("GET", "/pets/:id", [](Request& q) { return Response::json(200, "pet:" + q.params["id"]); });
  r.add("GET", "/a/:x", [](Request&) { return Response::json(200, "param"); });
  r.add("GET", "/a/b", [](Request&) { return Response::json(200, "literal"); });
  r.add("POST", "/match", [](Request&) { return Response::json(200, "match"); });
  return r;
}

Request req(const std::string& method, const std::string& path) {
  Request q;
  q.method = method;
  q.path = path;
  q.target = path;
  return q;
}

int dispatch_status(const Router& r, Request q, std::string* allow = nullptr) {
  try {
    return r.dispatch(q).status;
  } catch (const HttpError& e) {
    if (allow) {
      for (const auto& h : e.headers) {
        if (h.first == "Allow") *allow = h.second;
      }
    }
    return e.status;
  }
}

}  // namespace

TEST(router_params) {
  Router r = make_router();
  Request q = req("GET", "/pets/abc");
  Response resp = r.dispatch(q);
  CHECK_EQ(resp.body, std::string("\"pet:abc\""));
  CHECK_EQ(q.params["id"], std::string("abc"));
}

TEST(router_literal_wins) {
  Router r = make_router();
  Request q = req("GET", "/a/b");
  CHECK_EQ(r.dispatch(q).body, std::string("\"literal\""));
  Request q2 = req("GET", "/a/c");
  CHECK_EQ(r.dispatch(q2).body, std::string("\"param\""));
}

TEST(router_405_with_allow) {
  Router r = make_router();
  std::string allow;
  CHECK_EQ(dispatch_status(r, req("POST", "/health"), &allow), 405);
  CHECK_EQ(allow, std::string("GET, OPTIONS"));
  CHECK_EQ(r.allowed_methods("/match"), std::string("POST, OPTIONS"));
  CHECK_EQ(r.allowed_methods("/nada"), std::string(""));
}

TEST(router_404) {
  Router r = make_router();
  CHECK_EQ(dispatch_status(r, req("GET", "/nada")), 404);
  CHECK_EQ(dispatch_status(r, req("GET", "/pets/a/b")), 404);
  CHECK_EQ(dispatch_status(r, req("GET", "/")), 404);
}

TEST(response_serialize) {
  Response r = Response::json(200, bc::json::Value::object().set("a", 1));
  r.header("X-Test", "1").header("x-test", "2");
  std::string s = r.serialize();
  CHECK(s.rfind("HTTP/1.1 200 OK\r\n", 0) == 0);
  CHECK(s.find("X-Test: 2\r\n") != std::string::npos);
  CHECK(s.find("x-test") == std::string::npos);
  CHECK(s.find("Content-Type: application/json; charset=utf-8\r\n") != std::string::npos);
  CHECK(s.find("Content-Length: 7\r\n") != std::string::npos);
  CHECK(s.find("Connection: close\r\n") != std::string::npos);
  CHECK(s.find("Server: bicho-capiba-match/1.0\r\n") != std::string::npos);
  CHECK(s.size() >= 11 && s.substr(s.size() - 11) == "\r\n\r\n{\"a\":1}");
  std::string nc = Response::no_content().serialize();
  CHECK(nc.rfind("HTTP/1.1 204 No Content\r\n", 0) == 0);
  CHECK(nc.find("Content-Type") == std::string::npos);
  CHECK(nc.find("Content-Length: 0\r\n") != std::string::npos);
}

TEST(error_envelope_shape) {
  Response r = error_response(HttpError(422, "VALIDATION_ERROR", "Perfil inválido",
                                        bc::json::Value::array().push("x")));
  CHECK_EQ(r.status, 422);
  CHECK_EQ(r.body, std::string(R"({"status":422,"result":null,"error":{"code":"VALIDATION_ERROR",)"
                               R"("message":"Perfil inválido","details":["x"]}})"));
  CHECK_EQ(ok_response(1).body, std::string(R"({"status":"OK","result":1,"error":null})"));
}

TEST(middleware_errors_and_order) {
  Router r = make_router();
  std::string trace;
  Middleware outer = [&](Request& q, const Handler& next) {
    trace += "o";
    Response resp = next(q);
    trace += "O";
    return resp;
  };
  Middleware inner = [&](Request& q, const Handler& next) {
    trace += "i";
    return next(q);
  };
  Handler h = compose({outer, errors_middleware(), inner},
                      [&r](Request& q) { return r.dispatch(q); });
  Request q = req("GET", "/nada");
  Response resp = h(q);
  CHECK_EQ(resp.status, 404);
  CHECK_EQ(trace, std::string("oiO"));

  Handler boom = compose({errors_middleware()}, [](Request&) -> Response { throw std::runtime_error("x"); });
  Request q2 = req("GET", "/");
  CHECK_EQ(boom(q2).status, 500);
  Handler pe = compose({errors_middleware()}, [](Request&) -> Response {
    bc::json::parse("{\n x");
    return Response::no_content();
  });
  Response pr = pe(q2);
  CHECK_EQ(pr.status, 400);
  CHECK(pr.body.find("\"code\":\"INVALID_JSON\"") != std::string::npos);
  CHECK(pr.body.find("\"linha\":2") != std::string::npos);
  CHECK(pr.body.find("\"coluna\":2") != std::string::npos);
}

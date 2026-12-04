#include <cmath>
#include <set>
#include <string>

#include "Client.hpp"

using namespace it;
using bc::json::Value;

namespace {

const char* kMatchBody =
    R"({"sonho":{"especies":["Cachorro"],"portes":["Medio","Grande"],"idadeMin":1,"idadeMax":5,"castrado":"Quero"},"limite":3})";

void check_pet_shape(const Value& pet) {
  for (const char* k : {"id", "nome", "especie", "raca", "cor", "sexo", "porte", "idadeAnos", "castrado",
                        "sociavelAnimal", "sociavelPessoa", "necessidadesEspeciais", "statusAnimal", "images",
                        "vacinas", "ong"}) {
    if (!pet.find(k)) bctest::fail(__FILE__, __LINE__, std::string("pet sem a chave ") + k);
  }
}

void check_match_invariants(const HttpReply& r, std::size_t limite, const std::set<std::string>& allowed_campos) {
  REQUIRE(r.ok);
  REQUIRE(r.status == 200);
  Value j = r.json();
  CHECK_EQ(j.find("status")->as_string(), std::string("OK"));
  const Value& res = *j.find("result");
  CHECK_EQ(res.find("avaliados")->as_number(), 5.0);
  CHECK(res.find("modeloTreinado")->is_bool());
  const auto& rs = res.find("resultados")->as_array();
  CHECK(rs.size() <= limite);
  double prev = 2.0;
  for (const Value& item : rs) {
    double score = item.find("score")->as_number();
    CHECK(score == std::floor(score) && score >= 0 && score <= 100);
    double se = item.find("scoreExato")->as_number();
    CHECK(se <= prev + 1e-12);
    prev = se;
    const Value& pet = *item.find("pet");
    check_pet_shape(pet);
    CHECK(pet.find("statusAnimal")->as_string() != "Pendente");
    CHECK(pet.find("id")->as_string() != "p2");
    for (const Value& d : item.find("detalhes")->as_array()) {
      std::string campo = d.find("campo")->as_string();
      if (!allowed_campos.count(campo)) bctest::fail(__FILE__, __LINE__, "detalhe inesperado: " + campo);
      double dp = d.find("distanciaParcial")->as_number();
      CHECK(dp >= 0 && dp <= 1);
      CHECK(d.find("peso")->is_number());
      CHECK(d.find("contribuicao")->is_number());
    }
  }
}

}  // namespace

TEST(it_health_and_pets) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  HttpReply h = roundtrip(s->port, get_req("/health"));
  REQUIRE(h.ok);
  CHECK_EQ(h.status, 200);
  Value j = h.json();
  CHECK_EQ(j.find("status")->as_string(), std::string("OK"));
  CHECK(j.find("error")->is_null());
  CHECK_EQ(j.find("result")->find("pets")->as_number(), 5.0);
  CHECK(j.find("result")->find("ok")->as_bool());
  CHECK(j.find("result")->find("modeloTreinado")->as_bool());
  CHECK_EQ(h.header("connection"), std::string("close"));
  CHECK_EQ(h.header("content-type"), std::string("application/json; charset=utf-8"));

  HttpReply all = roundtrip(s->port, get_req("/pets"));
  REQUIRE(all.status == 200);
  CHECK_EQ(all.json().find("result")->find("total")->as_number(), 5.0);
  CHECK_EQ(all.json().find("result")->find("pets")->as_array().size(), 5u);

  HttpReply gato = roundtrip(s->port, get_req("/pets?especie=gato"));
  REQUIRE(gato.status == 200);
  CHECK_EQ(gato.json().find("result")->find("total")->as_number(), 1.0);
  CHECK_EQ(gato.json().find("result")->find("pets")->as_array()[0].find("nome")->as_string(), std::string("Luna"));

  HttpReply page = roundtrip(s->port, get_req("/pets?limite=2&offset=4"));
  REQUIRE(page.status == 200);
  CHECK_EQ(page.json().find("result")->find("pets")->as_array().size(), 1u);
  CHECK_EQ(page.json().find("result")->find("total")->as_number(), 5.0);

  HttpReply bad = roundtrip(s->port, get_req("/pets?limite=0"));
  CHECK_EQ(bad.status, 422);
  CHECK_EQ(bad.json().find("error")->find("code")->as_string(), std::string("VALIDATION_ERROR"));
  CHECK_EQ(roundtrip(s->port, get_req("/pets?limite=abc")).status, 422);
  CHECK_EQ(roundtrip(s->port, get_req("/pets?offset=-1")).status, 422);

  HttpReply one = roundtrip(s->port, get_req("/pets/p1"));
  REQUIRE(one.status == 200);
  CHECK_EQ(one.json().find("result")->find("nome")->as_string(), std::string("Rex"));
  HttpReply nf = roundtrip(s->port, get_req("/pets/nao-existe"));
  CHECK_EQ(nf.status, 404);
  CHECK_EQ(nf.json().find("error")->find("code")->as_string(), std::string("PET_NOT_FOUND"));

  HttpReply notfound = roundtrip(s->port, get_req("/nada"));
  CHECK_EQ(notfound.status, 404);
  CHECK_EQ(notfound.json().find("error")->find("code")->as_string(), std::string("NOT_FOUND"));
  HttpReply m405 = roundtrip(s->port, post_req("/health", "{}"));
  CHECK_EQ(m405.status, 405);
  CHECK_EQ(m405.header("allow"), std::string("GET, OPTIONS"));

  HttpReply http10 = roundtrip(s->port, "GET /health HTTP/1.0\r\n\r\n");
  CHECK_EQ(http10.status, 200);

  HttpReply model = roundtrip(s->port, get_req("/model"));
  REQUIRE(model.status == 200);
  CHECK_EQ(model.json().find("result")->find("features")->as_array().size(), 15u);
  finish(*s);
}

TEST(it_match_valid) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  HttpReply r = roundtrip(s->port, post_req("/match", kMatchBody));
  check_match_invariants(r, 3, {"especie", "porte", "idade", "castrado"});

  HttpReply all = roundtrip(s->port, post_req("/match", R"({"sonho":{}})"));
  check_match_invariants(all, 10, {});
  CHECK_EQ(all.json().find("result")->find("resultados")->as_array().size(), 4u);

  HttpReply ctx = roundtrip(
      s->port,
      post_req("/match", R"({"sonho":{"raioKm":5,"querVacinado":true,"aceitaNecessidadesEspeciais":false},
        "contexto":{"possuiCriancas":true,"possuiAnimais":true,"areaExterna":false,"experienciaComAnimais":false,
        "tipoResidencia":"apartamento","tempoDisponivel":"poucas-horas","lat":-8.05,"lon":-34.9},"limite":10})"));
  check_match_invariants(ctx, 10,
                         {"distancia", "vacinas", "necessidadesEspeciais", "criancas", "outrosAnimais", "espaco",
                          "tempo", "experiencia"});

  HttpReply dragao = roundtrip(s->port, post_req("/match", R"({"sonho":{"especies":["Dragao"],"especieObrigatoria":true}})"));
  CHECK_EQ(dragao.status, 422);
  CHECK(dragao.body.find("permitidas: cachorro, coelho, equino, gato, roedor") != std::string::npos);
  HttpReply dragao_ok = roundtrip(s->port, post_req("/match", R"({"sonho":{"especies":["Dragao"]}})"));
  CHECK_EQ(dragao_ok.status, 200);
  HttpReply gato = roundtrip(s->port, post_req("/match", R"({"sonho":{"especies":["gato"],"especieObrigatoria":true}})"));
  REQUIRE(gato.status == 200);
  CHECK(gato.json().find("result")->find("resultados")->as_array().empty());
  finish(*s);
}

TEST(it_match_errors) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  HttpReply plain = roundtrip(s->port, post_req("/match", kMatchBody, "text/plain"));
  CHECK_EQ(plain.status, 415);
  CHECK_EQ(roundtrip(s->port, post_req("/match", kMatchBody, "Application/JSON; charset=utf-8")).status, 200);

  HttpReply broken = roundtrip(s->port, post_req("/match", "{\n  \"sonho\": }"));
  REQUIRE(broken.status == 400);
  Value err = *broken.json().find("error");
  CHECK_EQ(err.find("code")->as_string(), std::string("INVALID_JSON"));
  CHECK_EQ(err.find("linha")->as_number(), 2.0);
  CHECK_EQ(err.find("coluna")->as_number(), 12.0);

  auto t0 = std::chrono::steady_clock::now();
  HttpReply big = roundtrip(s->port,
                           "POST /match HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\n"
                           "Origin: http://localhost:3000\r\nContent-Length: 100000\r\n\r\n",
                           5000);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  CHECK_EQ(big.status, 413);
  CHECK(ms < 2000);
  CHECK_EQ(big.header("access-control-allow-origin"), std::string("http://localhost:3000"));

  HttpReply v = roundtrip(s->port, post_req("/match", R"({"sonho":{"portes":["x"],"idadeMin":-1,"castrado":"sim"}})",
                                           "application/json", "Origin: http://localhost:3000\r\n"));
  REQUIRE(v.status == 422);
  CHECK_EQ(v.json().find("error")->find("details")->as_array().size(), 3u);
  CHECK_EQ(v.header("access-control-allow-origin"), std::string("http://localhost:3000"));
  CHECK_EQ(v.header("vary"), std::string("Origin"));

  CHECK_EQ(roundtrip(s->port, post_req("/match", "{}")).status, 422);
  CHECK_EQ(roundtrip(s->port, "POST /match HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n").status, 501);

  std::string padded = std::string(R"({"sonho":{}, "limite": 2)") + std::string(2000, ' ') + "}";
  int fd = connect_to(s->port);
  REQUIRE(fd >= 0);
  send_raw(fd, "POST /match HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nExpect: 100-continue\r\n"
               "Content-Length: " + std::to_string(padded.size()) + "\r\n\r\n");
  char buf[64];
  pollfd p{fd, POLLIN, 0};
  REQUIRE(::poll(&p, 1, 3000) == 1);
  ssize_t n = ::recv(fd, buf, sizeof buf, 0);
  CHECK(n > 0 && std::string(buf, static_cast<std::size_t>(n)).rfind("HTTP/1.1 100 Continue\r\n\r\n", 0) == 0);
  send_raw(fd, padded);
  HttpReply cont = read_reply(fd, 5000);
  ::close(fd);
  CHECK_EQ(cont.status, 200);
  finish(*s);
}

TEST(it_cors) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  std::string pre = "OPTIONS /match HTTP/1.1\r\nHost: x\r\nOrigin: http://localhost:3000\r\n"
                    "Access-Control-Request-Method: POST\r\nAccess-Control-Request-Headers: content-type\r\n\r\n";
  HttpReply ok = roundtrip(s->port, pre);
  CHECK_EQ(ok.status, 204);
  CHECK_EQ(ok.header("access-control-allow-origin"), std::string("http://localhost:3000"));
  CHECK_EQ(ok.header("access-control-allow-methods"), std::string("POST, OPTIONS"));
  CHECK_EQ(ok.header("access-control-allow-headers"), std::string("Content-Type, X-Admin-Token"));
  CHECK_EQ(ok.header("access-control-max-age"), std::string("600"));
  CHECK(!ok.has_header("access-control-allow-credentials"));
  CHECK(ok.body.empty());

  std::string evil = "OPTIONS /match HTTP/1.1\r\nHost: x\r\nOrigin: http://evil.com\r\n"
                     "Access-Control-Request-Method: POST\r\n\r\n";
  HttpReply forbidden = roundtrip(s->port, evil);
  CHECK_EQ(forbidden.status, 403);
  CHECK_EQ(forbidden.json().find("error")->find("code")->as_string(), std::string("FORBIDDEN_ORIGIN"));
  CHECK_EQ(roundtrip(s->port, "OPTIONS /nada HTTP/1.1\r\nHost: x\r\n\r\n").status, 404);

  HttpReply normal = roundtrip(s->port, get_req("/health", "Origin: http://evil.com\r\n"));
  CHECK_EQ(normal.status, 200);
  CHECK(!normal.has_header("access-control-allow-origin"));
  CHECK_EQ(normal.header("vary"), std::string("Origin"));
  finish(*s);
}

TEST(it_reload) {
  std::string cat = unique_path("catalog_reload", ".json");
  write_file(cat, read_file(fixture("catalog_5.json")));
  auto s = Server::start({"--catalog", cat});
  REQUIRE(s != nullptr);
  write_file(cat, read_file(fixture("catalog_6.json")));
  HttpReply r = roundtrip(s->port, post_req("/catalog/reload", ""));
  REQUIRE(r.status == 200);
  CHECK_EQ(r.json().find("result")->find("pets")->as_number(), 6.0);
  CHECK_EQ(r.json().find("result")->find("ignorados")->as_number(), 0.0);
  CHECK_EQ(roundtrip(s->port, get_req("/pets")).json().find("result")->find("total")->as_number(), 6.0);

  write_file(cat, read_file(fixture("catalog_invalid.json")));
  HttpReply inv = roundtrip(s->port, post_req("/catalog/reload", ""));
  REQUIRE(inv.status == 422);
  CHECK_EQ(inv.json().find("error")->find("code")->as_string(), std::string("CATALOG_INVALID"));
  CHECK_EQ(inv.json().find("error")->find("details")->as_array().size(), 2u);
  CHECK_EQ(roundtrip(s->port, get_req("/pets")).json().find("result")->find("total")->as_number(), 6.0);

  write_file(cat, "{ corrompido");
  HttpReply corrupt = roundtrip(s->port, post_req("/catalog/reload", ""));
  CHECK_EQ(corrupt.status, 422);
  CHECK(corrupt.json().find("error")->find("linha") != nullptr);
  CHECK_EQ(roundtrip(s->port, get_req("/pets")).json().find("result")->find("total")->as_number(), 6.0);

  std::remove(cat.c_str());
  HttpReply gone = roundtrip(s->port, post_req("/catalog/reload", ""));
  CHECK_EQ(gone.status, 500);
  CHECK_EQ(gone.json().find("error")->find("code")->as_string(), std::string("CATALOG_IO"));

  write_file(cat, read_file(fixture("catalog_with_adotado.json")));
  HttpReply adot = roundtrip(s->port, post_req("/catalog/reload", ""));
  REQUIRE(adot.status == 200);
  CHECK_EQ(adot.json().find("result")->find("ignorados")->as_number(), 1.0);
  finish(*s);
  std::remove(cat.c_str());
}

TEST(it_admin_token) {
  auto s = Server::start({}, {{"MATCH_ADMIN_TOKEN", "segredo123"}});
  REQUIRE(s != nullptr);
  HttpReply none = roundtrip(s->port, post_req("/catalog/reload", ""));
  CHECK_EQ(none.status, 401);
  CHECK_EQ(none.json().find("error")->find("code")->as_string(), std::string("UNAUTHORIZED"));
  CHECK_EQ(roundtrip(s->port, post_req("/catalog/reload", "", "application/json", "X-Admin-Token: errado99\r\n")).status, 401);
  CHECK_EQ(roundtrip(s->port, post_req("/catalog/reload", "", "application/json", "X-Admin-Token: segredo1234\r\n")).status, 401);
  CHECK_EQ(roundtrip(s->port, post_req("/catalog/reload", "", "application/json", "X-Admin-Token: segredo123\r\n")).status, 200);
  CHECK(s->log().find("segredo123") == std::string::npos);
  finish(*s);
}

TEST(it_client_closes_early) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  for (int i = 0; i < 20; ++i) {
    int fd = connect_to(s->port);
    REQUIRE(fd >= 0);
    send_raw(fd, post_req("/match", kMatchBody));
    ::close(fd);
    int fd2 = connect_to(s->port);
    send_raw(fd2, "GET /pets HTTP/1.1\r\nHo");
    ::close(fd2);
  }
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK_EQ(roundtrip(s->port, get_req("/health")).status, 200);
  finish(*s);
}

TEST(it_sigint_with_half_request) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  int fd = connect_to(s->port);
  REQUIRE(fd >= 0);
  send_raw(fd, "GET /health HTTP/1.1\r\nHo");
  std::this_thread::sleep_for(std::chrono::milliseconds(150));
  ::kill(s->pid(), SIGINT);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  auto t0 = std::chrono::steady_clock::now();
  send_raw(fd, "st: x\r\n\r\n");
  HttpReply r = read_reply(fd, 5000);
  ::close(fd);
  CHECK_EQ(r.status, 200);
  int code = s->wait_exit(5000);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  CHECK_EQ(code, 0);
  CHECK(ms < 2000);
  CHECK(s->log().find("encerrado") != std::string::npos);
  CHECK(s->sanitizer_clean());
}

TEST(it_startup_exit_codes) {
  CHECK_EQ(Server::run_to_exit({"--port", "70000"}), 2);
  CHECK_EQ(Server::run_to_exit({"--threads", "0", "--host", "localhost"}), 2);
  CHECK_EQ(Server::run_to_exit({"--port", "0", "--catalog", "/nao/existe.json"}), 1);
  CHECK_EQ(Server::run_to_exit({"--port", "0", "--catalog", fixture("catalog_invalid.json")}), 1);
  std::string bad_model = unique_path("bad_model", ".txt");
  write_file(bad_model, "isto nao e um modelo\n");
  CHECK_EQ(Server::run_to_exit({"--port", "0", "--catalog", fixture("catalog_5.json"), "--model", bad_model}), 1);
  std::remove(bad_model.c_str());
  CHECK_EQ(Server::run_to_exit({"--help"}), 0);
}

TEST(it_model_missing_uses_default_matcher) {
  auto s = Server::start({"--model", tmp_dir() + "/nao_existe_model.txt"});
  REQUIRE(s != nullptr);
  CHECK(s->log().find("não encontrado") != std::string::npos);
  HttpReply h = roundtrip(s->port, get_req("/health"));
  REQUIRE(h.status == 200);
  CHECK(!h.json().find("result")->find("modeloTreinado")->as_bool());
  HttpReply m = roundtrip(s->port, post_req("/match", kMatchBody));
  check_match_invariants(m, 3, {"especie", "porte", "idade", "castrado"});
  CHECK_EQ(m.json().find("result")->find("resultados")->as_array()[0].find("probRL")->as_number(), -1.0);
  finish(*s);
}

TEST(it_bare_lf_is_400_fast) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  auto t0 = std::chrono::steady_clock::now();
  HttpReply r = roundtrip(s->port, "GET /health HTTP/1.1\nHost: x\n\n", 8000);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  REQUIRE(r.ok);
  CHECK_EQ(r.status, 400);
  CHECK_EQ(r.json().find("error")->find("code")->as_string(), std::string("BAD_REQUEST"));
  CHECK(ms < 1000);
  std::cout << "    LF solto -> 400 em " << ms << " ms" << std::endl;
  finish(*s);
}

TEST(it_match_body_caps_and_truncated) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  std::string big = R"({"sonho":{)";
  for (int i = 0; i < 300; ++i) big += std::string(i ? "," : "") + "\"k" + std::to_string(i) + "\":1";
  big += "}}";
  HttpReply capped = roundtrip(s->port, post_req("/match", big));
  CHECK_EQ(capped.status, 400);
  CHECK_EQ(capped.json().find("error")->find("code")->as_string(), std::string("INVALID_JSON"));
  std::string many = R"({"sonho":{)";
  for (int i = 0; i < 60; ++i) many += std::string(i ? "," : "") + "\"x" + std::to_string(i) + "\":1";
  many += "}}";
  HttpReply trunc = roundtrip(s->port, post_req("/match", many));
  REQUIRE(trunc.status == 422);
  CHECK_EQ(trunc.json().find("error")->find("details")->as_array().size(), 50u);
  CHECK(trunc.json().find("error")->find("truncated")->as_bool());
  finish(*s);
}

TEST(it_catalog_empty_503) {
  auto s = Server::start({"--catalog", fixture("catalog_all_adotado.json")});
  REQUIRE(s != nullptr);
  CHECK_EQ(roundtrip(s->port, get_req("/health")).json().find("result")->find("pets")->as_number(), 0.0);
  HttpReply r = roundtrip(s->port, post_req("/match", R"({"sonho":{}})"));
  CHECK_EQ(r.status, 503);
  CHECK_EQ(r.json().find("error")->find("code")->as_string(), std::string("CATALOG_EMPTY"));
  finish(*s);
}

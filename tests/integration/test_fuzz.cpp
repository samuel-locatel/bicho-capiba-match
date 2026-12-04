#include <random>
#include <string>
#include <vector>

#include "Client.hpp"

using namespace it;

namespace {

const std::string kValid =
    post_req("/match", R"({"sonho":{"especies":["Cachorro"],"portes":["Medio"],"idadeMin":1,"idadeMax":5},"limite":3})");

}  // namespace

TEST(fuzz_handwritten_bad_requests) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  std::vector<std::pair<std::string, int>> cases = {
      {"GET /health HTTP/1.1\r\n\r\n", 400},
      {"GET /health HTTP/2.0\r\nHost: x\r\n\r\n", 505},
      {"GET /health HTTX/1.1\r\nHost: x\r\n\r\n", 400},
      {"GET /health\r\nHost: x\r\n\r\n", 400},
      {"GET  /health HTTP/1.1\r\nHost: x\r\n\r\n", 400},
      {"get /health HTTP/1.1\r\nHost: x\r\n\r\n", 400},
      {"GET /health HTTP/1.1\r\nHost x\r\n\r\n", 400},
      {"GET /health HTTP/1.1\r\nHost : x\r\n\r\n", 400},
      {"GET /health HTTP/1.1\r\nHost: x\r\n folded\r\n\r\n", 400},
      {std::string("GET /health HTTP/1.1\r\nHost: x\0\r\n\r\n", sizeof("GET /health HTTP/1.1\r\nHost: x\0\r\n\r\n") - 1), 400},
      {"GET /health HTTP/1.1\nHost: x\r\n\r\n", 400},
      {"GET /health HTTP/1.1\nHost: x\n\n", 400},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: abc\r\n\r\n", 400},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: -1\r\n\r\n", 400},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\nContent-Length: 2\r\n\r\nab", 400},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: 70000\r\n\r\n", 413},
      {"POST /match HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n", 501},
      {"GET http://x/a HTTP/1.1\r\nHost: x\r\n\r\n", 400},
      {"OPTIONS * HTTP/1.1\r\nHost: x\r\n\r\n", 400},
      {"GET /a#b HTTP/1.1\r\nHost: x\r\n\r\n", 400},
      {"GET /pets?x=%zz HTTP/1.1\r\nHost: x\r\n\r\n", 400},
      {"GET /health HTTP/1.1\r\nHost: a\r\nHost: b\r\n\r\n", 400},
      {"POST /match HTTP/1.1\r\nHost: x\r\nExpect: banana\r\n\r\n", 417},
      {"GET /" + std::string(9000, 'a') + " HTTP/1.1\r\nHost: x\r\n\r\n", 414},
      {"GET / HTTP/1.1\r\nHost: x\r\nX: " + std::string(17000, 'a') + "\r\n\r\n", 431},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nContent-Length: 5\r\n\r\n{\"a\":", 400},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Type: application/json\r\nContent-Length: 2\r\n\r\n[]", 422},
      {"POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\n\r\n{}", 415},
      {"DELETE /pets HTTP/1.1\r\nHost: x\r\n\r\n", 405},
      {"GET /nada/de/nada HTTP/1.1\r\nHost: x\r\n\r\n", 404},
      {"\x16\x03\x01\x02\x05\x01\x07\x01\xfc\x03\x03\r\n\r\n", 400},
  };
  std::string many = "GET / HTTP/1.1\r\nHost: x";
  for (int i = 0; i < 70; ++i) many += "\r\nX" + std::to_string(i) + ": v";
  cases.push_back({many + "\r\n\r\n", 431});
  CHECK(cases.size() >= 30u);
  for (const auto& c : cases) {
    HttpReply r = roundtrip(s->port, c.first, 5000, true);
    if (!r.ok || r.status != c.second) {
      bctest::fail(__FILE__, __LINE__,
                   "esperava " + std::to_string(c.second) + ", veio " + std::to_string(r.status) + " para: " +
                       c.first.substr(0, 60));
    }
  }
  CHECK_EQ(roundtrip(s->port, get_req("/health")).status, 200);
  finish(*s);
}

TEST(fuzz_mutated_match_requests) {
  auto s = Server::start({});
  REQUIRE(s != nullptr);
  std::mt19937 rng{42};
  int responded = 0, closed = 0, malformed = 0;
  for (int i = 0; i < 2000; ++i) {
    std::string m = kValid;
    int ops = 1 + static_cast<int>(rng() % 4);
    for (int k = 0; k < ops && !m.empty(); ++k) {
      std::size_t pos = rng() % m.size();
      switch (rng() % 4) {
        case 0: m[pos] = static_cast<char>(m[pos] ^ (1u << (rng() % 8))); break;
        case 1: m.insert(pos, 1, static_cast<char>(rng() % 256)); break;
        case 2: m.erase(pos, 1 + rng() % 4); break;
        default: m.resize(pos); break;
      }
    }
    HttpReply r = roundtrip(s->port, m, 12000, true);
    if (!r.got_bytes) {
      ++closed;
    } else if (r.ok) {
      ++responded;
    } else {
      ++malformed;
      bctest::fail(__FILE__, __LINE__, "resposta malformada na iteração " + std::to_string(i));
    }
  }
  std::cout << "    fuzz: " << responded << " respostas, " << closed << " fechadas sem resposta, " << malformed
            << " malformadas" << std::endl;
  CHECK_EQ(malformed, 0);
  CHECK(responded >= 500);
  CHECK_EQ(roundtrip(s->port, get_req("/health")).status, 200);
  finish(*s);
}

TEST(fuzz_json_parse_in_process) {
  std::mt19937 rng{42};
  const std::string seed =
      R"({"sonho":{"especies":["Cão","😀"],"portes":["Medio"],"idadeMin":1.5e1,"x":[null,true,false,-0.0]}})";
  int ok = 0, err = 0;
  for (int i = 0; i < 10000; ++i) {
    std::string m = seed;
    int ops = 1 + static_cast<int>(rng() % 6);
    for (int k = 0; k < ops && !m.empty(); ++k) {
      std::size_t pos = rng() % m.size();
      switch (rng() % 4) {
        case 0: m[pos] = static_cast<char>(rng() % 256); break;
        case 1: m.insert(pos, 1, "{}[],:\"\\0123456789.eE+-tfn"[rng() % 26]); break;
        case 2: m.erase(pos, 1 + rng() % 3); break;
        default: m.resize(pos); break;
      }
    }
    try {
      bc::json::Value v = bc::json::parse(m);
      bc::json::Value back = bc::json::parse(bc::json::dump(v));
      if (!(v == back)) bctest::fail(__FILE__, __LINE__, "round-trip falhou: " + m);
      ++ok;
    } catch (const bc::json::ParseError&) {
      ++err;
    }
  }
  CHECK_EQ(ok + err, 10000);
}

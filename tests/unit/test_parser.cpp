#include <sys/socket.h>
#include <unistd.h>

#include <chrono>
#include <string>
#include <thread>

#include "Test.hpp"
#include "http/Parser.hpp"
#include "net/Fd.hpp"
#include "net/Socket.hpp"

using namespace bc::http;

namespace {

HeadResult ph(const std::string& head) { return parse_head(head, Limits{}); }

int status_of(const std::string& head) { return ph(head).error_status; }

}  // namespace

TEST(parser_basic_get) {
  HeadResult r = ph("GET /health HTTP/1.1\r\nHost: x");
  REQUIRE(r.ok());
  CHECK_EQ(r.request.method, std::string("GET"));
  CHECK_EQ(r.request.path, std::string("/health"));
  CHECK_EQ(r.request.version, std::string("HTTP/1.1"));
  CHECK_EQ(*r.request.header("host"), std::string("x"));
}

TEST(parser_query) {
  HeadResult r = ph("GET /pets?especie=Gato&limite=5&q=a%20b+c HTTP/1.1\r\nHost: x");
  REQUIRE(r.ok());
  CHECK_EQ(r.request.path, std::string("/pets"));
  CHECK_EQ(r.request.query["especie"], std::string("Gato"));
  CHECK_EQ(r.request.query["limite"], std::string("5"));
  CHECK_EQ(r.request.query["q"], std::string("a b c"));
  CHECK_EQ(status_of("GET /pets?x=%zz HTTP/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("GET /pets?x=%2 HTTP/1.1\r\nHost: x"), 400);
}

TEST(parser_headers_case_and_trim) {
  HeadResult r = ph("POST /match HTTP/1.1\r\nHost:   localhost  \r\nContent-Length: 2\r\nX-A: 1\r\nx-a: 2");
  REQUIRE(r.ok());
  CHECK_EQ(*r.request.header("host"), std::string("localhost"));
  CHECK_EQ(r.content_length, 2u);
  CHECK_EQ(*r.request.header("x-a"), std::string("1, 2"));
  HeadResult r2 = ph("POST /match HTTP/1.1\r\nHost: x\r\ncontent-length: 2");
  REQUIRE(r2.ok());
  CHECK_EQ(r2.content_length, 2u);
}

TEST(parser_host_rules) {
  CHECK_EQ(status_of("GET / HTTP/1.1\r\nX: y"), 400);
  CHECK(ph("GET / HTTP/1.0").ok());
  CHECK_EQ(status_of("GET / HTTP/1.1\r\nHost: a\r\nHost: b"), 400);
}

TEST(parser_versions) {
  CHECK_EQ(status_of("GET / HTTP/2.0\r\nHost: x"), 505);
  CHECK_EQ(status_of("GET / HTTX/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("GET / http/1.1\r\nHost: x"), 400);
}

TEST(parser_request_line) {
  CHECK_EQ(status_of("GET /health\r\nHost: x"), 400);
  CHECK_EQ(status_of("GET  /health HTTP/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("get /health HTTP/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("GET /health HTTP/1.1 extra\r\nHost: x"), 400);
  CHECK_EQ(status_of(""), 400);
  CHECK_EQ(status_of("ABCDEFGHIJKLMNOPQ / HTTP/1.1\r\nHost: x"), 400);
}

TEST(parser_bad_headers) {
  CHECK_EQ(status_of("GET / HTTP/1.1\r\nHost x"), 400);
  CHECK_EQ(status_of("GET / HTTP/1.1\r\nHost : x"), 400);
  CHECK_EQ(status_of("GET / HTTP/1.1\r\nHost: x\r\n  folded"), 400);
  CHECK_EQ(status_of(std::string("GET / HTTP/1.1\r\nHost: x\0y", 26)), 400);
  CHECK_EQ(status_of("GET / HTTP/1.1\nHost: x"), 400);
  CHECK_EQ(status_of("GET / HTTP/1.1\r\nHost: x\ry"), 400);
  CHECK_EQ(status_of("GET / HTTP/1.1\r\n: x\r\nHost: x"), 400);
}

TEST(parser_content_length) {
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: abc"), 400);
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: -1"), 400);
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 1\r\nContent-Length: 2"), 400);
  CHECK(ph("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 2\r\nContent-Length: 2").ok());
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 70000"), 413);
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 99999999999999999999999"), 413);
  CHECK(ph("POST / HTTP/1.1\r\nHost: x").ok());
  HeadResult lz = ph("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 000000000000000000000005");
  REQUIRE(lz.ok());
  CHECK_EQ(lz.content_length, 5u);
  CHECK(ph("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 0000000000000000000000").ok());
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 00000000000000000000070000"), 413);
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 0000000000000000000065537"), 413);
  CHECK(ph("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 0000000000000000000065536").ok());
  HeadResult te = ph("POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked");
  CHECK_EQ(te.error_status, 501);
  CHECK(te.headers_parsed);
}

TEST(parser_expect) {
  HeadResult r = ph("POST / HTTP/1.1\r\nHost: x\r\nContent-Length: 3\r\nExpect: 100-continue");
  REQUIRE(r.ok());
  CHECK(r.expect_continue);
  CHECK_EQ(status_of("POST / HTTP/1.1\r\nHost: x\r\nExpect: banana"), 417);
}

TEST(parser_limits) {
  std::string h = "GET / HTTP/1.1\r\nHost: x";
  for (int i = 0; i < 64; ++i) h += "\r\nX" + std::to_string(i) + ": v";
  CHECK_EQ(status_of(h), 431);
  std::string big = "GET / HTTP/1.1\r\nHost: x\r\nX: " + std::string(17 * 1024, 'a');
  CHECK_EQ(status_of(big), 431);
  std::string longline = "GET /" + std::string(9 * 1024, 'a') + " HTTP/1.1\r\nHost: x";
  CHECK_EQ(status_of(longline), 414);
  std::string h64 = "GET / HTTP/1.1\r\nHost: x";
  for (int i = 0; i < 63; ++i) h64 += "\r\nX" + std::to_string(i) + ": v";
  CHECK(ph(h64).ok());
}

TEST(parser_targets) {
  CHECK_EQ(status_of("GET http://x/a HTTP/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("OPTIONS * HTTP/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("GET /a#b HTTP/1.1\r\nHost: x"), 400);
  CHECK_EQ(status_of("GET /a\x7F HTTP/1.1\r\nHost: x"), 400);
  HeadResult r = ph("GET /pets/ HTTP/1.1\r\nHost: x");
  REQUIRE(r.ok());
  CHECK_EQ(r.request.path, std::string("/pets"));
  HeadResult root = ph("GET / HTTP/1.1\r\nHost: x");
  REQUIRE(root.ok());
  CHECK_EQ(root.request.path, std::string("/"));
  HeadResult enc = ph("GET /pets/a%20b HTTP/1.1\r\nHost: x");
  REQUIRE(enc.ok());
  CHECK_EQ(enc.request.path, std::string("/pets/a%20b"));
}

namespace {

struct Pair {
  bc::net::Fd a, b;
  Pair() {
    int sv[2];
    if (::socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0) {
      a.reset(sv[0]);
      b.reset(sv[1]);
    }
  }
};

}  // namespace

TEST(read_request_byte_by_byte) {
  Pair p;
  REQUIRE(p.a && p.b);
  std::string req = "POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: 11\r\n\r\n{\"sonho\":1}";
  std::thread w([&] {
    for (char c : req) {
      ::send(p.b.get(), &c, 1, 0);
    }
  });
  ReadResult r = read_request(p.a.get(), Limits{});
  w.join();
  REQUIRE(r.kind == ReadResult::Kind::Ok);
  CHECK_EQ(r.request.path, std::string("/match"));
  CHECK_EQ(r.request.body, std::string("{\"sonho\":1}"));
}

TEST(read_request_body_in_pieces) {
  Pair p;
  REQUIRE(p.a && p.b);
  std::thread w([&] {
    bc::net::send_all(p.b.get(), "POST /match HTTP/1.1\r\nHost: x\r\nContent-Length: 9\r\n\r\nabc");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    bc::net::send_all(p.b.get(), "def");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    bc::net::send_all(p.b.get(), "ghiEXTRA");
  });
  ReadResult r = read_request(p.a.get(), Limits{});
  w.join();
  REQUIRE(r.kind == ReadResult::Kind::Ok);
  CHECK_EQ(r.request.body, std::string("abcdefghi"));
}

TEST(read_request_timeout) {
  Pair p;
  REQUIRE(p.a && p.b);
  bc::net::send_all(p.b.get(), "GET /health HTTP/1.1\r\nHo");
  Limits l;
  l.total_timeout_ms = 200;
  auto t0 = std::chrono::steady_clock::now();
  ReadResult r = read_request(p.a.get(), l);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  CHECK(r.kind == ReadResult::Kind::Error);
  CHECK_EQ(r.error_status, 408);
  CHECK(ms >= 150 && ms < 2000);
}

TEST(read_request_client_closed) {
  Pair p;
  REQUIRE(p.a && p.b);
  bc::net::send_all(p.b.get(), "GET /health HTTP/1.1\r\nHo");
  p.b.reset();
  ReadResult r = read_request(p.a.get(), Limits{});
  CHECK(r.kind == ReadResult::Kind::Closed);
}

TEST(read_request_expect_continue) {
  Pair p;
  REQUIRE(p.a && p.b);
  std::string got;
  std::thread w([&] {
    bc::net::send_all(p.b.get(), "POST /match HTTP/1.1\r\nHost: x\r\nExpect: 100-continue\r\nContent-Length: 4\r\n\r\n");
    char buf[64];
    long n = bc::net::recv_some(p.b.get(), buf, sizeof buf, 2000);
    if (n > 0) got.assign(buf, static_cast<std::size_t>(n));
    bc::net::send_all(p.b.get(), "abcd");
  });
  ReadResult r = read_request(p.a.get(), Limits{});
  w.join();
  CHECK_EQ(got, std::string("HTTP/1.1 100 Continue\r\n\r\n"));
  REQUIRE(r.kind == ReadResult::Kind::Ok);
  CHECK_EQ(r.request.body, std::string("abcd"));
}

TEST(read_request_bare_lf_fails_fast) {
  for (const char* raw : {"GET /health HTTP/1.1\nHost: x\n\n", "GET /health HTTP/1.1\r\nHost: x\rY: z\r\n\r\n"}) {
    Pair p;
    REQUIRE(p.a && p.b);
    bc::net::send_all(p.b.get(), raw);
    auto t0 = std::chrono::steady_clock::now();
    ReadResult r = read_request(p.a.get(), Limits{});
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    CHECK(r.kind == ReadResult::Kind::Error);
    CHECK_EQ(r.error_status, 400);
    CHECK(ms < 200);
  }
  Pair p;
  std::thread w([&] {
    bc::net::send_all(p.b.get(), "GET /health HTTP/1.1\r");
    std::this_thread::sleep_for(std::chrono::milliseconds(20));
    bc::net::send_all(p.b.get(), "\nHost: x\r\n\r\n");
  });
  ReadResult ok = read_request(p.a.get(), Limits{});
  w.join();
  CHECK(ok.kind == ReadResult::Kind::Ok);
  Pair q;
  bc::net::send_all(q.b.get(), "POST /m HTTP/1.1\r\nHost: x\r\nContent-Length: 4\r\n\r\n{\n}\n");
  ReadResult body = read_request(q.a.get(), Limits{});
  REQUIRE(body.kind == ReadResult::Kind::Ok);
  CHECK_EQ(body.request.body, std::string("{\n}\n"));
}

TEST(read_request_header_overflow) {
  Pair p;
  REQUIRE(p.a && p.b);
  std::thread w([&] {
    std::string s = "GET / HTTP/1.1\r\nHost: x\r\nX: " + std::string(20000, 'a');
    bc::net::send_all(p.b.get(), s);
  });
  ReadResult r = read_request(p.a.get(), Limits{});
  p.a.reset();
  w.join();
  CHECK_EQ(r.error_status, 431);

  Pair p2;
  std::thread w2([&] { bc::net::send_all(p2.b.get(), "GET /" + std::string(10000, 'a')); });
  ReadResult r2 = read_request(p2.a.get(), Limits{});
  p2.a.reset();
  w2.join();
  CHECK_EQ(r2.error_status, 414);
}

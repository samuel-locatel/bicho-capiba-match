#include <atomic>
#include <string>
#include <thread>
#include <vector>

#include "Client.hpp"

using namespace it;

TEST(load_match_with_concurrent_reload) {
  std::string cat = unique_path("catalog_load", ".json");
  write_file(cat, read_file(fixture("catalog_5.json")));
  auto s = Server::start({"--catalog", cat, "--threads", "8", "--queue", "64"});
  REQUIRE(s != nullptr);
  const std::string body = post_req(
      "/match", R"({"sonho":{"especies":["Cachorro","Gato"],"portes":["Medio"],"idadeMin":1,"idadeMax":6},"limite":5})");

  std::atomic<int> ok{0}, bad{0}, reload_ok{0}, reload_busy{0}, reload_bad{0};
  std::atomic<bool> done{false};
  std::thread reloader([&] {
    while (!done.load()) {
      HttpReply r = roundtrip(s->port, post_req("/catalog/reload", ""), 10000);
      if (r.status == 200) ++reload_ok;
      else if (r.status == 409) ++reload_busy;
      else ++reload_bad;
      std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
  });
  std::vector<std::thread> clients;
  for (int t = 0; t < 32; ++t) {
    clients.emplace_back([&] {
      for (int i = 0; i < 50; ++i) {
        HttpReply r = roundtrip(s->port, body, 15000);
        if (r.ok && r.status == 200) ++ok;
        else ++bad;
      }
    });
  }
  for (auto& c : clients) c.join();
  done = true;
  reloader.join();
  std::cout << "    carga: " << ok.load() << " ok, " << bad.load() << " falhas; reload " << reload_ok.load()
            << " ok, " << reload_busy.load() << " 409, " << reload_bad.load() << " outros" << std::endl;
  CHECK_EQ(ok.load(), 32 * 50);
  CHECK_EQ(bad.load(), 0);
  CHECK(reload_ok.load() > 0);
  CHECK_EQ(reload_bad.load(), 0);
  finish(*s);
  std::remove(cat.c_str());
}

TEST(load_queue_full_gets_503_fast) {
  auto s = Server::start({"--threads", "1", "--queue", "1"});
  REQUIRE(s != nullptr);
  int c1 = connect_to(s->port);
  REQUIRE(c1 >= 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  int c2 = connect_to(s->port);
  REQUIRE(c2 >= 0);
  std::this_thread::sleep_for(std::chrono::milliseconds(200));
  auto t0 = std::chrono::steady_clock::now();
  int c3 = connect_to(s->port);
  REQUIRE(c3 >= 0);
  HttpReply r = read_reply(c3, 2000);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  ::close(c3);
  CHECK_EQ(r.status, 503);
  CHECK(r.ok);
  CHECK(r.body.find("SERVER_BUSY") != std::string::npos);
  CHECK(ms < 100);
  std::cout << "    503 em " << ms << " ms" << std::endl;
  ::close(c1);
  ::close(c2);
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  CHECK_EQ(roundtrip(s->port, get_req("/health")).status, 200);
  finish(*s);
}

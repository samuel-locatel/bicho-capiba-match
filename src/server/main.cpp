#include <poll.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "app/Catalog.hpp"
#include "app/Config.hpp"
#include "app/Handlers.hpp"
#include "app/Logger.hpp"
#include "http/Connection.hpp"
#include "http/HttpError.hpp"
#include "http/Middleware.hpp"
#include "http/Router.hpp"
#include "ml/matcher.hpp"
#include "net/SignalPipe.hpp"
#include "net/Socket.hpp"
#include "net/ThreadPool.hpp"

using namespace bc;

int main(int argc, char** argv) {
  std::vector<std::string> args(argv + 1, argv + argc);
  app::ConfigResult cr = app::parse_config(
      args,
      [](const char* name) -> std::optional<std::string> {
        const char* v = std::getenv(name);
        if (!v) return std::nullopt;
        return std::string(v);
      },
      std::thread::hardware_concurrency());
  if (cr.help) {
    std::cout << app::usage();
    return 0;
  }
  if (!cr.errors.empty()) {
    for (const auto& e : cr.errors) std::cerr << "config inválida: " << e << "\n";
    std::cerr << app::usage();
    return 2;
  }
  const app::Config& cfg = cr.config;
  if (const char* dbg = std::getenv("MATCH_DEBUG"); dbg && std::string(dbg) == "1") {
    app::Logger::instance().set_level(app::Level::Debug);
  }

  app::CatalogStore store;
  try {
    store.replace(app::load_catalog(cfg.catalog_path));
  } catch (const http::HttpError& e) {
    std::string msg = std::string("catálogo inicial inválido (") + e.code + "): " + e.what();
    if (e.details.is_array()) msg += " " + json::dump(e.details);
    app::log_error(msg);
    return 1;
  }
  auto cat = store.snapshot();
  app::log_info("catálogo carregado de " + cfg.catalog_path + ": " + std::to_string(cat->pets.size()) + " pets, " +
                std::to_string(cat->skipped) + " ignorados (Adotado)");

  match::Matcher matcher;
  struct stat st {};
  if (::stat(cfg.model_path.c_str(), &st) == 0) {
    std::string erro;
    if (!matcher.load(cfg.model_path, &erro)) {
      app::log_error("modelo inválido em " + cfg.model_path + ": " + erro);
      return 1;
    }
    app::log_info("modelo carregado de " + cfg.model_path + " (treinado=" +
                  (matcher.model().treinado ? "true" : "false") + ")");
  } else {
    app::log_warn("modelo " + cfg.model_path + " não encontrado: usando o Matcher padrão (treinado=false)");
  }

  std::signal(SIGPIPE, SIG_IGN);
  int sig_fd = -1;
  try {
    sig_fd = net::SignalPipe::install().read_fd();
  } catch (const std::exception& e) {
    app::log_error(std::string("falha ao instalar sinais: ") + e.what());
    return 1;
  }

  net::TcpListener listener;
  try {
    listener = net::TcpListener::bind(cfg.host, cfg.port);
  } catch (const std::exception& e) {
    app::log_error("falha no bind " + cfg.host + ":" + std::to_string(cfg.port) + ": " + e.what());
    return 1;
  }
  int port = listener.port();
  std::cout << "ouvindo em http://" << cfg.host << ":" << port << std::endl;  // 1ª linha (testes)

  http::Router router;
  app::AppContext ctx{store, matcher, cfg};
  app::register_routes(router, ctx);
  http::CorsConfig cors{cfg.cors_origins};
  http::ConnectionContext conn_ctx;
  conn_ctx.limits.max_body = cfg.max_body;
  conn_ctx.cors = cors;
  conn_ctx.pipeline = http::compose(
      {http::logging_middleware(), http::cors_middleware(cors, router), http::errors_middleware()},
      [&router](http::Request& r) { return router.dispatch(r); });

  // Os workers herdam a máscara com SIGINT/SIGTERM bloqueados: só a thread principal recebe sinais.
  net::block_termination_signals(true);
  net::ThreadPool pool(cfg.threads, cfg.queue, [&conn_ctx](net::Fd fd) {
    std::string peer = net::peer_name(fd.get());
    http::handle_connection(std::move(fd), peer, conn_ctx);
  });
  net::block_termination_signals(false);
  app::log_info("pronto: " + std::to_string(cfg.threads) + " workers, fila " + std::to_string(cfg.queue));

  while (true) {
    pollfd fds[2] = {{listener.fd(), POLLIN, 0}, {sig_fd, POLLIN, 0}};
    int r = ::poll(fds, 2, -1);
    if (r < 0) {
      if (errno == EINTR) continue;
      app::log_error(std::string("poll: ") + std::strerror(errno));
      break;
    }
    if (fds[1].revents & POLLIN) {
      app::log_info("sinal recebido: encerrando");
      break;
    }
    if (!(fds[0].revents & POLLIN)) continue;
    net::Fd conn = listener.accept(nullptr, conn_ctx.limits.recv_timeout_ms, 5000);
    if (!conn) {
      app::log_warn(std::string("accept falhou: ") + std::strerror(errno));
      if (errno == EMFILE || errno == ENFILE) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      continue;
    }
    if (!pool.try_submit(std::move(conn))) {
      net::send_all(conn.get(), http::canned_busy_response());
      app::log_warn("fila cheia: 503 para " + net::peer_name(conn.get()));
      // Dreno curto (na thread do acceptor, então limitado a 50 ms) para o 503 não se perder num RST.
      http::graceful_close(conn.get(), 50);
    }
  }

  listener.close();
  pool.shutdown();
  app::log_info("encerrado");
  return 0;
}

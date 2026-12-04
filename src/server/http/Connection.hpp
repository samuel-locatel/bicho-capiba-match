#pragma once

#include <string>

#include "http/Middleware.hpp"
#include "http/Request.hpp"
#include "http/Router.hpp"
#include "net/Fd.hpp"

namespace bc::http {

struct ConnectionContext {
  Limits limits;
  CorsConfig cors;
  Handler pipeline;
};

void handle_connection(net::Fd fd, const std::string& peer, const ConnectionContext& ctx);

// Depois de responder sem ter lido tudo: shutdown(SHUT_WR) e descarta (sem acumular) o que o cliente ainda
// mandar por no máximo `max_ms` / 1 MiB. Sem isso o close() com bytes não lidos gera RST e a resposta se perde.
void graceful_close(int fd, int max_ms = 200);

const std::string& canned_busy_response();

}  // namespace bc::http

#include "app/Config.hpp"

#include <arpa/inet.h>

#include <algorithm>
#include <map>

namespace bc::app {

namespace {

bool parse_uint(const std::string& s, unsigned long long max, unsigned long long* out) {
  if (s.empty() || s.size() > 12) return false;
  unsigned long long v = 0;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
    v = v * 10 + static_cast<unsigned long long>(c - '0');
  }
  if (v > max) return false;
  *out = v;
  return true;
}

bool is_ipv4_literal(const std::string& s) {
  in_addr a{};
  return ::inet_pton(AF_INET, s.c_str(), &a) == 1;
}

bool valid_origin(const std::string& o) {
  std::string rest;
  if (o.rfind("http://", 0) == 0) rest = o.substr(7);
  else if (o.rfind("https://", 0) == 0) rest = o.substr(8);
  else return false;
  if (rest.empty() || o.back() == '/') return false;
  return std::none_of(rest.begin(), rest.end(), [](char c) {
    return c == '/' || c == ' ' || c == ',' || static_cast<unsigned char>(c) < 0x21;
  });
}

std::string trim(const std::string& s) {
  std::size_t b = s.find_first_not_of(" \t");
  if (b == std::string::npos) return "";
  std::size_t e = s.find_last_not_of(" \t");
  return s.substr(b, e - b + 1);
}

}  // namespace

std::string usage() {
  return "uso: match_server [--host IPv4] [--port 0-65535] [--catalog arquivo.json] [--model arquivo.txt]\n"
         "                    [--threads 1-64] [--queue 1-4096] [--max-body 1024-1048576]\n"
         "env: MATCH_HOST, MATCH_PORT, MATCH_CATALOG, MATCH_MODEL, MATCH_THREADS, MATCH_QUEUE,\n"
         "     MATCH_CORS_ORIGINS (lista por vírgula), MATCH_ADMIN_TOKEN (>= 8 caracteres)\n";
}

ConfigResult parse_config(const std::vector<std::string>& args, const EnvLookup& env, unsigned hardware_threads) {
  ConfigResult res;
  Config& c = res.config;

  static const std::map<std::string, const char*> kArgEnv = {
      {"host", "MATCH_HOST"},       {"port", "MATCH_PORT"},       {"catalog", "MATCH_CATALOG"},
      {"model", "MATCH_MODEL"},     {"threads", "MATCH_THREADS"}, {"queue", "MATCH_QUEUE"},
      {"max-body", nullptr},
  };
  std::map<std::string, std::string> raw;
  for (const auto& kv : kArgEnv) {
    if (kv.second) {
      if (auto v = env(kv.second)) raw[kv.first] = *v;
    }
  }
  for (std::size_t i = 0; i < args.size(); ++i) {
    const std::string& a = args[i];
    if (a == "-h" || a == "--help") {
      res.help = true;
      continue;
    }
    if (a.rfind("--", 0) != 0) {
      res.errors.push_back("argumento inesperado: " + a);
      continue;
    }
    std::string key = a.substr(2), value;
    auto eq = key.find('=');
    if (eq != std::string::npos) {
      value = key.substr(eq + 1);
      key = key.substr(0, eq);
    } else if (i + 1 < args.size()) {
      value = args[++i];
    } else {
      res.errors.push_back("--" + key + " precisa de um valor");
      continue;
    }
    if (!kArgEnv.count(key)) {
      res.errors.push_back("opção desconhecida: --" + key);
      continue;
    }
    raw[key] = value;
  }

  unsigned long long n = 0;
  if (raw.count("host")) {
    if (is_ipv4_literal(raw["host"])) c.host = raw["host"];
    else res.errors.push_back("host deve ser um IPv4 literal (ex.: 127.0.0.1): '" + raw["host"] + "'");
  }
  if (raw.count("port")) {
    if (parse_uint(raw["port"], 65535, &n)) c.port = static_cast<int>(n);
    else res.errors.push_back("port deve ser inteiro entre 0 e 65535: '" + raw["port"] + "'");
  }
  if (raw.count("catalog")) {
    if (!raw["catalog"].empty()) c.catalog_path = raw["catalog"];
    else res.errors.push_back("catalog não pode ser vazio");
  }
  if (raw.count("model")) {
    if (!raw["model"].empty()) c.model_path = raw["model"];
    else res.errors.push_back("model não pode ser vazio");
  }
  c.threads = std::min<std::size_t>(64, std::max<std::size_t>(2, hardware_threads));
  if (raw.count("threads")) {
    if (parse_uint(raw["threads"], 64, &n) && n >= 1) c.threads = static_cast<std::size_t>(n);
    else res.errors.push_back("threads deve ser inteiro entre 1 e 64: '" + raw["threads"] + "'");
  }
  if (raw.count("queue")) {
    if (parse_uint(raw["queue"], 4096, &n) && n >= 1) c.queue = static_cast<std::size_t>(n);
    else res.errors.push_back("queue deve ser inteiro entre 1 e 4096: '" + raw["queue"] + "'");
  }
  if (raw.count("max-body")) {
    if (parse_uint(raw["max-body"], 1048576, &n) && n >= 1024) c.max_body = static_cast<std::size_t>(n);
    else res.errors.push_back("max-body deve ser inteiro entre 1024 e 1048576: '" + raw["max-body"] + "'");
  }
  if (auto origins = env("MATCH_CORS_ORIGINS")) {
    std::vector<std::string> list;
    std::size_t start = 0;
    while (start <= origins->size()) {
      std::size_t comma = origins->find(',', start);
      std::string item = trim(origins->substr(start, comma == std::string::npos ? std::string::npos : comma - start));
      if (!item.empty()) {
        if (valid_origin(item)) list.push_back(item);
        else res.errors.push_back("MATCH_CORS_ORIGINS: origem inválida '" + item + "' (http(s)://host[:porta], sem barra final)");
      }
      if (comma == std::string::npos) break;
      start = comma + 1;
    }
    c.cors_origins = list;
  }
  if (auto tok = env("MATCH_ADMIN_TOKEN")) {
    if (tok->empty()) {
      c.admin_token.clear();
    } else if (tok->size() >= 8) {
      c.admin_token = *tok;
    } else {
      res.errors.push_back("MATCH_ADMIN_TOKEN deve ter pelo menos 8 caracteres");
    }
  }
  return res;
}

}  // namespace bc::app

#include "http/Parser.hpp"

#include <algorithm>
#include <chrono>
#include <vector>

#include "net/Socket.hpp"

namespace bc::http {

namespace {

bool is_token_char(unsigned char c) {
  if ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) return true;
  switch (c) {
    case '!': case '#': case '$': case '%': case '&': case '\'': case '*': case '+':
    case '-': case '.': case '^': case '_': case '`': case '|': case '~':
      return true;
    default:
      return false;
  }
}

std::string to_lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

std::string_view trim_sp_ht(std::string_view s) {
  while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
  while (!s.empty() && (s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
  return s;
}

HeadResult& fail(HeadResult& r, int status, const char* code, const char* message) {
  r.error_status = status;
  r.error_code = code;
  r.error_message = message;
  return r;
}

int hex_value(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

}  // namespace

bool percent_decode(std::string_view in, bool plus_as_space, std::string* out) {
  out->clear();
  out->reserve(in.size());
  for (std::size_t i = 0; i < in.size(); ++i) {
    char c = in[i];
    if (c == '%') {
      if (i + 2 >= in.size()) return false;
      int hi = hex_value(in[i + 1]);
      int lo = hex_value(in[i + 2]);
      if (hi < 0 || lo < 0) return false;
      *out += static_cast<char>(hi * 16 + lo);
      i += 2;
    } else if (c == '+' && plus_as_space) {
      *out += ' ';
    } else {
      *out += c;
    }
  }
  return true;
}

HeadResult head_overflow(std::string_view partial, const Limits& limits) {
  HeadResult r;
  std::size_t eol = partial.find("\r\n");
  std::size_t line_len = eol == std::string_view::npos ? partial.size() : eol;
  if (line_len > limits.max_request_line) return fail(r, 414, "URI_TOO_LONG", "Linha de requisição grande demais");
  return fail(r, 431, "HEADERS_TOO_LARGE", "Cabeçalho grande demais");
}

HeadResult parse_head(std::string_view head, const Limits& limits) {
  HeadResult r;
  std::size_t eol = head.find("\r\n");
  std::size_t line_len = eol == std::string_view::npos ? head.size() : eol;
  if (line_len > limits.max_request_line) return fail(r, 414, "URI_TOO_LONG", "Linha de requisição grande demais");
  if (head.size() > limits.max_head) return fail(r, 431, "HEADERS_TOO_LARGE", "Cabeçalho grande demais");
  if (head.find('\0') != std::string_view::npos) return fail(r, 400, "BAD_REQUEST", "Byte NUL no cabeçalho");

  std::vector<std::string_view> lines;
  std::size_t start = 0;
  while (true) {
    std::size_t p = head.find("\r\n", start);
    std::string_view line = head.substr(start, p == std::string_view::npos ? std::string_view::npos : p - start);
    if (line.find('\r') != std::string_view::npos || line.find('\n') != std::string_view::npos) {
      return fail(r, 400, "BAD_REQUEST", "Terminador de linha inválido (só CRLF)");
    }
    lines.push_back(line);
    if (p == std::string_view::npos) break;
    start = p + 2;
  }
  if (lines.size() - 1 > limits.max_headers) return fail(r, 431, "HEADERS_TOO_LARGE", "Headers demais");

  std::string_view rl = lines[0];
  std::size_t sp1 = rl.find(' ');
  std::size_t sp2 = sp1 == std::string_view::npos ? sp1 : rl.find(' ', sp1 + 1);
  if (sp1 == std::string_view::npos || sp2 == std::string_view::npos ||
      rl.find(' ', sp2 + 1) != std::string_view::npos) {
    return fail(r, 400, "BAD_REQUEST", "Linha de requisição malformada");
  }
  std::string_view method = rl.substr(0, sp1);
  std::string_view target = rl.substr(sp1 + 1, sp2 - sp1 - 1);
  std::string_view version = rl.substr(sp2 + 1);
  if (method.empty() || method.size() > 16 ||
      !std::all_of(method.begin(), method.end(), [](char c) { return c >= 'A' && c <= 'Z'; })) {
    return fail(r, 400, "BAD_REQUEST", "Método inválido");
  }
  if (version != "HTTP/1.1" && version != "HTTP/1.0") {
    bool looks_http = version.size() == 8 && version.substr(0, 5) == "HTTP/" && version[5] >= '0' &&
                      version[5] <= '9' && version[6] == '.' && version[7] >= '0' && version[7] <= '9';
    if (looks_http) return fail(r, 505, "HTTP_VERSION_NOT_SUPPORTED", "Versão HTTP não suportada");
    return fail(r, 400, "BAD_REQUEST", "Versão HTTP inválida");
  }
  if (target.empty() || target[0] != '/') return fail(r, 400, "BAD_REQUEST", "Target deve começar com '/'");
  for (char c : target) {
    unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x21 || u > 0x7E || c == '#') return fail(r, 400, "BAD_REQUEST", "Target com caractere inválido");
  }

  Request& req = r.request;
  req.method = std::string(method);
  req.target = std::string(target);
  req.version = std::string(version);
  std::size_t q = target.find('?');
  std::string_view path = target.substr(0, q);
  if (path.size() > 1 && path.back() == '/') path.remove_suffix(1);
  req.path = std::string(path);
  if (q != std::string_view::npos) {
    std::string_view qs = target.substr(q + 1);
    std::size_t pos = 0;
    while (pos <= qs.size()) {
      std::size_t amp = qs.find('&', pos);
      std::string_view piece = qs.substr(pos, amp == std::string_view::npos ? std::string_view::npos : amp - pos);
      if (!piece.empty()) {
        std::size_t eq = piece.find('=');
        std::string key, val;
        if (!percent_decode(piece.substr(0, eq), true, &key) ||
            (eq != std::string_view::npos && !percent_decode(piece.substr(eq + 1), true, &val))) {
          return fail(r, 400, "BAD_REQUEST", "Percent-encoding inválido na query");
        }
        req.query[key] = val;
      }
      if (amp == std::string_view::npos) break;
      pos = amp + 1;
    }
  }

  for (std::size_t i = 1; i < lines.size(); ++i) {
    std::string_view line = lines[i];
    if (line.empty()) return fail(r, 400, "BAD_REQUEST", "Linha de header vazia");
    if (line[0] == ' ' || line[0] == '\t') return fail(r, 400, "BAD_REQUEST", "obs-fold não é aceito");
    std::size_t colon = line.find(':');
    if (colon == std::string_view::npos || colon == 0) return fail(r, 400, "BAD_REQUEST", "Header sem ':'");
    std::string_view name = line.substr(0, colon);
    for (char c : name) {
      if (!is_token_char(static_cast<unsigned char>(c))) {
        return fail(r, 400, "BAD_REQUEST", "Nome de header inválido");
      }
    }
    std::string lname = to_lower(name);
    std::string value(trim_sp_ht(line.substr(colon + 1)));
    auto it = req.headers.find(lname);
    if (it == req.headers.end()) {
      req.headers.emplace(std::move(lname), std::move(value));
    } else if (lname == "content-length") {
      if (it->second != value) return fail(r, 400, "BAD_REQUEST", "Content-Length duplicado e diferente");
    } else if (lname == "host") {
      return fail(r, 400, "BAD_REQUEST", "Host duplicado");
    } else {
      it->second += ", ";
      it->second += value;
    }
  }
  r.headers_parsed = true;

  if (req.version == "HTTP/1.1" && req.headers.count("host") == 0) {
    return fail(r, 400, "BAD_REQUEST", "Header Host obrigatório em HTTP/1.1");
  }
  if (req.headers.count("transfer-encoding")) {
    return fail(r, 501, "NOT_IMPLEMENTED", "Transfer-Encoding não é suportado (use Content-Length)");
  }
  auto cl = req.headers.find("content-length");
  if (cl != req.headers.end()) {
    const std::string& v = cl->second;
    if (v.empty() || !std::all_of(v.begin(), v.end(), [](char c) { return c >= '0' && c <= '9'; })) {
      return fail(r, 400, "BAD_REQUEST", "Content-Length inválido");
    }
    std::size_t nz = v.find_first_not_of('0');
    std::string digits = nz == std::string::npos ? "0" : v.substr(nz);
    if (digits.size() > 18) return fail(r, 413, "PAYLOAD_TOO_LARGE", "Corpo grande demais");
    std::size_t n = static_cast<std::size_t>(std::stoull(digits));
    if (n > limits.max_body) return fail(r, 413, "PAYLOAD_TOO_LARGE", "Corpo grande demais");
    r.content_length = n;
  }
  auto ex = req.headers.find("expect");
  if (ex != req.headers.end()) {
    if (to_lower(ex->second) != "100-continue") return fail(r, 417, "EXPECTATION_FAILED", "Expect não suportado");
    r.expect_continue = true;
  }
  return r;
}

ReadResult read_request(int fd, const Limits& limits) {
  using clock = std::chrono::steady_clock;
  ReadResult rr;
  const auto deadline = clock::now() + std::chrono::milliseconds(limits.total_timeout_ms);

  auto from_head = [&rr](const HeadResult& h) -> ReadResult& {
    rr.kind = ReadResult::Kind::Error;
    rr.error_status = h.error_status;
    rr.error_code = h.error_code;
    rr.error_message = h.error_message;
    rr.headers_parsed = h.headers_parsed;
    if (h.headers_parsed) rr.request = h.request;
    return rr;
  };
  auto timeout = [&rr]() -> ReadResult& {
    rr.kind = ReadResult::Kind::Error;
    rr.error_status = 408;
    rr.error_code = "REQUEST_TIMEOUT";
    rr.error_message = "Tempo de leitura esgotado";
    return rr;
  };
  auto next_timeout_ms = [&]() -> int {
    auto left = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - clock::now()).count();
    if (left <= 0) return 0;
    return static_cast<int>(std::min<long long>(left, limits.recv_timeout_ms));
  };

  std::string buf;
  char tmp[4096];
  std::size_t scan_from = 0;
  std::size_t checked = 0;
  bool saw_crlf = false;
  std::size_t head_end = std::string::npos;
  while (true) {
    std::size_t p = buf.find("\r\n\r\n", scan_from);
    // Rejeita LF sem CR antes / CR sem LF depois enquanto acumula (não espera o \r\n\r\n que nunca vem).
    std::size_t limit = p == std::string::npos ? buf.size() : p + 4;
    for (; checked < limit; ++checked) {
      char c = buf[checked];
      char prev = checked ? buf[checked - 1] : '\0';
      if (c == '\n' ? prev != '\r' : prev == '\r') {
        HeadResult bad;
        return from_head(fail(bad, 400, "BAD_REQUEST", "Terminador de linha inválido (só CRLF)"));
      }
      if (c == '\n') saw_crlf = true;
    }
    if (p != std::string::npos) {
      head_end = p;
      break;
    }
    scan_from = buf.size() >= 3 ? buf.size() - 3 : 0;
    if (buf.size() > limits.max_head + 3) return from_head(head_overflow(buf, limits));
    if (buf.size() > limits.max_request_line + 1 && !saw_crlf) {
      return from_head(head_overflow(buf, limits));
    }
    int t = next_timeout_ms();
    if (t <= 0) return timeout();
    long n = net::recv_some(fd, tmp, sizeof tmp, t);
    if (n == net::kRecvTimeout) return timeout();
    if (n <= 0) {
      rr.kind = ReadResult::Kind::Closed;
      return rr;
    }
    buf.append(tmp, static_cast<std::size_t>(n));
  }

  HeadResult h = parse_head(std::string_view(buf).substr(0, head_end), limits);
  if (!h.ok()) return from_head(h);

  std::string body = buf.substr(head_end + 4, h.content_length);
  if (body.size() < h.content_length) {
    if (h.expect_continue) net::send_all(fd, "HTTP/1.1 100 Continue\r\n\r\n");
    body.reserve(h.content_length);
    while (body.size() < h.content_length) {
      int t = next_timeout_ms();
      if (t <= 0) {
        rr.request = h.request;
        rr.headers_parsed = true;
        return timeout();
      }
      std::size_t want = std::min(sizeof tmp, h.content_length - body.size());
      long n = net::recv_some(fd, tmp, want, t);
      if (n == net::kRecvTimeout) {
        rr.request = h.request;
        rr.headers_parsed = true;
        return timeout();
      }
      if (n <= 0) {
        rr.kind = ReadResult::Kind::Closed;
        return rr;
      }
      body.append(tmp, static_cast<std::size_t>(n));
    }
  }
  rr.kind = ReadResult::Kind::Ok;
  rr.request = std::move(h.request);
  rr.request.body = std::move(body);
  rr.headers_parsed = true;
  return rr;
}

}  // namespace bc::http

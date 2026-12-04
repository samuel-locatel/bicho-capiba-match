#include "json/Json.hpp"

#include <cerrno>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <unordered_set>

namespace bc::json {

bool Value::as_bool() const {
  if (!is_bool()) throw TypeError("valor não é booleano");
  return std::get<bool>(v);
}
double Value::as_number() const {
  if (!is_number()) throw TypeError("valor não é número");
  return std::get<double>(v);
}
const std::string& Value::as_string() const {
  if (!is_string()) throw TypeError("valor não é string");
  return std::get<std::string>(v);
}
const Array& Value::as_array() const {
  if (!is_array()) throw TypeError("valor não é array");
  return std::get<Array>(v);
}
Array& Value::as_array() {
  if (!is_array()) throw TypeError("valor não é array");
  return std::get<Array>(v);
}
const Object& Value::as_object() const {
  if (!is_object()) throw TypeError("valor não é objeto");
  return std::get<Object>(v);
}
Object& Value::as_object() {
  if (!is_object()) throw TypeError("valor não é objeto");
  return std::get<Object>(v);
}

const Value* Value::find(std::string_view key) const {
  if (!is_object()) return nullptr;
  for (const Member& m : std::get<Object>(v)) {
    if (m.key == key) return &m.value;
  }
  return nullptr;
}

Value& Value::set(std::string key, Value value) {
  if (is_null()) v = Object{};
  Object& obj = as_object();
  for (Member& m : obj) {
    if (m.key == key) {
      m.value = std::move(value);
      return *this;
    }
  }
  obj.push_back(Member{std::move(key), std::move(value)});
  return *this;
}

Value& Value::push(Value value) {
  if (is_null()) v = Array{};
  as_array().push_back(std::move(value));
  return *this;
}

bool operator==(const Value& a, const Value& b) { return a.v == b.v; }
bool operator==(const Member& a, const Member& b) { return a.key == b.key && a.value == b.value; }

namespace {

class Parser {
 public:
  Parser(std::string_view text, const ParseOptions& opts) : s_(text), opts_(opts) {}

  Value parse_root() {
    skip_ws();
    Value v = parse_value(0);
    skip_ws();
    if (pos_ != s_.size()) fail("conteúdo extra depois do valor JSON", pos_);
    return v;
  }

 private:
  std::string_view s_;
  const ParseOptions& opts_;
  std::size_t pos_ = 0;

  [[noreturn]] void fail(const std::string& msg, std::size_t at) const {
    std::size_t line = 1, col = 1;
    for (std::size_t i = 0; i < at && i < s_.size(); ++i) {
      if (s_[i] == '\n') {
        ++line;
        col = 1;
      } else {
        ++col;
      }
    }
    throw ParseError(msg + " (linha " + std::to_string(line) + ", coluna " + std::to_string(col) + ")",
                     at, line, col);
  }

  bool eof() const { return pos_ >= s_.size(); }
  char peek() const { return s_[pos_]; }

  void skip_ws() {
    while (!eof()) {
      char c = peek();
      if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
        ++pos_;
      } else {
        break;
      }
    }
  }

  Value parse_value(std::size_t depth) {
    if (eof()) fail("fim inesperado: esperava um valor", pos_);
    char c = peek();
    switch (c) {
      case '{': return parse_object(depth + 1);
      case '[': return parse_array(depth + 1);
      case '"': return Value(parse_string());
      case 't': return parse_literal("true", Value(true));
      case 'f': return parse_literal("false", Value(false));
      case 'n': return parse_literal("null", Value(nullptr));
      default:
        if (c == '-' || (c >= '0' && c <= '9')) return parse_number();
        fail(std::string("caractere inesperado '") + printable(c) + "'", pos_);
    }
  }

  static std::string printable(char c) {
    unsigned char u = static_cast<unsigned char>(c);
    if (u < 0x20 || u >= 0x7F) {
      char buf[8];
      std::snprintf(buf, sizeof buf, "\\x%02X", u);
      return buf;
    }
    return std::string(1, c);
  }

  Value parse_literal(std::string_view word, Value result) {
    std::size_t start = pos_;
    if (s_.substr(pos_, word.size()) != word) fail("literal inválido", start);
    pos_ += word.size();
    return result;
  }

  Value parse_number() {
    std::size_t start = pos_;
    std::size_t i = pos_;
    auto digit = [&](std::size_t k) { return k < s_.size() && s_[k] >= '0' && s_[k] <= '9'; };
    if (i < s_.size() && s_[i] == '-') ++i;
    if (!digit(i)) fail("número inválido", start);
    if (s_[i] == '0') {
      ++i;
      if (digit(i)) fail("número inválido: zero à esquerda", start);
    } else {
      while (digit(i)) ++i;
    }
    if (i < s_.size() && s_[i] == '.') {
      ++i;
      if (!digit(i)) fail("número inválido: faltam dígitos depois do ponto", start);
      while (digit(i)) ++i;
    }
    if (i < s_.size() && (s_[i] == 'e' || s_[i] == 'E')) {
      ++i;
      if (i < s_.size() && (s_[i] == '+' || s_[i] == '-')) ++i;
      if (!digit(i)) fail("número inválido: expoente sem dígitos", start);
      while (digit(i)) ++i;
    }
    std::string slice(s_.substr(start, i - start));
    char* end = nullptr;
    errno = 0;
    double d = std::strtod(slice.c_str(), &end);
    if (end != slice.c_str() + slice.size()) fail("número inválido", start);
    // ERANGE cobre overflow (±inf) e underflow (1e-400 viraria 0 em silêncio).
    if (errno == ERANGE || std::isinf(d) || std::isnan(d)) fail("número fora do intervalo de double", start);
    pos_ = i;
    return Value(d);
  }

  static void append_utf8(std::string& out, std::uint32_t cp) {
    if (cp < 0x80) {
      out += static_cast<char>(cp);
    } else if (cp < 0x800) {
      out += static_cast<char>(0xC0 | (cp >> 6));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
      out += static_cast<char>(0xE0 | (cp >> 12));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
      out += static_cast<char>(0xF0 | (cp >> 18));
      out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
      out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
      out += static_cast<char>(0x80 | (cp & 0x3F));
    }
  }

  std::uint32_t read_hex4(std::size_t escape_start) {
    if (pos_ + 4 > s_.size()) fail("escape \\u incompleto", escape_start);
    std::uint32_t v = 0;
    for (int k = 0; k < 4; ++k) {
      char c = s_[pos_ + static_cast<std::size_t>(k)];
      v <<= 4;
      if (c >= '0' && c <= '9') v |= static_cast<std::uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f') v |= static_cast<std::uint32_t>(c - 'a' + 10);
      else if (c >= 'A' && c <= 'F') v |= static_cast<std::uint32_t>(c - 'A' + 10);
      else fail("escape \\u com dígito hexadecimal inválido", escape_start);
    }
    pos_ += 4;
    return v;
  }

  std::string parse_string() {
    std::size_t start = pos_;
    ++pos_;
    std::string out;
    while (true) {
      if (eof()) fail("string sem fechamento", start);
      unsigned char c = static_cast<unsigned char>(peek());
      if (c == '"') {
        ++pos_;
        return out;
      }
      if (c < 0x20) fail("caractere de controle cru dentro da string", pos_);
      if (c != '\\') {
        out += static_cast<char>(c);
        ++pos_;
        continue;
      }
      std::size_t esc = pos_;
      ++pos_;
      if (eof()) fail("string sem fechamento", start);
      char e = peek();
      ++pos_;
      switch (e) {
        case '"': out += '"'; break;
        case '\\': out += '\\'; break;
        case '/': out += '/'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'n': out += '\n'; break;
        case 'r': out += '\r'; break;
        case 't': out += '\t'; break;
        case 'u': {
          std::uint32_t cp = read_hex4(esc);
          if (cp >= 0xDC00 && cp <= 0xDFFF) fail("surrogate baixo solto", esc);
          if (cp >= 0xD800 && cp <= 0xDBFF) {
            if (pos_ + 2 > s_.size() || s_[pos_] != '\\' || s_[pos_ + 1] != 'u') {
              fail("surrogate alto sem par", esc);
            }
            pos_ += 2;
            std::uint32_t lo = read_hex4(esc);
            if (lo < 0xDC00 || lo > 0xDFFF) fail("surrogate alto sem par", esc);
            cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
          }
          append_utf8(out, cp);
          break;
        }
        default: fail("escape inválido", esc);
      }
    }
  }

  void check_depth(std::size_t depth, std::size_t at) const {
    if (depth > opts_.max_depth) {
      fail("profundidade máxima excedida (" + std::to_string(opts_.max_depth) + ")", at);
    }
  }

  Value parse_array(std::size_t depth) {
    check_depth(depth, pos_);
    ++pos_;
    Array arr;
    skip_ws();
    if (!eof() && peek() == ']') {
      ++pos_;
      return Value(std::move(arr));
    }
    while (true) {
      skip_ws();
      if (arr.size() >= opts_.max_array_items) {
        fail("array com itens demais (máximo " + std::to_string(opts_.max_array_items) + ")", pos_);
      }
      arr.push_back(parse_value(depth));
      skip_ws();
      if (eof()) fail("fim inesperado dentro do array", pos_);
      char c = peek();
      if (c == ',') {
        ++pos_;
        skip_ws();
        if (!eof() && peek() == ']') fail("vírgula final no array", pos_);
        continue;
      }
      if (c == ']') {
        ++pos_;
        return Value(std::move(arr));
      }
      fail("esperava ',' ou ']'", pos_);
    }
  }

  Value parse_object(std::size_t depth) {
    check_depth(depth, pos_);
    ++pos_;
    Object obj;
    std::unordered_set<std::string> keys;
    skip_ws();
    if (!eof() && peek() == '}') {
      ++pos_;
      return Value(std::move(obj));
    }
    while (true) {
      skip_ws();
      if (eof() || peek() != '"') fail("esperava chave entre aspas", pos_);
      std::size_t key_at = pos_;
      if (obj.size() >= opts_.max_object_members) {
        fail("objeto com membros demais (máximo " + std::to_string(opts_.max_object_members) + ")", key_at);
      }
      std::string key = parse_string();
      if (!keys.insert(key).second) fail("chave duplicada '" + key + "'", key_at);
      skip_ws();
      if (eof() || peek() != ':') fail("esperava ':'", pos_);
      ++pos_;
      skip_ws();
      Value val = parse_value(depth);
      obj.push_back(Member{std::move(key), std::move(val)});
      skip_ws();
      if (eof()) fail("fim inesperado dentro do objeto", pos_);
      char c = peek();
      if (c == ',') {
        ++pos_;
        skip_ws();
        if (!eof() && peek() == '}') fail("vírgula final no objeto", pos_);
        continue;
      }
      if (c == '}') {
        ++pos_;
        return Value(std::move(obj));
      }
      fail("esperava ',' ou '}'", pos_);
    }
  }
};

void dump_number(std::string& out, double d) {
  if (std::isnan(d) || std::isinf(d)) {
    out += "null";
    return;
  }
  if (d == 0) {
    out += '0';
    return;
  }
  constexpr double k2p53 = 9007199254740992.0;
  if (std::floor(d) == d && std::fabs(d) < k2p53) {
    out += std::to_string(static_cast<long long>(d));
    return;
  }
  char buf[40];
  std::snprintf(buf, sizeof buf, "%.15g", d);
  if (std::strtod(buf, nullptr) != d) std::snprintf(buf, sizeof buf, "%.17g", d);
  out += buf;
}

void dump_string(std::string& out, const std::string& s) {
  out += '"';
  for (char ch : s) {
    unsigned char c = static_cast<unsigned char>(ch);
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof buf, "\\u%04X", c);
          for (char* p = buf; *p; ++p) {
            if (*p >= 'A' && *p <= 'F') *p = static_cast<char>(*p - 'A' + 'a');
          }
          out += buf;
        } else {
          out += static_cast<char>(c);
        }
    }
  }
  out += '"';
}

void newline(std::string& out, int indent, int level) {
  if (indent < 0) return;
  out += '\n';
  out.append(static_cast<std::size_t>(indent * level), ' ');
}

void dump_value(std::string& out, const Value& v, int indent, int level) {
  if (v.is_null()) {
    out += "null";
  } else if (v.is_bool()) {
    out += std::get<bool>(v.v) ? "true" : "false";
  } else if (v.is_number()) {
    dump_number(out, std::get<double>(v.v));
  } else if (v.is_string()) {
    dump_string(out, std::get<std::string>(v.v));
  } else if (v.is_array()) {
    const Array& a = std::get<Array>(v.v);
    out += '[';
    for (std::size_t i = 0; i < a.size(); ++i) {
      if (i) out += ',';
      newline(out, indent, level + 1);
      dump_value(out, a[i], indent, level + 1);
    }
    if (!a.empty()) newline(out, indent, level);
    out += ']';
  } else {
    const Object& o = std::get<Object>(v.v);
    out += '{';
    for (std::size_t i = 0; i < o.size(); ++i) {
      if (i) out += ',';
      newline(out, indent, level + 1);
      dump_string(out, o[i].key);
      out += indent < 0 ? ":" : ": ";
      dump_value(out, o[i].value, indent, level + 1);
    }
    if (!o.empty()) newline(out, indent, level);
    out += '}';
  }
}

}  // namespace

Value parse(std::string_view text, const ParseOptions& opts) {
  Parser p(text, opts);
  return p.parse_root();
}

std::string dump(const Value& value, int indent) {
  std::string out;
  dump_value(out, value, indent, 0);
  return out;
}

}  // namespace bc::json

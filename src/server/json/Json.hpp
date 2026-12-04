#pragma once

#include <cstddef>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace bc::json {

struct Value;
struct Member;
using Array = std::vector<Value>;
using Object = std::vector<Member>;

struct TypeError : std::runtime_error {
  using std::runtime_error::runtime_error;
};

struct Value {
  std::variant<std::nullptr_t, bool, double, std::string, Array, Object> v;

  Value() : v(nullptr) {}
  Value(std::nullptr_t) : v(nullptr) {}
  Value(bool b) : v(b) {}
  Value(int n) : v(static_cast<double>(n)) {}
  Value(long n) : v(static_cast<double>(n)) {}
  Value(long long n) : v(static_cast<double>(n)) {}
  Value(unsigned n) : v(static_cast<double>(n)) {}
  Value(unsigned long n) : v(static_cast<double>(n)) {}
  Value(unsigned long long n) : v(static_cast<double>(n)) {}
  Value(double d) : v(d) {}
  Value(const char* s) : v(std::string(s)) {}
  Value(std::string s) : v(std::move(s)) {}
  Value(std::string_view s) : v(std::string(s)) {}
  Value(Array a) : v(std::move(a)) {}
  Value(Object o) : v(std::move(o)) {}

  static Value object() { return Value(Object{}); }
  static Value array() { return Value(Array{}); }

  bool is_null() const { return std::holds_alternative<std::nullptr_t>(v); }
  bool is_bool() const { return std::holds_alternative<bool>(v); }
  bool is_number() const { return std::holds_alternative<double>(v); }
  bool is_string() const { return std::holds_alternative<std::string>(v); }
  bool is_array() const { return std::holds_alternative<Array>(v); }
  bool is_object() const { return std::holds_alternative<Object>(v); }

  bool as_bool() const;
  double as_number() const;
  const std::string& as_string() const;
  const Array& as_array() const;
  Array& as_array();
  const Object& as_object() const;
  Object& as_object();

  const Value* find(std::string_view key) const;
  Value& set(std::string key, Value value);
  Value& push(Value value);
};

struct Member {
  std::string key;
  Value value;
};

bool operator==(const Value& a, const Value& b);
bool operator==(const Member& a, const Member& b);
inline bool operator!=(const Value& a, const Value& b) { return !(a == b); }

struct ParseError : std::runtime_error {
  ParseError(const std::string& msg, std::size_t off, std::size_t ln, std::size_t col)
      : std::runtime_error(msg), offset(off), line(ln), column(col) {}
  std::size_t offset, line, column;
};

struct ParseOptions {
  std::size_t max_depth = 64;
  std::size_t max_object_members = static_cast<std::size_t>(-1);
  std::size_t max_array_items = static_cast<std::size_t>(-1);
};

inline constexpr ParseOptions kRequestParseOptions{64, 256, 256};

Value parse(std::string_view text, const ParseOptions& opts = {});
std::string dump(const Value& value, int indent = -1);

}  // namespace bc::json

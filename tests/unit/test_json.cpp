#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "Test.hpp"
#include "json/Json.hpp"

using namespace bc::json;

namespace {

bool parse_fails(const std::string& s, ParseError* out = nullptr) {
  try {
    parse(s);
  } catch (const ParseError& e) {
    if (out) *out = e;
    return true;
  }
  return false;
}

}  // namespace

TEST(json_literals) {
  CHECK(parse("null").is_null());
  CHECK(parse("true").as_bool() == true);
  CHECK(parse("false").as_bool() == false);
}

TEST(json_numbers) {
  CHECK_EQ(parse("0").as_number(), 0.0);
  CHECK_EQ(parse("-0").as_number(), 0.0);
  CHECK_EQ(parse("12.5e3").as_number(), 12500.0);
  CHECK_EQ(parse("-1.5E-2").as_number(), -0.015);
  CHECK_EQ(parse("123456789").as_number(), 123456789.0);
}

TEST(json_strings) {
  CHECK_EQ(parse(R"("a\"b\\c\n")").as_string(), std::string("a\"b\\c\n"));
  CHECK_EQ(parse(R"("é")").as_string(), std::string("\xC3\xA9"));
  CHECK_EQ(parse("\"\xC3\xA9\"").as_string(), std::string("\xC3\xA9"));
  CHECK_EQ(parse(R"("😀")").as_string(), std::string("\xF0\x9F\x98\x80"));
  CHECK_EQ(parse(R"("\/\b\f\r\t")").as_string(), std::string("/\b\f\r\t"));
}

TEST(json_nested_and_order) {
  Value v = parse("[1,[2,[3]]]");
  REQUIRE(v.is_array());
  CHECK_EQ(v.as_array().size(), 2u);
  CHECK_EQ(v.as_array()[1].as_array()[1].as_array()[0].as_number(), 3.0);

  Value o = parse(R"({"b":1,"a":[true,null]})");
  REQUIRE(o.is_object());
  CHECK_EQ(o.as_object()[0].key, std::string("b"));
  CHECK_EQ(o.as_object()[1].key, std::string("a"));
  CHECK(o.find("a")->as_array()[1].is_null());
  CHECK(o.find("zz") == nullptr);

  Value e = parse("  {}  ");
  CHECK(e.is_object());
  CHECK(e.as_object().empty());
}

TEST(json_errors_offsets) {
  ParseError e("", 0, 0, 0);
  CHECK(parse_fails("", &e));
  CHECK_EQ(e.offset, 0u);
  CHECK(parse_fails("[1,2,]", &e));
  CHECK_EQ(e.offset, 5u);
  CHECK(parse_fails(R"({"a":1,})"));
  CHECK(parse_fails(R"({"a" 1})"));
  CHECK(parse_fails(R"({"a":1,"a":2})", &e));
  CHECK(std::string(e.what()).find("chave duplicada") != std::string::npos);
}

TEST(json_range_errors) {
  CHECK(parse_fails("1e-400"));
  CHECK(parse_fails("-1e-400"));
  CHECK(parse_fails("1e400"));
  CHECK(parse_fails("[1, 2e999]"));
  CHECK(!parse_fails("1e-300"));
  CHECK(!parse_fails("0e-400"));
  CHECK_EQ(parse("1e-300").as_number(), 1e-300);
}

TEST(json_many_keys_is_fast) {
  std::string s = "{";
  for (int i = 0; i < 6000; ++i) s += (i ? ",\"k" : "\"k") + std::to_string(i) + "\":1";
  s += "}";
  CHECK(s.size() < 65536);
  auto t0 = std::chrono::steady_clock::now();
  Value v = parse(s);
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
  CHECK_EQ(v.as_object().size(), 6000u);
  CHECK(ms < 100);
  std::cout << "    6000 chaves em " << ms << " ms" << std::endl;
  CHECK(parse_fails(s.substr(0, s.size() - 1) + ",\"k17\":2}"));
}

TEST(json_request_caps) {
  std::string obj = "{";
  for (int i = 0; i < 257; ++i) obj += (i ? ",\"k" : "\"k") + std::to_string(i) + "\":1";
  obj += "}";
  CHECK_THROWS_AS(parse(obj, kRequestParseOptions), ParseError);
  CHECK(parse(obj).is_object());
  std::string a256 = "[0";
  for (int i = 1; i < 256; ++i) a256 += ",0";
  CHECK(parse(a256 + "]", kRequestParseOptions).is_array());
  CHECK_THROWS_AS(parse(a256 + ",0]", kRequestParseOptions), ParseError);
}

TEST(json_bad_numbers) {
  for (const char* s : {"01", "1.", ".5", "+1", "1e", "NaN", "Infinity", "1e400", "-", "-a", "1e+"}) {
    if (!parse_fails(s)) bctest::fail(__FILE__, __LINE__, std::string("deveria falhar: ") + s);
  }
}

TEST(json_bad_strings) {
  for (std::string s : {std::string("\"abc"), std::string(R"("\x")"), std::string(R"("\ud83d")"),
                        std::string("\"a\x01" "b\""), std::string(R"("\ude00")"), std::string(R"("\u12")"),
                        std::string(R"("\ud83dA")")}) {
    if (!parse_fails(s)) bctest::fail(__FILE__, __LINE__, "deveria falhar: " + s);
  }
}

TEST(json_depth) {
  std::string ok64(64, '[');
  ok64 += std::string(64, ']');
  CHECK(!parse_fails(ok64));
  std::string bad65(65, '[');
  bad65 += std::string(65, ']');
  ParseError e("", 0, 0, 0);
  CHECK(parse_fails(bad65, &e));
  CHECK(std::string(e.what()).find("profundidade") != std::string::npos);
  std::string deep(100000, '[');
  CHECK(parse_fails(deep));
}

TEST(json_trailing_garbage) { CHECK(parse_fails("{} x")); }

TEST(json_line_column) {
  ParseError e("", 0, 0, 0);
  CHECK(parse_fails("{\n  \"a\": tru\n}", &e));
  CHECK_EQ(e.line, 2u);
  CHECK_EQ(e.column, 8u);
}

TEST(json_dump_numbers) {
  CHECK_EQ(dump(Value(3.0)), std::string("3"));
  CHECK_EQ(dump(Value(0.1)), std::string("0.1"));
  CHECK_EQ(dump(Value(1e21)), std::string("1e+21"));
  CHECK_EQ(dump(Value(-0.0)), std::string("0"));
  CHECK_EQ(dump(Value(std::nan(""))), std::string("null"));
  CHECK_EQ(dump(Value(std::numeric_limits<double>::infinity())), std::string("null"));
  CHECK_EQ(dump(Value(-12.5)), std::string("-12.5"));
  double third = 1.0 / 3.0;
  CHECK_EQ(parse(dump(Value(third))).as_number(), third);
}

TEST(json_dump_strings) {
  CHECK_EQ(dump(Value(std::string("\x01\"\\/\xC3\xA9"))), std::string("\"\\u0001\\\"\\\\/\xC3\xA9\""));
  CHECK_EQ(dump(Value("a\nb\tc")), std::string("\"a\\nb\\tc\""));
}

TEST(json_dump_structures) {
  Value v = Value::object();
  v.set("b", 1).set("a", Value::array().push(true).push(nullptr));
  CHECK_EQ(dump(v), std::string(R"({"b":1,"a":[true,null]})"));
  v.set("b", "x");
  CHECK_EQ(dump(v), std::string(R"({"b":"x","a":[true,null]})"));
  CHECK_EQ(dump(parse("[]")), std::string("[]"));
  CHECK_EQ(dump(parse("{\"a\":{}}"), 2), std::string("{\n  \"a\": {}\n}"));
}

TEST(json_roundtrip) {
  std::vector<std::string> inputs = {"null", "true", "false", "0", "-0", "12.5e3", "-1.5E-2",
                                     R"("a\"b\\c\n")", R"("é")", R"("😀")", "[1,[2,[3]]]",
                                     R"({"b":1,"a":[true,null]})", "  {}  ", "1e300", "0.000001",
                                     R"({"x":[{"y":"z"},-3.25,1e-7]})"};
  for (const auto& s : inputs) {
    Value a = parse(s);
    Value b = parse(dump(a));
    if (!(a == b)) bctest::fail(__FILE__, __LINE__, "round-trip falhou: " + s);
    Value c = parse(dump(a, 2));
    if (!(a == c)) bctest::fail(__FILE__, __LINE__, "round-trip indentado falhou: " + s);
  }
}

TEST(json_type_errors) {
  Value v = parse("[1]");
  CHECK_THROWS_AS(v.as_object(), TypeError);
  CHECK_THROWS_AS(v.as_string(), TypeError);
  CHECK_THROWS_AS(parse("1").as_bool(), TypeError);
}

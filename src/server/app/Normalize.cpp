#include "app/Normalize.hpp"

namespace bc::app {

namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\v' || c == '\f'; }

char latin1_base(unsigned char second) {
  unsigned char cp = static_cast<unsigned char>(second + 0x40);  // C3 80 = U+00C0
  if (cp >= 0xE0) cp = static_cast<unsigned char>(cp - 0x20);     // minúsculas -> maiúsculas
  if (cp >= 0xC0 && cp <= 0xC5) return 'a';
  if (cp == 0xC7) return 'c';
  if (cp >= 0xC8 && cp <= 0xCB) return 'e';
  if (cp >= 0xCC && cp <= 0xCF) return 'i';
  if (cp == 0xD0) return 'd';
  if (cp == 0xD1) return 'n';
  if ((cp >= 0xD2 && cp <= 0xD6) || cp == 0xD8) return 'o';
  if (cp >= 0xD9 && cp <= 0xDC) return 'u';
  if (cp == 0xDD) return 'y';                     // Ý ý
  if (cp == 0xDF && second == 0xBF) return 'y';   // ÿ (o ß, C3 9F, fica como está)
  return 0;                                       // Æ × Þ ß ÷ ...
}

}  // namespace

std::string_view trim_ascii(std::string_view s) {
  while (!s.empty() && is_space(s.front())) s.remove_prefix(1);
  while (!s.empty() && is_space(s.back())) s.remove_suffix(1);
  return s;
}

std::string normalize(std::string_view in) {
  std::string_view s = trim_ascii(in);
  std::string out;
  out.reserve(s.size());
  for (std::size_t i = 0; i < s.size(); ++i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c >= 'A' && c <= 'Z') {
      out += static_cast<char>(c - 'A' + 'a');
    } else if (c == 0xC3 && i + 1 < s.size()) {
      unsigned char second = static_cast<unsigned char>(s[i + 1]);
      char base = (second >= 0x80 && second <= 0xBF) ? latin1_base(second) : 0;
      if (base) {
        out += base;
      } else {
        out += static_cast<char>(c);
        out += static_cast<char>(second);
      }
      ++i;
    } else {
      out += static_cast<char>(c);
    }
  }
  return out;
}

}  // namespace bc::app

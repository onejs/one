#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>

namespace peach_style_policy {

inline bool nonFiniteColorToken(std::u16string_view text) {
  const auto lower = [](char16_t c) -> char16_t {
    return c >= u'A' && c <= u'Z' ? c + 32 : c;
  };
  const auto delimiter = [lower](char16_t c) {
    c = lower(c);
    return !(c >= u'a' && c <= u'z') && !(c >= u'0' && c <= u'9') &&
        c != u'_' && c != u'.' && c != u'-';
  };
  for (size_t i = 0; i < text.size(); ++i) {
    if (i && !delimiter(text[i - 1])) continue;
    size_t start = i;
    const bool sign = text[start] == u'-' || text[start] == u'+';
    if (sign && ++start == text.size()) continue;
    const auto first = lower(text[start]);
    if (first != u'i' && (first != u'n' || sign)) continue;
    const auto token = first == u'i' ? std::u16string_view(u"infinity") : u"nan";
    const auto end = start + token.size();
    if (end > text.size() || (end < text.size() && !delimiter(text[end]))) continue;
    size_t matched = 0;
    while (matched < token.size() && lower(text[start + matched]) == token[matched])
      ++matched;
    if (matched == token.size()) return true;
  }
  return false;
}

inline std::string translucentColor(uint32_t rgba) {
  char digits[32];
  const auto end = std::to_chars(digits, digits + sizeof(digits),
      double(rgba & 255) / 255, std::chars_format::fixed).ptr;
  return "rgba(" + std::to_string(rgba >> 24) + "," + std::to_string((rgba >> 16) & 255) +
      "," + std::to_string((rgba >> 8) & 255) + "," + std::string(digits, end) + ")";
}

}

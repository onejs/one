#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace peach {

// well-formed UTF-8 as the UTF-16 code units javascript indexes
inline std::u16string utf16(std::string_view text) {
  std::u16string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size();) {
    const auto byte = static_cast<unsigned char>(text[i]);
    const int extra = byte < 0x80 ? 0 : byte < 0xe0 ? 1 : byte < 0xf0 ? 2 : 3;
    char32_t point = extra == 0 ? byte : byte & (0x3f >> extra);
    for (int k = 1; k <= extra && i + k < text.size(); ++k)
      point = (point << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3f);
    i += extra + 1;
    if (point < 0x10000) {
      out.push_back(static_cast<char16_t>(point));
    } else {
      point -= 0x10000;
      out.push_back(static_cast<char16_t>(0xd800 + (point >> 10)));
      out.push_back(static_cast<char16_t>(0xdc00 + (point & 0x3ff)));
    }
  }
  return out;
}

// UTF-16 code units as UTF-8, an unpaired surrogate encoded as itself
inline std::string utf8(std::u16string_view text, bool* replacedUnpaired = nullptr) {
  std::string out;
  out.reserve(text.size());
  for (size_t i = 0; i < text.size(); ++i) {
    char32_t point = text[i];
    if (point >= 0xd800 && point < 0xdc00 && i + 1 < text.size() && text[i + 1] >= 0xdc00 &&
        text[i + 1] < 0xe000)
      point = 0x10000 + ((point - 0xd800) << 10) + (text[++i] - 0xdc00);
    else if (replacedUnpaired && point >= 0xd800 && point < 0xe000) {
      *replacedUnpaired = true;
      point = 0xfffd;
    }
    if (point < 0x80) {
      out.push_back(static_cast<char>(point));
    } else if (point < 0x800) {
      out.push_back(static_cast<char>(0xc0 | (point >> 6)));
      out.push_back(static_cast<char>(0x80 | (point & 0x3f)));
    } else if (point < 0x10000) {
      out.push_back(static_cast<char>(0xe0 | (point >> 12)));
      out.push_back(static_cast<char>(0x80 | ((point >> 6) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | (point & 0x3f)));
    } else {
      out.push_back(static_cast<char>(0xf0 | (point >> 18)));
      out.push_back(static_cast<char>(0x80 | ((point >> 12) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | ((point >> 6) & 0x3f)));
      out.push_back(static_cast<char>(0x80 | (point & 0x3f)));
    }
  }
  return out;
}

inline std::u16string_view readLengthPrefixedText(const char16_t*& cursor) {
  const uint32_t length = uint32_t(cursor[0]) | (uint32_t(cursor[1]) << 16);
  cursor += 2;
  if (length == UINT32_MAX) return {};
  const auto* start = cursor;
  cursor += length;
  return {start, length};
}

template<class Text>
inline bool betweenSurrogates(const Text& text, int at) {
  return at > 0 && at < static_cast<int>(text.size()) &&
         text[at - 1] >= 0xd800 && text[at - 1] <= 0xdbff &&
         text[at] >= 0xdc00 && text[at] <= 0xdfff;
}

struct Utf16Edit {
  int start, beforeEnd, afterEnd;
};

template<class Text>
inline Utf16Edit utf16Edit(const Text& before, const Text& after) {
  int start = 0;
  const int limit = std::min(before.size(), after.size());
  while (start < limit && before[start] == after[start]) ++start;
  if (betweenSurrogates(before, start) || betweenSurrogates(after, start)) --start;
  int beforeEnd = before.size(), afterEnd = after.size();
  while (beforeEnd > start && afterEnd > start && before[beforeEnd - 1] == after[afterEnd - 1]) {
    --beforeEnd;
    --afterEnd;
  }
  if (betweenSurrogates(before, beforeEnd)) ++beforeEnd;
  if (betweenSurrogates(after, afterEnd)) ++afterEnd;
  return {start, beforeEnd, afterEnd};
}

}  // namespace peach

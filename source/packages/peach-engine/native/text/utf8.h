#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace peach_core_impl {

inline bool validUtf8(const char* utf8, size_t len) {
  const auto* text = reinterpret_cast<const unsigned char*>(utf8);
  for (size_t index = 0; index < len;) {
    if (len - index >= sizeof(uint64_t)) {
      uint64_t word;
      std::memcpy(&word, text + index, sizeof(word));
      if (!(word & 0x8080808080808080ULL)) {
        index += sizeof(word);
        continue;
      }
    }
    const unsigned char lead = text[index];
    if (lead < 0x80) {
      ++index;
      continue;
    }
    const size_t size = (lead >> 5) == 6 ? 2 : (lead >> 4) == 14 ? 3 : (lead >> 3) == 30 ? 4 : 0;
    if (!size || size > len - index) return false;
    uint32_t point = lead & (0x7f >> size);
    for (size_t next = 1; next < size; ++next) {
      if ((text[index + next] & 0xc0) != 0x80) return false;
      point = point << 6 | (text[index + next] & 0x3f);
    }
    static constexpr uint32_t least[] = {0, 0, 0x80, 0x800, 0x10000};
    if (point < least[size] || point > 0x10ffff || (point >= 0xd800 && point <= 0xdfff)) return false;
    index += size;
  }
  return true;
}

}  // namespace peach_core_impl

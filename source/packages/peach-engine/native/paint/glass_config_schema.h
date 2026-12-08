#ifndef PEACH_PAINT_GLASS_CONFIG_SCHEMA_H_
#define PEACH_PAINT_GLASS_CONFIG_SCHEMA_H_

#include <string_view>
#include <vector>

namespace peach_glass_resolve {

inline std::vector<std::string_view> schemaParts(std::string_view text, char separator) {
  std::vector<std::string_view> parts;
  size_t start = 0;
  int depth = 0;
  for (size_t i = 0; i <= text.size(); ++i) {
    if (i < text.size() && text[i] == '{') ++depth;
    if (i < text.size() && text[i] == '}') --depth;
    if (i == text.size() || (text[i] == separator && !depth)) {
      if (i > start) parts.push_back(text.substr(start, i - start));
      start = i + 1;
    }
  }
  return parts;
}

}  // namespace peach_glass_resolve

#endif

#pragma once
#include "modules/skunicode/include/SkUnicode_icu.h"
#include "../text-data/icu-data.h"
#include <string>
#include <vector>

namespace peach_text {
inline std::vector<int> graphemeBoundaries(const std::u16string& text, int& status) {
  status = peach_text_require_utf16(text.data(), text.size());
  if (status) return {};
  static const auto unicode = SkUnicodes::ICU::Make();
  auto iterator = unicode->makeBreakIterator(SkUnicode::BreakType::kGraphemes);
  if (!iterator || !iterator->setText(text.data(), text.size())) { status = -1; return {}; }
  std::vector<int> result;
  for (int at = iterator->first(); !iterator->isDone(); at = iterator->next()) result.push_back(at);
  return result;
}
}

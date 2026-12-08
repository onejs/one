#pragma once

#include "word_fade.h"
#include <span>
#include <unordered_map>

namespace peach_text {

inline std::unordered_map<int, std::vector<WordFadeSpan>> wordFadeInk;

inline std::span<const WordFadeSpan> fadeInk(int slot) {
  if (!wordFadeInk.empty()) {
    const auto found = wordFadeInk.find(slot);
    if (found != wordFadeInk.end()) return found->second;
  }
  return {};
}

}  // namespace peach_text

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace peach_text {

struct WordFadeSpan {
  uint32_t start, end;  // utf-16
  double alpha;
};

class WordFade {
 public:
  void append(std::string_view text, size_t from, double time) {
    size_t cursor = 0;
    uint32_t offset = 0;
    while (cursor < from && cursor < text.size()) {
      const uint32_t point = nextPoint(text, cursor);
      offset += point > 0xffff ? 2 : 1;
    }
    double delay = 0;
    auto start = offset;
    bool inWord = false;
    const auto add = [&] {
      if (spans_.empty() || offset > spans_.back().end) {
        spans_.push_back({start, offset, time + delay});
        delay = std::min(delay + 16, 80.0);
      }
    };
    while (cursor < text.size()) {
      const uint32_t point = nextPoint(text, cursor);
      const bool space = whitespace(point);
      if (space && inWord) {
        add();
        start = offset;
      }
      offset += point > 0xffff ? 2 : 1;
      inWord = !space;
    }
    if (start < offset) add();
    if (spans_.size() > 64) spans_.erase(spans_.begin(), spans_.end() - 64);
  }

  void limit(size_t bytes) {
    if (bytes < bytes_) spans_.clear();
    bytes_ = bytes;
  }

  void prune(double time) {
    std::erase_if(spans_, [time](const Span& span) { return time >= span.start + duration; });
  }

  void sample(double time, std::vector<WordFadeSpan>& ink) const {
    ink.clear();
    for (const auto& span : spans_) {
      const uint32_t start = ink.empty() ? span.from : std::max(span.from, ink.back().end);
      const double remaining = 1 - std::clamp((time - span.start) / duration, 0.0, 1.0);
      ink.push_back({start, span.end, 1 - remaining * remaining * remaining});
    }
  }

 private:
  // paragraph records have already validated utf-8.
  static uint32_t nextPoint(std::string_view text, size_t& cursor) {
    const auto lead = static_cast<uint8_t>(text[cursor++]);
    if (lead < 0x80) return lead;
    const unsigned continuation = lead >= 0xf0 ? 3 : lead >= 0xe0 ? 2 : 1;
    uint32_t point = lead & (0x3f >> continuation);
    for (unsigned index = 0; index < continuation; ++index)
      point = (point << 6) | (static_cast<uint8_t>(text[cursor++]) & 0x3f);
    return point;
  }

  // Foundation whitespaceAndNewlineCharacterSet (Unicode Z*, tab and newline controls).
  static bool whitespace(uint32_t c) {
    return (c >= 0x09 && c <= 0x0d) || c == 0x20 || c == 0x85 || c == 0xa0 ||
        c == 0x1680 || (c >= 0x2000 && c <= 0x200b) || c == 0x2028 || c == 0x2029 ||
        c == 0x202f || c == 0x205f || c == 0x3000;
  }

  struct Span {
    uint32_t from, end;
    double start;
  };
  static constexpr double duration = 240;
  std::vector<Span> spans_;
  size_t bytes_ = 0;
};

}  // namespace peach_text

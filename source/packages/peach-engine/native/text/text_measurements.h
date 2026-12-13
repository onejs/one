#pragma once
#include <cstdint>
#include <functional>
#include <list>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace peach_text {
using TextWidth = std::function<double(const std::u16string&)>;
using TextSegments = std::function<std::vector<std::u16string>(const std::u16string&)>;
struct TailTruncation { bool fits; double width; std::u16string prefix; double kern = 0; };
struct TextTightening { double tracking, spaceReduction, leadingSpacing; };
class TextWidthCache {
 public:
  void clear();
  void reset(uintptr_t provider, const std::u16string& state);
  void reset(uintptr_t provider, uint64_t gen0, uint64_t gen1);
  double measure(const std::u16string& style, const std::u16string& text,
      const TextWidth& shape, const std::function<double()>& misses);
 private:
  uintptr_t provider_ = 0;
  std::u16string state_;
  uint64_t gen0_ = 0, gen1_ = 0;
  bool numericState_ = false;
  std::unordered_map<std::u16string, double> widths_;
  std::list<std::u16string> order_;
};
std::u16string tailCandidate(const std::u16string& prefix, const std::u16string& token);
std::u16string headCandidate(const std::u16string& suffix, const std::u16string& token);
std::u16string middleCandidate(const std::u16string& text, int start, int end, const std::u16string& token);
int middleKeepStart(int keep, bool even);
double singleLineClipOffset(int align, bool rtl, double content, double line);
TailTruncation truncateTail(const std::u16string& text, double maximum, const TextWidth& width,
    const TextSegments& segment, std::optional<double> untruncated);
std::u16string ellipsizeText(const std::u16string& text, double maximum, const std::string& mode,
    bool even, const TextWidth& width, std::optional<double> untruncated, size_t hint = 0,
    bool knownOverflow = false);
TextTightening tightenText(const std::vector<std::u16string>& segments, double overflow, double limit);
double tighteningSpacingAt(const std::vector<std::u16string>& segments, size_t index, double tracking, double spaceReduction);
}

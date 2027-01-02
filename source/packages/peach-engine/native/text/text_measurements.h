#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_text {
using TextWidth = std::function<double(const std::u16string&)>;
using TextSegments = std::function<std::vector<std::u16string>(const std::u16string&)>;
struct TailTruncation { bool fits; double width; std::u16string prefix; double kern = 0; };
struct TextTightening { double tracking, spaceReduction, leadingSpacing; };

constexpr size_t kCacheMaximum = 8192, kCacheEvict = 4096;
template<class Value>
struct MeasureCache {
  MeasureCache() = default;
  MeasureCache(const MeasureCache&) = delete;
  MeasureCache& operator=(const MeasureCache&) = delete;

  std::unordered_map<std::u16string, Value> values;
  // rehash preserves pointers to the map's keys
  std::vector<const std::u16string*> order;
  void clear() {
    order.clear();
    values.clear();
  }
  void put(auto&& key, Value cached) {
    const auto [entry, inserted] =
        values.insert_or_assign(std::forward<decltype(key)>(key), std::move(cached));
    if (!inserted) return;
    if (order.size() == kCacheMaximum) {
      for (size_t i = 0; i < kCacheEvict; ++i) values.erase(*order[i]);
      order.erase(order.begin(), order.begin() + kCacheEvict);
    }
    order.push_back(&entry->first);
  }
};

class TextWidthCache {
 public:
  void clear() { widths_.clear(); }
  void reset(uintptr_t provider, uint64_t gen0, uint64_t gen1);
  double measure(const std::u16string& style, const std::u16string& text,
      const TextWidth& shape, const std::function<double()>& misses);
 private:
  uintptr_t provider_ = 0;
  uint64_t gen0_ = 0, gen1_ = 0;
  MeasureCache<double> widths_;
};
std::u16string tailCandidate(const std::u16string& prefix, const std::u16string& token);
std::u16string headCandidate(const std::u16string& suffix, const std::u16string& token);
std::u16string middleCandidate(const std::u16string& text, int start, int end, const std::u16string& token);
int middleKeepStart(int keep, bool even);
// the paragraph program uses skparagraph's direction and alignment codes
constexpr std::optional<uint32_t> paragraphDirection(int writingDirection) {
  if (writingDirection == 2) return 0;
  if (writingDirection == 1) return 1;
  return std::nullopt;
}
constexpr uint32_t paragraphAlignment(int textAlign, std::optional<uint32_t> direction) {
  if (textAlign >= 1 && textAlign <= 6) return textAlign - 1;
  return textAlign == 0 || direction ? 4 : 0;
}
constexpr int physicalTextAlignment(int align, bool rtl) {
  if (align == 4) return rtl ? 1 : 0;
  if (align == 5) return rtl ? 0 : 1;
  return align;
}
double singleLineClipOffset(int align, bool rtl, double content, double line);
TailTruncation truncateTail(const std::u16string& text, double maximum, const TextWidth& width,
    const TextSegments& segment, std::optional<double> untruncated);
std::u16string ellipsizeText(const std::u16string& text, double maximum, const std::string& mode,
    bool even, const TextWidth& width, std::optional<double> untruncated, size_t hint = 0,
    bool knownOverflow = false, size_t minimumKept = 0);
TextTightening tightenText(const std::vector<std::u16string>& segments, double overflow, double limit);
double tighteningSpacingAt(const std::vector<std::u16string>& segments, size_t index, double tracking, double spaceReduction);
}

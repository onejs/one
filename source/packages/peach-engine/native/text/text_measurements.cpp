#include "text_measurements.h"
#include "text_whitespace.h"
#include <algorithm>
#include <cmath>
#include <map>

namespace peach_text {
namespace {
std::u16string trimEnd(const std::u16string& text) {
  size_t end = text.size();
  while (end && textWhitespace(text[end - 1])) --end;
  return text.substr(0, end);
}
std::u16string trimStart(const std::u16string& text) {
  size_t start = 0;
  while (start < text.size() && textWhitespace(text[start])) ++start;
  return text.substr(start);
}
bool whitespace(const std::u16string& text) {
  return !text.empty() && std::all_of(text.begin(), text.end(), textWhitespace);
}
std::u16string join(const std::vector<std::u16string>& parts, size_t end) {
  std::u16string text;
  for (size_t i = 0; i < end; ++i) text += parts[i];
  return text;
}
}
void TextWidthCache::clear() { widths_.clear(); order_.clear(); }
void TextWidthCache::reset(uintptr_t provider, const std::u16string& state) {
  if (provider_ == provider && state_ == state) return;
  clear(); provider_ = provider; state_ = state;
}
double TextWidthCache::measure(const std::u16string& style, const std::u16string& text,
    const TextWidth& shape, const std::function<double()>& misses) {
  const auto key = style + u'\x01' + text;
  const auto cached = widths_.find(key);
  if (cached != widths_.end()) return cached->second;
  const auto before = misses();
  const auto width = shape(text);
  if (misses() != before) return width;
  if (widths_.size() >= 8192) for (size_t i = 0; i < 4096; ++i) {
    widths_.erase(order_.front()); order_.pop_front();
  }
  widths_.emplace(key, width); order_.push_back(key);
  return width;
}
std::u16string tailCandidate(const std::u16string& prefix, const std::u16string& token) { return trimEnd(prefix) + token; }
std::u16string headCandidate(const std::u16string& suffix, const std::u16string& token) { return token + trimStart(suffix); }
std::u16string middleCandidate(const std::u16string& text, int start, int end, const std::u16string& token) {
  const auto prefix = trimEnd(text.substr(0, std::min<size_t>(text.size(), std::max(0, start))));
  if (end <= 0) return prefix + token;
  int64_t offset = static_cast<int64_t>(text.size()) - end;
  if (offset < 0) offset = std::max<int64_t>(0, text.size() + offset);
  const auto suffix = trimStart(text.substr(offset));
  return prefix + token + suffix;
}
int middleKeepStart(int keep, bool even) { return std::max(0, static_cast<int>(std::floor((keep - (even ? 0 : 1)) / 2.0))); }
double singleLineClipOffset(int align, bool rtl, double content, double line) {
  const double remaining = content - line;
  if (align == 2) return remaining / 2;
  if (align == 1) return remaining;
  if (align == 5) return rtl ? 0 : remaining;
  return align == 4 && rtl ? remaining : 0;
}
TailTruncation truncateTail(const std::u16string& text, double maximum, const TextWidth& shape,
    const TextSegments& segment, std::optional<double> untruncated) {
  const auto measure = [&](const std::u16string& value) {
    return value == text && untruncated ? *untruncated : value.empty() ? 0 : shape(value);
  };
  const auto full = measure(text);
  if (full <= maximum) return {true, full, {}};
  const auto token = measure(u"\u2026");
  const auto parts = segment(text);
  const auto prefixOf = [&](size_t count) { return trimEnd(join(parts, count)); };
  std::map<size_t, TailTruncation> exacts;
  const auto exact = [&](size_t count) {
    const auto known = exacts.find(count);
    if (known != exacts.end()) return known->second;
    const auto prefix = prefixOf(count);
    size_t kept = count;
    while (kept && whitespace(parts[kept - 1])) --kept;
    if (join(parts, kept) != prefix) kept = segment(prefix).size();
    const double kern = !kept || kept >= parts.size() ? 0 :
        measure(parts[kept - 1] + parts[kept] + u'x') - measure(parts[kept] + u'x') - measure(parts[kept - 1]);
    TailTruncation result{false, measure(prefix) + kern + token, prefix, kern};
    exacts.emplace(count, result);
    return result;
  };
  int64_t low = 1, high = static_cast<int64_t>(parts.size()) - 1;
  size_t count = 0;
  while (low <= high) {
    const size_t middle = (low + high) / 2;
    if (measure(prefixOf(middle)) + token <= maximum) { count = middle; low = middle + 1; }
    else high = middle - 1;
  }
  if (count + 1 < parts.size() && exact(count + 1).width <= maximum) ++count;
  while (count && exact(count).width > maximum) --count;
  return exact(count);
}
std::u16string ellipsizeText(const std::u16string& text, double maximum, const std::string& mode,
    bool even, const TextWidth& shape, std::optional<double> untruncated) {
  const auto full = untruncated ? *untruncated : shape(text);
  if (full <= maximum || mode == "clip") return text;
  if (mode == "head") {
    size_t low = 0, high = text.size(), best = text.size();
    while (low < high) {
      const auto middle = (low + high) / 2;
      if (shape(headCandidate(text.substr(middle), u"\u2026")) <= maximum) { best = middle; high = middle; }
      else low = middle + 1;
    }
    return best >= text.size() ? u"\u2026" : headCandidate(text.substr(best), u"\u2026");
  }
  int64_t low = 0, high = text.size();
  size_t best = 0;
  while (low <= high) {
    const size_t middle = (low + high) / 2;
    const auto start = middleKeepStart(middle, even);
    const auto candidate = mode == "tail" ? middle < text.size() ? tailCandidate(text.substr(0, middle), u"\u2026") : text :
        middleCandidate(text, start, middle - start, u"\u2026");
    if (shape(candidate) <= maximum) { best = middle; low = middle + 1; }
    else high = static_cast<int64_t>(middle) - 1;
  }
  if (mode == "tail") return best >= text.size() ? text : tailCandidate(text.substr(0, best), u"\u2026");
  if (!best) return u"\u2026";
  const auto start = middleKeepStart(best, even);
  return middleCandidate(text, start, best - start, u"\u2026");
}
double tighteningSpacingAt(const std::vector<std::u16string>& segments, size_t index, double tracking, double reduction) {
  const auto space = [&](size_t at) { return at < segments.size() && whitespace(segments[at]); };
  if (index + 1 == segments.size() || (!space(index) && space(index + 1))) return 0;
  if (space(index)) return -reduction + tracking / 2;
  if (!space(index + 1) && space(index + 2)) return tracking * 1.5;
  return tracking;
}
TextTightening tightenText(const std::vector<std::u16string>& segments, double overflow, double limit) {
  const double spaces = std::count_if(segments.begin(), segments.end(), whitespace);
  const double reduction = spaces > 0 ? std::min(limit, overflow / spaces) : 0;
  const double gaps = std::max(0.0, segments.size() - spaces - 1);
  const double tracking = gaps > 0 ? -std::min(limit, (overflow - reduction * spaces) / gaps) : 0;
  return {tracking, reduction, tighteningSpacingAt(segments, 0, tracking, reduction)};
}
}

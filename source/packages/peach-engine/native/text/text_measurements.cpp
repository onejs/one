#include "text_measurements.h"
#include "grapheme_boundaries.h"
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
bool isSimpleAscii(const std::u16string& text) {
  for (size_t i = 0; i < text.size(); ++i) {
    const char16_t ch = text[i];
    if (ch >= 0x80) return false;
    if (ch == u'\r' && i + 1 < text.size() && text[i + 1] == u'\n') return false;
  }
  return true;
}
std::vector<int> fallbackBoundaries(const std::u16string& text) {
  std::vector<int> out;
  out.reserve(text.size() + 1);
  out.push_back(0);
  for (size_t i = 0; i < text.size();) {
    size_t next = i + 1;
    if (text[i] == u'\r' && next < text.size() && text[next] == u'\n') {
      ++next;
    } else if (text[i] >= 0xD800 && text[i] <= 0xDBFF && next < text.size() &&
               text[next] >= 0xDC00 && text[next] <= 0xDFFF) {
      ++next;
    }
    out.push_back(static_cast<int>(next));
    i = next;
  }
  return out;
}
std::u16string join(const std::vector<std::u16string>& parts, size_t end) {
  std::u16string text;
  for (size_t i = 0; i < end; ++i) text += parts[i];
  return text;
}
}
void TextWidthCache::clear() { widths_.clear(); order_.clear(); }
void TextWidthCache::reset(uintptr_t provider, const std::u16string& state) {
  if (!numericState_ && provider_ == provider && state_ == state) return;
  clear(); provider_ = provider; state_ = state; numericState_ = false;
}
void TextWidthCache::reset(uintptr_t provider, uint64_t gen0, uint64_t gen1) {
  if (numericState_ && provider_ == provider && gen0_ == gen0 && gen1_ == gen1) return;
  clear(); provider_ = provider; gen0_ = gen0; gen1_ = gen1; numericState_ = true; state_.clear();
}
double TextWidthCache::measure(const std::u16string& style, const std::u16string& text,
    const TextWidth& shape, const std::function<double()>& misses) {
  const auto key = style + u'\x01' + text;
  const auto cached = widths_.find(key);
  if (cached != widths_.end()) return cached->second;
  const auto before = misses();
  const auto width = shape(text);
  if (misses() != before) return width;
  if (widths_.size() >= 8192) for (size_t i = 0; i < 4096 && !order_.empty(); ++i) {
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
  const size_t offset = static_cast<size_t>(std::max<int64_t>(0, static_cast<int64_t>(text.size()) - end));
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
  if (!std::isfinite(maximum) || !std::isfinite(full) || full <= maximum) return {true, full, {}};
  const auto token = measure(u"\u2026");
  const auto parts = segment(text);
  if (parts.empty()) return {true, full, {}};
  // swiftui clips a lone character, and any text in a box narrower than its ellipsis.
  if (parts.size() == 1 || token > maximum) return {true, maximum, {}};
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
  const double target = maximum - token;
  if (std::isfinite(full) && std::isfinite(target) && full > 0 && target > 0 && high - low > 4) {
    const double ratio = std::clamp(target / full, 0.0, 1.0);
    const int64_t est = std::clamp<int64_t>(
        static_cast<int64_t>(std::llround(static_cast<double>(parts.size()) * ratio)),
        low, high);
    if (measure(prefixOf(static_cast<size_t>(est))) + token <= maximum) {
      count = static_cast<size_t>(est);
      low = est + 1;
      const int64_t hiProbe = std::min(high, est + 4);
      if (hiProbe >= low) {
        if (measure(prefixOf(static_cast<size_t>(hiProbe))) + token <= maximum) {
          count = static_cast<size_t>(hiProbe);
          low = hiProbe + 1;
        } else {
          high = hiProbe - 1;
        }
      }
    } else {
      high = est - 1;
      const int64_t loProbe = std::max(low, est - 4);
      if (loProbe <= high) {
        if (measure(prefixOf(static_cast<size_t>(loProbe))) + token <= maximum) {
          count = static_cast<size_t>(loProbe);
          low = loProbe + 1;
        } else {
          high = loProbe - 1;
        }
      }
    }
  }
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
    bool even, const TextWidth& shape, std::optional<double> untruncated, size_t hint,
    bool knownOverflow) {
  if (text.empty() || mode == "clip" || !std::isfinite(maximum)) return text;
  double full = 0;
  if (!knownOverflow) {
    full = untruncated ? *untruncated : shape(text);
    if (!std::isfinite(full) || full <= maximum) return text;
  } else if (untruncated) {
    full = *untruncated;
  }
  std::vector<int> boundaries;
  if (!isSimpleAscii(text)) {
    int status = 0;
    boundaries = graphemeBoundaries(text, status);
    if (status != 0 || boundaries.size() < 2) boundaries = fallbackBoundaries(text);
  }
  const size_t count = boundaries.empty() ? text.size() : boundaries.size() - 1;
  const auto cut = [&](size_t index) -> size_t {
    if (boundaries.empty()) return index;
    return static_cast<size_t>(boundaries[std::min(index, count)]);
  };
  if (mode == "head") {
    size_t low = 0, high = count, best = count;
    if (std::isfinite(full) && std::isfinite(maximum) && full > 0 && maximum > 0 && high > 6) {
      const double ratio = std::clamp(maximum / full, 0.0, 1.0);
      const size_t keep = std::clamp<size_t>(
          static_cast<size_t>(std::llround(static_cast<double>(count) * ratio)),
          1, count - 1);
      const size_t est = count - keep;
      if (shape(headCandidate(text.substr(cut(est)), u"\u2026")) <= maximum) {
        best = est;
        high = est;
        const size_t loProbe = est > 4 ? est - 4 : 0;
        if (loProbe < high) {
          if (shape(headCandidate(text.substr(cut(loProbe)), u"\u2026")) <= maximum) {
            best = loProbe;
            high = loProbe;
          } else {
            low = loProbe + 1;
          }
        }
      } else {
        low = est + 1;
        const size_t hiProbe = std::min(high, est + 4);
        if (hiProbe > low && hiProbe < high) {
          if (shape(headCandidate(text.substr(cut(hiProbe)), u"\u2026")) <= maximum) {
            best = hiProbe;
            high = hiProbe;
          } else {
            low = hiProbe + 1;
          }
        }
      }
    }
    while (low < high) {
      const auto middle = (low + high) / 2;
      if (shape(headCandidate(text.substr(cut(middle)), u"\u2026")) <= maximum) { best = middle; high = middle; }
      else low = middle + 1;
    }
    return best >= count ? u"\u2026" : headCandidate(text.substr(cut(best)), u"\u2026");
  }
  const auto candidateAt = [&](size_t middle) {
    if (mode == "tail") {
      return middle < count ? tailCandidate(text.substr(0, cut(middle)), u"\u2026") : text;
    }
    const auto start = middleKeepStart(static_cast<int>(middle), even);
    const auto end = static_cast<int>(middle) - start;
    const size_t prefixEnd = cut(static_cast<size_t>(start));
    const size_t tailKeep = static_cast<size_t>(std::max(0, end));
    const size_t suffixStart = cut(tailKeep <= count ? count - tailKeep : 0);
    return middleCandidate(text, static_cast<int>(prefixEnd),
                           static_cast<int>(text.size() - suffixStart), u"\u2026");
  };
  int64_t low = 0, high = static_cast<int64_t>(count);
  size_t best = 0;
  int64_t est = -1;
  if (hint > 0 && hint < text.size() && count > 1) {
    if (boundaries.empty()) {
      est = static_cast<int64_t>(hint);
    } else {
      const auto it = std::upper_bound(boundaries.begin(), boundaries.end(), static_cast<int>(hint));
      const size_t idx = it == boundaries.begin() ? 0 : static_cast<size_t>(it - boundaries.begin() - 1);
      est = std::clamp<int64_t>(static_cast<int64_t>(idx), 1, high - 1);
    }
  } else if (std::isfinite(full) && std::isfinite(maximum) && full > 0 && maximum > 0 && high > 6) {
    const double ratio = std::clamp(maximum / full, 0.0, 1.0);
    est = std::clamp<int64_t>(
        static_cast<int64_t>(std::llround(static_cast<double>(count) * ratio)),
        1, high - 1);
  }
  if (est >= low && est <= high && high - low > 4) {
    if (shape(candidateAt(static_cast<size_t>(est))) <= maximum) {
      best = static_cast<size_t>(est);
      low = est + 1;
      for (int64_t step = 4; low <= high; step *= 2) {
        const int64_t hiProbe = std::min(high, est + step);
        if (shape(candidateAt(static_cast<size_t>(hiProbe))) <= maximum) {
          best = static_cast<size_t>(hiProbe);
          low = hiProbe + 1;
          if (hiProbe == high) break;
        } else {
          high = hiProbe - 1;
          break;
        }
      }
    } else {
      high = est - 1;
      const int64_t loProbe = std::max(low, est - 6);
      if (loProbe <= high) {
        if (shape(candidateAt(static_cast<size_t>(loProbe))) <= maximum) {
          best = static_cast<size_t>(loProbe);
          low = loProbe + 1;
        } else {
          high = loProbe - 1;
        }
      }
    }
  }
  while (low <= high) {
    const size_t middle = (low + high) / 2;
    if (shape(candidateAt(middle)) <= maximum) { best = middle; low = middle + 1; }
    else high = static_cast<int64_t>(middle) - 1;
  }
  if (mode == "tail") return best >= count ? text : tailCandidate(text.substr(0, cut(best)), u"\u2026");
  if (!best) return u"\u2026";
  const auto start = middleKeepStart(static_cast<int>(best), even);
  const auto end = static_cast<int>(best) - start;
  const size_t prefixEnd = cut(static_cast<size_t>(start));
  const size_t tailKeep = static_cast<size_t>(std::max(0, end));
  const size_t suffixStart = cut(tailKeep <= count ? count - tailKeep : 0);
  return middleCandidate(text, static_cast<int>(prefixEnd),
                         static_cast<int>(text.size() - suffixStart), u"\u2026");
}
double tighteningSpacingAt(const std::vector<std::u16string>& segments, size_t index, double tracking, double reduction) {
  const auto space = [&](size_t at) { return at < segments.size() && whitespace(segments[at]); };
  if (segments.empty() || index + 1 >= segments.size() || (!space(index) && space(index + 1))) return 0;
  if (space(index)) return -reduction + tracking / 2;
  if (!space(index + 1) && space(index + 2)) return tracking * 1.5;
  return tracking;
}
TextTightening tightenText(const std::vector<std::u16string>& segments, double overflow, double limit) {
  if (!std::isfinite(overflow) || !std::isfinite(limit) || overflow <= 0 || limit <= 0)
    return {0, 0, 0};
  const double spaces = std::count_if(segments.begin(), segments.end(), whitespace);
  const double reduction = spaces > 0 ? std::min(limit, overflow / spaces) : 0;
  const double gaps = std::max(0.0, segments.size() - spaces - 1);
  const double remainingOverflow = std::max(0.0, overflow - reduction * spaces);
  const double tracking = gaps > 0 ? -std::min(limit, remainingOverflow / gaps) : 0;
  return {tracking, reduction, tighteningSpacingAt(segments, 0, tracking, reduction)};
}
}

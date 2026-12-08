#include "inline_alignment.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

namespace peach_inline {

bool parseVerticalAlign(std::string_view text, VerticalAlign& align, double& value) {
  const auto space = [](char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
  };
  while (!text.empty() && space(text.front())) text.remove_prefix(1);
  while (!text.empty() && space(text.back())) text.remove_suffix(1);
  std::string token(text);
  for (char& c : token) if (c >= 'A' && c <= 'Z') c += 'a' - 'A';
  constexpr std::string_view keywords[] = {
      "baseline", "sub", "super", "middle", "text-top", "text-bottom", "top", "bottom"};
  for (size_t i = 0; i < std::size(keywords); ++i) if (token == keywords[i]) {
    align = static_cast<VerticalAlign>(i);
    value = 0;
    return true;
  }
  VerticalAlign kind = VerticalAlign::length;
  bool unit = false;
  if (!token.empty() && token.back() == '%') {
    token.pop_back();
    kind = VerticalAlign::percent;
    unit = true;
  } else if (token.size() >= 2 && token.compare(token.size() - 2, 2, "px") == 0) {
    token.resize(token.size() - 2);
    unit = true;
  }
  size_t at = 0;
  if (at < token.size() && (token[at] == '+' || token[at] == '-')) ++at;
  const size_t integer = at;
  while (at < token.size() && token[at] >= '0' && token[at] <= '9') ++at;
  bool digits = at != integer;
  if (at < token.size() && token[at] == '.') {
    const size_t fraction = ++at;
    while (at < token.size() && token[at] >= '0' && token[at] <= '9') ++at;
    if (at == fraction) return false;
    digits = true;
  }
  if (!digits) return false;
  if (at < token.size() && token[at] == 'e') {
    ++at;
    if (at < token.size() && (token[at] == '+' || token[at] == '-')) ++at;
    const size_t exponent = at;
    while (at < token.size() && token[at] >= '0' && token[at] <= '9') ++at;
    if (at == exponent) return false;
  }
  if (at != token.size()) return false;
  const double parsed = std::strtod(token.c_str(), nullptr);
  if (!std::isfinite(parsed) || (!unit && parsed != 0)) return false;
  align = kind;
  value = parsed;
  return true;
}

LineAlignment alignLine(std::span<const AlignmentBox> boxes,
                        std::span<const uint8_t> active, bool positions) {
  const size_t count = boxes.size();
  bool shifted = false;
  AlignmentExtent plain = boxes[0].extent;
  for (size_t i = 1; i < count; ++i) if (active[i]) {
    shifted |= boxes[i].align != VerticalAlign::baseline;
    plain.above = std::max(plain.above, boxes[i].extent.above);
    plain.below = std::max(plain.below, boxes[i].extent.below);
  }
  if (!shifted) return {plain, {}};
  std::vector<AlignmentExtent> metrics(count);
  std::vector<uint8_t> valid(active.begin(), active.end());
  std::vector<int32_t> group(count), head(count, -1), next(count, -1);
  std::vector<double> shifts(count);
  for (size_t i = 0; i < count; ++i) {
    metrics[i] = boxes[i].extent;
    if (!i) continue;
    const bool aligned = boxes[i].align == VerticalAlign::top || boxes[i].align == VerticalAlign::bottom;
    group[i] = aligned ? static_cast<int32_t>(i) : group[boxes[i].parent];
  }
  // css2 10.8.1; blink inline_box_state.cc queues top/bottom at the nearest aligned ancestor
  for (size_t i = count; i-- > 1;) {
    if (!active[i] || (boxes[i].align != VerticalAlign::top && boxes[i].align != VerticalAlign::bottom)) continue;
    const int32_t target = group[boxes[i].parent];
    next[i] = head[target];
    head[target] = static_cast<int32_t>(i);
  }
  const auto unite = [&](int32_t target, AlignmentExtent child, double shift) {
    child.above -= shift;
    child.below += shift;
    if (!valid[target]) {
      metrics[target] = child;
      valid[target] = 1;
    } else {
      metrics[target].above = std::max(metrics[target].above, child.above);
      metrics[target].below = std::max(metrics[target].below, child.below);
    }
  };
  for (size_t i = count; i-- > 0;) {
    if (!valid[i]) continue;
    if (head[i] >= 0) {
      const AlignmentExtent own = metrics[i];
      AlignmentExtent maximum = own;
      for (int32_t child = head[i]; child >= 0; child = next[child]) {
        const double height = metrics[child].above + metrics[child].below;
        if (height > maximum.above + maximum.below)
          maximum = boxes[child].align == VerticalAlign::top
              ? AlignmentExtent{own.above, height - own.above}
              : AlignmentExtent{height - own.below, own.below};
      }
      for (int32_t child = head[i]; child >= 0; child = next[child]) {
        shifts[child] = boxes[child].align == VerticalAlign::top
            ? metrics[child].above - maximum.above : maximum.below - metrics[child].below;
        unite(static_cast<int32_t>(i), metrics[child], shifts[child]);
      }
    }
    if (!i || boxes[i].align == VerticalAlign::top || boxes[i].align == VerticalAlign::bottom) continue;
    const AlignmentBox& parent = boxes[boxes[i].parent];
    switch (boxes[i].align) {
      case VerticalAlign::sub: shifts[i] = std::floor(parent.fontSize * 64 / 5) / 64 + 1; break;
      case VerticalAlign::super: shifts[i] = -std::floor(parent.fontSize * 64 / 3) / 64 - 1; break;
      case VerticalAlign::middle:
        shifts[i] = (metrics[i].above - metrics[i].below) / 2 - std::round(parent.xHeight * 32) / 64;
        break;
      case VerticalAlign::textTop: shifts[i] = metrics[i].above - parent.ascent; break;
      case VerticalAlign::textBottom: shifts[i] = parent.descent - metrics[i].below; break;
      case VerticalAlign::length: shifts[i] = -boxes[i].value; break;
      case VerticalAlign::percent:
        shifts[i] = -std::round(boxes[i].value * boxes[i].lineHeight / 100 * 64) / 64;
        break;
      default: break;
    }
    unite(boxes[i].parent, metrics[i], shifts[i]);
  }
  if (positions) {
    for (size_t i = 1; i < count; ++i) shifts[i] += shifts[boxes[i].parent];
  } else shifts.clear();
  return {metrics[0], std::move(shifts)};
}

}

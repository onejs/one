#include "value_scroll.h"

#include <algorithm>

#include "../../input/touch_action.h"

namespace peach::css {
namespace {

bool word(ValueView value, std::string_view expected) {
  return value.size() == 1 && value.front().kind == ValueTokenKind::Ident && cssEqual(value.front().text, expected);
}

std::span<const unsigned> physicalEdges(std::string_view side, bool rtl) {
  static constexpr std::array<unsigned, 4> all{0, 1, 2, 3};
  static constexpr std::array<unsigned, 2> block{0, 2}, inlineLtr{3, 1}, inlineRtl{1, 3};
  if (side.empty()) return all;
  if (side == "-block") return block;
  if (side == "-inline") return rtl ? inlineRtl : inlineLtr;
  if (side == "-block-start" || side == "-top") return std::span(all).subspan(0, 1);
  if (side == "-right" || (rtl ? side == "-inline-start" : side == "-inline-end")) return std::span(all).subspan(1, 1);
  if (side == "-block-end" || side == "-bottom") return std::span(all).subspan(2, 1);
  if (side == "-left" || (rtl ? side == "-inline-end" : side == "-inline-start")) return std::span(all).subspan(3, 1);
  return {};
}

}  // namespace

bool applyScrollPresentation(ScrollPresentation& scroll, const ScrollPresentation* parent,
                             std::string_view name, ValueView value) {
  const ScrollPresentation initial;
  const auto& source = parent && word(value, "inherit") ? *parent : initial;
  const bool reset = value.empty() || word(value, "initial") || word(value, "unset") || word(value, "inherit");
  if (name == "overflow-anchor") {
    if (reset) scroll.overflowAnchor = source.overflowAnchor;
    else if (word(value, "auto") || word(value, "none"))
      scroll.overflowAnchor = word(value, "auto");
    else return false;
    return true;
  }
  if (name == "scrollbar-width") {
    using Width = ScrollPresentation::ScrollbarWidth;
    if (reset) scroll.scrollbarWidth = source.scrollbarWidth;
    else if (word(value, "auto")) scroll.scrollbarWidth = Width::Auto;
    else if (word(value, "thin")) scroll.scrollbarWidth = Width::Thin;
    else if (word(value, "none")) scroll.scrollbarWidth = Width::None;
    else return false;
    return true;
  }
  const bool x = name == "overscroll-behavior" || name == "overscroll-behavior-x";
  const bool y = name == "overscroll-behavior" || name == "overscroll-behavior-y";
  if (!x && !y) return false;
  auto axes = source.overscroll;
  if (!reset) {
    const auto parts = valueTerms(value);
    if (parts.empty() || parts.size() > (x && y ? 2 : 1)) return false;
    using Overscroll = ScrollPresentation::Overscroll;
    const auto parse = [](ValueView part) -> std::optional<Overscroll> {
      if (word(part, "auto")) return Overscroll::Auto;
      if (word(part, "contain")) return Overscroll::Contain;
      if (word(part, "none")) return Overscroll::None;
      return {};
    };
    const auto first = parse(parts.front()), last = parse(parts.back());
    if (!first || !last) return false;
    axes = {*first, *last};
  }
  if (x) scroll.overscroll[0] = axes[0];
  if (y) scroll.overscroll[1] = axes[1];
  return true;
}

std::array<double, 17> ScrollSnap::offsets() const {
  std::array<double, 17> result{double(axes), double(mandatory), double(align[0]), double(align[1]), double(stop)};
  std::copy(padding.begin(), padding.end(), result.begin() + 5);
  std::copy(paddingFraction.begin(), paddingFraction.end(), result.begin() + 9);
  std::copy(margin.begin(), margin.end(), result.begin() + 13);
  return result;
}

std::optional<uint8_t> touchAction(ValueView value) {
  namespace bits = input::touch_action;
  if (word(value, "auto")) return bits::kAuto;
  if (word(value, "none")) return 0;
  if (word(value, "manipulation")) return bits::kAuto;
  const auto parts = valueTerms(value);
  if (parts.empty() || parts.size() > 3) return {};
  constexpr std::pair<std::string_view, uint8_t> keywords[]{
    {"pan-x", bits::kPanX}, {"pan-left", bits::kPanLeft}, {"pan-right", bits::kPanRight},
    {"pan-y", bits::kPanY}, {"pan-up", bits::kPanUp}, {"pan-down", bits::kPanDown},
    {"pinch-zoom", bits::kPinchZoom}};
  uint8_t result = 0, groups = 0;
  for (const auto part : parts) {
    const auto* found = std::find_if(std::begin(keywords), std::end(keywords),
                                     [&](const auto& keyword) { return word(part, keyword.first); });
    if (found == std::end(keywords)) return {};
    // one value from each of the x, y and pinch-zoom groups
    const uint8_t group = found->second & bits::kPanX ? 1 : found->second & bits::kPanY ? 2 : 4;
    if (groups & group) return {};
    groups |= group;
    result |= found->second;
  }
  return result;
}

bool applyScrollSnap(std::optional<ScrollSnap>& snap, const ScrollSnap* parent, std::string_view name,
                     ValueView value, const LengthContext& lengths, uint32_t& reads,
                     bool rtl, bool inlineNumber) {
  const bool inherit = word(value, "inherit");
  const bool reset = inherit || value.empty() || word(value, "initial") || word(value, "unset");
  const ScrollSnap defaults;
  const auto& source = inherit && parent ? *parent : defaults;
  const auto current = [&]() -> ScrollSnap& {
    if (!snap) snap.emplace();
    return *snap;
  };
  const auto parts = valueTerms(value);
  if (name == "scroll-snap-type") {
    if (reset) {
      current().axes = source.axes;
      current().mandatory = source.mandatory;
      return true;
    }
    if (parts.empty() || parts.size() > 2) return false;
    constexpr std::array<std::string_view, 6> names{"none", "x", "y", "both", "inline", "block"};
    auto found = std::find_if(names.begin(), names.end(), [&](auto name) { return word(parts.front(), name); });
    if (found == names.end() || (parts.size() == 2 && (found == names.begin() ||
        (!word(parts[1], "mandatory") && !word(parts[1], "proximity"))))) return false;
    const auto axis = found - names.begin();
    current().axes = axis > 3 ? axis - 3 : axis;
    current().mandatory = parts.size() == 2 && word(parts[1], "mandatory");
    return true;
  }
  if (name == "scroll-snap-align") {
    if (reset) {
      current().align = source.align;
      return true;
    }
    if (parts.empty() || parts.size() > 2) return false;
    constexpr std::array<std::string_view, 4> names{"none", "start", "center", "end"};
    const auto align = [&](ValueView part) -> std::optional<uint8_t> {
      for (size_t i = 0; i < names.size(); ++i)
        if (word(part, names[i])) return static_cast<uint8_t>(i);
      return {};
    };
    const auto block = align(parts[0]), line = align(parts.back());
    if (!block || !line) return false;
    current().align = {rtl && *line % 2 ? static_cast<uint8_t>(4 - *line) : *line, *block};
    return true;
  }
  if (name == "scroll-snap-stop") {
    if (reset) current().stop = source.stop;
    else if (word(value, "normal") || word(value, "always")) current().stop = word(value, "always");
    else return false;
    return true;
  }
  const bool padding = name.starts_with("scroll-padding");
  if (!padding && !name.starts_with("scroll-margin")) return false;
  const auto edges = physicalEdges(name.substr(padding ? 14 : 13), rtl);
  if (edges.empty()) return false;
  if (reset) {
    for (const auto edge : edges) {
      if (padding) {
        current().padding[edge] = source.padding[edge];
        current().paddingFraction[edge] = source.paddingFraction[edge];
      } else current().margin[edge] = source.margin[edge];
    }
    return true;
  }
  if (parts.empty() || parts.size() > edges.size()) return false;
  std::array<LengthPair, 4> resolved;
  for (size_t i = 0; i < parts.size(); ++i) {
    const auto part = parts[i];
    if (padding && word(part, "auto")) resolved[i] = {};
    else if (padding) {
      auto size = lengthPair(part, lengths, reads);
      if (!size && inlineNumber) {
        if (auto points = pointValue(part, lengths, reads, true)) size = LengthPair{*points, 0, false};
      }
      if (!size || (size->points < 0 && part.front().kind != ValueTokenKind::Function) ||
          (size->percent < 0 && part.front().kind == ValueTokenKind::Percentage)) return false;
      resolved[i] = *size;
    } else if (auto points = pointValue(part, lengths, reads, inlineNumber)) resolved[i] = {*points, 0, false};
    else return false;
  }
  for (size_t i = 0; i < edges.size(); ++i) {
    const auto edge = edges[i];
    const auto size = resolved[i < parts.size() ? i : i % 2 < parts.size() ? i % 2 : 0];
    if (padding) {
      current().padding[edge] = size.points;
      current().paddingFraction[edge] = size.percent / 100;
    } else current().margin[edge] = size.points;
  }
  return true;
}

}  // namespace peach::css

#include "value_anchor.h"

#include <algorithm>
#include <cmath>

namespace peach::css {
namespace {
using Kind = ValueTokenKind;

std::string_view ident(ValueView value) {
  return value.size() == 1 && value.front().kind == Kind::Ident ? value.front().text : std::string_view{};
}

bool anchorName(std::string_view name) {
  return name.size() > 2 && name.starts_with("--");
}

uint8_t areaTrack(std::string_view term, std::string_view axis, bool reversed) {
  const bool span = term.starts_with("span-");
  if (span) term.remove_prefix(5);
  if (!term.starts_with(axis)) return 0;
  term.remove_prefix(axis.size());
  if (cssEqual(term, "-start")) return (reversed ? AreaEnd : AreaStart) | (span ? AreaCenter : 0);
  if (cssEqual(term, "-end")) return (reversed ? AreaStart : AreaEnd) | (span ? AreaCenter : 0);
  return 0;
}
}  // namespace

bool AnchorStyle::placesInsets() const {
  return area || std::ranges::any_of(insets, [](const auto& edge) { return edge.has_value(); });
}

bool AnchorStyle::sizesBox() const {
  return std::ranges::any_of(sizes, [](const auto& size) { return size.has_value(); });
}

bool hasAnchorSize(ValueView value) {
  return std::ranges::any_of(value, [](const auto& token) {
    return token.kind == Kind::Function && cssEqual(token.text, "anchor-size");
  });
}

std::optional<AnchorSizeExpression> parseAnchorSize(ValueView value, uint8_t axis,
                                                    const LengthContext& context, uint32_t& dependencies) {
  ValueTokens tokens;
  std::vector<AnchorSizeReference> references;
  for (size_t i = 0; i < value.size(); ++i) {
    const auto& token = value[i];
    if (token.kind != Kind::Function || !cssEqual(token.text, "anchor-size")) {
      tokens.push_back(token);
      continue;
    }
    const auto remaining = value.subspan(i + 1);
    const size_t close = valueSeparator(remaining, Kind::CloseParen);
    if (close == remaining.size()) return {};
    const auto arguments = remaining.first(close);
    const size_t comma = valueSeparator(arguments, Kind::Comma);
    AnchorSizeReference reference{{}, axis, {}};
    bool specifiedAxis = false;
    for (const auto term : valueTerms(arguments.first(comma))) {
      const auto name = ident(term);
      if (anchorName(name) && reference.name.empty()) {
        reference.name = name;
        continue;
      }
      if (specifiedAxis) return {};
      if (cssEqual(name, "width") || cssEqual(name, "inline") || cssEqual(name, "self-inline")) reference.axis = 0;
      else if (cssEqual(name, "height") || cssEqual(name, "block") || cssEqual(name, "self-block")) reference.axis = 1;
      else return {};
      specifiedAxis = true;
    }
    if (comma < arguments.size()) {
      reference.fallback = lengthPair(trimValue(arguments.subspan(comma + 1)), context, dependencies);
      if (!reference.fallback) return {};
    }
    tokens.emplace_back(Kind::Dimension, "", static_cast<double>(references.size()), "");
    references.push_back(std::move(reference));
    i += close + 1;
  }
  auto math = parseMath(tokens);
  auto validation = context;
  validation.anchorSize = [](size_t) { return std::optional<double>{1}; };
  if (!math || references.empty() || !normalizeLengthMath(*math, validation, dependencies)) return {};
  return AnchorSizeExpression{std::move(*math), std::move(references)};
}

bool isAnchorReference(ValueView value) {
  value = trimValue(value);
  return !value.empty() && value.front().kind == Kind::Function &&
      (cssEqual(value.front().text, "anchor") ||
       (cssEqual(value.front().text, "calc") && std::ranges::any_of(value, [](const auto& token) {
         return token.kind == Kind::Function && cssEqual(token.text, "anchor");
       })));
}

std::optional<AnchorReference> parseAnchorReference(ValueView value, size_t edge, bool rtl,
                                                     const LengthContext& context, uint32_t& dependencies) {
  value = trimValue(value);
  if (value.size() < 3 || value.front().kind != Kind::Function || value.back().kind != Kind::CloseParen) return {};
  if (cssEqual(value.front().text, "calc")) {
    const auto anchor = std::ranges::find_if(value, [](const ValueToken& token) {
      return token.kind == Kind::Function && cssEqual(token.text, "anchor");
    });
    if (anchor == value.end()) return {};
    const size_t first = anchor - value.begin();
    const auto arguments = value.subspan(first + 1);
    const size_t close = valueSeparator(arguments, Kind::CloseParen);
    if (close == arguments.size()) return {};
    auto reference = parseAnchorReference(value.subspan(first, close + 2), edge, rtl, context, dependencies);
    if (!reference) return {};
    ValueTokens expression(value.begin(), anchor);
    expression.emplace_back(Kind::Dimension, "px", 0, "0px");
    expression.insert(expression.end(), arguments.begin() + close + 1, arguments.end());
    const auto offset = lengthPair(expression, context, dependencies);
    expression[first].number = 1;
    const auto unit = lengthPair(expression, context, dependencies);
    if (!offset || !unit || offset->percent != unit->percent ||
        !std::isfinite(offset->points) || !std::isfinite(unit->points)) return {};
    reference->offset = *offset;
    reference->multiplier = unit->points - offset->points;
    if (auto& fallback = reference->fallback) {
      fallback->points = fallback->points * reference->multiplier + offset->points;
      fallback->percent = fallback->percent * reference->multiplier + offset->percent;
      fallback->relative |= offset->relative;
    }
    return reference;
  }
  if (!cssEqual(value.front().text, "anchor") ||
      valueSeparator(value.subspan(1), Kind::CloseParen) != value.size() - 2) return {};
  value = value.subspan(1, value.size() - 2);
  const auto comma = valueSeparator(value, Kind::Comma);
  const auto terms = valueTerms(value.first(comma));
  if (terms.empty() || terms.size() > 2) return {};
  AnchorReference result{};
  auto side = terms.front();
  if (terms.size() == 2) {
    const auto first = ident(terms.front());
    const auto last = ident(terms.back());
    if (anchorName(first)) {
      result.name = first;
      side = terms.back();
    } else if (anchorName(last)) result.name = last;
    else return {};
  }
  if (comma < value.size()) {
    result.fallback = lengthPair(value.subspan(comma + 1), context, dependencies);
    if (!result.fallback) return {};
  }
  const bool horizontal = edge % 2;
  const bool start = edge == 0 || edge == 3;
  const auto keyword = ident(side);
  if (side.size() == 1 && side.front().kind == Kind::Percentage)
    result.fraction = (horizontal && rtl ? 100 - side.front().number : side.front().number) * 0.01;
  else if (cssEqual(keyword, "center")) result.fraction = 0.5;
  else if (cssEqual(keyword, "inside")) result.fraction = start ? 0 : 1;
  else if (cssEqual(keyword, "outside")) result.fraction = start ? 1 : 0;
  else if (cssEqual(keyword, "start") || cssEqual(keyword, "self-start"))
    result.fraction = horizontal && rtl ? 1 : 0;
  else if (cssEqual(keyword, "end") || cssEqual(keyword, "self-end"))
    result.fraction = horizontal && rtl ? 0 : 1;
  else if (cssEqual(keyword, horizontal ? "left" : "top")) result.fraction = 0;
  else if (cssEqual(keyword, horizontal ? "right" : "bottom")) result.fraction = 1;
  else return {};
  return result;
}

bool applyAnchorProperty(AnchorStyle& result, const AnchorStyle* parent, std::string_view property,
                         ValueView value, bool rtl) {
  const auto keyword = ident(value);
  const bool inherit = cssEqual(keyword, "inherit");
  const bool reset = value.empty() || cssEqual(keyword, "initial") || cssEqual(keyword, "unset");
  if (property == "position-anchor") {
    if (!inherit && !reset && !cssEqual(keyword, "auto") && !anchorName(keyword)) return false;
    result.target = inherit && parent ? parent->target : anchorName(keyword) ? std::string(keyword) : "";
    return true;
  }
  if (property == "position-area") {
    if (reset || inherit || cssEqual(keyword, "none")) {
      result.area = inherit && parent ? parent->area : std::nullopt;
      return true;
    }
    const auto terms = valueTerms(value);
    if (terms.empty() || terms.size() > 2) return false;
    std::array<uint8_t, 2> tracks{};
    std::vector<uint8_t> unassigned;
    for (auto term : terms) {
      const auto name = ident(term);
      const auto physical = [&](std::string_view start, std::string_view end) -> uint8_t {
        if (cssEqual(name, start)) return AreaStart;
        if (cssEqual(name, end)) return AreaEnd;
        if (name.starts_with("span-")) {
          if (cssEqual(name.substr(5), start)) return AreaStart | AreaCenter;
          if (cssEqual(name.substr(5), end)) return AreaEnd | AreaCenter;
        }
        return 0;
      };
      const auto block = areaTrack(name, "block", false) | physical("top", "bottom");
      const auto side = areaTrack(name, "inline", rtl) | physical("left", "right");
      if (block && !tracks[1]) tracks[1] = block;
      else if (side && !tracks[0]) tracks[0] = side;
      else if (cssEqual(name, "span-all")) unassigned.push_back(AreaAll);
      else if (cssEqual(name, "center")) unassigned.push_back(AreaCenter);
      else return false;
    }
    if (terms.size() == 1 && unassigned.size() == 1) unassigned.push_back(unassigned.front());
    for (int axis = 1; axis >= 0; --axis)
      if (!tracks[axis]) {
        tracks[axis] = unassigned.empty() ? AreaAll : unassigned.front();
        if (!unassigned.empty()) unassigned.erase(unassigned.begin());
      }
    result.area = tracks;
    return true;
  }
  if (property != "anchor-name" && property != "position-try" &&
      property != "position-try-fallbacks") return false;
  if (inherit || reset || cssEqual(keyword, "none")) {
    if (property == "anchor-name") result.names = inherit && parent ? parent->names : std::vector<std::string>{};
    else result.flips = inherit && parent ? parent->flips : std::vector<uint8_t>{};
    return true;
  }
  std::vector<std::string> names;
  std::vector<uint8_t> flips;
  for (;;) {
    const auto comma = valueSeparator(value, Kind::Comma);
    const auto part = trimValue(value.first(comma));
    if (property == "anchor-name") {
      const auto name = ident(part);
      if (!anchorName(name)) return false;
      names.emplace_back(name);
    } else {
      uint8_t flags = 0;
      for (auto term : valueTerms(part)) {
        const auto name = ident(term);
        const uint8_t flip = cssEqual(name, "flip-block") ? FlipBlock : cssEqual(name, "flip-inline") ? FlipInline : 0;
        if (!flip || (flags & flip)) return false;
        flags |= flip;
      }
      if (!flags) return false;
      flips.push_back(flags);
    }
    if (comma == value.size()) break;
    value = value.subspan(comma + 1);
  }
  if (property == "anchor-name") result.names = std::move(names);
  else result.flips = std::move(flips);
  return true;
}

}  // namespace peach::css

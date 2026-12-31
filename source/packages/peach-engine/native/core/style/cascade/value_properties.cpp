#include "value_properties.h"
#include "../style_entries.h"

#include "../color_parse.h"
#include "../../../animation/value.h"
#include "../../../text/text_record.h"
#include "../peach_core_closure_fields.h"
#include "value_color.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <numbers>
#include <utility>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;
using Unit = QuantityKind;

#define CSS_ENUM(name, field, group) constexpr const char* field##Keywords[] = PEACH_ENUM_##field##_NAMES;
#define CSS_PROPERTY(name, field, kind, group)
#include "value_properties.inc"
#undef CSS_ENUM
#undef CSS_PROPERTY

constexpr Property properties[] = {
  {"text-size-adjust", 0, PropertyKind::Text, StyleGroup::Inherited, {}},
#define CSS_ENUM(name, field, group) {name, PEACH_FIELD_##field, PropertyKind::Keyword, StyleGroup::group, field##Keywords},
#define CSS_PROPERTY(name, field, kind, group) {name, PEACH_FIELD_##field, PropertyKind::kind, StyleGroup::group, {}},
#include "value_properties.inc"
#undef CSS_ENUM
#undef CSS_PROPERTY
};

char lower(char c) {
  return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c;
}

std::string lowerText(std::string_view source) {
  std::string result(source);
  std::transform(result.begin(), result.end(), result.begin(), lower);
  return result;
}

std::optional<Color> absoluteColor(std::string_view source) {
  float parsed[4];
  if (!peach_style_store::parseCssColor(source, parsed)) return {};
  const bool floating = source.starts_with("oklab(") || source.starts_with("oklch(");
  Color result;
  for (size_t i = 0; i < result.size(); ++i)
    result[i] = floating ? static_cast<double>(parsed[i]) : std::round(parsed[i] * 255) / 255.0;
  return result;
}

thread_local peach_css_platform_color_fn platformColor = nullptr;
thread_local uint32_t platformColorTraits = 0;

std::optional<Color> systemColor(std::string_view name, bool dark) {
  struct Entry {
    std::string_view name;
    uint32_t light;
    uint32_t dark;
  };
  static constexpr Entry entries[] = {
    {"accentcolor",      0x0075ffff, 0x0075ffff},
    {"accentcolortext",  0xffffffff, 0xffffffff},
    {"activetext",       0xff0000ff, 0xff0000ff},
    {"buttonborder",     0x000000ff, 0xffffffff},
    {"buttonface",       0xefefefff, 0x6b6b6bff},
    {"buttontext",       0x000000ff, 0xffffffff},
    {"canvas",           0xffffffff, 0x121212ff},
    {"canvastext",       0x000000ff, 0xffffffff},
    {"field",            0xffffffff, 0x3b3b3bff},
    {"fieldtext",        0x000000ff, 0xffffffff},
    {"graytext",         0x808080ff, 0x808080ff},
    {"highlight",        0x80bcfe99, 0xb3d7ffcc},
    {"highlighttext",    0x000000ff, 0x000000ff},
    {"linktext",         0x0000eeff, 0x9e9effff},
    {"mark",             0xffff00ff, 0xffff00ff},
    {"marktext",         0x000000ff, 0x000000ff},
    {"selecteditem",     0xb3d7ffff, 0x99c8ffff},
    {"selecteditemtext", 0x000000ff, 0x3b3b3bff},
    {"visitedtext",      0x551a8bff, 0xd0adf0ff},
  };
  for (const auto& entry : entries) {
    if (!cssEqual(entry.name, name)) continue;
    const uint32_t rgba = dark ? entry.dark : entry.light;
    return Color{(rgba >> 24) / 255.0, ((rgba >> 16) & 255) / 255.0,
      ((rgba >> 8) & 255) / 255.0, (rgba & 255) / 255.0};
  }
  return {};
}

double cssInteger(double value) {
  return std::clamp(value, -2147483648.0, 2147483647.0);
}

std::optional<Quantity> numericValue(ValueView value, const LengthContext& context,
                                     uint32_t& dependencies) {
  if (auto parsed = parseMath(value)) return evaluateMath(*parsed, context, dependencies);
  return {};
}


std::optional<Color> labColor(ValueView value, const LengthContext& lengths, uint32_t& reads) {
  if (value.size() < 3 || value.front().kind != Kind::Function || value.back().kind != Kind::CloseParen ||
      (!cssEqual(value.front().text, "oklab") && !cssEqual(value.front().text, "oklch"))) return {};
  const auto body = value.subspan(1, value.size() - 2);
  const size_t slash = valueSeparator(body, Kind::Delim, "/");
  const auto terms = valueTerms(body.first(slash));
  if (terms.size() != 3) return {};
  const auto channel = [&](ValueView part, double scale) -> std::optional<double> {
    const auto quantity = numericValue(part, lengths, reads);
    if (!quantity || !std::isfinite(quantity->value)) return {};
    if (quantity->kind == Unit::Number) return quantity->value;
    if (quantity->kind == Unit::Percent) return quantity->value * (scale / 100);
    return {};
  };
  const auto lightness = channel(terms[0], 1);
  const auto a = channel(terms[1], .4);
  const auto alpha = slash == body.size() ? std::optional<double>(1) : channel(body.subspan(slash + 1), 1);
  if (!lightness || !a || !alpha) return {};
  const auto l = std::clamp(*lightness, 0.0, 1.0);
  const auto opacity = std::clamp(*alpha, 0.0, 1.0);
  if (cssEqual(value.front().text, "oklch")) {
    const auto raw = numericValue(terms[2], lengths, reads);
    if (!raw || (raw->kind != Unit::Angle && raw->kind != Unit::Number)) return {};
    const double angle = raw->value * std::numbers::pi / 180;
    const double chroma = std::max(0.0, *a);
    return Color{l, chroma * std::cos(angle), chroma * std::sin(angle), opacity};
  }
  if (auto b = channel(terms[2], .4)) return Color{l, *a, *b, opacity};
  return {};
}

Color fromLab(const Color& lab) {
  const auto rgb = peach_style_store::oklabToSrgb(lab[0], lab[1], lab[2]);
  return {rgb[0], rgb[1], rgb[2], lab[3]};
}

std::optional<Color> mixColor(ValueView arguments, const Color& current, bool dark, uint32_t& reads) {
  const auto firstComma = valueSeparator(arguments, Kind::Comma);
  if (firstComma == arguments.size()) return {};
  const auto mode = valueTerms(arguments.first(firstComma));
  const auto ident = [&](size_t i) -> std::string_view {
    return i < mode.size() && mode[i].size() == 1 && mode[i].front().kind == Kind::Ident ? mode[i].front().text
                                                                                         : std::string_view{};
  };
  const auto space = colorSpace(ident(1));
  if (!cssEqual(ident(0), "in") || !space) return {};
  const auto hue = hueChannel(*space);
  enum class HueMethod { Shorter, Longer, Increasing, Decreasing } method = HueMethod::Shorter;
  if (mode.size() == 4) {
    constexpr std::pair<std::string_view, HueMethod> methods[] = {
      {"shorter", HueMethod::Shorter}, {"longer", HueMethod::Longer},
      {"increasing", HueMethod::Increasing}, {"decreasing", HueMethod::Decreasing},
    };
    const auto found = std::ranges::find_if(methods, [&](const auto& m) { return cssEqual(ident(2), m.first); });
    if (!hue || found == std::end(methods) || !cssEqual(ident(3), "hue")) return {};
    method = found->second;
  } else if (mode.size() != 2) {
    return {};
  }
  const auto stops = arguments.subspan(firstComma + 1);
  const auto secondComma = valueSeparator(stops, Kind::Comma);
  if (secondComma == stops.size()) return {};
  struct Stop { ColorChannels channels; double alpha; std::optional<double> fraction; };
  const auto stop = [&](ValueView source) -> std::optional<Stop> {
    const auto parts = valueTerms(source);
    if (parts.empty() || parts.size() > 2) return {};
    auto color = parts[0];
    std::optional<double> fraction;
    if (parts.size() == 2) {
      auto weight = parts[1];
      auto quantity = numericValue(weight, {}, reads);
      if (!quantity || quantity->kind != Unit::Percent) {
        std::swap(color, weight);
        quantity = numericValue(weight, {}, reads);
      }
      if (!quantity || quantity->kind != Unit::Percent || std::isnan(quantity->value)) return {};
      if (weight.front().kind == Kind::Percentage &&
          (quantity->value < 0 || quantity->value > 100)) return {};
      fraction = std::clamp(quantity->value, 0.0, 100.0) * .01;
    }
    const auto value = resolveColor(color, current, dark, reads);
    if (!value) return {};
    return Stop{fromSrgb(*space, {(*value)[0], (*value)[1], (*value)[2]}), (*value)[3], fraction};
  };
  auto a = stop(stops.first(secondComma)), b = stop(stops.subspan(secondComma + 1));
  if (!a || !b) return {};
  const double l = a->fraction.value_or(b->fraction ? 1 - *b->fraction : .5);
  const double r = b->fraction.value_or(1 - l);
  const double sum = l + r;
  if (sum == 0) return {};
  const double al = l * a->alpha, bl = r * b->alpha, alpha = al + bl;
  if (alpha == 0) return Color{};
  ColorChannels mixed;
  for (size_t i = 0; i < 3; ++i) mixed[i] = (a->channels[i] * al + b->channels[i] * bl) / alpha;
  if (hue) {
    // an achromatic stop takes the other's hue
    double& from = a->channels[*hue];
    double& to = b->channels[*hue];
    if (std::isnan(from)) from = to;
    if (std::isnan(to)) to = from;
    if (std::isnan(from)) {
      mixed[*hue] = std::numeric_limits<double>::quiet_NaN();
    } else {
      const double delta = to - from;
      switch (method) {
        case HueMethod::Shorter:
          if (delta > 180) from += 360;
          else if (delta < -180) to += 360;
          break;
        case HueMethod::Longer:
          if (delta > 0 && delta < 180) from += 360;
          else if (delta > -180 && delta <= 0) to += 360;
          break;
        case HueMethod::Increasing:
          if (delta < 0) to += 360;
          break;
        case HueMethod::Decreasing:
          if (delta > 0) from += 360;
          break;
      }
      mixed[*hue] = std::fmod((from * l + to * r) / sum, 360);
    }
  }
  const auto rgb = toSrgb(*space, mixed);
  return Color{rgb[0], rgb[1], rgb[2], alpha / std::max(1.0, sum)};
}

// rgb(from <color> r g b / alpha) and the other color functions' relative form
std::optional<Color> relativeColor(ValueView value, const Color& current, bool dark, uint32_t& reads) {
  const auto function = value.front().text;
  const auto arguments = value.subspan(1, value.size() - 2);
  const auto slash = valueSeparator(arguments, Kind::Delim, "/");
  const auto terms = valueTerms(arguments.first(slash));
  if (terms.size() < 5 || terms[0].size() != 1 || terms[0].front().kind != Kind::Ident ||
      !cssEqual(terms[0].front().text, "from")) return {};
  const auto origin = resolveColor(terms[1], current, dark, reads);
  if (!origin) return {};
  using enum ColorSpace;
  struct Form { std::string_view function; ColorSpace space; std::string_view names; std::array<double, 3> percent; };
  // the scale of a percentage in each channel
  constexpr Form forms[] = {
    {"rgb", Srgb, "rgb", {2.55, 2.55, 2.55}}, {"rgba", Srgb, "rgb", {2.55, 2.55, 2.55}},
    {"hsl", Hsl, "hsl", {0, 1, 1}}, {"hsla", Hsl, "hsl", {0, 1, 1}}, {"hwb", Hwb, "hwb", {0, 1, 1}},
    {"lab", Lab, "lab", {1, 1.25, 1.25}}, {"lch", Lch, "lch", {1, 1.5, 0}},
    {"oklab", Oklab, "lab", {.01, .004, .004}}, {"oklch", Oklch, "lch", {.01, .004, 0}},
  };
  Form form{};
  size_t first = 2;
  if (cssEqual(function, "color")) {
    const auto space = terms[2].size() == 1 && terms[2].front().kind == Kind::Ident
        ? colorSpace(terms[2].front().text) : std::nullopt;
    if (!space || hueChannel(*space)) return {};
    const bool xyz = *space == XyzD50 || *space == XyzD65;
    form = {"color", *space, xyz ? "xyz" : "rgb", {.01, .01, .01}};
    first = 3;
  } else {
    const auto found = std::ranges::find_if(forms, [&](const Form& f) { return cssEqual(function, f.function); });
    if (found == std::end(forms)) return {};
    form = *found;
  }
  auto channels = fromSrgb(form.space, {(*origin)[0], (*origin)[1], (*origin)[2]});
  const double scale = form.space == Srgb && form.function != "color" ? 255 : 1;
  for (auto& channel : channels) channel = std::isnan(channel) ? 0 : channel * scale;
  // the channel keywords read the origin; none reads as zero
  const auto evaluate = [&](ValueView term, double percent) -> std::optional<double> {
    ValueTokens tokens(term.begin(), term.end());
    for (auto& token : tokens) {
      if (token.kind != Kind::Ident) continue;
      std::optional<double> number;
      for (size_t i = 0; i < 3; ++i)
        if (cssEqual(token.text, form.names.substr(i, 1))) number = channels[i];
      if (cssEqual(token.text, "alpha")) number = (*origin)[3];
      if (cssEqual(token.text, "none")) number = 0;
      if (number) token = {Kind::Number, {}, *number};
    }
    const auto quantity = numericValue(tokens, {}, reads);
    if (!quantity || std::isnan(quantity->value)) return {};
    if (quantity->kind == Unit::Number || quantity->kind == Unit::Angle) return quantity->value;
    if (quantity->kind == Unit::Percent) return quantity->value * percent;
    return {};
  };
  if (terms.size() != first + 3) return {};
  ColorChannels result;
  for (size_t i = 0; i < 3; ++i) {
    const auto channel = evaluate(terms[first + i], form.percent[i]);
    if (!channel) return {};
    result[i] = *channel / scale;
  }
  double alpha = (*origin)[3];
  if (slash != arguments.size()) {
    const auto value = evaluate(trimValue(arguments.subspan(slash + 1)), .01);
    if (!value) return {};
    alpha = *value;
  }
  const auto rgb = toSrgb(form.space, result);
  return Color{rgb[0], rgb[1], rgb[2], std::clamp(alpha, 0.0, 1.0)};
}

std::optional<Records> resolvePosition(uint32_t field, ValueView value, const LengthContext& context,
                                       uint32_t& dependencies) {
  if (value.empty()) return {};
  if (auto position = positionValue(valueTerms(value), context, dependencies)) {
    const auto [x, y] = *position;
    return Records{{field, PEACH_STYLE_NUMBER, {x.percent, x.points, y.percent, y.points}}};
  }
  return {};
}

std::string gridValue(ValueView tokens, const LengthContext& context, uint32_t& reads, bool line) {
  std::string result;
  bool span = false;
  bool repeatCount = false;
  for (size_t i = 0; i < tokens.size(); ++i) {
    const auto& token = tokens[i];
    if (token.kind == Kind::Whitespace) {
      result += token.spelling;
      continue;
    }
    const bool count = std::exchange(repeatCount, !line && token.kind == Kind::Function && cssEqual(token.text, "repeat"));
    if (token.kind == Kind::Ident && cssEqual(token.text, "span")) span = true;
    if (token.kind == Kind::Function) {
      const auto end = valueSeparator(tokens.subspan(i + 1), Kind::CloseParen) + i + 1;
      if (end < tokens.size()) {
        const auto value = numericValue(tokens.subspan(i, end - i + 1), context, reads);
        if (value && (line || count) && value->kind == Unit::Number && std::isfinite(value->value)) {
          double number = std::floor(value->value + 0.5);
          if (line && !span && number == 0) return {};
          if (span || count) number = std::max(1.0, number);
          result += cssNumber(cssInteger(number));
          i = end;
          continue;
        }
        if (value && !line && value->kind == Unit::Point && std::isfinite(value->value)) {
          result += cssNumber(std::max(0.0, value->value)) + "px";
          i = end;
          continue;
        }
        if (!line) {
          if (const auto pair = lengthPair(tokens.subspan(i, end - i + 1), context, reads)) {
            result += lengthText(*pair, true);
            i = end;
            continue;
          }
          if (cssEqual(token.text, "min") || cssEqual(token.text, "max") || cssEqual(token.text, "clamp")) {
            result += cssEqual(token.text, "min") ? "min(" : cssEqual(token.text, "max") ? "max(" : "clamp(";
            for (auto rest = tokens.subspan(i + 1, end - i - 1);;) {
              const auto comma = valueSeparator(rest, Kind::Comma);
              ValueTokens argument{{.kind = Kind::Function, .text = "calc", .spelling = "calc("}};
              argument.insert(argument.end(), rest.begin(), rest.begin() + comma);
              argument.push_back({.kind = Kind::CloseParen, .spelling = ")"});
              const auto pair = lengthPair(argument, context, reads);
              result += pair ? lengthText(*pair, false) : gridValue(argument, context, reads, line);
              if (comma == rest.size()) break;
              result += ',';
              rest = rest.subspan(comma + 1);
            }
            result += ')';
            i = end;
            continue;
          }
        }
      }
    } else if (!line && token.kind == Kind::Dimension && !cssEqual(token.text, "px")) {
      if (auto length = pointValue(tokens.subspan(i, 1), context, reads)) {
        result += cssNumber(*length) + "px";
        continue;
      }
    }
    result += token.spelling;
  }
  return result;
}

}  // namespace

PlatformColorScope::PlatformColorScope(peach_css_platform_color_fn resolve, uint32_t traits)
    : previousResolve_(std::exchange(platformColor, resolve)),
      previousTraits_(std::exchange(platformColorTraits, traits)) {}

PlatformColorScope::~PlatformColorScope() {
  platformColor = previousResolve_;
  platformColorTraits = previousTraits_;
}

std::string propertyName(std::string_view name) {
  if (name.starts_with("--")) return std::string(name);
  if (name == "WebkitBackdropFilter" || cssEqual(name, "-webkit-backdrop-filter"))
    return "backdrop-filter";
  if (name == "WebkitTextSizeAdjust" || cssEqual(name, "-webkit-text-size-adjust"))
    return "text-size-adjust";
  std::string result;
  if (std::ranges::none_of(name, [](char c) { return c >= 'A' && c <= 'Z'; })) {
    result = name;
  } else {
    const bool dashed = name.find('-') != name.npos ||
      std::ranges::none_of(name, [](char c) { return c >= 'a' && c <= 'z'; });
    for (char c : name) {
      if (!dashed && c != lower(c)) result.push_back('-');
      result.push_back(lower(c));
    }
  }
  if (result == "word-wrap") return "overflow-wrap";
  if (result == "grid-gap") return "gap";
  if (result == "grid-row-gap") return "row-gap";
  if (result == "grid-column-gap") return "column-gap";
  return result;
}

namespace {
constexpr size_t propertyIndexSize = std::bit_ceil(std::size(properties) * 2);

constexpr size_t propertyBucket(std::string_view name) {
  if (name.empty()) return 0;
  uint32_t hash = static_cast<uint32_t>(name.size());
  hash = 33 * hash + static_cast<unsigned char>(name.front());
  hash = 33 * hash + static_cast<unsigned char>(name[name.size() / 2]);
  hash = 33 * hash + static_cast<unsigned char>(name.back());
  return (hash ^ (hash >> 7)) & (propertyIndexSize - 1);
}

constexpr auto propertyIndex = [] {
  std::array<uint16_t, propertyIndexSize> slots{};
  static_assert(std::size(properties) < UINT16_MAX);
  for (size_t i = 0; i < std::size(properties); ++i) {
    const auto name = properties[i].name;
    auto bucket = propertyBucket(name);
    while (slots[bucket] && properties[slots[bucket] - 1].name != name)
      bucket = (bucket + 1) & (propertyIndexSize - 1);
    if (!slots[bucket]) slots[bucket] = static_cast<uint16_t>(i + 1);
  }
  return slots;
}();
}

const Property* cssProperty(std::string_view name) {
  auto bucket = propertyBucket(name);
  while (const auto index = propertyIndex[bucket]) {
    const auto& property = properties[index - 1];
    if (property.name == name) return &property;
    bucket = (bucket + 1) & (propertyIndexSize - 1);
  }
  return nullptr;
}

const Shorthand* shorthandFor(std::string_view property) {
  constexpr static Shorthand shorthands[] = {
    {"gap", {"row-gap", "column-gap"}, 2},
    {"place-content", {"align-content", "justify-content"}, 2},
    {"place-items", {"align-items", "justify-items"}, 2},
    {"place-self", {"align-self", "justify-self"}, 2},
    {"margin", {"margin-top", "margin-right", "margin-bottom", "margin-left"}, 4},
    {"margin-inline", {"margin-inline-start", "margin-inline-end"}, 2},
    {"margin-block", {"margin-top", "margin-bottom"}, 2},
    {"padding", {"padding-top", "padding-right", "padding-bottom", "padding-left"}, 4},
    {"padding-inline", {"padding-inline-start", "padding-inline-end"}, 2},
    {"padding-block", {"padding-top", "padding-bottom"}, 2},
    {"inset", {"top", "right", "bottom", "left"}, 4},
    {"inset-block", {"top", "bottom"}, 2},
    {"inset-inline", {"inset-inline-start", "inset-inline-end"}, 2},
  };
  for (const auto& shorthand : shorthands)
    if (property == shorthand.name) return &shorthand;
  return nullptr;
}

std::optional<unsigned> propertyOrdinal(const Property& property, std::string_view keyword) {
  for (unsigned i = 0; i < property.keywords.size(); ++i)
    if (cssEqual(property.keywords[i], keyword)) return i;
  return {};
}

SpecifiedValue parseSpecified(const Property& property, ValueView tokens, bool inlineNumber) {
  tokens = trimValue(tokens);
  SpecifiedValue result;
  result.tokens.assign(tokens.begin(), tokens.end());
  result.inlineNumber = inlineNumber;
  if (property.kind == PropertyKind::Text || property.kind == PropertyKind::VerticalAlign)
    result.text = serializeValue(tokens);
  if (property.kind != PropertyKind::Text) {
    for (auto remaining = tokens; !remaining.empty(); remaining = trimValue(remaining.subspan(1))) {
      const auto& token = remaining.front();
      if (token.kind != Kind::Ident || (remaining.size() > 1 && remaining[1].kind != Kind::Whitespace)) {
        result.keyword.clear();
        break;
      }
      if (!result.keyword.empty()) result.keyword.push_back(' ');
      result.keyword += lowerText(token.text);
    }
  }
  switch (property.kind) {
    case PropertyKind::Keyword:
    case PropertyKind::Text:
    case PropertyKind::Tracks:
    case PropertyKind::GridLine:
    case PropertyKind::Ratio:
    case PropertyKind::Spacing:
    case PropertyKind::Position:
      break;
    case PropertyKind::Color: {
      uint32_t ignored = 0;
      if (auto lab = labColor(tokens, {}, ignored)) result.color = fromLab(*lab);
      else result.color = absoluteColor(lowerText(serializeValue(tokens)));
      break;
    }
    default: result.math = parseMath(tokens); break;
  }
  return result;
}

std::optional<Color> resolveColor(ValueView value, const Color& current, bool dark,
                                  uint32_t& dependencies) {
  value = trimValue(value);
  if (value.size() == 1 && value.front().kind == Kind::Ident) {
    const auto name = value.front().text;
    if (cssEqual(name, "currentcolor")) return current;
    if (platformColor && ((name.size() > 14 && cssEqual(name.substr(0, 14), "-apple-system-")) ||
                          (name.size() > 9 && cssEqual(name.substr(0, 9), "-android-")))) {
      const auto keyword = lowerText(name);
      Color color;
      if (platformColor(keyword.data(), keyword.size(), dark, platformColorTraits, color.data())) {
        dependencies |= ColorScheme | PlatformPalette;
        return color;
      }
    }
    if (auto color = systemColor(name, dark)) {
      dependencies |= ColorScheme;
      return color;
    }
  }
  if (value.size() > 2 && value.front().kind == Kind::Function && cssEqual(value.front().text, "light-dark") &&
      valueSeparator(value.subspan(1), Kind::CloseParen) == value.size() - 2) {
    const auto arguments = value.subspan(1, value.size() - 2);
    const auto comma = valueSeparator(arguments, Kind::Comma);
    if (comma == arguments.size()) return {};
    const auto light = resolveColor(arguments.first(comma), current, dark, dependencies);
    const auto alternate = resolveColor(arguments.subspan(comma + 1), current, dark, dependencies);
    if (!light || !alternate) return {};
    dependencies |= ColorScheme;
    return dark ? alternate : light;
  }
  if (value.size() > 2 && value.front().kind == Kind::Function &&
      cssEqual(value.front().text, "color-mix") &&
      valueSeparator(value.subspan(1), Kind::CloseParen) == value.size() - 2)
    return mixColor(value.subspan(1, value.size() - 2), current, dark, dependencies);
  if (value.size() > 2 && value.front().kind == Kind::Function &&
      valueSeparator(value.subspan(1), Kind::CloseParen) == value.size() - 2)
    if (auto relative = relativeColor(value, current, dark, dependencies)) return relative;
  if (auto lab = labColor(value, {}, dependencies)) return fromLab(*lab);
  return absoluteColor(lowerText(serializeValue(value)));
}

std::optional<double> fontWeight(ValueView value, double inheritedWeight) {
  value = trimValue(value);
  if (value.size() != 1) return {};
  const auto& term = value.front();
  if (term.kind == Kind::Number && term.number >= 1 && term.number <= 1000) return term.number;
  if (term.kind != Kind::Ident) return {};
  if (cssEqual(term.text, "normal")) return 400;
  if (cssEqual(term.text, "bold")) return 700;
  if (cssEqual(term.text, "bolder"))
    return inheritedWeight < 350 ? 400 : inheritedWeight < 550 ? 700 : std::max(900.0, inheritedWeight);
  if (cssEqual(term.text, "lighter"))
    return inheritedWeight < 550 ? std::min(100.0, inheritedWeight) : inheritedWeight < 750 ? 400 : 700;
  return {};
}

bool validFontFamily(ValueView value) {
  for (;;) {
    const size_t comma = valueSeparator(value, Kind::Comma);
    const auto family = trimValue(value.first(comma));
    if (family.empty()) return false;
    if (family.size() != 1 || family.front().kind != Kind::String) {
      for (const auto& token : family) {
        if (token.kind == Kind::Whitespace) continue;
        if (token.kind != Kind::Ident || cssEqual(token.text, "inherit") ||
            cssEqual(token.text, "initial") || cssEqual(token.text, "unset") ||
            cssEqual(token.text, "revert") || cssEqual(token.text, "revert-layer") ||
            cssEqual(token.text, "default")) return false;
      }
    }
    if (comma == value.size()) return true;
    value = value.subspan(comma + 1);
  }
}

std::optional<double> pointValue(ValueView value, const LengthContext& context, uint32_t& dependencies,
                                 bool inlineNumber) {
  const auto math = parseMath(value);
  if (!math) return {};
  const auto result = evaluateMath(*math, context, dependencies);
  if (!result || !std::isfinite(result->value)) return {};
  if (result->kind == Unit::Point ||
      (result->kind == Unit::Number && !math->functional() && (inlineNumber || result->value == 0)))
    return result->value;
  return {};
}

std::optional<LengthPair> lengthPair(ValueView value, const LengthContext& context,
                                     uint32_t& reads, PercentageBasis basis) {
  if (value.size() == 1) {
    const auto& token = value.front();
    if ((token.kind == Kind::Dimension && cssEqual(token.text, "px")) ||
        (token.kind == Kind::Number && token.number == 0))
      return LengthPair{token.number, 0, false};
  }
  const auto math = parseMath(value);
  if (!math) return {};
  if (auto resolved = evaluateMath(*math, context, reads)) {
    if (resolved->kind == Unit::Point ||
        (resolved->kind == Unit::Number && resolved->value == 0 && !math->functional()))
      return LengthPair{resolved->value, 0, false};
    if (resolved->kind == Unit::Percent) {
      if (basis == PercentageBasis::Negative) {
        const auto reversed = evaluateMath(*math, context, reads, -100);
        if (!reversed || reversed->kind != Unit::Point) return {};
        return LengthPair{0, -reversed->value, true};
      }
      return LengthPair{0, resolved->value, true};
    }
    return {};
  }
  for (const auto& op : math->instructions())
    if (op.op > MathOp::Divide) return {};
  const auto points = evaluateMath(*math, context, reads, 0);
  const auto full = evaluateMath(*math, context, reads, 100);
  if (!points || !full || points->kind != Unit::Point || full->kind != Unit::Point) return {};
  return LengthPair{points->value, full->value - points->value, true};
}

std::optional<LengthPair> positionAxis(ValueView value, const LengthContext& lengths, uint32_t& reads,
                                       bool horizontal, PercentageBasis basis) {
  const auto is = [&](std::string_view keyword) {
    return value.size() == 1 && value.front().kind == Kind::Ident && cssEqual(value.front().text, keyword);
  };
  if (value.empty() || is("center")) return LengthPair{0, 50, true};
  if (is(horizontal ? "left" : "top")) return LengthPair{0, 0, true};
  if (is(horizontal ? "right" : "bottom")) return LengthPair{0, 100, true};
  return lengthPair(value, lengths, reads, basis);
}

std::optional<peach_style_entry> cornerRadius(uint32_t field, ValueView x, ValueView y,
                                              const LengthContext& lengths, uint32_t& reads, bool inlineNumber) {
  const auto resolve = [&](ValueView value) -> std::optional<LengthPair> {
    if (value.size() == 1 && value.front().number < 0) return {};
    if (auto length = lengthPair(value, lengths, reads)) return length;
    if (inlineNumber)
      if (auto points = pointValue(value, lengths, reads, true)) return LengthPair{*points, 0, false};
    return {};
  };
  const auto horizontal = resolve(x);
  const auto vertical = y.empty() || (x.data() == y.data() && x.size() == y.size()) ? horizontal : resolve(y);
  if (!horizontal || !vertical) return {};
  if (!horizontal->percent && !vertical->percent && horizontal->points == vertical->points)
    return peach_style_entry{field, PEACH_STYLE_NUMBER, {std::max(0.0, horizontal->points)}};
  return peach_style_entry{field, PEACH_STYLE_POINT,
      {horizontal->points, horizontal->percent / 100, vertical->points, vertical->percent / 100}};
}

std::optional<std::array<LengthPair, 2>> positionValue(std::span<const ValueView> terms,
                                                       const LengthContext& lengths, uint32_t& reads,
                                                       bool allowThree, PercentageBasis basis) {
  const auto ident = [](ValueView value, std::string_view keyword) {
    return value.size() == 1 && value.front().kind == Kind::Ident && cssEqual(value.front().text, keyword);
  };
  const auto horizontal = [&](ValueView term) { return ident(term, "left") || ident(term, "right"); };
  const auto vertical = [&](ValueView term) { return ident(term, "top") || ident(term, "bottom"); };
  if (terms.size() <= 2) {
    auto a = terms.empty() ? ValueView{} : terms[0];
    auto b = terms.size() < 2 ? ValueView{} : terms[1];
    if (vertical(a) || horizontal(b)) {
      if ((!vertical(a) && !ident(a, "center")) || (!b.empty() && !horizontal(b) && !ident(b, "center"))) return {};
      std::swap(a, b);
    }
    const auto x = positionAxis(a, lengths, reads, true, basis);
    const auto y = positionAxis(b, lengths, reads, false, basis);
    if (!x || !y) return {};
    return std::array{*x, *y};
  }
  if (terms.size() > 4 || (!allowThree && terms.size() != 4)) return {};
  constexpr LengthPair middle{0, 50, true};
  std::array result{middle, middle};
  std::array<bool, 2> set{};
  bool center = false;
  for (size_t i = 0; i < terms.size(); ++i) {
    const auto side = terms[i];
    if (allowThree && ident(side, "center")) {
      if (center) return {};
      center = true;
      continue;
    }
    const bool x = horizontal(side);
    if ((!x && !vertical(side)) || set[!x]) return {};
    set[!x] = true;
    LengthPair point{0, 0, true};
    if (i + 1 < terms.size() && !horizontal(terms[i + 1]) && !vertical(terms[i + 1]) && !ident(terms[i + 1], "center")) {
      auto offset = lengthPair(terms[++i], lengths, reads, basis);
      if (!offset) return {};
      point = *offset;
    } else if (!allowThree) return {};
    result[!x] = ident(side, x ? "right" : "bottom") ? LengthPair{-point.points, 100 - point.percent, true} : point;
  }
  if (unsigned(set[0]) + unsigned(set[1]) + unsigned(center) != 2) return {};
  return result;
}

std::optional<double> angleValue(ValueView value, const LengthContext& context,
                                 uint32_t& reads) {
  value = trimValue(value);
  if (value.size() == 1 && value.front().kind == Kind::Dimension) {
    const auto& token = value.front();
    double factor;
    if (cssEqual(token.text, "deg")) factor = std::numbers::pi / 180;
    else if (cssEqual(token.text, "grad")) factor = std::numbers::pi / 200;
    else if (cssEqual(token.text, "rad")) factor = 1;
    else if (cssEqual(token.text, "turn")) factor = 2 * std::numbers::pi;
    else return {};
    const double angle = token.number * factor;
    if (std::isfinite(angle)) return angle;
    return {};
  }
  const auto resolved = numericValue(value, context, reads);
  if (!resolved || !std::isfinite(resolved->value)) return {};
  if (resolved->kind == Unit::Angle) return resolved->value * (std::numbers::pi / 180);
  if (resolved->kind == Unit::Number && resolved->value == 0) return 0;
  return {};
}

bool matchesRegisteredType(std::string_view type, ValueView value) {
  value = trimValue(value);
  if (type == "color") {
    uint32_t reads = 0;
    return resolveColor(value, {0, 0, 0, 1}, false, reads).has_value();
  }
  if (type == "custom-ident")
    return value.size() == 1 && value.front().kind == Kind::Ident &&
      !cssEqual(value.front().text, "default") && !cssEqual(value.front().text, "initial") &&
      !cssEqual(value.front().text, "inherit") && !cssEqual(value.front().text, "unset") &&
      !cssEqual(value.front().text, "revert") && !cssEqual(value.front().text, "revert-layer");
  if (type == "url")
    return value.size() == 1 && value.front().kind == Kind::Url;
  if (type == "image" || type == "transform-function" || type == "transform-list") {
    if (type == "image" && value.size() == 1 && value.front().kind == Kind::Url) return true;
    if (value.empty() || value.front().kind != Kind::Function) return false;
    const auto name = lowerText(value.front().text);
    if (type == "image") return name.ends_with("gradient") || name == "url" || name == "image-set";
    return name.starts_with("matrix") || name.starts_with("translate") || name.starts_with("scale") ||
      name.starts_with("rotate") || name.starts_with("skew") || name == "perspective";
  }
  if (value.size() == 1 && value.front().kind == Kind::Dimension) {
    const auto& token = value.front();
    if (type == "time") return cssEqual(token.text, "s") || cssEqual(token.text, "ms");
    if (type == "resolution")
      return cssEqual(token.text, "dpi") || cssEqual(token.text, "dpcm") ||
             cssEqual(token.text, "dppx") || cssEqual(token.text, "x");
  }
  LengthContext lengths;
  lengths.lineHeight = 19.2;
  lengths.viewportWidth = lengths.viewportHeight = 100;
  uint32_t reads = 0;
  if (type == "length-percentage") return lengthPair(value, lengths, reads).has_value();
  if (type == "length") return pointValue(value, lengths, reads).has_value();
  if (type == "angle") return angleValue(value, lengths, reads).has_value();
  const auto number = numericValue(value, lengths, reads);
  if (!number || !std::isfinite(number->value)) return false;
  if (type == "percentage") return number->kind == Unit::Percent;
  if (number->kind != Unit::Number) return false;
  return type == "number" || (type == "integer" && std::floor(number->value) == number->value);
}

std::vector<ValueView> valueTerms(ValueView value) {
  std::vector<ValueView> result;
  while (!(value = trimValue(value)).empty()) {
    const auto end = valueSeparator(value, Kind::Whitespace);
    if (!end) return {};
    result.push_back(value.first(end));
    value = value.subspan(end);
  }
  return result;
}

// keywords a property reads beyond its schema members: an empty member unsets
// the field, the rest read as that member
constexpr struct {
  std::string_view property, keyword, member;
} keywordAliases[] = {
  {"justify-content", "normal", ""},
  {"justify-content", "stretch", ""},
  {"align-items", "normal", ""},
  {"align-items", "first baseline", "baseline"},
  {"align-self", "first baseline", "baseline"},
  {"text-decoration-line", "line-through underline", "underline line-through"},
};

std::string lengthText(const LengthPair& value, bool nonNegative) {
  if (!value.relative) return cssNumber(nonNegative ? std::max(0.0, value.points) : value.points) + "px";
  if (value.points == 0)
    return cssNumber(nonNegative ? std::max(0.0, value.percent) : value.percent) + "%";
  return "calc(" + cssNumber(value.percent) + "% " + (value.points < 0 ? "- " : "+ ") +
         cssNumber(std::abs(value.points)) + "px)";
}

std::string cssNumber(double value) {
  return peach_animation::numericText(value);
}

Records textRecord(uint32_t field, std::string_view text) {
  Records result(1 + (text.size() + sizeof(peach_style_entry) - 1) / sizeof(peach_style_entry));
  result.front() = {field, PEACH_STYLE_TEXT, {static_cast<double>(text.size()), 0, 0, 0}};
  if (!text.empty()) std::memcpy(result.data() + 1, text.data(), text.size());
  return result;
}

std::optional<Records> resolveProperty(const Property& property, const SpecifiedValue& value,
                                       const LengthContext& context, uint32_t& dependencies,
                                       const Color& current, bool dark) {
  const auto record = [&](uint32_t unit, double first = 0) -> Records {
    return {{property.field, unit, {first, 0, 0, 0}}};
  };
  const auto& keyword = value.keyword;
  const auto tokens = ValueView(value.tokens);
  const auto number = value.math ? evaluateMath(*value.math, context, dependencies) : std::nullopt;
  const bool isNumber = number && number->kind == Unit::Number && std::isfinite(number->value);
  const bool isPercent = number && number->kind == Unit::Percent && std::isfinite(number->value);
  const bool length = number && std::isfinite(number->value) &&
    (number->kind == Unit::Point || (isNumber && !value.math->functional() && (value.inlineNumber || number->value == 0)));
  using enum PropertyKind;
  switch (property.kind) {
    case Keyword: {
      std::string_view member = keyword;
      for (const auto& alias : keywordAliases)
        if (property.name == alias.property && member == alias.keyword) {
          if (alias.member.empty()) return record(PEACH_STYLE_UNSET);
          member = alias.member;
          break;
        }
      if (auto ordinal = propertyOrdinal(property, member)) return record(PEACH_STYLE_NUMBER, *ordinal);
      return {};
    }
    case Text:
      if (property.name == "font-family" ? !validFontFamily(tokens) : value.text.empty()) return {};
      if (property.name == "font-variation-settings") {
        if (tokens.size() == 1 && tokens.front().kind == Kind::Ident && cssEqual(tokens.front().text, "normal"))
          return record(PEACH_STYLE_UNSET);
        if (peach_text::fontVariationAxes(value.text).empty()) return {};
      }
      return textRecord(property.field, value.text);
    case Tracks: case GridLine: {
      auto text = gridValue(tokens, context, dependencies, property.kind == GridLine);
      if (text.empty()) return {};
      return textRecord(property.field, text);
    }
    case Color: {
      const auto rgba = value.color ? value.color : resolveColor(tokens, current, dark, dependencies);
      if (!rgba) return {};
      return Records{{property.field, PEACH_STYLE_NUMBER, {(*rgba)[0], (*rgba)[1], (*rgba)[2], (*rgba)[3]}}};
    }
    case Number:
      if (isNumber) return record(PEACH_STYLE_NUMBER, number->value);
      return {};
    case Integer:
      if (property.name == "z-index" && keyword == "auto") return record(PEACH_STYLE_UNSET);
      if (isNumber && (value.math->functional() || std::floor(number->value) == number->value))
        return record(PEACH_STYLE_NUMBER, cssInteger(std::floor(number->value + 0.5)));
      return {};
    case Length: case Dimension: case Minimum: case Maximum: case Inset: case Gap:
    case Thickness: case UnderlineOffset: {
      const bool sizing = property.kind == Minimum || property.kind == Maximum ||
          property.name == "width" || property.name == "height" || property.name == "flex-basis";
      if (sizing && (keyword == "min-content" || keyword == "max-content" || keyword == "fit-content")) {
        auto result = textRecord(property.field, keyword);
        result.front().value[1] = keyword == "min-content" ? 1 : keyword == "max-content" ? 2 : 3;
        return result;
      }
      const bool nonnegative = sizing || property.kind == Gap || property.name.starts_with("padding-");
      if (property.kind != Thickness && property.kind != UnderlineOffset &&
          property.field != PEACH_FIELD_shapeMargin && property.field != PEACH_FIELD_textIndent &&
          !number && value.math && value.math->functional()) {
        auto math = *value.math;
        if (normalizeLengthMath(math, context, dependencies)) {
          std::vector<double> program;
          program.reserve(math.instructions().size() * 3);
          for (const auto& item : math.instructions()) {
            program.push_back(static_cast<uint8_t>(item.op));
            program.push_back(static_cast<uint8_t>(item.unit));
            program.push_back(item.value);
          }
          Records result;
          peach_style_store::appendStyleNumbers(result, property.field, program, nonnegative);
          return result;
        }
      }
      if ((property.kind == Minimum && keyword == "auto") || (property.kind == Maximum && keyword == "none") ||
          (property.kind == Inset && keyword == "auto") ||
          ((property.kind == Thickness || property.kind == UnderlineOffset) &&
           (keyword == "auto" || keyword == "initial" || (property.kind == Thickness && keyword == "unset"))))
        return record(PEACH_STYLE_UNSET);
      if (property.kind == Dimension && keyword == "auto") return record(PEACH_STYLE_AUTO);
      if (property.kind == Gap && keyword == "normal") return record(PEACH_STYLE_POINT);
      if (property.kind == Thickness && keyword == "from-font") return record(PEACH_STYLE_POINT, -1);
      if (property.kind == Thickness && number && number->value < 0) return {};
      if ((isPercent || length) && number->value < 0 &&
          nonnegative) {
        if (!value.math->functional()) return {};
        return record(isPercent ? PEACH_STYLE_PERCENT : PEACH_STYLE_POINT);
      }
      if (isPercent) return record(PEACH_STYLE_PERCENT, number->value);
      if (length) return record(PEACH_STYLE_POINT, number->value);
      return {};
    }
    case Weight:
      if (const auto weight = fontWeight(tokens, 400)) return record(PEACH_STYLE_NUMBER, *weight);
      return {};
    case LineHeight:
      if (isNumber && number->value >= 0) return record(PEACH_STYLE_NUMBER, number->value * context.fontSize);
      if (isPercent && number->value >= 0) return record(PEACH_STYLE_NUMBER, number->value * context.fontSize / 100);
      if (length && number->value >= 0) return record(PEACH_STYLE_NUMBER, number->value);
      return {};
    case Opacity:
      if (isNumber || isPercent)
        return record(PEACH_STYLE_NUMBER, std::clamp(number->value / (isPercent ? 100 : 1), 0.0, 1.0));
      return {};
    case Perspective:
      if (keyword == "none") return record(PEACH_STYLE_UNSET);
      if (length && (number->value >= 0 || value.math->functional()))
        return record(PEACH_STYLE_POINT, std::max(0.0, number->value));
      return {};
    case StrokeWidth: {
      if (keyword == "thin" || keyword == "medium" || keyword == "thick")
        return record(PEACH_STYLE_NUMBER, keyword == "thin" ? 1 : keyword == "medium" ? 3 : 5);
      if (!length || (number->value < 0 && !value.math->functional())) return {};
      const double points = std::max(0.0, number->value);
      if (property.group != StyleGroup::Box || points == 0) return record(PEACH_STYLE_NUMBER, points);
      // a border width snaps to whole device pixels, never below one
      dependencies |= Environment;
      return record(PEACH_STYLE_NUMBER,
          std::max(1.0, std::floor(points * context.resolution)) / context.resolution);
    }
    case Radius: {
      const auto terms = valueTerms(tokens);
      if (terms.empty() || terms.size() > 2) return {};
      if (auto radius = cornerRadius(property.field, terms[0], terms.size() == 2 ? terms[1] : ValueView{},
                                     context, dependencies, value.inlineNumber)) return Records{*radius};
      return {};
    }
    case PixelNumber:
      if (length) return record(PEACH_STYLE_NUMBER, number->value);
      return {};
    case Position:
      return resolvePosition(property.field, tokens, context, dependencies);
    case InitialLetter: {
      if (keyword == "normal") return record(PEACH_STYLE_UNSET);
      const auto terms = valueTerms(tokens);
      if (terms.empty() || terms.size() > 2) return {};
      double size = 0, sink = 0;
      int syntax = 0;
      for (const auto term : terms) {
        const auto ident = term.size() == 1 && term.front().kind == ValueTokenKind::Ident ?
            term.front().text : std::string_view{};
        if (cssEqual(ident, "drop") || cssEqual(ident, "raise")) {
          if (syntax) return {};
          syntax = cssEqual(ident, "drop") ? 2 : 3;
          continue;
        }
        const auto math = parseMath(term);
        const auto number = math ? evaluateMath(*math, context, dependencies) : std::nullopt;
        if (!number || number->kind != Unit::Number || !std::isfinite(number->value)) return {};
        if (!size) {
          if (number->value < 1 && !math->functional()) return {};
          size = std::clamp(number->value, 1.0, 2147483647.0);
        } else {
          if (syntax || (!math->functional() &&
              (number->value < 1 || std::trunc(number->value) != number->value))) return {};
          sink = std::clamp(std::floor(number->value + 0.5), 1.0, 2147483647.0);
          syntax = 1;
        }
      }
      if (!size) return {};
      if (!sink) sink = syntax == 3 ? 1 : std::floor(size);
      return Records{{property.field, PEACH_STYLE_NUMBER, {size, sink, double(syntax), 0}}};
    }
    case VerticalAlign:
      if (keyword == "baseline" || keyword == "middle" || keyword == "top" || keyword == "bottom" ||
          keyword == "text-top" || keyword == "text-bottom" || keyword == "sub" || keyword == "super" ||
          ((isPercent || (length && tokens.front().kind == Kind::Dimension && tokens.front().text == "px")) &&
           !value.math->functional()))
        return textRecord(property.field, value.text);
      return {};
    case Spacing: {
      const auto terms = valueTerms(tokens);
      if (terms.empty() || terms.size() > 2) return {};
      const auto x = pointValue(terms[0], context, dependencies, value.inlineNumber);
      const auto y = terms.size() == 1 ? x : pointValue(terms[1], context, dependencies);
      if (x && y && *x >= 0 && *y >= 0) return Records{{property.field, PEACH_STYLE_NUMBER, {*x, *y, 0, 0}}};
      return {};
    }
    case Ratio: {
      auto terms = tokens;
      bool fallback = false;
      if (!terms.empty() && terms.front().kind == Kind::Ident && cssEqual(terms.front().text, "auto")) {
        fallback = true;
        terms = trimValue(terms.subspan(1));
      } else if (!terms.empty() && terms.back().kind == Kind::Ident && cssEqual(terms.back().text, "auto")) {
        fallback = true;
        terms = trimValue(terms.first(terms.size() - 1));
      }
      if (fallback && terms.empty()) return record(PEACH_STYLE_UNSET);
      const auto slash = valueSeparator(terms, Kind::Delim, "/");
      const auto top = trimValue(terms.first(slash));
      const auto bottom = slash == terms.size() ? ValueView{} : trimValue(terms.subspan(slash + 1));
      if (top.size() != 1 || top.front().kind != Kind::Number || top.front().number < 0 ||
          (slash != terms.size() && (bottom.size() != 1 || bottom.front().kind != Kind::Number || bottom.front().number < 0)))
        return {};
      if (top.front().number == 0 || (!bottom.empty() && bottom.front().number == 0)) return record(PEACH_STYLE_UNSET);
      const auto parsed = top.front().number / (bottom.empty() ? 1 : bottom.front().number);
      const double ratio = value.inlineNumber ? parsed : static_cast<float>(parsed);
      if (!std::isfinite(ratio) || ratio <= 0) return {};
      return Records{{fallback ? PEACH_FIELD__cssReplacedRatio : property.field, PEACH_STYLE_NUMBER, {ratio, 0, 0, 0}}};
    }
  }
  return {};
}

}  // namespace peach::css

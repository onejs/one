#include "value_effects.h"
#include "../shadow_style.h"

#include "../../peach_core_closure.h"
#include "../peach_core_closure_fields.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <numbers>
#include <span>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;
using Unit = QuantityKind;

std::string_view ident(ValueView value) {
  const auto* token = value.data();
  if (value.size() != 1 || token->kind != Kind::Ident) return {};
  return {token->text.data(), token->text.size()};
}

bool word(ValueView value, std::string_view name) { return cssEqual(ident(value), name); }

bool reset(ValueView value) {
  return word(value, "none") || word(value, "initial") || word(value, "unset");
}

std::vector<ValueView> split(ValueView input, Kind kind, std::string_view delim = {}) {
  std::vector<ValueView> result;
  for (;;) {
    const auto end = valueSeparator(input, kind, delim);
    result.push_back(trimValue(input.first(end)));
    if (end == input.size()) return result;
    input = input.subspan(end + 1);
  }
}

std::optional<Quantity> quantity(ValueView value, const LengthContext& lengths, uint32_t& reads) {
  auto math = parseMath(value);
  if (!math) return {};
  auto result = evaluateMath(*math, lengths, reads);
  if (result && std::isfinite(result->value)) return result;
  return {};
}

std::optional<double> number(ValueView value, const LengthContext& lengths, uint32_t& reads, bool percent = false) {
  if (auto result = quantity(value, lengths, reads)) {
    if (result->kind == Unit::Number) return result->value;
    if (percent && result->kind == Unit::Percent) return result->value / 100;
  }
  return {};
}

void matrix(Records& result, const std::array<double, 16>& values) {
  for (size_t i = 0; i < 4; ++i)
    result.push_back({PEACH_FIELD_transform, static_cast<uint32_t>(PEACH_TRANSFORM_MATRIX_0 + i),
                      {values[4 * i], values[4 * i + 1], values[4 * i + 2], values[4 * i + 3]}});
}

bool transformOperation(Records& result, std::string_view function, std::span<const ValueView> args,
                        const LengthContext& lengths, uint32_t& reads) {
  if (function.empty()) return false;
  const auto output = [&](uint32_t unit, double value) {
    result.push_back({PEACH_FIELD_transform, unit, {value, 0, 0, 0}});
  };
  const auto is = [&](std::string_view name) { return cssEqual(function, name); };
  const char lead = function[0] >= 'A' && function[0] <= 'Z' ? char(function[0] + ('a' - 'A')) : function[0];
  const auto emitTranslate = [&](unsigned axis, size_t minArgs, size_t maxArgs) {
    if (args.size() < minArgs || args.size() > maxArgs) return false;
    for (auto arg : args) {
      auto resolved = lengthPair(arg, lengths, reads);
      if (!resolved || (resolved->relative && axis == 2)) return false;
      if (!resolved->relative || resolved->points) output(PEACH_TRANSFORM_TRANSLATE_X + axis, resolved->points);
      if (resolved->relative) output(PEACH_TRANSFORM_TRANSLATE_X_PERCENT + axis, resolved->percent);
      ++axis;
    }
    return true;
  };
  const auto emitScale = [&](unsigned axis, size_t minArgs, size_t maxArgs, bool duplicate) {
    if (args.size() < minArgs || args.size() > maxArgs) return false;
    for (auto arg : args) {
      auto factor = number(arg, lengths, reads, true);
      if (!factor) return false;
      output(PEACH_TRANSFORM_SCALE_X + axis, *factor);
      if (duplicate && args.size() == 1) output(PEACH_TRANSFORM_SCALE_Y, *factor);
      ++axis;
    }
    return true;
  };
  const auto emitAngle = [&](uint32_t unit) {
    if (args.size() != 1) return false;
    if (auto angle = angleValue(args[0], lengths, reads)) {
      output(unit, *angle);
      return true;
    }
    return false;
  };
  switch (function.size()) {
    case 4:
      if (lead == 's' && is("skew")) {
        if (args.empty() || args.size() > 2) return false;
        const auto x = angleValue(args[0], lengths, reads);
        const auto y = args.size() > 1 ? angleValue(args[1], lengths, reads) : std::optional<double>(0);
        if (!x || !y) return false;
        matrix(result, {1, std::tan(*y), 0, 0, std::tan(*x), 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1});
        return true;
      }
      return false;
    case 5:
      if (lead != 's') return false;
      if (is("scale")) return emitScale(0, 1, 2, true);
      if (is("skewx")) return emitAngle(PEACH_TRANSFORM_SKEW_X);
      if (is("skewy")) return emitAngle(PEACH_TRANSFORM_SKEW_Y);
      return false;
    case 6:
      if (lead == 'r' && is("rotate")) return emitAngle(PEACH_TRANSFORM_ROTATE_Z);
      if (lead == 's') {
        if (is("scalex")) return emitScale(0, 1, 1, false);
        if (is("scaley")) return emitScale(1, 1, 1, false);
        if (is("scalez")) return emitScale(2, 1, 1, false);
      } else if (lead == 'm' && is("matrix")) {
        if (args.size() != 6u) return false;
        std::array<double, 6> values{};
        for (size_t i = 0; i < 6u; ++i) {
          auto value = number(args[i], lengths, reads);
          if (!value) return false;
          values[i] = *value;
        }
        matrix(result, {values[0], values[1], 0, 0, values[2], values[3], 0, 0,
                        0, 0, 1, 0, values[4], values[5], 0, 1});
        return true;
      }
      return false;
    case 7:
      if (lead == 'r') {
        if (is("rotatez")) return emitAngle(PEACH_TRANSFORM_ROTATE_Z);
        if (is("rotatex")) return emitAngle(PEACH_TRANSFORM_ROTATE_X);
        if (is("rotatey")) return emitAngle(PEACH_TRANSFORM_ROTATE_Y);
      } else if (lead == 's' && is("scale3d")) {
        return emitScale(0, 3, 3, false);
      }
      return false;
    case 8:
      if (lead == 'r' && is("rotate3d")) {
        if (args.size() != 4) return false;
        const auto a = number(args[0], lengths, reads), b = number(args[1], lengths, reads), d = number(args[2], lengths, reads);
        const auto angle = angleValue(args[3], lengths, reads);
        if (!a || !b || !d || !angle) return false;
        const double size = std::hypot(*a, *b, *d);
        if (!size) output(PEACH_TRANSFORM_ROTATE_Z, 0);
        else {
          const double x = *a / size, y = *b / size, z = *d / size;
          const double c = std::cos(*angle), s = std::sin(*angle), t = 1 - c;
          matrix(result, {x * x * t + c, y * x * t + z * s, z * x * t - y * s, 0,
                          x * y * t - z * s, y * y * t + c, z * y * t + x * s, 0,
                          x * z * t + y * s, y * z * t - x * s, z * z * t + c, 0, 0, 0, 0, 1});
        }
        return true;
      }
      if (lead == 'm' && is("matrix3d")) {
        if (args.size() != 16u) return false;
        std::array<double, 16> values{};
        for (size_t i = 0; i < 16u; ++i) {
          auto value = number(args[i], lengths, reads);
          if (!value) return false;
          values[i] = *value;
        }
        matrix(result, values);
        return true;
      }
      return false;
    case 9:
      return lead == 't' && is("translate") && emitTranslate(0, 1, 2);
    case 10:
      if (lead != 't') return false;
      if (is("translatex")) return emitTranslate(0, 1, 1);
      if (is("translatey")) return emitTranslate(1, 1, 1);
      if (is("translatez")) return emitTranslate(2, 1, 1);
      return false;
    case 11:
      if (lead == 't' && is("translate3d")) return emitTranslate(0, 3, 3);
      if (lead == 'p' && is("perspective")) {
        if (args.size() != 1) return false;
        double coefficient = 0;
        if (!word(args[0], "none")) {
          const auto distance = pointValue(args[0], lengths, reads);
          if (!distance || (*distance < 0 && args[0].front().kind != Kind::Function)) return false;
          coefficient = -1 / std::max(1.0, *distance);
        }
        result.push_back({PEACH_FIELD_transform, PEACH_TRANSFORM_PERSPECTIVE, {coefficient, 1, 0, 0}});
        return true;
      }
      return false;
    default:
      return false;
  }
}

void appendLength(std::string& result, const LengthPair& length) {
  result += ' ' + cssNumber(length.points) + ' ' + cssNumber(length.percent / 100);
}

LengthPair fromEnd(LengthPair length) { return {-length.points, 100 - length.percent, true}; }

std::optional<std::string> clipShape(ValueView args, const LengthContext& lengths, uint32_t& reads) {
  const auto commands = split(args, Kind::Comma);
  const auto start = valueTerms(commands.front());
  const bool even = !start.empty() && word(start[0], "evenodd");
  const size_t rule = even || (!start.empty() && word(start[0], "nonzero"));
  if (commands.size() < 2 || start.size() < rule + 2 || !word(start[rule], "from")) return {};
  auto origin = positionValue(std::span(start).subspan(rule + 1), lengths, reads, true);
  if (!origin) return {};
  std::string output = even ? "1 M" : "0 M";
  for (const auto& point : *origin) appendLength(output, point);
  for (const auto command : std::span(commands).subspan(1)) {
    const auto slashOffset = valueSeparator(command, Kind::Delim, "/");
    auto terms = valueTerms(command.first(slashOffset));
    if (slashOffset != command.size()) {
      terms.push_back(command.subspan(slashOffset, 1));
      const auto last = valueTerms(command.subspan(slashOffset + 1));
      terms.insert(terms.end(), last.begin(), last.end());
    }
    if (terms.empty()) return {};
    if (word(terms[0], "close") && terms.size() == 1) {
      output += " Z";
      continue;
    }
    if (terms.size() < 3 || (!word(terms[1], "to") && !word(terms[1], "by"))) return {};
    const bool relative = word(terms[1], "by");
    auto arguments = std::span(terms).subspan(2);
    const auto key = [&](std::string_view keyword) {
      return std::find_if(arguments.begin(), arguments.end(), [&](ValueView term) { return word(term, keyword); });
    };
    std::vector<LengthPair> coordinates;
    std::optional<std::pair<double, int>> arcFlags;
    const auto append = [&](std::span<const ValueView> parts, bool offset) {
      if (parts.empty()) return false;
      if (!offset) {
        auto position = positionValue(parts, lengths, reads, true);
        if (!position) return false;
        coordinates.insert(coordinates.end(), position->begin(), position->end());
        return true;
      }
      if (parts.size() != 2) return false;
      for (auto part : parts) {
        auto length = lengthPair(part, lengths, reads);
        if (!length) return false;
        coordinates.push_back(*length);
      }
      return true;
    };
    char verb;
    if (word(terms[0], "hline") || word(terms[0], "vline")) {
      if (arguments.size() != 1) return {};
      const bool x = word(terms[0], "hline");
      auto point = relative ? lengthPair(arguments[0], lengths, reads) : positionAxis(arguments[0], lengths, reads, x);
      if (!point) return {};
      coordinates.push_back(*point);
      verb = x ? 'H' : 'V';
    } else if (word(terms[0], "arc")) {
      const auto isOption = [](ValueView part) {
        return word(part, "of") || word(part, "cw") || word(part, "ccw") ||
               word(part, "large") || word(part, "small") || word(part, "rotate");
      };
      const auto options = std::find_if(arguments.begin(), arguments.end(), isOption);
      if (!append({arguments.begin(), options}, relative)) return {};
      std::optional<LengthPair> x, y;
      double rotation = 0;
      int flags = 0;
      for (auto at = options; at != arguments.end(); ++at) {
        if (word(*at, "of")) {
          if (++at == arguments.end()) return {};
          x = lengthPair(*at, lengths, reads);
          if (!x) return {};
          if (at + 1 != arguments.end() && !isOption(*(at + 1))) {
            y = lengthPair(*++at, lengths, reads);
            if (!y) return {};
          }
        } else if (word(*at, "rotate")) {
          if (++at == arguments.end()) return {};
          const auto angle = angleValue(*at, lengths, reads);
          if (!angle) return {};
          rotation = *angle * 180 / std::numbers::pi;
        } else if (word(*at, "large")) flags |= 1;
        else if (word(*at, "cw")) flags |= 2;
        else if (!word(*at, "small") && !word(*at, "ccw")) return {};
      }
      if (!x) return {};
      coordinates.push_back(*x);
      coordinates.push_back(y.value_or(*x));
      arcFlags.emplace(rotation, flags | (y ? 0 : 4));
      verb = 'A';
    } else {
      const bool smooth = word(terms[0], "smooth"), curve = word(terms[0], "curve");
      const auto with = key("with");
      if (!append({arguments.begin(), with}, relative)) return {};
      if (with == arguments.end()) {
        if (word(terms[0], "move")) verb = 'M';
        else if (word(terms[0], "line")) verb = 'L';
        else if (smooth) verb = 'T';
        else return {};
      } else {
        if (!smooth && !curve) return {};
        const auto slash = std::find_if(with + 1, arguments.end(), [](ValueView part) {
          return part.size() == 1 && part.front().kind == Kind::Delim && part.front().text == "/";
        });
        if (smooth && slash != arguments.end()) return {};
        verb = smooth ? 'S' : slash == arguments.end() ? 'Q' : 'C';
        const auto control = [&](std::span<const ValueView> source) {
          const auto from = std::find_if(source.begin(), source.end(), [](ValueView term) { return word(term, "from"); });
          double anchor = relative;
          if (from != source.end()) {
            if (source.end() - from != 2) return false;
            if (word(*(from + 1), "origin")) anchor = 0;
            else if (word(*(from + 1), "start")) anchor = 1;
            else if (word(*(from + 1), "end")) anchor = 2;
            else return false;
          }
          coordinates.push_back({anchor, 0, false});
          return append({source.begin(), from}, relative || from != source.end());
        };
        if (!control({with + 1, slash}) || (slash != arguments.end() && !control({slash + 1, arguments.end()}))) return {};
      }
    }
    output += ' ';
    output += relative ? static_cast<char>(verb + ('a' - 'A')) : verb;
    for (const auto& point : coordinates) appendLength(output, point);
    if (arcFlags) output += ' ' + cssNumber(arcFlags->first) + ' ' + std::to_string(arcFlags->second);
  }
  return output;
}

std::string filterUrl(std::string_view source) {
  std::string result = "url(";
  for (char c : source) {
    if (c == '\n') result += "\\a ";
    else if (c == '\r') result += "\\d ";
    else if (c == '\f') result += "\\c ";
    else {
      if (std::string_view(" \t()\"'\\").find(c) != source.npos) result += '\\';
      result += c;
    }
  }
  return result + ')';
}

}  // namespace

std::optional<ShadowValue> parseShadow(ValueView value, const LengthContext& lengths, uint32_t& reads,
                                       const Color& current, bool dark, bool box) {
  ShadowValue result;
  std::array<double, 4> distance{};
  size_t count = 0;
  bool hasColor = false;
  bool afterLengths = false;
  for (const auto part : valueTerms(value)) {
    if (word(part, "inset")) {
      if (!box || result.inset) return {};
      result.inset = true;
      afterLengths = count > 0;
    } else if (auto points = pointValue(part, lengths, reads)) {
      if (afterLengths || count == (box ? 4u : 3u)) return {};
      distance[count++] = *points;
    } else {
      if (hasColor) return {};
      hasColor = true;
      afterLengths = count > 0;
      if (!word(part, "currentcolor")) {
        result.color = resolveColor(part, current, dark, reads);
        if (!result.color) return {};
      }
    }
  }
  if (count < 2 || distance[2] < 0) return {};
  result.x = distance[0];
  result.y = distance[1];
  result.blur = distance[2];
  result.spread = distance[3];
  return result;
}

std::optional<std::vector<ShadowValue>> parseBoxShadow(
    ValueView value, const LengthContext& lengths, uint32_t& reads, const Color& current, bool dark) {
  std::vector<ShadowValue> result;
  if (reset(value)) return result;
  for (auto layer : split(value, Kind::Comma)) {
    auto shadow = parseShadow(layer, lengths, reads, current, dark, true);
    if (!shadow) return {};
    result.push_back(*shadow);
  }
  return result;
}

Records shadowRecords(std::span<const ShadowValue> layers, const Color& current) {
  const auto field = PEACH_FIELD_boxShadow;
  Records result{{field, PEACH_STYLE_LIST, {static_cast<double>(layers.size()), 0, 0, 0}}};
  for (const auto& layer : layers) {
    const auto rgba = layer.color.value_or(current);
    peach_style_store::appendNumericBoxShadow(result, field, layer.x, layer.y, layer.blur,
                                             layer.spread, layer.inset, rgba.data(), rgba.data());
  }
  return result;
}

std::optional<FilterOperations> parseFilter(ValueView value, const LengthContext& lengths, uint32_t& reads,
                                       const Color& current, bool dark) {
  FilterOperations result;
  if (reset(value)) return result;
  while (!(value = trimValue(value)).empty()) {
    const auto& token = value.front();
    if (token.kind == Kind::Url) {
      result.push_back(filterUrl(token.text));
      value = value.subspan(1);
      continue;
    }
    if (token.kind != Kind::Function) return {};
    const auto afterOpen = value.subspan(1);
    const auto close = valueSeparator(afterOpen, Kind::CloseParen);
    if (close == afterOpen.size()) return {};
    const auto arg = trimValue(afterOpen.first(close));
    const auto& name = token.text;
    value = afterOpen.subspan(close + 1);
    if (cssEqual(name, "url")) {
      if (arg.size() != 1 || arg.front().kind != Kind::String) return {};
      result.push_back(filterUrl(arg.front().text));
    } else if (cssEqual(name, "drop-shadow")) {
      const auto shadow = parseShadow(arg, lengths, reads, current, dark, false);
      if (!shadow) return {};
      result.push_back(*shadow);
    } else if (cssEqual(name, "blur")) {
      const auto points = arg.empty() ? std::optional<double>(0) : pointValue(arg, lengths, reads);
      if (!points || (*points < 0 && arg.front().kind != Kind::Function)) return {};
      result.push_back("blur(" + cssNumber(std::max(0.0, *points)) + "px)");
    } else if (cssEqual(name, "hue-rotate")) {
      const auto radians = arg.empty() ? std::optional<double>(0) : angleValue(arg, lengths, reads);
      if (!radians) return {};
      result.push_back("hue-rotate(" + cssNumber(*radians) + "rad)");
    } else {
      std::string_view keyword;
      for (const auto candidate : {"brightness", "contrast", "grayscale", "invert",
                                   "opacity", "saturate", "sepia", "-peach-wireframe"})
        if (cssEqual(name, candidate)) keyword = candidate;
      if (keyword.empty()) return {};
      const auto factor = arg.empty() ? std::optional<double>(1) : number(arg, lengths, reads, true);
      if (!factor || (*factor < 0 && arg.front().kind != Kind::Function)) return {};
      const double high = keyword == "invert" || keyword == "opacity" ? 1 : std::max(0.0, *factor);
      result.push_back(std::string(keyword) + '(' + cssNumber(std::clamp(*factor, 0.0, high)) + ')');
    }
  }
  if (result.empty()) return {};
  return result;
}

std::string filterText(const FilterOperations& operations, const Color& current) {
  std::string result;
  for (const auto& operation : operations) {
    if (!result.empty()) result += ' ';
    if (const auto* text = std::get_if<std::string>(&operation)) result += *text;
    else {
      const auto& shadow = std::get<ShadowValue>(operation);
      const auto rgba = shadow.color.value_or(current);
      result += "drop-shadow(" + cssNumber(shadow.x) + ' ' + cssNumber(shadow.y) + ' ' + cssNumber(shadow.blur * 2);
      for (double channel : rgba) result += ' ' + cssNumber(channel);
      result += ')';
    }
  }
  return result;
}

std::optional<Records> transformValue(std::string_view property, ValueView value,
                                      const LengthContext& lengths, uint32_t& reads, bool inlineNumber) {
  Records result;
  if (property == "transform-origin") {
    if (word(value, "initial") || word(value, "unset")) return result;
    const auto terms = valueTerms(value);
    if (terms.empty() || terms.size() > 3) return {};
    const auto z = terms.size() > 2 ? pointValue(terms[2], lengths, reads) : std::optional<double>(0);
    const auto points = inlineNumber && terms.size() == 1 ? pointValue(terms[0], lengths, reads, true) : std::nullopt;
    const auto origin = points ? std::optional(std::array{LengthPair{*points, 0, false}, LengthPair{0, 50, true}}) :
      positionValue(std::span(terms).first(std::min(terms.size(), size_t(2))), lengths, reads);
    if (!origin || !z) return {};
    const auto [a, b] = *origin;
    const auto field = PEACH_FIELD_transformOrigin;
    return Records{{field, PEACH_STYLE_POINT, {a.relative ? a.percent : a.points, b.relative ? b.percent : b.points,
      a.relative ? 2.0 : 1.0, b.relative ? 2.0 : 1.0}},
      {field, PEACH_STYLE_AUTO, {*z, a.relative ? a.points : 0, b.relative ? b.points : 0, 0}}};
  }
  if (reset(value)) return result;
  if (property == "transform") {
    result.reserve(4);
    while (!(value = trimValue(value)).empty()) {
      if (value.front().kind != Kind::Function) return {};
      std::array<ValueView, 16> args;
      size_t count = 0;
      auto remaining = value.subspan(1);
      for (;;) {
        if (count == args.size()) return {};
        // the separator also stops at the function's unmatched closing token.
        const auto end = valueSeparator(remaining, Kind::Comma);
        if (end == remaining.size()) return {};
        args[count++] = trimValue(remaining.first(end));
        const auto separator = remaining[end].kind;
        remaining = remaining.subspan(end + 1);
        if (separator != Kind::Comma) break;
      }
      const size_t first = result.size();
      if (!transformOperation(result, value.front().text, std::span(args).first(count), lengths, reads))
        return {};
      // scalar records share a primitive when they came from one transform function
      if (result[first].unit >= PEACH_TRANSFORM_TRANSLATE_X)
        result[first].value[3] = result.size() - first;
      value = remaining;
    }
    if (result.empty()) return {};
    return result;
  }
  const auto terms = valueTerms(value);
  if (terms.empty()) return {};
  if (inlineNumber && property == "translate" && terms.size() == 1 && terms[0].size() == 1 &&
      terms[0].front().kind == Kind::Number) {
    return Records{{PEACH_FIELD_transform, PEACH_TRANSFORM_TRANSLATE_X, {terms[0].front().number, 0, 0, 0}}};
  }
  if (property == "translate" || property == "scale") {
    const auto function = terms.size() == 3 ? std::string(property) + "3d" : std::string(property);
    if (transformOperation(result, function, terms, lengths, reads)) return result;
  } else if (terms.size() == 1) {
    if (transformOperation(result, "rotate", terms, lengths, reads)) return result;
  } else if (terms.size() == 2) {
    for (const auto axis : {"x", "y", "z"}) {
      if (word(terms[0], axis) || word(terms[1], axis)) {
        const auto angle = word(terms[0], axis) ? terms[1] : terms[0];
        if (transformOperation(result, std::string("rotate") + axis, std::span(&angle, 1), lengths, reads)) return result;
      }
    }
  } else if (terms.size() == 4) {
    if (transformOperation(result, "rotate3d", terms, lengths, reads)) return result;
    const std::array shifted{terms[1], terms[2], terms[3], terms[0]};
    if (transformOperation(result, "rotate3d", shifted, lengths, reads)) return result;
  }
  return {};
}

std::optional<Records> svgTransformAttribute(ValueView value) {
  Records result;
  while (!(value = trimValue(value)).empty()) {
    if (value.front().kind != Kind::Function) return {};
    const auto name = std::string_view(value.front().text);
    const auto args = value.subspan(1);
    const auto close = valueSeparator(args, Kind::CloseParen);
    if (close == args.size()) return {};
    std::array<double, 6> parameters{};
    size_t count = 0;
    for (const auto arg : split(args.first(close), Kind::Comma)) {
      const auto terms = valueTerms(arg);
      if (terms.empty()) return {};
      for (const auto term : terms) {
        if (count == parameters.size() || term.size() != 1 || term.front().kind != Kind::Number ||
            !std::isfinite(term.front().number)) return {};
        parameters[count++] = term.front().number;
      }
    }
    const auto [a, b, c, d, e, f] = parameters;
    const auto put = [&](uint32_t unit, double n) {
      result.push_back({PEACH_FIELD_transform, unit, {n, 0, 0, 0}});
    };
    const double angle = a * (std::numbers::pi / 180);
    if (name == "matrix" && count == 6) {
      matrix(result, {a, b, 0, 0, c, d, 0, 0, 0, 0, 1, 0, e, f, 0, 1});
    } else if (name == "translate" && count <= 2) {
      put(PEACH_TRANSFORM_TRANSLATE_X, a);
      if (count == 2) put(PEACH_TRANSFORM_TRANSLATE_Y, b);
    } else if (name == "scale" && count <= 2) {
      put(PEACH_TRANSFORM_SCALE_X, a);
      put(PEACH_TRANSFORM_SCALE_Y, count == 2 ? b : a);
    } else if (name == "rotate" && (count == 1 || count == 3)) {
      if (count == 3) {
        put(PEACH_TRANSFORM_TRANSLATE_X, b);
        put(PEACH_TRANSFORM_TRANSLATE_Y, c);
      }
      put(PEACH_TRANSFORM_ROTATE_Z, angle);
      if (count == 3) {
        put(PEACH_TRANSFORM_TRANSLATE_X, -b);
        put(PEACH_TRANSFORM_TRANSLATE_Y, -c);
      }
    } else if ((name == "skewX" || name == "skewY") && count == 1) {
      put(name == "skewX" ? PEACH_TRANSFORM_SKEW_X : PEACH_TRANSFORM_SKEW_Y, angle);
    } else return {};
    value = trimValue(args.subspan(close + 1));
    if (!value.empty() && value.front().kind == Kind::Comma) {
      value = trimValue(value.subspan(1));
      if (value.empty()) return {};
    }
  }
  if (result.empty()) return {};
  return result;
}

std::optional<std::string> clipRectValue(ValueView value, const LengthContext& lengths, uint32_t& reads) {
  if (word(value, "auto") || word(value, "initial") || word(value, "unset")) return std::string{};
  if (value.size() < 3 || value.front().kind != Kind::Function || !cssEqual(value.front().text, "rect") ||
      value.back().kind != Kind::CloseParen) return {};
  const auto args = value.subspan(1, value.size() - 2);
  auto terms = split(args, Kind::Comma);
  if (terms.size() == 1) terms = valueTerms(args);
  if (terms.size() != 4) return {};
  std::string result;
  for (size_t i = 0; i < terms.size(); ++i) {
    if (word(terms[i], "auto")) appendLength(result, {0, i == 1 || i == 2 ? 100.0 : 0, true});
    else if (auto points = lengthPair(terms[i], lengths, reads); points && !points->relative) appendLength(result, *points);
    else return {};
  }
  return result.substr(1);
}

std::optional<std::string> shapeOutsideValue(ValueView value, const LengthContext& lengths, uint32_t& reads) {
  bool box = false;
  for (auto term : valueTerms(value)) {
    if (word(term, "fill-box") || word(term, "stroke-box") || word(term, "view-box")) return {};
    box |= word(term, "margin-box") || word(term, "border-box") || word(term, "padding-box") || word(term, "content-box");
  }
  auto shape = clipPathValue(value, lengths, reads);
  if (!shape || shape->empty()) return shape;
  // path(), shape() and url() images have no float area here yet
  if (shape->size() < 3 || (*shape)[1] != ' ' || shape->find_first_of("bceip", 2) != 2) return {};
  if (!box) (*shape)[0] = '3';
  return shape;
}

std::optional<std::string> clipPathValue(ValueView value, const LengthContext& lengths, uint32_t& reads) {
  if (reset(value)) return std::string{};
  auto terms = valueTerms(value);
  if (terms.size() == 1) {
    auto term = terms.front();
    const bool quoted = term.size() >= 3 && term.front().kind == Kind::Function &&
        cssEqual(term.front().text, "url") && term.back().kind == Kind::CloseParen;
    if (quoted) term = trimValue(term.subspan(1, term.size() - 2));
    if (term.size() == 1 && term.front().kind == (quoted ? Kind::String : Kind::Url) &&
        term.front().text.starts_with('#') && term.front().text.size() > 1)
      return term.front().text;
  }
  if (terms.empty() || terms.size() > 2) return {};
  int box = 0;
  ValueView shape;
  for (auto term : terms) {
    if (term.front().kind == Kind::Function) {
      if (!shape.empty() || term.back().kind != Kind::CloseParen) return {};
      shape = term;
    } else if (word(term, "border-box") || word(term, "stroke-box") || word(term, "view-box")) box = 0;
    else if (word(term, "padding-box")) box = 1;
    else if (word(term, "content-box") || word(term, "fill-box")) box = 2;
    else if (word(term, "margin-box")) box = 3;
    else return {};
  }
  const auto prefix = std::to_string(box);
  if (shape.empty()) return prefix + " b";
  const auto name = shape.front().text;
  const auto args = trimValue(shape.subspan(1, shape.size() - 2));
  if (cssEqual(name, "shape")) {
    if (auto path = clipShape(args, lengths, reads)) return prefix + " q " + *path;
    return {};
  }
  if (cssEqual(name, "path")) {
    const auto parts = split(args, Kind::Comma);
    if (parts.size() > 2 || (parts.size() == 2 && !word(parts[0], "nonzero") && !word(parts[0], "evenodd"))) return {};
    const auto path = parts.back();
    if (path.size() != 1 || path.front().kind != Kind::String ||
        path.front().text.find_first_not_of(" \t\r\n\f") == std::string::npos) return {};
    return prefix + (word(parts[0], "evenodd") ? " s 1 " : " s 0 ") + path.front().text;
  }
  if (cssEqual(name, "polygon")) {
    const auto vertices = split(args, Kind::Comma);
    const bool rule = !vertices.empty() && (word(vertices[0], "evenodd") || word(vertices[0], "nonzero"));
    const auto start = static_cast<size_t>(rule);
    if (vertices.size() < start + 3) return {};
    std::string result = prefix + (rule && word(vertices[0], "evenodd") ? " p 1" : " p 0");
    for (auto vertex : std::span(vertices).subspan(start)) {
      auto pair = valueTerms(vertex);
      if (pair.size() != 2) return {};
      for (auto coordinate : pair) {
        auto length = lengthPair(coordinate, lengths, reads);
        if (!length) return {};
        appendLength(result, *length);
      }
    }
    return result;
  }
  const auto inner = valueTerms(args);
  if (cssEqual(name, "circle") || cssEqual(name, "ellipse")) {
    const bool circle = cssEqual(name, "circle");
    const auto at = std::find_if(inner.begin(), inner.end(), [](ValueView term) { return word(term, "at"); });
    const auto radii = std::span(inner.begin(), at);
    const auto position = at == inner.end() ? std::span<const ValueView>{} : std::span(at + 1, inner.end());
    if ((!radii.empty() && radii.size() != (circle ? 1u : 2u)) ||
        (at != inner.end() && position.empty())) return {};
    std::string result = prefix + (circle ? " c" : " e");
    auto center = positionValue(position, lengths, reads, true);
    if (!center) return {};
    for (const auto& coordinate : *center) appendLength(result, coordinate);
    for (unsigned i = 0; i < (circle ? 1u : 2u); ++i) {
      if (i >= radii.size() || word(radii[i], "closest-side")) appendLength(result, {-1, 0, false});
      else if (word(radii[i], "farthest-side")) appendLength(result, {-2, 0, false});
      else if (auto radius = lengthPair(radii[i], lengths, reads)) {
        if (radii[i].size() == 1 && radii[i].front().number < 0) return {};
        if (!radius->relative) radius->points = std::max(0.0, radius->points);
        appendLength(result, *radius);
      } else return {};
    }
    return result;
  }
  const bool rect = cssEqual(name, "rect"), xywh = cssEqual(name, "xywh"), inset = cssEqual(name, "inset");
  if (!rect && !xywh && !inset) return {};
  const auto round = std::find_if(inner.begin(), inner.end(), [](ValueView term) { return word(term, "round"); });
  auto offsets = std::span(inner.begin(), round);
  if (offsets.empty() || offsets.size() > 4 || (!inset && offsets.size() != 4)) return {};
  const auto four = [&](std::span<const ValueView> parts, bool allowAuto) -> std::optional<std::array<LengthPair, 4>> {
    if (parts.empty() || parts.size() > 4) return {};
    const std::array index{size_t(0), parts.size() > 1 ? size_t(1) : 0,
      parts.size() > 2 ? size_t(2) : 0, parts.size() > 3 ? size_t(3) : parts.size() > 1 ? size_t(1) : 0};
    std::array<LengthPair, 4> result;
    for (size_t i = 0; i < 4; ++i) {
      const auto term = parts[index[i]];
      if (allowAuto && word(term, "auto")) result[i] = {0, i == 1 || i == 2 ? 100.0 : 0, true};
      else if (auto point = lengthPair(term, lengths, reads)) result[i] = *point;
      else return {};
    }
    return result;
  };
  auto edges = four(offsets, rect);
  if (!edges) return {};
  if (rect) {
    (*edges)[1] = fromEnd((*edges)[1]);
    (*edges)[2] = fromEnd((*edges)[2]);
  } else if (xywh) {
    const auto [x, y, w, h] = *edges;
    *edges = {y, fromEnd({x.points + w.points, x.percent + w.percent, true}),
                 fromEnd({y.points + h.points, y.percent + h.percent, true}), x};
  }
  std::string result = prefix + " i";
  for (const auto& edge : *edges) appendLength(result, edge);
  if (round != inner.end()) {
    const auto slash = valueSeparator(args, Kind::Delim, "/");
    const auto rx = std::span(round + 1, inner.end());
    auto x = four(rx, false);
    auto y = x;
    if (slash != args.size()) {
      const auto radii = valueTerms(args.first(slash));
      auto roundAt = std::find_if(radii.begin(), radii.end(), [](ValueView term) { return word(term, "round"); });
      x = four(std::span(roundAt + 1, radii.end()), false);
      y = four(valueTerms(args.subspan(slash + 1)), false);
    }
    const auto radii = args.subspan(size_t(round->data() - args.data()) + round->size());
    if (!x || !y || std::ranges::any_of(valueTerms(radii), [](ValueView term) {
        return term.size() == 1 && term.front().number < 0;
      })) return {};
    for (const auto& edge : *x) appendLength(result, edge);
    for (const auto& edge : *y) appendLength(result, edge);
  }
  return result;
}

ClipPathFrame::ClipPathFrame(std::string authored) : text(std::move(authored)) {
  if (text.starts_with("l ")) shapeOffset = text.find('\n') + 1;
  if (text.size() < shapeOffset + 3 || text[shapeOffset] < '0' ||
      text[shapeOffset] > '3' || text[shapeOffset + 1] != ' ') return;
  const auto shape = text[shapeOffset + 2];
  if (shape != 'i' && shape != 'c' && shape != 'e' && shape != 'p') return;
  prefix = shapeOffset + (shape == 'p' ? 5 : 3);
  if (prefix > text.size()) return;
  const char* p = text.c_str() + prefix;
  while (*p) {
    char* end;
    const double points = std::strtod(p, &end);
    if (end == p) { lengths.clear(); return; }
    p = end;
    const double fraction = std::strtod(p, &end);
    if (end == p) { lengths.clear(); return; }
    p = end;
    lengths.push_back({points, fraction * 100, fraction != 0});
  }
  if (shape == 'i' && lengths.size() == 4) lengths.resize(12);
}

std::string interpolateClipPath(const ClipPathFrame& from, const ClipPathFrame& to, double fraction) {
  if (from.text == to.text) return from.text;
  const auto discrete = [&] { return fraction < .5 ? from.text : to.text; };
  if (from.lengths.empty() || from.lengths.size() != to.lengths.size() ||
      from.text.substr(0, from.prefix) != to.text.substr(0, to.prefix)) return discrete();
  const auto shape = from.text[from.shapeOffset + 2];
  if (shape == 'c' || shape == 'e') {
    const auto keyword = [](const LengthPair& radius) { return !radius.relative && radius.points < 0; };
    for (size_t i = 2; i < from.lengths.size(); ++i)
      if (keyword(from.lengths[i]) || keyword(to.lengths[i])) return discrete();
  }
  std::string result = from.text.substr(0, from.prefix);
  for (size_t i = 0; i < from.lengths.size(); ++i) {
    const auto& a = from.lengths[i];
    const auto& b = to.lengths[i];
    appendLength(result, {std::lerp(a.points, b.points, fraction),
                         std::lerp(a.percent, b.percent, fraction), true});
  }
  return result;
}


std::optional<double> parseStyleTime(ValueView value) {
  const auto timeUnit = [](const ValueToken& token) -> double {
    if (token.kind != Kind::Dimension) return 0;
    if (cssEqual(token.text, "ms")) return 1;
    return cssEqual(token.text, "s") ? 1000 : 0;
  };
  if (value.size() == 1) {
    const auto scale = timeUnit(value.front());
    return scale ? std::optional{value.front().number * scale} : std::nullopt;
  }
  ValueTokens normalized(value.begin(), value.end());
  for (auto& token : normalized) {
    if (token.kind != Kind::Dimension) continue;
    const double scale = timeUnit(token);
    if (!scale) return {};
    token.text = "px";
    token.spelling.clear();
    token.number *= scale;
  }
  uint32_t reads = 0;
  const auto result = quantity(normalized, {}, reads);
  return result && result->kind == Unit::Point ? std::optional{result->value} : std::nullopt;
}

std::optional<TimingCurve> parseStyleTimingCurve(ValueView value) {
  static const std::pair<std::string_view, TimingCurve> names[] = {
    {"ease", {}}, {"linear", {{0, 0, 1, 1}}},
    {"ease-in", {{0.42, 0, 1, 1}}}, {"ease-out", {{0, 0, 0.58, 1}}},
    {"ease-in-out", {{0.42, 0, 0.58, 1}}},
    {"step-start", {{1, 1, 1, 0}, true}}, {"step-end", {{1, 0, 1, 0}, true}},
  };
  for (const auto& [name, curve] : names)
    if (word(value, name)) return curve;
  if (value.size() < 3 || value.front().kind != Kind::Function ||
      value.back().kind != Kind::CloseParen) return {};
  const auto terms = split(value.subspan(1, value.size() - 2), Kind::Comma);
  uint32_t reads = 0;
  if (cssEqual(value.front().text, "linear")) {
    if (terms.size() < 2) return {};
    TimingCurve curve;
    auto& points = curve.linear;
    constexpr double missing = std::numeric_limits<double>::quiet_NaN();
    for (const auto term : terms) {
      std::optional<double> output;
      std::array<double, 2> positions{};
      size_t count = 0;
      const auto components = valueTerms(term);
      for (size_t i = 0; i < components.size(); ++i) {
        const auto part = quantity(components[i], {}, reads);
        if (!part) return {};
        if (part->kind == Unit::Number && !output && !(i == 1 && components.size() == 3)) {
          output = part->value;
        } else if (part->kind == Unit::Percent && count < positions.size()) {
          positions[count++] = part->value / 100;
        } else return {};
      }
      if (!output) return {};
      points.insert(points.end(), {count ? positions[0] : missing, *output});
      if (count == 2) points.insert(points.end(), {positions[1], *output});
    }
    if (std::isnan(points.front())) points.front() = 0;
    if (std::isnan(points[points.size() - 2])) points[points.size() - 2] = 1;
    for (size_t left = 0, right = 2; right < points.size(); right += 2) {
      if (std::isnan(points[right])) continue;
      points[right] = std::max(points[left], points[right]);
      for (size_t at = left + 2; at < right; at += 2)
        points[at] = std::lerp(points[left], points[right], double(at - left) / (right - left));
      left = right;
    }
    return curve;
  }
  if (cssEqual(value.front().text, "cubic-bezier")) {
    if (terms.size() != 4) return {};
    TimingCurve curve;
    for (size_t at = 0; at < terms.size(); ++at) {
      const auto axis = number(terms[at], {}, reads);
      if (!axis || (!(at & 1) && (*axis < 0 || *axis > 1))) return {};
      curve.values[at] = *axis;
    }
    return curve;
  }
  if (!cssEqual(value.front().text, "steps") || terms.size() > 2) return {};
  const auto intervals = number(terms.front(), {}, reads);
  if (!intervals || *intervals < 1 || *intervals > INT32_MAX || *intervals != std::floor(*intervals)) return {};
  auto position = terms.size() == 2 ? ident(terms.back()) : "end";
  double first = 0, jumps = *intervals;
  if (cssEqual(position, "jump-both")) { first = 1; ++jumps; }
  else if (cssEqual(position, "jump-none")) --jumps;
  else if (cssEqual(position, "start") || cssEqual(position, "jump-start")) first = 1;
  else if (!cssEqual(position, "end") && !cssEqual(position, "jump-end")) return {};
  if (jumps < 1) return {};
  return TimingCurve{{*intervals, first, jumps, 0}, true};
}

std::optional<StyleTiming> TransitionList::find(std::string_view property, bool rtl) const {
  for (size_t at = properties.size(); at-- > 0;) {
    const auto* shorthand = shorthandFor(properties[at]);
    const auto parts = shorthand ? std::span(shorthand->parts).first(shorthand->count) : std::span<const std::string_view>{};
    const auto name = physicalProperty(properties[at], rtl);
    const bool border = property.starts_with("border-");
    if (cssEqual(name, "all") || cssEqual(name, property) ||
        std::ranges::any_of(parts, [&](auto part) { return physicalProperty(part, rtl) == property; }) ||
        (border && ((cssEqual(name, "border-width") && property.ends_with("-width")) ||
                    (cssEqual(name, "border-color") && property.ends_with("-color")) ||
                    (cssEqual(name, "border-radius") && property.ends_with("-radius")) ||
                    (cssEqual(name, "border") && (property.ends_with("-width") || property.ends_with("-color"))))) ||
        (cssEqual(name, "outline") && property.starts_with("outline-") && property != "outline-offset"))
      return StyleTiming{durations[at % durations.size()], delays[at % delays.size()],
        curves[at % curves.size()], discrete[at % discrete.size()]};
  }
  return {};
}

bool transitionProperty(std::string_view name) {
  return name == "transition" || name == "transition-property" ||
      name == "transition-duration" || name == "transition-delay" ||
      name == "transition-timing-function" || name == "transition-behavior";
}

bool applyTransition(TransitionList& list, std::string_view name, ValueView value) {
  value = trimValue(value);
  if (value.empty()) return false;
  const bool initial = word(value, "initial") || word(value, "unset");
  const auto items = split(value, Kind::Comma);
  TransitionList next;
  next.properties.clear();
  next.durations.clear();
  next.delays.clear();
  next.curves.clear();
  next.discrete.clear();
  for (auto item : items) {
    if (item.empty()) return false;
    if (name == "transition") {
      StyleTiming timing;
      unsigned times = 0;
      bool ease = false, behavior = false;
      std::string_view property;
      if (!initial) for (const auto term : valueTerms(item)) {
        if (const auto time = parseStyleTime(term)) {
          if (!std::isfinite(*time) || times == 2 || (!times && *time < 0)) return false;
          if (times++ == 0) timing.duration = *time;
          else timing.delay = *time;
        } else if (const auto curve = parseStyleTimingCurve(term)) {
          if (ease) return false;
          ease = true;
          timing.curve = *curve;
        } else if (word(term, "normal") || word(term, "allow-discrete")) {
          if (behavior) return false;
          behavior = true;
          timing.allowDiscrete = word(term, "allow-discrete");
        } else {
          if (!property.empty() || ident(term).empty()) return false;
          property = ident(term);
        }
      }
      next.properties.emplace_back(property.empty() ? "all" : property);
      next.durations.push_back(timing.duration);
      next.delays.push_back(timing.delay);
      next.curves.push_back(timing.curve);
      next.discrete.push_back(timing.allowDiscrete);
    } else if (name == "transition-property") {
      const auto property = initial ? "all" : ident(item);
      if (property.empty()) return false;
      next.properties.emplace_back(property);
    } else if (name == "transition-timing-function") {
      const auto curve = initial ? std::optional{TimingCurve{}} : parseStyleTimingCurve(item);
      if (!curve) return false;
      next.curves.push_back(*curve);
    } else if (name == "transition-behavior") {
      const bool allow = word(item, "allow-discrete");
      if (!initial && !allow && !word(item, "normal")) return false;
      next.discrete.push_back(allow);
    } else {
      const auto time = initial ? std::optional{0.0} : parseStyleTime(item);
      if (!time || !std::isfinite(*time) || (name == "transition-duration" && *time < 0)) return false;
      (name == "transition-duration" ? next.durations : next.delays).push_back(*time);
    }
  }
  if (next.properties.size() > 1 && std::ranges::any_of(next.properties, [](const auto& name) {
    return cssEqual(name, "none");
  })) return false;
  if (!next.properties.empty()) list.properties = std::move(next.properties);
  if (!next.durations.empty()) list.durations = std::move(next.durations);
  if (!next.delays.empty()) list.delays = std::move(next.delays);
  if (!next.curves.empty()) list.curves = std::move(next.curves);
  if (!next.discrete.empty()) list.discrete = std::move(next.discrete);
  return true;
}

std::string serializeTimingCurve(const TimingCurve& curve) {
  if (!curve.linear.empty()) {
    std::string out = "linear(";
    for (size_t i = 0; i + 1 < curve.linear.size(); i += 2) {
      if (i) out += ", ";
      out += cssNumber(curve.linear[i + 1]);
      if (i != 0 && i + 2 < curve.linear.size()) out += " " + cssNumber(curve.linear[i] * 100) + "%";
    }
    return out + ")";
  }
  if (curve.stepped) {
    const double intervals = curve.values[0], first = curve.values[1], jumps = curve.values[2];
    if (intervals == 1 && first == 1 && jumps == 1) return "steps(1, start)";
    if (intervals == 1 && first == 0 && jumps == 1) return "steps(1, end)";
    const char* pos = first == 1 && jumps > intervals ? "jump-both"
        : first == 0 && jumps < intervals ? "jump-none"
        : first == 1 ? "start" : "end";
    return "steps(" + cssNumber(intervals) + ", " + pos + ")";
  }
  const auto& v = curve.values;
  if (v == std::array{0.25, 0.1, 0.25, 1.0}) return "ease";
  if (v == std::array{0.0, 0.0, 1.0, 1.0}) return "linear";
  if (v == std::array{0.42, 0.0, 1.0, 1.0}) return "ease-in";
  if (v == std::array{0.0, 0.0, 0.58, 1.0}) return "ease-out";
  if (v == std::array{0.42, 0.0, 0.58, 1.0}) return "ease-in-out";
  return "cubic-bezier(" + cssNumber(v[0]) + ", " + cssNumber(v[1]) + ", " +
      cssNumber(v[2]) + ", " + cssNumber(v[3]) + ")";
}

std::optional<std::string> computedTransitionProperty(const TransitionList* list, std::string_view property) {
  const auto join = [](size_t count, auto format) {
    std::string out;
    for (size_t i = 0; i < count; ++i) {
      if (i) out += ", ";
      out += format(i);
    }
    return out;
  };
  if (property == "transition-property") {
    if (!list || list->properties.empty()) return std::string("all");
    return join(list->properties.size(), [&](size_t i) { return list->properties[i]; });
  }
  if (property == "transition-duration") {
    if (!list || list->durations.empty()) return std::string("0s");
    return join(list->durations.size(), [&](size_t i) { return cssNumber(list->durations[i] / 1000.0) + "s"; });
  }
  if (property == "transition-delay") {
    if (!list || list->delays.empty()) return std::string("0s");
    return join(list->delays.size(), [&](size_t i) { return cssNumber(list->delays[i] / 1000.0) + "s"; });
  }
  if (property == "transition-timing-function") {
    if (!list || list->curves.empty()) return std::string("ease");
    return join(list->curves.size(), [&](size_t i) { return serializeTimingCurve(list->curves[i]); });
  }
  if (property == "transition-behavior") {
    if (!list || list->discrete.empty()) return std::string("normal");
    return join(list->discrete.size(), [&](size_t i) -> std::string {
      return list->discrete[i] ? "allow-discrete" : "normal";
    });
  }
  return {};
}

}  // namespace peach::css

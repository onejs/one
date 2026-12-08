#include "query_values.h"

#include "value_properties.h"

#include <algorithm>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;
using Feature = QueryFeature;
using Compare = QueryComparison;
using Result = QueryResult;

bool keyword(ValueView value, std::string_view text) {
  return value.size() == 1 && value.front().kind == Kind::Ident && cssEqual(value.front().text, text);
}

bool delimits(const ValueToken& token, std::string_view values) {
  return token.kind == Kind::Delim && token.text.size() == 1 && values.find(token.text[0]) != values.npos;
}

size_t logicalOperator(ValueView value) {
  unsigned depth = 0;
  for (size_t i = 0; i < value.size(); ++i) {
    const auto& token = value[i];
    if (token.kind == Kind::OpenParen || token.kind == Kind::Function) ++depth;
    if (token.kind == Kind::CloseParen && depth) --depth;
    if (!depth && token.kind == Kind::Ident &&
        (cssEqual(token.text, "and") || cssEqual(token.text, "or"))) return i;
  }
  return value.size();
}

struct MediaFeature {
  std::string_view name;
  Feature feature;
  std::span<const std::string_view> keywords;
};

constexpr std::string_view orientation[] = {"landscape", "portrait"};
constexpr std::string_view scheme[] = {"light", "dark"};
constexpr std::string_view motion[] = {"no-preference", "reduce"};
constexpr std::string_view hover[] = {"none", "hover"};
constexpr std::string_view pointer[] = {"none", "coarse", "fine"};
constexpr std::string_view contrast[] = {"no-preference", "more", "less", "custom"};
constexpr MediaFeature features[] = {
  {"width", Feature::Width, {}}, {"height", Feature::Height, {}},
  {"aspect-ratio", Feature::AspectRatio, {}}, {"orientation", Feature::Orientation, orientation},
  {"resolution", Feature::Resolution, {}}, {"prefers-color-scheme", Feature::ColorScheme, scheme},
  {"prefers-reduced-motion", Feature::ReducedMotion, motion}, {"hover", Feature::Hover, hover},
  {"pointer", Feature::Pointer, pointer}, {"any-hover", Feature::AnyHover, hover},
  {"any-pointer", Feature::AnyPointer, pointer}, {"prefers-contrast", Feature::Contrast, contrast},
};

const MediaFeature* feature(std::string_view name) {
  const auto it = std::ranges::find_if(features, [name](const auto& test) { return cssEqual(test.name, name); });
  return it == std::end(features) ? nullptr : it;
}

const MediaFeature* feature(ValueView value) {
  value = trimValue(value);
  return value.size() == 1 && value.front().kind == Kind::Ident ? feature(value.front().text) : nullptr;
}

struct RangeOperator {
  size_t first;
  size_t end;
  Compare comparison;
};

RangeOperator rangeOperator(ValueView value) {
  unsigned depth = 0;
  for (size_t i = 0; i < value.size(); ++i) {
    const auto& token = value[i];
    if (token.kind == Kind::OpenParen || token.kind == Kind::Function) ++depth;
    if (token.kind == Kind::CloseParen && depth) --depth;
    if (depth || !delimits(token, "<>=")) continue;
    const auto op = token.text[0];
    const bool inclusive = i + 1 < value.size() && delimits(value[i + 1], "=");
    const auto test = op == '=' ? Compare::Equal : op == '<'
      ? (inclusive ? Compare::LessEqual : Compare::Less)
      : (inclusive ? Compare::GreaterEqual : Compare::Greater);
    return {i, i + 1 + inclusive, test};
  }
  return {value.size(), value.size(), Compare::Boolean};
}

Compare reverse(Compare comparison) {
  switch (comparison) {
    case Compare::Less: return Compare::Greater;
    case Compare::LessEqual: return Compare::GreaterEqual;
    case Compare::Greater: return Compare::Less;
    case Compare::GreaterEqual: return Compare::LessEqual;
    default: return comparison;
  }
}

Result logical(Result a, Result b, bool either) {
  const auto decisive = either ? Result::True : Result::False;
  if (a == decisive || b == decisive) return decisive;
  return b == Result::Unknown ? b : a;
}

std::optional<double> mediaOperand(const MediaFeature& test, ValueView value) {
  value = trimValue(value);
  if (!test.keywords.empty()) {
    for (size_t i = 0; i < test.keywords.size(); ++i)
      if (keyword(value, test.keywords[i])) return i;
    return std::nullopt;
  }
  if (test.feature == Feature::Resolution) {
    if (value.size() != 1 || value.front().kind != Kind::Dimension) return std::nullopt;
    const auto& token = value.front();
    if (cssEqual(token.text, "dppx") || cssEqual(token.text, "x")) return token.number;
    if (cssEqual(token.text, "dpi")) return token.number / 96;
    if (cssEqual(token.text, "dpcm")) return token.number * 2.54 / 96;
    return std::nullopt;
  }
  if (test.feature == Feature::AspectRatio) {
    const auto number = [](ValueView operand) -> std::optional<double> {
      operand = trimValue(operand);
      if (operand.size() == 1 && operand.front().kind == Kind::Number && operand.front().number >= 0)
        return operand.front().number;
      return std::nullopt;
    };
    const auto slash = valueSeparator(value, Kind::Delim, "/");
    const auto numerator = number(value.first(slash));
    if (slash == value.size()) return numerator;
    const auto denominator = number(value.subspan(slash + 1));
    if (numerator && denominator && *denominator > 0) return *numerator / *denominator;
    return std::nullopt;
  }
  uint32_t ignored = 0;
  return pointValue(value, LengthContext{}, ignored);
}

class ValueQuery {
 public:
  ValueQuery(const QueryEnvironment& environment, const LookupVariable& lookup,
             const FindVariableRegistration& registration, QueryInputs& reads)
    : environment_(environment), lookup_(lookup), registration_(registration), reads_(reads) {}

  Result evaluate(ValueView value, bool media = false, unsigned depth = 0) const {
    value = trimValue(value);
    if (value.empty() || depth > 64) return Result::Unknown;
    if (media) {
      const auto comma = valueSeparator(value, Kind::Comma);
      if (comma < value.size())
        return logical(evaluate(value.first(comma), true, depth + 1),
                       evaluate(value.subspan(comma + 1), true, depth + 1), true);
    }
    auto remaining = value;
    const auto first = logicalOperator(remaining);
    if (first < remaining.size()) {
      const bool either = cssEqual(remaining[first].text, "or");
      auto result = evaluate(remaining.first(first), media, depth + 1);
      size_t index = first;
      while (index < remaining.size()) {
        if (!cssEqual(remaining[index].text, either ? "or" : "and")) return Result::Unknown;
        remaining = remaining.subspan(index + 1);
        index = logicalOperator(remaining);
        result = logical(result, evaluate(remaining.first(index), media, depth + 1), either);
      }
      return result;
    }
    const auto& head = value.front();
    if (head.kind == Kind::Ident && cssEqual(head.text, "not")) {
      const auto result = evaluate(value.subspan(1), media, depth + 1);
      return result == Result::Unknown ? result : result == Result::True ? Result::False : Result::True;
    }
    if ((head.kind == Kind::OpenParen || head.kind == Kind::Function) &&
        valueSeparator(value.subspan(1), Kind::CloseParen) == value.size() - 2) {
      const auto inner = value.subspan(1, value.size() - 2);
      if (head.kind == Kind::OpenParen) return evaluate(inner, media, depth + 1);
      if (!media && cssEqual(head.text, "media")) return evaluate(inner, true, depth + 1);
      if (!media && cssEqual(head.text, "style")) return style(inner);
      return Result::Unknown;
    }
    if (!media) return Result::Unknown;
    if (keyword(value, "all") || keyword(value, "screen")) return Result::True;
    if (keyword(value, "print")) return Result::False;
    return mediaFeature(value);
  }

 private:
  Result check(const MediaFeature* feature, Compare comparison, ValueView operand = {}) const {
    if (!feature) return Result::Unknown;
    double limit = 0;
    if (comparison != Compare::Boolean) {
      const auto value = mediaOperand(*feature, operand);
      if (!value) return Result::Unknown;
      limit = *value;
    }
    return evaluateMediaFeature({feature->feature, comparison, QueryUnit::Number, 0, limit}, environment_, reads_);
  }

  Result mediaFeature(ValueView value) const {
    const auto colon = valueSeparator(value, Kind::Colon);
    if (colon < value.size()) {
      const auto name = trimValue(value.first(colon));
      if (name.size() != 1 || name.front().kind != Kind::Ident) return Result::Unknown;
      auto text = std::string_view(name.front().text);
      Compare comparison = Compare::Equal;
      if (text.size() > 4 && (cssEqual(text.substr(0, 4), "min-") || cssEqual(text.substr(0, 4), "max-"))) {
        comparison = cssEqual(text.substr(0, 4), "min-") ? Compare::GreaterEqual : Compare::LessEqual;
        text.remove_prefix(4);
      }
      const auto* test = feature(text);
      if (test && !test->keywords.empty() && comparison != Compare::Equal) return Result::Unknown;
      return check(test, comparison, value.subspan(colon + 1));
    }
    const auto first = rangeOperator(value);
    if (first.comparison == Compare::Boolean) return check(feature(value), Compare::Boolean);
    const auto left = value.first(first.first);
    const auto tail = value.subspan(first.end);
    const auto next = rangeOperator(tail);
    if (next.comparison == Compare::Boolean) {
      if (const auto* test = feature(left); test && test->keywords.empty()) return check(test, first.comparison, tail);
      const auto* test = feature(tail);
      return test && test->keywords.empty() ? check(test, reverse(first.comparison), left) : Result::Unknown;
    }
    const auto* test = feature(tail.first(next.first));
    if (!test || !test->keywords.empty() || first.comparison == Compare::Equal || next.comparison == Compare::Equal ||
        (first.comparison <= Compare::LessEqual) != (next.comparison <= Compare::LessEqual)) return Result::Unknown;
    return logical(check(test, reverse(first.comparison), left),
                   check(test, next.comparison, tail.subspan(next.end)), false);
  }

  Result style(ValueView value) const {
    const auto colon = valueSeparator(value, Kind::Colon);
    const auto name = trimValue(value.first(colon));
    if (name.size() != 1 || name.front().kind != Kind::Ident || !name.front().text.starts_with("--"))
      return Result::Unknown;
    const auto actual = lookup_(name.front().text);
    if (!actual) return Result::False;
    const bool match = colon == value.size()
      ? stylePropertySet(actual, registration_ ? registration_(name.front().text) : nullptr)
      : serializeValue(trimValue(*actual)) == serializeValue(trimValue(value.subspan(colon + 1)));
    return match ? Result::True : Result::False;
  }

  const QueryEnvironment& environment_;
  const LookupVariable& lookup_;
  const FindVariableRegistration& registration_;
  QueryInputs& reads_;
};


}

std::optional<bool> evaluateValueQuery(ValueView value, const QueryEnvironment& environment,
                                      const LookupVariable& lookup, const FindVariableRegistration& registration,
                                      ValueDependencies& reads) {
  const auto result = ValueQuery(environment, lookup, registration, reads.queryInputs).evaluate(value);
  if (result == Result::Unknown) return std::nullopt;
  return result == Result::True;
}

bool stylePropertySet(const SharedValue& value, const VariableRegistration* registration) {
  if (!value) return false;
  if (!registration || !registration->initial) return true;
  if (value == registration->initial) return false;
  const auto initial = trimValue(*registration->initial);
  const auto actual = trimValue(*value);
  if (!registration->accepts) return !std::ranges::equal(actual, initial);
  return !std::ranges::equal(actual, initial, [](const auto& a, const auto& b) {
    return a.kind == b.kind && a.number == b.number && a.text == b.text;
  });
}

}

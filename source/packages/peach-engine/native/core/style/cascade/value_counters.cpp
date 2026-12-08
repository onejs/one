#include "value_counters.h"
#include "value_properties.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;

std::string_view identifier(ValueView value) {
  value = trimValue(value);
  if (value.size() != 1 || value.front().kind != Kind::Ident) return {};
  const auto& text = value.front().text;
  return {text.data(), text.size()};
}

std::string_view counterName(ValueView value) {
  const auto name = identifier(value);
  for (const auto reserved : {"none", "initial", "inherit", "unset", "revert", "revert-layer", "default"})
    if (cssEqual(name, reserved)) return {};
  return name;
}

}

std::optional<std::vector<CounterChange>> parseCounterChanges(ValueView value, int32_t defaultValue) {
  const auto keyword = identifier(value);
  if (cssEqual(keyword, "none") || cssEqual(keyword, "initial") || cssEqual(keyword, "unset"))
    return std::vector<CounterChange>{};
  const auto terms = valueTerms(value);
  if (terms.empty()) return {};
  std::vector<CounterChange> changes;
  for (size_t i = 0; i < terms.size(); ++i) {
    const auto name = counterName(terms[i]);
    if (name.empty()) return {};
    int32_t amount = defaultValue;
    if (i + 1 < terms.size() && terms[i + 1].front().kind == Kind::Number) {
      const auto term = terms[++i];
      const double number = term.front().number;
      if (term.size() != 1 || std::trunc(number) != number) return {};
      amount = static_cast<int32_t>(std::clamp(number, double(INT32_MIN), double(INT32_MAX)));
    }
    changes.push_back({std::string(name), amount});
  }
  return changes;
}

std::optional<GeneratedContent> parseGeneratedContent(ValueView value) {
  GeneratedContent content;
  bool hasContent = false;
  while (!(value = trimValue(value)).empty()) {
    const auto& token = value.front();
    if (token.kind == Kind::String) {
      content.text += token.text;
      value = value.subspan(1);
      hasContent = true;
      continue;
    }
    if (token.kind != Kind::Function) return {};
    const bool plural = cssEqual(token.text, "counters");
    if (!plural && !cssEqual(token.text, "counter")) return {};
    const auto arguments = value.subspan(1);
    const auto close = valueSeparator(arguments, Kind::CloseParen);
    if (close == arguments.size()) return {};
    auto terms = arguments.first(close);
    const auto split = valueSeparator(terms, Kind::Comma);
    const auto name = counterName(terms.first(split));
    if (name.empty()) return {};
    CounterReference reference{std::string(name), "decimal", std::nullopt};
    bool hasStyle = split < terms.size();
    terms = hasStyle ? terms.subspan(split + 1) : ValueView{};
    if (plural) {
      const auto separator = valueSeparator(terms, Kind::Comma);
      const auto term = trimValue(terms.first(separator));
      if (term.size() != 1 || term.front().kind != Kind::String) return {};
      reference.separator = term.front().text;
      hasStyle = separator < terms.size();
      terms = hasStyle ? terms.subspan(separator + 1) : ValueView{};
    }
    if (hasStyle) {
      const auto style = identifier(terms);
      if (style.empty()) return {};
      reference.style = style;
    }
    if (!content.text.empty()) content.counted.emplace_back(std::exchange(content.text, {}));
    content.counted.emplace_back(std::move(reference));
    hasContent = true;
    value = arguments.subspan(close + 1);
  }
  if (!hasContent) return {};
  if (!content.counted.empty() && !content.text.empty())
    content.counted.emplace_back(std::exchange(content.text, {}));
  return content;
}

std::string formatCounter(int32_t value, std::string_view style) {
  const bool uppercase = cssEqual(style, "upper-alpha") || cssEqual(style, "upper-latin") || cssEqual(style, "upper-roman");
  if (value > 0 && (cssEqual(style, "lower-alpha") || cssEqual(style, "lower-latin") ||
                    cssEqual(style, "upper-alpha") || cssEqual(style, "upper-latin"))) {
    std::string result;
    while (value > 0) {
      --value;
      result.push_back((uppercase ? 'A' : 'a') + value % 26);
      value /= 26;
    }
    std::ranges::reverse(result);
    return result;
  }
  if (value >= 1 && value <= 3999 && (cssEqual(style, "upper-roman") || cssEqual(style, "lower-roman"))) {
    constexpr std::pair<int, std::string_view> digits[] = {
      {1000, "M"}, {900, "CM"}, {500, "D"}, {400, "CD"}, {100, "C"}, {90, "XC"},
      {50, "L"}, {40, "XL"}, {10, "X"}, {9, "IX"}, {5, "V"}, {4, "IV"}, {1, "I"},
    };
    std::string result;
    for (const auto& [amount, digit] : digits) {
      while (value >= amount) {
        value -= amount;
        for (const auto letter : digit) result += uppercase ? letter : letter + ('a' - 'A');
      }
    }
    return result;
  }
  if (cssEqual(style, "decimal-leading-zero") && value > -10 && value < 10)
    return value < 0 ? "-0" + std::to_string(-value) : "0" + std::to_string(value);
  return std::to_string(value);
}

}

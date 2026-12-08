#pragma once

#include "value_tokens.h"
#include <array>
#include <variant>

namespace peach::css {

struct CounterChange {
  std::string name;
  int32_t value;
};

enum class CounterProperty { Reset, Increment, Set, Count };
using CounterChanges = std::array<std::vector<CounterChange>, size_t(CounterProperty::Count)>;

struct CounterReference {
  std::string name;
  std::string style;
  std::optional<std::string> separator;
};

using GeneratedPart = std::variant<std::string, CounterReference>;

struct GeneratedContent {
  std::string text;
  std::vector<GeneratedPart> counted;
};

std::optional<std::vector<CounterChange>> parseCounterChanges(ValueView, int32_t defaultValue);
std::optional<GeneratedContent> parseGeneratedContent(ValueView);
std::string formatCounter(int32_t, std::string_view style);

}

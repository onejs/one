#include "value_registrations.h"

#include "value_properties.h"

#include <algorithm>

namespace peach::css {
namespace {

bool validType(const RegistrationAlternative& grammar, ValueView value) {
  value = trimValue(value);
  if (grammar.type == RegistrationType::Literal)
    return value.size() == 1 && value.front().kind == ValueTokenKind::Ident &&
           value.front().text == grammar.literal;
  constexpr std::string_view types[]{
    "", "length", "number", "percentage", "length-percentage", "color", "image",
    "url", "integer", "angle", "time", "resolution", "transform-function",
    "transform-list", "custom-ident",
  };
  return matchesRegisteredType(types[static_cast<size_t>(grammar.type)], value);
}

bool validAlternative(const RegistrationAlternative& grammar, ValueView value) {
  if (grammar.repeat == RegistrationRepeat::Once) return validType(grammar, value);
  if (grammar.repeat == RegistrationRepeat::Space) {
    const auto terms = valueTerms(value);
    return !terms.empty() && std::all_of(terms.begin(), terms.end(),
      [&](ValueView term) { return validType(grammar, term); });
  }
  for (;;) {
    const auto comma = valueSeparator(value, ValueTokenKind::Comma);
    if (!validType(grammar, value.first(comma))) return false;
    if (comma == value.size()) return true;
    value = value.subspan(comma + 1);
  }
}

// a length computes to one with a unit, so a 0 is a length too in the calc() it is put into
SharedValue withUnits(SharedValue value) {
  const auto eachBare = [](auto& tokens, auto visit) {
    size_t depth = 0;
    for (auto& token : tokens) {
      if (token.kind == ValueTokenKind::Function || token.kind == ValueTokenKind::OpenParen) ++depth;
      else if (token.kind == ValueTokenKind::CloseParen) --depth;
      else if (!depth && token.kind == ValueTokenKind::Number) visit(token);
    }
  };
  bool bare = false;
  eachBare(*value, [&](const ValueToken&) { bare = true; });
  if (!bare) return value;
  auto computed = std::make_shared<ValueTokens>(*value);
  eachBare(*computed, [](ValueToken& token) { token = {ValueTokenKind::Dimension, "px", 0, "0px"}; });
  return computed;
}

}  // namespace

VariableRegistration valueRegistration(const PropertyRegistration& registration, SharedValue initial) {
  VariableRegistration value{registration.inherits, std::move(initial), {}};
  if (registration.alternatives.size() == 1 && registration.alternatives[0].repeat == RegistrationRepeat::Once)
    value.singleType = registration.alternatives[0].type;
  value.measured = std::ranges::any_of(registration.alternatives, [](const RegistrationAlternative& alternative) {
    return alternative.type == RegistrationType::Length || alternative.type == RegistrationType::LengthPercentage;
  });
  if (!registration.alternatives.empty()) {
    value.compute = [syntax = registration.alternatives](SharedValue declared) -> SharedValue {
      const auto taken = std::find_if(syntax.begin(), syntax.end(),
        [&](const RegistrationAlternative& alternative) { return validAlternative(alternative, *declared); });
      if (taken == syntax.end()) return {};
      const bool length = taken->type == RegistrationType::Length || taken->type == RegistrationType::LengthPercentage;
      return length ? withUnits(std::move(declared)) : declared;
    };
    if (value.initial) value.initial = value.compute(std::move(value.initial));
  }
  return value;
}

}  // namespace peach::css

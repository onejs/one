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

}  // namespace

VariableRegistration valueRegistration(const PropertyRegistration& registration, SharedValue initial) {
  VariableRegistration value{registration.inherits, std::move(initial), {}};
  if (registration.alternatives.size() == 1 && registration.alternatives[0].repeat == RegistrationRepeat::Once)
    value.singleType = registration.alternatives[0].type;
  if (!registration.alternatives.empty()) {
    value.accepts = [syntax = registration.alternatives](ValueView tokens) {
      return std::any_of(syntax.begin(), syntax.end(),
        [&](const RegistrationAlternative& alternative) { return validAlternative(alternative, tokens); });
    };
  }
  return value;
}

}  // namespace peach::css

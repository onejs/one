#include "property_registrations.h"

#include <algorithm>
#include <utility>

namespace peach::css {

std::optional<std::vector<RegistrationAlternative>> decodePropertySyntax(std::string_view source) {
  std::vector<RegistrationAlternative> alternatives;
  if (source == "*") return alternatives;
  while (!source.empty()) {
    const auto separator = source.find('\0');
    const auto entry = source.substr(0, separator);
    if (entry.size() < 2 || entry[0] < 'A' || entry[0] > 'A' + int(RegistrationType::CustomIdent) ||
        entry[1] < '0' || entry[1] > '0' + int(RegistrationRepeat::Comma)) return std::nullopt;
    const auto type = static_cast<RegistrationType>(entry[0] - 'A');
    const auto repeat = static_cast<RegistrationRepeat>(entry[1] - '0');
    const auto literal = entry.substr(2);
    if (type == RegistrationType::Literal ? literal.empty() || repeat != RegistrationRepeat::Once :
        !literal.empty() || (type == RegistrationType::TransformList && repeat != RegistrationRepeat::Once))
      return std::nullopt;
    alternatives.push_back({type, repeat, std::string(literal)});
    if (separator == std::string_view::npos) break;
    source.remove_prefix(separator + 1);
    if (source.empty()) return std::nullopt;
  }
  if (alternatives.empty()) return std::nullopt;
  return alternatives;
}

const PropertyRegistration* PropertyRegistrations::find(uint32_t name) const {
  const auto it = byName_.find(name);
  return it == byName_.end() ? nullptr : &it->second;
}

bool PropertyRegistrations::inherits(uint32_t name) const {
  const auto* registration = find(name);
  return !registration || registration->inherits;
}

std::vector<uint32_t> PropertyRegistrations::replace(std::span<const PropertyRegistration> sourceOrder) {
  std::unordered_map<uint32_t, PropertyRegistration> next;
  next.reserve(sourceOrder.size());
  for (const auto& registration : sourceOrder) next.insert_or_assign(registration.name, registration);

  std::vector<uint32_t> changed;
  for (const auto& [name, registration] : next) {
    const auto* old = find(name);
    if (!old || *old != registration) changed.push_back(name);
  }
  for (const auto& [name, registration] : byName_)
    if (!next.contains(name)) changed.push_back(name);
  if (!changed.empty()) byName_ = std::move(next);
  std::sort(changed.begin(), changed.end());
  return changed;
}

}

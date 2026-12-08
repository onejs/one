#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

namespace peach::css {

enum class RegistrationType : uint8_t {
  Literal, Length, Number, Percentage, LengthPercentage, Color, Image, Url, Integer,
  Angle, Time, Resolution, TransformFunction, TransformList, CustomIdent,
};
enum class RegistrationRepeat : uint8_t { Once, Space, Comma };

struct RegistrationAlternative {
  RegistrationType type;
  RegistrationRepeat repeat;
  std::string literal;
  bool operator==(const RegistrationAlternative&) const = default;
};

std::optional<std::vector<RegistrationAlternative>> decodePropertySyntax(std::string_view);

struct PropertyRegistration {
  uint32_t name;
  bool inherits;
  uint32_t initial;
  std::vector<RegistrationAlternative> alternatives;
  bool operator==(const PropertyRegistration&) const = default;
};

class PropertyRegistrations {
 public:
  const PropertyRegistration* find(uint32_t name) const;
  bool inherits(uint32_t name) const;
  std::vector<uint32_t> replace(std::span<const PropertyRegistration> sourceOrder);

 private:
  std::unordered_map<uint32_t, PropertyRegistration> byName_;
};

}

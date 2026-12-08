#ifndef PEACH_CORE_STYLE_FIELDS_H_
#define PEACH_CORE_STYLE_FIELDS_H_

#include <stdint.h>
#include <string_view>

namespace peach_style_store {

#if defined(__GNUC__) || defined(__clang__)
#define PEACH_FIELD_INLINE __attribute__((always_inline)) inline
#else
#define PEACH_FIELD_INLINE inline
#endif

PEACH_FIELD_INLINE constexpr uint32_t field(const char* key) {
  uint32_t value = 2166136261u;
  for (; *key; ++key) value = (value ^ static_cast<uint8_t>(*key)) * 16777619u;
  return value;
}

constexpr uint32_t field(std::u16string_view key) {
  uint32_t value = 2166136261u;
  for (const auto unit : key) value = (value ^ unit) * 16777619u;
  return value;
}

#undef PEACH_FIELD_INLINE

}  // namespace peach_style_store

#endif  // PEACH_CORE_STYLE_FIELDS_H_

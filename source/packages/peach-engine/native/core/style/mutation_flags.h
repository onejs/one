#pragma once

#include "style_entries.h"

#include <array>

namespace peach_style_mutation {
using peach_style_store::field;

inline uint32_t hash(std::u16string_view name) { return field(name); }

enum Flags : unsigned {
  kHostProp = 1, kLiveProp = 2, kScrollProp = 4, kLayoutProp = 8,
  kVisibleProp = 16, kDerivedProp = 32, kTransformProp = 64,
};

#define PEACH_ANIMATED_HOST_KEYS(X) \
  X("defaultValue", kLiveProp) \
  X("text", kLiveProp) \
  X("value", kLiveProp) \
  X("aria-hidden", 0) \
  X("ariaHidden", 0) \
  X("accessibilityElementsHidden", 0) \
  X("importantForAccessibility", 0) \
  X("contentInset", kScrollProp) \
  X("contentOffset", kLiveProp) \
  X("scrollIndicatorInsets", 0) \
  X("contentInsetBottom", 0) \
  X("contentInsetTop", 0) \
  X("decelerationRate", kScrollProp)

inline constexpr const char* hostKeys[] = {
#define PEACH_HOST_NAME(name, bits) name,
  PEACH_ANIMATED_HOST_KEYS(PEACH_HOST_NAME)
#undef PEACH_HOST_NAME
};

#define PEACH_ADDITIONAL_MUTATION_KEYS(X) \
  X("flexWrap", 0) \
  X("overflow", 0) \
  X("boxSizing", 0) \
  X("float", 0) \
  X("clear", 0) \
  X("opacity", kVisibleProp) \
  X("pointerEvents", kVisibleProp) \
  X("display", kLayoutProp | kVisibleProp) \
  X("boxShadow", kDerivedProp) \
  X("filter", kDerivedProp) \
  X("transform", kTransformProp) \
  X("fontFamily", kLayoutProp) \
  X("fontSize", kLayoutProp) \
  X("_composeText", kLayoutProp) \
  X("_paragraphStyle", kLayoutProp) \
  X("_androidTextView", kLayoutProp) \
  X("_androidTextSize", kLayoutProp) \
  X("fontStyle", kLayoutProp) \
  X("fontVariant", kLayoutProp) \
  X("_caseSensitiveForms", kLayoutProp) \
  X("fontWeight", kLayoutProp) \
  X("letterSpacing", kLayoutProp) \
  X("lineHeight", kLayoutProp) \
  X("textTransform", kLayoutProp) \
  X("includeFontPadding", kLayoutProp)

inline constexpr unsigned flags(uint32_t key) {
  switch (key) {
#define PEACH_HOST_FLAGS(name, bits) case field(name): return kHostProp | bits;
    PEACH_ANIMATED_HOST_KEYS(PEACH_HOST_FLAGS)
#undef PEACH_HOST_FLAGS
#define PEACH_FLAGS(name, bits) case field(name): return bits;
    PEACH_ADDITIONAL_MUTATION_KEYS(PEACH_FLAGS)
#undef PEACH_FLAGS
  }
  switch (key) {
#define PEACH_LAYOUT_KEY(name, kind) case field(#name):
#include "../../layout/style_keys.inc"
#undef PEACH_LAYOUT_KEY
      return kLayoutProp;
    default: return 0;
  }
}

inline constexpr auto mutationFlagWords = [] {
  constexpr uint32_t keys[] = {
#define PEACH_FIELD_ID(name, bits) field(name),
    PEACH_ANIMATED_HOST_KEYS(PEACH_FIELD_ID)
    PEACH_ADDITIONAL_MUTATION_KEYS(PEACH_FIELD_ID)
#undef PEACH_FIELD_ID
#define PEACH_LAYOUT_KEY(name, kind) field(#name),
#include "../../layout/style_keys.inc"
#undef PEACH_LAYOUT_KEY
  };
  std::array<uint32_t, std::size(keys) * 2> words{};
  for (size_t i = 0; i < std::size(keys); ++i) {
    words[i * 2] = keys[i];
    words[i * 2 + 1] = flags(keys[i]);
  }
  return words;
}();

#undef PEACH_ADDITIONAL_MUTATION_KEYS
#undef PEACH_ANIMATED_HOST_KEYS
}

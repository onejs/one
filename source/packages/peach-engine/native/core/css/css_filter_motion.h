#pragma once

#include "../style/cascade/computed_style.h"
#include "../style/style_entries.h"
#include "../style/peach_core_closure_fields.h"

namespace peach_core_impl {

inline constexpr std::array<std::pair<uint32_t, std::string_view>, 2> kCssFilters{{
    {PEACH_FIELD_filter, "filter"}, {PEACH_FIELD_backdropFilter, "backdrop-filter"},
}};

inline std::string_view cssFilterValue(const peach::css::ComputedStyle& style, uint32_t field) {
  const auto* entry = style.entry(peach::css::StyleGroup::Rare, field);
  return entry ? peach_style_store::styleText(*entry) : std::string_view{};
}

}  // namespace peach_core_impl

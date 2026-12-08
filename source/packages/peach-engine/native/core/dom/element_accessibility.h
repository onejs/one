#pragma once

// the accessibility record (peach_txn_set_accessibility) an HTML element
// takes from its tag, attributes and ancestors: the role Chromium's tree names
// and how the phone exposes it, a trait or a container type, as WebKit maps
// roles on iOS (plans/one/one-v3/html-api-series-a.md rows 20, 21 and 26)

#include "element_state.h"

#include <cstdint>
#include <vector>

namespace peach_core_impl {

// css-records.ts STATE bits above the host focus flags: what only the host
// knows about the element's accessibility
constexpr uint32_t kHostFocusMask = 0xffff;
constexpr uint32_t kHostNativeControl = 1u << 16, kHostLayerHidden = 1u << 18;

// empty when the element exposes nothing; an element that takes the core's
// tap (element_state.h) can be activated
std::vector<uint8_t> domElementAccessibility(const DomElementFacts&, bool tap);

}  // namespace peach_core_impl

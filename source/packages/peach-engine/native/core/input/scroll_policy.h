#ifndef PEACH_CORE_INPUT_SCROLL_POLICY_H_
#define PEACH_CORE_INPUT_SCROLL_POLICY_H_

#include <cstdint>
#include "../peach_core.h"

namespace peach::scroll {

constexpr uint32_t kRtlNegativeOffsetsPolicy = 1u << 5;
constexpr uint32_t kRemovesClippedSubviewsPolicy = 1u << 6;
constexpr uint32_t kMultiTouchPanPolicy = 1u << 12;
uint32_t scroll_policy_flags(peach_personality platform);
bool bounces_along_axis(bool horizontal, bool bounces, int always, double content, double viewport);

}  // namespace peach::scroll
#endif

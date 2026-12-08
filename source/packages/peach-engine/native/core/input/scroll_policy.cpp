#include "scroll_policy.h"


namespace peach::scroll {

uint32_t scroll_policy_flags(peach_personality platform) {
  constexpr uint32_t android = (1u << 0) | (1u << 10) | (1u << 13);
  constexpr uint32_t ios = (1u << 17) - 1u - android;
  return platform == PEACH_PERSONALITY_ANDROID ? android : ios;
}

bool bounces_along_axis(bool horizontal, bool bounces, int always, double content, double viewport) {
  return bounces && ((always < 0 ? !horizontal : always == 1) || content > viewport);
}

}  // namespace peach::scroll


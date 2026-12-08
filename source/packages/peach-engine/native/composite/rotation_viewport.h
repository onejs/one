#ifndef PEACH_COMPOSITE_ROTATION_VIEWPORT_H_
#define PEACH_COMPOSITE_ROTATION_VIEWPORT_H_

#include <optional>

namespace peach::shell {
struct RotationViewport {
  double width, height, angle;
  bool opaque;
};

#if defined(PEACH_GUEST) || defined(PEACH_STANDALONE_CORE)
inline std::optional<RotationViewport> rotationViewport(int) { return std::nullopt; }
#else
std::optional<RotationViewport> rotationViewport(int slot);
#endif
}

#endif

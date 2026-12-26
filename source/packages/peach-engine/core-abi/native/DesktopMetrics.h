#pragma once

#include "../peach_core_css.h"

namespace peach::desktop {

struct Metrics {
  double width, height, scale;
  bool dark, reducedMotion, highContrast;

  bool operator==(const Metrics&) const = default;

  peach_status apply(peach_core* core, peach_surface& surface, const Metrics& next) {
    if (highContrast != next.highContrast)
      peach_css_platform_colors(core, nullptr, next.highContrast ? PEACH_CSS_COLOR_HIGH_CONTRAST : 0);
    if (reducedMotion != next.reducedMotion)
      peach_css_set_reduced_motion(core, next.reducedMotion);
    *this = next;
    const peach_device device{PEACH_PERSONALITY_NONE, width, height, scale, 0, 0, 0, 0, uint32_t(dark)};
    return surface ? peach_surface_set_device(core, surface, &device) : peach_surface_create(core, &device, &surface);
  }
};

}  // namespace peach::desktop

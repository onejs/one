#ifndef PEACH_ANIMATION_STEPPED_LAYERS_H_
#define PEACH_ANIMATION_STEPPED_LAYERS_H_

#include "../core/scene_slots.h"
#include "../paint/paint_facts.h"
#include <cmath>
#include <span>
#include <vector>

namespace peach_animation {
struct SteppedLayerWrites {
  std::vector<double> values;
  peach_node layer = 0;
  double at = -INFINITY;
  bool seeded = false;
  bool walked = false;
  bool owed = false;
  bool stale = false;
  bool expired = true;

  bool active() const {
    const int slot = peach_core_scene::sceneSlots().resolve(layer);
    return slot >= 0 && (peach_paint::nodeFacts(slot).flags & peach_paint::kNodePromoted);
  }

  void observe(double now, bool read, std::span<const double> samples) {
    constexpr double kMinCadence = 1000.0 / 15, kMaxCadence = 500, kStill = 2000;
    const double since = now - at;
    expired = since > kStill;
    if (!read) return;
    const size_t previous = values.size();
    if (previous < samples.size()) values.resize(samples.size());
    bool wrote = false;
    for (size_t index = 0; index < samples.size(); ++index) {
      const double current = std::isfinite(samples[index]) ? samples[index] : NAN;
      if (index >= previous || (values[index] != current && !(std::isnan(values[index]) && std::isnan(current))))
        wrote = true;
      values[index] = current;
    }
    if (!seeded) {
      seeded = true;
      return;
    }
    if (!wrote) {
      owed |= expired && layer != 0;
      return;
    }
    at = now;
    expired = false;
    if (layer && !active()) stale = true;
    else if (layer || (since > kMinCadence && since <= kMaxCadence && !walked)) owed = true;
  }
};
}
#endif

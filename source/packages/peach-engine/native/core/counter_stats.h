#pragma once

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>

namespace peach::diagnostics {

std::string tenantStatsJson();

template <size_t N, typename Values>
void appendCounters(std::string& out, const char* const (&names)[N], const Values& values) {
  out.push_back('{');
  for (size_t i = 0; i < N; ++i) {
    if (i) out.push_back(',');
    out.push_back('"');
    out.append(names[i]);
    out.append("\":");
    if (std::isfinite(values[i])) out.append(std::to_string(values[i]));
    else out.append("null");
  }
  out.push_back('}');
}

}  // namespace peach::diagnostics

namespace peach_host {
void appendCounterStats(std::string& out);
}

namespace peach_damage {
void appendCounterStats(std::string& out);
}

namespace peach_paint {
void appendRetainedCensus(std::string& out);
}

namespace peach_realization_paint {
void appendCounters(std::string& out);
}

namespace peach::shell {
bool hasScrollEffects(uint32_t surface, uint32_t generation);
uint64_t scrollSlotApplies();
const std::array<uint64_t, 6>& scrollSlotMoves();
const std::array<uint64_t, 15>& scrollSlotHolds();
double scrollSlotAppliedY();
// applies the app's retained scroll slots for this frame; `moved` gets each view whose offset
// moved, with the bounds it damages or null when its promoted layer carries the move
bool stepScrollSlotFrame(double now, int layerOwner, bool (*eligible)(int),
    void (*moved)(int, const double*));
void stepUiScrollSlots(double now, void (*read)(const double*, double*, int));
void appendScrollCounters(std::string& out);
}

namespace peach::css {
void appendStyleCacheStats(std::string& out);
}

namespace peach_composite {
void appendLayerCounters(std::string& out);
}

namespace peach::frame {
class Presenter;
void appendSurfaceCounters(std::string& out);
void appendScrollPresentCounters(std::string& out, Presenter* presenter, int index);
}

namespace peach::scroll {
void appendShellScrollCounters(std::string& out);
}

#pragma once
#include "../core/core.h"
#include "../peach_core_paint.h"

namespace peach_core_impl {
struct Polylines;
void polylinesDestroy(Polylines* lines);
void polylineRetire(peach_core* core, int slot);
void polylineApply(peach_core* core, int slot, const uint8_t* bytes, size_t length);
peach_polyline polylineRead(peach_core* core, int slot, uint64_t* revision = nullptr);
}

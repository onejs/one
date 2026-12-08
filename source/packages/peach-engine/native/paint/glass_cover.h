#ifndef PEACH_PAINT_GLASS_COVER_H_
#define PEACH_PAINT_GLASS_COVER_H_

#include "paint_values.h"
#include "../core/js_math.h"

namespace peach_paint {

inline double glassCoverProgress(double from, double to, double start, double now) {
    const double t = peach_js::max(0, now - start) * (std::sqrt(1000.0 / 3) / 1000);
    return to + (from - to) * (1 + t) * std::exp(-t);
}

inline void retargetGlassCover(PaintValue& value, const PaintValue& previous) {
    if (value.kind != kObject || value.get("from").defined()) return;
    const auto& start = value.get("start");
    const auto& target = value.get("to");
    if (start.kind != kNumber || target.kind != kNumber) return;
    auto& from = value.members[paintField("from")];
    from.kind = kNumber;
    if (previous.get("from").kind != kNumber) return;
    if (previous.get("start").number == start.number && previous.get("to").number == target.number) {
        from.number = previous.get("from").number;
        return;
    }
    from.number = glassCoverProgress(previous.get("from").number, previous.get("to").number,
                                     previous.get("start").number, start.number);
}

}  // namespace peach_paint

#endif

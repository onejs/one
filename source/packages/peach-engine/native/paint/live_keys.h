#ifndef PEACH_PAINT_LIVE_KEYS_H_
#define PEACH_PAINT_LIVE_KEYS_H_

#include "paint_facts.h"
#include "paint_values.h"
#include "../scene_table.h"

namespace peach_paint {

inline bool samePaintValue(const PaintValue& a, const PaintValue& b) {
    // the owner slot stamps a decoded value and not a normalized one; only a bound scalar reads it
    if (a.kind != b.kind || a.text != b.text || (a.kind == kBoundScalar && a.slot != b.slot) || a.program != b.program ||
        a.index != b.index || a.lane != b.lane || a.members.size() != b.members.size() ||
        a.elements.size() != b.elements.size())
        return false;
    if (!(a.number == b.number || (std::isnan(a.number) && std::isnan(b.number)))) return false;
    for (const auto& [field, value] : a.members) {
        const auto found = b.members.find(field);
        if (found == b.members.end() || !samePaintValue(value, found->second)) return false;
    }
    for (size_t i = 0; i < a.elements.size(); ++i)
        if (!samePaintValue(a.elements[i], b.elements[i])) return false;
    return true;
}

// a text, image or picture leaf bakes its style when it publishes. a live
// slot's restyle presents new values without a client paint write, so a value
// change outside the lanes the walk presents every frame (transform, opacity
// and natively driven keys) republishes the leaf
inline bool liveLeafChanged(int slot, const PaintStyleFacts& previous, const PaintStyleFacts& next) {
    using namespace peach_scene;
    const int kind = scene_integers[slot * kI32Stride + kPaintKind];
    if (kind != kKindText && kind != kKindImage && kind != kKindPicture) return false;
    if (previous.keys.size() != next.keys.size()) return true;
    for (const auto& key : next.keys) {
        if (key.owned() || key.field == paintField("transform") || key.field == paintField("opacity"))
            continue;
        const auto* before = previous.key(key.field);
        if (!before || !samePaintValue(before->value, key.value)) return true;
    }
    return false;
}

// a leaf's paint props can hold a value only its client resolves (an animated
// image tint or svg color prop), which its record bakes at publish. no restyle
// shows it changing, so the slot stays live and republishes at every refresh
inline bool liveLeafProps(int slot) {
    const auto& live = nodeProps(slot).get("__liveProps");
    return live.kind == kBoolean && live.number == 1;
}

}  // namespace peach_paint
#endif

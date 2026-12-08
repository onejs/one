#ifndef PEACH_PAINT_ANIMATED_PARAMETERS_H_
#define PEACH_PAINT_ANIMATED_PARAMETERS_H_

#include <cstdint>
#include <vector>

#include "../fatal.h"

// the paint parameters a presented animation moves, per scene slot. the
// animation step writes them each tick from parameter, value index pairs;
// paint reads them in place of the values the style was written with, and an
// entry that lets go releases the ones it wrote.
namespace peach_animated {

template <int Count>
struct Parameters {
    struct Slot {
        int tag = -1;
        int mask = 0;
        double values[Count] = {};
    };
    std::vector<Slot> table;

    void write(int slot, int tag, const int32_t* pairs, int count, const double* values) {
        if (static_cast<int>(table.size()) <= slot) table.resize(slot + 1);
        Slot& entry = table[slot];
        if (entry.tag != tag) entry = Slot{tag, 0, {}};
        for (int i = 0; i < count; i++) {
            const int parameter = pairs[2 * i];
            if (parameter < 0 || parameter >= Count) peach_fatal("unknown animated parameter");
            entry.values[parameter] = values[pairs[2 * i + 1]];
            entry.mask |= 1 << parameter;
        }
    }

    void release(int slot, int tag, const int32_t* pairs, int count) {
        if (slot < 0 || slot >= static_cast<int>(table.size()) || table[slot].tag != tag) return;
        for (int i = 0; i < count; i++) table[slot].mask &= ~(1 << pairs[2 * i]);
    }

    const Slot* at(int slot, double tag) const {
        if (slot < 0 || slot >= static_cast<int>(table.size())) return nullptr;
        const Slot& entry = table[slot];
        return entry.mask != 0 && entry.tag == tag ? &entry : nullptr;
    }

    // the parameter as presented, or `fallback` when no animation moves it
    double value(int slot, double tag, int parameter, double fallback) const {
        const Slot* entry = at(slot, tag);
        return entry && (entry->mask & (1 << parameter)) ? entry->values[parameter] : fallback;
    }
};

}  // namespace peach_animated

#endif

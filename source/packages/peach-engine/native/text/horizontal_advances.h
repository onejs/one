#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace peach_text {

// freetype rounds hvar deltas in font units. coretext retains their fractions
// until the scaled, shaped glyph origins are quantized for painting.
struct FontTable {
    const uint8_t* bytes;
    size_t size;
    mutable bool valid = true;

    bool contains(uint64_t offset, uint64_t length) const {
        if (offset > size || length > size - offset) valid = false;
        return valid;
    }

    uint32_t read(uint64_t offset, unsigned count) const {
        if (!contains(offset, count)) return 0;
        uint32_t value = 0;
        for (unsigned i = 0; i < count; ++i) value = (value << 8) | bytes[offset + i];
        return value;
    }

    int32_t signedRead(uint64_t offset, unsigned count) const {
        const uint32_t value = read(offset, count);
        if (count == 4) return static_cast<int32_t>(value);
        const uint32_t sign = 1u << (count * 8 - 1);
        return static_cast<int32_t>(value ^ sign) - static_cast<int32_t>(sign);
    }
};

inline std::vector<float> horizontalAdvances(FontTable hvar, FontTable hhea, FontTable hmtx,
                                            const int* coords, unsigned axisCount,
                                            unsigned glyphCount) {
    if (!hvar.size) return {};
    const unsigned metrics = hhea.read(34, 2);
    const uint64_t store = hvar.read(4, 4), mapping = hvar.read(8, 4);
    if (hvar.read(0, 2) != 1 || !store || hvar.read(store, 2) != 1 ||
        !metrics || metrics > glyphCount || !hmtx.contains(0, uint64_t(metrics) * 4)) return {};
    const uint64_t regions = store + hvar.read(store + 2, 4);
    const unsigned axes = hvar.read(regions, 2), regionCount = hvar.read(regions + 2, 2);
    const unsigned dataCount = hvar.read(store + 6, 2);
    if (axes != axisCount || !hvar.contains(regions + 4, uint64_t(axes) * regionCount * 6) ||
        !hvar.contains(store + 8, uint64_t(dataCount) * 4)) return {};
    std::vector<double> scalars(regionCount, 1);
    for (unsigned region = 0; region < regionCount; ++region) {
        for (unsigned axis = 0; axis < axes; ++axis) {
            const uint64_t p = regions + 4 + (uint64_t(region) * axes + axis) * 6;
            const int start = hvar.signedRead(p, 2), peak = hvar.signedRead(p + 2, 2);
            const int end = hvar.signedRead(p + 4, 2), value = coords[axis];
            if (!peak || start > peak || peak > end || (start < 0 && end > 0)) continue;
            if (value < start || value > end) scalars[region] = 0;
            else if (value < peak) scalars[region] *= double(value - start) / (peak - start);
            else if (value > peak) scalars[region] *= double(end - value) / (end - peak);
        }
    }
    unsigned mapCount = 0, entryBytes = 0, innerBits = 0;
    uint64_t mapEntries = 0;
    if (mapping) {
        const unsigned format = hvar.read(mapping, 1), entry = hvar.read(mapping + 1, 1);
        if (format > 1 || (entry & 0xc0)) return {};
        entryBytes = ((entry >> 4) & 3) + 1;
        innerBits = (entry & 15) + 1;
        mapCount = hvar.read(mapping + 2, format ? 4 : 2);
        mapEntries = mapping + (format ? 6 : 4);
        if (!mapCount || !hvar.contains(mapEntries, uint64_t(mapCount) * entryBytes)) return {};
    }
    struct Data {
        uint64_t rows = 0, indices = 0, stride = 0;
        unsigned count = 0, words = 0, regions = 0;
        bool wide = false;
    };
    std::vector<Data> data(dataCount);
    for (unsigned i = 0; i < dataCount; ++i) {
        const uint64_t p = store + hvar.read(store + 8 + uint64_t(i) * 4, 4);
        auto& d = data[i];
        d.count = hvar.read(p, 2);
        const unsigned words = hvar.read(p + 2, 2);
        d.wide = words & 0x8000;
        d.words = words & 0x7fff;
        d.regions = hvar.read(p + 4, 2);
        d.indices = p + 6;
        d.rows = d.indices + uint64_t(d.regions) * 2;
        d.stride = uint64_t(d.words) * (d.wide ? 4 : 2) +
                   uint64_t(d.regions - std::min(d.words, d.regions)) * (d.wide ? 2 : 1);
        if (d.words > d.regions || !hvar.contains(d.rows, uint64_t(d.count) * d.stride)) return {};
        for (unsigned j = 0; j < d.regions; ++j)
            if (hvar.read(d.indices + uint64_t(j) * 2, 2) >= regionCount) return {};
    }
    if (!hvar.valid || !hhea.valid || !hmtx.valid) return {};
    std::vector<float> result(glyphCount);
    for (unsigned glyph = 0; glyph < glyphCount; ++glyph) {
        unsigned outer = 0, inner = glyph;
        if (mapping) {
            const unsigned entry = hvar.read(mapEntries + uint64_t(std::min(glyph, mapCount - 1)) * entryBytes,
                                             entryBytes);
            outer = entry >> innerBits;
            inner = entry & ((1u << innerBits) - 1);
        }
        // an unmapped variation index contributes no delta to the base metric.
        double advance = hmtx.read(uint64_t(std::min(glyph, metrics - 1)) * 4, 2);
        if (outer < data.size() && inner < data[outer].count) {
            const auto& d = data[outer];
            uint64_t p = d.rows + uint64_t(inner) * d.stride;
            for (unsigned j = 0; j < d.regions; ++j) {
                const unsigned bytes = j < d.words ? (d.wide ? 4 : 2) : (d.wide ? 2 : 1);
                const unsigned region = hvar.read(d.indices + uint64_t(j) * 2, 2);
                advance += hvar.signedRead(p, bytes) * scalars[region];
                p += bytes;
            }
        }
        result[glyph] = static_cast<float>(std::max(0.0, advance));
    }
    return hvar.valid && hmtx.valid ? result : std::vector<float>{};
}

}  // namespace peach_text

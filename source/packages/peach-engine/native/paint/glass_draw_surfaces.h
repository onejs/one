#ifndef PEACH_PAINT_GLASS_DRAW_SURFACES_H_
#define PEACH_PAINT_GLASS_DRAW_SURFACES_H_

#include "include/core/SkSurface.h"
#include "include/core/SkColorSpace.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace peach_glass {

class DrawSurfaces {
    struct Entry {
        sk_sp<SkSurface> parent, surface;
        double width, height;
        SkColorType color;
        bool used;
        uint64_t tick;
    };
    std::vector<Entry> entries_;
    uint64_t tick_ = 0;

    void prune() {
        while (entries_.size() > 2) {
            auto oldest = entries_.end();
            for (auto at = entries_.begin(); at != entries_.end(); ++at)
                if (!at->used && (oldest == entries_.end() || at->tick < oldest->tick)) oldest = at;
            if (oldest == entries_.end()) return;
            entries_.erase(oldest);
        }
    }
    static int dimension(double value) {
        const double modulus = std::fmod(value, 4294967296.0);
        return static_cast<int>(modulus >= 2147483648.0 ? modulus - 4294967296.0 : modulus);
    }
public:
    SkSurface* acquire(SkSurface* parent, double width, double height,
                       SkColorType color = kUnknown_SkColorType) {
        if (!std::isfinite(width) || width < 1 || width != std::floor(width) ||
            !std::isfinite(height) || height < 1 || height != std::floor(height)) return nullptr;
        ++tick_;
        for (auto& entry : entries_)
            if (!entry.used && entry.parent.get() == parent && entry.width == width &&
                entry.height == height && entry.color == color) {
                entry.used = true;
                entry.tick = tick_;
                return entry.surface.get();
            }
        auto surface = parent->makeSurface(SkImageInfo::Make(dimension(width), dimension(height),
            color == kUnknown_SkColorType ? parent->imageInfo().colorType() : color,
            kPremul_SkAlphaType, SkColorSpace::MakeSRGB()));
        if (!surface) return nullptr;
        SkSurface* result = surface.get();
        entries_.push_back({sk_ref_sp(parent), std::move(surface), width, height, color, true, tick_});
        prune();
        return result;
    }
    void release(SkSurface* surface) {
        for (auto& entry : entries_)
            if (entry.surface.get() == surface) {
                entry.used = false;
                entry.tick = ++tick_;
                prune();
                return;
            }
    }
    void dispose(SkSurface* parent) {
        entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
            [&](const Entry& entry) { return entry.parent.get() == parent; }), entries_.end());
    }
    void clear() { entries_.clear(); tick_ = 0; }
};

inline DrawSurfaces sdfContentSurfaces, sdfFieldSurfaces;

}
#endif

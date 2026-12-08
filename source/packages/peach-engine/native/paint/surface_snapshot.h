#ifndef PEACH_PAINT_SURFACE_SNAPSHOT_H_
#define PEACH_PAINT_SURFACE_SNAPSHOT_H_

#include "include/core/SkImage.h"
#include "include/core/SkRect.h"
#include "include/core/SkSurface.h"

#include <utility>

#ifdef SK_GRAPHITE
#include "include/gpu/graphite/Surface.h"
#include "src/gpu/graphite/Surface_Graphite.h"
#endif

namespace peach_surface_snapshot {

// a capture of a surface that keeps drawing must survive its later draws. graphite's
// legacy full snapshot caches an image that conflicts with its subsequent subset
// copies and temporary views, so every graphite capture uses explicit copies.
inline sk_sp<SkImage> snapshot(SkSurface* surface, const SkIRect* subset = nullptr) {
    SkIRect bounds = SkIRect::MakeWH(surface->width(), surface->height());
    if (subset && !bounds.intersect(*subset)) return nullptr;
#ifdef SK_GRAPHITE
    if (surface->recorder()) {
        const auto* graphite = static_cast<const skgpu::graphite::Surface*>(surface);
        return SkSurfaces::AsImageCopy(sk_ref_sp(surface), &bounds,
                                      graphite->target().mipmapped());
    }
#endif
    return surface->makeImageSnapshot(bounds);
}

inline sk_sp<SkImage> snapshot(SkSurface* surface, const SkIRect& subset) {
    return snapshot(surface, &subset);
}

// a surface drawn once and then dropped hands its texture to the image with no
// copy: graphite marks the device immutable when its last surface ref goes, so
// callers pass their only ref and never draw to that surface again.
inline sk_sp<SkImage> take(sk_sp<SkSurface> surface) {
    if (!surface) return nullptr;
#ifdef SK_GRAPHITE
    if (surface->recorder()) return SkSurfaces::AsImage(std::move(surface));
#endif
    return surface->makeImageSnapshot();
}

} // namespace peach_surface_snapshot

#endif

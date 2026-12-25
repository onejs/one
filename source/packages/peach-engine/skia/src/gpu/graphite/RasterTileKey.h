// PEACH
#ifndef skgpu_graphite_RasterTileKey_DEFINED
#define skgpu_graphite_RasterTileKey_DEFINED

#include "include/core/SkBitmap.h"
#include "include/core/SkImage.h"
#include "include/core/SkPixelRef.h"
#include "include/core/SkRect.h"
#include "src/image/SkImage_Base.h"

#include <cstdint>

namespace skgpu::graphite {

// a tile of a large raster image is a new SkImage, with a new unique ID, every time it is drawn.
// its pixels and its place in them name it, so an ImageProvider uploads it once.
struct RasterTileKey {
    uint32_t id = 0;
    SkIRect tile = SkIRect::MakeEmpty();

    explicit RasterTileKey(const SkImage* image) : id(image->uniqueID()) {
        const SkBitmap* pixels = as_IB(image)->onPeekBitmap();
        if (!pixels || !pixels->pixelRef() ||
            pixels->dimensions() == pixels->pixelRef()->dimensions()) return;
        const SkIPoint origin = pixels->pixelRefOrigin();
        id = pixels->getGenerationID();
        tile = SkIRect::MakeXYWH(origin.fX, origin.fY, pixels->width(), pixels->height());
    }
    bool operator==(const RasterTileKey&) const = default;
};

}  // namespace skgpu::graphite

#endif

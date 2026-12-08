#ifndef PEACH_PAINT_CSS_BACKDROP_H_
#define PEACH_PAINT_CSS_BACKDROP_H_

#include "include/core/SkBitmap.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageFilter.h"
#include "include/core/SkMatrix.h"
#include <array>

struct peach_core;
class SkPicture;
class SkSurface;

namespace peach_paint {

struct CssBackdropCache {
    SkBitmap source;
    sk_sp<SkImage> filtered;
    sk_sp<SkImageFilter> filter;
    SkRect area;
    SkMatrix matrix;
    SkIRect clip;
};

struct CssBackdropCapture {
    int slot;
    SkSurface* target;
    SkIRect screenPixels;
    CssBackdropCache& cache;
    sk_sp<SkImage> image;
    bool failed = false;
};

extern thread_local CssBackdropCapture* cssBackdropCapture;

struct CssRasterPictureSource {
    void* context;
    bool (*prepare)(void*, int);
};

inline thread_local const CssRasterPictureSource* cssRasterPictures = nullptr;

sk_sp<SkImage> renderCssBackdrop(peach_core* core, int slot, const SkIRect& screenPixels,
                                CssBackdropCache& cache);
extern thread_local int cssForegroundCapture;

struct CssEffectsViewport {
    int slot = -1;
    bool needsBlendBackdrop = false;
};
CssEffectsViewport cssEffectsViewport(peach_core* core);
bool cssForegroundExtent(int slot, double scale, SkIRect& localPixels);
std::array<double, 2> cssForegroundRevision(peach_core* core, int slot);
struct CssForegroundSource {
    peach_core* core;
    int slot;
    SkIRect pixels;
    SkImageInfo info() const;
    static void draw(void* user, SkSurface* target);
    sk_sp<SkPicture> recordBox() const;
    sk_sp<SkImage> raster();
};
bool cssForegroundSource(peach_core* core, int slot, CssForegroundSource& source);

}  // namespace peach_paint

#endif

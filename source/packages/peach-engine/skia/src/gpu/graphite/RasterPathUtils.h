/*
 * Copyright 2024 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_RasterPathUtils_DEFINED
#define skgpu_graphite_RasterPathUtils_DEFINED

#include "include/core/SkBitmap.h"
#include "include/core/SkM44.h"
#include "include/core/SkMatrix.h"
#include "include/private/SkNoncopyable.h"
#include "src/core/SkDraw.h"
#include "src/core/SkRasterClip.h"
#include "src/core/SkTHash.h"
#include "src/core/SkVx.h"
#include "src/gpu/ResourceKey.h"
#include "src/gpu/graphite/ClipStack.h"
#include "src/gpu/graphite/TextureProxy.h"

#include <optional>

namespace skgpu::graphite {

class Recorder;
class Shape;
class Transform;

/**
 * The RasterMaskHelper helps generate masks using the software rendering
 * path. It is intended to be used as:
 *
 *   RasterMaskHelper helper(pixmapstorage);
 *   helper.init(...);
 *   helper.drawShape(...);
 *
 * The result of this process will be the mask rendered in the Pixmap,
 * at the upper left hand corner of the bounds.
 *
 * This can be used for clip masks as well, by doing:
 *   helper.drawClip(...);
 *
 * Rasterized clip masks will include the inversion in the mask; rasterized path
 * masks assume that the CoverageMask shader will handle the inversion.
 */

class RasterMaskHelper : SkNoncopyable {
public:
    // Let RasterMaskHelper allocate the backing store (A8). The caller can optionally
    // provide a padding and a translation applied to each draw. The padding is added to
    // the size on all four sides but excluded from the area rendered to. That is, (0,0)
    // will refer to the top-left pixel *inside* the padding. Since each draw method
    // takes a Transform, the translation is just a convenience to save repeated
    // concatenations when the caller already has prebuilt Transforms. The entire
    // allocation (including the padding) is initialized to initialAlpha.
    static std::tuple<SkBitmap, RasterMaskHelper> Allocate(SkISize size,
                                                           SkIVector translation = {0, 0},
                                                           int padding = 0,
                                                           SkAlpha initialAlpha = 0);
    // The caller provides the storage, which must be A8.
    explicit RasterMaskHelper(SkPixmap pixmap, SkIVector translation = {0, 0});

    // Draw a single shape into the bitmap (as a path) at location resultBounds.
    void drawShape(const Shape& shape,
                   const Transform& localToDevice,
                   const SkStrokeRec& strokeRec);

    // Draw a single shape into the bitmap (as a path) at location resultBounds.
    // Variant used for clipping.
    void drawClip(const Shape& shape, const Transform& localToDevice, uint8_t alpha);

private:
    SkPixmap     fPixels;
    SkRasterClip fRasterClip;
    SkVector     fTranslate;
};

skgpu::UniqueKey GeneratePathMaskKey(const Shape& shape,
                                     const Transform& transform,
                                     const SkStrokeRec& strokeRec,
                                     skvx::half2 maskOrigin,
                                     skvx::half2 maskSize);

skgpu::UniqueKey GenerateClipMaskKey(uint32_t stackRecordID,
                                     const ClipStack::ElementList* elementsForMask,
                                     SkIRect maskDeviceBounds,
                                     bool includeBounds,
                                     SkIRect* keyBounds,
                                     bool* usesPathKey);

// fork: masks too large for the atlas plots (a full-width card or a screen at 3x) go to the
// ProxyCache under their exact bounds and subpixel offset, so a moving mask adds a new texture every
// frame, and the cache holds them until its budget fills; webkit also keeps a destroyed texture
// resident until its bind group is garbage collected. this tracks the recording that last drew
// each such key and removes the entries that neither the recording being built nor the one before
// it drew, so a still mask stays cached while a moving mask's texture returns for reuse.
class LargeMaskKeys {
public:
    // whole masks live here through compact's texel budget, even after an age sweep
    // of the recorder's transient proxies. other keys track just their last use.
    sk_sp<TextureProxy> markUsed(Recorder*, const skgpu::UniqueKey&, size_t retainedTexels = 0);
    void hold(const skgpu::UniqueKey&, sk_sp<TextureProxy>);
    // records that the recording being built draws a whole-shape key at this device translation,
    // and returns whether it is still: the previous recording drew the key at this translation
    bool notePlacement(Recorder*, const skgpu::UniqueKey&, SkPoint translation);
    // removes the masks drawn by neither the recording being built nor the previous one, except
    // the most recently drawn whole-shape masks that fit kRetainedTexels
    void compact(Recorder*);
    // drops all cached whole-shape masks and proxy-cache entries on idle GPU trim
    void freeGpuResources(Recorder*);

    // fork: the whole mask a shape last rasterized, by the shape's own key, which a draw of the
    // shape under a nearby 2x2 samples scaled while the shape moves
    struct ScaleSource {
        sk_sp<TextureProxy> fProxy;
        skgpu::UniqueKey fKey;
        SkMatrix fLinear;
        SkIVector fOffset;
        SkISize fSize;
        // the whole shape's bounds in the same space as fOffset
        SkIRect fShapeBounds;
        // a window covers part of the shape, so texels a draw needs past it are missing
        bool fWindowed = false;
        uint32_t fRecordingID = 0;
    };
    // the shape's source, marked as drawn by the recording being built
    const ScaleSource* useScaleSource(Recorder*, const skgpu::UniqueKey& shapeKey);
    void setScaleSource(Recorder*, const skgpu::UniqueKey& shapeKey, ScaleSource);

    // fork: the part of a large shape's mask a draw rasterizes, in the mask's linear space: a
    // window the shape's recent draws rasterized that holds 'need', else 'need' outset by
    // 'margin' and stretched ahead of its motion, up to 'maxSize', within 'bounds'. a moving
    // shape keeps sampling one window until its visible part leaves it, and a few windows serve
    // a shape drawn at several places
    SkIRect window(Recorder*, const skgpu::UniqueKey& shapeKey, SkIRect need, SkIRect bounds,
                   int margin, int maxSize);

private:
    struct KeyHash {
        uint32_t operator()(const skgpu::UniqueKey& key) const { return key.hash(); }
    };
    skia_private::THashMap<skgpu::UniqueKey, ScaleSource, KeyHash> fScaleSources;
    struct Window {
        SkIRect fRect;
        uint32_t fRecordingID = 0;
    };
    struct Windows {
        skia_private::STArray<4, Window> fWindows;
        // where the last recording needed the shape, and how far it moved since the one before
        SkIRect fLastNeed = SkIRect::MakeEmpty();
        uint32_t fLastRecordingID = 0;
        SkIVector fMotion = {0, 0};
    };
    skia_private::THashMap<skgpu::UniqueKey, Windows, KeyHash> fWindows;
    struct Placements {
        uint32_t fRecordingID = 0;
        skia_private::STArray<2, SkPoint> fCurrent;
        skia_private::STArray<2, SkPoint> fPrevious;
    };
    struct Use {
        uint32_t fRecordingID = 0;
        size_t fRetainedTexels = 0;
        sk_sp<TextureProxy> fProxy;
    };
    skia_private::THashMap<skgpu::UniqueKey, Use, KeyHash> fLastUse;
    skia_private::THashMap<skgpu::UniqueKey, Placements, KeyHash> fPlacements;
};

// fork: whole-shape masks drawn since the last call that were resampled at a fractional or
// rotated translation, so a moving or newly drawn shape's coverage only approximates the exact
// mask. the embedder repaints after a frame that drew any: a shape drawn where the previous
// recording drew it takes the exact mask, so the frame after motion stops is exact.
uint32_t TakeApproximateWholeMaskDraws();

// fork: whether a whole-shape mask may stand in, resampled, for a shape that moves or first
// appears. an embedder turns it off while recording pixels it reads back once (a capture), which
// no later repaint corrects, so every large mask in them is exact.
void SetWholeMaskResampling(bool enabled);

// fork: a fill or a one-shape clip too large for the atlas plots is cached whole, rasterized
// without its device translation and sampled at that translation's fraction with linear
// filtering, so a mask that only moves reuses its texture instead of rasterizing and uploading a
// new one every frame. the key is the shape's data and the upper 2x2, so the mask depends on
// neither the draw's history nor the path's generation id. an inverse mask (a difference clip)
// holds 1 - coverage, which is also what the texture clamps to outside the shape. resampling
// spreads an antialiased edge over two pixels, so the mask replaces upstream's exact one only
// where it is exact (a whole-pixel translation under a 2x2 without rotation or skew) or while
// the shape moves or first appears; a shape drawn where it was drawn before returns no whole
// mask.
struct WholeShapeMask {
    sk_sp<TextureProxy> fProxy;
    // device position of the first unpadded texel, before the fractional translation
    SkIPoint fOrigin;
    // the device translation's fraction, in [0, 1)
    skvx::float2 fFraction;
    // fork: set when a mask rasterized under another 2x2 stands in for a shape that scales: the
    // transform from its unpadded texels to the device, and their extent
    std::optional<SkM44> fScaledToDevice;
    SkISize fSize = {0, 0};
};

std::optional<WholeShapeMask> FindOrCreateWholeShapeMask(Recorder*,
                                                         LargeMaskKeys*,
                                                         const Shape&,
                                                         const Transform& localToDevice,
                                                         const SkStrokeRec&,
                                                         int padding,
                                                         bool inverse,
                                                         bool mayScale = false,
                                                         const SkIRect* deviceNeed = nullptr);

}  // namespace skgpu::graphite

#endif  // skgpu_graphite_RasterPathUtils_DEFINED

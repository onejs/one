/*
 * Copyright 2024 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "src/gpu/graphite/RasterPathUtils.h"

#include "include/core/SkStrokeRec.h"
#include "include/private/SkAlign.h"
#include "include/private/SkFixed.h"
#include "include/private/SkMalloc.h"
#include "include/private/SkTo.h"
#include "include/private/SkTArray.h"
#include "src/core/SkBlitter_A8.h"
#include "src/core/SkFloatBits.h"
#include "src/core/SkMathPriv.h"
#include "modules/canvaskit/peach/frame-breakdown.h"
#include "src/core/SkMipmap.h"
#include "src/gpu/graphite/ProxyCache.h"
#include "src/gpu/graphite/TextureUtils.h"
#include "src/core/SkPathPriv.h"
#include "src/gpu/tessellate/AffineMatrix.h"
#include "src/gpu/tessellate/PatchWriter.h"
#include "src/gpu/tessellate/Tessellation.h"
#include "src/gpu/tessellate/WangsFormula.h"
#include "src/gpu/graphite/RecorderPriv.h"
#include "src/gpu/graphite/geom/Shape.h"
#include "src/gpu/graphite/geom/Transform.h"

#include <algorithm>
#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

namespace skgpu::graphite {

std::tuple<SkBitmap, RasterMaskHelper> RasterMaskHelper::Allocate(SkISize size,
                                                                  SkIVector translation,
                                                                  int padding,
                                                                  SkAlpha initialAlpha) {
    SkASSERT(padding >= 0);
    SkASSERT(!size.isEmpty());

    SkISize paddedSize{size.width() + 2 * padding, size.height() + 2 * padding};
    SkBitmap bitmap;
    bitmap.allocPixels(SkImageInfo::MakeA8(paddedSize));
    if (initialAlpha) {
        memset(bitmap.getAddr(0, 0), initialAlpha, bitmap.computeByteSize());
    }

    const SkPixmap outerPM = bitmap.pixmap();
    SkPixmap innerPM;
    SkAssertResult(outerPM.extractSubset(&innerPM, SkIRect::MakePtSize({padding, padding}, size)));

    return std::make_tuple(std::move(bitmap), RasterMaskHelper{innerPM, translation});
}

RasterMaskHelper::RasterMaskHelper(SkPixmap pixmap, SkIVector translation)
        : fPixels{pixmap}
        , fRasterClip{SkIRect::MakeSize(pixmap.dimensions())} {
    SkASSERT(fPixels.addr());
    SkASSERT(!fPixels.info().dimensions().isEmpty());
    SkASSERT(pixmap.colorType() == kAlpha_8_SkColorType);

    fTranslate.fX = translation.fX;
    fTranslate.fY = translation.fY;
}

skcpu::Draw make_draw(const SkPixmap& pm, const SkRasterClip& rc, const SkMatrix& m) {
    skcpu::Draw draw;
    draw.fDst = pm;
    draw.fBlitterChooser = SkA8Blitter_Choose;
    draw.fCTM = &m;
    draw.fRC = &rc;
    return draw;
}

namespace {

// fork: android draws a small antialiased nonconvex fill through hwui's path atlas. ganesh's
// AtlasPathRenderer stencils the path into a four-sample atlas with fixed-count curve
// tessellation: every curve becomes line segments whose vertices the rasterizer snaps to a 1/16
// pixel grid, and each pixel's coverage is the share of its four samples the segments enclose.
// this reproduces that coverage from the same tessellation (Wang's formula, the PatchWriter chops
// and the shader's de Casteljau evaluation) with integer edge equations, because the cpu scan
// converter interpolates edge crossings in fixed point and differs from the rasterizer on exact ties.
constexpr int kGridBits = 4;                  // vertices snap to 1/16 pixel
constexpr int kGridSize = 1 << kGridBits;
// the sample pattern of four-sample multisampling, in grid units from the pixel corner,
// ordered by sample row so a sweep meets the rows in increasing y
constexpr int kSampleX[4] = {6, 14, 2, 10};
// atlas transposition swaps the sample axes; keep the phases ordered by sample row.
constexpr int kTransposedSampleX[4] = {10, 2, 14, 6};
constexpr int kSampleY[4] = {2, 6, 10, 14};

struct PatchBytes {
    // the allocator PatchWriter appends to: one patch is four control points and a curve type
    explicit PatchBytes(size_t stride, std::vector<uint8_t>* bytes) : fStride(stride), fBytes(bytes) {}
    skgpu::VertexWriter append(const skgpu::tess::LinearTolerances&) {
        const size_t offset = fBytes->size();
        fBytes->resize(offset + fStride);
        return skgpu::VertexWriter(fBytes->data() + offset);
    }
    size_t fStride;
    std::vector<uint8_t>* fBytes;
};

using PatchCapture = skgpu::tess::PatchWriter<
        PatchBytes, skgpu::tess::Required<skgpu::tess::PatchAttribs::kExplicitCurveType>>;

struct GridEdge {
    // y0 < y1, in grid units; dir is +1 when the contour ran toward +y
    int32_t x0, y0, x1, y1;
    int32_t dir;
};

struct GridPolygon {
    std::vector<GridEdge> fEdges;
    SkIPoint fStart = {0, 0};
    SkIPoint fLast = {0, 0};
    bool fOpen = false;

    static int32_t Snap(float v) {
        // roundEven, as the vertex shader's projection to the sample grid
        return static_cast<int32_t>(std::nearbyint(v * kGridSize));
    }
    void moveTo(skvx::float2 p) {
        this->close();
        fStart = fLast = {Snap(p.x()), Snap(p.y())};
        fOpen = true;
    }
    void lineTo(skvx::float2 p) {
        const SkIPoint next = {Snap(p.x()), Snap(p.y())};
        if (next.fY != fLast.fY) {
            const bool down = next.fY > fLast.fY;
            fEdges.push_back(down ? GridEdge{fLast.fX, fLast.fY, next.fX, next.fY, 1}
                                  : GridEdge{next.fX, next.fY, fLast.fX, fLast.fY, -1});
        }
        fLast = next;
    }
    // a fill closes every contour
    void close() {
        if (fOpen && fLast != fStart) {
            this->lineTo({static_cast<float>(fStart.fX) / kGridSize,
                          static_cast<float>(fStart.fY) / kGridSize});
        }
        fOpen = false;
    }
};

float hw_mix(float a, float b, float t) { return a * (1.f - t) + b * t; }

skvx::float2 hw_mix(skvx::float2 a, skvx::float2 b, float t) {
    return skvx::float2{hw_mix(a.x(), b.x(), t), hw_mix(a.y(), b.y(), t)};
}

// the fixed-count vertices of one patch, as GrPathTessellationShader's middle-out shader places
// them: 2^resolveLevel segments, each vertex a de Casteljau evaluation at a multiple of 1/32
void emit_patch_vertices(GridPolygon* polygon, const SkPoint p[4], bool conic, float w) {
    using namespace skgpu::tess;
    int level;
    if (conic) {
        level = skgpu::wangs_formula::conic_log2(kPrecision, p, w);
    } else {
        level = skgpu::wangs_formula::cubic_log2(kPrecision, p);
    }
    level = std::min(level, kMaxResolveLevel);
    const int segments = 1 << level;
    const skvx::float2 p0 = sk_bit_cast<skvx::float2>(p[0]);
    skvx::float2 p1 = sk_bit_cast<skvx::float2>(p[1]);
    const skvx::float2 p2 = sk_bit_cast<skvx::float2>(p[2]);
    // a conic is unprojected into homogeneous space and shares the cubic's code with p3 = p2
    const skvx::float2 p3 = conic ? p2 : sk_bit_cast<skvx::float2>(p[3]);
    if (conic) {
        p1 = p1 * w;
    }
    for (int i = 1; i < segments; ++i) {
        const float t = static_cast<float>(i << (kMaxResolveLevel - level)) *
                        (1.f / kMaxParametricSegments);
        const skvx::float2 ab = hw_mix(p0, p1, t);
        const skvx::float2 bc = hw_mix(p1, p2, t);
        skvx::float2 pt;
        if (conic) {
            const skvx::float2 abc = hw_mix(ab, bc, t);
            const float u = hw_mix(1.f, w, t);
            const float v = w + 1.f - u;
            pt = abc / hw_mix(u, v, t);
        } else {
            const skvx::float2 cd = hw_mix(p2, p3, t);
            pt = hw_mix(hw_mix(ab, bc, t), hw_mix(bc, cd, t), t);
        }
        polygon->lineTo(pt);
    }
    polygon->lineTo(p3);
}

// the unit of arithmetic below is a 1/16 pixel; products of two of them stay far inside 64 bits
int64_t ceil_div(int64_t numerator, int64_t denominator) {
    int64_t q = numerator / denominator;
    if (numerator > 0 && numerator % denominator != 0) {
        ++q;
    }
    return q;
}

}  // namespace

static void draw_hwui_atlas_coverage(const SkPixmap& pixels,
                                     const SkPath& path,
                                     const SkMatrix& matrix) {
    using namespace skgpu::tess;
    SkASSERT(!matrix.hasPerspective() && path.isFinite());
    SkIRect pathDevBounds;
    matrix.mapRect(path.getBounds()).roundOut(&pathDevBounds);
    const int pathWidth = pathDevBounds.width();
    const int pathHeight = pathDevBounds.height();
    SkASSERT(pathWidth > 0 && pathHeight > 0);
    // ganesh packs the larger dimension as height within one pow2 band, and the smaller
    // dimension as height across different bands. its atlas draw transposes the device axes.
    const bool transposed = SkNextPow2(pathWidth) == SkNextPow2(pathHeight)
                                    ? pathWidth > pathHeight
                                    : pathHeight > pathWidth;
    const int* sampleX = transposed ? kTransposedSampleX : kSampleX;
    const AffineMatrix m(matrix);
    GridPolygon polygon;
    std::vector<uint8_t> bytes;
    // the control points are mapped to device space on the cpu, so the patches, Wang's formula and
    // the chops all work in device space
    PatchCapture writer(PatchAttribs::kExplicitCurveType, &bytes);
    for (auto [verb, pts, weight] : SkPathPriv::Iterate(path)) {
        switch (verb) {
            case SkPathVerb::kMove:
                polygon.moveTo(m.map1Point(pts));
                break;
            case SkPathVerb::kLine:
                polygon.lineTo(m.map1Point(pts + 1));
                break;
            case SkPathVerb::kClose:
                polygon.close();
                break;
            case SkPathVerb::kQuad:
            case SkPathVerb::kConic:
            case SkPathVerb::kCubic: {
                auto [p0, p1] = m.map2Points(pts);
                bytes.clear();
                if (verb == SkPathVerb::kCubic) {
                    auto [p2, p3] = m.map2Points(pts + 2);
                    writer.writeCubic(p0, p1, p2, p3);
                } else {
                    auto p2 = m.map1Point(pts + 2);
                    if (verb == SkPathVerb::kQuad) {
                        writer.writeQuadratic(p0, p1, p2);
                    } else {
                        writer.writeConic(p0, p1, p2, *weight);
                    }
                }
                // a degenerate patch is dropped, and its end point is the current one
                constexpr size_t kStride = PatchStride(PatchAttribs::kExplicitCurveType);
                for (size_t offset = 0; offset < bytes.size(); offset += kStride) {
                    float patch[9];
                    memcpy(patch, bytes.data() + offset, sizeof(patch));
                    SkPoint control[4];
                    memcpy(control, patch, sizeof(control));
                    const bool conic = patch[8] == kConicCurveType;
                    emit_patch_vertices(&polygon, control, conic, conic ? patch[6] : 1.f);
                }
                break;
            }
        }
    }
    polygon.close();

    const int width = pixels.width();
    const int height = pixels.height();
    std::vector<GridEdge>& edges = polygon.fEdges;
    if (edges.empty() || width <= 0 || height <= 0) {
        return;
    }
    std::sort(edges.begin(), edges.end(), [](const GridEdge& a, const GridEdge& b) {
        return a.y0 < b.y0;
    });

    struct Crossing {
        int32_t fPixel;  // first pixel whose sample is at or beyond the edge
        int32_t fDelta;  // the edge's winding direction
    };
    const bool evenOdd = path.getFillType() == SkPathFillType::kEvenOdd;
    std::vector<const GridEdge*> active;
    std::vector<Crossing> crossings;
    std::vector<int16_t> samples(width + 1);
    size_t nextEdge = 0;
    for (int y = 0; y < height; ++y) {
        std::fill(samples.begin(), samples.end(), 0);
        for (int s = 0; s < 4; ++s) {
            const int64_t sampleY = static_cast<int64_t>(y) * kGridSize + kSampleY[s];
            while (nextEdge < edges.size() && edges[nextEdge].y0 <= sampleY) {
                active.push_back(&edges[nextEdge++]);
            }
            crossings.clear();
            size_t kept = 0;
            for (const GridEdge* e : active) {
                if (e->y1 <= sampleY) {
                    continue;  // half open: a sample on the bottom end belongs to the next edge
                }
                active[kept++] = e;
                // x of the edge at the sample row is numerator / dy; the sample at x = sx is
                // beyond it from the first pixel whose x is at least that
                const int64_t dy = e->y1 - e->y0;
                const int64_t numerator = static_cast<int64_t>(e->x0) * dy +
                                          static_cast<int64_t>(e->x1 - e->x0) * (sampleY - e->y0);
                const int64_t first = ceil_div(numerator - sampleX[s] * dy, kGridSize * dy);
                crossings.push_back({static_cast<int32_t>(std::clamp<int64_t>(first, 0, width)),
                                     e->dir});
            }
            active.resize(kept);
            std::sort(crossings.begin(), crossings.end(), [](const Crossing& a, const Crossing& b) {
                return a.fPixel < b.fPixel;
            });
            int winding = 0;
            for (size_t i = 0; i < crossings.size();) {
                const int32_t pixel = crossings[i].fPixel;
                for (; i < crossings.size() && crossings[i].fPixel == pixel; ++i) {
                    winding += crossings[i].fDelta;
                }
                const int32_t end = i < crossings.size() ? crossings[i].fPixel : width;
                if ((evenOdd ? (winding & 1) : winding) != 0 && end > pixel) {
                    ++samples[pixel];
                    --samples[end];
                }
            }
        }
        uint8_t* row = pixels.writable_addr8(0, y);
        int count = 0;
        for (int x = 0; x < width; ++x) {
            count += samples[x];
            row[x] = static_cast<uint8_t>((count * 255 + 2) / 4);
        }
    }
}

void RasterMaskHelper::drawShape(const Shape& shape,
                                 const Transform& localToDevice,
                                 const SkStrokeRec& strokeRec) {
    SkPaint paint;
    paint.setBlendMode(SkBlendMode::kSrc);  // "Replace" mode
    paint.setAntiAlias(true);
    // SkPaint's color is unpremul so this will produce alpha in every channel.
    paint.setColor(SK_ColorWHITE);
    strokeRec.applyToPaint(&paint);

    SkMatrix translatedMatrix = SkMatrix(localToDevice);
    translatedMatrix.postTranslate(fTranslate.fX, fTranslate.fY);

    // TODO: use drawRect, drawRRect, drawArc
    SkPath path = shape.asPath();
    if (path.isInverseFillType()) {
        // The shader will handle the inverse fill in this case
        path.toggleInverseFillType();
    }
    if (shape.isHwuiAtlasCoverage()) {
        draw_hwui_atlas_coverage(fPixels, path, translatedMatrix);
        return;
    }
    make_draw(fPixels, fRasterClip, translatedMatrix).drawPathCoverage(path, paint);
}

void RasterMaskHelper::drawClip(const Shape& shape, const Transform& localToDevice, uint8_t alpha) {
    SkPaint paint;
    paint.setBlendMode(SkBlendMode::kSrc);  // "Replace" mode
    paint.setAntiAlias(true);
    // SkPaint's color is unpremul so this will produce alpha in every channel.
    paint.setColor(SkColorSetARGB(alpha, 0xFF, 0xFF, 0xFF));

    SkMatrix translatedMatrix = SkMatrix(localToDevice);
    translatedMatrix.postTranslate(fTranslate.fX, fTranslate.fY);

    // TODO: use drawRect, drawRRect, drawArc
    SkPath path = shape.asPath();
    skcpu::Draw draw = make_draw(fPixels, fRasterClip, translatedMatrix);
    // Because we could be combining multiple paths into one entry we don't touch
    // the inverse fill in this case.
    if (0xFF == alpha) {
        SkASSERT(0xFF == paint.getAlpha());
        draw.drawPathCoverage(path, paint);
    } else {
        draw.drawPath(path, paint, nullptr);
    }
}

void add_transform_key(skgpu::UniqueKey::Builder* builder,
                       int startIndex,
                       const Transform& transform) {
    // We require the upper left 2x2 of the matrix to match exactly for a cache hit.
    SkMatrix mat = transform.matrix().asM33();
    SkScalar sx = mat.get(SkMatrix::kMScaleX);
    SkScalar sy = mat.get(SkMatrix::kMScaleY);
    SkScalar kx = mat.get(SkMatrix::kMSkewX);
    SkScalar ky = mat.get(SkMatrix::kMSkewY);
#ifdef SK_BUILD_FOR_ANDROID_FRAMEWORK
    // fractional translate does not affect caching on android, matching hwui behavior.
    SkScalar fracX = 0;
    SkScalar fracY = 0;
#else
    SkScalar tx = mat.get(SkMatrix::kMTransX);
    SkScalar ty = mat.get(SkMatrix::kMTransY);
    // the raster mask uses the exact fractional translation. quantizing the
    // cache key to 1/256 px reuses coverage from another draw history and
    // changes antialiased edge pixels after an animation settles.
    SkScalar fracX = SkScalarFraction(tx);
    SkScalar fracY = SkScalarFraction(ty);
#endif
    (*builder)[startIndex + 0] = SkFloat2Bits(sx);
    (*builder)[startIndex + 1] = SkFloat2Bits(sy);
    (*builder)[startIndex + 2] = SkFloat2Bits(kx);
    (*builder)[startIndex + 3] = SkFloat2Bits(ky);
    (*builder)[startIndex + 4] = SkFloat2Bits(fracX);
    (*builder)[startIndex + 5] = SkFloat2Bits(fracY);
}

skgpu::UniqueKey GeneratePathMaskKey(const Shape& shape,
                                     const Transform& transform,
                                     const SkStrokeRec& strokeRec,
                                     skvx::half2 maskOrigin,
                                     skvx::half2 maskSize) {
    skgpu::UniqueKey maskKey;
    {
        static const skgpu::UniqueKey::Domain kDomain = skgpu::UniqueKey::GenerateDomain();
        uint16_t styleKeySize = 9;
        if (!strokeRec.isHairlineStyle() && !strokeRec.isFillStyle()) {
            // Add space for width and miter if needed
            styleKeySize += 2;
        }
        skgpu::UniqueKey::Builder builder(&maskKey, kDomain, styleKeySize + shape.keySize(),
                                          "Raster Path Mask");
        builder[0] = maskOrigin.x() | (maskOrigin.y() << 16);
        builder[1] = maskSize.x() | (maskSize.y() << 16);

        add_transform_key(&builder, 2, transform);
        // Distinguish between path styles. For anything but fill, we also need to include
        // the cap. (SW grows hairlines by 0.5 pixel with round and square caps). For stroke
        // or fill-and-stroke we need to include the join, width, and miter.
        static_assert(SkStrokeRec::kStyleCount <= (1 << 2));
        static_assert(SkPaint::kCapCount <= (1 << 2));
        static_assert(SkPaint::kJoinCount <= (1 << 2));
        uint32_t styleBits = strokeRec.getStyle();
        if (!strokeRec.isFillStyle()) {
            styleBits |= (strokeRec.getCap() << 2);
        }
        if (!strokeRec.isHairlineStyle() && !strokeRec.isFillStyle()) {
            styleBits |= (strokeRec.getJoin() << 4);
            builder[8] = SkFloat2Bits(strokeRec.getWidth());
            builder[9] = SkFloat2Bits(strokeRec.getMiter());
        }
        builder[styleKeySize-1] = styleBits;
        shape.writeKey(&builder[styleKeySize], /*includeInverted=*/false);
    }
    return maskKey;
}

skgpu::UniqueKey GenerateClipMaskKey(uint32_t stackRecordID,
                                     const ClipStack::ElementList* elementsForMask,
                                     SkIRect maskDeviceBounds,
                                     bool includeBounds,
                                     SkIRect* keyBounds,
                                     bool* usesPathKey) {
    static constexpr int kMaxShapeCountForKey = 4;
    static const skgpu::UniqueKey::Domain kDomain = skgpu::UniqueKey::GenerateDomain();

    skgpu::UniqueKey maskKey;
    // if the element list is too large we just use the stackRecordID
    if (elementsForMask->size() <= kMaxShapeCountForKey) {
        static constexpr int kXformKeySize = 7;
        uint16_t keySize = includeBounds ? 2 : 0;
        // Iterate through to get key size; given kMaxShapeCountForKey and Shape's own key size
        // limitations, this should always fit safely within a 16-bit number
        for (int i = 0; i < elementsForMask->size(); ++i) {
            keySize += kXformKeySize + (*elementsForMask)[i]->fShape.keySize();
        }

        skgpu::UniqueKey::Builder builder(&maskKey, kDomain, keySize, "Clip Path Mask");
        int elementKeyIndex = 0;
        Rect unclippedBounds = Rect::InfiniteInverted();
        for (int i = 0; i < elementsForMask->size(); ++i) {
            const ClipStack::Element* element = (*elementsForMask)[i];

            add_transform_key(&builder, elementKeyIndex, element->fLocalToDevice);
            uint32_t opBits = static_cast<uint32_t>(element->fOp);
            builder[elementKeyIndex + 6] = opBits;

            const Shape& shape = element->fShape;
            shape.writeKey(&builder[elementKeyIndex + kXformKeySize],
                            /*includeInverted=*/true);

            elementKeyIndex += kXformKeySize + shape.keySize();

            Rect transformedBounds = element->fLocalToDevice.mapRect(element->fShape.bounds());
            unclippedBounds.join(transformedBounds);
        }

        // The keyBounds are the maskDeviceBounds relative to the full transformed mask. We use
        // this to ensure we capture the situation where the maskDeviceBounds are equal in two
        // cases but actually enclose different regions of the full mask due to an integer
        // translation (which is not captured in the key) in the element transforms.
        *keyBounds = maskDeviceBounds.makeOffset(-unclippedBounds.left(),
                                                    -unclippedBounds.top());

        if (includeBounds) {
            SkASSERT(SkTFitsIn<int16_t>(keyBounds->left()));
            SkASSERT(SkTFitsIn<int16_t>(keyBounds->top()));
            SkASSERT(SkTFitsIn<int16_t>(keyBounds->right()));
            SkASSERT(SkTFitsIn<int16_t>(keyBounds->bottom()));

            builder[elementKeyIndex] = keyBounds->left() | (keyBounds->top() << 16);
            builder[elementKeyIndex+1] = keyBounds->right() | (keyBounds->bottom() << 16);
        }

        *usesPathKey = true;
        return maskKey;
    }

    // Either we have too many elements or at least one shape can't create a key
    skgpu::UniqueKey::Builder builder(&maskKey, kDomain, 1, "Clip SaveRecord Mask");
    builder[0] = stackRecordID;

    *usesPathKey = false;
    // It doesn't matter what the keyBounds are in this case --
    // the stackRecordID is enough to distinguish between clips.
    *keyBounds = {};
    return maskKey;
}

sk_sp<TextureProxy> LargeMaskKeys::markUsed(Recorder* recorder, const skgpu::UniqueKey& key,
                                            size_t retainedTexels) {
    Use* use = fLastUse.find(key);
    if (!use) {
        use = fLastUse.set(key, {});
    }
    use->fRecordingID = recorder->priv().nextRecordingID();
    use->fRetainedTexels = retainedTexels;
    return use->fProxy;
}

void LargeMaskKeys::hold(const skgpu::UniqueKey& key, sk_sp<TextureProxy> proxy) {
    if (Use* use = fLastUse.find(key)) {
        use->fProxy = std::move(proxy);
    }
}

bool LargeMaskKeys::notePlacement(Recorder* recorder,
                                  const skgpu::UniqueKey& key,
                                  SkPoint translation) {
    const uint32_t recordingID = recorder->priv().nextRecordingID();
    Placements* placements = fPlacements.find(key);
    if (!placements) {
        placements = fPlacements.set(key, Placements{});
    }
    if (placements->fRecordingID != recordingID) {
        if (placements->fRecordingID + 1 == recordingID) {
            placements->fPrevious = std::move(placements->fCurrent);
        } else {
            placements->fPrevious.clear();
        }
        placements->fCurrent.clear();
        placements->fRecordingID = recordingID;
    }
    if (std::find(placements->fCurrent.begin(), placements->fCurrent.end(), translation) ==
        placements->fCurrent.end()) {
        placements->fCurrent.push_back(translation);
    }
    return std::find(placements->fPrevious.begin(), placements->fPrevious.end(), translation) !=
           placements->fPrevious.end();
}

static uint32_t gApproximateWholeMaskDraws = 0;

uint32_t TakeApproximateWholeMaskDraws() {
    return std::exchange(gApproximateWholeMaskDraws, 0);
}

static bool gWholeMaskResampling = true;

void SetWholeMaskResampling(bool enabled) {
    gWholeMaskResampling = enabled;
}

const LargeMaskKeys::ScaleSource* LargeMaskKeys::useScaleSource(Recorder* recorder,
                                                                const skgpu::UniqueKey& shapeKey) {
    ScaleSource* source = fScaleSources.find(shapeKey);
    if (source) {
        source->fRecordingID = recorder->priv().nextRecordingID();
        this->markUsed(recorder, source->fKey,
                       SkToSizeT(source->fSize.width()) * SkToSizeT(source->fSize.height()));
    }
    return source;
}

SkIRect LargeMaskKeys::window(Recorder* recorder,
                              const skgpu::UniqueKey& shapeKey,
                              SkIRect need,
                              SkIRect bounds,
                              int margin,
                              int maxSize) {
    // a new window reaches as far as the shape's visible part travels in this many recordings
    static constexpr int kLookahead = 16;
    const uint32_t recordingID = recorder->priv().nextRecordingID();
    Windows* family = fWindows.find(shapeKey);
    if (!family) {
        family = fWindows.set(shapeKey, {});
    }
    if (recordingID != family->fLastRecordingID) {
        if (!family->fLastNeed.isEmpty() && family->fLastRecordingID + 1 == recordingID) {
            const SkIRect& last = family->fLastNeed;
            family->fMotion = {(need.fLeft + need.fRight - last.fLeft - last.fRight) / 2,
                               (need.fTop + need.fBottom - last.fTop - last.fBottom) / 2};
        } else {
            family->fMotion = {0, 0};
        }
        family->fLastNeed = need;
        family->fLastRecordingID = recordingID;
    }
    skia_private::STArray<4, Window>* windows = &family->fWindows;
    for (Window& window : *windows) {
        if (window.fRect.contains(need)) {
            window.fRecordingID = recordingID;
            return window.fRect;
        }
    }
    SkIRect rect = need.makeOutset(margin, margin);
    const int64_t aheadX = std::min<int64_t>(int64_t(std::abs(family->fMotion.x())) * kLookahead,
                                             std::max(0, maxSize - rect.width()));
    const int64_t aheadY = std::min<int64_t>(int64_t(std::abs(family->fMotion.y())) * kLookahead,
                                             std::max(0, maxSize - rect.height()));
    (family->fMotion.x() < 0 ? rect.fLeft : rect.fRight) +=
            SkToS32(family->fMotion.x() < 0 ? -aheadX : aheadX);
    (family->fMotion.y() < 0 ? rect.fTop : rect.fBottom) +=
            SkToS32(family->fMotion.y() < 0 ? -aheadY : aheadY);
    if (!rect.intersect(bounds)) {
        rect = need;
    }
    if (windows->size() < 4) {
        windows->push_back({rect, recordingID});
    } else {
        Window* oldest = std::min_element(windows->begin(), windows->end(),
                                          [](const Window& a, const Window& b) {
                                              return a.fRecordingID < b.fRecordingID;
                                          });
        *oldest = {rect, recordingID};
    }
    return rect;
}

void LargeMaskKeys::setScaleSource(Recorder* recorder,
                                   const skgpu::UniqueKey& shapeKey,
                                   ScaleSource source) {
    source.fRecordingID = recorder->priv().nextRecordingID();
    fScaleSources.set(shapeKey, std::move(source));
}

// a mask sampled under a 2x2 whose axis scales stay within this ratio of the one it was
// rasterized under softens or thins an antialiased edge by at most a quarter of a pixel
static constexpr float kMaxSourceScale = 1.25f;

// whether 'relative' (a draw's 2x2 times the inverse of its source's) keeps every axis within
// kMaxSourceScale: its singular values, from the sum of its squares and its determinant
static bool near_source_scale(const SkMatrix& relative) {
    const float a = relative.getScaleX(), b = relative.getSkewX();
    const float c = relative.getSkewY(), d = relative.getScaleY();
    const float squares = a * a + b * b + c * c + d * d;
    const float det = std::fabs(a * d - b * c);
    const float sum = std::sqrt(squares + 2.f * det);
    const float difference = std::sqrt(std::fmax(squares - 2.f * det, 0.f));
    const float largest = (sum + difference) * 0.5f;
    const float smallest = (sum - difference) * 0.5f;
    return largest <= kMaxSourceScale && smallest * kMaxSourceScale >= 1.f;
}

std::optional<WholeShapeMask> FindOrCreateWholeShapeMask(Recorder* recorder,
                                                         LargeMaskKeys* largeMaskKeys,
                                                         const Shape& shape,
                                                         const Transform& localToDevice,
                                                         const SkStrokeRec& strokeRec,
                                                         int padding,
                                                         bool inverse,
                                                         bool mayScale,
                                                         const SkIRect* deviceNeed) {
    static constexpr float kMaxWholeMaskSize = 4096;
    // fork: a shape too large to cache whole, or whose whole mask would be over four times the
    // window it needs, caches a window around its clipped bounds instead, this far past them
    static constexpr int kWindowMargin = 128;
    static constexpr float kMaxWholeShareOfWindow = 4.f;
    if (!strokeRec.isFillStyle() || localToDevice.type() > Transform::Type::kAffine) {
        return std::nullopt;
    }
    // the shape's own coverage, rasterized without the device translation: the mask depends on
    // the shape and the upper 2x2 alone, so it is the same however and whenever it was drawn
    Shape fill(shape);
    fill.setInverted(false);
    SkM44 linear = localToDevice.matrix();
    const skvx::float2 translation = {linear.rc(0, 3), linear.rc(1, 3)};
    linear.setRC(0, 3, 0.f);
    linear.setRC(1, 3, 0.f);
    const Transform linearToDevice(linear);
    // the outset covers the antialiasing the draw's bounds include
    Rect bounds = linearToDevice.mapRect(fill.bounds()).makeOutset(1.f).makeRoundOut();
    const skvx::float2 whole = floor(translation);
    if (bounds.isEmptyNegativeOrNaN() || any(abs(bounds.topLeft() + whole) > 1e8f)) {
        return std::nullopt;
    }
    // the draw's clipped bounds in the mask's linear space, with a texel for the fraction
    std::optional<Rect> need;
    if (deviceNeed) {
        need = Rect(*deviceNeed).makeOffset(-whole).makeOutset(1.f).makeIntersect(bounds);
        if (need->isEmptyNegativeOrNaN()) {
            return std::nullopt;
        }
    }
    const bool windowed =
            need && (any(bounds.size() > kMaxWholeMaskSize) ||
                     bounds.area() > kMaxWholeShareOfWindow *
                                             need->makeOutset(kWindowMargin)
                                                     .makeIntersect(bounds)
                                                     .area());
    if (any(bounds.size() > kMaxWholeMaskSize) && !windowed) {
        return std::nullopt;
    }

    // keyed by the path's data, never its generation id: a caller that rebuilds the same path
    // each frame still finds its mask
    static const skgpu::UniqueKey::Domain kDomain = skgpu::UniqueKey::GenerateDomain();
    static const skgpu::UniqueKey::Domain kSourceDomain = skgpu::UniqueKey::GenerateDomain();
    static constexpr int kHeaderSize = 6;
    const bool isPath = fill.isPath() && !fill.path().isEmpty();
    const int shapeKeySize = isPath ? 1 + (SkAlign4(fill.path().countVerbs()) >> 2) +
                                              2 * SkToInt(fill.path().points().size()) +
                                              SkToInt(fill.path().conicWeights().size())
                                    : fill.keySize();
    if (kHeaderSize + 2 + shapeKeySize > UINT16_MAX) {
        return std::nullopt;
    }
    const uint32_t flags = (inverse ? 1 : 0) | (isPath ? 2 : 0) |
                           (fill.isHwuiAtlasCoverage() ? 16 : 0) |
                           (isPath ? static_cast<uint32_t>(fill.path().getFillType()) << 2 : 0);
    auto writeShape = [&](uint32_t* data) {
        if (isPath) {
            SkSpan<const SkPathVerb> verbs = fill.path().verbs();
            SkSpan<const SkPoint> points = fill.path().points();
            SkSpan<const float> conics = fill.path().conicWeights();
            *data++ = SkToU32(verbs.size());
            const size_t verbWords = SkAlign4(verbs.size()) >> 2;
            data[verbWords - 1] = 0;
            memcpy(data, verbs.data(), verbs.size_bytes());
            data += verbWords;
            memcpy(data, points.data(), points.size_bytes());
            data += 2 * points.size();
            sk_careful_memcpy(data, conics.data(), conics.size_bytes());
        } else {
            fill.writeKey(data, /*includeInverted=*/false);
        }
    };
    const SkIRect shapeBounds = bounds.asSkIRect();
    if (windowed) {
        static const skgpu::UniqueKey::Domain kWindowDomain = skgpu::UniqueKey::GenerateDomain();
        // keyed without the 2x2, so a shape that scales keeps its motion and windows
        skgpu::UniqueKey windowKey;
        {
            skgpu::UniqueKey::Builder builder(&windowKey, kWindowDomain, 1 + shapeKeySize,
                                              "Whole Shape Mask Window");
            builder[0] = flags;
            writeShape(&builder[1]);
        }
        const SkIRect rect = largeMaskKeys->window(recorder, windowKey,
                                                   need->makeRoundOut().asSkIRect(),
                                                   bounds.asSkIRect(), kWindowMargin,
                                                   static_cast<int>(kMaxWholeMaskSize));
        if (rect.width() > kMaxWholeMaskSize || rect.height() > kMaxWholeMaskSize) {
            return std::nullopt;
        }
        bounds = Rect(rect);
    }
    const SkISize size = {static_cast<int>(bounds.size().x()), static_cast<int>(bounds.size().y())};
    const SkIVector offset = {static_cast<int>(bounds.left()), static_cast<int>(bounds.top())};
    skgpu::UniqueKey key;
    {
        skgpu::UniqueKey::Builder builder(&key, kDomain, kHeaderSize + 2 + shapeKeySize,
                                          "Whole Shape Mask");
        builder[0] = flags;
        builder[1] = SkFloat2Bits(linear.rc(0, 0));
        builder[2] = SkFloat2Bits(linear.rc(0, 1));
        builder[3] = SkFloat2Bits(linear.rc(1, 0));
        builder[4] = SkFloat2Bits(linear.rc(1, 1));
        builder[5] = size.width() | (size.height() << 16);
        builder[6] = static_cast<uint32_t>(offset.x());
        builder[7] = static_cast<uint32_t>(offset.y());
        writeShape(&builder[kHeaderSize + 2]);
    }
    // resampling is exact at a whole-pixel translation under a 2x2 without rotation or skew.
    // elsewhere the mask stands in only while the shape moves or first appears; drawn where the
    // previous recording drew it, the shape takes upstream's mask at its exact translation
    const bool exact = all(translation == whole) && linear.rc(0, 1) == 0.f &&
                       linear.rc(1, 0) == 0.f;
    const bool still = largeMaskKeys->notePlacement(
            recorder, key, {translation.x(), translation.y()});
    // a still shape keeps its cached whole mask, so its first moving frame rasterizes nothing
    auto proxy = largeMaskKeys->markUsed(
            recorder, key, SkToSizeT(size.width()) * SkToSizeT(size.height()));
    if (!exact && (still || !gWholeMaskResampling)) {
        return std::nullopt;
    }

    // fork: a shape that scales while it moves samples the whole mask it last rasterized, scaled
    // by the change in its 2x2, rather than rasterizing and uploading one per frame. iOS scales a
    // view's rendered contents the same way under a transform animation
    skgpu::UniqueKey shapeKey;
    const SkMatrix linear33 = SkMatrix::MakeAll(linear.rc(0, 0), linear.rc(0, 1), 0.f,
                                                linear.rc(1, 0), linear.rc(1, 1), 0.f,
                                                0.f, 0.f, 1.f);
    if (mayScale && !inverse) {
        skgpu::UniqueKey::Builder builder(&shapeKey, kSourceDomain, 1 + shapeKeySize,
                                          "Whole Shape Mask Source");
        builder[0] = flags;
        writeShape(&builder[1]);
    }
    if (shapeKey.isValid() && !exact) {
        const LargeMaskKeys::ScaleSource* source =
                largeMaskKeys->useScaleSource(recorder, shapeKey);
        SkMatrix sourceInverse;
        if (source && source->fKey != key && source->fLinear.invert(&sourceInverse)) {
            const SkMatrix relative = SkMatrix::Concat(linear33, sourceInverse);
            if (near_source_scale(relative)) {
                // texels to the source's linear device space, by the relative 2x2 into this
                // draw's, then to its translation
                SkM44 toDevice = SkM44::Translate(translation.x(), translation.y());
                toDevice.preConcat(SkM44(relative));
                toDevice.preTranslate(source->fOffset.x(), source->fOffset.y());
                // a window serves only a draw whose clipped bounds it covers wherever the
                // shape can cover them
                SkM44 toTexels;
                bool covered = !source->fWindowed;
                if (!covered && need && toDevice.invert(&toTexels)) {
                    const Rect shapeTexels =
                            Rect(source->fShapeBounds.makeOffset(-source->fOffset));
                    covered = Rect::WH(source->fSize.width(), source->fSize.height())
                                      .contains(Transform(toTexels)
                                                        .mapRect(need->makeOffset(whole))
                                                        .makeOutset(1.f)
                                                        .makeIntersect(shapeTexels));
                }
                if (covered) {
                    ++gApproximateWholeMaskDraws;
                    return WholeShapeMask{source->fProxy, {0, 0}, 0.f, toDevice, source->fSize};
                }
            }
        }
    }

    if (!proxy) {
        peach_measure::Scope measure(peach_measure::kRaster);
        measure.uniqueKey(key);
        auto [bm, helper] = RasterMaskHelper::Allocate(size, -offset, padding, inverse ? 0xFF : 0x00);
        if (inverse) {
            helper.drawClip(fill, linearToDevice, 0x00);
        } else {
            helper.drawShape(fill, linearToDevice, SkStrokeRec(SkStrokeRec::kFill_InitStyle));
        }
        bm.setImmutable();
        auto view = MakeBitmapProxyView(recorder, bm, nullptr, Mipmapped::kNo, Budgeted::kYes,
                                        key.tag());
        if (!view) {
            return std::nullopt;
        }
        proxy = view.refProxy();
        largeMaskKeys->hold(key, proxy);
    }
    if (shapeKey.isValid()) {
        largeMaskKeys->setScaleSource(recorder, shapeKey,
                                      {proxy, key, linear33, offset, size, shapeBounds, windowed});
    }
    if (!exact) {
        ++gApproximateWholeMaskDraws;
    }
    return WholeShapeMask{std::move(proxy),
                          {offset.x() + static_cast<int>(whole.x()),
                           offset.y() + static_cast<int>(whole.y())},
                          translation - whole};
}

void LargeMaskKeys::compact(Recorder* recorder) {
    // fork: a whole-shape mask is the same wherever and whenever its shape is drawn, so the most
    // recently drawn ones outlive the previous recording up to this many texels (ten full-screen
    // masks on a 3x phone). a shape drawn only on some recordings, such as a card whose layer
    // replays its raster between draws, then samples its mask instead of rasterizing and
    // uploading it again
    static constexpr size_t kRetainedTexels = 32u << 20;
    const uint32_t recordingID = recorder->priv().nextRecordingID();
    skia_private::STArray<8, skgpu::UniqueKey> stale;
    skia_private::STArray<8, std::pair<uint32_t, skgpu::UniqueKey>> retained;
    fLastUse.foreach([&stale, &retained, recordingID](const skgpu::UniqueKey& key,
                                                      const Use& use) {
        if (use.fRecordingID + 1 >= recordingID) {
            return;
        }
        if (use.fRetainedTexels) {
            retained.push_back({use.fRecordingID, key});
        } else {
            stale.push_back(key);
        }
    });
    std::sort(retained.begin(), retained.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    size_t texels = 0;
    for (const auto& [lastUse, key] : retained) {
        texels += fLastUse.find(key)->fRetainedTexels;
        if (texels > kRetainedTexels) {
            stale.push_back(key);
        }
    }
    ProxyCache* proxyCache = recorder->priv().proxyCache();
    for (const skgpu::UniqueKey& key : stale) {
        proxyCache->remove(key);
        fLastUse.remove(key);
    }
    stale.clear();
    fPlacements.foreach([&stale, recordingID](const skgpu::UniqueKey& key, const Placements& p) {
        if (p.fRecordingID + 1 < recordingID) {
            stale.push_back(key);
        }
    });
    for (const skgpu::UniqueKey& key : stale) {
        fPlacements.remove(key);
    }
    stale.clear();
    fScaleSources.foreach([&stale, recordingID](const skgpu::UniqueKey& key,
                                                const ScaleSource& source) {
        if (source.fRecordingID + 1 < recordingID) {
            stale.push_back(key);
        }
    });
    for (const skgpu::UniqueKey& key : stale) {
        fScaleSources.remove(key);
    }
    stale.clear();
    fWindows.foreach([&stale, recordingID](const skgpu::UniqueKey& key, Windows* family) {
        skia_private::STArray<4, Window>* windows = &family->fWindows;
        int kept = 0;
        for (const Window& window : *windows) {
            if (window.fRecordingID + 1 >= recordingID) {
                (*windows)[kept++] = window;
            }
        }
        windows->resize_back(kept);
        if (windows->empty()) {
            stale.push_back(key);
        }
    });
    for (const skgpu::UniqueKey& key : stale) {
        fWindows.remove(key);
    }
}

void LargeMaskKeys::freeGpuResources(Recorder* recorder) {
    ProxyCache* proxyCache = recorder->priv().proxyCache();
    fLastUse.foreach([proxyCache](const skgpu::UniqueKey& key, const Use&) {
        proxyCache->remove(key);
    });
    fScaleSources.foreach([proxyCache](const skgpu::UniqueKey&, const ScaleSource& source) {
        proxyCache->remove(source.fKey);
    });
    fLastUse.reset();
    fPlacements.reset();
    fScaleSources.reset();
    fWindows.reset();
}

}  // namespace skgpu::graphite

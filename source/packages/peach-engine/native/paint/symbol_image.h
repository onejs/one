#ifndef PEACH_PAINT_SYMBOL_IMAGE_H_
#define PEACH_PAINT_SYMBOL_IMAGE_H_

#include "../pointer_lane.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPath.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkString.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTileMode.h"
#include "include/effects/SkRuntimeEffect.h"

#include "surface_snapshot.h"

#include <cstdint>
#include <array>
#include <utility>
#include <vector>

namespace peach_symbol {

// a destination pixel p has its centre at id + .5. wgsl's textureLoad at
// id * 4 + tap therefore samples the high image at floor(p) * 4 + tap + .5.
constexpr const char* kCoverage = R"(
uniform shader coverage;
uniform shader prior;
uniform float opacity;
uniform float erase;
half4 main(float2 p) {
    float2 origin = floor(p) * 4.0;
    float c = 0.0;
    for (int y = 0; y < 4; ++y) {
        for (int x = 0; x < 4; ++x) {
            c += float(coverage.eval(origin + float2(float(x) + .5, float(y) + .5)).a);
        }
    }
    c /= 16.0;
    float old = float(prior.eval(p).a);
    float a = opacity * c + old * (1.0 - opacity * c);
    if (erase != 0.0) a = opacity * c + old * (1.0 - c);
    return half4(a, a, a, a);
}
)";

inline sk_sp<SkRuntimeEffect> effect() {
    static const auto compiled = SkRuntimeEffect::MakeForShader(SkString(kCoverage));
    return compiled.effect;
}

inline std::vector<double> input;

struct ImageLayer {
    SkPath path;
    double opacity;
    double erase;
};

struct ImageEntry {
    std::array<const void*, 4> contexts;
    std::array<SkImageInfo, 4> infos;
    int width;
    int height;
    SkVector glyphScale;
    double referenceHeight;
    int left;
    int top;
    std::vector<ImageLayer> layers;
    sk_sp<SkImage> image;
};

// each render owns its immutable results, including nested renders. shallow
// path copies preserve geometry across node retirement and pointer reuse.
inline std::vector<std::vector<ImageEntry>> imageBatches;
inline void beginImageBatch() { imageBatches.emplace_back(); }
inline void endImageBatch() { imageBatches.pop_back(); }

inline const void* imageContext(SkSurface* surface) {
#ifdef SK_GRAPHITE
    if (surface->recorder()) return surface->recorder();
#endif
    return surface->recordingContext();
}

inline void paintCoverage(SkCanvas& canvas, const SkPath& path, const SkPaint& shape,
                          int height, SkVector glyphScale, double referenceHeight,
                          int left, int top) {
    canvas.clear(SK_ColorTRANSPARENT);
    canvas.save();
    canvas.scale(4, 4);
    canvas.translate(0, height);
    canvas.scale(1, -1);
    canvas.translate(left, top);
    canvas.scale(glyphScale.x(), -glyphScale.y());
    canvas.translate(0, -referenceHeight);
    canvas.drawPath(path, shape);
    canvas.restore();
}

// paths, opacity and eraser flags are supplied once by the geometry owner.
// surfaces are borrowed from its parent-bound sibling pool. temporary images
// borrow those backings; snapshots would copy a graphite texture per layer.
inline sk_sp<SkImage> draw(SkSurface* scratch, SkSurface* transport,
                           SkSurface* first, SkSurface* second, int count,
                           int width, int height, SkVector glyphScale,
                           double referenceHeight, int left, int top) {
    if (!scratch || !transport || !first || !second || count < 1 ||
        input.size() < static_cast<size_t>(count) * 3 || !effect()) return nullptr;
    for (int layer = 0; layer < count; ++layer)
        if (!input[layer * 3]) return nullptr;
    const std::array<const void*, 4> contexts = {
            imageContext(scratch), imageContext(transport), imageContext(first), imageContext(second)};
    const std::array<SkImageInfo, 4> infos = {
            scratch->imageInfo(), transport->imageInfo(), first->imageInfo(), second->imageInfo()};
    if (!imageBatches.empty()) {
        for (const auto& entry : imageBatches.back()) {
            if (entry.contexts != contexts || entry.infos != infos ||
                entry.width != width || entry.height != height ||
                entry.glyphScale != glyphScale || entry.referenceHeight != referenceHeight ||
                entry.left != left || entry.top != top || entry.layers.size() != count) continue;
            bool matches = true;
            for (int layer = 0; layer < count; ++layer) {
                const auto* path = peach::lanePointer<const SkPath>(input[layer * 3]);
                const auto& cached = entry.layers[layer];
                if (cached.path != *path || cached.opacity != input[layer * 3 + 1] ||
                    cached.erase != input[layer * 3 + 2]) {
                    matches = false;
                    break;
                }
            }
            if (matches) return entry.image;
        }
    }
    SkPaint shape;
    shape.setAntiAlias(true);
    shape.setStyle(SkPaint::kFill_Style);
    shape.setColor(SK_ColorWHITE);
    SkPaint copy;
    copy.setBlendMode(SkBlendMode::kSrc);
    first->getCanvas()->clear(SK_ColorTRANSPARENT);
    SkSurface* prior = first;
    SkSurface* destination = second;
    for (int layer = 0; layer < count; ++layer) {
        const auto* path = peach::lanePointer<const SkPath>(input[layer * 3]);
        if (!path) return nullptr;
        paintCoverage(*scratch->getCanvas(), *path, shape, height, glyphScale, referenceHeight, left, top);
        {
            auto image = scratch->makeTemporaryImage();
            if (!image) return nullptr;
            transport->getCanvas()->drawImage(image, 0, 0, SkSamplingOptions(), &copy);
        }
        {
            auto high = transport->makeTemporaryImage();
            auto old = prior->makeTemporaryImage();
            if (!high || !old) return nullptr;
            SkRuntimeEffect::ChildPtr children[] = {
                    high->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                     SkSamplingOptions(SkFilterMode::kNearest)),
                    old->makeShader(SkTileMode::kClamp, SkTileMode::kClamp,
                                    SkSamplingOptions(SkFilterMode::kNearest))};
            const float uniforms[] = {static_cast<float>(input[layer * 3 + 1]),
                                       static_cast<float>(input[layer * 3 + 2])};
            auto shader = effect()->makeShader(SkData::MakeWithCopy(uniforms, sizeof(uniforms)),
                                                children);
            if (!shader) return nullptr;
            SkPaint compose;
            compose.setBlendMode(SkBlendMode::kSrc);
            compose.setShader(std::move(shader));
            destination->getCanvas()->drawRect(SkRect::MakeWH(width, height), compose);
        }
        std::swap(prior, destination);
    }
    // only the final device-resolution cache entry takes an immutable copy of the active subrect.
    auto image = peach_surface_snapshot::snapshot(prior, SkIRect::MakeWH(width, height));
    if (image && !imageBatches.empty()) {
        ImageEntry entry{contexts, infos, width, height, glyphScale, referenceHeight, left, top, {}, image};
        entry.layers.reserve(count);
        for (int layer = 0; layer < count; ++layer) {
            const auto* path = peach::lanePointer<const SkPath>(input[layer * 3]);
            entry.layers.push_back({*path, input[layer * 3 + 1], input[layer * 3 + 2]});
        }
        auto& batch = imageBatches.back();
        // bounded lookup and retention even for a render with many unique icons.
        if (batch.size() == 16) batch.erase(batch.begin());
        batch.push_back(std::move(entry));
    }
    return image;
}

} // namespace peach_symbol

#endif

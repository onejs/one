/*
 * Copyright 2026 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#include "src/gpu/graphite/LayerAtlas.h"

#include "include/gpu/graphite/Recorder.h"
#include "include/gpu/graphite/TextureInfo.h"
#include "include/private/SkAlign.h"
#include "src/core/SkIPoint16.h"
#include "src/gpu/graphite/Caps.h"
#include "src/gpu/graphite/RecorderPriv.h"
#include "src/gpu/graphite/TextureProxy.h"

#include <algorithm>

namespace skgpu::graphite {

namespace {

// Page sizes, smallest first. The width stays at least as wide as the widest eligible layer seen.
// The largest page holds as much as a busy Recording batches usefully; a larger one costs memory and
// saves no passes, and layers beyond it fall back to textures of their own.
constexpr SkISize kPageSizes[] = {{512, 512}, {1024, 512}, {1024, 1024}, {2048, 1024}};
// Layers above this many pixels gain little from sharing a pass and would crowd the page.
constexpr int64_t kMaxLayerArea = 512 * 512;
constexpr int kMaxLayerHeight = 512;
// Fraction of the page a Recording's demand may use before the next page grows.
constexpr float kDemandHeadroom = 1.25f;
// Per-Recording decay of the demand high water mark, so a burst does not pin a large page.
constexpr float kDemandDecay = 0.98f;
// Region origins are multiples of this, so shading that reads the attachment position (the dither
// table is 8x8) lines up with the layer's own pixel grid exactly as in a texture of its own.
constexpr int kRegionAlignment = 8;

SkISize page_size_for(float demand, int widest) {
    for (SkISize size : kPageSizes) {
        if (size.width() >= widest && size.area() >= demand * kDemandHeadroom) {
            return size;
        }
    }
    return kPageSizes[std::size(kPageSizes) - 1];
}

}  // anonymous namespace

LayerAtlasPage::LayerAtlasPage(sk_sp<TextureProxy> proxy) : fProxy(std::move(proxy)) {}

LayerAtlasPage::~LayerAtlasPage() = default;

LayerAtlas::LayerAtlas() = default;

LayerAtlas::~LayerAtlas() = default;

std::optional<LayerAtlasRegion> LayerAtlas::allocate(Recorder* recorder,
                                                     SkColorType colorType,
                                                     int depth,
                                                     SkISize dimensions) {
    if (dimensions.isEmpty() || dimensions.area() > kMaxLayerArea ||
        dimensions.height() > kMaxLayerHeight ||
        dimensions.width() > kPageSizes[std::size(kPageSizes) - 1].width()) {
        return std::nullopt;
    }
    Sizing* sizing = nullptr;
    for (Sizing& candidate : fSizings) {
        if (candidate.fColorType == colorType && candidate.fDepth == depth) {
            sizing = &candidate;
            break;
        }
    }
    if (!sizing) {
        sizing = &fSizings.push_back(Sizing{colorType, depth, kPageSizes[0]});
    }
    sizing->fDemand += dimensions.area();
    if (dimensions.width() > sizing->fPageSize.width()) {
        // Grow for the next Recording; this one keeps the page it already made.
        sizing->fPageSize = page_size_for(sizing->fDemandHighWater, dimensions.width());
        return std::nullopt;
    }

    Page* page = nullptr;
    for (Page& candidate : fPages) {
        if (candidate.fColorType == colorType && candidate.fDepth == depth) {
            page = &candidate;
            break;
        }
    }
    if (!page) {
        const SkISize pageSize = sizing->fPageSize;
        const Caps* caps = recorder->priv().caps();
        TextureInfo textureInfo = caps->getDefaultSampledTextureInfo(
                colorType, Mipmapped::kNo, recorder->priv().isProtected(), Renderable::kYes);
        sk_sp<TextureProxy> proxy = TextureProxy::Make(caps,
                                                       recorder->priv().resourceProvider(),
                                                       pageSize,
                                                       textureInfo,
                                                       "LayerAtlas_ChildDevice",
                                                       Budgeted::kYes);
        // Instantiated now so the page is not a scratch texture: scratch textures go back to the
        // pool once their pending reads are consumed, while later regions still draw into it.
        if (!proxy ||
            !TextureProxy::InstantiateIfNotLazy(recorder->priv().resourceProvider(), proxy.get())) {
            return std::nullopt;
        }
        page = &fPages.push_back(Page{colorType,
                                      depth,
                                      sk_make_sp<LayerAtlasPage>(std::move(proxy)),
                                      std::make_unique<RectanizerSkyline>(pageSize.width(),
                                                                          pageSize.height())});
    }

    // Packing sizes rounded to the alignment keeps every skyline position aligned.
    SkIPoint16 location;
    if (!page->fRectanizer->addRect(SkAlignTo(dimensions.width(), kRegionAlignment),
                                    SkAlignTo(dimensions.height(), kRegionAlignment),
                                    &location)) {
        return std::nullopt;
    }
    return LayerAtlasRegion{page->fPage, {location.x(), location.y()}, fNextRegionID++};
}

void LayerAtlas::reset() {
    for (Sizing& sizing : fSizings) {
        sizing.fDemandHighWater =
                std::max(static_cast<float>(sizing.fDemand), sizing.fDemandHighWater * kDemandDecay);
        sizing.fPageSize = page_size_for(sizing.fDemandHighWater, sizing.fPageSize.width());
        sizing.fDemand = 0;
    }
    fPages.clear();
}

}  // namespace skgpu::graphite

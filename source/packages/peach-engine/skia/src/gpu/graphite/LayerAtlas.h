/*
 * Copyright 2026 Google LLC
 *
 * Use of this source code is governed by a BSD-style license that can be
 * found in the LICENSE file.
 */

#ifndef skgpu_graphite_LayerAtlas_DEFINED
#define skgpu_graphite_LayerAtlas_DEFINED

#include "include/core/SkImageInfo.h"
#include "include/core/SkPoint.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSize.h"
#include "include/private/SkTArray.h"
#include "src/gpu/RectanizerSkyline.h"

#include <cstdint>
#include <memory>
#include <optional>

namespace skgpu::graphite {

class Recorder;
class TextureProxy;

// One shared render target that small layer devices of one Recording draw into, each in its own
// region. Every region pass after the first loads, so the first one to execute clears the page.
class LayerAtlasPage final : public SkRefCnt {
public:
    explicit LayerAtlasPage(sk_sp<TextureProxy> proxy);
    ~LayerAtlasPage() override;

    const sk_sp<TextureProxy>& proxy() const { return fProxy; }

    // Returns true for the first region pass executed on this page, which must clear it.
    bool takeClear() {
        bool clear = !fCleared;
        fCleared = true;
        return clear;
    }

private:
    sk_sp<TextureProxy> fProxy;
    bool fCleared = false;
};

struct LayerAtlasRegion {
    sk_sp<LayerAtlasPage> fPage;
    SkIPoint fOrigin;
    // unique per allocation, so a command buffer can tell two passes into one region apart
    uint32_t fID;
};

// Packs saveLayer devices that are small enough into pages shared for the current Recording, so
// their passes target one texture and the backend can encode them in a single render pass.
// A layer's image is sampled while its parent draws, so the parent's region and the child's region
// must never share a page: pages are keyed by layer depth as well as color type.
class LayerAtlas {
public:
    LayerAtlas();
    ~LayerAtlas();

    std::optional<LayerAtlasRegion> allocate(Recorder*,
                                             SkColorType,
                                             int depth,
                                             SkISize dimensions);

    // Called once a Recording is snapped; the next Recording starts with new pages, each sized by
    // the demand its color type and depth have seen so far.
    void reset();

private:
    // How large the page for one color type and depth should be, carried across Recordings.
    struct Sizing {
        SkColorType fColorType;
        int fDepth;
        SkISize fPageSize;
        int64_t fDemand = 0;        // pixels requested during the current Recording
        float fDemandHighWater = 0;  // decaying maximum of fDemand across Recordings
    };
    struct Page {
        SkColorType fColorType;
        int fDepth;
        sk_sp<LayerAtlasPage> fPage;
        std::unique_ptr<RectanizerSkyline> fRectanizer;
    };

    skia_private::STArray<2, Sizing> fSizings;
    skia_private::STArray<2, Page> fPages;
    uint32_t fNextRegionID = 1;
};

}  // namespace skgpu::graphite

#endif  // skgpu_graphite_LayerAtlas_DEFINED

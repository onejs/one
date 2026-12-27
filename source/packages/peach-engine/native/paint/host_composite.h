#ifndef PEACH_PAINT_HOST_COMPOSITE_H_
#define PEACH_PAINT_HOST_COMPOSITE_H_

// a layer host's composite when the walk's layer misses: the raster and
// texture tiers over the chunks javascript recorded, their promotion, blits
// and residency, and the layer the walk replays afterwards.
//
// javascript records a host's children into chunks (pictures, nested hosts
// and live subtrees) and publishes them here with the admission facts it
// decided at record time. each composite it then hands over the facts only
// it can read (the record decision, the style gates, the composite's linear
// change and the damage clip) and this draws the host's children: one blit
// of the host's texture, or each picture as its raster or itself, and each
// nested or live chunk through javascript, which visits it in the walk.
//
// the texture tier can flatten direct child hosts into the host's texture.
// javascript inspects that closure (its snapshots read node objects) and
// keeps the snapshots; this decides from its comparisons and directs which
// snapshot becomes the candidate or the baked one. the bake draws each child
// host through javascript onto the texture surface.
//
// one ledger holds every raster and texture byte against the budget
// javascript publishes. a release, a record, an invalidation or a dispose
// frees the images it holds.

#include "../composite/layer_hosts.h"
#include "../pointer_lane.h"
#include "../image/image_cache.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageInfo.h"
#include "include/core/SkMatrix.h"
#include "include/core/SkPicture.h"
#include "include/core/SkRefCnt.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkSurface.h"

#include "../core/host_import.h"
#include "../core/host_now.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <memory>
#include <unordered_map>
#include <utility>
#include <vector>

#include "damage.h"
#include "layer_tree.h"
#include "backdrop_cache.h"

extern "C" void peach_scene_node_flag(int slot, int flag, int on);

// a flatten fact for the profile: see kFlattenCountReject and
// kFlattenClosureChunks below
#ifndef PEACH_GUEST
extern "C" void peach_rp_flatten_reject(int reasons);
extern "C" void peach_rp_flatten_closure_chunks(int count);
#endif

namespace peach_host {

// keep in sync with HOST_* in src/engine/host-composite.ts
// recorded chunks: a picture, a layer host's slot or a live child's slot, and
// a picture's admission flags
constexpr int kPicture = 1;
constexpr int kLayer = 2;
constexpr int kLive = 3;
constexpr int kRasterCacheable = 1;
constexpr int kTextureCacheable = 2;

// composite inputs
constexpr int kInX = 0;
constexpr int kInY = 1;
constexpr int kInW = 2;
constexpr int kInH = 3;
constexpr int kInDpr = 4;
constexpr int kInFrameMs = 5;
constexpr int kInFlags = 6;
constexpr int kInSlot = 7;
constexpr int kInDamage = 8;  // left, top, right, bottom
// the closure inspection's frame: its children's origin, the paint stamp, font
// generation and swiftui opacity it records under, the layout version and the
// composite's raster density
constexpr int kInChildX = 12;
constexpr int kInChildY = 13;
constexpr int kInStamp = 14;
constexpr int kInFont = 15;
constexpr int kInSwiftUIOpacity = 16;
constexpr int kInLayoutVersion = 17;
constexpr int kInDensity = 18;
constexpr int kInCount = 19;

// a composite's state lanes, written by javascript before a compare or a
// capture: the device matrix, opacity, scroll offset and painted bounds; the
// read and compare answer in the previous lanes
constexpr int kStateMatrix = 0;  // nine row-major entries
constexpr int kStateOpacity = 9;
constexpr int kStateScrollX = 10;
constexpr int kStateScrollY = 11;
constexpr int kStateBounds = 12;  // has, left, top, right, bottom
constexpr int kStatePrevious = 17;  // composited, scroll x, scroll y
constexpr int kStatePreviousBounds = 20;  // has, left, top, right, bottom
constexpr int kStateCount = 25;

// a compare's answer
constexpr int kCompositeMatches = 1;
constexpr int kCompositeLinearChanged = 2;
constexpr int kCompositeScrollMatches = 4;

// composite flags
constexpr int kRebuild = 1;
constexpr int kLinearChanged = 2;
constexpr int kAnimated = 4;
constexpr int kTransform = 8;
constexpr int kPresentation = 16;
constexpr int kTranslucent = 32;
constexpr int kRepaintBoundary = 64;
constexpr int kFlatBake = 128;
constexpr int kFlatAncestor = 256;
constexpr int kClip = 512;
constexpr int kNoBlit = 1024;
constexpr int kMotionEnded = 2048;
constexpr int kReplay = 4096;
constexpr int kDamage = 8192;
constexpr int kProfile = 16384;
constexpr int kDebug = 32768;
constexpr int kRealize = 65536;

// composite results
constexpr int kPublished = 1;
constexpr int kContinue = 2;

// the profile's flatten operations: count a reject reason, and note a
// closure's chunk count
constexpr int kFlattenCountReject = 9;
constexpr int kFlattenClosureChunks = 10;
// why a closure cannot flatten, FLATTEN_REJECT_* in canvaskit-render-profile.ts
constexpr int kFlattenRejectLive = 1;
constexpr int kFlattenRejectDepth = 2;
constexpr int kFlattenRejectParams = 4;
constexpr int kFlattenRejectContent = 8;
constexpr int kFlattenRejectEconomics = 16;
constexpr int kFlattenRejectBudget = 32;
// the work a picture chunk, or a flatten closure, earns the raster and texture
// tiers with. byte size alone under-values path-heavy pictures: 80 stroked
// ovals fit in 8KB yet replay as 80 draws, so drawing this many nodes costs
// more per replay than one texture blit
constexpr double kMinPictureBytes = 64 * 1024;
constexpr double kMinDrawnNodes = 64;

// events, and their reasons
constexpr int kEventPromotion = 0;
constexpr int kEventRelease = 1;
constexpr int kEventReject = 2;
constexpr int kEventWarming = 3;
constexpr int kEventBlit = 4;
constexpr int kEventFailure = 5;
constexpr int kEventPictureReplay = 6;
constexpr int kReasonNone = 0;
constexpr int kReasonNotRequested = 1;
constexpr int kReasonRebuild = 2;
constexpr int kReasonChunks = 3;
constexpr int kReasonWork = 4;
constexpr int kReasonBounds = 5;
constexpr int kReasonDimensions = 6;
constexpr int kReasonPixels = 7;
constexpr int kReasonBudget = 8;
constexpr int kReasonPromotion = 9;
constexpr int kReasonBlit = 10;
constexpr int kReasonLinear = 11;
constexpr int kReasonAnimated = 12;
constexpr int kReasonTransform = 13;
constexpr int kReasonOpacity = 14;
constexpr int kReasonCacheableOrBounds = 15;
constexpr int kReasonWarmingOrFailure = 16;
constexpr int kReasonPhasePrewarm = 17;
constexpr int kReasonPhasePaint = 18;

// elapsed time is recorded only while profiling.
#define PEACH_HOST_COUNTERS(X) \
  X(kRasterRejectRebuild, "rasterRejectRebuild") \
  X(kRasterRejectLinear, "rasterRejectLinear") \
  X(kRasterRejectAnimated, "rasterRejectAnimated") \
  X(kRasterRejectTransform, "rasterRejectTransform") \
  X(kRasterRejectOpacity, "rasterRejectOpacity") \
  X(kRasterRejectAlsoBlocked, "rasterRejectAlsoBlocked") \
  X(kRasterRejectCacheable, "rasterRejectCacheable") \
  X(kRasterRejectBounds, "rasterRejectBounds") \
  X(kRasterRejectPixels, "rasterRejectPixels") \
  X(kRasterRejectBudget, "rasterRejectBudget") \
  X(kRasterWarming, "rasterWarming") \
  X(kRasterPromotions, "rasterPromotions") \
  X(kRasterBlits, "rasterBlits") \
  X(kPictureDamageSkips, "boundaryPictureDamageSkips") \
  X(kTextureRejectRebuild, "textureLayerRejectRebuild") \
  X(kTextureRejectChunks, "textureLayerRejectChunks") \
  X(kTextureRejectWork, "textureLayerRejectWork") \
  X(kTextureRejectBounds, "textureLayerRejectBounds") \
  X(kTextureRejectPixels, "textureLayerRejectPixels") \
  X(kTextureRejectBudget, "textureLayerRejectBudget") \
  X(kTextureWarming, "textureLayerWarming") \
  X(kTextureDeferred, "textureLayerDeferred") \
  X(kTexturePromotions, "textureLayerPromotions") \
  X(kTexturePromotionFailures, "textureLayerPromotionFailures") \
  X(kTextureBlits, "textureLayerBlits") \
  X(kFlattenPromotions, "textureLayerFlattenPromotions") \
  X(kFlattenBlits, "textureLayerFlattenBlits") \
  X(kFlattenReleaseParam, "textureLayerFlattenReleaseParamChange") \
  X(kFlattenReleaseContent, "textureLayerFlattenReleaseContentChange") \
  X(kRasterPromotionMs, "rasterPromotionMs") \
  X(kRasterBlitMs, "rasterBlitMs") \
  X(kTexturePromotionMs, "textureLayerPromotionMs") \
  X(kTextureBlitMs, "textureLayerBlitMs") \
  X(kFlattenValidationMs, "textureLayerFlattenValidationMs") \
  X(kRealizeChunkReplays, "realizeChunkReplays") \
  X(kRealizePromotions, "realizePromotions") \
  X(kRealizeRasterBlits, "realizeRasterBlits")

enum Counter {
#define X(counter, name) counter,
  PEACH_HOST_COUNTERS(X)
#undef X
  kCounterCount,
};

inline constexpr const char* kCounterNames[] = {
#define X(counter, name) name,
  PEACH_HOST_COUNTERS(X)
#undef X
};
#undef PEACH_HOST_COUNTERS

// the raster and texture tiers' limits
struct Params {
    // identical replays before a chunk earns a raster or texture
    int stableReplays = 3;
    // a points-area budget, so device scale cannot disable the tier the way a
    // raw pixel cap rejected every tall row at 3x. a full phone screen fits,
    // and it bounds one frame's texture promotions
    double maxAreaPt = 512 * 1024;
    // every raster and texture together; a long window of promoted rows at 3x
    // would otherwise pin hundreds of MB
    double maxTotalBytes = 128.0 * 1024 * 1024;
    // past this many pixels a side the surface allocation is the risk
    double maxSidePx = 8192;
    // an unchanged continuation paint between wheel events is not gesture rest
    double densitySettleMs = 120;
};

struct Ledger {
    double images = 0;
    double bytes = 0;
    double flattenBytes = 0;
    // picture chunks every host holds
    double pictures = 0;
};

struct Rect {
    double left, top, right, bottom;
};

// snapOutsetDamageToDevicePixels: device-aligned with a one pixel gutter
struct DeviceRect {
    Rect rect;
    double pixelWidth, pixelHeight;
};

inline DeviceRect snapOutset(const Rect& r, double density) {
    const double left = std::floor(r.left * density) - 1;
    const double top = std::floor(r.top * density) - 1;
    const double right = std::ceil(r.right * density) + 1;
    const double bottom = std::ceil(r.bottom * density) + 1;
    return {{left / density, top / density, right / density, bottom / density}, right - left,
            bottom - top};
}

// unionDamage over finite picture bounds: an empty rect adds nothing, and an
// empty union takes the rect
inline void unionRect(bool& has, Rect& into, const Rect& r) {
    if (r.right <= r.left || r.bottom <= r.top) return;
    if (!has || into.right <= into.left || into.bottom <= into.top) {
        into = r;
        has = true;
        return;
    }
    if (r.left < into.left) into.left = r.left;
    if (r.top < into.top) into.top = r.top;
    if (r.right > into.right) into.right = r.right;
    if (r.bottom > into.bottom) into.bottom = r.bottom;
}

struct Chunk {
    int kind = 0;
    int slot = -1;
    sk_sp<SkPicture> picture;
    sk_sp<SkDrawable> program;
    bool hasBounds = false;
    Rect bounds = {0, 0, 0, 0};
    int flags = 0;
    // a picture's approximate bytes and the nodes it draws
    double bytes = 0;
    double drawn = 0;
    sk_sp<SkImage> raster;
    peach_backdrop::Key rasterKey;
    SkIRect rasterPixels;
    double rasterBytes = 0;
    double rasterWidth = 0;
    double rasterHeight = 0;
    double rasterDensity = 0;
    int stableReplays = 0;
};

// a flatten closure as inspectClosure found it: the raster density and pixel
// size, then the closure's values, whose first `content` values identify the
// recorded pixels and the rest every live composite input
struct FlatSnapshot {
    bool has = false;
    size_t content = 0;
    double density[3] = {0, 0, 0};
    std::vector<double> values;
};

// each comparison is javascript's strict equality of the staged values: a NaN
// never matches, and 0 matches -0
inline bool sameClosure(const FlatSnapshot& a, const FlatSnapshot& b) {
    return a.has && b.has && a.values == b.values;
}

inline bool sameContent(const FlatSnapshot& a, const FlatSnapshot& b) {
    return a.has && b.has && a.content == b.content &&
           std::equal(a.values.begin(), a.values.begin() + a.content, b.values.begin());
}

inline bool sameDensity(const FlatSnapshot& a, const FlatSnapshot& b) {
    return a.has && b.has && std::equal(a.density, a.density + 3, b.density);
}

struct StaticSvgSignature {
    uint64_t svg;
    std::array<double, 9> inputs;
    bool operator==(const StaticSvgSignature&) const = default;
};

struct Host {
    int id = 0;
    // the scene slot it last composited for, -1 before
    int slot = -1;
    std::vector<Chunk> chunks;
    // a picture holds portal or blend content that depends on state outside
    // a flattening surface
    bool external = false;
    sk_sp<SkImage> texture;
    peach_backdrop::Key textureKey;
    SkIRect texturePixels;
    Rect textureBounds = {0, 0, 0, 0};
    double textureBytes = 0;
    double textureWidth = 0;
    double textureHeight = 0;
    double textureDensity = 0;
    int textureStableReplays = 0;
    // the device placement it last composited at, and when it last moved by a
    // new linear part or a translation anywhere above it
    bool placed = false;
    SkMatrix placedMatrix;
    SkMatrix placedToGlobal;
    double placedX = 0;
    double placedY = 0;
    double lastMotionMs = -INFINITY;
    // the last composite: its device matrix, opacity and scroll offset, and
    // the bounds it painted in surface points
    bool composited = false;
    double compositeMatrix[9] = {};
    double compositeOpacity = 0;
    double compositeScrollX = 0;
    double compositeScrollY = 0;
    bool painted = false;
    Rect paintedBounds = {0, 0, 0, 0};
    // whether the host warms toward a flattened texture or holds one
    bool flatCandidate = false;
    bool flatBaked = false;
    // the closure warming toward a bake, and the one the texture depicts,
    // which must match before every blit. a texture release clears both
    FlatSnapshot candidateSnapshot;
    FlatSnapshot bakedSnapshot;
    // a composite is running: its javascript callbacks draw children, and a
    // release, record or dispose of this host under them would free the
    // chunks the composite is iterating
    bool compositing = false;
    // a release that arrived while it composites, done when it returns
    bool releasePending = false;
    bool disposePending = false;
    int releaseReason = 0;
    int invalidationCause = 0;
    double invalidations = 0;
    double replays = 0;
    // its children are recording into its chunks
    bool recording = false;
    // the walk records it for a node with no javascript boundary, so no
    // flatten closure can be inspected
    bool native = false;
    // the facts javascript recorded the chunks under (its paint stamp, font
    // generation, scale and scroll origin), so a composite under the same facts
    // draws them without a record. a release clears `current` only
    bool current = false;
    double recordStamp = NAN;
    double recordFont = NAN;
    double recordDpr = NAN;
    double recordSwiftUIOpacity = NAN;
    double originX = NAN;
    double originY = NAN;
    std::unique_ptr<StaticSvgSignature> staticSvg;
    peach_composite::LayerHostKey layerHost;
    uint64_t layerHostRevision = 0;
    bool layerHostChecked = false;
    // how many times its chunks were stamped as recorded
    double records = 0;
    // the style gates of its last composite, which the walk's own composite
    // reuses: kAnimated, kTransform, kPresentation and kRepaintBoundary
    int styleFlags = 0;

    void withdrawLayerHost() {
        if (layerHostRevision) {
            peach_composite::withdrawLayerHost(layerHost, layerHostRevision);
            layerHost = {};
            layerHostRevision = 0;
        }
        layerHostChecked = false;
    }
};

// the closure a flattened texture of `host` would depict, under the composite
// `input`: its reject reasons and bounds go to `out`, and `closureChunks`
// counts the chunks it spans (walk.cpp)
FlatSnapshot inspectClosure(const Host& host, const double* input, double out[5],
                            double& closureChunks);

class HostTable {
public:
    Params params;
    Ledger ledger;
    double input[kInCount] = {};
    double state[kStateCount] = {};
    double totals[kCounterCount] = {};
    double realized[kCounterCount - kRealizeChunkReplays] = {};

    Host* create(int slot) {
        for (;;) {
            lastId_ = lastId_ == INT32_MAX ? 1 : lastId_ + 1;
            auto [entry, inserted] = hosts_.try_emplace(lastId_);
            if (!inserted) continue;
            auto& host = entry->second;
            host.id = lastId_;
            host.slot = slot;
            return &host;
        }
    }

    void dispose(int id) {
        if (Host* host = find(id)) {
            if (host->compositing || host->recording) {
                host->withdrawLayerHost();
                host->disposePending = true;
                return;
            }
            release(*host);
            hosts_.erase(id);
        }
    }

    Host* find(int id) {
        if (id <= 0) return nullptr;
        const auto found = hosts_.find(id);
        return found == hosts_.end() ? nullptr : &found->second;
    }

    // the last composite into the previous lanes: whether there was one, its
    // scroll offset and the bounds it painted
    void readComposite(const Host& host) {
        state[kStatePrevious] = host.composited ? 1 : 0;
        state[kStatePrevious + 1] = host.compositeScrollX;
        state[kStatePrevious + 2] = host.compositeScrollY;
        state[kStatePreviousBounds] = host.painted ? 1 : 0;
        state[kStatePreviousBounds + 1] = host.paintedBounds.left;
        state[kStatePreviousBounds + 2] = host.paintedBounds.top;
        state[kStatePreviousBounds + 3] = host.paintedBounds.right;
        state[kStatePreviousBounds + 4] = host.paintedBounds.bottom;
    }

    // the state lanes against the last composite: whether matrix, opacity,
    // scroll and painted bounds all match, whether the linear part (and
    // perspective row) changed, and whether the scroll matches
    int compareComposite(const Host& host) {
        readComposite(host);
        if (!host.composited) return 0;
        const double* m = state + kStateMatrix;
        const double* p = host.compositeMatrix;
        int result = 0;
        const auto linearDiffers = [](double a, double b) { return !(std::abs(a - b) <= 1e-5); };
        const bool linearChanged = linearDiffers(p[0], m[0]) || linearDiffers(p[1], m[1]) ||
                                   linearDiffers(p[3], m[3]) || linearDiffers(p[4], m[4]) ||
                                   linearDiffers(p[6], m[6]) || linearDiffers(p[7], m[7]) ||
                                   linearDiffers(p[8], m[8]);
        if (linearChanged) result |= kCompositeLinearChanged;
        const bool scrollMatches = host.compositeScrollX == state[kStateScrollX] &&
                                   host.compositeScrollY == state[kStateScrollY];
        if (scrollMatches) result |= kCompositeScrollMatches;
        const bool hasBounds = state[kStateBounds] != 0;
        const bool boundsMatch =
                hasBounds == host.painted &&
                (!hasBounds || (host.paintedBounds.left == state[kStateBounds + 1] &&
                                host.paintedBounds.top == state[kStateBounds + 2] &&
                                host.paintedBounds.right == state[kStateBounds + 3] &&
                                host.paintedBounds.bottom == state[kStateBounds + 4]));
        if (scrollMatches && boundsMatch && host.compositeOpacity == state[kStateOpacity] &&
            std::equal(p, p + 9, m))
            result |= kCompositeMatches;
        return result;
    }

    // the state lanes become the last composite
    void captureComposite(Host& host) {
        host.composited = true;
        std::copy(state + kStateMatrix, state + kStateMatrix + 9, host.compositeMatrix);
        host.compositeOpacity = state[kStateOpacity];
        host.compositeScrollX = state[kStateScrollX];
        host.compositeScrollY = state[kStateScrollY];
        host.painted = state[kStateBounds] != 0;
        host.paintedBounds = {state[kStateBounds + 1], state[kStateBounds + 2],
                              state[kStateBounds + 3], state[kStateBounds + 4]};
    }

    // a fresh record's chunks; the previous ones were released before it
    void setChunks(Host& host, std::vector<Chunk>&& chunks, bool external) {
        idle(host);
        clearChunks(host);
        host.external = external;
        host.chunks = std::move(chunks);
        for (const Chunk& chunk : host.chunks)
            if (chunk.kind == kPicture) ledger.pictures++;
    }

    void clearChunks(Host& host) {
        host.withdrawLayerHost();
        for (const Chunk& chunk : host.chunks) {
            if (chunk.kind == kPicture) {
                peach_layer::backings.release(chunk.picture);
                ledger.pictures--;
            } else {
                peach_scene_node_flag(chunk.slot, peach_scene::kLiveChunk, 0);
            }
        }
        host.chunks.clear();
    }

    // releaseTextureLayerImage: 1 when a texture was held, 3 when it was a
    // flattened one
    int releaseTexture(Host& host) {
        int released = 0;
        if (host.texture) {
            const double bytes = host.textureBytes;
            ledger.images--;
            ledger.bytes -= bytes;
            released = 1;
            if (host.flatBaked) {
                ledger.flattenBytes -= bytes;
                released = 3;
            }
            host.texture.reset();
        }
        host.textureKey = {};
        host.texturePixels = {};
        host.textureBounds = {0, 0, 0, 0};
        host.textureBytes = 0;
        host.textureWidth = 0;
        host.textureHeight = 0;
        host.textureDensity = 0;
        host.textureStableReplays = 0;
        host.flatCandidate = false;
        host.flatBaked = false;
        host.candidateSnapshot = {};
        host.bakedSnapshot = {};
        return released;
    }

    void releaseRaster(Chunk& chunk) {
        if (chunk.raster) {
            ledger.images--;
            ledger.bytes -= chunk.rasterBytes;
            chunk.raster.reset();
        }
        chunk.rasterKey = {};
        chunk.rasterPixels = {};
        chunk.rasterBytes = 0;
        chunk.rasterWidth = 0;
        chunk.rasterHeight = 0;
        chunk.rasterDensity = 0;
    }

    // releaseChunks: the texture, every raster and every picture. a release
    // under the host's own composite (a child the walk visits there can call
    // javascript) waits for it to return
    int release(Host& host, int reason = 0) {
        host.current = false;
        host.staticSvg.reset();
        if (host.compositing || host.recording) {
            host.withdrawLayerHost();
            if (reason) host.releaseReason = reason;
            host.releasePending = true;
            return 0;
        }
        peach_image::image_cache().picture_release(host.id);
        const int released = releaseTexture(host);
        if (released == 3 && reason) count(reason == 1 ? kFlattenReleaseParam : kFlattenReleaseContent);
        for (Chunk& chunk : host.chunks) releaseRaster(chunk);
        clearChunks(host);
        host.external = false;
        return released;
    }

    // releaseRasterCachesInSubtree's share of one host: its texture and rasters
    int releaseCaches(Host& host) {
        idle(host);
        const int released = releaseTexture(host);
        for (Chunk& chunk : host.chunks) releaseRaster(chunk);
        return released;
    }

    static bool hasCache(const Host& host) {
        if (host.texture) return true;
        for (const Chunk& chunk : host.chunks) {
            if (chunk.raster) return true;
        }
        return false;
    }

    void beginFrame() { promotionFrameAreaPt_ = 0; }

    // a moving host holding no texture defers its flatten closure until the
    // motion settles: the texture cannot promote at a placement that keeps
    // changing, and the inspection's reads of the children would keep the
    // layer from replaying
    bool flattenDeferred(const Host& host, double frameMs, bool motionEnded) const {
        return !host.texture && !motionEnded &&
               frameMs - host.lastMotionMs < params.densitySettleMs;
    }

    // whether a composite under `flags` inspects its flatten closure, which
    // reads javascript's nodes through the host frame its caller pushes. a
    // live closure, or one deferred, needs no inspection
    bool inspects(const Host& host, int flags, double frameMs, bool motionEnded) const {
        bool onlyPictures = !host.chunks.empty();
        bool live = host.external;
        int pictures = 0;
        int layers = 0;
        for (const Chunk& chunk : host.chunks) {
            if (chunk.kind != kPicture || !chunk.hasBounds) {
                onlyPictures = false;
                if (chunk.kind == kLayer) layers++;
                else if (chunk.kind == kLive) live = true;
                continue;
            }
            pictures++;
        }
        const bool textureRequested =
                (flags & (kRepaintBoundary | kAnimated | kTransform | kPresentation)) != 0;
        return textureRequested && !host.native && !onlyPictures && !live &&
               (pictures > 0 || layers > 1) &&
               !flattenDeferred(host, frameMs, motionEnded);
    }

    // the walk's visit of a nested or live chunk by its index, which the next
    // composite takes; `flatAncestor` when a flattening texture keeps the
    // child's hosts from compositing their own
    std::function<void(int, bool)> nativeChild;
    std::function<void(SkSurface*, int)> nativeBake;
    // the walk's draw of a moving picture chunk from its motion image at the
    // box origin, false when it draws the picture itself. like nativeChild,
    // the next composite takes it
    std::function<bool(const Chunk&, double, double)> nativeMotion;

    int composite(Host& host, SkCanvas* canvas, SkSurface* surface,
                  peach_layer::LayerTree& layers);
    int prewarm(Host& host, SkCanvas* canvas, SkSurface* surface,
                peach_layer::LayerTree& layers);

private:
    // the slot's layer names the host that composites it, which the walk
    // settles a replayed move against
    static void link(Host& host, int slot, peach_layer::LayerTree& layers) {
        if (slot < 0) return;
        host.slot = slot;
        layers.at(slot).host = host.id;
    }

    static void idle(const Host& host) {
        if (host.compositing) peach_fatal("a host touched while it composites");
    }

    // one composite or prewarm: it marks the host compositing, takes its
    // flags, slot and counters from the shared lanes once, and on return
    // leaves its own counts in `counters`. a nested host's composite runs
    // inside a child callback and rewrites the lanes, so the outer one keeps
    // its own until it returns
    struct Compositing {
        HostTable& table;
        Host& host;
        const int flags;
        const int slot;
        double counts[kCounterCount] = {};
        const bool outerProfile;
        const Compositing* outerComposite;
        std::function<void(int, bool)> child;
        std::function<void(SkSurface*, int)> bake;
        std::function<bool(const Chunk&, double, double)> motion;
        // this composite's own inputs: a bake composites children in place
        double frame[kInCount];
        Compositing(HostTable& owner, Host& running)
            : table(owner),
              host(running),
              flags(static_cast<int>(owner.input[kInFlags])),
              slot(static_cast<int>(owner.input[kInSlot])),
              outerProfile(owner.profile_),
              outerComposite(owner.composite_),
              child(std::move(owner.nativeChild)),
              bake(std::move(owner.nativeBake)),
              motion(std::move(owner.nativeMotion)) {
            owner.nativeChild = nullptr;
            owner.nativeBake = nullptr;
            owner.nativeMotion = nullptr;
            std::copy(owner.input, owner.input + kInCount, frame);
            idle(running);
            running.compositing = true;
            table.profile_ = (flags & kProfile) != 0;
            table.composite_ = this;
        }
        ~Compositing() {
            for (int i = kRealizeChunkReplays; i < kCounterCount; ++i) {
                table.realized[i - kRealizeChunkReplays] = counts[i];
                table.totals[i] += counts[i];
            }
            table.profile_ = outerProfile;
            table.composite_ = outerComposite;
            host.compositing = false;
            if (host.releasePending && !host.disposePending) {
                host.releasePending = false;
                table.release(host, std::exchange(host.releaseReason, 0));
            }
        }
    };

    // snapshots keep host ids across slot reuse. keep live addresses stable during nested draws.
    std::unordered_map<int, Host> hosts_;
    int lastId_ = 0;
    // the points area this frame's texture promotions covered. a frame stops
    // promoting once it has baked the tier's largest area, so the pace is the
    // same on every machine; each promotion is indivisible and the first in a
    // frame always runs
    double promotionFrameAreaPt_ = 0;
    bool profile_ = false;
    const Compositing* composite_ = nullptr;
    // the running composite's counts

    void count(Counter counter, double n = 1) {
        totals[counter] += n;
    }

    // a composite's texture release, which takes its snapshots; a flattened
    // texture counts why it went
    void dropTexture(Host& host, Counter flattenRelease) {
        if (releaseTexture(host) == 3 && flattenRelease != kCounterCount) count(flattenRelease);
    }

    // the profile times a validation of a flattened closure, and notes the
    // chunks a first inspection spans
    FlatSnapshot inspectFlatten(const Host& host, const double* frame, bool validation,
                                double out[5]) {
#ifndef PEACH_GUEST
        const double started = validation && profile_ ? peach::hostNow() : 0;
#endif
        double chunks = 0;
        FlatSnapshot snapshot = inspectClosure(host, frame, out, chunks);
#ifndef PEACH_GUEST
        if (validation) count(kFlattenValidationMs, peach::hostNow() - started);
        else if (profile_ && snapshot.has) peach_rp_flatten_closure_chunks(static_cast<int>(chunks));
#endif
        return snapshot;
    }

#ifndef PEACH_GUEST
    void countFlattenReject(double reasons) {
        if (profile_ && reasons != 0) peach_rp_flatten_reject(static_cast<int>(reasons));
    }
#endif

    bool fitsTier(const DeviceRect& device) const {
        const double w = device.rect.right - device.rect.left;
        const double h = device.rect.bottom - device.rect.top;
        return w > 0 && h > 0 && w * h <= params.maxAreaPt &&
               device.pixelWidth <= params.maxSidePx && device.pixelHeight <= params.maxSidePx;
    }

    // promotePictureChunkToRaster
    bool promoteRaster(Chunk& chunk, SkCanvas* canvas, double density,
                       const peach_backdrop::Key& key) {
        const SkIRect pixels = key.pixels(chunk.bounds.left, chunk.bounds.top,
                                         chunk.bounds.right, chunk.bounds.bottom);
        const double started = peach::hostNow();
        sk_sp<SkImage> image = peach_backdrop::snapshot(canvas, pixels);
        if (!image) {
            chunk.stableReplays = 0;
            return false;
        }
        const double bytes = peach_backdrop::bytes(image.get());
        if (ledger.bytes + bytes > params.maxTotalBytes) {
            count(kRasterRejectBudget);
            return false;
        }
        chunk.raster = std::move(image);
        chunk.rasterKey.copyFrom(key, true);
        chunk.rasterPixels = pixels;
        ledger.images++;
        chunk.rasterBytes = bytes;
        ledger.bytes += bytes;
        chunk.rasterWidth = pixels.width();
        chunk.rasterHeight = pixels.height();
        chunk.rasterDensity = density;
        count(kRasterPromotionMs, peach::hostNow() - started);
        count(kRasterPromotions);
        return true;
    }

    static void drawPicture(SkCanvas* canvas, const Chunk& chunk, double x, double y) {
        canvas->save();
        canvas->translate(static_cast<float>(x), static_cast<float>(y));
        if (chunk.program) peach_recorded::draw(canvas, chunk.program.get());
        else {
            peach_replay::observe(canvas, chunk.slot, "host-picture", chunk.picture);
            canvas->drawPicture(chunk.picture);
        }
        canvas->restore();
    }

    static peach_layer::Chunk op(int kind, const Chunk* from, const Rect* dst, double srcWidth,
                                 double srcHeight) {
        peach_layer::Chunk out = {};
        out.kind = kind;
        if (kind == peach_layer::kChunkChild) out.slot = from->slot;
        if (kind == peach_layer::kChunkPicture) {
            out.picture = from->picture;
            out.program = from->program;
        }
        if (kind == peach_layer::kChunkRaster) {
            out.image = from->raster;
            out.pixels = from->rasterPixels;
        }
        const bool bounded = from && from->kind == kPicture && from->hasBounds;
        out.bounds[0] = bounded ? from->bounds.left : NAN;
        out.bounds[1] = bounded ? from->bounds.top : NAN;
        out.bounds[2] = bounded ? from->bounds.right : NAN;
        out.bounds[3] = bounded ? from->bounds.bottom : NAN;
        out.dst[0] = dst ? dst->left : 0;
        out.dst[1] = dst ? dst->top : 0;
        out.dst[2] = dst ? dst->right : 0;
        out.dst[3] = dst ? dst->bottom : 0;
        out.srcWidth = srcWidth;
        out.srcHeight = srcHeight;
        return out;
    }

    std::vector<std::unique_ptr<peach_backdrop::Key>> backdropStack_;
    size_t backdropDepth_ = 0;

    struct BackdropScope {
        HostTable& table;
        peach_backdrop::Key& key;
        explicit BackdropScope(HostTable& table)
            : table(table), key(table.acquireBackdropKey()) {}
        ~BackdropScope() { table.backdropDepth_--; }
    };

    peach_backdrop::Key& acquireBackdropKey() {
        const size_t depth = backdropDepth_++;
        if (depth >= backdropStack_.size())
            backdropStack_.push_back(std::make_unique<peach_backdrop::Key>());
        return *backdropStack_[depth];
    }
};

// compositeRasterDensity: pixels per point of the canvas matrix's axis scale
inline double compositeDensity(const double m[9], double dpr) {
    const double density = std::sqrt(std::fabs(m[0] * m[4] - m[1] * m[3]));
    return std::isfinite(density) && density > 0 ? density : dpr;
}

inline int HostTable::composite(Host& host, SkCanvas* canvas, SkSurface* surface,
                                peach_layer::LayerTree& layers) {
    Compositing running(*this, host);
    peach_replay::Scope observation(input[kInFrameMs], running.slot, true);
    link(host, running.slot, layers);
    const int flags = running.flags;
    host.styleFlags = flags & (kAnimated | kTransform | kPresentation | kRepaintBoundary);
    const double x = input[kInX];
    const double y = input[kInY];
    const double w = input[kInW];
    const double h = input[kInH];
    const double dpr = input[kInDpr];
    const double frameMs = input[kInFrameMs];
    const bool rebuild = flags & kRebuild;
    const bool linearChanged = flags & kLinearChanged;
    const bool animated = flags & kAnimated;
    const bool transformGate = flags & (kTransform | kPresentation);
    const bool translucent = flags & kTranslucent;
    const bool flatBake = flags & kFlatBake;
    const bool noBlit = flags & kNoBlit;
    const peach_damage::Clip damage = {input[kInDamage], input[kInDamage + 1],
                                       input[kInDamage + 2], input[kInDamage + 3]};
    const peach_damage::Clip* damageClip = (flags & kDamage) ? &damage : nullptr;
    int result = 0;

    const SkMatrix total = canvas->getTotalMatrix();
    double m[9];
    for (int i = 0; i < 9; i++) m[i] = total.get(i);
    std::vector<peach_layer::Chunk> ops;
    bool replayPure = (flags & kReplay) != 0;
    double settleAtMs = INFINITY;

    const double density = compositeDensity(m, dpr);
    const bool rasterCandidate =
            !rebuild && !linearChanged && !animated && !transformGate && !translucent;
    const bool textureCandidate =
            !flatBake && !(flags & kFlatAncestor) &&
            ((flags & kRepaintBoundary) || animated || transformGate);
    const bool needBackdropDeps = rasterCandidate || textureCandidate;
    BackdropScope backdropScope(*this);
    peach_backdrop::Key& backdrop = backdropScope.key;
    if (!flatBake || needBackdropDeps)
        peach_backdrop::Key::readInto(backdrop, canvas, running.slot, x, y, false,
                                      needBackdropDeps);
    else
        backdrop.valid = false;
    // a translation moves the cached device pixels as surely as a new linear
    // part, so either keeps the texture replaying until the placement settles
    if (!flatBake) {
        const bool translated = backdrop.valid && host.placed &&
                                (host.placedMatrix != backdrop.matrix ||
                                 host.placedToGlobal != backdrop.deviceToGlobal ||
                                 host.placedX != x || host.placedY != y);
        if (linearChanged || translated) host.lastMotionMs = frameMs;
        if (backdrop.valid) {
            host.placed = true;
            host.placedMatrix = backdrop.matrix;
            host.placedToGlobal = backdrop.deviceToGlobal;
            host.placedX = x;
            host.placedY = y;
        }
    }
    const bool textureMoving = !(flags & kMotionEnded) &&
                               frameMs - host.lastMotionMs < params.densitySettleMs;

    const bool rasterBoundaryEligible =
            !rebuild && !linearChanged && !animated && !transformGate && !translucent &&
            backdrop.valid;
    Counter rasterRejectCat = kCounterCount;
    int rasterGateFailures = 0;
    if (profile_) {
        if (!rasterBoundaryEligible) {
            rasterGateFailures = (rebuild ? 1 : 0) + (linearChanged ? 1 : 0) +
                                 (animated ? 1 : 0) + (transformGate ? 1 : 0) +
                                 (translucent ? 1 : 0);
            rasterRejectCat = rebuild         ? kRasterRejectRebuild
                              : linearChanged ? kRasterRejectLinear
                              : animated      ? kRasterRejectAnimated
                              : transformGate ? kRasterRejectTransform
                                              : kRasterRejectOpacity;
        }
    }

    // the texture tier copies stable draws and their destination on the
    // actual device. motion replays pictures until that device matrix settles
    sk_sp<SkImage> replayTexture = host.texture;
    const int replayTextureReplays = host.textureStableReplays;
    const bool textureRequested =
            !flatBake && !(flags & kFlatAncestor) &&
            ((flags & kRepaintBoundary) || animated || transformGate) && backdrop.valid;
    bool hasTextureBounds = false;
    Rect textureBounds = {0, 0, 0, 0};
    bool onlyPictures = !host.chunks.empty();
    bool enoughWork = !host.chunks.empty();
    int directPictures = 0;
    int directLayers = 0;
    bool hostLive = host.external;
    bool inspected = false;
    const bool deferred =
            linearChanged || flattenDeferred(host, frameMs, (flags & kMotionEnded) != 0);
    bool flattenWaits = false;
    // the pre-composite inspection: a snapshot, whether its closure is the
    // candidate's and its content the baked one's, and its reject reasons
    FlatSnapshot pre;
    bool snapshot = false;
    bool sameCandidateClosure = false;
    bool sameBakedContent = false;
    double flattenReasons = 0;
    if (textureRequested) {
        for (const Chunk& chunk : host.chunks) {
            if (chunk.kind != kPicture || !chunk.hasBounds) {
                onlyPictures = false;
                if (chunk.kind == kLayer) directLayers++;
                else if (chunk.kind == kLive) hostLive = true;
                continue;
            }
            directPictures++;
            if (!(chunk.flags & kTextureCacheable)) enoughWork = false;
            unionRect(hasTextureBounds, textureBounds, chunk.bounds);
        }
        if (!onlyPictures && (directPictures > 0 || directLayers > 1) && deferred &&
            !host.texture && !host.native) {
            // the layer replays until the motion settles, then composites again
            // to inspect and promote where it stopped
            flattenWaits = true;
            settleAtMs = host.lastMotionMs + params.densitySettleMs;
        } else if (!onlyPictures && (directPictures > 0 || directLayers > 1) &&
                   (host.native || (hostLive && !profile_))) {
            // inspectClosure rejects a closure holding a live chunk, or an
            // external host, with no snapshot; the reasons it adds to that
            // only feed the profile. a native host has no javascript node to
            // bake its closure
            inspected = true;
            flattenReasons = kFlattenRejectLive;
        } else if (!onlyPictures && (directPictures > 0 || directLayers > 1)) {
            double out[5];
            pre = inspectFlatten(host, running.frame, false, out);
            inspected = true;
            snapshot = pre.has;
            sameCandidateClosure = sameClosure(host.candidateSnapshot, pre);
            sameBakedContent = sameContent(host.bakedSnapshot, pre);
            flattenReasons = out[0];
            if (snapshot) {
                textureBounds = {out[1], out[2], out[3], out[4]};
                hasTextureBounds = true;
                enoughWork = true;
            }
        } else if ((flags & kClip) && hasTextureBounds) {
            textureBounds = {std::fmax(textureBounds.left, 0), std::fmax(textureBounds.top, 0),
                             std::fmin(textureBounds.right, w),
                             std::fmin(textureBounds.bottom, h)};
        }
    }
    const bool canFlatten = !onlyPictures && snapshot;
    const bool withinHost = hasTextureBounds && textureBounds.left >= 0 &&
                            textureBounds.top >= 0 && textureBounds.right <= w &&
                            textureBounds.bottom <= h;
    if (!flatBake && host.texture &&
        (!textureRequested || rebuild || (host.flatBaked ? !canFlatten : !onlyPictures) ||
         !enoughWork || !withinHost)) {
        const bool paramChange =
                !rebuild && ((snapshot && host.flatBaked && sameBakedContent) ||
                             flattenReasons == kFlattenRejectParams);
        dropTexture(host, paramChange ? kFlattenReleaseParam : kFlattenReleaseContent);
    }

    bool drewTexture = false;
    if (textureRequested) {
        if (rebuild) {
            count(kTextureRejectRebuild);
        } else if (flattenWaits) {
            count(kTextureWarming);
        } else if (!onlyPictures && !canFlatten) {
            count(kTextureRejectChunks);
#ifndef PEACH_GUEST
            countFlattenReject(inspected ? flattenReasons : kFlattenRejectContent);
#endif
        } else if (!enoughWork) {
            count(kTextureRejectWork);
        } else if (!withinHost || !hasTextureBounds) {
            count(kTextureRejectBounds);
        } else {
            if (snapshot) {
                if (host.flatCandidate && sameCandidateClosure) {
                    // counting stops past the last threshold, so a steady host
                    // composites the same way and its native replay stays pure
                    if (host.textureStableReplays <= params.stableReplays)
                        host.textureStableReplays++;
                } else {
                    host.candidateSnapshot = pre;
                    host.flatCandidate = true;
                    host.textureStableReplays = 1;
                }
            } else if (host.flatCandidate) {
                host.candidateSnapshot = {};
                host.bakedSnapshot = {};
                host.flatCandidate = false;
                host.flatBaked = false;
                host.textureStableReplays = 0;
            }
            const DeviceRect device = snapOutset(textureBounds, density);
            const bool pixelsEligible = fitsTier(device);

            // cached backdrop pixels cannot move to another device matrix.
            // replay the picture during motion and promote when it settles
            const bool densityStale = host.textureDensity != density ||
                                      !host.textureKey.matches(backdrop);
            if (host.texture && (!pixelsEligible || densityStale)) {
                const bool releasedFlattened = host.flatBaked;
                dropTexture(host, kFlattenReleaseParam);
                if (releasedFlattened && snapshot) {
                    host.candidateSnapshot = pre;
                    host.flatCandidate = true;
                    host.textureStableReplays = params.stableReplays;
                } else {
                    host.textureStableReplays = pixelsEligible ? params.stableReplays : 0;
                }
            }

            const SkIRect texturePixels = backdrop.pixels(textureBounds.left, textureBounds.top,
                                                          textureBounds.right, textureBounds.bottom);
            const double textureBytes = texturePixels.width() * texturePixels.height() * 4;
            if (!pixelsEligible) {
                count(kTextureRejectPixels);
            } else if (!host.texture && ledger.bytes + textureBytes > params.maxTotalBytes) {
                replayPure = false;
                count(kTextureRejectBudget);
#ifndef PEACH_GUEST
                if (snapshot) countFlattenReject(kFlattenRejectBudget);
#endif
            } else if (!host.texture) {
                if (!snapshot && host.textureStableReplays <= params.stableReplays)
                    host.textureStableReplays++;
                if (host.textureStableReplays < params.stableReplays) {
                    count(kTextureWarming);
                }
                if (host.textureStableReplays >= params.stableReplays) {
                    if (snapshot && !surface) {
                        // a recording canvas has no surface to bake a
                        // closure's layers into: replay until a frame does
                        count(kTextureWarming);
                    } else if (snapshot && host.textureStableReplays == params.stableReplays) {
                        // a nested closure gets one continuation paint after
                        // its stability window, so allocation and the bake
                        // never land on the frame that made it stable
                        count(kTextureDeferred);
                        result |= kContinue;
                    } else if (linearChanged || textureMoving) {
                        count(kTextureWarming);
                        // a moving host replays until the motion settles, then
                        // composites in javascript to promote where it stopped
                        settleAtMs = host.lastMotionMs + params.densitySettleMs;
                    } else if (promotionFrameAreaPt_ >= params.maxAreaPt) {
                        count(kTextureDeferred);
                        result |= kContinue;
                    } else {
                        const double started = peach::hostNow();
                        sk_sp<SkImage> image;
                        bool rejectedAfterBake = false;
                        bool postSnapshot = false;
                        canvas->save();
                        canvas->translate(static_cast<float>(x), static_cast<float>(y));
                        bool bakeFailed = false;
                        for (size_t index = 0; index < host.chunks.size(); index++) {
                            const Chunk& chunk = host.chunks[index];
                            if (chunk.kind == kPicture) {
                                if (chunk.program) peach_recorded::draw(canvas, chunk.program.get());
                                else {
                                    peach_replay::observe(canvas, chunk.slot, "host-picture", chunk.picture);
                                    canvas->drawPicture(chunk.picture);
                                }
                            } else if (snapshot && chunk.kind == kLayer) {
                                if (running.bake) running.bake(surface, chunk.slot);
                                else bakeFailed = true;
                                if (host.disposePending) break;
                            }
                        }
                        canvas->restore();
                        if (host.disposePending) return 0;
                        // this promotion has already painted the destination, even if
                        // its snapshot is rejected. never draw the chunks twice.
                        drewTexture = true;
                        replayPure = false;
                        if (!bakeFailed) image = peach_backdrop::snapshot(canvas, texturePixels);
                        if (image && ledger.bytes + peach_backdrop::bytes(image.get()) >
                                             params.maxTotalBytes) {
                            image.reset();
                            rejectedAfterBake = true;
                            count(kTextureRejectBudget);
                        }
                        FlatSnapshot post;
                        if (image && snapshot) {
                            double out[5];
                            post = inspectFlatten(host, running.frame, true, out);
                            postSnapshot = post.has;
                            if (!sameClosure(pre, post) || !sameDensity(pre, post)) {
                                image.reset();
                                rejectedAfterBake = true;
#ifndef PEACH_GUEST
                                countFlattenReject(out[0] != 0             ? out[0]
                                                   : sameContent(pre, post) ? kFlattenRejectParams
                                                                           : kFlattenRejectContent);
#endif
                                host.candidateSnapshot = post;
                                host.flatCandidate = postSnapshot;
                                host.textureStableReplays = postSnapshot ? 1 : 0;
                            }
                        }
                        if (image) {
                            host.texture = std::move(image);
                            host.textureBounds = device.rect;
                            host.textureKey.copyFrom(backdrop, true);
                            host.texturePixels = texturePixels;
                            host.textureWidth = texturePixels.width();
                            host.textureHeight = texturePixels.height();
                            host.textureDensity = density;
                            ledger.images++;
                            host.textureBytes = peach_backdrop::bytes(host.texture.get());
                            ledger.bytes += host.textureBytes;
                            if (snapshot && postSnapshot) {
                                host.bakedSnapshot = std::move(post);
                                host.flatBaked = true;
                                ledger.flattenBytes += host.textureBytes;
                                count(kFlattenPromotions);
                            }
                            const double spent = peach::hostNow() - started;
                            promotionFrameAreaPt_ +=
                                    (device.rect.right - device.rect.left) *
                                    (device.rect.bottom - device.rect.top);
                            count(kTexturePromotionMs, spent);
                            count(kTexturePromotions);
                        } else if (!rejectedAfterBake) {
                            count(kTexturePromotionFailures);
                            host.textureStableReplays = 0;
                        }
                    }
                }
            }

            bool hasImage = host.texture != nullptr;
            if (hasImage && host.flatBaked) {
                double out[5];
                FlatSnapshot validated = inspectFlatten(host, running.frame, true, out);
                if (!sameClosure(host.bakedSnapshot, validated)) {
                    const bool contentStillMatches = sameContent(host.bakedSnapshot, validated);
                    dropTexture(host, contentStillMatches ? kFlattenReleaseParam
                                                          : kFlattenReleaseContent);
                    host.flatCandidate = validated.has;
                    host.textureStableReplays = validated.has ? 1 : 0;
                    host.candidateSnapshot = std::move(validated);
                    hasImage = false;
                }
            }
            if (hasImage && !noBlit && !drewTexture) {
                const double started = peach::hostNow();
                peach_backdrop::blit(canvas, host.texture.get(), host.texturePixels);
                drewTexture = true;
                if (replayPure) {
                    peach_layer::Chunk texture = op(peach_layer::kChunkTexture, nullptr,
                                                    &host.textureBounds, host.textureWidth,
                                                    host.textureHeight);
                    texture.image = host.texture;
                    texture.pixels = host.texturePixels;
                    ops.push_back(std::move(texture));
                }
                count(kTextureBlitMs, peach::hostNow() - started);
                count(kTextureBlits);
                if (host.flatBaked) count(kFlattenBlits);
            }
        }
    }

    // the texture tier released, warmed or promoted, or its flatten read
    // children that can change without this host recording again
    if ((inspected && !hostLive) || host.texture != replayTexture ||
        host.textureStableReplays != replayTextureReplays)
        replayPure = false;

    // pictures as their rasters or themselves, nested and live chunks through
    // javascript, in z order on the live canvas
    const bool flatAncestor = snapshot && host.textureStableReplays >= 2;
    // external content excludes flattening across child boundaries. a
    // retained picture still draws on this target, with its destination in
    // the key, so its blend modes can promote without regrouping them.
    bool stableBackdrop = true;
    for (size_t index = 0; !drewTexture && index < host.chunks.size(); index++) {
        Chunk& chunk = host.chunks[index];
        if (chunk.kind != kPicture) {
            if (chunk.kind == kLive) {
                // a live chunk can bridge a native box or retained host. its
                // lanes and descendants already own those output revisions.
                // only untracked javascript needs a conservative prefix bump.
                const int slot = chunk.slot;
                const int kind = peach_scene::scene_integers
                        ? peach_scene::scene_integers[slot * peach_scene::kI32Stride +
                                                     peach_scene::kPaintKind] : 0;
                if (kind == peach_scene::kKindJs || kind == 0)
                    peach_backdrop::invalidate(slot);
                stableBackdrop = false;
            }
            if (replayPure) ops.push_back(op(peach_layer::kChunkChild, &chunk, nullptr, 0, 0));
            running.child(static_cast<int>(index), flatAncestor);
            if (host.disposePending) return 0;
            continue;
        }
        // a flat bake stays replay-safe: it embeds the picture itself and
        // leaves the raster state alone
        if (flatBake) {
            drawPicture(canvas, chunk, x, y);
            continue;
        }
        const double* bounds = chunk.hasBounds ? &chunk.bounds.left : nullptr;
        if (!stableBackdrop || !rasterBoundaryEligible || !(chunk.flags & kRasterCacheable) || !bounds) {
            if (profile_) {
                if (rasterRejectCat != kCounterCount) {
                    count(rasterRejectCat);
                    if (rasterGateFailures > 1 || !(chunk.flags & kRasterCacheable) || !bounds)
                        count(kRasterRejectAlsoBlocked);
                } else if (!(chunk.flags & kRasterCacheable)) {
                    count(kRasterRejectCacheable);
                } else {
                    count(kRasterRejectBounds);
                }
            }
            if (chunk.raster) {
                releaseRaster(chunk);
                chunk.stableReplays = 0;
                replayPure = false;
            }
            if (replayPure) ops.push_back(op(peach_layer::kChunkPicture, &chunk, nullptr, 0, 0));
            if (bounds && peach_damage::pictureOutside(damageClip, m, dpr, x, y, bounds)) {
                count(kPictureDamageSkips);
                continue;
            }
            if (running.motion && running.motion(chunk, x, y)) continue;
            drawPicture(canvas, chunk, x, y);
            continue;
        }
        const DeviceRect device = snapOutset(chunk.bounds, density);
        const bool eligible = fitsTier(device) && backdrop.valid;
        if (!eligible) {
            count(kRasterRejectPixels);
        }
        if (chunk.raster && (!eligible || !chunk.rasterKey.matches(backdrop) ||
                             chunk.rasterDensity != density)) {
            releaseRaster(chunk);
            chunk.stableReplays = 0;
            replayPure = false;
        }
        // an eligible chunk without its raster warms, even when the damage
        // clip skips it
        if (replayPure) {
            if (chunk.raster) {
                ops.push_back(op(peach_layer::kChunkRaster, &chunk, &device.rect,
                                 chunk.rasterWidth, chunk.rasterHeight));
            } else if (!eligible) {
                ops.push_back(op(peach_layer::kChunkPicture, &chunk, nullptr, 0, 0));
            } else {
                replayPure = false;
            }
        }
        if (peach_damage::pictureOutside(damageClip, m, dpr, x, y, bounds)) {
            count(kPictureDamageSkips);
            continue;
        }
        // promote the pixels left by the original draw on the actual target.
        if (chunk.raster && !noBlit) {
            const double started = peach::hostNow();
            peach_backdrop::blit(canvas, chunk.raster.get(), chunk.rasterPixels);
            count(kRasterBlitMs, peach::hostNow() - started);
            count(kRasterBlits);
            continue;
        }
        drawPicture(canvas, chunk, x, y);
        const SkIRect rasterPixels = backdrop.pixels(chunk.bounds.left, chunk.bounds.top,
                                                     chunk.bounds.right, chunk.bounds.bottom);
        const double rasterBytes = rasterPixels.width() * rasterPixels.height() * 4;
        if (eligible && !chunk.raster && ledger.bytes + rasterBytes > params.maxTotalBytes) {
            count(kRasterRejectBudget);
        } else if (eligible && !chunk.raster) {
            // warming counts frames that keep one destination: a key that
            // changes every frame would otherwise promote and release forever
            if (!chunk.rasterKey.matches(backdrop) || chunk.rasterDensity != density) {
                chunk.rasterKey = backdrop.weak();
                chunk.rasterDensity = density;
                chunk.stableReplays = 0;
            }
            chunk.stableReplays++;
            if (chunk.stableReplays < params.stableReplays) {
                count(kRasterWarming);
            }
            if (chunk.stableReplays >= params.stableReplays) {
                promoteRaster(chunk, canvas, density, backdrop);
            }
        }
    }

    // a release under the composite leaves nothing current to publish
    if (replayPure && running.slot >= 0 && !host.releasePending) {
        peach_layer::Layer& layer = layers.at(running.slot);
        if (layer.publish(std::move(ops), canvas,
                          linearChanged ? peach_layer::kPublishLinearMoving
                                        : peach_layer::kPublishStill,
                          host.external, settleAtMs))
            result |= kPublished;
    }
    return result;
}

// the idle prewarm's share of a host whose chunks are current: publish them
// for a host the walk culled before it had a record, and on a realize pass
// draw them (rasters promoted without warming) so their first real replay
// compiles nothing on the visible frame
inline int HostTable::prewarm(Host& host, SkCanvas* canvas, SkSurface* surface,
                              peach_layer::LayerTree& layers) {
    // the realize counters are the pass's own, kept whether or not profiling
    Compositing running(*this, host);
    peach_replay::Scope observation(input[kInFrameMs], running.slot, false);
    link(host, running.slot, layers);
    const int flags = running.flags;
    const double x = input[kInX];
    const double y = input[kInY];
    const double dpr = input[kInDpr];
    int result = 0;

    // pictures replay under any linear part, so a raster and the texture stay
    // a live composite's
    if ((flags & kReplay) && !host.texture && running.slot >= 0) {
        std::vector<peach_layer::Chunk> ops;
        bool pure = true;
        for (const Chunk& chunk : host.chunks) {
            if (chunk.kind == kPicture) {
                ops.push_back(op(peach_layer::kChunkPicture, &chunk, nullptr, 0, 0));
            } else if (chunk.kind == kLayer && chunk.slot >= 0) {
                ops.push_back(op(peach_layer::kChunkChild, &chunk, nullptr, 0, 0));
            } else {
                pure = false;
                break;
            }
        }
        if (pure && layers.at(running.slot)
                            .publish(std::move(ops), canvas, peach_layer::kPublishPrewarm, host.external))
            result |= kPublished;
    }

    const bool realize = flags & kRealize;
    bool hasRasterChunk = false;
    if (realize && !(flags & (kAnimated | kTransform | kPresentation | kTranslucent))) {
        for (const Chunk& chunk : host.chunks) {
            if (chunk.kind == kLive) break;
            if (chunk.kind == kPicture && (chunk.flags & kRasterCacheable) && chunk.hasBounds) {
                hasRasterChunk = true;
                break;
            }
        }
    }
    const bool mayRaster = hasRasterChunk;
    BackdropScope backdropScope(*this);
    peach_backdrop::Key& backdrop = backdropScope.key;
    if (mayRaster) peach_backdrop::Key::readInto(backdrop, canvas, running.slot, x, y, false);
    else backdrop.valid = false;
    const bool rasterEligible = mayRaster && backdrop.valid;
    const bool noBlit = flags & kNoBlit;
    // external content excludes flattening across child boundaries. a
    // retained picture still draws on this target, with its destination in
    // the key, so its blend modes can promote without regrouping them.
    bool stableBackdrop = true;
    for (size_t index = 0; index < host.chunks.size(); index++) {
        Chunk& chunk = host.chunks[index];
        if (chunk.kind != kPicture) {
            if (chunk.kind == kLive) {
                // a live chunk can bridge a native box or retained host. its
                // lanes and descendants already own those output revisions.
                // only untracked javascript needs a conservative prefix bump.
                const int slot = chunk.slot;
                const int kind = peach_scene::scene_integers
                        ? peach_scene::scene_integers[slot * peach_scene::kI32Stride +
                                                     peach_scene::kPaintKind] : 0;
                if (kind == peach_scene::kKindJs || kind == 0)
                    peach_backdrop::invalidate(slot);
                stableBackdrop = false;
            }
            running.child(static_cast<int>(index), false);
            if (host.disposePending) return 0;
            continue;
        }
        if (!realize) continue;
        running.counts[kRealizeChunkReplays]++;
        bool drewRaster = false;
        bool needsPromotion = false;
        double rasterDensity = 0;
        if (stableBackdrop && rasterEligible && (chunk.flags & kRasterCacheable) && chunk.hasBounds) {
            const SkMatrix total = canvas->getTotalMatrix();
            double m[9];
            for (int i = 0; i < 9; i++) m[i] = total.get(i);
            const double density = compositeDensity(m, dpr);
            const DeviceRect device = snapOutset(chunk.bounds, density);
            const bool eligible = fitsTier(device) && backdrop.valid;
            if (chunk.raster && (!eligible || !chunk.rasterKey.matches(backdrop) ||
                                 chunk.rasterDensity != density)) {
                releaseRaster(chunk);
                chunk.stableReplays = 0;
            }
            const SkIRect rasterPixels = backdrop.pixels(chunk.bounds.left, chunk.bounds.top,
                                                         chunk.bounds.right, chunk.bounds.bottom);
            const double rasterBytes = rasterPixels.width() * rasterPixels.height() * 4;
            if (eligible && !chunk.raster &&
                ledger.bytes + rasterBytes <= params.maxTotalBytes) {
                chunk.stableReplays = params.stableReplays;
                needsPromotion = true;
                rasterDensity = density;
            }
            if (chunk.raster && !noBlit) {
                peach_backdrop::blit(canvas, chunk.raster.get(), chunk.rasterPixels);
                running.counts[kRealizeRasterBlits]++;
                drewRaster = true;
            }
        }
        if (!drewRaster) drawPicture(canvas, chunk, x, y);
        if (needsPromotion && promoteRaster(chunk, canvas, rasterDensity, backdrop)) {
            running.counts[kRealizePromotions]++;
        }
    }
    return result;
}

}  // namespace peach_host

#endif  // PEACH_PAINT_HOST_COMPOSITE_H_

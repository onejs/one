#include "walk_internal.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_backdrop {

struct OutputVersion {
    double own = 0;
    double native = 0;
    double subtree = 0;
};
std::vector<OutputVersion> outputVersions;
double outputVersion = 0;

double currentOutputVersion() { return outputVersion; }

double ownOutputVersion(int slot) {
    return static_cast<size_t>(slot) < outputVersions.size() ? outputVersions[slot].own : 0;
}

void invalidate(int slot, bool native) {
    using namespace peach_scene;
    if (!paintInvalidationActive || slot < 0 || !scene_integers) return;
    const bool batched = retainedBatchDepth > 0;
    const double version = batched ? batchOutputVersion : ++outputVersion;
    if (slot >= static_cast<int>(outputVersions.size()))
        outputVersions.resize(slot + 1);
    outputVersions[slot].own = version;
    if (native) outputVersions[slot].native = version;
    for (int current = slot; current >= 0; current = ints(current)[kParent]) {
        if (current >= static_cast<int>(outputVersions.size()))
            outputVersions.resize(current + 1);
        if (batched && outputVersions[current].subtree == version) break;
        outputVersions[current].subtree = version;
    }
}

extern "C" void peach_scene_bookkeeping_batch(int begin);
extern uint64_t nextSubtreeDataGen;
extern uint64_t batchSubtreeDataGen;

extern "C" void peach_scene_retained_batch(int begin) {
    if (begin) {
        if (++retainedBatchDepth == 1) {
            batchExtentSerial = ++extentParameterSerial;
            batchRetainedRevision = ++retainedRevision;
            batchOutputVersion = ++outputVersion;
            batchSubtreeDataGen = ++nextSubtreeDataGen;
            peach_scene_bookkeeping_batch(1);
        }
    } else if (retainedBatchDepth > 0) {
        if (--retainedBatchDepth == 0) peach_scene_bookkeeping_batch(0);
    }
}

// a slot's native own-paint lanes, without the subtree and memo stamps, and a
// version that moves whenever a check finds them changed. a walk checks a slot
// once for all its proofs: it paints a slot before any proof that reads it, so
// a write later in the walk changes no pixel the walk has painted. outside a
// walk every read checks
// lanes compare bitwise, so a NaN lane that holds still reads unchanged
struct OwnSceneLanes {
    int32_t ints[peach_scene::kI32Stride];
    double doubles[peach_scene::kF64Stride];
    float floats[peach_scene::kF32Stride];
    double version = 0;
    uint64_t checked = 0;
};
// each slot's index into the pool, plus one
std::vector<uint32_t> ownSceneIndex;
std::vector<OwnSceneLanes> ownScenePool;
double ownSceneVersion = 0;

void beginWalk() { walkEpoch++; }

inline bool takeLanes(int32_t* held, const int32_t* lanes, int from, int to) {
    bool same = true;
    for (int k = from; k < to; ++k) {
        if (held[k] != lanes[k]) {
            held[k] = lanes[k];
            same = false;
        }
    }
    return same;
}

inline bool takeLanes(float* held, const float* lanes, int from, int to) {
    bool same = true;
    for (int k = from; k < to; ++k) {
        uint32_t a, b;
        std::memcpy(&a, held + k, sizeof(a));
        std::memcpy(&b, lanes + k, sizeof(b));
        if (a != b) {
            held[k] = lanes[k];
            same = false;
        }
    }
    return same;
}

inline bool takeLanes(double* held, const double* lanes, int from, int to) {
    bool same = true;
    for (int k = from; k < to; ++k) {
        uint64_t a, b;
        std::memcpy(&a, held + k, sizeof(a));
        std::memcpy(&b, lanes + k, sizeof(b));
        if (a != b) {
            held[k] = lanes[k];
            same = false;
        }
    }
    return same;
}

double ownSceneLaneVersion(int slot) {
    using namespace peach_scene;
    if (ownSceneIndex.size() <= static_cast<size_t>(slot)) ownSceneIndex.resize(slot + 1);
    if (!ownSceneIndex[slot]) {
        ownScenePool.emplace_back();
        ownSceneIndex[slot] = ownScenePool.size();
    }
    OwnSceneLanes& own = ownScenePool[ownSceneIndex[slot] - 1];
    if (retainedWalk && own.checked == walkEpoch) return own.version;
    own.checked = walkEpoch;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    const float* f = floats(slot);
    // kJsBoundaryDirty flips when any descendant moves (boundary chunk revisions track output);
    // kLayoutTransform is a paintExtent layoutMatrix memo flag not read by the paint walk.
    const int32_t maskedFlags = i[kFlags] & ~(kJsBoundaryDirty | kLayoutTransform);
    const bool flagsSame = own.ints[kFlags] == maskedFlags;
    if (!flagsSame) own.ints[kFlags] = maskedFlags;
    // & keeps every range copied after the first difference.
    // skip authored animation inputs (kMotionRadii..kMotionZ) never read by paint,
    // and gate transform, presented-box, border, and glass-motion ranges on the
    // node's own flags/bits (which are compared unconditionally above).
    const int32_t bits = i[kPaintBits];
    bool same = (own.version != 0) &
                flagsSame &
                takeLanes(own.ints, i, 0, kFlags) &
                takeLanes(own.ints, i, kFlags + 1, kFirstChild) &
                takeLanes(own.ints, i, kNextSibling + 1, kI32Stride) &
                takeLanes(own.doubles, d, 0, kOriginX) &
                takeLanes(own.doubles, d, kOpacity, kSubGen) &
                takeLanes(own.doubles, d, kRadii, kBorderWidths) &
                takeLanes(own.doubles, d, kFillShape, kPaintInputStamp) &
                takeLanes(own.doubles, d, kMotionFilterBlur, kF64Stride) &
                takeLanes(own.floats, f, 0, kBorderColors);
    if (maskedFlags & (kTransform | kTransformStyle | kTransformUnbounded)) {
        same &= takeLanes(own.doubles, d, kOriginX, kOpacity) &
                takeLanes(own.doubles, d, kMatrix, kPresentedX);
    }
    if (maskedFlags & kPresentedBox)
        same &= takeLanes(own.doubles, d, kPresentedX, kKindStamp);
    if (bits & (kPaintBorder | kPaintClip))
        same &= takeLanes(own.doubles, d, kBorderWidths, kBoundsGen);
    if (bits & kPaintBorder)
        same &= takeLanes(own.floats, f, kBorderColors, kF32Stride);
    if (bits & kPaintGlass)
        same &= takeLanes(own.doubles, d, kGlassMotionSpeed, kMotionRadii);
    if (!same) own.version = ++ownSceneVersion;
    return own.version;
}

void appendOwnScene(int slot, std::vector<double>& inputs) {
    inputs.push_back(ownSceneLaneVersion(slot));
}

// a stacking host orders its hoisted members exactly as the walk paints them,
// offset by the flattened views between (entryOrigin). append those views and
// return the host
int appendHoistPath(int slot, std::vector<double>& inputs) {
    using namespace peach_scene;
    const int projected = peach_paint::cssPaintParent(slot);
    int host = ints(slot)[kParent];
    for (; host >= 0 && (projected >= 0 ? host != projected : !(ints(host)[kFlags] & kHoistHost));
         host = ints(host)[kParent]) {
        inputs.push_back(host);
        appendOwnScene(host, inputs);
    }
    return host;
}

// destination pixels depend on the owner's subtree, ancestor own paint and
// preceding siblings in the same order the walk paints. later siblings do
// not invalidate them. each node's prefix gets a monotonic exact contentId
// bumped only when its parent chain or any preceding sibling tuple changes,
// turning sibling scans and key comparisons from O(K^2) into O(1) without
// hash collisions.
inline bool sameDepDouble(double a, double b) {
    return a == b || (std::isnan(a) && std::isnan(b));
}

struct DepPrefix {
    uint64_t epoch = 0;
    double outVer = -1;
    double clock0 = -1;
    double clock1 = -1;
    bool ok = false;
    uint64_t contentId = 0;
    int chainParent = -2;
    uint64_t chainEpoch = 0;
    double chainOutVer = -1;
    double chainClock0 = -1;
    double chainClock1 = -1;
    int prevChainParent = -2;
    uint64_t prevBeforeId = 0;
    uint64_t beforeId = 0;
    uint64_t prevAfterBeforeId = 0;
    double prevSibSubGen = NAN;
    double prevSibBoundsGen = NAN;
    double prevSibOutSubtree = NAN;
    uint64_t afterId = 0;
    uint64_t prevHoistBeforeId = 0;
    std::vector<double> prevHoist;
};

struct DepParentChain {
    uint64_t epoch = 0;
    double outVer = -1;
    double clock0 = -1;
    double clock1 = -1;
    bool ok = false;
    uint64_t ownId = 0;
    uint64_t prevUpId = 0;
    double prevOwnVer = NAN;
    double prevOwnScene = NAN;
};

uint64_t nextDepContentId = 1;
std::vector<std::unique_ptr<DepPrefix>> depPrefixes;
std::vector<std::unique_ptr<DepParentChain>> depParentChains;

inline DepPrefix& ensureDepPrefix(int slot) {
    if (static_cast<size_t>(slot) >= depPrefixes.size())
        depPrefixes.resize(static_cast<size_t>(slot) + 1);
    auto& entryPtr = depPrefixes[slot];
    if (!entryPtr) entryPtr = std::make_unique<DepPrefix>();
    return *entryPtr;
}

inline DepParentChain& ensureDepParentChain(int slot) {
    if (static_cast<size_t>(slot) >= depParentChains.size())
        depParentChains.resize(static_cast<size_t>(slot) + 1);
    auto& entryPtr = depParentChains[slot];
    if (!entryPtr) entryPtr = std::make_unique<DepParentChain>();
    return *entryPtr;
}

inline void appendSubtreeDep(int at, std::vector<double>& inputs) {
    using namespace peach_scene;
    inputs.push_back(at);
    inputs.push_back(doubles(at)[kSubGen]);
    inputs.push_back(doubles(at)[kBoundsGen]);
    inputs.push_back(at < static_cast<int>(outputVersions.size())
                             ? outputVersions[at].subtree : 0);
}

const DepPrefix* ancestorDepPrefix(int slot, double clock0, double clock1);

bool updateParentDepChain(int parent, double clock0, double clock1) {
    using namespace peach_scene;
    DepParentChain& pc = ensureDepParentChain(parent);
    if (pc.epoch == walkEpoch && pc.outVer == outputVersion &&
        pc.clock0 == clock0 && pc.clock1 == clock1)
        return pc.ok;
    const DepPrefix* up = ancestorDepPrefix(parent, clock0, clock1);
    if (!up || !up->ok) {
        pc.ok = false;
        pc.epoch = walkEpoch;
        pc.outVer = outputVersion;
        pc.clock0 = clock0;
        pc.clock1 = clock1;
        return false;
    }
    const double ownVer = parent < static_cast<int>(outputVersions.size())
            ? outputVersions[parent].own : 0;
    const double ownScene = ownSceneLaneVersion(parent);
    if (pc.ownId == 0 || pc.prevUpId != up->contentId ||
        !sameDepDouble(pc.prevOwnVer, ownVer) || !sameDepDouble(pc.prevOwnScene, ownScene)) {
        pc.prevUpId = up->contentId;
        pc.prevOwnVer = ownVer;
        pc.prevOwnScene = ownScene;
        pc.ownId = ++nextDepContentId;
    }
    const auto& siblings = resolveChildOrder(parent);
    uint64_t running = pc.ownId;
    const size_t outSize = outputVersions.size();
    for (int32_t sib : siblings) {
        DepPrefix& sp = ensureDepPrefix(sib);
        sp.chainParent = parent;
        sp.chainEpoch = walkEpoch;
        sp.chainOutVer = outputVersion;
        sp.chainClock0 = clock0;
        sp.chainClock1 = clock1;
        if (sp.beforeId == 0 || sp.prevChainParent != parent || sp.prevBeforeId != running) {
            sp.prevChainParent = parent;
            sp.prevBeforeId = running;
            sp.beforeId = ++nextDepContentId;
        }
        const double* sd = doubles(sib);
        const double subGen = sd[kSubGen];
        const double boundsGen = sd[kBoundsGen];
        const double outSub = static_cast<size_t>(sib) < outSize ? outputVersions[sib].subtree : 0;
        if (sp.afterId == 0 || sp.prevAfterBeforeId != sp.beforeId ||
            !sameDepDouble(sp.prevSibSubGen, subGen) ||
            !sameDepDouble(sp.prevSibBoundsGen, boundsGen) ||
            !sameDepDouble(sp.prevSibOutSubtree, outSub)) {
            sp.prevAfterBeforeId = sp.beforeId;
            sp.prevSibSubGen = subGen;
            sp.prevSibBoundsGen = boundsGen;
            sp.prevSibOutSubtree = outSub;
            sp.afterId = ++nextDepContentId;
        }
        running = sp.afterId;
    }
    pc.ok = true;
    pc.epoch = walkEpoch;
    pc.outVer = outputVersion;
    pc.clock0 = clock0;
    pc.clock1 = clock1;
    return true;
}

const DepPrefix* ancestorDepPrefix(int slot, double clock0, double clock1) {
    using namespace peach_scene;
    DepPrefix& out = ensureDepPrefix(slot);
    if (out.epoch == walkEpoch && out.outVer == outputVersion &&
        out.clock0 == clock0 && out.clock1 == clock1)
        return &out;
    out.ok = false;
    int parent = ints(slot)[kParent];
    if (parent < 0) {
        out.ok = true;
        out.contentId = 1;
        out.epoch = walkEpoch;
        out.outVer = outputVersion;
        out.clock0 = clock0;
        out.clock1 = clock1;
        return &out;
    }
    const bool hoisted = (ints(slot)[kFlags] & kHoisted) != 0;
    std::vector<double> hoistBuf;
    if (hoisted) {
        parent = appendHoistPath(slot, hoistBuf);
        if (parent < 0) {
            out.epoch = walkEpoch;
            out.outVer = outputVersion;
            out.clock0 = clock0;
            out.clock1 = clock1;
            return &out;
        }
    }
    if (!updateParentDepChain(parent, clock0, clock1) ||
        out.chainParent != parent || out.chainEpoch != walkEpoch ||
        out.chainOutVer != outputVersion || out.chainClock0 != clock0 ||
        out.chainClock1 != clock1) {
        out.epoch = walkEpoch;
        out.outVer = outputVersion;
        out.clock0 = clock0;
        out.clock1 = clock1;
        return &out;
    }
    if (!hoisted) {
        out.contentId = out.beforeId;
        if (out.prevHoistBeforeId != 0) {
            out.prevHoistBeforeId = 0;
            out.prevHoist.clear();
        }
    } else if (out.contentId == 0 || out.prevHoistBeforeId != out.beforeId ||
               out.prevHoist != hoistBuf) {
        out.prevHoistBeforeId = out.beforeId;
        out.prevHoist = std::move(hoistBuf);
        out.contentId = ++nextDepContentId;
    }
    out.ok = true;
    out.epoch = walkEpoch;
    out.outVer = outputVersion;
    out.clock0 = clock0;
    out.clock1 = clock1;
    return &out;
}

bool dependencies(int slot, std::vector<double>& inputs) {
    using namespace peach_scene;
    paintInvalidationActive = true;
    if (slot < 0 || !scene_integers || !scene_doubles || !scene_floats) return false;
    if (retainedWalk) {
        const double* clock = peach_scene_bookkeeping_clock();
        const double clock0 = clock ? clock[0] : -1;
        const double clock1 = clock ? clock[1] : -1;
        const DepPrefix* prefix = ancestorDepPrefix(slot, clock0, clock1);
        if (!prefix || !prefix->ok) return false;
        inputs.reserve(inputs.size() + 5);
        appendSubtreeDep(slot, inputs);
        inputs.push_back(static_cast<double>(prefix->contentId));
        return true;
    }
    inputs.reserve(inputs.size() + 256);
    appendSubtreeDep(slot, inputs);
    for (int child = slot, parent = ints(child)[kParent]; parent >= 0;
         child = parent, parent = ints(child)[kParent]) {
        if ((ints(child)[kFlags] & kHoisted) && (parent = appendHoistPath(child, inputs)) < 0)
            return false;
        inputs.push_back(parent);
        inputs.push_back(parent < static_cast<int>(outputVersions.size())
                                 ? outputVersions[parent].own : 0);
        appendOwnScene(parent, inputs);
        const auto& siblings = resolveChildOrder(parent);
        bool found = false;
        for (int32_t sibling : siblings) {
            if (sibling == child) { found = true; break; }
            appendSubtreeDep(sibling, inputs);
        }
        if (!found) return false;
    }
    return true;
}

bool missesCrop(const peach_damage::Damage& bounds, const peach_damage::Damage& crop) {
    const double pad = 1 / std::max(0.001, retainedWalk->dpr);
    return bounds.none || (!bounds.full &&
           (bounds.right + pad <= crop.left || bounds.left - pad >= crop.right ||
            bounds.bottom + pad <= crop.top || bounds.top - pad >= crop.bottom));
}

enum class OriginState : uint8_t { Unknown, Impure, Pure, Affine, Full };
struct CaptureOrigin {
    OriginState state = OriginState::Unknown;
    double a = 1;
    double b = 0;
    double tx = 0;
    double c = 0;
    double d = 1;
    double ty = 0;
};

inline bool finiteOrigin(const CaptureOrigin& o) {
    if (o.state == OriginState::Pure) return std::isfinite(o.tx) && std::isfinite(o.ty);
    if (o.state == OriginState::Affine)
        return std::isfinite(o.a) && std::isfinite(o.b) && std::isfinite(o.tx) &&
               std::isfinite(o.c) && std::isfinite(o.d) && std::isfinite(o.ty);
    return true;
}

CaptureOrigin computeParentOrigin(int parent, bool ownBox = false) {
    using namespace peach_scene;
    CaptureOrigin out{OriginState::Pure};
    for (int cur = parent; cur >= 0; cur = ints(cur)[kParent]) {
        const int flags = ints(cur)[kFlags];
        const double* lanes = doubles(cur);
        if ((flags & kTransformUnbounded) && !(flags & kTransform))
            return {OriginState::Full};
        const bool contents = !ownBox || cur != parent;
        const double zoom = contents && lanes[kZoomScale] > 0 ? lanes[kZoomScale] : 1.0;
        const double sx = contents ? lanes[kScrollX] : 0;
        const double sy = contents ? lanes[kScrollY] : 0;
        if (out.state == OriginState::Pure && zoom == 1.0) {
            out.tx -= sx;
            out.ty -= sy;
        } else {
            out.state = OriginState::Affine;
            out.a *= zoom;
            out.b *= zoom;
            out.tx = out.tx * zoom - sx;
            out.c *= zoom;
            out.d *= zoom;
            out.ty = out.ty * zoom - sy;
        }
        if (flags & kTransform) {
            double local[9];
            const double* lm = localPaintMatrix(cur, local);
            if (lm[6] != 0 || lm[7] != 0 || lm[8] != 1) return {OriginState::Impure};
            if (out.state == OriginState::Pure && lm[0] == 1 && lm[1] == 0 && lm[3] == 0 &&
                lm[4] == 1) {
                out.tx += lm[2];
                out.ty += lm[5];
            } else {
                out.state = OriginState::Affine;
                const double na = lm[0] * out.a + lm[1] * out.c;
                const double nb = lm[0] * out.b + lm[1] * out.d;
                const double ntx = lm[0] * out.tx + lm[1] * out.ty + lm[2];
                const double nc = lm[3] * out.a + lm[4] * out.c;
                const double nd = lm[3] * out.b + lm[4] * out.d;
                const double nty = lm[3] * out.tx + lm[4] * out.ty + lm[5];
                out.a = na;
                out.b = nb;
                out.tx = ntx;
                out.c = nc;
                out.d = nd;
                out.ty = nty;
            }
        }
        const bool posed = (flags & kPresentedBox) != 0;
        out.tx += lanes[posed ? kPresentedX : kX];
        out.ty += lanes[posed ? kPresentedY : kY];
        if (flags & kPortalView) break;
    }
    return finiteOrigin(out) ? out : CaptureOrigin{OriginState::Impure};
}

std::optional<peach_scene::ScreenPoint> sourcePortalOffset(int portal, int source) {
    using namespace peach_paint;
    const auto& x = paintStyleValue(portal, "_portalSourceAnchorX");
    const auto& y = paintStyleValue(portal, "_portalSourceAnchorY");
    if (x.kind != kNumber || y.kind != kNumber) return std::nullopt;

    const auto from = computeParentOrigin(source, true);
    const auto to = computeParentOrigin(portal, true);
    if ((from.state != OriginState::Pure && from.state != OriginState::Affine) ||
        (to.state != OriginState::Pure && to.state != OriginState::Affine))
        return std::nullopt;

    const auto* bounds = doubles(source);
    const bool posed = (ints(source)[kFlags] & kPresentedBox) != 0;
    const double ax = x.number * bounds[posed ? kPresentedWidth : kWidth];
    const double ay = y.number * bounds[posed ? kPresentedHeight : kHeight];
    const double matrix[] = {to.a, to.b, to.tx, to.c, to.d, to.ty, 0, 0, 1};
    const auto local = peach_scene::unprojectPoint(matrix, from.a * ax + from.b * ay + from.tx,
                                                   from.c * ax + from.d * ay + from.ty);
    if (!std::isfinite(local.x) || !std::isfinite(local.y)) return std::nullopt;
    return peach_scene::ScreenPoint{local.x - ax, local.y - ay};
}

inline peach_damage::Damage captureVisualDamage(int slot, double left, double top, double right,
                                                double bottom, const CaptureOrigin& slotOrigin) {
    if (!(right > left && bottom > top)) return peach_damage::kNoDamage;
    if (slotOrigin.state == OriginState::Full) return peach_damage::kFullDamage;
    if (slotOrigin.state == OriginState::Pure) {
        const double l = slotOrigin.tx + left;
        const double t = slotOrigin.ty + top;
        const double r = slotOrigin.tx + right;
        const double b = slotOrigin.ty + bottom;
        if (!std::isfinite(l) || !std::isfinite(t) || !std::isfinite(r) || !std::isfinite(b))
            return peach_damage::kFullDamage;
        return peach_damage::Damage{l, t, r, b, false, false};
    }
    if (slotOrigin.state == OriginState::Affine) {
        if (slotOrigin.b == 0 && slotOrigin.c == 0) {
            const double x0 = slotOrigin.a * left + slotOrigin.tx;
            const double x1 = slotOrigin.a * right + slotOrigin.tx;
            const double y0 = slotOrigin.d * top + slotOrigin.ty;
            const double y1 = slotOrigin.d * bottom + slotOrigin.ty;
            if (!std::isfinite(x0) || !std::isfinite(x1) || !std::isfinite(y0) ||
                !std::isfinite(y1))
                return peach_damage::kFullDamage;
            return peach_damage::Damage{std::min(x0, x1), std::min(y0, y1), std::max(x0, x1),
                                        std::max(y0, y1), false, false};
        }
        const double x0 = slotOrigin.a * left + slotOrigin.b * top + slotOrigin.tx;
        const double y0 = slotOrigin.c * left + slotOrigin.d * top + slotOrigin.ty;
        const double x1 = slotOrigin.a * right + slotOrigin.b * top + slotOrigin.tx;
        const double y1 = slotOrigin.c * right + slotOrigin.d * top + slotOrigin.ty;
        const double x2 = slotOrigin.a * left + slotOrigin.b * bottom + slotOrigin.tx;
        const double y2 = slotOrigin.c * left + slotOrigin.d * bottom + slotOrigin.ty;
        const double x3 = slotOrigin.a * right + slotOrigin.b * bottom + slotOrigin.tx;
        const double y3 = slotOrigin.c * right + slotOrigin.d * bottom + slotOrigin.ty;
        if (!std::isfinite(x0) || !std::isfinite(y0) || !std::isfinite(x1) || !std::isfinite(y1) ||
            !std::isfinite(x2) || !std::isfinite(y2) || !std::isfinite(x3) || !std::isfinite(y3))
            return peach_damage::kFullDamage;
        return peach_damage::Damage{std::min(std::min(x0, x1), std::min(x2, x3)),
                                    std::min(std::min(y0, y1), std::min(y2, y3)),
                                    std::max(std::max(x0, x1), std::max(x2, x3)),
                                    std::max(std::max(y0, y1), std::max(y2, y3)), false, false};
    }
    return peach_scene::visualDamage(slot, left, top, right, bottom, false);
}

struct DepHasher {
    uint64_t h0 = 0x243f6a8885a308d3ULL;
    uint64_t h1 = 0x13198a2e03707344ULL;
    uint64_t count = 0;

    static inline uint64_t mix64(uint64_t x) {
        x ^= x >> 30;
        x *= 0xbf58476d1ce4e5b9ULL;
        x ^= x >> 27;
        x *= 0x94d049bb133111ebULL;
        x ^= x >> 31;
        return x;
    }

    inline void feedU64(uint64_t v) {
        h0 = (h0 ^ v) * 0x9e3779b97f4a7c15ULL;
        h0 ^= h0 >> 32;
        h1 = (h1 ^ (v + 0xbf58476d1ce4e5b9ULL)) * 0x94d049bb133111ebULL;
        h1 ^= h1 >> 29;
        ++count;
    }

    inline void feedInt(int64_t v) { feedU64(static_cast<uint64_t>(v)); }

    inline void feedDouble(double v) {
        uint64_t bits = 0x7ff8000000000000ULL;
        if (!std::isnan(v)) std::memcpy(&bits, &v, sizeof(bits));
        feedU64(bits);
    }

    inline void finish(uint64_t& out0, uint64_t& out1) const {
        out0 = mix64(h0 ^ count);
        out1 = mix64(h1 ^ (count * 0x9e3779b97f4a7c15ULL));
    }
};

struct CaptureCrop {
    peach_damage::Damage rect;
    double pad = 1.0;
    double padL = 0.0, padT = 0.0, padR = 0.0, padB = 0.0;
    double insetL = 0.0, insetT = 0.0, insetR = 0.0, insetB = 0.0;

    static CaptureCrop make(const peach_damage::Damage& r, double pad) {
        return {r, pad, r.left - pad, r.top - pad, r.right + pad, r.bottom + pad,
                r.left + pad, r.top + pad, r.right - pad, r.bottom - pad};
    }
};

// use the same intrinsic ink and presented geometry as damage and culling.
bool captureOutside(int slot, int flags, int kind, int bits, const peach_damage::Damage& crop,
                    bool boxHitsCrop, double w, double h, const CaptureOrigin& slotOrigin,
                    double ancestors) {
    using namespace peach_scene;
    if (boxHitsCrop && w > 0 && h > 0 && !(flags & kDisplayContents) && kind != kKindSkip &&
        (bits & (kPaintFill | kPaintGradient | kPaintBorder)) &&
        !(peach_paint::nodeFacts(slot).flags & peach_paint::kNodeHidden))
        return false;
    if (!boxHitsCrop && w >= 1 && h >= 1 && kind == kKindBox &&
        !(flags & (kDamageOutsets | kTextNode | kTransformUnbounded | kSourceLayerProjection |
                   kDisplayContents | kPresentedBox)) &&
        !(bits & (kPaintShadow | kPaintOutline | kPaintGlass | kPaintMaterial)) &&
        peach_paint::nodeFacts(slot).kind == peach_paint::kKindViewField &&
        !(peach_paint::nodeFacts(slot).flags & peach_paint::kNodeTextInput) &&
        peach_scene::textSize(slot) == 0 && !glassPrograms.hasRectangle(slot) &&
        !filterRecord(slot))
        return true;
    const auto& record = intrinsicPaintExtent(slot, w, h, false, ancestors);
    if (record.flags & (kPaintExtentUnknown | kPaintExtentFilter | kPaintExtentMirror))
        return false;
    if (record.flags & kPaintExtentSkip) return true;
    const double* p = record.parameters;
    if (p[13] != 0) {
        if (boxHitsCrop && w > 0 && h > 0 &&
            p[8] >= 0 && p[9] >= 0 && p[10] >= 0 && p[11] >= 0 && p[12] >= 0)
            return false;
    } else if ((p[0] >= p[2] || p[1] >= p[3]) &&
               !glassPrograms.hasRectangle(slot)) {
        return true;
    }
    const auto ink = placePaintExtent(record, slot, 0, 0, w, h, true, false, false, false, ancestors);
    if (!ink.known) return false;
    if (ink.left >= ink.right || ink.top >= ink.bottom) return true;
    if (boxHitsCrop && ink.left <= 0 && ink.top <= 0 && ink.right >= w && ink.bottom >= h)
        return false;
    return missesCrop(captureVisualDamage(slot, ink.left, ink.top, ink.right, ink.bottom, slotOrigin),
                      crop);
}

void captureOwn(int slot, std::vector<double>& inputs, bool skipOwnVersion = false) {
    using namespace peach_scene;
    inputs.push_back(slot);
    appendOwnScene(slot, inputs);
    // motion raster selection can change pixels without a scene lane write.
    const bool hasRetained = slot >= 0 && static_cast<size_t>(slot) < retainedPaints.size() &&
                             !retainedPaints[slot].empty();
    inputs.push_back(hasRetained ? retainedPaints[slot].size() : 0);
    if (hasRetained)
        for (const auto& record : retainedPaints[slot])
            inputs.push_back(backings.revision(record->picture));
    const auto* host = slotHost(slot);
    inputs.push_back(host ? host->chunks.size() : 0);
    if (host)
        for (const auto& chunk : host->chunks)
            inputs.push_back(backings.revision(chunk.picture));
    // host chunk replacement can come from any descendant. native records
    // have their own retained invalidation, including side records.
    const int kind = ints(slot)[kPaintKind];
    inputs.push_back(skipOwnVersion ? 0
                     : slot < static_cast<int>(outputVersions.size())
                             ? kind == kKindBox || kind == kKindHost
                                       ? outputVersions[slot].native : outputVersions[slot].own
                             : 0);
}

void hashOwn(int slot, DepHasher& out, bool skipOwnVersion = false) {
    using namespace peach_scene;
    out.feedInt(slot);
    out.feedDouble(ownSceneLaneVersion(slot));
    const bool hasRetained = slot >= 0 && static_cast<size_t>(slot) < retainedPaints.size() &&
                             !retainedPaints[slot].empty();
    out.feedU64(hasRetained ? retainedPaints[slot].size() : 0);
    if (hasRetained)
        for (const auto& record : retainedPaints[slot])
            out.feedU64(backings.revision(record->picture));
    const auto* host = slotHost(slot);
    out.feedU64(host ? host->chunks.size() : 0);
    if (host)
        for (const auto& chunk : host->chunks)
            out.feedU64(backings.revision(chunk.picture));
    const int kind = ints(slot)[kPaintKind];
    out.feedDouble(skipOwnVersion ? 0
                   : slot < static_cast<int>(outputVersions.size())
                           ? kind == kKindBox || kind == kKindHost
                                     ? outputVersions[slot].native : outputVersions[slot].own
                           : 0);
}

int hashHoistPath(int slot, DepHasher& out) {
    using namespace peach_scene;
    const int projected = peach_paint::cssPaintParent(slot);
    int host = ints(slot)[kParent];
    for (; host >= 0 && (projected >= 0 ? host != projected : !(ints(host)[kFlags] & kHoistHost));
         host = ints(host)[kParent]) {
        out.feedInt(host);
        out.feedDouble(ownSceneLaneVersion(host));
    }
    return host;
}

bool hashDependencies(int slot, DepHasher& out) {
    using namespace peach_scene;
    paintInvalidationActive = true;
    if (slot < 0 || !scene_integers || !scene_doubles || !scene_floats) return false;
    const double* clock = peach_scene_bookkeeping_clock();
    const double clock0 = clock ? clock[0] : -1;
    const double clock1 = clock ? clock[1] : -1;
    const DepPrefix* prefix = ancestorDepPrefix(slot, clock0, clock1);
    if (!prefix || !prefix->ok) return false;
    out.feedInt(slot);
    out.feedDouble(doubles(slot)[kSubGen]);
    out.feedDouble(doubles(slot)[kBoundsGen]);
    out.feedDouble(slot < static_cast<int>(outputVersions.size())
                           ? outputVersions[slot].subtree : 0);
    out.feedU64(prefix->contentId);
    return true;
}

bool hashVariableBlurOutput(int slot, DepHasher& out) {
    using namespace peach_scene;
    SkSurface* surface = glassPrograms.surface();
    const MaterialRecord* mat = materialRecord(slot);
    if (!surface || !mat) return false;
    const MaterialRecord& m = *mat;
    if (m.cssBackdrop || m.captureOnly || !(m.flags & kMaterialVariable) ||
        (m.flags & (kMaterialCapture | kMaterialBlur)))
        return false;
    if (!m.group.empty()) {
        const auto surfIt = backdropGroups.find(surface);
        if (surfIt == backdropGroups.end()) return false;
        const auto grpIt = surfIt->second.find(m.group);
        if (grpIt == surfIt->second.end() || !grpIt->second.image) return false;
        const auto& cap = grpIt->second;
        out.feedInt(-4);
        hashOwn(slot, out);
        out.feedU64(cap.image->uniqueID());
        out.feedDouble(cap.left);
        out.feedDouble(cap.top);
        out.feedDouble(cap.right);
        out.feedDouble(cap.bottom);
        return true;
    }
    const auto drawn = frameVariableBlurImages.find(slot);
    if (drawn == frameVariableBlurImages.end()) return false;
    out.feedInt(-4);
    hashOwn(slot, out);
    out.feedU64(drawn->second);
    return true;
}

bool hashMaterialOutput(int slot, DepHasher& out) {
    using namespace peach_scene;
    if (!materialRecord(slot)) return false;
    const auto drawn = frameMaterialImages.find(slot);
    if (drawn == frameMaterialImages.end()) return false;
    out.feedInt(-8);
    hashOwn(slot, out);
    out.feedU64(drawn->second);
    return true;
}

template <typename Fn>
inline bool forEachCaptureChild(int slot, int flags, Fn&& fn) {
    using namespace peach_scene;
    if (!(flags & kHoistHost)) {
        const int first = ints(slot)[kFirstChild];
        if (first < 0) return true;
        if (ints(first)[kNextSibling] < 0) {
            if (ints(first)[kTextRole] != kTextFragment && !(ints(first)[kFlags] & kHoisted))
                return fn(first);
            return true;
        }
    }
    const auto& children = resolveChildOrder(slot);
    for (int32_t child : children) {
        if (!fn(child)) return false;
    }
    return true;
}

inline bool originEquals(const CaptureOrigin& a, const CaptureOrigin& b) {
    if (a.state != b.state) return false;
    if (a.state == OriginState::Pure) return a.tx == b.tx && a.ty == b.ty;
    if (a.state == OriginState::Affine)
        return a.a == b.a && a.b == b.b && a.tx == b.tx &&
               a.c == b.c && a.d == b.d && a.ty == b.ty;
    return true;
}

CaptureOrigin advanceOriginStep(CaptureOrigin base, int at) {
    using namespace peach_scene;
    const int flags = ints(at)[kFlags];
    const double* lanes = doubles(at);
    if ((flags & kTransformUnbounded) && !(flags & kTransform))
        return {OriginState::Full};
    if (flags & kPortalView) base = {OriginState::Pure};
    if (base.state == OriginState::Full || base.state == OriginState::Impure) return base;
    const bool posed = (flags & kPresentedBox) != 0;
    const double sx = lanes[posed ? kPresentedX : kX];
    const double sy = lanes[posed ? kPresentedY : kY];
    CaptureOrigin slotO;
    if (base.state == OriginState::Pure) {
        slotO = {OriginState::Pure, 1, 0, base.tx + sx, 0, 1, base.ty + sy};
    } else {
        slotO = {OriginState::Affine, base.a, base.b, base.a * sx + base.b * sy + base.tx,
                 base.c, base.d, base.c * sx + base.d * sy + base.ty};
    }
    if (flags & kTransform) {
        double local[9];
        const double* lm = localPaintMatrix(at, local);
        if (lm[6] != 0 || lm[7] != 0 || lm[8] != 1) return {OriginState::Impure};
        if (slotO.state == OriginState::Pure && lm[0] == 1 && lm[1] == 0 && lm[3] == 0 &&
            lm[4] == 1) {
            slotO.tx += lm[2];
            slotO.ty += lm[5];
        } else {
            const double oa = slotO.a, ob = slotO.b, otx = slotO.tx;
            const double oc = slotO.c, od = slotO.d, oty = slotO.ty;
            slotO = {OriginState::Affine,
                     oa * lm[0] + ob * lm[3], oa * lm[1] + ob * lm[4], oa * lm[2] + ob * lm[5] + otx,
                     oc * lm[0] + od * lm[3], oc * lm[1] + od * lm[4], oc * lm[2] + od * lm[5] + oty};
        }
    }
    if (!finiteOrigin(slotO)) return {OriginState::Impure};
    const double zoom = lanes[kZoomScale] > 0 ? lanes[kZoomScale] : 1.0;
    const double scx = lanes[kScrollX];
    const double scy = lanes[kScrollY];
    CaptureOrigin childO;
    if (slotO.state == OriginState::Pure && zoom == 1.0) {
        childO = {OriginState::Pure, 1, 0, slotO.tx - scx, 0, 1, slotO.ty - scy};
    } else {
        childO = {OriginState::Affine, slotO.a * zoom, slotO.b * zoom,
                  slotO.tx - slotO.a * scx - slotO.b * scy,
                  slotO.c * zoom, slotO.d * zoom,
                  slotO.ty - slotO.c * scx - slotO.d * scy};
    }
    return finiteOrigin(childO) ? childO : CaptureOrigin{OriginState::Impure};
}

CaptureOrigin hoistedChildOrigin(int host, int child, double hostChildAncestors,
                                 const CaptureOrigin& hostChildOrigin, double& outGeneration) {
    using namespace peach_scene;
    outGeneration = NAN;
    if ((ints(child)[kFlags] & kPortalView) ||
        (hostChildOrigin.state != OriginState::Pure &&
         hostChildOrigin.state != OriginState::Affine))
        return CaptureOrigin{};
    int path[32];
    int len = 0;
    int a = ints(child)[kParent];
    while (a >= 0 && a != host) {
        if (len >= 32) return CaptureOrigin{};
        path[len++] = a;
        a = ints(a)[kParent];
    }
    if (a != host) return CaptureOrigin{};
    CaptureOrigin cur = hostChildOrigin;
    double gen = hostChildAncestors;
    for (int i = len - 1; i >= 0; --i) {
        gen = std::max(gen, doubles(path[i])[kSelfGen]);
        cur = advanceOriginStep(cur, path[i]);
        if (cur.state == OriginState::Impure || cur.state == OriginState::Full) break;
    }
    outGeneration = gen;
    return cur;
}

std::vector<uint64_t> subtreeDataGen;
uint64_t nextSubtreeDataGen = 1;
uint64_t batchSubtreeDataGen = 0;

void bumpSubtreeDataGen(int slot) {
    using namespace peach_scene;
    if (slot < 0 || !scene_integers) return;
    const uint64_t gen = retainedBatchDepth > 0 ? batchSubtreeDataGen : ++nextSubtreeDataGen;
    for (int cur = slot; cur >= 0; cur = ints(cur)[kParent]) {
        if (static_cast<size_t>(cur) >= subtreeDataGen.size())
            subtreeDataGen.resize(static_cast<size_t>(cur) + 1, 0);
        if (subtreeDataGen[cur] == gen) break;
        subtreeDataGen[cur] = gen;
    }
}

// per-subtree memo using deterministic 128-bit dependency hashes (invariant to eviction):
// pure subtrees cache across frames; impure subtrees (containing samplers/glass/portals)
// cache within the same walkEpoch and outputVersion so multiple glasses in one frame share them.
struct SubtreeContainedMemo {
    bool valid = false;
    bool pure = false;
    bool hasLiveImage = false;
    bool empty = false;
    bool compositedGlass = false;
    uint64_t walkEpoch = 0;
    uint64_t bgGroupVer = 0;
    double subGen = NAN, boundsGen = NAN, outSub = NAN, ancestors = NAN;
    uint64_t dataGen = 0;
    uint64_t walkCtx = 0;
    uint64_t imageEpoch = 0;
    uint64_t h0 = 0, h1 = 0;
};

struct SubtreeCropKey {
    double cL = 0, cT = 0, cR = 0, cB = 0;
};

struct SubtreeCropMemo {
    bool valid = false;
    bool pure = false;
    bool hasLiveImage = false;
    bool empty = false;
    bool compositedGlass = false;
    uint64_t walkEpoch = 0;
    uint64_t bgGroupVer = 0;
    double subGen = NAN, boundsGen = NAN, outSub = NAN, ancestors = NAN;
    uint64_t dataGen = 0;
    uint64_t walkCtx = 0;
    uint64_t imageEpoch = 0;
    CaptureOrigin origin;
    uint64_t h0 = 0, h1 = 0;
};

struct SubtreeMemoSlot {
    static constexpr int kMaxCrops = 16;
    int32_t slotTag = 0;
    uint8_t cropCount = 0;
    uint8_t nextEvict = 0;
    SubtreeContainedMemo contained;
    SubtreeCropKey cropKeys[kMaxCrops];
    SubtreeCropMemo crops[kMaxCrops];
};

std::vector<std::unique_ptr<SubtreeMemoSlot>> subtreeMemos;
uint64_t activeCaptureWalkCtx = 0;
bool activeCaptureCompositedGlass = false;
uint64_t activeCaptureImageEpoch = 0;
bool activeCaptureHostedCovered = false;

void clearSubtreeMemos() { subtreeMemos.clear(); }
void dropSubtreeMemo(int slot) {
    if (slot >= 0 && static_cast<size_t>(slot) < subtreeMemos.size())
        subtreeMemos[slot].reset();
}
bool hasAnySubtreeMemo() { return !subtreeMemos.empty(); }

uint64_t computeCaptureWalkContext(const Walk& walk, uint64_t& outImageEpoch) {
    using namespace peach_scene;
    auto mix = [](uint64_t& h, uint64_t v) {
        h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    };
    auto mixDouble = [&](uint64_t& h, double v) {
        uint64_t bits = 0;
        std::memcpy(&bits, &v, sizeof(bits));
        mix(h, bits);
    };
    uint64_t h = 0x9e3779b97f4a7c15ull;
    mixDouble(h, walk.floor);
    mixDouble(h, walk.paintEpoch);
    mixDouble(h, walk.fontGeneration);
    mixDouble(h, walk.dpr);
    mix(h, static_cast<uint64_t>(walk.flags & kWalkPrewarm));
    mix(h, static_cast<uint64_t>(walk.android));
    mix(h, static_cast<uint64_t>(paintMode));
    mix(h, backings.evictRevision());
    mixDouble(h, extentParameterFloor);
    mixDouble(h, extentPaintFloor);
    mix(h, hostedPortalsVersion);
    // fold all hosted portals' lightweight state into walkCtx when small so
    // portal hosts whose hosted portals stay outside crop remain pure across frames.
    activeCaptureHostedCovered = hostedPortals.size() <= 16;
    if (activeCaptureHostedCovered) {
        for (const auto& [host, portals] : hostedPortals) {
            mix(h, static_cast<uint64_t>(host));
            mix(h, static_cast<uint64_t>(portals.size()));
            for (const int32_t portal : portals) {
                mix(h, static_cast<uint64_t>(portal));
                if (portal >= 0) {
                    const int32_t* pi = ints(portal);
                    const double* pd = doubles(portal);
                    mix(h, static_cast<uint64_t>(pi[kTag]));
                    mix(h, static_cast<uint64_t>(pi[kPaintKind]));
                    mixDouble(h, pd[kOpacity]);
                    mixDouble(h, pd[kBoundsGen]);
                    mixDouble(h, pd[kSubGen]);
                    mixDouble(h, pd[kSelfGen]);
                    mixDouble(h, pd[kWidth]);
                    mixDouble(h, pd[kHeight]);
                    if (static_cast<size_t>(portal) < retainedRevisions.size())
                        mix(h, retainedRevisions[portal]);
                }
            }
        }
    }
    uint64_t img = 1;
#ifndef PEACH_STANDALONE_CORE
    mix(img, ::peach_image_paint::liveDigestEpoch());
    mix(img, peach_image::image_cache().held_image_epoch());
#endif
    outImageEpoch = img;
    return h ? h : 1;
}

inline CaptureOrigin computeChildOrigin(const CaptureOrigin& slotOrigin, const double* d) {
    if (slotOrigin.state != OriginState::Pure && slotOrigin.state != OriginState::Affine)
        return slotOrigin;
    const double zoom = d[kZoomScale] > 0 ? d[kZoomScale] : 1.0;
    const double scx = d[kScrollX];
    const double scy = d[kScrollY];
    CaptureOrigin childO;
    if (slotOrigin.state == OriginState::Pure && zoom == 1.0) {
        const double tx = slotOrigin.tx - scx;
        const double ty = slotOrigin.ty - scy;
        if (!std::isfinite(tx) || !std::isfinite(ty)) return {OriginState::Impure};
        return {OriginState::Pure, 1, 0, tx, 0, 1, ty};
    }
    childO = {OriginState::Affine,
              slotOrigin.a * zoom,
              slotOrigin.b * zoom,
              slotOrigin.tx - slotOrigin.a * scx - slotOrigin.b * scy,
              slotOrigin.c * zoom,
              slotOrigin.d * zoom,
              slotOrigin.ty - slotOrigin.c * scx - slotOrigin.d * scy};
    return finiteOrigin(childO) ? childO : CaptureOrigin{OriginState::Impure};
}

bool captureSubtree(int slot, const CaptureCrop& crop, DepHasher& out,
                    bool isWalkRoot = false, double ancestors = NAN,
                    CaptureOrigin parentOrigin = {}, bool* outPure = nullptr,
                    bool* outLiveImage = nullptr) {
    using namespace peach_scene;
    if (mirrorChildren(slot)) {
        if (outPure) *outPure = false;
        return false;
    }
    const int32_t* i = ints(slot);
    const int flags = i[kFlags];
    // a portal view inside a non-portal subtree paints in its own portal pass,
    // never during this subtree's walk (visit skips kPortalView children).
    if (!isWalkRoot && (flags & kPortalView)) return true;
    const int kind = i[kPaintKind];
    const int bits = i[kPaintBits];
    const MaterialRecord* mat = (bits & kPaintMaterial) ? materialRecord(slot) : nullptr;
    const bool captureOnlyMaterial = mat && mat->captureOnly;
    // a capture-only backdrop group box draws nothing onto the surface.
    if (captureOnlyMaterial && kind == kKindBox && i[kFirstChild] < 0 &&
        (bits & (kPaintFill | kPaintGradient | kPaintBorder | kPaintShadow | kPaintOutline |
                 kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend)) ==
                kPaintMaterial &&
        !(mat->flags & kMaterialScroll)) {
        return true;
    }
    if (std::isnan(ancestors)) ancestors = ancestorGeneration(slot);
    const double* d = doubles(slot);
    const bool posed = (flags & kPresentedBox) != 0;
    const bool hasChildren = i[kFirstChild] >= 0 ||
                             (flags & (kHoistHost | kHoisted | kPortalHost));
    CaptureOrigin slotOrigin{OriginState::Impure};
    if ((flags & kTransformUnbounded) && !(flags & kTransform)) {
        slotOrigin = {OriginState::Full};
    } else {
        CaptureOrigin base = (flags & kPortalView)
                                 ? CaptureOrigin{OriginState::Pure}
                                 : (parentOrigin.state == OriginState::Unknown
                                        ? computeParentOrigin(i[kParent])
                                        : parentOrigin);
        if (base.state == OriginState::Full || base.state == OriginState::Impure) {
            slotOrigin = base;
        } else {
            const double sx = d[posed ? kPresentedX : kX];
            const double sy = d[posed ? kPresentedY : kY];
            if (base.state == OriginState::Pure) {
                slotOrigin = {OriginState::Pure, 1, 0, base.tx + sx, 0, 1, base.ty + sy};
            } else {
                slotOrigin = {OriginState::Affine,
                              base.a,
                              base.b,
                              base.a * sx + base.b * sy + base.tx,
                              base.c,
                              base.d,
                              base.c * sx + base.d * sy + base.ty};
            }
            if (flags & kTransform) {
                double local[9];
                const double* lm = localPaintMatrix(slot, local);
                if (lm[6] != 0 || lm[7] != 0 || lm[8] != 1) {
                    slotOrigin = {OriginState::Impure};
                } else if (slotOrigin.state == OriginState::Pure && lm[0] == 1 && lm[1] == 0 &&
                           lm[3] == 0 && lm[4] == 1) {
                    slotOrigin.tx += lm[2];
                    slotOrigin.ty += lm[5];
                } else {
                    const double oa = slotOrigin.a, ob = slotOrigin.b, otx = slotOrigin.tx;
                    const double oc = slotOrigin.c, od = slotOrigin.d, oty = slotOrigin.ty;
                    slotOrigin = {OriginState::Affine,
                                  oa * lm[0] + ob * lm[3],
                                  oa * lm[1] + ob * lm[4],
                                  oa * lm[2] + ob * lm[5] + otx,
                                  oc * lm[0] + od * lm[3],
                                  oc * lm[1] + od * lm[4],
                                  oc * lm[2] + od * lm[5] + oty};
                }
            }
            if (slotOrigin.state == OriginState::Pure) {
                if (!std::isfinite(slotOrigin.tx) || !std::isfinite(slotOrigin.ty))
                    slotOrigin = {OriginState::Impure};
            } else if (slotOrigin.state == OriginState::Affine && !finiteOrigin(slotOrigin)) {
                slotOrigin = {OriginState::Impure};
            }
        }
    }
    const double w = d[posed ? kPresentedWidth : kWidth];
    const double h = d[posed ? kPresentedHeight : kHeight];
    bool boxMisses = false;
    bool boxStrictlyInside = false;
    bool pureBoxFinite = false;
    double pureL = 0, pureT = 0, pureR = 0, pureB = 0;
    if (slotOrigin.state == OriginState::Pure) {
        if (!(w > 0 && h > 0)) {
            boxMisses = true;
        } else {
            pureL = slotOrigin.tx;
            pureT = slotOrigin.ty;
            pureR = pureL + w;
            pureB = pureT + h;
            if (std::isfinite(pureR) && std::isfinite(pureB)) {
                pureBoxFinite = true;
                boxMisses = (pureR <= crop.padL || pureL >= crop.padR ||
                             pureB <= crop.padT || pureT >= crop.padB);
                boxStrictlyInside = !boxMisses &&
                    pureL >= crop.insetL && pureR <= crop.insetR &&
                    pureT >= crop.insetT && pureB <= crop.insetB;
            }
        }
    } else {
        const auto visBox = captureVisualDamage(slot, 0, 0, w, h, slotOrigin);
        boxMisses = missesCrop(visBox, crop.rect);
        boxStrictlyInside = !boxMisses && !visBox.none && !visBox.full &&
            visBox.left >= crop.insetL && visBox.right <= crop.insetR &&
            visBox.top >= crop.insetT && visBox.bottom <= crop.insetB;
    }
    const bool boxHitsCrop = !boxMisses;
    const bool clipBounded = hasChildren && (flags & kExtentClip) &&
        !(flags & (kPaintEscapes | kStickyHeader)) &&
        !(retainedWalk->android && (flags & kElevationShadow)) &&
        d[kWidth] >= 0 && d[kHeight] >= 0;
    // the walk's viewport cull: test clip-bounded fast path first, then finite
    // subtreePaintExtent against crop so slight overhang never forces walking
    // an off-crop pane.
    if (boxMisses && hasChildren) {
        if (clipBounded) return true;
        extentPaintFloor = retainedWalk->floor;
        const PaintExtent ext = subtreePaintExtent(slot, retainedWalk->layoutVersion,
                                                   retainedWalk->android, ancestors);
        if (doubles(slot)[kBounded] == 1) return true;
        if (ext.finite && !(flags & (kHoistHost | kPortalHost | kPresentedBox)) &&
            d[kScrollX] == 0 && d[kScrollY] == 0 &&
            !(d[kZoomScale] > 0 && d[kZoomScale] != 1) &&
            missesCrop(captureVisualDamage(slot, ext.left, ext.top, ext.right, ext.bottom,
                                           slotOrigin),
                       crop.rect))
            return true;
    }
    // hidden and skipped subtrees paint nothing; record the slot so showing it invalidates.
    if ((d[kOpacity] <= 0 && !(retainedWalk->flags & kWalkPrewarm)) ||
        (kind == kKindSkip && classificationCurrent(*retainedWalk, slot, ancestors))) {
        out.feedInt(-10);
        out.feedInt(slot);
        return true;
    }
    // isWalkRoot is already handled above for kPortalView; non-portal roots and
    // portal hosts are safe to memoize across frames (when pure) or within walkEpoch.
    const bool memoEligible = hasChildren && !(flags & kHoisted) &&
        activeCaptureWalkCtx != 0 && slotOrigin.state != OriginState::Impure;
    int32_t memoTag = 0;
    double memoSubGen = 0, memoBoundsGen = 0, memoOutSub = 0;
    uint64_t memoDataGen = 0;
    bool useContainedMemo = false;
    int matchedCropIdx = -1;
    if (memoEligible) {
        memoTag = i[kTag];
        memoSubGen = d[kSubGen];
        memoBoundsGen = d[kBoundsGen];
        memoOutSub = static_cast<size_t>(slot) < outputVersions.size()
                             ? outputVersions[slot].subtree : 0.0;
        memoDataGen = static_cast<size_t>(slot) < subtreeDataGen.size()
                              ? subtreeDataGen[slot] : 0;
        const bool containedCandidate = boxStrictlyInside && !(flags & (kHoistHost | kPortalHost)) &&
            slotOrigin.state != OriginState::Full &&
            (!(flags & kExtentClip) || (clipBounded && pureBoxFinite));
        SubtreeMemoSlot* memo = static_cast<size_t>(slot) < subtreeMemos.size()
                                        ? subtreeMemos[slot].get() : nullptr;
        if (memo && memo->slotTag != memoTag) {
            memo->slotTag = memoTag;
            memo->cropCount = 0;
            memo->nextEvict = 0;
            memo->contained.valid = false;
        }
        const auto memoMatches = [&](const auto& e) -> bool {
            if (!e.valid || e.walkCtx != activeCaptureWalkCtx ||
                e.dataGen != memoDataGen ||
                (!e.pure && (e.walkEpoch != walkEpoch || e.bgGroupVer != backdropGroupVersion ||
                             e.compositedGlass != activeCaptureCompositedGlass)) ||
                (e.hasLiveImage && e.imageEpoch != activeCaptureImageEpoch) ||
                !sameDepDouble(e.subGen, memoSubGen) ||
                !sameDepDouble(e.boundsGen, memoBoundsGen) ||
                !sameDepDouble(e.outSub, memoOutSub) ||
                !sameDepDouble(e.ancestors, ancestors))
                return false;
            return true;
        };
        if (memo && containedCandidate) {
            const auto& e = memo->contained;
            if (memoMatches(e)) {
                if (!e.pure && outPure) *outPure = false;
                if (e.hasLiveImage && outLiveImage) *outLiveImage = true;
                if (!e.empty) {
                    out.feedInt(-11);
                    out.feedInt(slot);
                    out.feedU64(e.h0);
                    out.feedU64(e.h1);
                }
                return true;
            }
        }
        useContainedMemo = containedCandidate &&
            (clipBounded || paintBounded(*retainedWalk, slot, ancestors));
        if (memo && !useContainedMemo) {
            const int count = memo->cropCount;
            const double cL = crop.rect.left, cT = crop.rect.top;
            const double cR = crop.rect.right, cB = crop.rect.bottom;
            for (int ci = 0; ci < count; ++ci) {
                const auto& k = memo->cropKeys[ci];
                if (k.cL != cL || k.cT != cT || k.cR != cR || k.cB != cB) continue;
                const auto& e = memo->crops[ci];
                if (!e.valid || !originEquals(e.origin, slotOrigin)) continue;
                matchedCropIdx = ci;
                if (memoMatches(e)) {
                    if (!e.pure && outPure) *outPure = false;
                    if (e.hasLiveImage && outLiveImage) *outLiveImage = true;
                    if (!e.empty) {
                        out.feedInt(-11);
                        out.feedInt(slot);
                        out.feedU64(e.h0);
                        out.feedU64(e.h1);
                    }
                    return true;
                }
                break;
            }
        }
    }
    DepHasher sub;
    DepHasher& subOut = memoEligible ? sub : out;
    bool myPure = true;
    bool myLiveImage = false;
    bool* childPurePtr = memoEligible ? &myPure : outPure;
    bool* childLiveImagePtr = memoEligible ? &myLiveImage : outLiveImage;
    const auto markImpure = [&]() {
        myPure = false;
        if (outPure) *outPure = false;
    };
    const auto finishMemo = [&]() {
        if (myLiveImage && outLiveImage) *outLiveImage = true;
        if (!memoEligible) return;
        if (!myPure && outPure) *outPure = false;
        if (static_cast<size_t>(slot) >= subtreeMemos.size())
            subtreeMemos.resize(static_cast<size_t>(slot) + 1);
        if (!subtreeMemos[slot]) subtreeMemos[slot] = std::make_unique<SubtreeMemoSlot>();
        SubtreeMemoSlot& memo = *subtreeMemos[slot];
        if (memo.slotTag != memoTag) {
            memo.slotTag = memoTag;
            memo.cropCount = 0;
            memo.nextEvict = 0;
            memo.contained.valid = false;
            matchedCropIdx = -1;
        }
        const bool isEmpty = sub.count == 0;
        uint64_t fh0 = 0, fh1 = 0;
        if (!isEmpty) sub.finish(fh0, fh1);
        if (useContainedMemo) {
            auto& e = memo.contained;
            e.valid = true;
            e.pure = myPure;
            e.hasLiveImage = myLiveImage;
            e.empty = isEmpty;
            e.compositedGlass = activeCaptureCompositedGlass;
            e.walkEpoch = walkEpoch;
            e.bgGroupVer = backdropGroupVersion;
            e.subGen = memoSubGen;
            e.boundsGen = memoBoundsGen;
            e.outSub = memoOutSub;
            e.ancestors = ancestors;
            e.dataGen = memoDataGen;
            e.walkCtx = activeCaptureWalkCtx;
            e.imageEpoch = activeCaptureImageEpoch;
            e.h0 = fh0;
            e.h1 = fh1;
        } else {
            int idx = matchedCropIdx;
            if (idx < 0) {
                if (memo.cropCount < SubtreeMemoSlot::kMaxCrops) {
                    idx = memo.cropCount++;
                } else {
                    idx = memo.nextEvict;
                    memo.nextEvict = static_cast<uint8_t>((memo.nextEvict + 1) % SubtreeMemoSlot::kMaxCrops);
                }
            }
            memo.cropKeys[idx] = {crop.rect.left, crop.rect.top, crop.rect.right, crop.rect.bottom};
            auto& e = memo.crops[idx];
            e.valid = true;
            e.pure = myPure;
            e.hasLiveImage = myLiveImage;
            e.empty = isEmpty;
            e.compositedGlass = activeCaptureCompositedGlass;
            e.walkEpoch = walkEpoch;
            e.bgGroupVer = backdropGroupVersion;
            e.subGen = memoSubGen;
            e.boundsGen = memoBoundsGen;
            e.outSub = memoOutSub;
            e.ancestors = ancestors;
            e.dataGen = memoDataGen;
            e.walkCtx = activeCaptureWalkCtx;
            e.imageEpoch = activeCaptureImageEpoch;
            e.origin = slotOrigin;
            e.h0 = fh0;
            e.h1 = fh1;
        }
        if (!isEmpty) {
            out.feedInt(-11);
            out.feedInt(slot);
            out.feedU64(fh0);
            out.feedU64(fh1);
        }
    };
    const bool outside = captureOutside(slot, flags, kind, bits, crop.rect, boxHitsCrop, w, h,
                                        slotOrigin, ancestors);
    if (outside && !hasChildren) return true;
    // paint order can include hoisted descendants with a different scene parent
    const double childAncestors = std::max(ancestors, d[kSelfGen]);
    FilterRecord* filter = filterRecord(slot);
    const bool activeFilter = filter && filterChain(*filter, slot);
    // a portal host whose hosted portals are hidden, skipped, or outside `crop`
    // contributes nothing to `crop` from them and can recurse through its normal children.
    const auto hostedIt = ((flags & kPortalHost) && !hostedPortals.empty())
                                  ? hostedPortals.find(slot)
                                  : hostedPortals.end();
    if (hostedIt != hostedPortals.end() && !hostedIt->second.empty() && !activeCaptureHostedCovered)
        markImpure();
    bool visibleHostedPortal = false;
    if (hostedIt != hostedPortals.end()) {
        const double scrollX = d[kScrollX];
        const double scrollY = d[kScrollY];
        for (const int32_t portal : hostedIt->second) {
            if (portal < 0 || doubles(portal)[kOpacity] <= 0 ||
                ints(portal)[kPaintKind] == kKindSkip)
                continue;
            const double* pd = doubles(portal);
            const InkExtent pe = paintExtent(portal, -scrollX, -scrollY,
                                             pd[kWidth], pd[kHeight], true, true);
            if (!pe.known ||
                !missesCrop(captureVisualDamage(slot, pe.left, pe.top, pe.right, pe.bottom,
                                                slotOrigin),
                            crop.rect)) {
                visibleHostedPortal = true;
                break;
            }
        }
    }
    if (!outside && kind == kKindBox && i[kFirstChild] < 0 && !activeFilter &&
        !(bits & (kPaintGlass | kPaintBlendLayer | kPaintMixBlend)) && !visibleHostedPortal &&
        !(flags & kSourceLayerProjection) &&
        (bits & kPaintMaterial) &&
        (hashVariableBlurOutput(slot, subOut) || hashMaterialOutput(slot, subOut))) {
        markImpure();
        finishMemo();
        return true;
    }
    const bool drawsMaterial = (bits & kPaintMaterial) && !captureOnlyMaterial;
#ifndef PEACH_STANDALONE_CORE
    const bool liveImage = kind == kKindJs && (flags & kImageNode);
#else
    constexpr bool liveImage = false;
#endif
    const CaptureOrigin childOrigin = hasChildren ? computeChildOrigin(slotOrigin, d)
                                                  : CaptureOrigin{OriginState::Impure};
    CaptureCrop narrowedCrop;
    const CaptureCrop* childCropPtr = &crop;
    if (clipBounded && pureBoxFinite && !(flags & kHoistHost)) {
        const double nl = std::max(crop.rect.left, pureL);
        const double nt = std::max(crop.rect.top, pureT);
        const double nr = std::min(crop.rect.right, pureR);
        const double nb = std::min(crop.rect.bottom, pureB);
        if (nl > crop.rect.left || nt > crop.rect.top || nr < crop.rect.right || nb < crop.rect.bottom) {
            narrowedCrop = CaptureCrop::make(
                    peach_damage::Damage{nl, nt, std::max(nl, nr), std::max(nt, nb), false, false},
                    crop.pad);
            childCropPtr = &narrowedCrop;
        }
    }
    const CaptureCrop& childCrop = *childCropPtr;
    const auto visitChild = [&](int child) -> bool {
        const bool direct = ints(child)[kParent] == slot;
        double generation = direct ? childAncestors : NAN;
        CaptureOrigin origin = direct
                ? childOrigin
                : hoistedChildOrigin(slot, child, childAncestors, childOrigin, generation);
        if (!direct && peach_paint::cssPaintParent(child) >= 0) markImpure();
        return captureSubtree(child, childCrop, subOut, false, generation, origin, childPurePtr,
                              childLiveImagePtr);
    };
    if (activeCaptureCompositedGlass &&
        kind == kKindBox && !activeFilter &&
        !(flags & (kHoisted | kHoistHost | kPortalHost | kSourceLayerProjection)) &&
        (bits & (kPaintGlass | kPaintMaterial | kPaintBlendLayer | kPaintMixBlend)) == kPaintGlass &&
        !peach_paint::surfaceFrameDraws(slot)) {
        if (const uint32_t image = glassPrograms.compositeOutput(slot)) {
            const DepHasher earlier = subOut;
            if (forEachCaptureChild(slot, flags, visitChild)) {
                if (!outside || subOut.count != earlier.count) {
                    // descendants can read the glass ink beyond the composite's own bounds.
                    markImpure();
                    subOut.feedInt(-12);
                    hashOwn(slot, subOut);
                    subOut.feedU64(image);
                }
                finishMemo();
                return true;
            }
            subOut = earlier;
        }
    }
    // samplers and filters can transmit changes from beyond this crop. keep
    // their full transitive prefix, not just the output rectangle's inputs.
    // non-seeded masked views composite pointwise over their children, which
    // already record any sampler or filter they contain.
    const bool seededMask = kind == kKindMaskedView && (bits & kPaintMaskSeedsBackdrop);
    if (activeFilter || (kind == kKindJs && !liveImage) || peach_paint::surfaceFrameDraws(slot) ||
        seededMask || drawsMaterial ||
        (bits & (kPaintGlass | kPaintBlendLayer | kPaintMixBlend)) ||
        visibleHostedPortal || (flags & kSourceLayerProjection)) {
        if (outside) {
            const DepHasher savedOut = subOut;
            if (!forEachCaptureChild(slot, flags, visitChild)) return false;
            if (subOut.count == savedOut.count) {
                finishMemo();
                return true;
            }
            subOut = savedOut;
        }
        markImpure();
        subOut.feedInt(-3);
        if (!hashDependencies(slot, subOut)) return false;
        finishMemo();
        return true;
    }
    const auto appendOwnNode = [&]() {
        hashOwn(slot, subOut, liveImage);
#ifndef PEACH_STANDALONE_CORE
        if (liveImage) {
            if (childLiveImagePtr) *childLiveImagePtr = true;
            const uint64_t digest = ::peach_image_paint::liveDigest(slot);
            subOut.feedU64(digest);
        }
#endif
        if (hostedIt != hostedPortals.end()) {
            subOut.feedInt(-7);
            subOut.feedU64(hostedIt->second.size());
            for (const int32_t portal : hostedIt->second) {
                subOut.feedInt(portal);
                subOut.feedDouble(portal >= 0 ? doubles(portal)[kOpacity] : 0);
                subOut.feedInt(portal >= 0 ? ints(portal)[kPaintKind] : 0);
                subOut.feedDouble(portal >= 0 ? doubles(portal)[kBoundsGen] : 0);
            }
        }
    };
    // defer own-scene capture for non-hoisted containers outside the crop so
    // empty subtrees skip scanning own lanes.
    if (outside && !(flags & kHoisted)) {
        const uint64_t childStartCount = subOut.count;
        if (!forEachCaptureChild(slot, flags, visitChild)) return false;
        if (subOut.count == childStartCount) {
            finishMemo();
            return true;
        }
        subOut.feedInt(-9);
        subOut.feedU64(subOut.count - childStartCount);
        appendOwnNode();
        subOut.feedInt(-2);
        finishMemo();
        return true;
    }
    const DepHasher savedStart = subOut;
    subOut.feedInt(-1);
    if (flags & kHoisted) {
        markImpure();
        if (hashHoistPath(slot, subOut) < 0) return false;
    }
    appendOwnNode();
    const uint64_t ownEndCount = subOut.count;
    if (!forEachCaptureChild(slot, flags, visitChild)) return false;
    if (outside && subOut.count == ownEndCount) subOut = savedStart;
    else subOut.feedInt(-2);
    finishMemo();
    return true;
}

bool withinDamage(const peach_damage::Damage& crop) {
    if (!retainedWalk || crop.full || crop.none) return false;
    const Walk& walk = *retainedWalk;
    if (!walk.damage) return true;
    return walk.damage->left <= crop.left && walk.damage->top <= crop.top &&
           walk.damage->right >= crop.right && walk.damage->bottom >= crop.bottom;
}

bool captureDependencies(int slot, const peach_damage::Damage& crop,
                         std::vector<double>& inputs, bool prove,
                         bool allowOwnMaterial, bool includeOwn, bool useCompositedGlass,
                         bool allowOutsideDamage) {
    struct CompositeSource {
        bool previous;
        explicit CompositeSource(bool value) : previous(activeCaptureCompositedGlass) {
            activeCaptureCompositedGlass = value;
        }
        ~CompositeSource() { activeCaptureCompositedGlass = previous; }
    } source(useCompositedGlass);
    using namespace peach_scene;
    paintInvalidationActive = true;
    if (!retainedWalk || slot < 0 || crop.full || crop.none) return false;
    const Walk& walk = *retainedWalk;
    const bool portalWalk = (walk.flags & kWalkPortal) != 0;
    if (walk.retaining || (walk.flags & kWalkRecording)) return false;
    if (portalWalk && frameWalkedRoots.empty()) return false;
    // partial repaint pixels outside damage can still contain this glass's
    // previous output. only a freshly replayed crop proves its source.
    if (!allowOutsideDamage && walk.damage &&
        (walk.damage->left > crop.left || walk.damage->top > crop.top ||
         walk.damage->right < crop.right || walk.damage->bottom < crop.bottom))
        return false;
    // pre-glass shadows are source pixels. retain their actual sampled
    // parameters while excluding the glass body and its descendants.
    if (!allowOwnMaterial && (ints(slot)[kPaintBits] & kPaintMaterial)) return false;
    if (castsFromSilhouette(slot)) return false;
    std::vector<double> ancestorMaterialIds;
    // a hoisted child whose hoist host is gone has no chain the proof can replay
    constexpr int kNoHoistHost = -2;
    const auto nextAncestor = [&](int child) -> int {
        if (walk.hosted >= 0 && walk.hostedHost >= 0 && child == walk.hosted)
            return walk.hostedHost;
        int parent = ints(child)[kParent];
        if (ints(child)[kFlags] & kHoisted) {
            while (parent >= 0 && !(ints(parent)[kFlags] & kHoistHost))
                parent = ints(parent)[kParent];
            if (parent < 0) return kNoHoistHost;
        }
        return parent;
    };
    // an ancestor the proof cannot replay refuses it whatever the siblings
    // hold, so it is found before they are walked
    for (int child = slot, parent = nextAncestor(slot);
         parent != -1 && (!portalWalk || child != walk.root);
         child = parent, parent = nextAncestor(parent)) {
        if (parent == kNoHoistHost) return false;
        // a filter whose blur rests at zero builds no chain and opens no layer
        FilterRecord* filter = filterRecord(parent);
        const bool parentMaterial = (ints(parent)[kPaintBits] & kPaintMaterial) != 0;
        const MaterialRecord* parentMat = parentMaterial ? materialRecord(parent) : nullptr;
        const bool parentCaptureOnly = parentMat && parentMat->captureOnly;
        const bool parentWithinBoundsHit = parentMat && allowOwnMaterial &&
            (parentMat->flags & kMaterialWithinBounds) &&
            frameMaterialImages.find(parent) != frameMaterialImages.end();
        const bool allowedParentMaterial = parentCaptureOnly || parentWithinBoundsHit;
        if (parentWithinBoundsHit) {
            ancestorMaterialIds.push_back(parent);
            ancestorMaterialIds.push_back(static_cast<double>(frameMaterialImages.at(parent)));
        }
        const bool parentPortal = (ints(parent)[kFlags] & kPortalView) &&
                                  (!portalWalk || parent != walk.root) &&
                                  !(walk.hosted >= 0 && walk.hostedHost >= 0 && parent == walk.hosted);
        const int parentKind = ints(parent)[kPaintKind];
        const bool allowedMaskedParent = parentKind == kKindMaskedView && allowOwnMaterial &&
            !(ints(parent)[kPaintBits] & kPaintMaskSeedsBackdrop);
        // a portal host paints its hosted portals after its own children (walkHosted),
        // so an ancestor portal host does not paint over its own descendants' backdrop.
        if ((parentKind != kKindBox && parentKind != kKindHost && !allowedMaskedParent &&
             ints(parent)[kParent] >= 0) ||
            (filter && filterChain(*filter, parent)) ||
            (parentMaterial && !allowedParentMaterial) ||
            (ints(parent)[kPaintBits] & (kPaintGlass | kPaintBlendLayer | kPaintMixBlend)) ||
            parentPortal ||
            (ints(parent)[kFlags] & kSourceLayerProjection))
            return false;
    }
    inputs = {walk.floor, walk.paintEpoch, walk.fontGeneration, walk.dpr,
              static_cast<double>(walk.flags & ~kRetainedFrameFlags),
              walk.pathAlpha, walk.retainedTx, walk.retainedTy, static_cast<double>(walk.android)};
    inputs.push_back(ancestorMaterialIds.size());
    inputs.insert(inputs.end(), ancestorMaterialIds.begin(), ancestorMaterialIds.end());
    if (includeOwn) captureOwn(slot, inputs);
    const double* own = doubles(slot);
    inputs.insert(inputs.end(), own + kRadii, own + kRadii + 4);
    inputs.insert(inputs.end(), {own[kShape], own[kShadowOpacity]});
    inputs.push_back(slot < static_cast<int>(shadows.size()) ? shadows[slot].size() : 0);
    if (slot < static_cast<int>(shadows.size())) {
        for (const auto& shadow : shadows[slot]) {
            if (shadow.kind == kShadowElevation || shadow.pathed) return false;
            inputs.insert(inputs.end(), {static_cast<double>(shadow.kind), shadow.sigma,
                static_cast<double>(shadow.antiAlias), static_cast<double>(shadow.hole),
                static_cast<double>(shadow.alwaysRRect), static_cast<double>(shadow.fold),
                static_cast<double>(shadow.skipEmpty), shadow.offsetX, shadow.offsetY,
                shadow.spread, shadow.shape, static_cast<double>(shadow.shapeMode),
                shadow.grid, shadow.sampledDivisor});
            inputs.insert(inputs.end(), shadow.color, shadow.color + 4);
            inputs.insert(inputs.end(), shadow.radii, shadow.radii + 4);
            inputs.push_back(shadow.pathed);
            inputs.push_back(shadow.clipped);
            if (shadow.pathed) {
                const auto& moved = peach_animated_reach::table();
                for (int i = 0; i < 4; i++)
                    inputs.push_back(moved.value(slot, ints(slot)[kTag],
                        peach_animated_reach::kShadowPathX + i, shadow.path[i]));
                inputs.push_back(shadow.path[4]);
                inputs.push_back(shadow.outline ? shadow.outline->getGenerationID() : 0);
            }
        }
    }
    if (!prove) return true;
    activeCaptureWalkCtx = computeCaptureWalkContext(walk, activeCaptureImageEpoch);
    const CaptureCrop rootCrop = CaptureCrop::make(crop, 1.0 / std::max(0.001, walk.dpr));
    DepHasher proof;
    // ancestors draw before the target; earlier siblings follow paint order.
    // the target itself and everything above it in that order are absent.
    struct AncestorStep {
        int child;
        int parent;
        bool isHosted;
    };
    AncestorStep chain[64];
    int chainLen = 0;
    std::vector<AncestorStep> chainOverflow;
    for (int child = slot, parent = (walk.hosted >= 0 && walk.hostedHost >= 0 && slot == walk.hosted)
                                            ? walk.hostedHost : ints(slot)[kParent];
         parent >= 0 && (!portalWalk || child != walk.root);) {
        const bool isHosted = walk.hosted >= 0 && walk.hostedHost >= 0 && child == walk.hosted;
        int resolvedParent = parent;
        if (!isHosted && (ints(child)[kFlags] & kHoisted)) {
            const int projected = peach_paint::cssPaintParent(child);
            int host = ints(child)[kParent];
            for (; host >= 0 && (projected >= 0 ? host != projected : !(ints(host)[kFlags] & kHoistHost));
                 host = ints(host)[kParent]) {}
            if (host < 0) return false;
            resolvedParent = host;
        }
        const AncestorStep step{child, resolvedParent, isHosted};
        if (chainLen < 64 && chainOverflow.empty()) chain[chainLen++] = step;
        else {
            if (chainOverflow.empty()) chainOverflow.assign(chain, chain + chainLen);
            chainOverflow.push_back(step);
        }
        child = resolvedParent;
        parent = (walk.hosted >= 0 && walk.hostedHost >= 0 && child == walk.hosted)
                         ? walk.hostedHost : ints(child)[kParent];
    }
    const AncestorStep* steps = chainOverflow.empty() ? chain : chainOverflow.data();
    const int stepCount = chainOverflow.empty() ? chainLen : static_cast<int>(chainOverflow.size());
    // precompute ancestorGeneration and parentOrigin top-down in one O(depth) pass
    // instead of climbing to the root at each ancestor level.
    double stepChildAncestors[64];
    CaptureOrigin stepParentOrigin[64];
    std::vector<double> stepAncOverflow;
    std::vector<CaptureOrigin> stepOrigOverflow;
    double* childAncBuf = stepChildAncestors;
    CaptureOrigin* parentOrigBuf = stepParentOrigin;
    if (stepCount > 64) {
        stepAncOverflow.resize(stepCount);
        stepOrigOverflow.resize(stepCount);
        childAncBuf = stepAncOverflow.data();
        parentOrigBuf = stepOrigOverflow.data();
    }
    if (stepCount > 0) {
        const int topParent = steps[stepCount - 1].parent;
        double runAnc = ancestorGeneration(topParent);
        CaptureOrigin runOrigin = computeParentOrigin(topParent);
        childAncBuf[stepCount - 1] = std::max(runAnc, doubles(topParent)[kSelfGen]);
        parentOrigBuf[stepCount - 1] = runOrigin;
        for (int idx = stepCount - 2; idx >= 0; --idx) {
            const int p = steps[idx].parent;
            const int upperP = steps[idx + 1].parent;
            if (ints(p)[kParent] == upperP) {
                runAnc = childAncBuf[idx + 1];
                runOrigin = advanceOriginStep(parentOrigBuf[idx + 1], p);
            } else {
                runAnc = ancestorGeneration(p);
                runOrigin = computeParentOrigin(p);
            }
            childAncBuf[idx] = std::max(runAnc, doubles(p)[kSelfGen]);
            parentOrigBuf[idx] = runOrigin;
        }
    }
    for (int idx = 0; idx < stepCount; ++idx) {
        const int child = steps[idx].child;
        int parent = steps[idx].parent;
        if (steps[idx].isHosted) {
            hashOwn(parent, proof);
            const double childAncestors = childAncBuf[idx];
            const CaptureOrigin& parentOrigin = parentOrigBuf[idx];
            if (!forEachCaptureChild(parent, ints(parent)[kFlags], [&](int childSlot) {
                    const bool direct = ints(childSlot)[kParent] == parent;
                    double generation = direct ? childAncestors : NAN;
                    CaptureOrigin origin = direct
                            ? parentOrigin
                            : hoistedChildOrigin(parent, childSlot, childAncestors, parentOrigin, generation);
                    return captureSubtree(childSlot, rootCrop, proof, false, generation, origin);
                }))
                return false;
            const auto hostedIt = hostedPortals.find(parent);
            if (hostedIt == hostedPortals.end()) return false;
            bool foundHosted = false;
            for (const int32_t portal : hostedIt->second) {
                if (portal == child) { foundHosted = true; break; }
                if (portal < 0 || doubles(portal)[kOpacity] <= 0 ||
                    ints(portal)[kPaintKind] == kKindSkip)
                    continue;
                if (!captureSubtree(portal, rootCrop, proof, true)) return false;
            }
            if (!foundHosted) return false;
        } else {
            if ((ints(child)[kFlags] & kHoisted) && (parent = hashHoistPath(child, proof)) < 0)
                return false;
            hashOwn(parent, proof);
            bool found = false;
            const bool parentMasked = ints(parent)[kPaintKind] == kKindMaskedView;
            const double childAncestors = childAncBuf[idx];
            const CaptureOrigin& parentOrigin = parentOrigBuf[idx];
            if (!forEachCaptureChild(parent, ints(parent)[kFlags], [&](int childSlot) {
                    if (found) return true;
                    if (childSlot == child) { found = true; return true; }
                    if (parentMasked && (ints(childSlot)[kFlags] & kMaskSlot)) return true;
                    const bool direct = ints(childSlot)[kParent] == parent;
                    double generation = direct ? childAncestors : NAN;
                    CaptureOrigin origin = direct
                            ? parentOrigin
                            : hoistedChildOrigin(parent, childSlot, childAncestors, parentOrigin, generation);
                    return captureSubtree(childSlot, rootCrop, proof, false, generation, origin);
                }))
                return false;
            if (!found) return false;
        }
    }
    if (portalWalk) {
        proof.feedInt(-6);
        proof.feedU64(frameWalkedRoots.size());
        for (int priorRoot : frameWalkedRoots) {
            if (!captureSubtree(priorRoot, rootCrop, proof, true)) return false;
        }
    }
    uint64_t fh0 = 0, fh1 = 0;
    proof.finish(fh0, fh1);
    inputs.push_back(static_cast<double>(static_cast<uint32_t>(fh0)));
    inputs.push_back(static_cast<double>(static_cast<uint32_t>(fh0 >> 32)));
    inputs.push_back(static_cast<double>(static_cast<uint32_t>(fh1)));
    inputs.push_back(static_cast<double>(static_cast<uint32_t>(fh1 >> 32)));
    return true;
}

}  // namespace peach_backdrop

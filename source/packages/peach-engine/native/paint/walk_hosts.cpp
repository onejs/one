#include "walk_internal.h"
#include "include/utils/SkNoDrawCanvas.h"

using namespace peach_walk;
using namespace peach_scene;

namespace peach_walk {


// the swiftui alpha a node's children draw under, one inside an isolating layer
float childOpacity(const Walk& walk, int slot) {
    const int* i = ints(slot);
    float alpha = walk.swiftUIOpacity;
    if (i[kFlags] & kSwiftUIOpacity) alpha *= static_cast<float>(doubles(slot)[kOpacity]);
    const int bits = i[kPaintBits];
    return alpha < 1 && (bits & kPaintBlendLayer) && !(bits & kPaintMixBlend) ? 1 : alpha;
}

// a host replays while only swiftui alpha stops the walk replaying, unless it distributes its own
bool hostReplays(const Walk& walk, int slot) {
    if (walk.flags & kWalkLiveHosts) return false;
    if (!(walk.flags & kWalkNoReplay)) return true;
    return walk.fadeNoReplay && !((ints(slot)[kFlags] & kSwiftUIOpacity) && doubles(slot)[kOpacity] < 1);
}

// the inputs a host composites under at its painted box, in layer_tree.h's
// order
void hostKey(const Walk& walk, int slot, double x, double y, double w, double h,
             double parentX, double parentY, double txOffX, double txOffY, const Clip* clip,
             double childAlpha, double key[kKeySize]) {
    const SkMatrix total = walk.canvas->getTotalMatrix();
    const double* d = doubles(slot);
    double own[9];
    const bool transformed = (ints(slot)[kFlags] & kTransform) != 0;
    if (transformed) paintMatrix(slot, x, y, own);
    double composite[9];
    deviceMatrix(walk.canvas, transformed ? own : nullptr, composite);
    double localMatrix[9];
    const double* local = localPaintMatrix(slot, localMatrix);
    const bool affine = local[6] == 0 && local[7] == 0 && local[8] == 1;
    int at = 0;
    for (const int i : {0, 1, 3, 4}) key[at++] = composite[i];
    for (const int i : {0, 1, 3, 4}) key[at++] = local[i];
    for (const int i : {6, 7, 8}) key[at++] = composite[i];
    key[at++] = d[kScrollX];
    key[at++] = d[kScrollY];
    key[at++] = d[kZoomScale];
    key[at++] = affine ? 0 : local[2];
    key[at++] = affine ? 0 : local[5];
    for (const int i : {6, 7, 8}) key[at++] = local[i];
    key[at++] = ints(slot)[kFlags];
    key[at++] = ints(slot)[kPaintBits];
    key[at++] = childAlpha;
    key[at++] = walk.dpr;
    key[at++] = walk.viewRight;
    key[at++] = walk.viewBottom;
    key[at++] = walk.paintEpoch;
    key[at++] = walk.fontGeneration;
    key[at++] = slot;
    key[at++] = total.getTranslateX();
    key[at++] = total.getTranslateY();
    key[at++] = parentX;
    key[at++] = parentY;
    key[at++] = txOffX;
    key[at++] = txOffY;
    key[at++] = clip ? 1 : 0;
    key[at++] = clip ? clip->left : 0;
    key[at++] = clip ? clip->top : 0;
    key[at++] = clip ? clip->right : 0;
    key[at++] = clip ? clip->bottom : 0;
    key[at++] = x;
    key[at++] = y;
    key[at++] = affine ? local[2] : 0;
    key[at++] = affine ? local[5] : 0;
    key[at++] = d[kOpacity];
    key[at++] = w;
    key[at++] = h;
}

// subtreeContainsRasterImage: an image, or a host holding pixels sampled at
// its last linear part, in the node's subtree
bool subtreeHoldsRaster(int slot) {
    if (ints(slot)[kFlags] & kImageNode) return true;
    if (const Layer* layer = layers.find(slot)) {
        const peach_host::Host* host = hosts.find(layer->host);
        if (host && peach_host::HostTable::hasCache(*host)) return true;
    }
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling]) {
        if (subtreeHoldsRaster(child)) return true;
    }
    return false;
}

// transform writes maintain this superset; frames visit only candidates under
// their surface root, never every scene slot or every node in the tree.
struct RasterBasis {
    double matrix[9] = {};
    bool tracked = false;
    // javascript's last answer, -1 before any, the box it read and its matrix
    int published = -1;
    double width = NAN, height = NAN;
    double publishedMatrix[9] = {};
    // what host membership reads moves these: the slot's subtree generation,
    // its ancestors' own generations and the table's floor, as for its
    // classification; a presented box changes the matrix owner
    double subGen = -1, pathGen = -1, floor = -1;
    bool presented = false;
    // cache under-root membership for up to 4 surface roots at (rootTopo, rootParentRev)
    // so alternating across multiple surface roots never re-walks the parent chain.
    std::array<int, 4> rootCache = {-1, -1, -1, -1};
    uint8_t rootUnderMask = 0, rootCount = 0;
    uint64_t rootTopo = UINT64_MAX, rootParentRev = UINT64_MAX;
    int pathRoot = -1;
    double pathRootGen = -1, rootPathGen = 0;
    bool underRoot = false;
};
std::unordered_map<int, RasterBasis> rasterCandidates;
std::vector<uint8_t> rasterCandidatePresent;
// slots in rasterCandidates whose published state is unpublished (< 0) or a host (& 1);
// native frames cannot turn a non-host (published == 0) into a host, so they scan only this set.
std::unordered_set<int> rasterActiveHosts;

inline bool hasRasterCandidate(int slot) {
    return slot >= 0 && static_cast<size_t>(slot) < rasterCandidatePresent.size() &&
           rasterCandidatePresent[slot] != 0;
}
inline void markRasterCandidate(int slot, bool on) {
    if (slot < 0) return;
    if (on && static_cast<size_t>(slot) >= rasterCandidatePresent.size())
        rasterCandidatePresent.resize(static_cast<size_t>(slot) + 1, 0);
    if (static_cast<size_t>(slot) < rasterCandidatePresent.size())
        rasterCandidatePresent[slot] = on ? 1 : 0;
}
double rasterParameters[9];

extern "C" int peach_frame_current_surface();

bool prepareRasterTransformFullRedraw(int root, double paintFloor) {
    bool full = false;
    const bool native = !kClientPaintWalk || peach_frame_current_surface() >= 0;
    const double rootGen = doubles(root)[kSubGen];
    const uint64_t topo = peach_core_scene::topologyRevision();
    const uint64_t parentRev = peach_scene::parentWriteRevision;

    const auto checkUnderRoot = [&](int slot, RasterBasis& previous) -> bool {
        if (previous.rootTopo != topo || previous.rootParentRev != parentRev) {
            previous.rootCount = 0;
            previous.rootUnderMask = 0;
            previous.rootTopo = topo;
            previous.rootParentRev = parentRev;
            previous.pathRootGen = -1;
        }
        for (uint8_t i = 0; i < previous.rootCount; ++i) {
            if (previous.rootCache[i] == root) {
                previous.underRoot = (previous.rootUnderMask & (1u << i)) != 0;
                return previous.underRoot;
            }
        }
        int ancestor = slot;
        while (ancestor >= 0 && ancestor != root) ancestor = ints(ancestor)[kParent];
        const bool under = ancestor == root;
        const uint8_t idx = previous.rootCount < 4 ? previous.rootCount++ : 3;
        previous.rootCache[idx] = root;
        if (under) previous.rootUnderMask |= static_cast<uint8_t>(1u << idx);
        else previous.rootUnderMask &= static_cast<uint8_t>(~(1u << idx));
        previous.underRoot = under;
        return under;
    };

    const auto readPathGen = [&](int slot, RasterBasis& previous) -> double {
        if (previous.pathRoot != root || previous.pathRootGen != rootGen) {
            int ancestor = slot;
            double pathGen = 0;
            while (ancestor >= 0 && ancestor != root) {
                ancestor = ints(ancestor)[kParent];
                if (ancestor >= 0) pathGen = std::max(pathGen, doubles(ancestor)[kSelfGen]);
            }
            previous.pathRoot = root;
            previous.pathRootGen = rootGen;
            previous.underRoot = ancestor == root;
            previous.rootPathGen = pathGen;
        }
        return previous.rootPathGen;
    };

    struct EvalResult {
        bool eraseCandidate = false;
        bool keepActive = false;
    };

    const auto evaluate = [&](int slot, RasterBasis& previous) -> EvalResult {
        if (ints(slot)[kTag] < 0) return {true, false};
        if (previous.published == 0) {
            if (native) {
                return {!previous.tracked && !(ints(slot)[kFlags] & kTransformStyle), false};
            }
            const Layer* layer = layers.find(slot);
            const bool isHost = ints(slot)[kPaintKind] == kKindHost || (layer && layer->host > 0);
            if (!isHost) {
                return {!previous.tracked && !(ints(slot)[kFlags] & kTransformStyle), false};
            }
        }
        if (!checkUnderRoot(slot, previous)) {
            return {false, previous.published != 0};
        }
        const double* d = doubles(slot);
        const bool presented = (ints(slot)[kFlags] & kPresentedBox) != 0;
        int parameters = -1;
        double pathGen = 0;
        if (previous.published >= 0 && native) {
            if (!(previous.published & 1)) {
                parameters = 0;
            } else if (previous.published & 4) {
                parameters = ints(slot)[kFlags] & kTransform ? 3 : 1;
                if (parameters == 3) std::copy(d + kMatrix, d + kMatrix + 9, rasterParameters);
            } else if (previous.width == d[kWidth] && previous.height == d[kHeight]) {
                parameters = previous.published;
                std::copy(previous.publishedMatrix, previous.publishedMatrix + 9,
                          rasterParameters);
            }
        } else {
            pathGen = readPathGen(slot, previous);
            if (!previous.underRoot) return {false, previous.published != 0};
            if (previous.published >= 0 &&
                previous.subGen == d[kSubGen] && previous.pathGen == pathGen &&
                previous.floor == paintFloor && previous.presented == presented) {
                if (!(previous.published & 1)) {
                    parameters = 0;
                } else if (previous.published & 4) {
                    parameters = ints(slot)[kFlags] & kTransform ? 3 : 1;
                    if (parameters == 3) std::copy(d + kMatrix, d + kMatrix + 9, rasterParameters);
                }
            }
        }
        if (parameters < 0) {
            if (native) pathGen = readPathGen(slot, previous);
            const Layer* layer = layers.find(slot);
            const bool isHost = ints(slot)[kPaintKind] == kKindHost || (layer && layer->host > 0);
            if (!isHost) {
                parameters = 0;
            } else {
                const int sceneOwned = presented ? 0 : 4;
                if (ints(slot)[kFlags] & kTransform) {
                    parameters = 3 | sceneOwned;
                    std::copy(d + kMatrix, d + kMatrix + 9, rasterParameters);
                } else {
                    parameters = 1 | sceneOwned;
                }
            }
            previous.published = parameters;
            previous.width = d[kWidth];
            previous.height = d[kHeight];
            previous.subGen = d[kSubGen];
            previous.pathGen = pathGen;
            previous.floor = paintFloor;
            previous.presented = presented;
            std::copy(rasterParameters, rasterParameters + 9, previous.publishedMatrix);
        }
        const bool keepActive = previous.published != 0;
        // a non-host keeps its last basis, just as the javascript scan did.
        if (!(parameters & 1)) {
            return {!previous.tracked && !(ints(slot)[kFlags] & kTransformStyle), keepActive};
        }
        const double* m = rasterParameters;
        const bool translation = m[0] == 1 && m[1] == 0 && m[3] == 0 && m[4] == 1 &&
                                 m[6] == 0 && m[7] == 0 && m[8] == 1;
        if (!(parameters & 2) || translation || !subtreeHoldsRaster(slot)) {
            previous.tracked = false;
        } else {
            const bool projective = m[6] != 0 || m[7] != 0;
            bool changed = false, nonIdentity = false;
            for (int i = 0; i < 9; ++i) {
                if (!projective && (i == 2 || i == 5)) continue;
                const double identity = i == 0 || i == 4 || i == 8 ? 1 : 0;
                nonIdentity |= std::abs(m[i] - identity) > 0.0001;
                // javascript signatures equate nan with nan and -0 with 0.
                changed |= m[i] != previous.matrix[i] &&
                           !(std::isnan(m[i]) && std::isnan(previous.matrix[i]));
            }
            full |= previous.tracked ? changed : nonIdentity;
            std::copy(m, m + 9, previous.matrix);
            previous.tracked = true;
        }
        return {!previous.tracked && !(ints(slot)[kFlags] & kTransformStyle), keepActive};
    };

    if (native) {
        for (auto it = rasterActiveHosts.begin(); it != rasterActiveHosts.end();) {
            const int slot = *it;
            const auto found = rasterCandidates.find(slot);
            if (found == rasterCandidates.end()) {
                it = rasterActiveHosts.erase(it);
                continue;
            }
            const EvalResult res = evaluate(slot, found->second);
            if (res.eraseCandidate) {
                markRasterCandidate(slot, false);
                rasterCandidates.erase(found);
                it = rasterActiveHosts.erase(it);
            } else if (!res.keepActive) {
                it = rasterActiveHosts.erase(it);
            } else {
                ++it;
            }
        }
        return full;
    }

    for (auto it = rasterCandidates.begin(); it != rasterCandidates.end();) {
        const int slot = it->first;
        const EvalResult res = evaluate(slot, it->second);
        if (res.eraseCandidate) {
            markRasterCandidate(slot, false);
            rasterActiveHosts.erase(slot);
            it = rasterCandidates.erase(it);
        } else {
            if (res.keepActive) rasterActiveHosts.insert(slot);
            else rasterActiveHosts.erase(slot);
            ++it;
        }
    }
    return full;
}

#ifndef PEACH_GUEST
double sourceArea(const peach_damage::Accumulator* accumulator) {
    if (!accumulator || !accumulator->source.has) return 0;
    const peach_damage::Rect& r = accumulator->source;
    if (peach_damage::isFull(r)) return INFINITY;
    return std::max(0.0, r.right - r.left) * std::max(0.0, r.bottom - r.top);
}
#endif

// where a host composite's damage goes: the context's accumulator (0 for
// none), the surface it clamps to, and whether its unions trace
struct DamageSink {
    int damageId;
    double viewRight;
    double viewBottom;
    bool trace;
};

struct HostOverflowClipEntry {
    uint64_t epoch = 0;
    peach_damage::Damage clip = peach_damage::kFullDamage;
};
uint64_t hostOverflowClipEpoch = 1;
std::vector<HostOverflowClipEntry> hostOverflowClipMemo;

void bumpHostOverflowClipEpoch() {
    if (++hostOverflowClipEpoch == 0) {
        hostOverflowClipMemo.clear();
        hostOverflowClipEpoch = 1;
    }
}

peach_damage::Damage hostOverflowAncestorClip(int slot) {
    if (ints(slot)[kFlags] & kPortalView) return peach_damage::kFullDamage;
    const int parent = ints(slot)[kParent];
    if (parent < 0) return peach_damage::kFullDamage;
    if (static_cast<size_t>(parent) < hostOverflowClipMemo.size() &&
        hostOverflowClipMemo[parent].epoch == hostOverflowClipEpoch) {
        return hostOverflowClipMemo[parent].clip;
    }
    peach_damage::Damage clip = hostOverflowAncestorClip(parent);
    if (!clip.none) {
        const auto* i = ints(parent);
        if ((i[kFlags] & kOverflowClip) && i[kOverflowClipAxis] == ClipBoth) {
            const auto* d = doubles(parent);
            const bool presented = (i[kFlags] & kPresentedBox) != 0;
            const auto edges = overflowClipInsets(
                parent, d + kBorderWidths, (i[kPaintBits] & kPaintClipBorderBox) != 0);
            const auto bounds = peach_scene::visualDamage(
                parent, edges[3], edges[0],
                d[presented ? kPresentedWidth : kWidth] - edges[1],
                d[presented ? kPresentedHeight : kHeight] - edges[2], false);
            if (!bounds.none && !bounds.full) {
                if (clip.full) {
                    clip = bounds;
                } else {
                    clip.left = std::fmax(clip.left, bounds.left);
                    clip.top = std::fmax(clip.top, bounds.top);
                    clip.right = std::fmin(clip.right, bounds.right);
                    clip.bottom = std::fmin(clip.bottom, bounds.bottom);
                    if (clip.right <= clip.left || clip.bottom <= clip.top)
                        clip = peach_damage::kNoDamage;
                }
            }
        }
    }
    if (static_cast<size_t>(parent) >= hostOverflowClipMemo.size())
        hostOverflowClipMemo.resize(static_cast<size_t>(parent) + 1);
    hostOverflowClipMemo[parent] = {hostOverflowClipEpoch, clip};
    return clip;
}

// addRenderDamage: `rect` cut by the host's overflow clips (unless it is the
// whole surface), clamped to the surface, into the source damage
void addHostDamage(const DamageSink& sink, int slot, peach_damage::Damage rect, int kind) {
    if (!sink.damageId && !sink.trace) return;
    if (rect.none) return;
    if (!rect.full) {
        const auto anc = hostOverflowAncestorClip(slot);
        if (anc.none) return;
        if (!anc.full) {
            rect.left = std::fmax(rect.left, anc.left);
            rect.top = std::fmax(rect.top, anc.top);
            rect.right = std::fmin(rect.right, anc.right);
            rect.bottom = std::fmin(rect.bottom, anc.bottom);
            if (rect.right <= rect.left || rect.bottom <= rect.top) return;
        }
    }
    double left = rect.full ? -INFINITY : rect.left;
    double top = rect.full ? -INFINITY : rect.top;
    double right = rect.full ? INFINITY : rect.right;
    double bottom = rect.full ? INFINITY : rect.bottom;
    if (right <= left || bottom <= top) return;
    left = std::max(0.0, left);
    top = std::max(0.0, top);
    right = std::min(sink.viewRight, right);
    bottom = std::min(sink.viewBottom, bottom);
    if (right <= left || bottom <= top) return;
    peach_damage::Accumulator* accumulator = sink.damageId ? &damages.at(sink.damageId) : nullptr;
#ifndef PEACH_GUEST
    const double before = sourceArea(accumulator);
#endif
    if (accumulator) accumulator->addDiscovered(peach_damage::box(left, top, right, bottom));
#ifndef PEACH_GUEST
    if (sink.trace && walkDamageTraces.size() + 8 <= kMaxWalkDamageTraceDoubles) {
        walkDamageTraces.push_back(static_cast<double>(ints(slot)[kTag]));
        walkDamageTraces.push_back(static_cast<double>(kind));
        walkDamageTraces.push_back(left);
        walkDamageTraces.push_back(top);
        walkDamageTraces.push_back(right);
        walkDamageTraces.push_back(bottom);
        walkDamageTraces.push_back(before);
        walkDamageTraces.push_back(sourceArea(accumulator));
    }
#endif
}

// a host composite settled against its last composite, under the matrix,
// opacity and scroll in the state lanes: its painted bounds (the box past its
// effect `outsets` through the matrix, cut by the cull clip while the matrix
// keeps axes aligned), the old and new damage a
// re-record or a changed composite makes, or a full repair for a raster
// sampled at another linear part, and the capture. a host that never recorded
// (null) has no last composite. returns the compare bits and kSettlePrevious
int settleComposite(peach_host::Host* host, int slot, double x, double y, double w, double h,
                    const Clip* clip, const double* outsets, double dpr, const DamageSink& sink,
                    int flags) {
    double* lanes = hosts.state;
    const double* m = lanes + peach_host::kStateMatrix;
    peach_damage::Damage bounds = peach_damage::kNoDamage;
    if (w > 0 && h > 0) {
        const double leftEdge = x - outsets[0];
        const double topEdge = y - outsets[1];
        const double right = x + w + outsets[2];
        const double bottom = y + h + outsets[3];
        Rect projected;
        if (!projectedBounds(m, leftEdge, topEdge, right - leftEdge, bottom - topEdge, projected)) {
            bounds = peach_damage::kFullDamage;
        } else {
            bounds = {projected.x / dpr, projected.y / dpr, (projected.x + projected.w) / dpr,
                      (projected.y + projected.h) / dpr, false, false};
            if (clip && m[1] == 0 && m[3] == 0 && m[6] == 0 && m[7] == 0 && m[8] == 1) {
                bounds.left = std::max(bounds.left, clip->left);
                bounds.top = std::max(bounds.top, clip->top);
                bounds.right = std::min(bounds.right, clip->right);
                bounds.bottom = std::min(bounds.bottom, clip->bottom);
            }
        }
    }
    double* b = lanes + peach_host::kStateBounds;
    b[0] = bounds.none ? 0 : 1;
    b[1] = bounds.full ? -INFINITY : bounds.left;
    b[2] = bounds.full ? -INFINITY : bounds.top;
    b[3] = bounds.full ? INFINITY : bounds.right;
    b[4] = bounds.full ? INFINITY : bounds.bottom;
    const int result = host ? hosts.compareComposite(*host) : 0;
    const double* p = lanes + peach_host::kStatePreviousBounds;
    const bool hasPrevious = host && p[0] != 0;
    const bool full = p[1] == -INFINITY && p[2] == -INFINITY;
    const peach_damage::Damage previous{p[1], p[2], p[3], p[4], full, false};
    const bool rebuild = flags & kSettleRebuild;
    const bool changed = !(result & peach_host::kCompositeMatches);
    if (rebuild && hasPrevious) addHostDamage(sink, slot, previous, kContentOld);
    const bool repair = hasPrevious && changed &&
                        (result & peach_host::kCompositeLinearChanged) && subtreeHoldsRaster(slot);
    if (repair) {
        // a full current paint already repaired every vacated pixel
        if ((flags & kSettleDamageClip) && sink.damageId) damages.at(sink.damageId).forceFull = true;
        addHostDamage(sink, slot, peach_damage::kFullDamage, kMovedRaster);
    } else if (!rebuild && changed && hasPrevious) {
        addHostDamage(sink, slot, previous, kMovedOld);
    }
    if (!repair && (rebuild || changed || !hasPrevious) && !bounds.none)
        addHostDamage(sink, slot, bounds, rebuild ? kContentNew : kMovedNew);
    if (host && (flags & kSettleCapture)) hosts.captureComposite(*host);
    return result | (hasPrevious ? kSettlePrevious : 0);
}

// a replayed host that moved, or took a new linear part or opacity: the
// damage and bookkeeping its composite does for a change that records
// nothing, under the matrix and opacity that composite reads. a host whose
// record a prewarm published has never composited, so its first replay is
// its first composite
void hostMoved(const Walk& walk, int slot, double x, double y, double w, double h,
               const Clip* clip) {
    const Layer* layer = layers.find(slot);
    peach_host::Host* host = layer ? hosts.find(layer->host) : nullptr;
    if (!host) peach_fatal("the paint walk moved a host without its composite");
    // a scroll strip rasters in strip space, which says nothing about where the
    // host sits on screen: the screen composite stays the one the next frame
    // settles against
    if (scrollRaster) return;
    hostMoves++;
    const double* d = doubles(slot);
    double* lanes = hosts.state;
    const SkMatrix total = walk.canvas->getTotalMatrix();
    for (int i = 0; i < 9; i++) lanes[peach_host::kStateMatrix + i] = total.get(i);
    lanes[peach_host::kStateOpacity] = d[kOpacity];
    lanes[peach_host::kStateScrollX] =
            host->composited ? host->compositeScrollX : std::isfinite(d[kScrollX]) ? d[kScrollX] : 0;
    lanes[peach_host::kStateScrollY] =
            host->composited ? host->compositeScrollY : std::isfinite(d[kScrollY]) ? d[kScrollY] : 0;
    double outsets[4] = {0, 0, 0, 0};
    if (w > 0 && h > 0 && (ints(slot)[kFlags] & kDamageOutsets))
        effectOutsets(slot, w, h, (ints(slot)[kPaintBits] & kPaintClip) != 0, true, outsets);
    const DamageSink sink = {walk.damageId, walk.viewRight, walk.viewBottom,
                             (walk.flags & kWalkDebugDamage) != 0};
    const int result = settleComposite(host, slot, x, y, w, h, clip, outsets, walk.dpr, sink,
                                       kSettleCapture | (walk.damage ? kSettleDamageClip : 0));
    if (!(result & peach_host::kCompositeMatches)) {
        host->lastMotionMs = walk.frameMs;
        if (layer && layer->settleAtMs != INFINITY) {
            layers.at(slot).settleAtMs = walk.frameMs + hosts.params.densitySettleMs;
        }
    }
}

// slots whose host composite, run by the walk, deferred a texture promotion
// to another paint, which javascript asks for after the walk
std::vector<int32_t> hostContinues;
std::vector<int32_t> hostContinuesTaken;

// the host recording node `slot`'s children, which its layer names
peach_host::Host* slotHost(int slot) {
    const Layer* layer = layers.find(slot);
    return layer && layer->host ? hosts.find(layer->host) : nullptr;
}

peach_host::Host* createSlotHost(int slot) {
    auto* host = hosts.find(hosts.create());
    host->slot = slot;
    layers.at(slot).host = host->id;
    peach_scene_node_flag(slot, kJsBoundary | kJsBoundaryDirty, 1);
    return host;
}

bool presentsHostLayers(const Walk& walk) {
    constexpr int offscreen = kWalkRecording | kWalkPrewarm | kWalkPortal | kWalkNoReplay |
                             kWalkMaskedContent | kWalkBakedPass | kWalkLiveHosts;
    return walk.damageId && (walk.flags & kWalkGpuBacked) && !(walk.flags & offscreen) &&
           !walk.retaining && !walk.flatAncestor && !scrollRaster && !tableRaster;
}

extern "C" void peach_host_retire(int slot);

// gpu-backed walks already retain static subtrees via RetainedPaint and move
// scrolling surfaces via promoted layers; auto-retained scroll hosts (reason 3)
// would only split Graphite passes via promoteRaster and break RetainedPaint
bool autoRetainedGpu(const Walk& walk, int slot) {
    if (!(walk.flags & kWalkGpuBacked) || peach_paint::policyLayerHostReason(slot) != 3)
        return false;
    if ((ints(slot)[kFlags] & kJsBoundary) && presentsHostLayers(walk))
        peach_host_retire(slot);
    return true;
}

void publishLayerHost(const Walk& walk, peach_host::Host& host) {
    if (host.layerHostChecked || !host.current || host.slot < 0 || !presentsHostLayers(walk))
        return;
    const int slot = host.slot;
    const auto& facts = peach_paint::nodeFacts(slot);
    if (!facts.clientInputs || !facts.surface || slotHost(slot) != &host) return;
    const auto node = peach_scene_node_handle(slot);
    if (!peach_scene_node_valid(node)) return;
    host.layerHostChecked = true;
    if (host.external || host.chunks.empty() || host.recordSwiftUIOpacity != 1 ||
        peach_paint::policyKind(slot, "scrollview") ||
        (ints(slot)[kPaintBits] & (kPaintGlass | kPaintMaterial | kPaintMixBlend)))
        return;
    std::array<double, 4> bounds{INFINITY, INFINITY, -INFINITY, -INFINITY};
    for (const auto& chunk : host.chunks) {
        if (chunk.kind != peach_host::kPicture || !chunk.picture || chunk.program ||
            !chunk.hasBounds)
            return;
        bounds[0] = std::min(bounds[0], chunk.bounds.left);
        bounds[1] = std::min(bounds[1], chunk.bounds.top);
        bounds[2] = std::max(bounds[2], chunk.bounds.right);
        bounds[3] = std::max(bounds[3], chunk.bounds.bottom);
    }
    const peach_composite::LayerHostKey key{node, facts.surface, facts.generation};
    host.layerHostRevision = peach_composite::publishLayerHost(key, bounds);
    if (host.layerHostRevision) host.layerHost = key;
}

// why the host recording node `slot`'s children records them again under
// these facts, 0 while its chunks hold: the node's content changed, its scroll
// origin moved, it never recorded, a font registered since, or the paint
// stamp, scale or swiftui opacity changed. no host has recorded nothing
constexpr int kReasonDirty = 1;
constexpr int kReasonOrigin = 2;
constexpr int kReasonFirst = 4;
constexpr int kReasonFont = 8;
constexpr int kReasonScheme = 16;
// not a cause: the walk does not replay, so javascript answers even a host
// whose chunks hold
int recordReasons(const peach_host::Host* host, int slot, double stamp, double font, double dpr,
                  double opacity, double originX, double originY) {
    const int dirty = (ints(slot)[kFlags] & kJsBoundaryDirty) ? kReasonDirty : 0;
    if (!host) return dirty | kReasonOrigin | kReasonFirst | kReasonFont | kReasonScheme;
    return dirty |
           (host->originX != originX || host->originY != originY ? kReasonOrigin : 0) |
           (std::isnan(host->recordStamp) || (!host->current && !dirty) ? kReasonFirst : 0) |
           (host->recordFont != font ? kReasonFont : 0) |
           (host->recordStamp != stamp || host->recordDpr != dpr ||
                            host->recordSwiftUIOpacity != opacity
                    ? kReasonScheme
                    : 0);
}

// whether `host` draws node `slot` as one of its layer or live chunks
bool hostDraws(const peach_host::Host& host, int slot) {
    for (const peach_host::Chunk& chunk : host.chunks)
        if (chunk.kind != peach_host::kPicture && chunk.slot == slot) return true;
    return false;
}

// the recording of the host in `slot` survives a move of its own layer and
// live children; the frame's damage reads that flag
void finishHostRecord(peach_host::Host& host, double stamp, double font, double originX,
                      double originY, double dpr, double swiftUIOpacity) {
    const int slot = host.slot;
    for (const peach_host::Chunk& chunk : host.chunks) {
        if (chunk.kind == peach_host::kPicture) continue;
        const int32_t* child = ints(chunk.slot);
        if (child[kParent] == slot && !(child[kFlags] & kHoisted))
            peach_scene_node_flag(chunk.slot, kLiveChunk, 1);
    }
    host.current = true;
    host.records++;
    host.recordStamp = stamp;
    host.recordFont = font;
    host.recordDpr = dpr;
    host.recordSwiftUIOpacity = swiftUIOpacity;
    host.originX = originX;
    host.originY = originY;
    peach_scene_node_flag(slot, kJsBoundaryDirty, 0);
}

// the host of a layer that missed, when the walk composites it itself: its
// chunks are current (recorded under this walk's paint stamp and font
// generation at its own scroll origin) and every chunk has a scene slot
peach_host::Host* currentHost(const Walk& walk, int slot, float childAlpha) {
    peach_host::Host* host = slotHost(slot);
    if (!host || !host->current || host->compositing) return nullptr;
    const double* d = doubles(slot);
    const double scrollX = std::isfinite(d[kScrollX]) ? d[kScrollX] : 0;
    const double scrollY = std::isfinite(d[kScrollY]) ? d[kScrollY] : 0;
    if (host->recordStamp != walk.paintEpoch || host->recordFont != walk.fontGeneration ||
        host->recordDpr != walk.dpr ||
        !(std::fabs(host->recordSwiftUIOpacity - childAlpha) <= 1e-6) ||
        host->originX != -scrollX || host->originY != -scrollY)
        return nullptr;
    return host;
}

// the composite of a host whose chunks are current: it settles against the
// last composite under the matrix, opacity and scroll it composites under,
// then composites the chunks with each nested or live chunk visited here, and
// in a walk that replays publishes the layer when the composite changed
// nothing it cannot replay. `record` carries a record's answer and a pass's
// composite flags

void compositeHost(Walk& walk, peach_host::Host& host, int slot, double x, double y, double w,
                   double h, const Clip* clip, bool clips, double childX, double childY,
                   double txOffX, double txOffY, const Clip* childClip, double pathGen,
                   int record) {
    const double* d = doubles(slot);
    double* lanes = hosts.state;
    const SkMatrix total = walk.canvas->getTotalMatrix();
    for (int i = 0; i < 9; i++) lanes[peach_host::kStateMatrix + i] = total.get(i);
    lanes[peach_host::kStateOpacity] = d[kOpacity];
    lanes[peach_host::kStateScrollX] = std::isfinite(d[kScrollX]) ? d[kScrollX] : 0;
    lanes[peach_host::kStateScrollY] = std::isfinite(d[kScrollY]) ? d[kScrollY] : 0;
    double outsets[4] = {0, 0, 0, 0};
    if (w > 0 && h > 0 && (ints(slot)[kFlags] & kDamageOutsets))
        effectOutsets(slot, w, h, (ints(slot)[kPaintBits] & kPaintClip) != 0, true, outsets);
    const DamageSink sink = {walk.damageId, walk.viewRight, walk.viewBottom,
                             (walk.flags & kWalkDebugDamage) != 0};
    // a scroll strip settles without capturing, as hostMoved does
    // a flat bake's recorder is not the live surface's coordinate space
    const int flags = (scrollRaster || (record & peach_host::kFlatBake) ? 0 : kSettleCapture) |
                      (walk.damage ? kSettleDamageClip : 0) |
                      ((record & kHostRecordRepaints) ? kSettleRebuild : 0);
    const int settled =
            settleComposite(&host, slot, x, y, w, h, clip, outsets, walk.dpr, sink, flags);
    const bool replay = hostReplays(walk, slot) && !(record & kHostRecordRebuilt) &&
                        (settled & kSettlePrevious) &&
                        (settled & peach_host::kCompositeScrollMatches);
    double* in = hosts.input;
    in[peach_host::kInX] = x;
    in[peach_host::kInY] = y;
    in[peach_host::kInW] = w;
    in[peach_host::kInH] = h;
    in[peach_host::kInDpr] = walk.dpr;
    in[peach_host::kInFrameMs] = walk.frameMs;
    in[peach_host::kInFlags] =
            host.styleFlags | (d[kOpacity] == 1 ? 0 : peach_host::kTranslucent) |
            ((settled & peach_host::kCompositeLinearChanged) ? peach_host::kLinearChanged : 0) |
            (clips ? peach_host::kClip : 0) |
            ((walk.flags & kWalkMotionEnded) ? peach_host::kMotionEnded : 0) |
            (replay ? peach_host::kReplay : 0) | (walk.damage ? peach_host::kDamage : 0) |
            ((record & kHostRecordRebuilt) ? peach_host::kRebuild : 0) | (record & kHostRecordPass) |
            (walk.flatAncestor ? peach_host::kFlatAncestor : 0);
    in[peach_host::kInSlot] = slot;
    in[peach_host::kInDamage] = walk.damage ? walk.damage->left : 0;
    in[peach_host::kInDamage + 1] = walk.damage ? walk.damage->top : 0;
    in[peach_host::kInDamage + 2] = walk.damage ? walk.damage->right : 0;
    in[peach_host::kInDamage + 3] = walk.damage ? walk.damage->bottom : 0;
    in[peach_host::kInChildX] = childX;
    in[peach_host::kInChildY] = childY;
    in[peach_host::kInStamp] = walk.paintEpoch;
    in[peach_host::kInFont] = walk.fontGeneration;
    in[peach_host::kInSwiftUIOpacity] = childOpacity(walk, slot);
    in[peach_host::kInLayoutVersion] = walk.layoutVersion;
    double m[9];
    for (int i = 0; i < 9; i++) m[i] = total.get(i);
    in[peach_host::kInDensity] = peach_host::compositeDensity(m, walk.dpr);
    hosts.nativeChild = [&walk, &host, slot, childX, childY, txOffX, txOffY, childClip,
                         pathGen](int index, bool flatAncestor) {
        const int child = host.chunks[static_cast<size_t>(index)].slot;
        double entryX = childX;
        double entryY = childY;
        double entryPathGen = pathGen;
        entryOrigin(slot, child, entryX, entryY, entryPathGen);
        // under a flattening texture the child's hosts replay nothing and
        // composite no texture of their own
        const int flags = walk.flags;
        const bool fade = walk.fadeNoReplay;
        const bool outer = walk.flatAncestor;
        if (flatAncestor) {
            walk.flags |= kWalkNoReplay;
            walk.fadeNoReplay = false;
            walk.flatAncestor = true;
        }
        visit(walk, child, entryX, entryY, txOffX, txOffY, childClip, entryPathGen, true);
        walk.flags = flags;
        walk.fadeNoReplay = fade;
        walk.flatAncestor = outer;
    };
    // a moving picture draws from its backing image, as the layer's replay
    // does, so a composite between replays samples the same backing store
    peach_replay::Scope observation(walk.frameMs, slot, !walk.retaining && !(walk.flags & kWalkRecording));
    const bool appMotion = (walk.flags & kWalkAppMotion) && !(walk.flags & kWalkRecording);
    if (!appMotion && !(walk.flags & kWalkRecording) && !scrollRaster) {
        for (const auto& chunk : host.chunks)
            if (backings.setMotion(walk.canvas, chunk.picture, walk.dpr, false))
                peach_backdrop::bumpSubtreeDataGen(slot);
    }
    if (appMotion && !scrollRaster && !host.external && !total.hasPerspective()) {
        const bool linearChanged = (settled & peach_host::kCompositeLinearChanged) != 0;
        hosts.nativeMotion = [&walk, slot, linearChanged](const peach_host::Chunk& chunk,
                                                          double x, double y) {
            if (!chunk.picture || chunk.program || !chunk.hasBounds) return false;
            // another view's motion must not change a stationary picture's coverage
            if (!linearChanged && !backingInMotion(walk, chunk.picture)) return false;
            const auto& b = chunk.bounds;
            return backingDraw(walk, slot, chunk.picture, SkRect::MakeLTRB(b.left, b.top, b.right, b.bottom),
                               x, y);
        };
    }
    hosts.nativeBake = [&walk, x, y, childX, childY](SkSurface* surface, int child) {
        const int flags = (walk.flags & kWalkInputFlags &
            ~(kWalkPrewarm | kWalkRecording | kWalkAppMotion | peach_paint::kWalkImageHistoryPartial)) |
            kWalkFlatBakeContext | kWalkBakedPass | kWalkNoViewportCull |
            kWalkNoReplay | kWalkNoGlassReplay;
        if (walk.excluded)
            std::copy(walk.excluded->begin(), walk.excluded->end(),
                      peach_paint_excluded_input(walk.excluded->size()));
        peach_paint_walk(surface->getCanvas(), surface, child, 1, childX - x, childY - y,
                         flags, 0, 0, 0, 0, 0, 0, 0, walk.dpr, surface->width(),
                         surface->height(), walk.layoutVersion, walk.floor, walk.paintEpoch,
                         walk.fontGeneration, 0, 0, 0, 0, 0, 0, walk.frameMs, walk.swiftUIOpacity,
                         walk.deviceScale, peach::pointerLane(callerFonts));
    };
    const int result = hosts.composite(host, walk.canvas, walk.canvas->getSurface(), layers);
    publishLayerHost(walk, host);
    // negative slots mark picture hosts, including native replays.
    paintedImages.push_back(~slot);
    if (walk.retainedStats) {
        walk.retainedStats[5]++;
        if (record & kHostRecordRebuilt) walk.retainedStats[kBoundaryRecords]++;
    }
    if (result & peach_host::kContinue) hostContinues.push_back(slot);
    if (!(result & peach_host::kPublished)) layers.drop(slot);
    if (host.disposePending) peach_host_retire(slot);
}

int recordNatively(Walk& walk, int slot, peach_host::Host& host, double x, double y,
                   double childX, double childY, double txOffX, double txOffY, float childAlpha,
                   int reasons, bool prewarm);

peach_host::Host* recordHost(Walk& walk, int slot, double x, double y, double txOffX,
                             double txOffY, const Clip* clip, float childAlpha, int& record) {
    if (ints(slot)[kFirstChild] < 0) return nullptr;
    const bool client = kClientPaintWalk && peach_paint::nodeFacts(slot).clientInputs;
    if (client && !clientHostLayerEnabled(walk, slot)) return nullptr;
    const bool pass = !hostReplays(walk, slot);
    auto* held = slotHost(slot);
    if (!held) held = createSlotHost(slot);
    if (held->compositing || held->recording) return nullptr;
    const double* d = doubles(slot);
    const double originX = -(std::isfinite(d[kScrollX]) ? d[kScrollX] : 0);
    const double originY = -(std::isfinite(d[kScrollY]) ? d[kScrollY] : 0);
    const int reasons = recordReasons(held, slot, walk.paintEpoch, walk.fontGeneration, walk.dpr,
                                      childAlpha, originX, originY);
    if (!reasons && !pass) return nullptr;
    const int styleFlags = peach_paint_host_flags(slot, 1) |
            (peach_paint::policyTrue(peach_paint::policyStyle(slot, "_repaintBoundary"))
                     ? peach_host::kRepaintBoundary
                     : 0);
    double childTxOffX = txOffX;
    double childTxOffY = txOffY;
    bool axisAligned = true;
    if (ints(slot)[kFlags] & kTransform) {
        double matrix[9];
        paintMatrix(slot, x, y, matrix);
        axisAligned = matrix[1] == 0 && matrix[3] == 0 && matrix[6] == 0 && matrix[7] == 0 &&
                      matrix[8] == 1;
        if (axisAligned) {
            childTxOffX += matrix[2];
            childTxOffY += matrix[5];
        }
    }
    const bool exact = walk.flags & (kWalkForceHostRecord | kWalkJsImage);
    if (pass && !(walk.flags & kWalkHostPrewarm)) layers.drop(slot);
    const int profileFlags = client && pass ? peach_host_client_flags : 0;
    const int passFlags = profileFlags | (pass ?
        ((walk.flags & kWalkFlatBakeContext || flattenCanvas) ? peach_host::kFlatBake : 0) |
        ((walk.flags & kWalkHostFlatAncestor) ? peach_host::kFlatAncestor : 0) |
        (exact ? peach_host::kNoBlit : 0) : 0);
    int result = kHostRecorded;
    if (reasons || exact) {
        result = recordNatively(walk, slot, *held, x, y, x - d[kScrollX], y - d[kScrollY],
                                childTxOffX, childTxOffY, childAlpha, reasons, false);
    } else if (!(passFlags & peach_host::kFlatBake)) {
        ++held->replays;
    }
    if (!(result & kHostRecorded)) return nullptr;
    // read after the callback: the record can dispose and create hosts
    peach_host::Host* host = slotHost(slot);
    if (!host) return nullptr;
    host->styleFlags = styleFlags;
    host = currentHost(walk, slot, childAlpha);
    // forced records and records that changed more than content repaint their old and new bounds
    const bool repaints = (reasons & ~kReasonDirty) || ((result | passFlags) & peach_host::kNoBlit);
    if (host) record = result | passFlags | (repaints ? kHostRecordRepaints : 0);
    return host;
}

// an idle prewarm search's host: native budgets its recorded chunks,
// then they publish for a host the walk culled before it had a record and, on
// a realize pass, draw so their first replay compiles nothing on the visible
// frame; its live and nested chunks visit here. one javascript declines walks
// its children live
[[clang::noinline]] void prewarmHost(Walk& walk, int slot, double x, double y, double w, double h, bool clips,
                 double childX, double childY, double childTxOffX, double childTxOffY,
                 const Clip* childClip, double pathGen, float childAlpha, double opacity) {
    if (!clientHostLayerEnabled(walk, slot)) {
        walkChildren(walk, slot, childX, childY, childTxOffX, childTxOffY, childClip, pathGen);
        return;
    }
    if (!withinPrewarmReach(x, y, w, h)) {
        leavePrewarmUnfinished(false);
        return;
    }
    const double* d = doubles(slot);
    auto* host = slotHost(slot);
    if (host && host->recording) {
        walkChildren(walk, slot, childX, childY, childTxOffX, childTxOffY, childClip, pathGen);
        return;
    }
    const int reasons =
            recordReasons(host, slot, walk.paintEpoch, walk.fontGeneration, walk.dpr,
                          childAlpha, -(std::isfinite(d[kScrollX]) ? d[kScrollX] : 0),
                          -(std::isfinite(d[kScrollY]) ? d[kScrollY] : 0));
    const bool realize = prewarmRealize;
    if (reasons && !prewarmOutOfBudget(true)) {
        if (!host) host = createSlotHost(slot);
        recordNatively(walk, slot, *host, x, y, childX, childY, childTxOffX, childTxOffY,
                       childAlpha, reasons, true);
        host = slotHost(slot);
    }
    if (!host || host->chunks.empty()) return;
    const int answer = peach_paint::nodeFacts(slot).clientInputs ? peach_host_client_flags : 0;
    double* in = hosts.input;
    in[peach_host::kInX] = x;
    in[peach_host::kInY] = y;
    in[peach_host::kInW] = w;
    in[peach_host::kInH] = h;
    in[peach_host::kInDpr] = walk.dpr;
    in[peach_host::kInFrameMs] = walk.frameMs;
    // a record that holds replays its pictures, unless the pass blits nothing.
    // read after the callback: javascript can move the table
    d = doubles(slot);
    const int noBlit = walk.flags & (kWalkForceHostRecord | kWalkJsImage) ? peach_host::kNoBlit : 0;
    const bool holds = !noBlit &&
                       !recordReasons(host, slot, walk.paintEpoch, walk.fontGeneration, walk.dpr,
                                      childAlpha, -(std::isfinite(d[kScrollX]) ? d[kScrollX] : 0),
                                      -(std::isfinite(d[kScrollY]) ? d[kScrollY] : 0));
    in[peach_host::kInFlags] = (answer & ~kHostRecorded) | noBlit | peach_paint_host_flags(slot, opacity) |
                               (holds ? peach_host::kReplay : 0) |
                               (realize ? peach_host::kRealize : 0);
    in[peach_host::kInSlot] = slot;
    for (int i = 0; i < 4; i++) in[peach_host::kInDamage + i] = 0;
    in[peach_host::kInChildX] = childX;
    in[peach_host::kInChildY] = childY;
    in[peach_host::kInStamp] = walk.paintEpoch;
    in[peach_host::kInFont] = walk.fontGeneration;
    in[peach_host::kInSwiftUIOpacity] = childAlpha;
    in[peach_host::kInLayoutVersion] = walk.layoutVersion;
    in[peach_host::kInDensity] = 0;
    hosts.nativeChild = [&walk, host, slot, childX, childY, childTxOffX, childTxOffY, childClip,
                         pathGen](int index, bool) {
        const int child = host->chunks[static_cast<size_t>(index)].slot;
        double entryX = childX;
        double entryY = childY;
        double entryPathGen = pathGen;
        entryOrigin(slot, child, entryX, entryY, entryPathGen);
        visit(walk, child, entryX, entryY, childTxOffX, childTxOffY, childClip, entryPathGen,
              true);
    };
    const int result = hosts.prewarm(*host, walk.canvas, walk.canvas->getSurface(), layers);
    prewarmSlice.counts[2] += hosts.realized[peach_host::kRealizePromotions - peach_host::kRealizeChunkReplays];
    prewarmSlice.counts[3] += hosts.realized[peach_host::kRealizeChunkReplays - peach_host::kRealizeChunkReplays];
    prewarmSlice.counts[4] += hosts.realized[peach_host::kRealizeRasterBlits - peach_host::kRealizeChunkReplays];
}

// drawNodeImpl's painted box: its position plus a sticky header's pin, then
// hairlines snapped to the device pixel grid. false, before the snap, for a
// box with no area


extern "C" int peach_image_paint_op(int op, int slot, SkCanvas* canvas, SkSurface* surface);
extern "C" int peach_host_finish_record(int id, double stamp, double font, double originX,
    double originY, double dpr, double opacity, double wireframe, int phase, int prewarm);

void attachHostChunks(peach_host::Host& host) {
    peach_backdrop::invalidate(host.slot);
    hosts.setChunks(host, std::move(recordedChunks), lastFlatDep != 0);
    recordedChunks.clear();
}

bool recordingLeafDeferred = false;

int recordNatively(Walk& walk, int slot, peach_host::Host& host, double x, double y,
                   double childX, double childY, double txOffX, double txOffY, float childAlpha,
                   int reasons, bool prewarm) {
    if (!kClientPaintWalk) return 0;
    const auto id = host.id;
#ifndef PEACH_GUEST
    const bool client = peach_paint::nodeFacts(slot).clientInputs && peach_host_client_flags;
#endif
    const bool exact = walk.flags & (kWalkForceHostRecord | kWalkJsImage);
    const double wireframe = peach_wireframe::state().epoch * 2 +
        (peach_wireframe::state().structural && peach_wireframe::state().scope[0]);
    const auto* d = doubles(slot);
    const double originX = -(std::isfinite(d[kScrollX]) ? d[kScrollX] : 0);
    const double originY = -(std::isfinite(d[kScrollY]) ? d[kScrollY] : 0);
    const int reuse = peach_host_finish_record(
        id, walk.paintEpoch, walk.fontGeneration, originX, originY, walk.dpr, childAlpha,
        wireframe, (reasons & kReasonOrigin) || exact ? 1 : 0, prewarm);
    if (reuse == 1) {
        host.invalidationCause = 0;
        return kHostRecorded;
    }
    layers.drop(slot);
    hosts.release(host, 2);
    auto& cache = peach_image::image_cache();
    cache.picture_begin();
    const bool leafDeferredBefore = std::exchange(recordingLeafDeferred, false);
#ifndef PEACH_CORE_ABI
    const int deferredBefore = peach_image_paint_op(5, 0, nullptr, nullptr);
#endif
    host.recording = true;
    {
        const int flags = (walk.flags & kWalkInputFlags & ~kWalkPrewarm) | kWalkRecording |
                          kWalkNoViewportCull | kWalkNoReplay | kWalkNoGlassReplay;
        const int width = static_cast<int>(std::lround(walk.viewRight * walk.dpr));
        const int height = static_cast<int>(std::lround(walk.viewBottom * walk.dpr));
        recordHostChunks(slot, childX - x, childY - y, walk.dpr,
                         [&](SkCanvas* target, int child, double cx, double cy) {
                             if (walk.excluded) excludedInput = *walk.excluded;
                             return peach_paint_walk(
                                 target, walk.surface, child, 1, cx, cy, flags, txOffX, txOffY,
                                 0, 0, 0, 0, 0, walk.dpr, width, height, walk.layoutVersion,
                                 walk.floor, walk.paintEpoch, walk.fontGeneration,
                                 walk.damage ? 1 : 0, walk.damage ? walk.damage->left : 0,
                                 walk.damage ? walk.damage->top : 0, walk.damage ? walk.damage->right : 0,
                                 walk.damage ? walk.damage->bottom : 0,
                                 walk.damageId, walk.frameMs, childAlpha, walk.deviceScale,
                                 peach::pointerLane(callerFonts));
                         });
    }
    const bool leafDeferred = std::exchange(recordingLeafDeferred, leafDeferredBefore);
#ifdef PEACH_CORE_ABI
    const bool deferred = leafDeferred;
#else
    const bool deferred = leafDeferred || peach_image_paint_op(5, deferredBefore, nullptr, nullptr) == 1;
#endif
    host.recording = false;
    const bool held = !deferred && !host.disposePending && !host.releasePending;
    cache.picture_end(held ? id : 0);
    if (!held) {
        recordedChunks.clear();
        if (host.disposePending) peach_host_retire(slot);
        else {
            host.releasePending = false;
            host.releaseReason = 0;
            peach_scene_node_flag(slot, kJsBoundaryDirty, 1);
        }
        return 0;
    }
    attachHostChunks(host);
    peach_host_finish_record(id, walk.paintEpoch, walk.fontGeneration, originX, originY,
                             walk.dpr, childAlpha, wireframe, 2, prewarm);
    host.invalidationCause = 0;
    return kHostRecorded | kHostRecordRebuilt;
}


}  // namespace peach_walk

// a transform writer enrolls the slot even when it removes the transform,
// so the next frame forgets any previous raster basis.
extern "C" EMSCRIPTEN_KEEPALIVE void peach_scene_raster_candidate(int slot) {
    if (slot >= 0 && rasterCandidates.try_emplace(slot).second) {
        markRasterCandidate(slot, true);
        rasterActiveHosts.insert(slot);
    }
}

void peach_host::appendCounterStats(std::string& out) {
    peach::diagnostics::appendCounters(out, kCounterNames, hosts.totals);
}

// host images, bytes and flattened bytes, followed by the text backing ledger.
extern "C" EMSCRIPTEN_KEEPALIVE double* peach_host_ledger() {
    static double out[8];
    out[0] = hosts.ledger.images;
    out[1] = hosts.ledger.bytes;
    out[2] = hosts.ledger.flattenBytes;
    std::copy_n(textBackingLedger, 4, out + 3);
    out[7] = hosts.ledger.pictures;
    return out;
}

// scaled text needs additional strikes; retain them across motion
[[maybe_unused]] const size_t fontCacheLimit =
    SkGraphics::SetFontCacheLimit(8 * 1024 * 1024);
#ifdef __EMSCRIPTEN__
// bound live FreeType/HarfBuzz strike contexts inside wasm's 768 MiB heap
[[maybe_unused]] const int fontCacheCountLimit =
    SkGraphics::SetFontCacheCountLimit(512);
#endif

#ifdef __EMSCRIPTEN__
// skia's legacy N32 blitters compute source-over as dst * (256 - a) >> 8, a level below the gpu
// and ios; wasm has no 8-bit raster pipeline, so the pipeline blitter blends in float at no cost
extern bool gSkForceRasterPipelineBlitter;
[[maybe_unused]] const bool rasterBlendsInFloat = gSkForceRasterPipelineBlitter = true;
#endif

// a new frame's promotion budget
extern "C" EMSCRIPTEN_KEEPALIVE void peach_host_frame() {
  PEACH_HOST_FRAME_SCOPE;
    peach_style_store::settleStyleEntries();
    hosts.beginFrame();
}

// the site check (site_gate.h), called once a module loads with the license
// a custom build carries; 1 when this page renders
extern "C" EMSCRIPTEN_KEEPALIVE int peach_site_open(const char* license, int length) {
    return peach_site::open(license, static_cast<size_t>(length));
}


// a retired node's host goes with it
extern "C" void peach_host_retire(int slot) {
    peach_host::Host* host = slotHost(slot);
    if (!host) return;
    host->withdrawLayerHost();
    if (host->compositing || host->recording) {
        host->disposePending = true;
        return;
    }
    layers.at(slot).host = 0;
    peach_scene_node_flag(slot, kJsBoundary | kJsBoundaryDirty, 0);
    layers.drop(slot);
    hosts.dispose(host->id);
}

extern "C" void peach_host_note_invalidation(int edited, int original, int cause) {
    if (auto* host = slotHost(edited)) {
        ++host->invalidations;
        host->invalidationCause = cause;
    }
    if (edited != original && !slotHost(original) && peach_paint::policyLayerHostReason(original)) {
        auto* seeded = createSlotHost(original);
        ++seeded->invalidations;
        seeded->invalidationCause = cause;
    }
    peach_paint_prewarm_queue(edited);
}

extern "C" EMSCRIPTEN_KEEPALIVE double peach_host_boundary(
    uint32_t slot, uint32_t generation, int op, int arg) {
    const auto handle = peach_scene_node_handle(slot);
    if (!handle || (handle >> 32) != generation) return 0;
    auto* host = slotHost(slot);
    if (op == 0) {
        if (!host) host = createSlotHost(slot);
        return host->id;
    }
    if (op == 3 || op == 4) {
        int released = 0;
        const auto visit = [&](auto&& visit, int current) -> void {
            if (op == 4 && arg) {
                for (int child = ints(current)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
                    visit(visit, child);
            }
            auto* owner = slotHost(current);
            if (op == 4) {
                if (owner) peach_host_retire(current);
                else layers.drop(current);
            } else {
                if (owner && !owner->compositing && !owner->recording) {
                    layers.drop(current);
                    released += hosts.releaseCaches(*owner) != 0;
                }
                for (int child = ints(current)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
                    visit(visit, child);
            }
        };
        visit(visit, slot);
        return released;
    }
    if (op == 6) {
        if (arg) {
            const bool hosted = peach_paint::policyLayerHostReason(slot) != 0;
            if (!hosted) peach_host_retire(slot);
            if (!hosted || arg == 1) return 0;
        }
        bool frame = false;
        for (double key : paintStyleInput) {
            const auto flags = peach_paint::boundaryStyleFlags(uint32_t(key));
            if (!(flags & peach_paint::kKeyChildContentPreserving)) return 0;
            frame |= (flags & peach_paint::kKeyFrame) != 0;
        }
        if (frame) layers.drop(slot);
        return 1;
    }
    if (!host) return 0;
    switch (op) {
        case 1: {
            static double out[8];
            out[0] = host->id;
            out[1] = host->records;
            out[2] = host->replays;
            out[3] = host->invalidations;
            out[4] = host->invalidationCause;
            out[5] = host->recording;
            const auto& cause = peach_paint::paintStrings[host->invalidationCause];
            out[6] = reinterpret_cast<uintptr_t>(cause.data());
            out[7] = cause.size();
            return reinterpret_cast<uintptr_t>(out);
        }
        case 2:
            layers.drop(slot);
            return hosts.release(*host, arg);
        case 5:
            if (arg) {
                host->invalidations++;
                host->invalidationCause = arg;
            } else host->invalidationCause = 0;
            return host->invalidations;
        case 7:
            return 1;
    }
    return 0;
}

extern "C" void peach_host_release_unpainted_images() {
    for (const int id : peach_image::image_cache().offscreen_pictures()) {
        if (auto* host = hosts.find(id)) {
            peach_scene_node_flag(host->slot, kJsBoundaryDirty, 1);
            layers.drop(host->slot);
            hosts.release(*host, 2);
        }
    }
}

// the last record's chunks become the scene slot's host record
extern "C" EMSCRIPTEN_KEEPALIVE int peach_host_record(int slot) {
    auto* host = slotHost(slot);
    if (!host) host = createSlotHost(slot);
    attachHostChunks(*host);
    return host->id;
}

// host `id`'s chunks as kind and child slot pairs, `count` of them in the
// first lane
extern "C" EMSCRIPTEN_KEEPALIVE int32_t* peach_host_chunks(int id, int countsOnly) {
    if (countsOnly) {
        static int32_t counts[3];
        std::fill_n(counts, 3, 0);
        if (const peach_host::Host* host = hosts.find(id)) {
            for (const auto& chunk : host->chunks) {
                if (chunk.kind >= 1 && chunk.kind <= 3) ++counts[chunk.kind - 1];
            }
        }
        return counts;
    }
    static std::vector<int32_t> out;
    out.assign(1, 0);
    if (const peach_host::Host* host = hosts.find(id)) {
        out[0] = static_cast<int32_t>(host->chunks.size());
        for (const peach_host::Chunk& chunk : host->chunks) {
            out.push_back(chunk.kind);
            out.push_back(chunk.slot);
        }
    }
    return out.data();
}

// the last host record's chunks as kind, child slot and live reason triples,
// `count` of them in the first lane
extern "C" EMSCRIPTEN_KEEPALIVE int32_t* peach_host_record_report() {
    static std::vector<int32_t> out;
    out.assign(1, static_cast<int32_t>(recordedReport.size() / 3));
    out.insert(out.end(), recordedReport.begin(), recordedReport.end());
    return out.data();
}

// whether node `slot`'s presentation backing changed since a host record
// read it
extern "C" EMSCRIPTEN_KEEPALIVE int peach_host_presentation_changed(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= presentationRead.size()) return 0;
    const uint8_t read = presentationRead[slot];
    if (read == 0 || (read == 2) == ((ints(slot)[kFlags] & kPresentationStyle) != 0))
        return 0;
    presentationRead[slot] = 0;
    return 1;
}

extern "C" int peach_host_edit_boundary(uint64_t node, int mutation, int invalidate, int cause);

extern "C" EMSCRIPTEN_KEEPALIVE double peach_host_client(
    int operation, int slot, uint32_t generation, int arg, int cause) {
    switch (operation) {
        case 0:
            peach_scroll_transition(arg != 0);
            return 0;
        case 1:
            peach_paint_prewarm_queue(slot);
            return 0;
        case 2:
            return peach_host_boundary(slot, generation, 7, 0);
        case 3:
            return peach_host_boundary(slot, generation, 3, 0);
        case 4:
            return peach_host_boundary(slot, generation, 4, arg);
        case 5:
            return peach_host_boundary(slot, generation, 1, 0);
        case 6:
            return peach_host_boundary(slot, generation, 6, arg);
        case 7:
        case 8: {
            if (slot < 0 || !generation) return -1;
            const uint64_t handle = (uint64_t(generation) << 32) | uint32_t(slot);
            if (peach_scene_node_handle(slot) != handle) return -1;
            if (operation == 8 && !peach_host_presentation_changed(slot)) return -1;
            return peach_host_edit_boundary(handle, arg, 1, cause);
        }
        case 9: {
            const auto* host = slotHost(slot);
            return host ? host->invalidations : 0;
        }
    }
    return 0;
}

extern "C" void peach_host_prune_boundary(uint64_t node) {
    const int slot = int(uint32_t(node));
    if (!node || peach_scene_node_handle(slot) != node) return;
    const auto generation = uint32_t(node >> 32);
    if (!peach_host_boundary(slot, generation, 7, 0)) return;
    if (!peach_paint_policy(slot, 0, 0)) peach_host_boundary(slot, generation, 4, 0);
}

// a recorded child's own geometry or paint changed; changing again within
// kMovingChildMs makes it a moving child
static void noteHostChildMoved(int slot) {
    if (slot < 0) return;
    const double now = peach::hostNow();
    if (static_cast<size_t>(slot) >= movedChildren.size())
        movedChildren.resize(static_cast<size_t>(slot) + 1);
    auto& entry = movedChildren[slot];
    if (!entry.present) {
        entry = {now, false, true};
        return;
    }
    entry.moving = now - entry.lastMs <= kMovingChildMs;
    entry.lastMs = now;
}

extern "C" void peach_host_note_moved(int slot) {
    noteHostChildMoved(slot);
}

// -2 continues to the next ancestor; -1 keeps the recording at this boundary
extern "C" int peach_host_edit_boundary_at(int slot, int child, int mutation,
                                            peach_portals::BoundaryEdit mode) {
    using peach_portals::BoundaryEdit;
    constexpr int kContent = 0, kGeometry = 1, kPaint = 2;
    const int flags = ints(slot)[kFlags];
    if (!(flags & kJsBoundary)) return -2;
    auto* host = slotHost(slot);

    // refresh moving timestamps even while the host already draws this child live,
    // so continuous motion does not expire after kMovingChildMs and rebake mid-flight
    if ((mode == BoundaryEdit::client || mode == BoundaryEdit::imported) && child >= 0 &&
        (mutation == kGeometry || mutation == kPaint))
        noteHostChildMoved(child);
    if (mutation != kContent &&
        ((mutation == kGeometry && child < 0) ||
         (host && child >= 0 && hostDraws(*host, child)))) return -1;
    if (flags & kJsBoundaryDirty) return -1;
    if (mode != BoundaryEdit::probe) peach_scene_node_flag(slot, kJsBoundaryDirty, 1);
    if (mode != BoundaryEdit::probe && host) {
        layers.drop(slot);
        hosts.release(*host, 2);
    }
    return slot;
}

// an ancestor host whose picture chunk baked the edited boundary draws it from
// that picture: -1 stops at a host that draws the path's child as a layer or
// live chunk or records again anyway, -2 passes a node that is no boundary
extern "C" int peach_host_edit_baked_at(int slot, int child) {
    const int flags = ints(slot)[kFlags];
    if (!(flags & kJsBoundary)) return -2;
    auto* host = slotHost(slot);
    if (!host || !host->current || (flags & kJsBoundaryDirty) || hostDraws(*host, child)) return -1;
    peach_scene_node_flag(slot, kJsBoundaryDirty, 1);
    layers.drop(slot);
    hosts.release(*host, 2);
    return slot;
}

// a host's stamped record facts in a closure's content: how many records,
// then the paint stamp and font generation they hold, -1 before the first
static void pushRecorded(std::vector<double>& values, const peach_host::Host& host) {
    values.push_back(host.records);
    values.push_back(std::isnan(host.recordStamp) ? -1 : host.recordStamp);
    values.push_back(std::isnan(host.recordFont) ? -1 : host.recordFont);
}

// the closure a flattened texture of a host depicts: its own pictures and each
// direct layer child's, which must be pictures only, current and bounded by
// layout, with nothing that samples live content. each value that decides
// what the closure draws, or where its children land, is equal across two
// inspections exactly when the composite would draw the same pixels
peach_host::FlatSnapshot peach_host::inspectClosure(const Host& host, const double* in,
                                                    double out[5], double& closureChunks) {
    using namespace peach_paint;
    using namespace peach_style_store;
    const int slot = static_cast<int>(in[kInSlot]);
    const double x = in[kInX], y = in[kInY], w = in[kInW], h = in[kInH];
    const double dpr = in[kInDpr], density = in[kInDensity];
    const double stamp = in[kInStamp], font = in[kInFont], opacity = in[kInSwiftUIOpacity];
    const int dark = (static_cast<int64_t>(stamp) & 1) != 0;
    int reasons = 0;
    std::vector<double> content, params;
    peach_damage::Rect bounds{};
    double bytes = 0, drawn = 0;
    closureChunks = static_cast<double>(host.chunks.size());
    // whether every picture has bounds, summing their work and, for the host's
    // own, uniting their bounds
    const auto pictures = [&](const Host& owner, bool unite) {
        bool bounded = true;
        for (const Chunk& chunk : owner.chunks) {
            if (chunk.kind != kPicture) continue;
            if (!chunk.hasBounds) {
                bounded = false;
                continue;
            }
            bytes += chunk.bytes;
            drawn += chunk.drawn;
            if (unite)
                peach_damage::unite(bounds, peach_damage::box(chunk.bounds.left, chunk.bounds.top,
                                                              chunk.bounds.right, chunk.bounds.bottom));
        }
        return bounded;
    };
    if (!pictures(host, true)) reasons |= kFlattenRejectContent;
    if (host.external) reasons |= kFlattenRejectLive;
    for (const Chunk& chunk : host.chunks) {
        if (chunk.kind == kPicture) continue;
        if (chunk.kind == kLive) {
            reasons |= kFlattenRejectLive;
            continue;
        }
        const int child = chunk.slot;
        if (child < 0 || ints(child)[kParent] != slot) {
            reasons |= kFlattenRejectDepth;
            continue;
        }
        const PaintNodeFacts& facts = nodeFacts(child);
        if (facts.flags & kNodeLayoutAnimation) reasons |= kFlattenRejectParams;
        const Host* nested = slotHost(child);
        if (!nested || nested->records == 0 || nested->recording ||
            (recordReasons(nested, child, stamp, font, dpr, opacity, 0, 0) & ~kReasonOrigin) ||
            nested->chunks.empty() || nested->external ||
            !peach_scene_paint_bounded(child, in[kInLayoutVersion])) {
            reasons |= kFlattenRejectContent;
            continue;
        }
        int layers = 0, lives = 0;
        for (const Chunk& part : nested->chunks) {
            if (part.kind == kLayer) layers++;
            if (part.kind == kLive) lives++;
        }
        closureChunks += static_cast<double>(nested->chunks.size());
        bool picturesOnly = layers == 0 && lives == 0;
        if (lives) reasons |= kFlattenRejectLive;
        if (layers) reasons |= kFlattenRejectDepth;
        if (!pictures(*nested, false)) {
            reasons |= kFlattenRejectContent;
            picturesOnly = false;
        }
        // its pictures prove nothing below it samples live content; only the
        // child itself sits outside them
        const bool external =
                (policyContext.elevationShadow && shadowReach(child).elevation > 0) ||
                facts.kind == paintField("scrollview") || facts.kind == paintField("portal-host") ||
                facts.kind == paintField("portal-view") || visualHasBlendMode(child);
        const uint32_t childPbits = styleFacts(child).policyBits;
        bool hasBackdropSigma = false;
        if (childPbits & kPolicyBackdropFilter) {
            const PaintValue& sigma = policyStyle(child, "backdropFilter");
            hasBackdropSigma = sigma.kind == kNumber ? sigma.number > 0 : sigma.kind == kBoundScalar;
        }
        const bool samplesLive =
                policyAdaptiveGlass(child) >= 0 || hasBackdropSigma ||
                (childPbits & (kPolicyLiquidGlass | kPolicyGlassMaterialTint | kPolicyTenantBlur)) != 0 ||
                (facts.flags & kNodeLiveCapture) ||
                (facts.kind == paintField("image") && policySamplesBackdrop(child));
        const bool live = external || samplesLive || (facts.flags & kNodeTextInput) ||
                          (ints(child)[kFlags] & kStickyHeader);
        if (live) reasons |= kFlattenRejectLive;
        if (!picturesOnly || live) continue;

        const double* d = doubles(child);
        const double relativeX = in[kInChildX] - x + d[kX];
        const double relativeY = in[kInChildY] - y + d[kY];
        const double childW = d[kWidth], childH = d[kHeight];
        double local[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
        if (ints(child)[kFlags] & peach_scene::kTransform) paintMatrix(child, relativeX, relativeY, local);
        const double relative[9] = {
                local[0], local[1], local[0] * relativeX + local[1] * relativeY + local[2],
                local[3], local[4], local[3] * relativeX + local[4] * relativeY + local[5],
                local[6], local[7], local[6] * relativeX + local[7] * relativeY + local[8]};
        bool finite = true;
        for (const double value : relative) finite = finite && std::isfinite(value);
        // projectedTransformBounds
        double minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
        for (int corner = 0; finite && corner < 4; corner++) {
            const double px = relativeX + (corner & 1 ? childW : 0);
            const double py = relativeY + (corner & 2 ? childH : 0);
            const double divisor = local[6] * px + local[7] * py + local[8];
            const double projectedX = (local[0] * px + local[1] * py + local[2]) / divisor;
            const double projectedY = (local[3] * px + local[4] * py + local[5]) / divisor;
            finite = divisor > 1e-8 && std::isfinite(divisor) && std::isfinite(projectedX) &&
                     std::isfinite(projectedY);
            minX = std::fmin(minX, projectedX);
            minY = std::fmin(minY, projectedY);
            maxX = std::fmax(maxX, projectedX);
            maxY = std::fmax(maxY, projectedY);
        }
        const double childOpacity = d[kOpacity];
        const double scrollX = d[kScrollX], scrollY = d[kScrollY];
        const double zoom = d[kZoomScale] != 0 ? d[kZoomScale] : 1;
        double clip[11] = {};
        const bool clips = (ints(child)[kPaintBits] & kPaintClip) != 0;
        if (clips) {
            peach_border_read(child, dark);
            const double* border = outputBuffer();
            for (int i = 0; i < 8; i++) clip[i] = border[i];
            clip[8] = border[kOutContinuousCorners];
            clip[9] = border[kOutSquircle];
            clip[10] = border[kOutSmoothing];
            for (const double value : clip) finite = finite && std::isfinite(value);
        }
        if (!finite || !(maxX - minX > 0) || !(maxY - minY > 0) || !std::isfinite(childOpacity) ||
            !std::isfinite(scrollX) || !std::isfinite(scrollY) || !std::isfinite(zoom) ||
            !(zoom > 0) || !facts.surface || !(facts.generation > 0) ||
            facts.generation != std::floor(facts.generation)) {
            reasons |= kFlattenRejectParams;
            continue;
        }
        peach_damage::unite(bounds, peach_damage::box(minX, minY, maxX, maxY));
        content.insert(content.end(), {static_cast<double>(child), static_cast<double>(facts.surface),
                                       facts.generation, static_cast<double>(facts.tag),
                                       static_cast<double>(nested->id)});
        pushRecorded(content, *nested);
        // a lane fill repaints the child's own box without invalidating its record
        const PaintKey* fill = styleFacts(child).key(paintField("backgroundColor"));
        if (fill && (fill->flags & kKeyLane) && fill->authoredIdentity == fill->laneIdentity) {
            const float* lane = floats(child) + kFill;
            content.insert(content.end(), {1, lane[0], lane[1], lane[2], lane[3]});
        } else {
            content.push_back(0);
        }
        params.insert(params.end(), relative, relative + 9);
        params.insert(params.end(), {childOpacity, scrollX, scrollY, zoom, minX, minY, maxX, maxY,
                                     clips ? 1.0 : 0.0});
        if (clips) params.insert(params.end(), clip, clip + 11);
        // the driven style leases and which keys their writers own
        const PaintStyleFacts& style = styleFacts(child);
        params.push_back(static_cast<double>(style.leases.size()));
        for (const PaintLease& lease : style.leases) {
            params.insert(params.end(), {static_cast<double>(lease.family), static_cast<double>(lease.id),
                                         lease.generation, lease.version,
                                         lease.retirement ? 1.0 : 0.0, lease.closed ? 1.0 : 0.0,
                                         static_cast<double>(lease.fields.size())});
            params.insert(params.end(), lease.fields.begin(), lease.fields.end());
        }
        for (const PaintKey& key : style.keys)
            if (key.flags & kKeyDriven)
                params.insert(params.end(), {static_cast<double>(key.field), key.owned() ? 1.0 : 0.0});
        params.push_back(-1);
    }

    // the closure earns a texture from what it draws, the same byte and
    // drawn-node floors as a picture chunk. replay wall time would decide the
    // same content differently from run to run, and the rest pose of a vector
    // closure and of its texture differ by an antialiasing level
    if (bytes < kMinPictureBytes && drawn < kMinDrawnNodes)
        reasons |= kFlattenRejectEconomics;
    if ((static_cast<int>(in[kInFlags]) & kClip) && bounds.has)
        bounds = peach_damage::box(jsMax(bounds.left, 0), jsMax(bounds.top, 0),
                                   jsMin(bounds.right, w), jsMin(bounds.bottom, h));
    const PaintNodeFacts& facts = nodeFacts(slot);
    const double* d = doubles(slot);
    const double scrollX = d[kScrollX], scrollY = d[kScrollY];
    const double zoom = d[kZoomScale] != 0 ? d[kZoomScale] : 1;
    if (!bounds.has || !facts.surface || !(facts.generation > 0) ||
        facts.generation != std::floor(facts.generation) || !std::isfinite(scrollX) ||
        !std::isfinite(scrollY) || !std::isfinite(zoom) || !(zoom > 0) || !std::isfinite(dpr) ||
        !(dpr > 0) || !std::isfinite(density) || !(density > 0))
        reasons |= kFlattenRejectContent;
    out[0] = reasons;
    std::fill(out + 1, out + 5, 0);
    FlatSnapshot snapshot;
    if (reasons) return snapshot;
    out[1] = bounds.left;
    out[2] = bounds.top;
    out[3] = bounds.right;
    out[4] = bounds.bottom;
    const DeviceRect device = snapOutset({bounds.left, bounds.top, bounds.right, bounds.bottom}, density);
    snapshot.has = true;
    snapshot.density[0] = density;
    snapshot.density[1] = device.pixelWidth;
    snapshot.density[2] = device.pixelHeight;
    content.insert(content.end(), {static_cast<double>(host.id), static_cast<double>(facts.surface),
                                   facts.generation});
    pushRecorded(content, host);
    snapshot.content = content.size();
    snapshot.values = std::move(content);
    snapshot.values.insert(snapshot.values.end(), params.begin(), params.end());
    snapshot.values.insert(snapshot.values.end(), {scrollX, scrollY, zoom, dpr, bounds.left,
                                                   bounds.top, bounds.right, bounds.bottom,
                                                   closureChunks});
    return snapshot;
}

static std::optional<peach_host::StaticSvgSignature> staticSvgSignature(int slot, double wireframe) {
    using namespace peach_paint;
    const int svg = ints(slot)[kFirstChild];
    if (svg < 0 || ints(svg)[kNextSibling] >= 0 || !policyKind(svg, "svg-root") ||
        policyTrue(nodeProps(svg).get("__symbolInput")) || ints(svg)[kFirstChild] < 0 ||
        peach_animation::liveStyle(svg)) return std::nullopt;
    for (int at = ints(svg)[kFirstChild]; at >= 0; at = ints(at)[kNextSibling]) {
        const auto& props = nodeProps(at);
        const auto& stroke = props.get("__strokeSource");
        if (!policyKind(at, "svg-ellipse") || ints(at)[kFirstChild] >= 0 ||
            !policyText(props.get("fill"), "none") || stroke.kind != kString ||
            stroke.text == "currentColor" || stroke.text.starts_with("url("))
            return std::nullopt;
    }
    const int flags = (policyContext.usesLegacyShadows() ? 8 : 0) |
                      (policyContext.elevationShadow ? 16 : 0) | (policyContext.dark ? 32 : 0);
    for (int at : {slot, svg}) {
        publishBoxInputs(at);
        const auto* fill = styleFacts(at).key(paintField("backgroundColor"));
        if ((fill && ((fill->flags & kKeyObject) || potentialPaintColor(fill->value))) ||
            peach_style_store::gradientLayerCount(at) > 0 ||
            !peach_style_store::boxPaintsAtMostFill(at, at, at, at, at, flags))
            return std::nullopt;
    }
    const double* frame = doubles(slot);
    const double* child = doubles(svg);
    return peach_host::StaticSvgSignature{
        peach_scene_node_handle(svg),
        {peach_core_scene::sceneRecordValues(slot)[peach_core_scene::kWireSubtreeRevision],
         frame[kWidth], frame[kHeight],
         peach_core_scene::sceneRecordValues(svg)[peach_core_scene::kWireSubtreeRevision],
         child[kX], child[kY], child[kWidth], child[kHeight], wireframe}};
}

// phase 0 tries reuse, phase 1 reports a retained signature on forced rebuilds,
// and phase 2 publishes the newly recorded chunks. a prewarm counts each
// published or reused record.
extern "C" int peach_host_finish_record(
        int id, double stamp, double font, double originX, double originY, double dpr,
        double swiftUIOpacity, double wireframe, int phase, int prewarm) {
    peach_host::Host* host = hosts.find(id);
    if (!host) return 0;
    if (phase == 2) {
        const auto signature = staticSvgSignature(host->slot, wireframe);
        host->staticSvg =
            signature ? std::make_unique<peach_host::StaticSvgSignature>(*signature) : nullptr;
        finishHostRecord(*host, stamp, font, originX, originY, dpr, swiftUIOpacity);
        if (prewarm) prewarmSlice.counts[0]++;
        return 0;
    }
    if (!host->staticSvg) return 0;
    if (phase == 0 && host->chunks.size() == 1 && host->chunks.front().kind == peach_host::kPicture &&
        staticSvgSignature(host->slot, wireframe) == *host->staticSvg) {
        finishHostRecord(*host, stamp, font, originX, originY, dpr, swiftUIOpacity);
        if (prewarm) prewarmSlice.counts[0]++;
        return 1;
    }
    return 2;
}

// the slots whose walk composite asked for another paint since the last
// take, read through peach_walk_host_continue_slots
extern "C" EMSCRIPTEN_KEEPALIVE int peach_walk_host_continues() {
    hostContinuesTaken.swap(hostContinues);
    hostContinues.clear();
    return static_cast<int>(hostContinuesTaken.size());
}

extern "C" EMSCRIPTEN_KEEPALIVE int32_t* peach_walk_host_continue_slots() {
    return hostContinuesTaken.data();
}

// the host's texture: width, height and density, all 0 without one
extern "C" EMSCRIPTEN_KEEPALIVE double* peach_host_texture(int id) {
    static double out[3];
    const peach_host::Host* host = hosts.find(id);
    const bool held = host && host->texture;
    out[0] = held ? host->textureWidth : 0;
    out[1] = held ? host->textureHeight : 0;
    out[2] = held ? host->textureDensity : 0;
    return out;
}

// a host's content, tiers or slot changed: its next visit composites in
// javascript, and the layer's references go
// a host's replay record, dropped when its content or tiers change; a
// released slot also forgets its host
extern "C" uint32_t peach_host_retire_mask() {
    uint32_t mask = 0;
    if (!layers.empty()) mask |= 1u << 0;
    if (!peach_replay::rows.empty()) mask |= 1u << 1;
    if (!peach_classic_layout::entries.empty()) mask |= 1u << 2;
    if (!embeddedPictures.empty()) mask |= 1u << 3;
    if (!retainedPaints.empty()) mask |= 1u << 4;
    if (peach_backdrop::hasAnySubtreeMemo()) mask |= 1u << 5;
    if (!hostKindSlots.empty()) mask |= 1u << 6;
    if (!retainedChildOrders.empty()) mask |= 1u << 7;
    if (!rasterCandidates.empty() || !rasterActiveHosts.empty()) mask |= 1u << 8;
    if (!movedChildren.empty()) mask |= 1u << 9;
    if (!presentationRead.empty()) mask |= 1u << 10;
    return mask;
}

extern "C" int peach_host_has_any() {
    return peach_host_retire_mask() != 0;
}

extern "C" void peach_host_drop_masked(int slot, uint32_t mask) {
    if (mask & (1u << 0)) layers.drop(slot);
    if (mask & (1u << 1)) peach_replay::forget(slot);
    if (mask & (1u << 2)) peach_classic_layout::clear(slot);
    if (mask & (1u << 3)) eraseEmbedded(slot);
    if ((mask & (1u << 4)) && slot >= 0 && static_cast<size_t>(slot) < retainedPaints.size() &&
        !retainedPaints[slot].empty()) {
        retainedPaints[slot].clear();
        peach_backdrop::bumpSubtreeDataGen(slot);
    }
    if (mask & (1u << 5)) peach_backdrop::dropSubtreeMemo(slot);
    if ((mask & (1u << 6)) && hasHostKindSlot(slot)) {
        markHostKindSlot(slot, false);
        if (hostKindSlots.erase(slot)) ++hostKindVersion;
    }
    if ((mask & (1u << 7)) && slot >= 0 && static_cast<size_t>(slot) < retainedChildOrders.size())
        retainedChildOrders[slot].reset();
    if ((mask & (1u << 8)) && hasRasterCandidate(slot)) {
        markRasterCandidate(slot, false);
        rasterCandidates.erase(slot);
        rasterActiveHosts.erase(slot);
    }
    if ((mask & (1u << 9)) && slot >= 0 && static_cast<size_t>(slot) < movedChildren.size())
        movedChildren[slot].present = false;
    if ((mask & (1u << 10)) && slot >= 0 && static_cast<size_t>(slot) < presentationRead.size())
        presentationRead[slot] = 0;
    if (mask & (1u << 0)) {
        if (Layer* layer = layers.find(slot)) {
            layer->host = 0;
            layer->armed = kArmedNone;
        }
    }
}

extern "C" void peach_host_retire_bulk(const int32_t* slots, size_t count, uint32_t mask) {
    if (!mask || !count) return;
    if (mask & (1u << 0)) {
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            layers.drop(slot);
            if (Layer* layer = layers.find(slot)) {
                layer->host = 0;
                layer->armed = kArmedNone;
            }
            peach_host_retire(slot);
        }
    }
    if (mask & (1u << 1)) {
        for (size_t i = 0; i < count; ++i) peach_replay::forget(slots[i]);
    }
    if (mask & (1u << 2)) {
        for (size_t i = 0; i < count; ++i) peach_classic_layout::clear(slots[i]);
    }
    if (mask & (1u << 3)) {
        for (size_t i = 0; i < count; ++i) eraseEmbedded(slots[i]);
    }
    if (mask & (1u << 4)) {
        const size_t n = retainedPaints.size();
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            if (slot >= 0 && static_cast<size_t>(slot) < n && !retainedPaints[slot].empty()) {
                retainedPaints[slot].clear();
                peach_backdrop::bumpSubtreeDataGen(slot);
            }
        }
    }
    if (mask & (1u << 5)) {
        for (size_t i = 0; i < count; ++i) peach_backdrop::dropSubtreeMemo(slots[i]);
    }
    if (mask & (1u << 6)) {
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            if (hasHostKindSlot(slot)) {
                markHostKindSlot(slot, false);
                if (hostKindSlots.erase(slot)) ++hostKindVersion;
            }
        }
    }
    if (mask & (1u << 7)) {
        const size_t n = retainedChildOrders.size();
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            if (slot >= 0 && static_cast<size_t>(slot) < n) retainedChildOrders[slot].reset();
        }
    }
    if (mask & (1u << 8)) {
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            if (hasRasterCandidate(slot)) {
                markRasterCandidate(slot, false);
                rasterCandidates.erase(slot);
                rasterActiveHosts.erase(slot);
            }
        }
    }
    if (mask & (1u << 9)) {
        const size_t n = movedChildren.size();
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            if (slot >= 0 && static_cast<size_t>(slot) < n) movedChildren[slot].present = false;
        }
    }
    if (mask & (1u << 10)) {
        const size_t n = presentationRead.size();
        for (size_t i = 0; i < count; ++i) {
            const int slot = slots[i];
            if (slot >= 0 && static_cast<size_t>(slot) < n) presentationRead[slot] = 0;
        }
    }
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_host_drop(int slot, int release) {
    layers.drop(slot);
    if (release) {
        if (!peach_replay::rows.empty()) peach_replay::forget(slot);
        if (!peach_classic_layout::entries.empty()) peach_classic_layout::clear(slot);
        // release == 2 is slot retirement: surviving parents were already invalidated on detach
        if (release != 2) peach_paint::retainedChanged(slot);
        if (!embeddedPictures.empty()) eraseEmbedded(slot);
        if (slot >= 0 && static_cast<size_t>(slot) < retainedPaints.size() &&
            !retainedPaints[slot].empty()) {
            retainedPaints[slot].clear();
            peach_backdrop::bumpSubtreeDataGen(slot);
        }
        peach_backdrop::dropSubtreeMemo(slot);
        if (hasHostKindSlot(slot)) {
            markHostKindSlot(slot, false);
            if (hostKindSlots.erase(slot)) ++hostKindVersion;
        }
        if (slot >= 0 && static_cast<size_t>(slot) < retainedChildOrders.size())
            retainedChildOrders[slot].reset();
        if (hasRasterCandidate(slot)) {
            markRasterCandidate(slot, false);
            rasterCandidates.erase(slot);
            rasterActiveHosts.erase(slot);
        }
        if (slot >= 0 && static_cast<size_t>(slot) < movedChildren.size())
            movedChildren[slot].present = false;
        if (slot >= 0 && static_cast<size_t>(slot) < presentationRead.size())
            presentationRead[slot] = 0;
        if (Layer* layer = layers.find(slot)) {
            layer->host = 0;
            layer->armed = kArmedNone;
        }
    }
}


namespace peach_walk {
// the outer host chunk owns either its ordinary picture or its immutable
// program. only a fill whose coverage reads the playback matrix retains a
// drawable; finishing the surrounding recorder must not snapshot that input.
class BoundaryRecording {
    std::optional<peach_measure::Scope> measure{std::in_place, peach_measure::kRecord};
public:
    explicit BoundaryRecording(double dpr) {
        static SkRTreeFactory bounds;
        SkCanvas* canvas = recorder.beginRecording(
                SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f), &bounds);
        peach_recorded::canvases.emplace(canvas, peach_recorded::RecordingCanvas{dpr});
    }
    ~BoundaryRecording() { peach_recorded::canvases.erase(recorder.getRecordingCanvas()); }
    SkCanvas* canvas() { return recorder.getRecordingCanvas(); }
    bool finish() {
        SkCanvas* canvas = recorder.getRecordingCanvas();
        const bool live = peach_recorded::canvases.at(canvas).live;
        peach_recorded::canvases.erase(canvas);
        if (live) program = recorder.finishRecordingAsDrawable();
        else picture = recorder.finishRecordingAsPicture();
        measure.reset();
        return live;
    }
    sk_sp<SkPicture> takePicture() { return std::move(picture); }
    sk_sp<SkDrawable> takeProgram() { return std::move(program); }
private:
    SkPictureRecorder recorder;
    sk_sp<SkPicture> picture;
    sk_sp<SkDrawable> program;
};

// native presentation owns the lanes of a node it drives (a text's opacity
// and filter, a box's fill) and writes them without a style write, so an
// enclosing picture keeps that node on the live composite path. each read is
// kept, for a change of it to re-record (peach_host_presentation_changed)
bool subtreePresentation(int slot) {
    const bool presented = ints(slot)[kFlags] & kPresentationStyle;
    if (slot >= 0) {
        if (static_cast<size_t>(slot) >= presentationRead.size())
            presentationRead.resize(static_cast<size_t>(slot) + 1, 0);
        presentationRead[slot] = presented ? 2 : 1;
    }
    if (presented) return true;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        if (peach_paint::policyLayerHostReason(child) || subtreePresentation(child)) return true;
    return false;
}

// a metal effect filters with the output the compositor prepares for each
// paint, so a picture would replay a stale one
bool subtreeMetal(int slot) {
    for (const auto& op : peach_style_store::effectRecord(slot).filterOps)
        if (static_cast<int>(op[0]) == peach_filter_ops::kMetal) return true;
    for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
        if (subtreeMetal(child)) return true;
    return false;
}

// why a host's child composites live rather than recording into a picture,
// 0 when it records: external paint, a presentation or layer host in its
// subtree, a live backdrop, a text input, a metal effect, a sticky header
// under retention (it reads the live scroll offset) or a child that keeps
// moving (it reads its geometry at replay)
bool isChildMoving(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= movedChildren.size()) return false;
    const auto& moved = movedChildren[slot];
    return moved.present && moved.moving && peach::hostNow() - moved.lastMs <= kMovingChildMs;
}

int liveChunkReason(int child) {
    if (peach_paint_node_flags(child) & peach_paint::kNodeExternalPaint) return 1;
    if (subtreePresentation(child)) return 2;
    if (peach_paint::policySamplesBackdrop(child)) return 3;
    if (peach_paint::policyTextInputSubtree(child)) return 4;
    if (subtreeMetal(child)) return 5;
    if (peach_paint::policyContext.retainContent && (ints(child)[kFlags] & kStickyHeader))
        return 6;
    if (isChildMoving(child)) return 7;
    if (peach_activity_indicator::hasAnimatedIn(child)) return 8;
    return 0;
}


int recordHostChunks(int host, double childX, double childY, double dpr,
                     const std::function<int(SkCanvas*, int, double, double)>& walkChild) {
    const std::vector<int32_t> excluded = excludedInput;
    excludedInput.clear();
    recordedChunks.clear();
    recordedReport.clear();
    const bool textParent = peach_paint::policyKind(host, "text");
    const bool autoRetained = peach_paint::policyAutoRetained(host);
    const bool rowRaster =
            peach_paint::policyContext.rowRaster && peach_paint_policy(host, 4, 0) != 0;
    std::optional<BoundaryRecording> recording;
    int chunkDrawn = 0;
    int drawn = 0;
    bool flatDep = false;
    double stats[kCensusStats] = {};
    const auto report = [](int kind, int slot, int reason) {
        recordedReport.insert(recordedReport.end(), {kind, slot, reason});
    };
    const auto finishPicture = [&]() {
        if (!recording) return;
        peach_host::Chunk chunk;
        chunk.kind = peach_host::kPicture;
        if (recording->finish()) {
            chunk.program = recording->takeProgram();
            chunk.bytes = chunk.program->approximateBytesUsed();
        } else {
            chunk.picture = recording->takePicture();
            chunk.bytes = chunk.picture->approximateBytesUsed();
            const SkRect cull = chunk.picture->cullRect();
            const double width = static_cast<double>(cull.fRight) - cull.fLeft;
            const double height = static_cast<double>(cull.fBottom) - cull.fTop;
            chunk.hasBounds = cull.isFinite() && width > 0 && height > 0 && width < 1e5 &&
                              height < 1e5;
            if (chunk.hasBounds) chunk.bounds = {cull.fLeft, cull.fTop, cull.fRight, cull.fBottom};
        }
        recording.reset();
        chunk.drawn = chunkDrawn;
        const bool minimumWork =
                chunk.bytes >= peach_host::kMinPictureBytes || chunk.drawn >= peach_host::kMinDrawnNodes;
        // scroll content replays every frame of a fling, so what matters is
        // that the chunk is re-issued constantly, not what one replay costs
        if (chunk.hasBounds && (autoRetained || rowRaster || minimumWork))
            chunk.flags |= peach_host::kRasterCacheable;
        if (chunk.hasBounds && minimumWork) chunk.flags |= peach_host::kTextureCacheable;
        recordedChunks.push_back(std::move(chunk));
        report(peach_host::kPicture, -1, 0);
    };
    const std::vector<int32_t> order = peach_paint::paintOrder(host);
    for (const int child : order) {
        // a text's nested texts draw as its paragraph's runs
        if (textParent && peach_paint::policyKind(child, "text")) continue;
        const bool layer = peach_paint::policyLayerHostReason(child) != 0;
        const int live = layer ? 0 : liveChunkReason(child);
        if (layer || live) {
            finishPicture();
            peach_host::Chunk chunk;
            chunk.kind = layer ? peach_host::kLayer : peach_host::kLive;
            chunk.slot = child;
            report(chunk.kind, child, live);
            recordedChunks.push_back(std::move(chunk));
            continue;
        }
        if (!recording) {
            recording.emplace(dpr);
            chunkDrawn = 0;
        }
        // children record in the boundary's own frame and without a viewport
        // cull: the picture replays under a live transform that may bring the
        // subtree into view
        double x = childX;
        double y = childY;
        double pathGen = 0;
        entryOrigin(host, child, x, y, pathGen);
        excludedInput = excluded;
        const int childDrawn = walkChild(recording->canvas(), child, x, y);
        chunkDrawn += childDrawn;
        drawn += childDrawn;
        flatDep = flatDep || lastFlatDep;
        for (int at = 0; at < kCensusStats; at++) stats[at] += lastRetainedStats[at];
    }
    finishPicture();
    lastFlatDep = flatDep ? 1 : 0;
    std::copy(stats, stats + kCensusStats, lastRetainedStats);
    return drawn;
}
}  // namespace peach_walk

namespace {
// prepare the glyph atlas at the playback matrix without submitting the
// tile's layers or storing a picture that the viewport search discards.
class GlyphPrewarmCanvas final : public SkNoDrawCanvas {
    SkSurface* surface_;
    sk_sp<SkSurface> scratch_;
    void onDrawTextBlob(const SkTextBlob* blob, SkScalar x, SkScalar y,
                        const SkPaint& paint) override {
        if (!scratch_) scratch_ = surface_->makeSurface(surface_->imageInfo());
        if (!scratch_) return;
        auto* target = scratch_->getCanvas();
        target->setMatrix(getLocalToDevice());
        target->drawTextBlob(blob, x, y, paint);
    }

public:
    explicit GlyphPrewarmCanvas(SkSurface* surface)
        : SkNoDrawCanvas(SkIRect::MakeWH(surface->width(), surface->height())), surface_(surface) {}
};
}

const double* peach_render::prewarmSurface(const SurfaceRender& frame, SkSurface* realizeInto,
        bool resumable, double reachX, double reachY, double budgetMs, bool requireProgress,
        unsigned surface, double generation) {
    tracksPrewarmInvalidations = true;
    auto* out = prewarmSlice.counts.data();
    if (!admitPrewarmSlice(resumable ? frame.root : -1, realizeInto != nullptr,
                          frame.paintStamp, frame.fontGeneration, frame.dpr,
                          reachX, reachY, budgetMs, requireProgress)) return out;

    prewarmSlice.surface = surface;
    prewarmSlice.generation = generation;
    SkPictureRecorder recorder;
    static SkRTreeFactory factory;
    // unbounded draws inherit the cull rect, which also anchors the replay tiles.
    const auto cull = realizeInto
        ? SkRect::MakeWH(frame.physicalWidth, frame.physicalHeight)
              .makeOutset(static_cast<SkScalar>(reachX * frame.physicalWidth),
                          static_cast<SkScalar>(reachY * frame.physicalHeight))
        : SkRect::MakeLTRB(-1e6f, -1e6f, 1e6f, 1e6f);
    const bool viewportOnly = !realizeInto && reachX == 0 && reachY == 0 && frame.dpr > 0;
    std::optional<GlyphPrewarmCanvas> glyphs;
    SkCanvas* canvas = viewportOnly && resumable && surface && frame.surface &&
            (frame.walkFlags & kWalkGpuBacked)
        ? &glyphs.emplace(frame.surface) : recorder.beginRecording(cull, &factory);
    canvas->scale(static_cast<SkScalar>(frame.dpr), static_cast<SkScalar>(frame.dpr));
    if (frame.excluded) excludedInput = *frame.excluded;
    // viewport-only cold prewarm walks through hosts live so every leaf obeys the
    // slice deadline instead of entering an unbudgeted recordNatively subtree pass
    const int walkFlags = viewportOnly
        ? ((frame.walkFlags | kWalkLiveHosts) & ~kWalkNoViewportCull)
        : frame.walkFlags;
    peach_paint_walk(canvas, frame.surface, frame.root, 1, 0, 0, walkFlags,
                     0, 0, viewportOnly ? 1 : 0, 0, 0,
                     viewportOnly ? frame.physicalWidth / frame.dpr : 0,
                     viewportOnly ? frame.physicalHeight / frame.dpr : 0,
                     frame.dpr, frame.physicalWidth, frame.physicalHeight,
                     frame.layoutVersion, frame.paintFloor, frame.paintStamp, frame.fontGeneration,
                     0, 0, 0, 0, 0, 0, frame.frameMs, frame.swiftUIOpacity, frame.deviceScale,
                     frame.fonts);
    prewarmSlice.surface = 0;
    if (!realizeInto) return out;
    const auto picture = recorder.finishRecordingAsPicture();

    const double started = peach::wallClockNow();
    const SkRect bounds = picture->cullRect();
    out[6] = 1;
    out[7] = bounds.left();
    out[8] = bounds.top();
    out[9] = bounds.right();
    out[10] = bounds.bottom();
    out[11] = static_cast<double>(picture->approximateBytesUsed());
    const double width = static_cast<double>(bounds.right()) - bounds.left();
    const double height = static_cast<double>(bounds.bottom()) - bounds.top();
    if (width > 0 && height > 0) {
        SkCanvas* target = realizeInto->getCanvas();
        const int vpW = realizeInto->width();
        const int vpH = realizeInto->height();
        const double tilesX = std::min(4.0, std::max(1.0, std::ceil(width / vpW)));
        const double tilesY = std::min(4.0, std::max(1.0, std::ceil(height / vpH)));
        for (int ty = 0; ty < tilesY; ++ty) {
            for (int tx = 0; tx < tilesX; ++tx) {
                target->save();
                target->translate(
                        static_cast<SkScalar>(-static_cast<double>(bounds.left()) - tx * vpW),
                        static_cast<SkScalar>(-static_cast<double>(bounds.top()) - ty * vpH));
                target->drawPicture(picture);
                target->restore();
            }
        }
    }
    out[12] = peach::wallClockNow() - started;
    return out;
}

// every armed observation still naming its node, as a value tree
// (src/engine/nativeReplayContract.ts)
extern "C" EMSCRIPTEN_KEEPALIVE const uint8_t* peach_replay_observations() {
    using peach::value::Value;
    auto result = Value::object();
    auto rows = Value::array();
    for (const auto& row : peach_replay::rows) {
        if (!scene_integers || ints(row.slot)[kTag] != row.tag) continue;
        auto value = Value::object();
        value.set("slot", row.slot);
        value.set("tag", row.tag);
        value.set("frame", row.frame);
        value.set("target", static_cast<double>(row.target));
        value.set("device", static_cast<double>(row.device));
        value.set("kind", row.kind);
        value.set("identity", row.identity);
        auto ctm = Value::array();
        auto deviceCtm = Value::array();
        for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) {
            ctm.items.push_back(static_cast<double>(row.ctm.rc(r, c)));
            deviceCtm.items.push_back(static_cast<double>(row.deviceCtm.rc(r, c)));
        }
        value.set("ctm", ctm);
        value.set("deviceCtm", deviceCtm);
        auto clip = Value::array();
        clip.items = {row.clip.left(), row.clip.top(), row.clip.right(), row.clip.bottom()};
        value.set("clip", clip);
        value.set("clipRectangular", row.rectangular);
        value.set("clipAntialiased", row.antialiased);
        auto ink = Value::array();
        ink.items = {static_cast<double>(row.ink.left()), static_cast<double>(row.ink.top()),
                     static_cast<double>(row.ink.right()), static_cast<double>(row.ink.bottom())};
        value.set("inkBounds", ink);
        value.set("recordDpr", row.recordDpr);
        value.set("walkDpr", row.walkDpr);
        rows.items.push_back(std::move(value));
    }
    result.set("rows", std::move(rows));
    result.set("dropped", peach_replay::dropped);
    result.set("frames", peach_replay::frames);
    return peach::value::result(result);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_replay_configure(int rows, int frames, int tag, double target) {
    peach_replay::configure(rows, frames, tag, target);
}

// the content an armed observation saw, by identity, as one reference the
// caller adopts; null once released
extern "C" EMSCRIPTEN_KEEPALIVE SkPicture* peach_replay_picture(uint32_t identity) {
    auto found = peach_replay::pictures.find(identity);
    return found == peach_replay::pictures.end() ? nullptr : sk_sp<SkPicture>(found->second).release();
}
extern "C" EMSCRIPTEN_KEEPALIVE SkImage* peach_replay_image(uint32_t identity) {
    auto found = peach_replay::images.find(identity);
    return found == peach_replay::images.end() ? nullptr : sk_sp<SkImage>(found->second).release();
}


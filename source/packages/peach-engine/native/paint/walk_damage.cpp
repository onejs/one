#include "walk_internal.h"

using namespace peach_walk;
using namespace peach_scene;

peach_box::ClipFrame::ClipFrame(int damageId, double dpr)
    : history(damageId ? &damages.at(damageId).clips : nullptr), damageId(damageId), dpr(dpr) {
    active = history ? this : nullptr;
    if (history) history->begin();
}

namespace peach_walk {

// a css paint parent can skip layout ancestors without changing the placement
// that visualDamage reads from the scene tree
bool projectionMatchesTree(int slot, bool insideDamageSubtree) {
    if (!(ints(slot)[kFlags] & kHoisted)) return true;
    const auto projection = peach_paint::cssPaintProjection(slot);
    if (projection.host < 0) return false;
    const int complex = kTransform | kTransformStyle | kTransformUnbounded | kPresentedBox |
        kStickyHeader | kPortalView | kSourceLayerProjection | (insideDamageSubtree ? kOverflowClip : 0);
    int steps = 0;
    for (int at = ints(slot)[kParent]; at >= 0 && steps < 512; at = ints(at)[kParent], ++steps) {
        if (at == projection.host) return true;
        if (ints(at)[kFlags] & complex) return false;
        const auto* d = doubles(at);
        if (d[kScrollX] != 0 || d[kScrollY] != 0 ||
            (d[kZoomScale] != 0 && d[kZoomScale] != 1)) return false;
    }
    return false;
}

template<class Predicate>
static bool descendantsMatch(int root, Predicate matches) {
    for (int at = ints(root)[kFirstChild]; at >= 0;) {
        if (!matches(at)) return false;
        if (const int child = ints(at)[kFirstChild]; child >= 0) {
            at = child;
            continue;
        }
        while (at != root && ints(at)[kNextSibling] < 0) at = ints(at)[kParent];
        at = at == root ? -1 : ints(at)[kNextSibling];
    }
    return true;
}

bool subtreeProjectionMatchesTree(int root) {
    return descendantsMatch(root, [](int at) { return projectionMatchesTree(at, true); });
}

// perf: mounting a hidden tab used to repaint the visible screen. an
// independently drawn descendant can still paint outside the hidden branch.
static bool confinedToHiddenBranch(int slot, int hidden) {
    using namespace peach_paint;
    if (liveMirrorStyleCount) return false;
    const auto confined = [hidden](int at) {
        const auto& node = nodeFacts(at);
        const int flags = ints(at)[kFlags];
        if ((flags & (kPortalView | kPortalHost | kSourceLayerProjection | kMaskSlot)) ||
            (node.flags & (kNodeLiveCapture | kNodePromoted | kNodeExternalPaint | kNodeLayoutAnimation)) ||
            isPortalNodeKind(node.kind)) return false;
        if (!(flags & kHoisted)) return true;
        const int host = cssPaintParent(at);
        if (host < 0) return false;
        for (int p = parentSlot(at); p >= 0 && p != hidden; p = parentSlot(p))
            if (p == host) return true;
        return host == hidden;
    };
    for (int at = slot; at != hidden; at = parentSlot(at))
        if (!confined(at)) return false;
    return descendantsMatch(slot, confined);
}

bool axisAlignedViewTransform(int slot, double zoom) {
    const double* matrix = doubles(slot) + kMatrix;
    return peach_paint::nodeFacts(slot).kind == peach_paint::paintField("view") &&
        (ints(slot)[kFlags] & kTransform) && (zoom == 0 || zoom == 1) &&
        matrix[0] != 0 && matrix[4] != 0 && std::isfinite(matrix[0]) && std::isfinite(matrix[4]) &&
        matrix[1] == 0 && matrix[3] == 0 &&
        matrix[6] == 0 && matrix[7] == 0 && matrix[8] == 1;
}

std::optional<peach_damage::Damage> projectedPaintDamage(int slot, bool subtree, bool checkHoists) {
    if (ints(slot)[kFlags] & (kPresentedBox | kStickyHeader)) return std::nullopt;
    const auto* d = doubles(slot);
    const double width = d[kWidth], height = d[kHeight];
    auto extent = computePaintExtent(slot, 0, 0, width, height, true, subtree, false);
    if (!extent.known || extent.positionDependent) return std::nullopt;
    if (checkHoists && !subtreeProjectionMatchesTree(slot)) return std::nullopt;
    if (!subtree) extent.join({true, 0, 0, width, height});
    const auto damage = visualDamage(slot, extent.left, extent.top, extent.right, extent.bottom, false);
    return damage.full ? std::nullopt : std::optional{damage};
}

}  // namespace peach_walk

bool peach_paint_local_extent(int slot, double& left, double& top, double& right, double& bottom) {
    if (slot < 0) return false;
    if (ints(slot)[kFlags] & (kPresentedBox | kStickyHeader | kSourceLayerProjection)) return false;
    if (!subtreeProjectionMatchesTree(slot)) return false;
    const auto* d = doubles(slot);
    const double width = d[kWidth], height = d[kHeight];
    auto extent = computePaintExtent(slot, 0, 0, width, height, true, true, false);
    if (!extent.known || extent.positionDependent) return false;
    extent.join({true, 0, 0, width, height});
    if (!std::isfinite(extent.left) || !std::isfinite(extent.top) ||
        !std::isfinite(extent.right) || !std::isfinite(extent.bottom))
        return false;
    left = extent.left;
    top = extent.top;
    right = extent.right;
    bottom = extent.bottom;
    return true;
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_paint_subtree_damage(int slot, int keep, int coveredCount) {
    using namespace peach_paint;
    paintDamageOutput.assign(1, 0);
    if (slot < 0) return paintDamageOutput.data();
    const auto emit = [](int target, bool keep, const InkExtent& extent) {
        if (extent.known && !(extent.left <= extent.right && extent.top <= extent.bottom)) return;
        paintDamageOutput.insert(paintDamageOutput.end(), {static_cast<double>(target), keep ? 1.0 : 0.0,
            extent.known ? 1.0 : 0.0, extent.left, extent.top, extent.right, extent.bottom});
        paintDamageOutput[0]++;
    };
    int target = slot;
    const size_t safeCovered = coveredCount > 0
        ? std::min(static_cast<size_t>(coveredCount), paintStyleInput.size()) : 0;
    bool coveredActive = safeCovered > 0;
    const auto& node = nodeFacts(slot);
    const bool anchor = node.noteScale == CanvasNoteScale::anchor;
    bool checkHoists = anchor || (ints(slot)[kFlags] & kHoistFlags);
    bool projectionSafe = !(ints(slot)[kFlags] & kSourceLayerProjection) && projectionMatchesTree(slot);
    const auto covered = [&](int parent) {
        return coveredActive && std::binary_search(
            paintStyleInput.begin(), paintStyleInput.begin() + safeCovered, parent);
    };
    int walkSteps = 0;
    for (int child = slot, parent; walkSteps < 512 && (parent = parentSlot(child)) >= 0;
         child = parent, ++walkSteps) {
        const auto& pf = nodeFacts(parent);
        if (pf.kind == paintField("portal-view")) break;
        if (coveredActive) {
            if (const auto* sf = findStyleFacts(parent); sf && (sf->policyBits & kPolicyLiquidGlass))
                coveredActive = false;
        }
        const int flags = ints(parent)[kFlags];
        if ((pf.flags & kNodeLayoutAnimation) || (flags & kStickyHeader)) {
            InkExtent unknown; unknown.known = false;
            emit(slot,false,unknown);
            return paintDamageOutput.data();
        }
        const bool anchorParent = pf.noteScale == CanvasNoteScale::anchor && (flags & kTransform);
        checkHoists |= anchorParent || (flags & kHoistFlags);
        constexpr int kResolvedSubtreeComplex =
            kComplexPaintProjection & ~(kHoistFlags | kTransformUnbounded);
        projectionSafe = projectionSafe && !(flags & kResolvedSubtreeComplex) &&
            !((flags & kTransformUnbounded) && !(flags & kTransform)) &&
            projectionMatchesTree(parent);
        const double* geometry = doubles(parent);
        const double zoom = geometry[kZoomScale];
        if (pf.kind == paintField("svg-root") || (zoom != 0 && zoom != 1) || anchorParent ||
            peach_style_store::transformHasNonTranslate(parent)) {
            if (covered(parent)) return paintDamageOutput.data();
            target = parent;
            coveredActive = false;
            projectionSafe &= axisAlignedViewTransform(parent, zoom);
        }
        if (covered(parent)) return paintDamageOutput.data();
        if ((pf.flags & kNodeHidden) && coveredActive && confinedToHiddenBranch(slot, parent))
            return paintDamageOutput.data();
    }
    bool projected = false;
    if (projectionSafe && (target != slot || anchor) && node.kind != paintField("portal-view")) {
        if (const auto damage = projectedPaintDamage(slot, true, checkHoists)) {
            projected = true;
            target = slot;
            if (!damage->none)
                emit(slot, keep, {true, damage->left, damage->top, damage->right, damage->bottom});
        }
    }
    if (!projected && nodeFacts(target).kind != paintField("portal-view")) {
        double x,y;
        // paintExtent applies the target's own transform.
        absolutePosition(target, false, x, y);
        const auto* d = doubles(target);
        const bool presented = (ints(target)[kFlags] & kPresentedBox) != 0;
        emit(target,keep && target == slot,paintExtent(target,x,y,
            d[presented ? kPresentedWidth : kWidth],
            d[presented ? kPresentedHeight : kHeight],true,true));
    }
    for (int portal : peach_portals::subtreePortals(target)) {
        const auto* d = doubles(portal);
        emit(portal,false,paintExtent(portal,d[kX],d[kY],d[kWidth],d[kHeight],true,true));
    }
    return paintDamageOutput.data();
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_paint_resize_damage(int slot) {
    using namespace peach_paint;
    if (slot < 0 || nodeFacts(slot).kind != paintField("view") ||
        (nodeFacts(slot).flags & kNodeLayoutAnimation)) return 0;
    const double zoom = doubles(slot)[kZoomScale];
    if (zoom != 0 && zoom != 1) return 0;
    constexpr int flags = kPortalView | kPortalHost | kPresentationLayerTransform | kTransformUnbounded |
        kOverflowClip | kTransform | kTransformStyle | kLayoutTransform | kPresentedBox | kPresentationStyle |
        kMaskSlot | kStickyHeader | kHoistHost | kLiquidGlassStyle | kDisplayContents | kSourceLayerProjection;
    if (ints(slot)[kFlags] & flags) return 0;
    int steps = 0;
    for (int parent = ints(slot)[kParent]; parent >= 0 && steps < 512; parent = ints(parent)[kParent], ++steps) {
        const auto& node = nodeFacts(parent);
        const double zoom = doubles(parent)[kZoomScale];
        if (node.kind == paintField("portal-view") || node.kind == paintField("svg-root") ||
            (node.flags & kNodeLayoutAnimation) || (ints(parent)[kFlags] & kStickyHeader) ||
            (zoom != 0 && zoom != 1) || peach_style_store::transformHasNonTranslate(parent)) return 0;
    }
    double x,y;
    absolutePosition(slot,true,x,y);
    const auto* d = doubles(slot);
    const auto extent = paintExtent(slot,x,y,d[kWidth],d[kHeight],true,false);
    if (!extent.known) return 0;
    if (!(extent.left <= extent.right && extent.top <= extent.bottom)) return 1;
    paintExtentOutput[0] = extent.left; paintExtentOutput[1] = extent.top;
    paintExtentOutput[2] = extent.right; paintExtentOutput[3] = extent.bottom;
    return 2;
}

extern "C" int peach_paint_ink_damage(int slot) {
    using namespace peach_paint;
    if (slot < 0) return 0;
    syncClassificationContext(0, false);
    const auto* d = doubles(slot);
    const double w = d[kWidth], h = d[kHeight];
    if (!(w > 0 && h > 0)) return 0;
    if (const auto* sf = findStyleFacts(slot); sf && (sf->policyBits & kPolicyLiquidGlass)) return 0;
    const auto extent = paintExtent(slot,0,0,w,h,true,false);
    if (!extent.known) return 1;
    if (!(extent.left <= extent.right && extent.top <= extent.bottom) ||
        (extent.left >= 0 && extent.top >= 0 && extent.right <= w && extent.bottom <= h)) return 0;
    paintExtentOutput[0] = extent.left; paintExtentOutput[1] = extent.top;
    paintExtentOutput[2] = extent.right; paintExtentOutput[3] = extent.bottom;
    return 2;
}


static double damageOut[8];

static peach_damage::Rect* damageBucket(peach_damage::Accumulator& a, int bucket) {
    switch (bucket) {
        case 0: return &a.source;
        case 1: return &a.portal;
        case 2: return &a.glassAnimation;
        case 4: return &a.backdropSample;
        case 5: return &a.lastBackdropSample;
        case 6: return &a.lastDamage;
        case 7: return &a.lastClip;
        case 8: return &a.initial;
        case 9: return &a.clip;
        case 10: return &a.motion;
        case 11: return &a.levelClips[0];
        default: peach_fatal("an unknown damage bucket");
    }
}

extern "C" const double* peach_portal_plan(int query, int slot, double tree, double layout,
                                          double layoutResult);

extern "C" double peach_node_clock(int column, double delta);

static bool nodeMayCover(int slot, int depth, bool portal) {
    using namespace peach_paint;
    const auto& facts = nodeFacts(slot);
    if ((facts.flags & (kNodeHidden | kNodeDetached | kNodePromoted | kNodeLayoutAnimation |
                        kNodeMaskSlot | kNodeViewMask)) ||
        facts.gradientMask || policyRawText(slot) ||
        policyText(policyStyle(slot, "display"), "none"))
        return false;
    const int32_t* i = ints(slot);
    const double* d = doubles(slot);
    if (peach_style_store::transformActive(slot) || (i[kFlags] & (kTransform | kTransformStyle))) {
        // a sheet keeps its slide binding after the card has come to rest.
        constexpr std::array<double, 9> identity{1, 0, 0, 0, 1, 0, 0, 0, 1};
        if (!portal || !(i[kFlags] & kPresentationLayerTransform) ||
            peach_style_store::transformHasNonTranslate(slot) ||
            !std::equal(identity.begin(), identity.end(), d + kMatrix)) return false;
    }
    return !(d[kOpacity] != 1 || (d[kZoomScale] != 0 && d[kZoomScale] != 1) ||
        d[kTranslateX] != 0 || d[kTranslateY] != 0 ||
        (depth > 0 && d[kZIndex] < 0) ||
        !peach_style_store::effectRecord(slot).filterOps.empty() ||
        ((i[kFlags] & kPortalView) && (!portal || depth > 0)) ||
        (i[kFlags] & (kTransformUnbounded | kHoisted | kStickyHeader | kPresentedBox |
                      kDisplayContents | kSwiftUIOpacity)) ||
        (i[kPaintBits] & (kPaintBlendLayer | kPaintMixBlend | kPaintViewMask |
                          kPaintMaskSamplesBackdrop | kPaintMaskSeedsBackdrop)));
}

static bool nodeClips(int slot) {
    using namespace peach_paint;
    return (ints(slot)[kFlags] & kOverflowClip) != 0 || (ints(slot)[kPaintBits] & kPaintClip) != 0 ||
           policyText(policyStyle(slot, "overflow"), "hidden");
}

static bool nodeRounds(int slot) {
    const double* d = doubles(slot);
    return d[kRadii] != 0 || d[kRadii + 1] != 0 || d[kRadii + 2] != 0 || d[kRadii + 3] != 0;
}

static bool portalCoversRect(int slot, const peach_damage::Rect& rect, int depth, int& budget) {
    using namespace peach_paint;
    if (slot < 0 || budget == 0 || peach_paint::paintNodeSkips(slot))
        return false;
    --budget;
    if (!nodeMayCover(slot, depth, true)) return false;
    double x = 0, y = 0;
    absolutePosition(slot, true, x, y);
    const double* d = doubles(slot);
    const double inset = std::min({rect.left - x, rect.top - y,
                                   x + d[kWidth] - rect.right, y + d[kHeight] - rect.bottom});
    const bool covers = inset >= 1;
    SkColor4f fill;
    if (covers && opaqueBackground(slot, fill, inset - 1)) return true;
    if (nodeClips(slot) && (!covers || nodeRounds(slot))) return false;
    for (int child = ints(slot)[kFirstChild]; child >= 0 && budget; child = ints(child)[kNextSibling])
        if (portalCoversRect(child, rect, depth + 1, budget)) return true;
    return false;
}

// the opaque areas later siblings paint, collected once for a batch of damage:
// a map moves hundreds of siblings together, and each asks about all the later ones.
struct LaterOpaqueAreas {
    struct Level {
        size_t from = 0;
        bool started = false;
        std::vector<std::pair<size_t, peach_damage::Rect>> areas;
    };
    std::unordered_map<int, Level> levels;

    bool cover(int parent, int child, const peach_damage::Rect& rect) {
        const auto& order = peach_paint::paintOrder(parent);
        const auto at = std::find(order.begin(), order.end(), child);
        if (at == order.end()) return false;
        const size_t after = size_t(at - order.begin()) + 1;
        auto& level = levels[parent];
        if (!level.started) { level.started = true; level.from = order.size(); }
        while (level.from > after) {
            --level.from;
            collect(order[level.from], 0, {-INFINITY, -INFINITY, INFINITY, INFINITY, true}, level);
        }
        constexpr double kEps = 1e-3;
        for (const auto& [index, area] : level.areas)
            if (index >= after && rect.left >= area.left - kEps && rect.top >= area.top - kEps &&
                rect.right <= area.right + kEps && rect.bottom <= area.bottom + kEps) return true;
        return false;
    }

private:
    static void collect(int slot, int depth, peach_damage::Rect clip, Level& level) {
        using namespace peach_paint;
        if (slot < 0 || depth > 5 || !nodeMayCover(slot, depth, false)) return;
        double x = 0, y = 0;
        absolutePosition(slot, true, x, y);
        const double* d = doubles(slot);
        const auto own = peach_damage::box(std::max(clip.left, x), std::max(clip.top, y),
            std::min(clip.right, x + d[kWidth]), std::min(clip.bottom, y + d[kHeight]));
        SkColor4f fill;
        if (own.right > own.left && own.bottom > own.top && opaqueBackground(slot, fill, 0))
            level.areas.emplace_back(level.from, own);
        if (nodeClips(slot)) {
            if (nodeRounds(slot)) return;
            clip = own;
        }
        for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
            collect(child, depth + 1, clip, level);
    }
};

static bool untransformedAncestorChain(int slot) {
    using namespace peach_paint;
    int steps = 0;
    for (int anc = slot; anc >= 0 && steps < 512; anc = ints(anc)[kParent], ++steps) {
        const int32_t* i = ints(anc);
        const double* d = doubles(anc);
        if ((i[kFlags] & (kTransform | kTransformStyle | kTransformUnbounded | kPresentedBox |
                          kHoisted | kPortalView | kPortalHost | kSourceLayerProjection |
                          kStickyHeader)) ||
            peach_style_store::transformActive(anc) ||
            (d[kZoomScale] != 0 && d[kZoomScale] != 1) ||
            d[kTranslateX] != 0 || d[kTranslateY] != 0)
            return false;
    }
    return true;
}

static bool occludedByLaterSibling(int target, const peach_damage::Rect& rect, LaterOpaqueAreas& later) {
    using namespace peach_paint;
    if (target < 0 || !rect.has || !std::isfinite(rect.left) || !std::isfinite(rect.top) ||
        !std::isfinite(rect.right) || !std::isfinite(rect.bottom) ||
        rect.right <= rect.left || rect.bottom <= rect.top)
        return false;
    if (!subtreeProjectionMatchesTree(target)) return false;
    int steps = 0;
    for (int child = target, parent = parentSlot(child); parent >= 0 && steps < 512;
         child = parent, parent = parentSlot(child), ++steps) {
        const auto& cf = nodeFacts(child);
        const int32_t cflags = ints(child)[kFlags];
        if ((cf.flags & (kNodePromoted | kNodeLiveCapture)) ||
            (cflags & (kHoisted | kPortalView | kPortalHost | kSourceLayerProjection)))
            return false;
        if (!untransformedAncestorChain(parent)) continue;
        if (later.cover(parent, child, rect)) return true;
    }
    return false;
}

static int damageBatch(int op, int batch, int slot, int flags, double left, double top,
                       double right, double bottom, LaterOpaqueAreas* shared = nullptr) {
    if (!kClientPaintWalk) return 0;
    static std::unordered_map<int, std::vector<double>> batches;
    static int last = 0;
    if (op == 3) {
        if (batch) {
            auto entry = batches.extract(batch);
            if (slot && entry) damages.at(slot).addIngress(entry.mapped().data(), entry.mapped().size() / 7);
        }
        return 0;
    }
    const auto append = [&](int target, int keep, const peach_damage::Rect& rect) {
        if (!batch) batch = ++last;
        const double* phase = peach_portal_plan(keep ? 4 : 3, target, peach_node_clock(0, 0),
            peach_node_clock(3, 0), peach_node_clock(5, 0));
        auto& rows = batches[batch];
        rows.insert(rows.end(), {phase[0], phase[1], phase[2], rect.left, rect.top, rect.right, rect.bottom});
    };
    if (op == 0) {
        append(slot, flags, peach_damage::box(left, top, right, bottom));
    } else if (op == 1) {
        const double* out = peach_paint_subtree_damage(slot, flags, int(left));
        const std::vector<double> rows(out + 1, out + 1 + int(out[0]) * 7);
        LaterOpaqueAreas own;
        auto& later = shared ? *shared : own;
        for (size_t at = 0; at < rows.size(); at += 7) {
            const double* row = rows.data() + at;
            const int target = int(row[0]);
            const auto rect = row[2] ? peach_damage::box(row[3], row[4], row[5], row[6])
                                     : peach_damage::fullRect();
            if (row[2] && occludedByLaterSibling(target, rect, later)) continue;
            append(target, int(row[1]), rect);
        }
    } else if (op == 2) {
        const int result = peach_paint_resize_damage(slot);
        if (!result) return -1;
        if (result == 2)
            append(slot, 0, peach_damage::box(paintExtentOutput[0], paintExtentOutput[1],
                                              paintExtentOutput[2], paintExtentOutput[3]));
    }
    return batch;
}

extern "C" EMSCRIPTEN_KEEPALIVE int peach_damage_batch(int op, int batch, int slot, int flags) {
    if (op == 4 || op == 5) {
        const int id = op == 4 ? damages.create() : slot;
        if (op == 5 || flags)
            peach_damage_add(id, 0, damageOut[0], damageOut[1], damageOut[2], damageOut[3]);
        return id;
    }
    if (op == 0)
        return damageBatch(op, batch, slot, flags, damageOut[0], damageOut[1], damageOut[2], damageOut[3]);
    if (op == 1 || op == 2) peach_paint::syncClassificationContext(0, false);
    if (op == 1) {
        const size_t safeCount = flags > 0
            ? std::min(static_cast<size_t>(flags), paintStyleInput.size()) : 0;
        std::sort(paintStyleInput.begin(), paintStyleInput.begin() + safeCount);
        return damageBatch(op, batch, slot, 0, static_cast<double>(safeCount), 0, 0, 0);
    }
    return damageBatch(op, batch, slot, 0, flags, 0, 0, 0);
}

int peach_paint_import_damage(int batch, std::vector<int> slots) {
    peach_paint::syncClassificationContext(0, false);
    std::sort(slots.begin(), slots.end());
    slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
    paintStyleInput.assign(slots.begin(), slots.end());
    LaterOpaqueAreas later;
    for (const int slot : slots)
        batch = damageBatch(1, batch, slot, 0, slots.size(), 0, 0, 0, &later);
    return batch;
}

void peach_paint_commit_import_damage(int batch, int id, bool full) {
    if (id) {
        auto& damage = damages.at(id);
        if (full) damage.add(damage.source, peach_damage::fullRect());
        else if (!damage.source.has) damage.source = peach_damage::box(0, 0, 0, 0);
    }
    damageBatch(3, batch, id, 0, 0, 0, 0, 0);
}

void peach_paint_reveal_damage(int id, uint64_t node) {
    auto& revealing = damages.at(id).revealing;
    if (std::ranges::find(revealing, node) == revealing.end()) revealing.push_back(node);
}

bool peach_paint_revealing(int id, uint64_t node) {
    return id > 0 && std::ranges::count(damages.at(id).revealing, node);
}

// a node a layer took before its first paint never draws into the base
static void settleRevealing(int id) {
    std::vector<int> drawn;
    for (const auto node : std::exchange(damages.at(id).revealing, {})) {
        const int slot = peach_core_scene::sceneSlots().resolve(node);
        if (slot >= 0 && !(peach_paint::nodeFacts(slot).flags & peach_paint::kNodePromoted)) drawn.push_back(slot);
    }
    if (!drawn.empty()) peach_paint_commit_import_damage(peach_paint_import_damage(0, std::move(drawn)), id, false);
}

// a pending glass record in first-damage order, for frame diagnostics
extern "C" EMSCRIPTEN_KEEPALIVE int peach_damage_glass_read(int id, int index) {
    const auto& contents = damages.at(id).glassContents;
    if (index < 0) peach_fatal("a negative glass damage index");
    if (static_cast<size_t>(index) >= contents.size()) return 0;
    const auto& glass = contents[index];
    damageOut[0] = glass.id;
    damageOut[1] = glass.level;
    damageOut[2] = glass.rect.left;
    damageOut[3] = glass.rect.top;
    damageOut[4] = glass.rect.right;
    damageOut[5] = glass.rect.bottom;
    return 1;
}

extern "C" EMSCRIPTEN_KEEPALIVE double* peach_damage_out() { return damageOut; }

// leave covered damage in the base until the next draw, including a reveal.
bool peach_damage::presentationCovered(int id) {
    const auto& a = damages.at(id);
    if (a.root < 0 || a.forceFull || a.sourceUnknown || !a.source.has || isEmpty(a.source) ||
        !isFinite(a.source) || a.portal.has || a.glassAnimation.has || a.glassContentTouched ||
        !a.lastBackdropSamplesFinite || Accumulator::overlapsAny(a.lastBackdropSamples, a.source))
        return false;
    const auto& plan = peach_portals::framePlan(a.root);
    if (!plan.overApp || plan.app.size() < 2) return false;
    const int portal = plan.app[plan.app.size() - 2];
    int budget = 64;
    return peach_portals::overAppPortal(portal) && portalCoversRect(portal, a.source, 0, budget);
}

peach_damage::Rect peach_damage::lastPaintClip(int id) {
    return id > 0 ? damages.at(id).lastClip : Rect{};
}

void peach_damage::recordFullPaint(int id) {
    if (id <= 0) return;
    auto& a = damages.at(id);
    a.lastDamage = fullRect();
    a.lastClip = {};
}

sk_sp<SkImage> peach_damage::presentedBase(int id, SkSurface* surface) {
    if (id <= 0) return {};
    auto& a = damages.at(id);
    if (a.baseFrom != reinterpret_cast<uintptr_t>(surface) || a.bases.empty()) return {};
    auto& base = a.bases.front();
#ifdef SK_GRAPHITE
    // the departing card keeps this image while later frames patch a new target.
    base.target.reset();
#endif
    return base.image;
}

extern "C" int peach_damage_create() { return damages.create(); }

extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_dispose(int id) { damages.dispose(id); }

extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_add(int id, int bucket, double left, double top,
                                                      double right, double bottom) {
    auto& damage = damages.at(id);
    const auto rect = peach_damage::box(left, top, right, bottom);
    if (bucket == 4) damage.addBackdropSample(rect);
    else if (bucket <= 2) damage.add(*damageBucket(damage, bucket), rect);
    else peach_damage::unite(*damageBucket(damage, bucket), rect);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_source_pair(
    int id, int hasBefore, double beforeLeft, double beforeTop, double beforeRight,
    double beforeBottom, int hasAfter, double afterLeft, double afterTop,
    double afterRight, double afterBottom) {
    const peach_damage::Rect before{beforeLeft, beforeTop, beforeRight, beforeBottom,
                                    hasBefore != 0};
    const peach_damage::Rect after{afterLeft, afterTop, afterRight, afterBottom,
                                   hasAfter != 0};
    damages.at(id).addSourcePair(before, after);
}

// damage glass `glassId`, which paints in `level`, paints over its own
// backdrop capture
extern "C" void peach_damage_glass_content(int id, double glassId,
                                                                int level, double left,
                                                                double top, double right,
                                                                double bottom) {
    damages.at(id).addGlassContent(glassId, level, peach_damage::box(left, top, right, bottom));
}

// damage proven to paint in `level`, over the retained base under it
extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_add_over(int id, int level, double left,
                                                           double top, double right,
                                                           double bottom) {
    damages.at(id).addOver(level, peach_damage::box(left, top, right, bottom));
}

// a split frame's clip for `level`, to the out buffer as has, left, top,
// right, bottom
extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_level_clip(int id, int level) {
    const peach_damage::Accumulator& a = damages.at(id);
    if (level < 0 || level > a.top) peach_fatal("a damage clip read past the frame's levels");
    const peach_damage::Rect& rect = a.levelClips[level];
    damageOut[0] = rect.has;
    damageOut[1] = rect.left;
    damageOut[2] = rect.top;
    damageOut[3] = rect.right;
    damageOut[4] = rect.bottom;
}

// a known source that damages nothing yet: the frame's damage is present and
// empty, never absent
extern "C" bool peach_damage_deferred(int id) {
    return damages.at(id).hasDamage();
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_touch(int id) {
    peach_damage::Accumulator& a = damages.at(id);
    if (!a.source.has) a.source = peach_damage::box(0, 0, 0, 0);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_force_full(int id) {
    damages.at(id).forceFull = true;
}

// writes the frame's clip reason, area, ratio and whether it grew to the
// backdrop samplers, then whether no visible pixel can change, to the out
// buffer. `paintFloor` is the scene table's floor
static uint64_t damageStats[peach_damage::kClipReasonCount]{};

void peach_damage::appendCounterStats(std::string& out) {
    peach::diagnostics::appendCounters(out, kClipReasonNames, damageStats);
}

extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_begin(int id, double width, double height,
                                                        double dpr, double threshold,
                                                        int forced, int root, double paintFloor) {
    settleRevealing(id);
    peach_damage::Accumulator& a = damages.at(id);
    const bool rasterFull =
            root >= 0 && !forced && prepareRasterTransformFullRedraw(root, paintFloor);
    a.root = root;
    if (kClientPaintWalk) syncBases(a);
    const bool emptyVisible = a.begin<kClientPaintWalk>(width, height, dpr, threshold,
        forced != 0 || rasterFull);
    ++damageStats[a.reason];
    damageOut[0] = a.reason;
    damageOut[1] = a.area;
    damageOut[2] = a.ratio;
    damageOut[3] = a.grown;
    damageOut[4] = emptyVisible;
    damageOut[5] = a.split;
    damageOut[6] = a.changed;
}

// the surface whose scene accumulator `id` retains under each of its `top`
// presentation levels while something presents over the app, null for none
extern "C" void peach_damage_overlay_base(int id, SkSurface* surface, int adopt, int top) {
    peach_damage::Accumulator& a = damages.at(id);
    a.baseSurface = reinterpret_cast<uintptr_t>(surface);
    a.adoptBase = adopt != 0;
    a.top = std::clamp(top, 1, peach_damage::kMaxLevels - 1);
}

// whether the frame keeps a base under its first presentation: a level
// whose rows no base held takes its base from a repaint of the level under it
extern "C" int peach_damage_has_base(int id, int top) {
    peach_damage::Accumulator& a = damages.at(id);
    a.top = std::clamp(top, 1, peach_damage::kMaxLevels - 1);
    syncBases(a);
    return a.bases.size() == static_cast<size_t>(a.top) && a.bases[0].image;
}

// ink painted over the root that no portal bounds (a zoom source, a source
// projection): the next frame cannot adopt a base from a partial repaint
extern "C" void peach_damage_overlay_unknown(int id) {
    if (id) damages.at(id).overlayUnknown = true;
}

static SkIRect damageDeviceRect(const peach_damage::Rect& rect, double dpr) {
    return SkIRect::MakeLTRB(static_cast<int>(std::lround(rect.left * dpr)),
                             static_cast<int>(std::lround(rect.top * dpr)),
                             static_cast<int>(std::lround(rect.right * dpr)),
                             static_cast<int>(std::lround(rect.bottom * dpr)));
}

// a frame's base step for the next level, after everything under that level
// painted and before the level does. its retained base takes what the levels
// below repainted (the whole surface on a whole repaint), and a split frame
// copies the base back over the level's clip, where the last frame's higher
// levels still sit. what paints from here to the next step paints at that
// level, inside the clip this leaves on `canvas`, which the caller restores
// before the next step
extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_base(int id, SkCanvas* canvas) {
    if (!canvas) return;
    peach_damage::Accumulator& a = damages.at(id);
    if (a.phase >= a.top) peach_fatal("a base step past the surface's levels");
    const int level = ++a.phase;
    a.replayedAt[level] = glasses.samples().size();
    a.movedAt[level] = glasses.movedBounds().size();
    SkSurface* surface = canvas->getSurface();
    SkPaint copy;
    copy.setBlendMode(SkBlendMode::kSrc);
    const bool owned = surface && reinterpret_cast<uintptr_t>(surface) == a.baseSurface;
    auto& retained = a.bases[level - 1];
    const bool fresh = owned && a.clip.has && !a.adopting && a.based && !retained.image;
    const bool whole = !a.clip.has || a.adopting || fresh;
    sk_sp<SkImage> base = std::move(retained.image);
    // what differs from the base this replaces, null for all of it
    SkIRect painted = SkIRect::MakeEmpty();
    const SkIRect* changed = nullptr;
    if (!whole) {
        painted = damageDeviceRect(a.split ? a.levelClips[level - 1] : a.clip, a.frameDpr);
        changed = &painted;
    }
    const bool repainted = owned && (whole || (a.based && !painted.isEmpty()));
    const auto drawDamage = [&](SkCanvas* into, const sk_sp<SkImage>& image, int x, int y) {
        into->save();
        if (changed) into->clipIRect(painted);
        into->drawImage(image, static_cast<float>(x), static_cast<float>(y), SkSamplingOptions(),
                        &copy);
        into->restore();
    };
    const bool disjointLevel0 =
        !whole && level == 1 && a.split && a.level0Clips.size() > 1;
    if (!owned || (!whole && !a.based)) {
        base = nullptr;
    } else if (whole || (!disjointLevel0 &&
                        painted.contains(SkIRect::MakeWH(surface->width(), surface->height())))) {
#ifdef SK_GRAPHITE
        retained.target.reset();
#endif
        // perf: let Graphite reuse the old full-screen texture for the moving sheet's next base.
        base.reset();
        base = peach_surface_snapshot::snapshot(surface);
    } else if (repainted && disjointLevel0) {
        SkSurface* next = nullptr;
        sk_sp<SkSurface> created;
#ifdef SK_GRAPHITE
        next = retained.target.get();
#endif
        if (!next) {
            created = surface->makeSurface(surface->imageInfo());
            next = created.get();
        }
        if (next) {
            auto* into = next->getCanvas();
            if (!into) {
                base = nullptr;
            } else {
                if (created)
                    into->drawImage(base, 0, 0, SkSamplingOptions(), &copy);
                const SkIRect surfBounds = SkIRect::MakeWH(surface->width(), surface->height());
                bool ok = true;
                for (const peach_damage::Rect& box : a.level0Clips) {
                    SkIRect piece = damageDeviceRect(box, a.frameDpr);
                    if (!piece.intersect(surfBounds) || piece.isEmpty()) continue;
                    sk_sp<SkImage> patch = peach_surface_snapshot::snapshot(surface, piece);
                    if (!patch) {
                        ok = false;
                        break;
                    }
                    into->save();
                    into->clipIRect(piece);
                    into->drawImage(patch, static_cast<float>(piece.left()),
                                    static_cast<float>(piece.top()), SkSamplingOptions(), &copy);
                    into->restore();
                }
                if (!ok) {
                    base = nullptr;
                } else {
#ifdef SK_GRAPHITE
                    if (surface->recorder()) {
                        if (created) {
                            retained.target = std::move(created);
                            base = SkSurfaces::AsImage(retained.target);
                        }
                    } else
#endif
                        base = peach_surface_snapshot::take(std::move(created));
                }
            }
        } else {
            base = nullptr;
        }
    } else if (repainted) {
        sk_sp<SkImage> patch = peach_surface_snapshot::snapshot(surface, painted);
        if (!patch) {
            base = nullptr;
        } else {
            SkSurface* next = nullptr;
            sk_sp<SkSurface> created;
#ifdef SK_GRAPHITE
            next = retained.target.get();
#endif
            if (!next) {
                created = surface->makeSurface(surface->imageInfo());
                next = created.get();
            }
            if (next) {
                auto* into = next->getCanvas();
                if (!into) {
                    base = nullptr;
                } else {
                    if (created)
                        into->drawImage(base, 0, 0, SkSamplingOptions(), &copy);
                    drawDamage(into, patch, painted.left(), painted.top());
#ifdef SK_GRAPHITE
                    if (surface->recorder()) {
                        if (created) {
                            retained.target = std::move(created);
                            base = SkSurfaces::AsImage(retained.target);
                        }
                    } else
#endif
                        base = peach_surface_snapshot::take(std::move(created));
                }
            } else {
                base = nullptr;
            }
        }
    }
    // one base lost loses them all: the levels' clips assume each holds
    if (base) {
        retained.image = base;
        a.baseFrom = a.baseSurface;
    } else {
        a.dropBases();
        a.bases.resize(static_cast<size_t>(a.top));
    }
    // the level's glass samples this base while nothing has drawn over it
    const auto publish = [&] {
        if (surface) glassMaterial.levels().base(surface, level, base, changed, repainted);
    };
    if (!a.split) return publish();
    if (!base) {
        a.forceFull = true;
        return publish();
    }
    const peach_damage::Rect& clip = a.levelClips[level];
    const SkIRect restore = damageDeviceRect(clip, a.frameDpr);
    // the canvas already holds the base inside the lower level's paint, except between disjoint clips.
    if (!whole && (disjointLevel0 || !painted.contains(restore))) {
        canvas->save();
        canvas->resetMatrix();
        canvas->clipIRect(restore);
        canvas->drawImage(base, 0, 0, SkSamplingOptions(), &copy);
        canvas->restore();
    }
    publish();
    // this level repaints its own clip alone
    canvas->clipRect(SkRect::MakeLTRB(static_cast<float>(clip.left), static_cast<float>(clip.top),
                                      static_cast<float>(clip.right),
                                      static_cast<float>(clip.bottom)),
                     SkClipOp::kIntersect, false);
}

extern "C" int peach_damage_level0_clips(int id, double* out, int maxRects) {
    if (!out || maxRects <= 0) return 0;
    const auto& clips = damages.at(id).level0Clips;
    const int count = std::min(static_cast<int>(clips.size()), maxRects);
    for (int i = 0; i < count; ++i) {
        out[i * 4 + 0] = clips[i].left;
        out[i * 4 + 1] = clips[i].top;
        out[i * 4 + 2] = clips[i].right;
        out[i * 4 + 3] = clips[i].bottom;
    }
    return count;
}

// the frame's replayed glasses sample like any backdrop sampler, and one that
// moved under a new matrix skipped trackBackdropSignature's full redraw
extern "C" EMSCRIPTEN_KEEPALIVE void peach_damage_end(int id) {
    damages.at(id).end<kClientPaintWalk>(glasses.samples(), glasses.sampleReaches(),
                                         glasses.movedBounds());
}

// one rect to the out buffer as has, left, top, right, bottom, then whether
// the next frame must repaint in full, whether the source is unknown and
// whether a glass animation asks for a frame. -1 reads the scheduling flags
// into the first lane
extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_damage_read(int id, int which) {
    auto& a = damages.at(id);
    if (which == -1) {
        const bool deferred = a.hasDamage();
        const bool pending = deferred || a.sourceUnknown || a.forceFull;
        damageOut[0] = (peach_damage::isFull(a.source) ? peach_damage::kSourceFull : 0) |
                       (deferred ? peach_damage::kDeferred : 0) |
                       (pending ? peach_damage::kPending : 0);
        return static_cast<uintptr_t>(damageOut[0]);
    }
    const peach_damage::Rect* rect = damageBucket(a, which);
    damageOut[0] = rect->has;
    damageOut[1] = rect->left;
    damageOut[2] = rect->top;
    damageOut[3] = rect->right;
    damageOut[4] = rect->bottom;
    damageOut[5] = a.forceFull;
    damageOut[6] = a.sourceUnknown;
    damageOut[7] = a.glassAnimation.has;
    return reinterpret_cast<uintptr_t>(damageOut);
}

// the bounds of the approximate motion draws accumulator `id` kept since the
// last call, read as peach_damage_read reads a bucket, then cleared
extern "C" EMSCRIPTEN_KEEPALIVE uintptr_t peach_damage_motion_take(int id) {
    const auto out = peach_damage_read(id, 10);
    damages.at(id).motion = {};
    return out;
}

namespace {

extern "C" void peach_scene_bounds(int slot, int hasExtent, double left, double top, double right,
                                  double bottom);
extern "C" uintptr_t peach_scene_bounds_out();

}  // namespace

peach_damage::Damage peach_composite::joinLayerInkDamage(int slot, peach_damage::Damage box) {
    bool scaledAncestor = false;
    bool canProject = !(ints(slot)[kFlags] & (kHoisted | kSourceLayerProjection | kPortalView |
        kPresentedBox | kLiquidGlassStyle));
    int steps = 0;
    for (int parent = ints(slot)[kParent]; canProject && parent >= 0 && steps < 512;
         parent = ints(parent)[kParent], ++steps) {
        const int flags = ints(parent)[kFlags];
        if (flags & kPortalView) break;
        constexpr int kResolvedLayerComplex =
            (kComplexPaintProjection & ~kTransformUnbounded) | kStickyHeader | kLiquidGlassStyle;
        canProject = !(flags & kResolvedLayerComplex) &&
            !((flags & kTransformUnbounded) && !(flags & kTransform));
        const double zoom = doubles(parent)[kZoomScale];
        const bool anchorParent =
            peach_paint::nodeFacts(parent).noteScale == peach_paint::CanvasNoteScale::anchor &&
            (flags & kTransform);
        if ((zoom != 0 && zoom != 1) || anchorParent ||
            peach_style_store::transformHasNonTranslate(parent)) {
            canProject &= axisAlignedViewTransform(parent, zoom);
            scaledAncestor = true;
        }
    }
    if (canProject && scaledAncestor)
        if (const auto projected = projectedPaintDamage(slot, false)) return *projected;
    const int kind = peach_paint_ink_damage(slot);
    if (kind == 1) box = peach_damage::kFullDamage;
    else if (kind) {
        peach_scene_bounds(slot, 1, paintExtentOutput[0], paintExtentOutput[1],
                           paintExtentOutput[2], paintExtentOutput[3]);
        const auto* result = reinterpret_cast<const double*>(peach_scene_bounds_out());
        if (result[0] == 2) box = peach_damage::kFullDamage;
        else if (result[0])
            box = peach_damage::join(box,{result[1],result[2],result[3],result[4],false,false});
    }
    return box;
}

int peach_composite::appendLayerOwnDamage(int batch, int slot, bool keep, const peach_damage::Damage& box) {
    if (box.none) return batch;
    return box.full ? damageBatch(0,batch,slot,keep,-INFINITY,-INFINITY,INFINITY,INFINITY) :
        damageBatch(0,batch,slot,keep,box.left,box.top,box.right,box.bottom);
}

void peach_composite::publishLayerDamage(int slot, int id, bool keep,
    const peach_damage::Damage& before, const peach_damage::Damage& after) {
    const auto asRect = [](const peach_damage::Damage& rect) {
        return rect.none ? peach_damage::Rect{} : rect.full ? peach_damage::fullRect() :
            peach_damage::box(rect.left,rect.top,rect.right,rect.bottom);
    };
    auto result = asRect(before);
    peach_damage::unite(result,asRect(after));
    if (!result.has) return;
    const int batch = damageBatch(0,0,slot,keep,result.left,result.top,result.right,result.bottom);
    damageBatch(3, batch, id, 0, 0, 0, 0, 0);
}

int peach_composite::appendLayerSubtreeDamage(int batch, int slot, bool keep, int covered) {
    const size_t safeCovered = covered > 0
        ? std::min(static_cast<size_t>(covered), paintStyleInput.size()) : 0;
    std::sort(paintStyleInput.begin(), paintStyleInput.begin() + safeCovered);
    return damageBatch(1, batch, slot, keep, static_cast<double>(safeCovered), 0, 0, 0);
}


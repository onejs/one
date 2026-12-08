#ifndef PEACH_PAINT_SOURCE_PORTAL_H_
#define PEACH_PAINT_SOURCE_PORTAL_H_

// drawChildren's levels other than a node's own children: a mirror draws
// another view's children, a layers portal its interaction layers alone, and a
// content portal the view itself. walk.cpp includes this among its walk.

inline int sourceRootShown = -1;
inline int filterInputRoot = -1;
// the sources enclosing portals are drawing, innermost last
inline std::vector<int> sourcesDrawing;

constexpr int kSourceChildren = 1;
constexpr int kSourceRoot = 2;
constexpr int kSourceNothing = 3;

struct SourceDraw {
    int mode = 0;
    int source = -1;
    bool layers = false;
};

inline SourceDraw sourceDraw(int slot) {
    using namespace peach_paint;
    SourceDraw draw;
    if (!(styleFacts(slot).flags & kMirrorChildren)) return draw;
    const auto& portal = policyStyle(slot, "_portalSourceTag");
    const auto& tag = portal.kind == kUndefined || portal.kind == kNull
                              ? policyStyle(slot, "_mirrorChildrenOf") : portal;
    if (!tag.defined()) return draw;
    draw.source = findPaintMirrorSource(slot, tag.numericValue());
    draw.layers = policyStyle(slot, "_portalSourceLayers").truthy();
    draw.mode = draw.source < 0 ? kSourceNothing
                : portal.defined() && !draw.layers ? kSourceRoot : kSourceChildren;
    return draw;
}

// a content portal's source as the portal draws it: opaque and classified as
// shown. its classification for where it sits returns, as stale as it was
struct SourceRootPose {
    const int slot;
    const double opacity, kindStamp, inputStamp;
    const int kind, bits, shown, filterRoot;
    const bool backface;
    explicit SourceRootPose(int source, bool filterInput = false)
        : slot(source), opacity(doubles(source)[kOpacity]),
          kindStamp(doubles(source)[kKindStamp]), inputStamp(doubles(source)[kPaintInputStamp]),
          kind(ints(source)[kPaintKind]), bits(ints(source)[kPaintBits]),
          shown(sourceRootShown), filterRoot(filterInputRoot),
          backface(peach_paint::paintNodeFacts[source].backface) {
        const_cast<double*>(doubles(slot))[kOpacity] = 1;
        if (!filterInput) sourceRootShown = slot;
        filterInputRoot = filterInput ? slot : -1;
    }
    ~SourceRootPose() {
        // read again: javascript can move the table
        double* d = const_cast<double*>(doubles(slot));
        int32_t* i = const_cast<int32_t*>(ints(slot));
        d[kOpacity] = opacity;
        d[kKindStamp] = kindStamp;
        d[kPaintInputStamp] = inputStamp;
        i[kPaintKind] = kind;
        i[kPaintBits] = bits;
        peach_paint::paintNodeFacts[slot].backface = backface;
        sourceRootShown = shown;
        filterInputRoot = filterRoot;
    }
    int classify(const Walk& walk) const {
        classifyNative(walk, slot, 0);
        peach_paint::paintNodeFacts[slot].backface = false;
        return ints(slot)[kPaintKind];
    }
};

// a layers portal whose source shows no interaction layer draws nothing
bool sourcePortalDraws(const Walk& walk, int slot) {
    const SourceDraw draw = sourceDraw(slot);
    return !(draw.layers && paintStyleValue(slot, "_portalSourceTag").defined() &&
             !(walk.flags & kWalkPrewarm) &&
             (draw.source < 0 || !peach_paint::glassVisibleInteraction(draw.source)));
}

void walkSourceChildren(Walk& walk, int source, bool layers, double childX, double childY,
                        double txOffX, double txOffY, const Clip* clip, double pathGen) {
    const size_t base = order.size();
    orderChildren(source);
    const size_t end = order.size();
    for (size_t index = base; index < end; ++index) {
        const int child = order[index];
        if (paintStyleValue(child, "_glassInteractionLayer").truthy() != layers) continue;
        double x = childX, y = childY, generation = pathGen;
        entryOrigin(source, child, x, y, generation);
        visit(walk, child, x, y, txOffX, txOffY, clip, generation, false);
    }
    order.resize(base);
}

void walkSourceRoot(Walk& walk, int portal, int source, double childX, double childY,
                    double txOffX, double txOffY, const Clip* clip) {
    if (walk.excluded && std::binary_search(walk.excluded->begin(), walk.excluded->end(),
                                            ints(source)[kTag]))
        return;
    const auto offset = peach_backdrop::sourcePortalOffset(portal, source);
    const bool posed = offset && (ints(source)[kFlags] & kPresentedBox);
    const auto* box = doubles(source);
    const double parentX = childX + (offset ? offset->x : 0) - box[posed ? kPresentedX : kX];
    const double parentY = childY + (offset ? offset->y : 0) - box[posed ? kPresentedY : kY];
    double sourceGen = 0;
    for (int a = ints(source)[kParent]; a >= 0; a = ints(a)[kParent])
        sourceGen = std::max(sourceGen, doubles(a)[kSelfGen]);
    const SourceRootPose pose(source);
    const int kind = pose.classify(walk);
    if (kind != kKindBox && kind != kKindHost && kind != kKindText && kind != kKindImage &&
        kind != kKindPicture && kind != kKindMaskedView)
        return;
    const int root = walk.sourceRoot, flattened = walk.flattened;
    const bool shared = walk.sourceShared;
    walk.sourceRoot = source;
    walk.sourceShared =
            peach_paint::policyText(paintStyleValue(portal, "_portalSourceMaterial"), "shared");
    walk.flattened = source;
    walk.drawn++;
    // its layer belongs to where it sits, so a host walks its children here
    paintBox(walk, source, parentX, parentY, txOffX, txOffY, clip, sourceGen,
             kind == kKindHost ? kKindBox : kind);
    walk.sourceRoot = root;
    walk.sourceShared = shared;
    walk.flattened = flattened;
}

// false leaves the node's own children to the caller
bool walkSource(Walk& walk, int parent, double childX, double childY, double txOffX,
                double txOffY, const Clip* clip, double pathGen) {
    if (!mirrorChildren(parent)) {
        if (parent != walk.sourceRoot || !walk.sourceShared) return false;
        walkSourceChildren(walk, parent, false, childX, childY, txOffX, txOffY, clip, pathGen);
        if (ints(parent)[kFlags] & kPortalHost)
            walkHosted(walk, parent, childX, childY, txOffX, txOffY, clip, pathGen);
        return true;
    }
    walk.unrecorded++;
    const SourceDraw draw = sourceDraw(parent);
    if (draw.mode == kSourceNothing) return true;
    // a portal its own source's drawing reaches again draws nothing there, as a
    // portal layer never renders itself
    if (std::find(sourcesDrawing.begin(), sourcesDrawing.end(), draw.source) != sourcesDrawing.end())
        return true;
    sourcesDrawing.push_back(draw.source);
    const int hosted = walk.hosted;
    walk.hosted = -1;
    if (draw.mode == kSourceRoot) {
        walkSourceRoot(walk, parent, draw.source, childX, childY, txOffX, txOffY, clip);
    } else {
        double sourceGen = 0;
        for (int a = draw.source; a >= 0; a = ints(a)[kParent])
            sourceGen = std::max(sourceGen, doubles(a)[kSelfGen]);
        walkSourceChildren(walk, draw.source, draw.layers, childX, childY, txOffX, txOffY, clip,
                           sourceGen);
    }
    walk.hosted = hosted;
    sourcesDrawing.pop_back();
    return true;
}

#endif

// drawIsolatedNode's walks (canvaskit-renderer.ts) beside its plain self walk.
// included by walk.cpp after source_portal.h
#ifndef PEACH_PAINT_ISOLATED_WALK_H
#define PEACH_PAINT_ISOLATED_WALK_H

// with self 1, a metal effect's input: the node without its own filter,
// backdrop colour matrix, transform and opacity, which compose that input's
// output later, while its descendants keep theirs. with self 0,
// react-native-view-shot's content capture: the node's own background over the
// content size javascript passes in txOffX and txOffY, then its children
// unscrolled at the origin with no viewport clip
void walkFilterInput(Walk& walk, int slot, double parentX, double parentY, double txOffX,
                     double txOffY, const Clip* clip, double pathGen) {
    const SourceRootPose pose(slot, true);
    // classifying publishes the node's filter, which the visit then goes without
    pose.classify(walk);
    int32_t* i = const_cast<int32_t*>(ints(slot));
    if (((i[kPaintBits] >> kPaintBlendShift) & kPaintBlendMask) == kPaintBlendMatrix)
        i[kPaintBits] &= ~(kPaintBlendLayer | kPaintFillBlend |
                           (kPaintBlendMask << kPaintBlendShift));
    FilterRecord filter;
    if (slot < static_cast<int>(filters.size())) std::swap(filter, filters[slot]);
    const int flattened = walk.flattened;
    walk.flattened = slot;
    visit(walk, slot, parentX, parentY, txOffX, txOffY, clip, pathGen, true);
    walk.flattened = flattened;
    if (slot < static_cast<int>(filters.size())) std::swap(filter, filters[slot]);
}

void walkContentSize(Walk& walk, int slot, double width, double height, double pathGen) {
    const auto box = peach_style_store::borderBox(slot, peach_paint::policyContext.dark);
    SkPaint paint;
    paint.setColor(SkColor4f{box.fill[0], box.fill[1], box.fill[2], box.fill[3]}, nullptr);
    walk.canvas->drawRect(SkRect::MakeWH(static_cast<float>(width), static_cast<float>(height)),
                          paint);
    walkChildren(walk, slot, 0, 0, 0, 0, nullptr, pathGen);
}

#endif

#include "../composite/rotation_viewport.h"

extern "C" double* peach_driver_record(int handle);
extern "C" void peach_driver_mark(double id);
extern "C" double peach_scroll_geometry(int op, int platform, double a, double b,
                                        double c, double d);
extern "C" void peach_transform_read(int slot);
extern "C" void peach_transform_translate(int slot, double width, double height);

extern "C" bool peach_driver_visible_inputs(int slot, bool mark);
extern "C" double peach_node_clock(int column, double delta);
extern "C" double peach_paint_floor();

namespace {
using namespace peach_scene;

struct VisibilityScan {
    double version, floor, until;
    const double* driver;
    bool count;
    int examined = 0, skipped = 0;

    bool relevant(int slot) {
        using namespace peach_core_scene;
        const auto handle = peach_scene_node_handle(slot);
        if (!handle || ints(slot)[kTextRole] == kTextFragment) return false;
        const auto* record = sceneRecordValues(slot);
        const double revision = record[kWireSubtreeRevision];
        if (record[kNativeAnimationScanRevision] == revision &&
            record[kNativeAnimationScanKeysRevision] == paintVisibilityRevision)
            return record[kNativeAnimationScanMayMark] != 0;
        bool candidate = peach_paint::paintVisibleAnimation(slot) || peach_driver_visible_inputs(slot, false) ||
                         (peach_paint::styleFacts(slot).flags & peach_paint::kAnimatedStyle);
        for (int child = ints(slot)[kFirstChild]; !candidate && child >= 0;
             child = ints(child)[kNextSibling])
            candidate = relevant(child);
        writeVisibilityScan(handle, revision, paintVisibilityRevision, candidate);
        return candidate;
    }

    void visit(int slot, double parentX, double parentY, double tx, double ty, const Clip* clip) {
        if (driver[1] >= until) return;
        using namespace peach_paint;
        using namespace peach_style_store;
        const auto& node = nodeFacts(slot);
        if ((node.flags & (kNodeHidden | kNodeDetached)) || visualDisplay(slot) == 1) return;
        const double* d = doubles(slot);
        const double x = parentX + d[kX], y = parentY + d[kY], w = d[kWidth], h = d[kHeight];
        const auto* record = peach_core_scene::sceneRecordValues(slot);
        const double childX = x - record[peach_core_scene::kModelScrollX];
        const double childY = y - record[peach_core_scene::kModelScrollY];
        const bool contents = (ints(slot)[kFlags] & kDisplayContents) != 0;
        const bool area = w > 0 && h > 0;
        const auto& overflow = policyStyle(slot, "overflow");
        const int overflowType = overflow.text == "hidden" ? 1 : overflow.text == "scroll" ? 2
                                 : overflow.text == "visible" ? 3 : 0;
        const bool clips = !contents && peach_scroll_geometry(16, 6, slot, overflowType, 0, 0);
        if (!contents && !area && clips) return;
        Clip inner;
        if (!contents && area) {
            Rect screen{x + tx, y + ty, w, h};
            bool projected = true;
            if (clip && transformActive(slot)) {
                peach_transform_resolve(slot, screen.x, screen.y, w, h);
                const auto* out = outputBuffer();
                projected = out[kTResValid] &&
                    projectedBounds(out + kTResMatrix, screen.x, screen.y, w, h, screen);
            }
            if (clip && projected &&
                (clip->right <= clip->left || clip->bottom <= clip->top ||
                 screen.x + screen.w < clip->left || screen.x > clip->right ||
                 screen.y + screen.h < clip->top || screen.y > clip->bottom) &&
                peach_scene_paint_bounded(slot, version)) return;
            const auto animations = paintVisibleAnimations.find(
                std::make_tuple(node.surface, node.generation, node.tag));
            if (animations != paintVisibleAnimations.end())
                for (const auto id : animations->second) peach_driver_mark(id);
            peach_driver_visible_inputs(slot, true);
            peach_transform_read(slot);
            if (outputBuffer()[kTReadHasNonTranslateEntry]) clip = nullptr;
            peach_transform_translate(slot, w, h);
            tx += outputBuffer()[0];
            ty += outputBuffer()[1];
            if (clip && clips) {
                double left = 0, top = 0, right = 0, bottom = 0;
                if (paintsAndroid) {
                    peach_border_read(slot, policyContext.dark);
                    const auto* border = outputBuffer();
                    left = border[kOutWidthLeft];
                    top = border[kOutWidthTop];
                    right = border[kOutWidthRight];
                    bottom = border[kOutWidthBottom];
                }
                const double l = x + tx + left, t = y + ty + top;
                inner = {std::max(clip->left, l), std::max(clip->top, t),
                         std::min(clip->right, l + std::max(0., w - left - right)),
                         std::min(clip->bottom, t + std::max(0., h - top - bottom))};
                clip = &inner;
            }
        }
        for (int child = ints(slot)[kFirstChild]; child >= 0;
             child = ints(child)[kNextSibling]) {
            if (!relevant(child)) continue;
            const bool culled = cullChild(child, childX, childY, tx, ty, clip, version, floor);
            if (count) {
                ++examined;
                skipped += culled;
            }
            if (!culled) visit(child, childX, childY, tx, ty, clip);
        }
    }
};

}  // namespace

extern "C" void peach_paint_visibility(int root, double width, double height, int flags, double* buffer) {
    const auto* driver = peach_driver_record(0);
    if (root < 0 || !driver[2] || (flags & 14)) {
        buffer[0] = buffer[1] = 0;
        return;
    }
    peach_paint::syncClassificationContext(0, false);
    VisibilityScan scan{peach_node_clock(3, 0), peach_paint_floor(), driver[1] + driver[2], driver, (static_cast<int>(flags) & 1) != 0};
#ifndef PEACH_GUEST
    if (const auto rotation = peach::shell::rotationViewport(root)) {
        width = rotation->width;
        height = rotation->height;
    }
#endif
    const Clip viewport{0, 0, width, height};
    if (scan.relevant(root)) scan.visit(root, 0, 0, 0, 0, &viewport);
    buffer[0] = scan.examined;
    buffer[1] = scan.skipped;
}

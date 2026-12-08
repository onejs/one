#ifndef PEACH_PAINT_WALK_INPUTS_H_
#define PEACH_PAINT_WALK_INPUTS_H_

#include <cstdint>
#include <memory>
#include <vector>

class SkCanvas;
class SkSurface;

#if defined(__ANDROID__)
class SkPicture;
const SkPicture* peach_scene_picture(int slot);
#endif

int peach_paint_walk(
    SkCanvas* canvas, SkSurface* surface, int slot, int self, double childX, double childY,
    int flags, double txOffX, double txOffY, int hasClip, double clipLeft, double clipTop,
    double clipRight, double clipBottom, double dpr, int surfaceWidth, int surfaceHeight,
    double layoutVersion, double floor, double paintEpoch, double fontGeneration, int hasDamage,
    double damageLeft, double damageTop, double damageRight, double damageBottom, int damageId,
    double frameMs, double swiftUIOpacity, double deviceScale, double fonts,
    const std::shared_ptr<const std::vector<int32_t>>& excludedSlots = {},
    bool isolated = false);

namespace peach_paint {

enum WalkInput : uint32_t {
    kInputPortal = 1, kInputPrewarm = 2, kInputRecording = 4,
    kInputCapture = 8, kInputFlatBake = 16, kInputLayerRaster = 32,
    kInputSuppressText = 64, kInputFlatAncestor = 128, kInputImageAudit = 256,
    kInputForceBoundary = 512, kInputPaintBoundaries = 1024, kInputGpu = 2048,
    kInputSuppressGlass = 4096, kInputNoBackdrop = 8192, kInputDamage = 16384,
    kInputAppMotion = 32768, kInputCensus = 65536, kInputMotionEnded = 131072,
    kInputCull = 262144, kInputFlattened = 524288, kInputBackdropMask = 1048576,
};

inline bool prewarmSearch(uint32_t input) {
    return (input & kInputPrewarm) && !(input & kInputRecording);
}

constexpr int kWalkImageHistoryPartial = 4;

inline bool imageHistoryPartial(int flags) {
    return flags & kWalkImageHistoryPartial;
}

}  // namespace peach_paint

#endif

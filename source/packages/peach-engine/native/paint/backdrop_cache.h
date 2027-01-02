#ifndef PEACH_PAINT_BACKDROP_CACHE_H_
#define PEACH_PAINT_BACKDROP_CACHE_H_

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include "src/core/SkCanvasPriv.h"
#include "src/core/SkDevice.h"
#include "src/core/SkSpecialImage.h"
#ifdef SK_GRAPHITE
#include "src/gpu/graphite/Device.h"
#include "src/gpu/graphite/Surface_Graphite.h"
#endif
#include "../scene_table.h"
#include "boundary_policy.h"
#include "damage.h"
#include "replay_observation.h"
#include "surface_snapshot.h"
#include <algorithm>
#include <cmath>
#include <vector>

#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
extern "C" bool peach_graphite_reuses_glass_captures(const skgpu::graphite::Recorder*);
#endif

namespace peach_backdrop {

// transparent rgba regrouping rounds source-over at a different boundary.
// cache the destination and its draws together, in device pixels, then replace
// them. every input below must still match before those pixels can replay.
bool dependencies(int slot, std::vector<double>& inputs);
// the paint prefix sampled by a glass crop, excluding the glass's own output.
// without `prove` it answers whether the crop is provable and leaves the
// prefix unread
bool withinDamage(const peach_damage::Damage& crop);
bool captureDependencies(int slot, const peach_damage::Damage& crop,
                         std::vector<double>& inputs, bool prove = true,
                         bool allowOwnMaterial = false, bool includeOwn = false,
                         bool useCompositedGlass = false, bool allowOutsideDamage = false);
// a draw that can change without a scene write invalidates its paint prefix.
void invalidate(int slot, bool native = false);
double currentOutputVersion();
double ownOutputVersion(int slot);
// local retained-paint or backing-store revision change for a slot's ancestors.
void bumpSubtreeDataGen(int slot);

inline bool persistentDevice(SkCanvas* canvas, SkDevice* device) {
    if (!device) return false;
    SkSurface* surface = canvas->getSurface();
    if (!surface) return false;
#ifdef SK_GRAPHITE
    // transient savelayers can pin atlas pages long after their paint finishes
    if (const auto* graphite = device->asGraphiteDevice()) {
        return surface->recorder() && graphite->target().proxy() ==
                static_cast<const skgpu::graphite::Surface*>(surface)->target().proxy();
    }
#endif
    SkPixmap top, base;
    if (device->peekPixels(&top) && surface->peekPixels(&base)) {
        return top.addr() == base.addr();
    }
    return false;
}

struct Key {
    SkCanvas* canvas = nullptr;
    sk_sp<SkDevice> device;
    const SkDevice* deviceId = nullptr;
    int root = -1;
    std::vector<double> inputs;
    SkMatrix matrix;
    SkMatrix deviceToGlobal;
    SkIRect clip;
    double x = 0;
    double y = 0;
    bool valid = false;

    static int rootSlot(int slot) {
        using namespace peach_scene;
        if (slot < 0 || !scene_integers || !scene_doubles) return -1;
        int parent;
        while ((parent = scene_integers[slot * kI32Stride + kParent]) >= 0) slot = parent;
        return slot;
    }

    static void readInto(Key& key, SkCanvas* canvas, int slot, double x, double y,
                         bool retainDevice = true, bool includeDependencies = true) {
        using namespace peach_scene;
        key.canvas = nullptr;
        key.device.reset();
        key.deviceId = nullptr;
        key.inputs.clear();
        key.valid = false;
        SkDevice* device = SkCanvasPriv::TopDevice(canvas);
        key.root = rootSlot(slot);
        if (!persistentDevice(canvas, device) || key.root < 0 || !device->isClipRect() ||
            device->isClipAntiAliased()) return;
        key.matrix = device->localToDevice();
        if (!key.matrix.isFinite() || key.matrix.hasPerspective()) return;
        key.canvas = canvas;
        if (retainDevice) key.device = sk_ref_sp(device);
        key.deviceId = device;
        if (includeDependencies && !dependencies(slot, key.inputs)) return;
        // node lanes hold both schemes' colors, so a theme flip changes no dependency
        key.inputs.push_back(peach_paint::policyContext.dark);
        key.inputs.push_back(peach_paint::policyContext.increaseContrast);
        key.deviceToGlobal = device->deviceToGlobal().asM33();
        key.clip = device->devClipBounds();
        key.x = x;
        key.y = y;
        key.valid = true;
    }

    static Key read(SkCanvas* canvas, int slot, double x, double y) {
        Key key;
        readInto(key, canvas, slot, x, y, true);
        return key;
    }

    void copyFrom(const Key& other, bool retainDevice = true) {
        canvas = other.canvas;
        device = retainDevice && other.deviceId
                ? sk_ref_sp(const_cast<SkDevice*>(other.deviceId))
                : nullptr;
        deviceId = other.deviceId;
        root = other.root;
        inputs.assign(other.inputs.begin(), other.inputs.end());
        matrix = other.matrix;
        deviceToGlobal = other.deviceToGlobal;
        clip = other.clip;
        x = other.x;
        y = other.y;
        valid = other.valid;
    }

    bool matches(const Key& current) const {
        return valid && current.valid && canvas == current.canvas && deviceId == current.deviceId &&
               root == current.root &&
               inputs == current.inputs &&
               matrix == current.matrix && deviceToGlobal == current.deviceToGlobal &&
               clip.contains(current.clip) && x == current.x && y == current.y;
    }

    // the same identity without keeping its device alive
    Key weak() const {
        Key key = *this;
        key.device.reset();
        return key;
    }

    SkIRect pixels(double left, double top, double right, double bottom) const {
        SkRect local = SkRect::MakeLTRB(static_cast<float>(x + left),
                                       static_cast<float>(y + top),
                                       static_cast<float>(x + right),
                                       static_cast<float>(y + bottom));
        SkIRect bounds = matrix.mapRect(local).makeOutset(1, 1).roundOut();
        if (!bounds.intersect(clip)) return SkIRect::MakeEmpty();
        return bounds;
    }
};

// capture after the ordinary draws on the actual device. a new scratch device
// can choose different coverage even at the same size and matrix.
inline sk_sp<SkImage> snapshot(SkCanvas* canvas, const SkIRect& pixels) {
    if (pixels.isEmpty()) return nullptr;
    sk_sp<SkSpecialImage> cropped =
            SkCanvasPriv::TopDevice(canvas)->snapSpecial(pixels, true);
    return cropped ? cropped->asImage() : nullptr;
}

// perf: a moving strip of glass allocated a different texture for each height.
// reuse scratch storage only when the top device still reads the root surface.
// the backing can be larger than the crop, so callers must clip to its pixels.
inline sk_sp<SkImage> rootSnapshot(SkSurface* surface, const SkIRect& pixels) {
#if defined(__EMSCRIPTEN__) && defined(SK_GRAPHITE)
    if (peach_graphite_reuses_glass_captures(surface->recorder())) {
        auto* canvas = surface->getCanvas();
        if (persistentDevice(canvas, SkCanvasPriv::TopDevice(canvas))) {
            if (auto image = snapshot(canvas, pixels)) return image;
        }
    }
#endif
    return peach_surface_snapshot::snapshot(surface, pixels);
}

inline double bytes(SkImage* image) {
    return std::max(static_cast<double>(image->textureSize()),
                    static_cast<double>(image->width()) * image->height() * 4);
}

inline void blit(SkCanvas* canvas, SkImage* image, const SkIRect& pixels) {
    SkDevice* device = SkCanvasPriv::TopDevice(canvas);
    SkPaint copy;
    copy.setBlendMode(SkBlendMode::kSrc);
    canvas->save();
    canvas->setMatrix(device->deviceToGlobal().asM33());
    peach_replay::observe(canvas, -1, "cache-blit", sk_ref_sp(image), SkRect::Make(pixels));
    const SkRect src = SkRect::MakeWH(pixels.width(), pixels.height());
    canvas->drawImageRect(image, src, SkRect::Make(pixels),
                          SkSamplingOptions(SkFilterMode::kNearest), &copy,
                          SkCanvas::kFast_SrcRectConstraint);
    canvas->restore();
}

}  // namespace peach_backdrop

#endif  // PEACH_PAINT_BACKDROP_CACHE_H_

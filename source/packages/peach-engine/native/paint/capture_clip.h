#ifndef PEACH_PAINT_CAPTURE_CLIP_H_
#define PEACH_PAINT_CAPTURE_CLIP_H_

#include <vector>
#include "include/core/SkCanvas.h"
#include "include/core/SkRect.h"
#if defined(SK_GRAPHITE)
#include "src/core/SkCanvasPriv.h"
#include "src/gpu/graphite/Device.h"
#endif

namespace peach_capture {
inline std::vector<double> clips;
inline const double* outputClip(int slot) {
    for (size_t i = 0; i < clips.size(); i += 5)
        if (static_cast<int>(clips[i]) == slot) return clips.data() + i + 1;
    return nullptr;
}

// limit output at submission, preserving the original geometry and shader key.
class MaterialClip {
#if defined(SK_GRAPHITE)
    skgpu::graphite::Device* device_ = nullptr;
    SkIRect previous_;
#else
    SkCanvas* canvas_ = nullptr;
#endif
public:
    MaterialClip(SkCanvas* canvas, const SkRect* clip) {
        if (clip) {
#if defined(SK_GRAPHITE)
            auto* device = SkCanvasPriv::TopDevice(canvas);
            auto* graphite = device->asGraphiteDevice();
            if (!graphite) return;
            SkMatrix toDevice;
            if (!device->deviceToGlobal().asM33().invert(&toDevice)) return;
            SkRect rect = *clip;
            toDevice.mapRect(&rect);
            SkIRect pixels;
            rect.roundOut(&pixels);
            device_ = graphite;
            previous_ = device_->outputScissor();
            device_->setOutputScissor(pixels);
#else
            canvas_ = canvas;
            canvas_->save();
            const auto matrix = canvas_->getLocalToDevice();
            canvas_->resetMatrix();
            canvas_->clipRect(*clip);
            canvas_->setMatrix(matrix);
#endif
        }
    }
    ~MaterialClip() {
#if defined(SK_GRAPHITE)
        if (device_) device_->setOutputScissor(previous_);
#else
        if (canvas_) canvas_->restore();
#endif
    }
};
}
#endif

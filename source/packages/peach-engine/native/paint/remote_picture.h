#pragma once
#include "include/core/SkPath.h"
#include "include/core/SkPicture.h"
#include "include/utils/SkNoDrawCanvas.h"
#include "src/core/SkCanvasPriv.h"
#include "src/core/SkVerticesPriv.h"
#include <cstdint>

namespace peach_text_transport {

// validate once on a receiver cache miss. the same budget follows each nested playback.
class RemotePicture final : public SkNoDrawCanvas, private SkPicture::AbortCallback {
public:
    static bool accepts(const SkPicture& picture) {
        RemotePicture canvas;
        picture.playback(&canvas, &canvas);
        return canvas.valid;
    }

private:
    RemotePicture() : SkNoDrawCanvas(1, 1) {}
    bool valid = true;
    int depth = 1;
    int operations = 1 << 18;
    size_t points = 2 << 20;
    int layers = 1024;

    bool abort() override {
        if (--operations < 0 || getSaveCount() > 128) valid = false;
        return !valid;
    }
    void charge(size_t count) {
        if (count > points) valid = false;
        else points -= count;
    }
    void onDrawPath(const SkPath& path, const SkPaint&) override { charge(path.countPoints()); }
    void onDrawShadowRec(const SkPath& path, const SkDrawShadowRec&) override {
        charge(path.countPoints());
    }
    void onClipPath(const SkPath& path, SkClipOp op, ClipEdgeStyle style) override {
        charge(path.countPoints());
        if (valid) SkNoDrawCanvas::onClipPath(path, op, style);
    }
    void onDrawPoints(PointMode, size_t count, const SkPoint[], const SkPaint&) override {
        charge(count);
    }
    void onDrawVerticesObject(const SkVertices* vertices, SkBlendMode, const SkPaint&) override {
        charge(vertices->priv().vertexCount());
    }
    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix, const SkPaint* paint) override {
        if (depth >= 32) {
            valid = false;
            return;
        }
        SkAutoCanvasMatrixPaint scoped(this, matrix, paint, picture->cullRect());
        ++depth;
        picture->playback(this, this);
        --depth;
    }
    SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec& rec) override {
        // recordings often use unbounded cull rects. the target clips layers at draw time.
        if (--layers < 0) valid = false;
        return SkNoDrawCanvas::getSaveLayerStrategy(rec);
    }
};

}  // namespace peach_text_transport

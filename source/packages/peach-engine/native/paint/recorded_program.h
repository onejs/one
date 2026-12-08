#ifndef PEACH_PAINT_RECORDED_PROGRAM_H_
#define PEACH_PAINT_RECORDED_PROGRAM_H_

#include "include/core/SkBBHFactory.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkDrawable.h"
#include "include/core/SkPicture.h"
#include "include/core/SkPictureRecorder.h"
#include "include/core/SkPixmap.h"
#include "include/core/SkSurface.h"
#include "include/core/SkSurfaceProps.h"
#include "include/utils/SkNWayCanvas.h"
#include <algorithm>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>

namespace peach_recorded {
struct RecordingCanvas { double dpr; bool live = false; };
inline std::unordered_map<SkCanvas*, RecordingCanvas> canvases;
class ProgramCanvas;
enum WalkDrawableKind : uint8_t {
    kWalkDrawableOther = 0,
    kWalkDrawableRetained = 1,
    kWalkDrawableLive = 2,
    kWalkDrawableClip = 3,
};
class WalkDrawable : public SkDrawable {
public:
    const char* getTypeName() const override { return "pw"; }
    virtual uint8_t walkKind() const { return kWalkDrawableOther; }
    // returns true when the drawable handled culling or direct playback on programCanvas
    virtual bool dispatchDirect(SkCanvas* target, ProgramCanvas& programCanvas) = 0;
};
// graphite drops canvas drawables. forward each immutable operation and run
// its insertion sites on the actual target, under its live matrix and clip.
class ProgramCanvas final : public SkNWayCanvas {
public:
    ProgramCanvas(int width, int height)
        : SkNWayCanvas(width, height), baseWidth(width), baseHeight(height) {}
    void attach(SkCanvas* canvas) {
        cullValid = false;
        this->save();
        this->clipRect(SkRect::Make(canvas->getDeviceClipBounds()));
        this->setMatrix(canvas->getLocalToDevice());
        this->addCanvas(canvas);
        previous = active;
        active = this;
    }
    void detach() {
        cullValid = false;
        active = previous;
        previous = nullptr;
        this->removeAll();
        this->restoreToCount(1);
    }
    bool matchesSize(int width, int height) const {
        return baseWidth == width && baseHeight == height;
    }
    bool localCullBounds(SkCanvas* target, bool scissored, double dpr,
                         SkRect& outMargin1, SkRect& outMarginDpr) {
        if (!cullValid || cullScissored != scissored || cullDpr != dpr) {
            cullValid = true;
            cullScissored = scissored;
            cullDpr = dpr;
            cullHasLocal = false;
            const SkMatrix matrix = target->getTotalMatrix();
            const SkIRect device = scissored
                    ? SkIRect::MakeSize(target->getBaseLayerSize())
                    : target->getDeviceClipBounds();
            const int dprMargin = std::max(1, static_cast<int>(std::ceil(dpr)));
            if (matrix.isScaleTranslate() && matrix.getScaleX() > 0 && matrix.getScaleY() > 0) {
                const float invSx = 1.0f / matrix.getScaleX();
                const float invSy = 1.0f / matrix.getScaleY();
                const float tx = matrix.getTranslateX();
                const float ty = matrix.getTranslateY();
                cullLocal1 = SkRect::MakeLTRB(
                        (device.left() - 1 - tx) * invSx, (device.top() - 1 - ty) * invSy,
                        (device.right() + 1 - tx) * invSx, (device.bottom() + 1 - ty) * invSy);
                cullLocalDpr = SkRect::MakeLTRB(
                        (device.left() - dprMargin - tx) * invSx,
                        (device.top() - dprMargin - ty) * invSy,
                        (device.right() + dprMargin - tx) * invSx,
                        (device.bottom() + dprMargin - ty) * invSy);
                cullHasLocal = true;
            } else if (SkMatrix inverse; !matrix.hasPerspective() && matrix.invert(&inverse)) {
                cullLocal1 = inverse.mapRect(SkRect::Make(device.makeOutset(1, 1)));
                cullLocalDpr = inverse.mapRect(SkRect::Make(device.makeOutset(dprMargin, dprMargin)));
                cullHasLocal = true;
            }
        }
        if (!cullHasLocal) return false;
        outMargin1 = cullLocal1;
        outMarginDpr = cullLocalDpr;
        return true;
    }
    void drawNested(SkDrawable* program) {
        const bool savedValid = cullValid;
        const bool savedScissored = cullScissored;
        const bool savedHasLocal = cullHasLocal;
        const double savedDpr = cullDpr;
        const SkRect savedLocal1 = cullLocal1;
        const SkRect savedLocalDpr = cullLocalDpr;
        program->draw(this);
        cullValid = savedValid;
        cullScissored = savedScissored;
        cullHasLocal = savedHasLocal;
        cullDpr = savedDpr;
        cullLocal1 = savedLocal1;
        cullLocalDpr = savedLocalDpr;
    }
    void drawNestedClipped(SkDrawable* program) {
        const bool savedValid = cullValid;
        const bool savedScissored = cullScissored;
        const bool savedHasLocal = cullHasLocal;
        const double savedDpr = cullDpr;
        const SkRect savedLocal1 = cullLocal1;
        const SkRect savedLocalDpr = cullLocalDpr;
        cullValid = false;
        program->draw(this);
        cullValid = savedValid;
        cullScissored = savedScissored;
        cullHasLocal = savedHasLocal;
        cullDpr = savedDpr;
        cullLocal1 = savedLocal1;
        cullLocalDpr = savedLocalDpr;
    }
    struct TranslateScope {
        ProgramCanvas& pc;
        bool active;
        bool savedValid;
        bool savedScissored;
        bool savedHasLocal;
        double savedDpr;
        SkRect savedLocal1;
        SkRect savedLocalDpr;
        TranslateScope(ProgramCanvas& canvas, double dx, double dy)
            : pc(canvas), active(dx != 0 || dy != 0),
              savedValid(canvas.cullValid), savedScissored(canvas.cullScissored),
              savedHasLocal(canvas.cullHasLocal), savedDpr(canvas.cullDpr),
              savedLocal1(canvas.cullLocal1), savedLocalDpr(canvas.cullLocalDpr) {
            if (!active) return;
            pc.save();
            pc.translate(static_cast<SkScalar>(dx), static_cast<SkScalar>(dy));
            if (savedValid && savedHasLocal) {
                pc.cullValid = true;
                pc.cullScissored = savedScissored;
                pc.cullHasLocal = true;
                pc.cullDpr = savedDpr;
                pc.cullLocal1 = savedLocal1.makeOffset(-static_cast<float>(dx), -static_cast<float>(dy));
                pc.cullLocalDpr = savedLocalDpr.makeOffset(-static_cast<float>(dx), -static_cast<float>(dy));
            }
        }
        ~TranslateScope() {
            if (!active) return;
            pc.restore();
            pc.cullValid = savedValid;
            pc.cullScissored = savedScissored;
            pc.cullHasLocal = savedHasLocal;
            pc.cullDpr = savedDpr;
            pc.cullLocal1 = savedLocal1;
            pc.cullLocalDpr = savedLocalDpr;
        }
    };
    SkISize getBaseLayerSize() const override { return fList[0]->getBaseLayerSize(); }
    GrRecordingContext* recordingContext() const override {
        return fList[0]->recordingContext();
    }
    skgpu::graphite::Recorder* recorder() const override {
        return fList[0]->recorder();
    }
    static SkCanvas* target(SkCanvas* canvas) {
        for (auto* at = active; at; at = at->previous)
            if (at == canvas) return target(at->fList[0]);
        return canvas;
    }
private:
    inline static ProgramCanvas* active = nullptr;
    ProgramCanvas* previous = nullptr;
    int baseWidth, baseHeight;
    bool cullValid = false;
    bool cullScissored = false;
    bool cullHasLocal = false;
    double cullDpr = 1;
    SkRect cullLocal1 = SkRect::MakeEmpty();
    SkRect cullLocalDpr = SkRect::MakeEmpty();
protected:
    void willSave() override { cullValid = false; SkNWayCanvas::willSave(); }
    SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec& rec) override {
        cullValid = false;
        return SkNWayCanvas::getSaveLayerStrategy(rec);
    }
    void willRestore() override { cullValid = false; SkNWayCanvas::willRestore(); }
    void didConcat44(const SkM44& m) override { cullValid = false; SkNWayCanvas::didConcat44(m); }
    void didSetM44(const SkM44& m) override { cullValid = false; SkNWayCanvas::didSetM44(m); }
    void didScale(SkScalar sx, SkScalar sy) override {
        cullValid = false;
        SkNWayCanvas::didScale(sx, sy);
    }
    void didTranslate(SkScalar dx, SkScalar dy) override {
        cullValid = false;
        SkNWayCanvas::didTranslate(dx, dy);
    }
    void onClipRect(const SkRect& r, SkClipOp op, ClipEdgeStyle style) override {
        cullValid = false;
        SkNWayCanvas::onClipRect(r, op, style);
    }
    void onClipRRect(const SkRRect& r, SkClipOp op, ClipEdgeStyle style) override {
        cullValid = false;
        SkNWayCanvas::onClipRRect(r, op, style);
    }
    void onClipPath(const SkPath& p, SkClipOp op, ClipEdgeStyle style) override {
        cullValid = false;
        SkNWayCanvas::onClipPath(p, op, style);
    }
    void onClipShader(sk_sp<SkShader> s, SkClipOp op) override {
        cullValid = false;
        SkNWayCanvas::onClipShader(std::move(s), op);
    }
    void onClipRegion(const SkRegion& r, SkClipOp op) override {
        cullValid = false;
        SkNWayCanvas::onClipRegion(r, op);
    }
    void onResetClip() override { cullValid = false; SkNWayCanvas::onResetClip(); }
    SkImageInfo onImageInfo() const override { return fList[0]->imageInfo(); }
    bool onGetProps(SkSurfaceProps* props, bool top) const override {
        if (props) *props = top ? fList[0]->getTopProps() : fList[0]->getBaseProps();
        return true;
    }
    sk_sp<SkSurface> onNewSurface(const SkImageInfo& info,
                                 const SkSurfaceProps& props) override {
        return fList[0]->makeSurface(info, &props);
    }
    bool onPeekPixels(SkPixmap* pixels) override {
        return fList[0]->peekPixels(pixels);
    }
    bool onAccessTopLayerPixels(SkPixmap* pixels) override {
        SkImageInfo info;
        size_t rowBytes;
        void* address = fList[0]->accessTopLayerPixels(&info, &rowBytes);
        if (!address) return false;
        pixels->reset(info, address, rowBytes);
        return true;
    }
    void onDrawPicture(const SkPicture* picture, const SkMatrix* matrix,
                       const SkPaint* paint) override {
        SkCanvas::onDrawPicture(picture, matrix, paint);
    }
    void onDrawDrawable(SkDrawable* drawable, const SkMatrix* matrix) override {
        if (!matrix) {
            const char* name = drawable->getTypeName();
            if (name && name[0] == 'p' && name[1] == 'w' && name[2] == '\0' &&
                static_cast<WalkDrawable*>(drawable)->dispatchDirect(fList[0], *this)) {
                return;
            }
        }
        drawable->draw(fList[0], matrix);
    }
};
// captures whether a retained compilation emitted only unpositioned WalkDrawables
// with no matrix, clip, layer, or static draw ops so replay can loop directly.
// defers SkPictureRecorder::beginRecording until the first non-direct op (or
// explicit materialize) so pure container programs never build an SkRecord/SkRTree.
class DirectListCanvas final : public SkNWayCanvas {
public:
    DirectListCanvas() : SkNWayCanvas(1 << 20, 1 << 20) {}
    ~DirectListCanvas() override { this->removeAll(); }
    void begin(const SkRect& recordBounds, SkBBHFactory* factory) {
        bounds = recordBounds;
        bbh = factory;
        // reset the backing no-draw device to recordBounds so negative coordinates
        // (e.g. rows scrolled above y=0) are never clipped or quick-rejected.
        this->resetCanvas(recordBounds.roundOut());
        materialized = true;
        this->save();
        materialized = false;
        directOnly = true;
        drawables.clear();
        pendingOps.clear();
    }
    void end() {
        this->removeAll();
        if (recorder.getRecordingCanvas()) (void)recorder.finishRecordingAsPicture();
        materialized = true;
        this->restoreToCount(1);
        drawables.clear();
        pendingOps.clear();
        bbh = nullptr;
    }
    void materialize() {
        if (materialized) return;
        materialized = true;
        SkCanvas* rec = recorder.beginRecording(bounds, bbh);
        this->addCanvas(rec);
        for (const PendingOp& op : pendingOps) {
            if (op.kind == kPendingSave) rec->save();
            else if (op.kind == kPendingRestore) rec->restore();
            else rec->drawDrawable(drawables[op.index].get());
        }
        pendingOps.clear();
    }
    sk_sp<SkDrawable> finishAsDrawable() { return recorder.finishRecordingAsDrawable(); }
    sk_sp<SkPicture> finishAsPicture() { return recorder.finishRecordingAsPicture(); }
    bool directOnly = true;
    bool materialized = false;
    std::vector<sk_sp<WalkDrawable>> drawables;
    SkISize getBaseLayerSize() const override {
        return fList.empty() ? SkISize::Make(2000000, 2000000) : fList[0]->getBaseLayerSize();
    }
private:
    enum PendingKind : uint8_t { kPendingSave, kPendingRestore, kPendingDrawable };
    struct PendingOp { PendingKind kind; uint32_t index; };
    SkPictureRecorder recorder;
    SkRect bounds = SkRect::MakeEmpty();
    SkBBHFactory* bbh = nullptr;
    std::vector<PendingOp> pendingOps;
    void markNonDirect() {
        if (directOnly) {
            directOnly = false;
            materialize();
            drawables.clear();
        }
    }
protected:
    void willSave() override {
        if (!materialized) {
            pendingOps.push_back({kPendingSave, 0});
            return;
        }
        SkNWayCanvas::willSave();
    }
    void willRestore() override {
        if (!materialized) {
            pendingOps.push_back({kPendingRestore, 0});
            return;
        }
        SkNWayCanvas::willRestore();
    }
    SaveLayerStrategy getSaveLayerStrategy(const SaveLayerRec& rec) override {
        markNonDirect();
        return SkNWayCanvas::getSaveLayerStrategy(rec);
    }
    bool onDoSaveBehind(const SkRect* subset) override {
        markNonDirect();
        return SkNWayCanvas::onDoSaveBehind(subset);
    }
    void didConcat44(const SkM44& m) override { markNonDirect(); SkNWayCanvas::didConcat44(m); }
    void didSetM44(const SkM44& m) override { markNonDirect(); SkNWayCanvas::didSetM44(m); }
    void didScale(SkScalar sx, SkScalar sy) override {
        markNonDirect();
        SkNWayCanvas::didScale(sx, sy);
    }
    void didTranslate(SkScalar dx, SkScalar dy) override {
        markNonDirect();
        SkNWayCanvas::didTranslate(dx, dy);
    }
    void onDrawDRRect(const SkRRect& o, const SkRRect& i, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawDRRect(o, i, p);
    }
    void onDrawGlyphRunList(const sktext::GlyphRunList& l, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawGlyphRunList(l, p);
    }
    void onDrawTextBlob(const SkTextBlob* b, SkScalar x, SkScalar y, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawTextBlob(b, x, y, p);
    }
    void onDrawSlug(const sktext::gpu::Slug* s, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawSlug(s, p);
    }
    void onDrawPatch(const SkPoint c[12], const SkColor col[4], const SkPoint t[4],
                     SkBlendMode m, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawPatch(c, col, t, m, p);
    }
    void onDrawPaint(const SkPaint& p) override { markNonDirect(); SkNWayCanvas::onDrawPaint(p); }
    void onDrawBehind(const SkPaint& p) override { markNonDirect(); SkNWayCanvas::onDrawBehind(p); }
    void onDrawPoints(PointMode m, size_t n, const SkPoint pts[], const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawPoints(m, n, pts, p);
    }
    void onDrawRect(const SkRect& r, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawRect(r, p);
    }
    void onDrawRegion(const SkRegion& r, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawRegion(r, p);
    }
    void onDrawOval(const SkRect& r, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawOval(r, p);
    }
    void onDrawArc(const SkRect& r, SkScalar sa, SkScalar sw, bool uc, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawArc(r, sa, sw, uc, p);
    }
    void onDrawRRect(const SkRRect& r, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawRRect(r, p);
    }
    void onDrawPath(const SkPath& path, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawPath(path, p);
    }
    void onDrawImage2(const SkImage* img, SkScalar x, SkScalar y, const SkSamplingOptions& s,
                      const SkPaint* p) override {
        markNonDirect();
        SkNWayCanvas::onDrawImage2(img, x, y, s, p);
    }
    void onDrawImageRect2(const SkImage* img, const SkRect& src, const SkRect& dst,
                          const SkSamplingOptions& s, const SkPaint* p,
                          SrcRectConstraint c) override {
        markNonDirect();
        SkNWayCanvas::onDrawImageRect2(img, src, dst, s, p, c);
    }
    void onDrawImageLattice2(const SkImage* img, const Lattice& l, const SkRect& dst,
                             SkFilterMode f, const SkPaint* p) override {
        markNonDirect();
        SkNWayCanvas::onDrawImageLattice2(img, l, dst, f, p);
    }
    void onDrawAtlas2(const SkImage* img, const SkRSXform xf[], const SkRect tex[],
                      const SkColor col[], int n, SkBlendMode m, const SkSamplingOptions& s,
                      const SkRect* cull, const SkPaint* p) override {
        markNonDirect();
        SkNWayCanvas::onDrawAtlas2(img, xf, tex, col, n, m, s, cull, p);
    }
    void onDrawMesh(const SkMesh& m, sk_sp<SkBlender> b, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawMesh(m, std::move(b), p);
    }
    void onDrawVerticesObject(const SkVertices* v, SkBlendMode m, const SkPaint& p) override {
        markNonDirect();
        SkNWayCanvas::onDrawVerticesObject(v, m, p);
    }
    void onDrawShadowRec(const SkPath& path, const SkDrawShadowRec& rec) override {
        markNonDirect();
        SkNWayCanvas::onDrawShadowRec(path, rec);
    }
    void onClipRect(const SkRect& r, SkClipOp op, ClipEdgeStyle s) override {
        markNonDirect();
        SkNWayCanvas::onClipRect(r, op, s);
    }
    void onClipRRect(const SkRRect& r, SkClipOp op, ClipEdgeStyle s) override {
        markNonDirect();
        SkNWayCanvas::onClipRRect(r, op, s);
    }
    void onClipPath(const SkPath& p, SkClipOp op, ClipEdgeStyle s) override {
        markNonDirect();
        SkNWayCanvas::onClipPath(p, op, s);
    }
    void onClipShader(sk_sp<SkShader> s, SkClipOp op) override {
        markNonDirect();
        SkNWayCanvas::onClipShader(std::move(s), op);
    }
    void onClipRegion(const SkRegion& r, SkClipOp op) override {
        markNonDirect();
        SkNWayCanvas::onClipRegion(r, op);
    }
    void onResetClip() override { markNonDirect(); SkNWayCanvas::onResetClip(); }
    void onDrawPicture(const SkPicture* pic, const SkMatrix* m, const SkPaint* p) override {
        markNonDirect();
        SkNWayCanvas::onDrawPicture(pic, m, p);
    }
    void onDrawDrawable(SkDrawable* d, const SkMatrix* m) override {
        if (directOnly && !m) {
            const char* name = d->getTypeName();
            if (name && name[0] == 'p' && name[1] == 'w' && name[2] == '\0') {
                const uint32_t idx = static_cast<uint32_t>(drawables.size());
                drawables.push_back(sk_ref_sp(static_cast<WalkDrawable*>(d)));
                if (!materialized) {
                    pendingOps.push_back({kPendingDrawable, idx});
                    return;
                }
                SkNWayCanvas::onDrawDrawable(d, m);
                return;
            }
        }
        markNonDirect();
        SkNWayCanvas::onDrawDrawable(d, m);
    }
    void onDrawAnnotation(const SkRect& r, const char k[], SkData* v) override {
        markNonDirect();
        SkNWayCanvas::onDrawAnnotation(r, k, v);
    }
    void onDrawEdgeAAQuad(const SkRect& r, const SkPoint c[4], QuadAAFlags f,
                          const SkColor4f& col, SkBlendMode m) override {
        markNonDirect();
        SkNWayCanvas::onDrawEdgeAAQuad(r, c, f, col, m);
    }
    void onDrawEdgeAAImageSet2(const ImageSetEntry e[], int n, const SkPoint c[],
                               const SkMatrix pvm[], const SkSamplingOptions& s,
                               const SkPaint* p, SrcRectConstraint con) override {
        markNonDirect();
        SkNWayCanvas::onDrawEdgeAAImageSet2(e, n, c, pvm, s, p, con);
    }
};
struct PooledDirectListCanvas {
    std::unique_ptr<DirectListCanvas> canvas;
    PooledDirectListCanvas(const SkRect& bounds, SkBBHFactory* bbh) {
        auto& freeList = pool();
        if (!freeList.empty()) {
            canvas = std::move(freeList.back());
            freeList.pop_back();
        } else {
            canvas = std::make_unique<DirectListCanvas>();
        }
        canvas->begin(bounds, bbh);
    }
    ~PooledDirectListCanvas() {
        canvas->end();
        auto& freeList = pool();
        if (freeList.size() < 8) freeList.push_back(std::move(canvas));
    }
    DirectListCanvas* operator->() const { return canvas.get(); }
    DirectListCanvas* get() const { return canvas.get(); }
    static std::vector<std::unique_ptr<DirectListCanvas>>& pool() {
        static std::vector<std::unique_ptr<DirectListCanvas>> instances;
        return instances;
    }
};
struct PooledProgramCanvas {
    std::unique_ptr<ProgramCanvas> canvas;
    explicit PooledProgramCanvas(SkCanvas* target) {
        const int w = target->imageInfo().width();
        const int h = target->imageInfo().height();
        auto& freeList = pool();
        for (size_t i = freeList.size(); i > 0; --i) {
            if (freeList[i - 1]->matchesSize(w, h)) {
                canvas = std::move(freeList[i - 1]);
                freeList.erase(freeList.begin() + static_cast<ptrdiff_t>(i - 1));
                break;
            }
        }
        if (!canvas) canvas = std::make_unique<ProgramCanvas>(w, h);
        canvas->attach(target);
    }
    ~PooledProgramCanvas() {
        canvas->detach();
        auto& freeList = pool();
        if (freeList.size() < 8) freeList.push_back(std::move(canvas));
    }
    static std::vector<std::unique_ptr<ProgramCanvas>>& pool() {
        static std::vector<std::unique_ptr<ProgramCanvas>> instances;
        return instances;
    }
};
inline void draw(SkCanvas* canvas, SkDrawable* program) {
    const auto recording = canvases.find(canvas);
    if (recording != canvases.end()) {
        recording->second.live = true;
        canvas->drawDrawable(program);
        return;
    }
    // a canvas is kilobytes: pool off-stack instances across nested walk programs
    PooledProgramCanvas forwarding(canvas);
    program->draw(forwarding.canvas.get());
}
inline void drawDirect(SkCanvas* canvas,
                       const std::vector<sk_sp<WalkDrawable>>& children) {
    const auto recording = canvases.find(canvas);
    if (recording != canvases.end()) {
        recording->second.live = true;
        for (const auto& child : children) canvas->drawDrawable(child.get());
        return;
    }
    PooledProgramCanvas forwarding(canvas);
    ProgramCanvas& pc = *forwarding.canvas;
    for (const auto& child : children) {
        if (!child->dispatchDirect(canvas, pc)) child->draw(canvas);
    }
}
inline void draw(SkCanvas* canvas, SkPicture* picture) {
    PooledProgramCanvas forwarding(canvas);
    picture->playback(forwarding.canvas.get());
}
}
#endif

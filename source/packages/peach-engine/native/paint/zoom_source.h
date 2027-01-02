#ifndef PEACH_PAINT_ZOOM_SOURCE_H_
#define PEACH_PAINT_ZOOM_SOURCE_H_
#include <algorithm>
#include <array>
#include <span>
#include <vector>
#include "../animation/transitions/types.h"
#include "../core/peach_core.h"

#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSamplingOptions.h"
#include "include/core/SkSurface.h"

extern "C" void peach_box_clip(SkCanvas*, double, double, double, double, double, double, double, double, double);
extern "C" int peach_paint_authored_parent(int slot);
namespace peach_zoom {
bool hasSources();
enum class ZoomOp { Release, Cancel, Pending, Backdrop, Over, Sweep, Capture, Draw };
bool paintDriveZoom(ZoomOp operation, int registry, uint32_t surface, double generation);
struct SourceClip { double x, y, width, height, tl, tr, br, bl, shape; };
using SourceQuad = std::array<double, 4>;
SkImage* sourceImage(int id);
int nextClipAncestor(int slot);
sk_sp<SkImage> snapshotSource(SkSurface* surface, double dpr, const SourceQuad& rect);
class SourceBacking {
 public:
  using Refresh = void (*)(bool card);
  using PresentedCard = bool (*)(peach_node host, bool fullScreen);
  explicit SourceBacking(int host) : host_(host) { requests_.push_back(this); }
  ~SourceBacking() { std::erase(requests_, this); }
  SourceBacking(const SourceBacking&) = delete;
  SourceBacking& operator=(const SourceBacking&) = delete;

  int root() const { return root_; }
  sk_sp<SkImage> snapshot(const SourceQuad& rect, bool card = false, bool allowRefresh = true) const;

  static bool hasRequests() { return !requests_.empty(); }
  static bool hasPreRemoval() {
    for (const auto* request : requests_)
      if (request->preRemoval_) return true;
    return false;
  }
  static void clearPreRemoval() {
    for (auto* request : requests_) request->preRemoval_.reset();
  }
  static void captureBeforeRemoval();
  static void setRefresh(Refresh refresh, PresentedCard presentedCard = nullptr) {
    refresh_ = refresh;
    presentedCard_ = presentedCard;
  }
  // a compositor holds the last displayed frame and copies kPresentedPanel images from it
  static bool hasPresentedFrame() { return presentedCard_; }
  static bool canUsePresentedCard(peach_node host, bool fullScreen) {
    return presentedCard_ && presentedCard_(host, fullScreen);
  }
  // inline: frame/surface_render.cpp calls it from builds that do not compile this paint unit
  static void retain(int root, SkSurface* surface, double dpr) {
    for (auto* request : requests_) {
      for (int node = request->host_; node >= 0; node = peach_paint_authored_parent(node)) {
        if (node != root) continue;
        request->surface_ = sk_ref_sp(surface);
        request->root_ = root;
        request->dpr_ = dpr;
        request->preRemoval_.reset();
        break;
      }
    }
  }

 private:
  inline static std::vector<SourceBacking*> requests_;
  inline static PresentedCard presentedCard_ = nullptr;
  inline static Refresh refresh_ = nullptr;
  int host_, root_ = -1;
  double dpr_ = 1;
  sk_sp<SkSurface> surface_;
  mutable sk_sp<SkImage> preRemoval_;
  mutable double preRemovalDpr_ = 1;
};

void sampleStackOverlay(int root, int wrapper, SkImage* source, double x, double y,
                        const peach_transition::State<double>& pose, std::span<const float, 4> color);
void clearStackOverlay(int root, int wrapper);
inline void clipSource(SkCanvas* canvas, const SourceClip& box) {
  peach_box_clip(canvas, box.x, box.y, box.width, box.height, box.tl, box.tr, box.br, box.bl, box.shape);
}
template<class Ancestors>
inline void drawSource(SkCanvas* canvas, SkImage* image, double opacity, double dpr,
                       const SourceQuad& rect, const SourceQuad& radii, const SourceQuad& target,
                       Ancestors ancestors, bool resetMatrix) {
  SkPaint paint; paint.setAlphaf(static_cast<float>(opacity)); paint.setAntiAlias(true);
  SkAutoCanvasRestore restore(canvas, true);
  if (resetMatrix) canvas->resetMatrix();
  ancestors();
  clipSource(canvas, {rect[0] * dpr, rect[1] * dpr, rect[2] * dpr, rect[3] * dpr,
      radii[0] * dpr, radii[1] * dpr, radii[2] * dpr, radii[3] * dpr, 1});
  const SkRect destination = SkRect::MakeXYWH(target[0] * dpr, target[1] * dpr,
                                             target[2] * dpr, target[3] * dpr);
  canvas->drawImageRect(image, SkRect::MakeWH(image->width(), image->height()), destination,
                        SkSamplingOptions(), &paint, SkCanvas::kStrict_SrcRectConstraint);
}
}
#endif

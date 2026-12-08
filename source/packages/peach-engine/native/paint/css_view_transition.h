#pragma once

#include "../animation/motion.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <string>
#include <vector>

namespace peach_paint {

struct ViewTransitionImage {
  SkRect bounds;
  sk_sp<SkImage> image;
};

struct ViewTransitionCapture {
  std::vector<std::string> order;
  std::map<std::string, ViewTransitionImage, std::less<>> images;
};

struct CssViewTransition {
  static constexpr double duration = 250;
  static constexpr double x1 = .25, y1 = .1, x2 = .25, y2 = 1;
  ViewTransitionCapture oldFrame, newFrame;
  std::vector<std::string> order;
  double startTime = NAN;

  bool visible(double time) const {
    return !std::isfinite(startTime) || running(time);
  }

  bool running(double time) const {
    return std::isfinite(startTime) && time < startTime + duration;
  }

  void start(ViewTransitionCapture next, double time) {
    for (const auto& name : next.order)
      if (!oldFrame.images.contains(name)) order.push_back(name);
    newFrame = std::move(next);
    startTime = time;
  }

  void paint(SkCanvas& canvas, double time) const {
    const double progress = std::isfinite(startTime)
        ? std::clamp((time - startTime) / duration, 0.0, 1.0) : 0.0;
    const float eased = static_cast<float>(peach_motion::sampleCubicBezierEasing(progress, x1, y1, x2, y2));
    for (const auto& name : order) {
      const auto old = oldFrame.images.find(name), next = newFrame.images.find(name);
      const bool hasOld = old != oldFrame.images.end(), hasNew = next != newFrame.images.end();
      SkRect bounds = hasNew ? next->second.bounds : old->second.bounds;
      if (hasOld && hasNew) {
        const auto& from = old->second.bounds;
        bounds = SkRect::MakeLTRB(
            std::lerp(from.left(), bounds.left(), eased), std::lerp(from.top(), bounds.top(), eased),
            std::lerp(from.right(), bounds.right(), eased), std::lerp(from.bottom(), bounds.bottom(), eased));
      }
      const float width = std::round(bounds.width());
      // the snapshot pseudo-elements use the group width and their own natural aspect ratio.
      const auto fitted = [&](const ViewTransitionImage& capture, bool snap) {
        const float height = std::round(bounds.width() * capture.bounds.height() / capture.bounds.width());
        return SkRect::MakeXYWH(snap ? std::round(bounds.x()) : bounds.x(),
            snap ? std::round(bounds.y()) : bounds.y(), width, height);
      };
      const SkRect oldBounds = hasOld ? fitted(old->second, true) : SkRect::MakeEmpty();
      const SkRect newBounds = hasNew ? fitted(next->second, false) : SkRect::MakeEmpty();
      if (hasOld && hasNew) {
        auto area = oldBounds;
        area.join(newBounds);
        canvas.saveLayer(&area, nullptr);
      }
      if (hasOld && eased < 1) {
        SkPaint paint;
        paint.setAlphaf(1 - eased);
        canvas.drawImageRect(old->second.image, oldBounds,
            SkSamplingOptions(SkFilterMode::kLinear), &paint);
      }
      if (hasNew && eased > 0) {
        SkPaint paint;
        paint.setAlphaf(eased);
        paint.setAntiAlias(true);
        if (hasOld) paint.setBlendMode(SkBlendMode::kPlus);
        canvas.drawImageRect(next->second.image, newBounds,
            SkSamplingOptions(SkFilterMode::kLinear), &paint);
      }
      if (hasOld && hasNew) canvas.restore();
    }
  }
};

}

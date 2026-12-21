#include "activity_indicator.h"
#include "../core/js_math.h"
#include "../core/scene_slots.h"
#include "../core/style/visual_style.h"
#include "paint_facts.h"
#include "retained_state.h"
#include "../scene_bounds.h"
#include "../scene_table.h"
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
extern "C" void peach_host_invalidate(int slot, int geometry);
#endif

#include "include/core/SkCanvas.h"
#include "include/core/SkPaint.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace peach_activity_indicator {

namespace {

constexpr int kPetalCount = 8;
constexpr int kPetalFrameCount = kPetalCount * 2;
constexpr int kInitialLeadPetal = 6;
constexpr double kMinPetalOpacity = 0.32;
// every spoke image, the stopped raster's included, draws its step alpha at 0.85
constexpr double kSpokeImageOpacity = 0.85;

// platform progress_indeterminate_material's trim interpolators
constexpr double kMaxProgressArc = 0.75;
constexpr double kRingRotation = 0.25;

double cubic(double value, double start, double c1, double c2, double end) {
  const double inverse = 1 - value;
  return inverse * inverse * inverse * start + 3 * inverse * inverse * value * c1 +
         3 * inverse * value * value * c2 + value * value * value * end;
}

double samplePathCubic(double x, double x0, double y0, double x1, double y1, double x2,
                       double y2, double x3, double y3) {
  if (x <= x0) return y0;
  if (x >= x3) return y3;
  double low = 0, high = 1;
  for (int iteration = 0; iteration < 14; iteration++) {
    const double t = (low + high) / 2;
    if (cubic(t, x0, x1, x2, x3) < x)
      low = t;
    else
      high = t;
  }
  return cubic((low + high) / 2, y0, y1, y2, y3);
}

struct Petal {
  double length, width, radius, innerRadius, wheelDim;
};

// ios 27 draws the same teeth in every frame, stopped or spinning: 2 by 4pt on
// the 14pt wheel (SwiftUI small and mini), 8/3 by 20/3pt on the 20pt medium, and
// 15 by 38 pixels at 3x on the 35pt wheel in the 37pt large image
Petal petal(double dim) {
  const double wheelDim = dim > 20 ? dim * (35.0 / 37.0) : dim;
  const double length = dim > 20 ? dim * (38.0 / 111.0) : dim < 20 ? dim * (2.0 / 7.0) : dim / 3;
  const double width = dim > 20 ? dim * (5.0 / 37.0) : dim < 20 ? dim / 7 : dim * (2.0 / 15.0);
  return {length, width, width / 2, wheelDim / 2 - length, wheelDim};
}

double petalOpacity(int frame, int index) {
  const int leadFrame = (index - kInitialLeadPetal) * 2;
  const int age = (((frame - leadFrame) % kPetalFrameCount) + kPetalFrameCount) % kPetalFrameCount;
  const double denominator = kPetalFrameCount / 2;
  return peach_js::max(kMinPetalOpacity, 1 - ((1 - kMinPetalOpacity) * age) / denominator);
}

std::pair<double, double> androidTrim(double progress, double circumference) {
  // the vector drawable uses two path interpolators sampled at sixty steps
  static const auto samples = [] {
    std::array<std::pair<double, double>, 61> values{};
    for (size_t index = 0; index < values.size(); ++index) {
      const double p = double(index) / (values.size() - 1);
      const double start = kMaxProgressArc * samplePathCubic(p, 0.5, 0, 0.7, 0, 0.6, 1, 1, 1);
      const double end = kMaxProgressArc * samplePathCubic(p, 0, 0, 0.2, 0, 0.1, 1, 0.5, 1);
      values[index] = {end - start, -(start + p * kRingRotation)};
    }
    return values;
  }();
  const double clampedProgress = std::isfinite(progress) ? std::clamp(progress, 0.0, 1.0) : 0.0;
  const double position = clampedProgress * (samples.size() - 1);
  const size_t lower = std::min(size_t(position), samples.size() - 2);
  const auto [aLength, aOffset] = samples[lower];
  const auto [bLength, bOffset] = samples[lower + 1];
  const double t = position - lower;
  return {
      std::lerp(std::max(0.001, aLength * circumference),
                std::max(0.001, bLength * circumference), t),
      std::lerp(aOffset, bOffset, t) * circumference,
  };
}

constexpr double kRevolution = 800;
constexpr double kPetalInterval = kRevolution / kPetalFrameCount;
constexpr double kMaterialTrim = 1333;
constexpr double kMaterialRotation = 4444;

struct Paint {
  peach_node handle;
  double dim = 0;
  uint32_t light = 0, dark = 0;
  bool android = false, animating = false, hides = false, centers = false;
  double start = NAN, rate = 1, origin = 0;
  int heldFrame = 0, presentedFrame = -1;
};

std::map<int, Paint> paints;
std::set<int> animated;

int sampleFrame(const Paint& paint, double now) {
  if (!std::isfinite(paint.start) || !std::isfinite(now)) return paint.heldFrame;
  const double elapsed = now * paint.rate + paint.origin - paint.start;
  if (!std::isfinite(elapsed)) return paint.heldFrame;
  const int frames = int(std::fmod(elapsed, kRevolution) / kPetalInterval);
  return (paint.heldFrame + frames + kPetalFrameCount) % kPetalFrameCount;
}

bool visibleUnder(int slot, int root) {
  using namespace peach_scene;
  auto& table = peach_core_scene::sceneSlots();
  bool reached = root < 0;
  for (int at = slot, steps = 0; at >= 0 && steps < 512; at = table.integers(at)[kParent], ++steps) {
    if ((peach_paint::nodeFacts(at).flags & (peach_paint::kNodeHidden | peach_paint::kNodeDetached)) ||
        peach_style_store::visualDisplay(at) == 1 || table.doubles(at)[kOpacity] <= 0)
      return false;
    if (at == root) { reached = true; break; }
  }
  if (!reached) return false;
  const double* d = table.doubles(slot);
  if (!(d[kWidth] > 0 && d[kHeight] > 0)) return false;
  return !peach_scene::visualDamage(slot, 0, 0, d[kWidth], d[kHeight]).none;
}

}  // namespace

void setPaint(int slot, const peach_paint::PaintValue& style) {
  if (slot < 0) return;
  const auto handle = peach_core_scene::sceneSlots().handle(slot);
  const double dim = style.get("size").numericValue();
  const double light = style.get("light").numericValue(), dark = style.get("dark").numericValue();
  constexpr auto maxColor = std::numeric_limits<uint32_t>::max();
  if (!handle || style.kind != peach_paint::kObject ||
      !(dim > 0 && dim <= std::numeric_limits<float>::max()) ||
      !(light >= 0 && light <= maxColor && dark >= 0 && dark <= maxColor)) {
    retirePaint(slot);
    return;
  }
  auto& paint = paints.try_emplace(slot, Paint{handle}).first->second;
  const bool android = style.get("android").truthy();
  if (paint.handle != handle || paint.android != android) paint = Paint{handle};
  paint.android = android;
  paint.dim = dim;
  paint.light = uint32_t(light);
  paint.dark = uint32_t(dark);
  paint.hides = style.get("hides").truthy();
  paint.centers = style.get("centers").truthy();
  const bool animating = style.get("animating").truthy();
  const double rawRate = style.get("rate").defined() ? style.get("rate").numericValue() : 1;
  const double rawOrigin = style.get("origin").defined() ? style.get("origin").numericValue() : 0;
  const double rate = std::isfinite(rawRate) ? rawRate : 1;
  const double origin = std::isfinite(rawOrigin) ? rawOrigin : 0;
  const bool animatingChanged = paint.animating != animating || paint.rate != rate || paint.origin != origin;
  paint.rate = rate;
  paint.origin = origin;
  if (paint.animating && !animating)
    paint.heldFrame = paint.presentedFrame >= 0 ? paint.presentedFrame : paint.heldFrame;
  if (animatingChanged) {
    paint.start = animating && !android ? style.get("start").numericValue() : NAN;
    if (android) paint.heldFrame = 0;
  }
  paint.animating = animating;
  if (animating && rate != 0) animated.insert(slot);
  else animated.erase(slot);
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
  if (animatingChanged) peach_host_invalidate(slot, 0);
#endif
}

void retirePaint(int slot) {
  const bool wasAnimating = !animated.empty() && animated.erase(slot) > 0;
  if (!paints.empty()) paints.erase(slot);
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
  if (wasAnimating) peach_host_invalidate(slot, 0);
#endif
}
bool hasAnyPaint() { return !animated.empty() || !paints.empty(); }

bool hasPaint(int slot) {
  if (paints.empty()) return false;
  const auto found = paints.find(slot);
  if (found == paints.end()) return false;
  const auto& paint = found->second;
  return paint.animating || (!paint.hides && !paint.android);
}

bool activePaintIn(int root) {
  if (root < 0) return false;
  auto& slots = peach_core_scene::sceneSlots();
  return std::any_of(animated.begin(), animated.end(), [&](int slot) {
    const auto found = paints.find(slot);
    return found != paints.end() && slots.handle(slot) == found->second.handle && visibleUnder(slot, root);
  });
}

bool hasAnimatedIn(int root) {
  if (root < 0 || animated.empty()) return false;
  using namespace peach_scene;
  auto& table = peach_core_scene::sceneSlots();
  return std::any_of(animated.begin(), animated.end(), [&](int slot) {
    const auto found = paints.find(slot);
    if (found == paints.end() || table.handle(slot) != found->second.handle) return false;
    for (int at = slot, steps = 0; at >= 0 && steps < 512; at = table.integers(at)[kParent], ++steps) {
      if (at == root) return true;
    }
    return false;
  });
}

bool isAnimated(int slot) {
  if (slot < 0 || !animated.count(slot)) return false;
  const auto found = paints.find(slot);
  if (found == paints.end() || peach_core_scene::sceneSlots().handle(slot) != found->second.handle)
    return false;
  return visibleUnder(slot, -1);
}

void collectAnimatedUnder(int root, std::vector<int>& out) {
  out.clear();
  if (root < 0 || animated.empty()) return;
  auto& slots = peach_core_scene::sceneSlots();
  for (const int slot : animated) {
    const auto found = paints.find(slot);
    if (found == paints.end() || slots.handle(slot) != found->second.handle) continue;
    if (visibleUnder(slot, root)) out.push_back(slot);
  }
}

void advancePaint(double now, const std::function<void(int)>& repaint) {
  const std::vector<int> snapshot(animated.begin(), animated.end());
  for (const int slot : snapshot) {
    if (!animated.count(slot)) continue;
    const auto found = paints.find(slot);
    if (found == paints.end()) {
      retirePaint(slot);
      continue;
    }
    const auto& paint = found->second;
    if (peach_core_scene::sceneSlots().handle(slot) != paint.handle) {
      retirePaint(slot);
      continue;
    }
    if ((paint.android || paint.presentedFrame != sampleFrame(paint, now)) &&
        visibleUnder(slot, -1)) {
      peach_paint::retainedChanged(slot);
      repaint(slot);
    }
  }
}

void drawPaint(int slot, SkCanvas* canvas, double x, double y, double width, double height,
               double now, bool dark) {
  if (!canvas) return;
  const auto found = paints.find(slot);
  if (found == paints.end()) return;
  auto& paint = found->second;
  const double safeNow = std::isfinite(now) ? now : 0.0;
  if (paint.android && !std::isfinite(paint.start)) paint.start = safeNow;
  // a React Native host's UIActivityIndicatorView centers its wheel on whole points
  if (paint.centers) {
    x += std::floor((width - paint.dim) / 2);
    y += std::floor((height - paint.dim) / 2);
  }
  const float size = float(paint.dim);
  const uint32_t argb = dark ? paint.dark : paint.light;
  SkPaint ink;
  ink.setColor(argb);
  ink.setAntiAlias(true);
  const float centerX = float(x) + size / 2;
  const float centerY = float(y) + size / 2;
  if (paint.android) {
    const float radius = size * 0.375f;
    if (!(radius > 0)) return;
    const double elapsed = std::max(0.0, safeNow - paint.start);
    const double trim = std::fmod(elapsed, kMaterialTrim) / kMaterialTrim;
    const double turn = std::fmod(elapsed, kMaterialRotation) / kMaterialRotation;
    const auto [length, offset] = androidTrim(trim, 2 * M_PI * radius);
    const float start = float(-90 + 720 * turn - offset * 180 / (M_PI * radius));
    const float sweep = float(length * 180 / (M_PI * radius));
    ink.setStyle(SkPaint::kStroke_Style);
    ink.setStrokeWidth(size / 12);
    ink.setStrokeCap(SkPaint::kSquare_Cap);
    canvas->drawArc(SkRect::MakeLTRB(centerX - radius, centerY - radius, centerX + radius,
                                     centerY + radius), start, sweep, false, ink);
    return;
  }

  const auto geometry = petal(size);
  const int current = sampleFrame(paint, safeNow);
  paint.presentedFrame = current;
  const float wheelX = float(x + geometry.wheelDim / 2);
  const float wheelY = float(y + geometry.wheelDim / 2);
  const auto tooth = SkRect::MakeXYWH(wheelX - float(geometry.width / 2),
      wheelY - float(geometry.innerRadius + geometry.length), float(geometry.width),
      float(geometry.length));
  for (int index = 0; index < kPetalCount; ++index) {
    const double alpha = kSpokeImageOpacity * petalOpacity(current, index);
    ink.setAlphaf(float(alpha * (argb >> 24) / 255.0));
    canvas->save();
    canvas->rotate(float(index * 360.0 / kPetalCount), wheelX, wheelY);
    canvas->drawRoundRect(tooth, float(geometry.radius), float(geometry.radius), ink);
    canvas->restore();
  }
}

}  // namespace peach_activity_indicator

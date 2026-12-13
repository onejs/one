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
#include <chrono>
#include <cmath>
#include <ctime>
#include <limits>
#include <map>
#include <set>
#include <unordered_map>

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
// 5 by 12pt on the 35pt wheel the 37pt large image draws at its origin
Petal petal(double dim) {
  const double wheelDim = dim > 20 ? dim * (35.0 / 37.0) : dim;
  const double length = dim > 20 ? dim * (12.0 / 37.0) : dim < 20 ? dim * (2.0 / 7.0) : dim / 3;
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
  const double position = std::clamp(progress, 0.0, 1.0) * (samples.size() - 1);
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
  double start = NAN;
  int heldFrame = 0, presentedFrame = -1;
};

std::map<int, Paint> paints;
std::set<int> animated;

int sampleFrame(const Paint& paint, double now) {
  if (!std::isfinite(paint.start)) return paint.heldFrame;
  const double elapsed = std::max(0.0, now - paint.start);
  return (paint.heldFrame + int(std::fmod(elapsed, kRevolution) / kPetalInterval)) % kPetalFrameCount;
}

bool visibleUnder(int slot, int root) {
  using namespace peach_scene;
  auto& table = peach_core_scene::sceneSlots();
  bool reached = root < 0;
  for (int at = slot; at >= 0; at = table.integers(at)[kParent]) {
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
  const bool animatingChanged = paint.animating != animating;
  if (paint.animating && !animating)
    paint.heldFrame = paint.presentedFrame >= 0 ? paint.presentedFrame : paint.heldFrame;
  if (animatingChanged) {
    paint.start = NAN;
    if (android) paint.heldFrame = 0;
  }
  paint.animating = animating;
  if (animating) animated.insert(slot);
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
    return slots.handle(slot) == paints.at(slot).handle && visibleUnder(slot, root);
  });
}

bool hasAnimatedIn(int root) {
  if (root < 0 || animated.empty()) return false;
  using namespace peach_scene;
  auto& table = peach_core_scene::sceneSlots();
  return std::any_of(animated.begin(), animated.end(), [&](int slot) {
    if (table.handle(slot) != paints.at(slot).handle) return false;
    for (int at = slot; at >= 0; at = table.integers(at)[kParent]) {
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
  for (auto it = animated.begin(); it != animated.end();) {
    const int slot = *it++;
    const auto& paint = paints.at(slot);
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
  auto& paint = paints.at(slot);
  if (paint.animating && !std::isfinite(paint.start)) paint.start = now;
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
    const double elapsed = std::max(0.0, now - paint.start);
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
  const int current = sampleFrame(paint, now);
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

namespace peach_clock_hand {
namespace {
struct HandEntry {
  peach_node handle = 0;
  uint8_t kind = 0;
};
std::unordered_map<int, HandEntry> hands;

bool handVisibleUnder(int slot, int root) {
  using namespace peach_scene;
  auto& table = peach_core_scene::sceneSlots();
  bool reachedRoot = root < 0;
  for (int at = slot; at >= 0; at = table.integers(at)[kParent]) {
    const auto& facts = peach_paint::nodeFacts(at);
    if (facts.flags & (peach_paint::kNodeHidden | peach_paint::kNodeDetached)) return false;
    if (table.doubles(at)[kOpacity] <= 0) return false;
    if (at == root) {
      reachedRoot = true;
      break;
    }
  }
  return reachedRoot;
}
}  // namespace

void setHand(int slot, uint8_t kind) {
  if (slot < 0 || kind < 1 || kind > 3) return;
  const peach_node handle = peach_core_scene::sceneSlots().handle(slot);
  if (!handle) return;
  auto& entry = hands[slot];
  const bool changed = entry.handle != handle || entry.kind != kind;
  entry = {handle, kind};
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
  if (changed) peach_host_invalidate(slot, 0);
#endif
}

void retireHand(int slot) {
  if (hands.empty()) return;
  const bool erased = hands.erase(slot) > 0;
#if !defined(PEACH_GUEST) && !defined(PEACH_STANDALONE_CORE)
  if (erased) peach_host_invalidate(slot, 0);
#endif
}

bool hasHand(int slot) { return !hands.empty() && hands.count(slot) > 0; }

bool activeIn(int root) {
  if (root < 0 || hands.empty()) return false;
  auto& slots = peach_core_scene::sceneSlots();
  for (const auto& [slot, entry] : hands) {
    if (slots.handle(slot) == entry.handle && handVisibleUnder(slot, root)) return true;
  }
  return false;
}

void collectUnder(int root, std::vector<std::pair<int, uint8_t>>& out) {
  out.clear();
  if (root < 0 || hands.empty()) return;
  auto& slots = peach_core_scene::sceneSlots();
  for (const auto& [slot, entry] : hands) {
    if (slots.handle(slot) == entry.handle && handVisibleUnder(slot, root))
      out.emplace_back(slot, entry.kind);
  }
}

double angleDegrees(uint8_t kind) {
  const auto wall = std::chrono::duration<double, std::milli>(
      std::chrono::system_clock::now().time_since_epoch()).count();
  const std::time_t seconds = std::time_t(wall / 1000.0);
  std::tm local{};
  localtime_r(&seconds, &local);
  const double localMs = wall + double(local.tm_gmtoff) * 1000.0;
  const double day = std::fmod(std::fmod(localMs, 86400000.0) + 86400000.0, 86400000.0) / 1000.0;
  const double h = std::floor(day / 3600.0), m = std::floor(std::fmod(day, 3600.0) / 60.0);
  const double sec = std::fmod(day, 60.0);
  if (kind == 1) return (std::fmod(h, 12.0) + (m + 3.0 + (sec - 30.0) / 60.0) / 60.0) * 30.0;
  if (kind == 2) return (m + (sec - 30.0) / 60.0) * 6.0;
  return sec * 6.0;
}
}  // namespace peach_clock_hand

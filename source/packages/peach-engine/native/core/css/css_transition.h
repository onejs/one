#pragma once

#include "css_motion_clock.h"
#include "css_motion_events.h"
#include "css_transform_motion.h"

#include <unordered_map>

namespace peach_core_impl {

class CssHost;

peach_style_entry cssAnimatedValue(const peach::css::ComputedStyle&, uint32_t field);
peach::css::Records cssModelRecords(const peach::css::ComputedStyle&, peach::css::StyleGroup, uint32_t field);
std::vector<peach::css::ShadowValue> cssShadowValues(const peach::css::ComputedStyle&);
std::vector<peach::css::ShadowValue> interpolateCssShadows(std::span<const peach::css::ShadowValue> from,
    std::span<const peach::css::ShadowValue> target, double progress);

// how far a transition set to start at `anchor` has come, by its easing
double cssTransitionProgress(const peach::css::StyleTiming&, double anchor, double time);
// what is left of a transition turned back after `progress`, itself shortened by `factor`
double cssReversingFactor(double progress, double factor);

class CssTransitions {
public:
  peach::css::Records update(CssHost&, int slot, double time, const peach::css::ComputedStyle* before,
                             const peach::css::ComputedStyle& after, bool& transformChanged,
                             const peach::css::ComputedStyle* starting,
                             bool ancestorHidden, bool ancestorWasHidden, bool vectorShape,
                             uint8_t animated, uint8_t& filtered, peach::css::Records& filterRecords);
  void retire(int slot) {
    if (!slots_.empty()) slots_.erase(slot);
    if (!transforms_.empty()) transforms_.erase(slot);
    if (!filters_.empty()) filters_.erase(slot);
    if (!shadows_.empty()) shadows_.erase(slot);
  }
  bool cancel(CssHost&, int slot, bool& layout, bool& transform);
  void stopPresentation(CssHost&, int slot);
  void motions(int slot, std::vector<CssMotion>&) const;
  void times(int slot, double time, std::vector<double>&) const;
  bool moves(int slot, uint32_t field) const;
  void overlaySampled(int slot, double time, peach::css::Records&) const;
  bool active() const { return !slots_.empty() || !transforms_.empty() || !filters_.empty() || !shadows_.empty(); }
  bool advance(CssHost&, double time, std::vector<int>& transformSlots);
  std::optional<TransformRecords> transforms(int slot, size_t group) const;

private:
  struct Window {
    peach::css::StyleTiming timing;
    double anchor, factor;
    CssMotionClock clock;
    Window(const peach::css::StyleTiming& timing, double time)
        : timing(timing), anchor(time + timing.delay), factor(1), clock(time) {}
    // what each frame asks first
    bool runs(double frame) {
      anchor += clock.late(frame);
      return active(frame);
    }
    double progress(double time) const;
    bool active(double time) const { return time < anchor + timing.duration; }
    void shorten(double time, const Window& previous);
  };
  struct Tween {
    peach_style_entry from, target, reverseStart;
    peach::css::Records settled;
    Window window;
    bool discrete;

    peach_style_entry sample(double time) const;
  };
  struct TransformTween {
    TransformInterpolation interpolation;
    std::shared_ptr<const peach::css::Records> target, reverseStart;
    Window window;
    peach::css::Records sampled;
    bool pending = false;
    uint16_t presented = 0;
    // the box a presented percentage was resolved against
    std::optional<std::array<double, 2>> presentedBox;

    void sample(double time, double width, double height);
    void present(CssHost&, int slot, double width, double height);
    void stop(CssHost&, int slot);
  };
  struct FilterTween {
    std::string from, target, reverseStart;
    Window window;
    bool discrete;

    void append(uint32_t field, double time, peach::css::Records&) const;
  };
  struct ShadowTween {
    std::vector<peach::css::ShadowValue> from, target, reverseStart;
    Window window;

    std::vector<peach::css::ShadowValue> sample(double time) const;
  };
  using FilterTweens = std::array<std::optional<FilterTween>, 2>;
  using TransformTweens = std::array<std::optional<TransformTween>, kTransformProperties.size()>;

  uint8_t updateFilters(int slot, double time, const peach::css::ComputedStyle& before,
                        const peach::css::ComputedStyle& after, bool hidden, bool starting,
                        uint8_t animated, peach::css::Records& records);
  void updateShadows(int slot, double time, const peach::css::ComputedStyle& before,
                     const peach::css::ComputedStyle& after, bool hidden, peach::css::Records&);
  bool updateTransforms(CssHost&, int slot, double time, const peach::css::ComputedStyle* before,
                        const peach::css::ComputedStyle& after, bool hidden, bool vectorShape);
  std::unordered_map<int, std::vector<Tween>> slots_;
  std::unordered_map<int, TransformTweens> transforms_;
  std::unordered_map<int, FilterTweens> filters_;
  std::unordered_map<int, ShadowTween> shadows_;
};

}  // namespace peach_core_impl

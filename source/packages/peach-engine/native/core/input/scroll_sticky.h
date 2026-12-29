#ifndef PEACH_CORE_INPUT_SCROLL_STICKY_H_
#define PEACH_CORE_INPUT_SCROLL_STICKY_H_
#include "edge_effect.h"
#include <array>
#include <cstdint>
#include <memory>
#include <limits>
#include <optional>
#include <span>
#include <vector>
namespace peach::scroll {
inline constexpr double kRefreshHiddenHeight = 5;
struct ControllerFrame { double x = 0, y = 0, width = 0, height = 0; };
struct ControllerAnchor { uint64_t identity = 0; ControllerFrame frame; };

struct CollapseBand;
struct SceneController {
  virtual ~SceneController() = default;
  virtual void retire() = 0;
  virtual CollapseBand indicatorTitleBand() const = 0;
  virtual std::span<const double> publishedConfig(std::span<const double> config,
                                                  std::vector<double>& scratch) const = 0;
};

struct ChromeState {
  std::unique_ptr<ControllerAnchor> visible_anchor;
  std::unique_ptr<edge_effect::State> edge;
  std::optional<double> refresh_started;
  std::optional<double> refresh_reveal_pull;
  std::optional<double> refresh_dismiss_begin;
  bool hidden_started = false;
  double hidden_input = 0, hidden = 0;
  double indicatorRevision = std::numeric_limits<double>::quiet_NaN();
  std::array<double, 4> indicatorFrame{};
  void syncRefresh(bool holding, bool revealing, double overscroll, double now) {
    if (holding) {
      if (!refresh_started || refresh_dismiss_begin) refresh_started = now;
      refresh_dismiss_begin.reset();
      refresh_reveal_pull.reset();
    } else if (refresh_started && !refresh_dismiss_begin) {
      refresh_dismiss_begin = now;
    } else if (!revealing) {
      refresh_reveal_pull.reset();
    } else if (!refresh_started && !refresh_reveal_pull) {
      refresh_reveal_pull = overscroll;
    }
  }
  double advanceHidden(double previous, double scroll, double y, double height);
};
double sticky_translation(bool inverted, double scroll, double y, double height,
                          double viewport, bool has_next, double next_y, double hidden);
}
#endif

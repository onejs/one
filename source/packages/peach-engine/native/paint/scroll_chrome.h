#pragma once

#include <functional>

namespace peach_damage { struct Damage; }

namespace peach::scroll {

void set_chrome_device(int personality, double width, double height, double scale,
                       const double* cornerRadii);
struct ChromePaint {
  bool track, indicatorChanged, fadingChanged;
};
struct IndicatorPaint {
  bool track = false;
  int horizontal = 0, white = 0, rtl = 0;
  double pos = 0, length = 0, alpha = 0;
  double thickness = 0, margin = 0, radius = 0;
};
bool indicatorPaint(int slot, IndicatorPaint& out);
bool indicatorPromoted(int slot);
void setIndicatorPromoted(int slot, bool promoted);
void setIndicatorPhase(int slot, bool tracking, bool animating);
ChromePaint prepare_chrome(int slot, double now);
using ChromeDamage = std::function<void(int, const peach_damage::Damage&)>;
using ChromeIndicator = std::function<bool(int)>;
void advanceIndicators(double now, const ChromeDamage& damage,
                       const ChromeIndicator& indicator = nullptr);
void advanceChrome(double now, double frameMs, const ChromeDamage& damage,
                   const ChromeIndicator& indicator = nullptr);
bool prepare_chrome_at_rest(int slot, double now);
bool chrome_pending(bool (*eligible)(int) = nullptr);
bool chrome_pending_in_root(int root);
bool chrome_pending_at(int slot);
void retire_chrome(int slot);
bool has_any_chrome();

}  // namespace peach::scroll

#include "scroll_personality_rest.h"

#include <cmath>

#include "../../text/metric_policy.h"

namespace peach::scroll {
namespace {

// Math.min and Math.max: NaN propagates and -0 orders below +0
double jmin(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? a : b;
  return a < b ? a : b;
}
double jmax(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  if (a == b) return std::signbit(a) ? b : a;
  return a > b ? a : b;
}

// a titled UIRefreshControl uses the caption1 font captured at creation,
// sized to fit and ceiled to the screen scale
double ios_refresh_title_height(double font_size, double scale) {
  return peach_text::ceilPhysicalPixels(peach_text::iosSystemLineHeight(font_size) * scale) / scale;
}

constexpr double kAndroidRefreshThreshold = 60;
constexpr double kAndroidRefreshHold = 85;

}  // namespace

double refresh_hold_offset(const ScrollPersonality& scroll, bool has_title, double title_font_size, double scale) {
  if (scroll.android()) return kAndroidRefreshHold;
  // UIKit's content view holds 60pt untitled and the title height plus 67pt titled
  return has_title ? ios_refresh_title_height(title_font_size, scale) + 67 : 60;
}

double refresh_maximum_snapping_height(double viewport_height, bool has_title, double title_font_size, double scale) {
  const double title_height = has_title ? ios_refresh_title_height(title_font_size, scale) : 0;
  return ((title_height + 100) * 1.125 * jmax(372, viewport_height)) / 568;
}

double refresh_trigger_threshold(const ScrollPersonality& scroll, double viewport_height, bool has_title,
                                 double title_font_size, double scale) {
  if (scroll.android() || !std::isfinite(viewport_height) || viewport_height <= 0) return kAndroidRefreshThreshold;
  return jmin(std::floor(viewport_height / 2),
              refresh_maximum_snapping_height(viewport_height, has_title, title_font_size, scale));
}

double overscaled_zoom(const ScrollPersonality& scroll, double raw_scale, double min_scale, double max_scale) {
  if (!std::isfinite(min_scale) || min_scale <= 0) min_scale = 1;
  if (!std::isfinite(max_scale) || max_scale < min_scale) max_scale = min_scale;
  if (!std::isfinite(raw_scale) || raw_scale <= 0) return min_scale;
  if (scroll.android()) {
    return raw_scale < min_scale ? min_scale - ios_rubber_band(min_scale - raw_scale, min_scale * 0.5)
                                 : max_scale + ios_rubber_band(raw_scale - max_scale, max_scale * 0.5);
  }
  if (raw_scale < min_scale) {
    const double denom = 2 - raw_scale / min_scale;
    return denom > 0 ? min_scale / denom : min_scale;
  }
  return max_scale * (2 - max_scale / raw_scale);
}

double zoom_animation_duration_ms(const ScrollPersonality& scroll, double start_scale, double target_scale) {
  if (scroll.android()) return 300;
  if (!(std::isfinite(start_scale) && start_scale > 0 && std::isfinite(target_scale) && target_scale > 0))
    return 100;
  const double seconds = jmin(0.4, 0.1 + 0.3 * std::fabs(std::log(target_scale) - std::log(start_scale)));
  return static_cast<double>(static_cast<float>(seconds)) * 1000;
}

bool edge_effect(const ScrollPersonality& scroll, OverScrollMode mode, double content_size, double viewport_size) {
  if (!scroll.android() || mode == OverScrollMode::never) return false;
  return !(mode == OverScrollMode::automatic && content_size <= viewport_size);
}

double fading_edge_length(const ScrollPersonality& scroll, double value) {
  if (!scroll.android() || !std::isfinite(value)) return 0;
  return jmax(0, value);
}

}  // namespace peach::scroll

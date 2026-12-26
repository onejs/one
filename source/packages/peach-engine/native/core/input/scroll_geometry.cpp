#include "scroll_geometry.h"

#include <cmath>

namespace peach::scroll {
namespace {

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
double jround(double value) {
  if (!std::isfinite(value) || value == 0) return value;
  if (value >= -0.5 && value < 0) return -0.0;
  const double whole = std::floor(value);
  return value - whole >= 0.5 ? whole + 1 : whole;
}

double resolve_axis(const ScrollToAxis& axis, bool overflow, bool preserve_end) {
  const double requested = axis.has_request ? axis.requested : axis.current;
  const double natural_max = jmax(0, axis.max - axis.trailing_inset);
  const bool end_requested = axis.has_request && preserve_end &&
      ((axis.max > 0 && requested >= axis.max - 0.5) ||
       (axis.trailing_inset > 0 && natural_max > 0 && std::fabs(requested - natural_max) <= 0.5));
  return end_requested ? axis.max : overflow ? requested : jmax(axis.min, jmin(axis.max, requested));
}

}  // namespace

void content_inset(const double* r, double* out) {
  const int behavior = r[0] == double(kNever) && r[1] == 0 && r[2] != 0 && r[3] != 0 && r[4] != 0
      ? kAutomatic : static_cast<int>(r[0]);
  const bool adjusts = behavior == kAlways || (behavior == kScrollableAxes && r[5] != 0) ||
      (behavior == kAutomatic && (r[5] != 0 || r[6] != 0));
  out[0] = behavior;
  out[1] = adjusts ? r[7] : 0;
  out[2] = adjusts ? r[8] : 0;
  out[3] = out[1] > 0 || out[2] > 0;
  out[4] = out[3] != 0 ? r[9] + out[1] : r[9];
  out[5] = out[3] != 0 ? r[10] + out[2] : r[10];
  out[6] = r[11]; out[7] = r[12];
}

void component_geometry(const double* r, double* out) {
  const double top = r[5] != 0 && r[6] == 0
      ? (r[0] != 0 ? jmax(0, r[1] - jmax(0, r[34]))
                    : jmax(0, (r[12] != 0 ? r[11] : r[7] + r[10]) - r[34])) + r[13] : 0;
  const double bottom = r[5] != 0
      ? (r[38] != 0 ? r[35] : r[0] != 0 ? r[2] : jmax(r[9], r[8])) + r[14] : 0;
  const double inset[] = {r[20], r[21], r[22], r[23], r[24],
      static_cast<double>(r[15] != 0 || (r[39] != 0 && r[40] != 0 && r[37] > r[36])),
      static_cast<double>(r[12] != 0 || r[22] != 0), top, bottom, r[16], r[17], r[18], r[19]};
  double adjusted[8];
  content_inset(inset, adjusted);
  const double resolvedTop = adjusted[4], resolvedBottom = adjusted[5];
  const double autoTop = resolvedTop - r[16], autoBottom = resolvedBottom - r[17];
  const bool adjustsTop = autoTop > 0, adjustsBottom = autoBottom > 0;
  const auto truthy = [](double value) { return value != 0 && !std::isnan(value); };
  const bool clientInsets = truthy(r[27]) || truthy(r[28]) || truthy(r[29]) || truthy(r[30]);
  const bool indicatorTop = clientInsets || r[12] != 0 || r[10] > 0 || r[7] != r[25];
  const bool indicatorBottom = clientInsets || r[9] > r[8] || r[8] != r[26];
  const double topIndicator = indicatorTop ? top : 0, bottomIndicator = indicatorBottom ? bottom : 0;
  const bool adjustIndicator = r[31] != 0 && !(topIndicator == 0 && bottomIndicator == 0);
  out[0] = top; out[1] = bottom;
  out[2] = autoTop; out[3] = autoBottom;
  out[4] = resolvedTop; out[5] = resolvedBottom; out[6] = r[18]; out[7] = r[19];
  out[8] = adjusted[3]; out[9] = adjustsTop; out[10] = adjustsBottom;
  out[11] = r[3] != 0 || adjustsTop; out[12] = r[4] != 0 || adjustsBottom;
  out[13] = indicatorTop; out[14] = indicatorBottom;
  out[15] = r[27] + topIndicator; out[16] = r[28] + bottomIndicator;
  out[17] = adjustIndicator;
  out[18] = r[31] != 0 && (top > 0 || bottom > 0);
  out[19] = autoTop > 0 || (r[32] != 0 && (truthy(resolvedTop) || truthy(r[18])));
  out[20] = r[32] != 0 ? -r[18] : 0; out[21] = -resolvedTop;
  out[22] = -resolvedTop; out[23] = r[33] - resolvedTop;
  out[24] = adjustsTop || adjustsBottom;
}

void frame_overlap(const double* r, double* out) {
  out[0] = r[0] != 0 ? r[1] - r[3] : r[1];
  out[1] = r[0] != 0 ? jmax(0, r[4] - jmax(0, r[5] - out[0] - r[2]))
                     : jmax(0, r[1] + r[2] - (r[5] - r[4]));
}

void automatic_inset_delta(const double* r, double* out) {
  const double top = r[4] - r[2], bottom = r[5] - r[3];
  out[0] = !(top == 0 && bottom == 0);
  out[1] = r[0] + top; out[2] = r[1] + bottom;
}

Range ScrollViewGeometry::range(bool x) const {
  const double start = scroll_start_offset(platform, x ? left : top);
  if (x && rtl)
    return {-scroll_end_offset(content_width * zoom, width, right, start), -start};
  return {start, scroll_end_offset((x ? content_width : content_height) * zoom,
      x ? width : height, x ? right : bottom, start)};
}
bool ScrollViewGeometry::zoom_pan() const {
  const auto x = range(true), y = range(false);
  return (both_axes && (x.max > x.min || y.max > y.min)) ||
      (max_zoom > min_zoom && zoom > min_zoom + 0.001 && (x.max > x.min || y.max > y.min));
}
bool ScrollViewGeometry::along(bool x) const { return horizontal == x || zoom_pan(); }
double ScrollViewGeometry::sign(bool x) const { return flipped && horizontal == x ? -1 : 1; }
double ScrollViewGeometry::clamp(bool x, double offset) const {
  const auto r = range(x);
  return along(x) ? jmax(r.min, jmin(r.max, offset)) : offset;
}
ScrollWheelAxis wheel_axis(const ScrollViewGeometry& geometry, bool x, double value) {
  const double sign = geometry.sign(x), offset = sign * value;
  if (!geometry.along(x)) return {offset, offset, offset, false};
  const auto range = geometry.range(x);
  const double max = jmax(range.min, range.max);
  const bool bounces = geometry.platform != PEACH_PERSONALITY_ANDROID && geometry.bounces;
  return sign < 0 ? ScrollWheelAxis{offset, -max, -range.min, bounces}
                  : ScrollWheelAxis{offset, range.min, max, bounces};
}

ScrollToPoint resolve_scroll_to(const ScrollToAxis& x, const ScrollToAxis& y,
                                bool horizontal, bool to_end, bool overflow, bool preserve_end) {
  if (to_end) return horizontal ? ScrollToPoint{jmax(0, x.max), 0} : ScrollToPoint{0, jmax(0, y.max)};
  return {resolve_axis(x, overflow, preserve_end && !overflow),
          resolve_axis(y, overflow, preserve_end && !overflow)};
}

double scroll_start_offset(int platform, double leading_inset) {
  return platform == PEACH_PERSONALITY_IOS && leading_inset != 0 ? -leading_inset : 0;
}

double scroll_end_offset(double content, double viewport, double trailing_inset, double min) {
  return jmax(min, content - viewport + trailing_inset);
}

double large_title_inset_reduction(double automatic_top, double band_start, double band_end, double offset) {
  if (automatic_top <= 0 || !std::isfinite(band_start) || !std::isfinite(band_end) || band_end <= band_start) return 0;
  return jmin(jmin(automatic_top, band_end - band_start), jmax(0, offset - band_start));
}

double raw_scroll_inset(double total, double automatic) {
  return (std::isfinite(total) ? total : 0) - (std::isfinite(automatic) ? automatic : 0);
}

double applied_scroll_offset(int platform, double value, double scale) {
  return platform == 0 ? value : ScrollPersonality(static_cast<peach_personality>(platform)).applied_offset(value, scale);
}

Range round_ios_scroll_range(Range range, double scale) {
  return {round_to_ios_pixel(range.min, scale), round_to_ios_pixel(range.max, scale)};
}

double scroll_event_offset(int platform, double value, double scale) {
  if (platform == 0) return value;
  if (platform == PEACH_PERSONALITY_IOS) return applied_scroll_offset(platform, value, scale);
  const double applied = applied_scroll_offset(platform, value, scale);
  return static_cast<float>(static_cast<float>(jround(applied * scale)) / static_cast<float>(scale));
}

double scroll_to_destination(int platform, double value, double scale) {
  if (platform != PEACH_PERSONALITY_ANDROID) return value;
  return jround(static_cast<float>(static_cast<double>(static_cast<float>(value)) * scale)) / scale;
}

}  // namespace peach::scroll

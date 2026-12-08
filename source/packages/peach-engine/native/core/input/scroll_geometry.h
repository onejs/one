#ifndef PEACH_CORE_INPUT_SCROLL_GEOMETRY_H_
#define PEACH_CORE_INPUT_SCROLL_GEOMETRY_H_

#include "scroll_physics.h"

namespace peach::scroll {

enum InsetBehavior { kNever, kAutomatic, kScrollableAxes, kAlways };
// inset: behavior, horizontal, tab present/override/reaches, scrollable, bar,
// overlaps top/bottom, client top/bottom/left/right; returns behavior, applied
// overlaps, changed, resolved edges. delta: current/previous/next top/bottom.
void content_inset(const double* record, double* out);
// geometry: parent present/top/bottom, parent adjustment top/bottom, measure,
// ignore top, area top/bottom, tabs bottom/top, header height/present, additional
// top/bottom, bounce, client edges, behavior, horizontal, tab present/override/reaches,
// screen top/bottom (nan absent), indicator edges, adjust indicators, swiftui,
// collapse distance, frame top/bottom/height/content height, last three present flags.
void component_geometry(const double* record, double* out);
// frame: nested, y, height, parent offset, bottom inset, area height; returns top/overlap.
void frame_overlap(const double* record, double* out);
void automatic_inset_delta(const double* record, double* out);

struct ScrollViewGeometry {
  bool horizontal = false, both_axes = false, rtl = false, flipped = false, bounces = true;
  double zoom = 1, min_zoom = 1, max_zoom = 1;
  double width = 0, height = 0, content_width = 0, content_height = 0;
  double top = 0, bottom = 0, left = 0, right = 0;
  int platform = PEACH_PERSONALITY_IOS;
  Range range(bool x) const;
  bool zoom_pan() const;
  bool along(bool x) const;
  double sign(bool x) const;
  double clamp(bool x, double offset) const;
};

struct ScrollWheelAxis { double offset, min, max; bool bounces; };
ScrollWheelAxis wheel_axis(const ScrollViewGeometry& geometry, bool x, double offset);

struct ScrollToAxis {
  double current = 0, requested = 0, min = 0, max = 0, trailing_inset = 0;
  bool has_request = false;
};

struct ScrollToPoint { double x = 0, y = 0; };
ScrollToPoint resolve_scroll_to(const ScrollToAxis& x, const ScrollToAxis& y,
                                bool horizontal, bool to_end, bool overflow, bool preserve_end);
double scroll_start_offset(int platform, double leading_inset);
double scroll_end_offset(double content, double viewport, double trailing_inset, double min);
double large_title_inset_reduction(double automatic_top, double band_start, double band_end, double offset);
double raw_scroll_inset(double total, double automatic);
double applied_scroll_offset(int platform, double value, double scale);
Range round_ios_scroll_range(Range range, double scale);
double scroll_event_offset(int platform, double value, double scale);
double scroll_to_destination(int platform, double value, double scale);

}  // namespace peach::scroll
#endif

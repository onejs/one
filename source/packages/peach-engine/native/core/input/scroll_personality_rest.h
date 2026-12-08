#ifndef PEACH_CORE_INPUT_SCROLL_PERSONALITY_REST_H_
#define PEACH_CORE_INPUT_SCROLL_PERSONALITY_REST_H_

// the members of a platform's scroll personality beyond slop, admission,
// release and momentum (scroll_physics.h): refresh geometry, zoom, edge effect
// and fading edge. units are points; scale is the display's pixel scale.

#include "scroll_physics.h"

namespace peach::scroll {

// how an android scroll view's overScrollMode prop reads
enum class OverScrollMode { automatic, never, always };

// where UIKit's refresh content view holds the pull, android's fixed 85
double refresh_hold_offset(const ScrollPersonality& scroll, bool has_title, double title_font_size, double scale);
// the pull that triggers a refresh; ios caps half the scroll view at the
// visible-height snapping limit, android is a fixed 60
double refresh_trigger_threshold(const ScrollPersonality& scroll, double viewport_height, bool has_title,
                                 double title_font_size, double scale);
// ios's content limit, which the title alpha uses even when the trigger is
// capped at half the scroll view
double refresh_maximum_snapping_height(double viewport_height, bool has_title, double title_font_size, double scale);
// the scale a pinch past a zoom limit presents
double overscaled_zoom(const ScrollPersonality& scroll, double raw_scale, double min_scale, double max_scale);
// the duration of an animated zoom between two scales
double zoom_animation_duration_ms(const ScrollPersonality& scroll, double start_scale, double target_scale);
// whether an overscroll draws android's edge effect; ios never does
bool edge_effect(const ScrollPersonality& scroll, OverScrollMode mode, double content_size, double viewport_size);
// android's fadingEdgeLength; NaN is a value that is not a finite number
double fading_edge_length(const ScrollPersonality& scroll, double value);

}  // namespace peach::scroll
#endif

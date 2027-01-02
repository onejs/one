#pragma once

#include <cmath>
#include <cstddef>
#include <vector>

namespace peach::scroll {

struct ShellOwner {
  int surface = 0;
  double generation = 0, node = 0;
  bool operator==(const ShellOwner& other) const {
    return surface == other.surface && generation == other.generation && node == other.node;
  }
};

// one registry entry as the host's record carries it. unset optional props
// read NaN, an unset alignment -1 and unset snap offsets a negative count.
struct ShellEntry {
  ShellOwner owner;
  double allocation = 0, parent = -1;
  bool horizontal = false, rtl = false, directional_lock = false, axis_flipped = false;
  bool scroll_enabled = false, nested_scroll_enabled = false, paging = false;
  bool snap_start = false, snap_end = false, disable_interval_momentum = false, view_aligned = false;
  bool refresh_present = false, refresh_enabled = false, refreshing = false, refresh_has_title = false;
  bool bounces = true, ignores_stationary = false, app_surface = false;
  bool sheet_content = false, sheet_expands = false;
  double x = 0, y = 0, width = 0, height = 0, content_width = 0, content_height = 0;
  double inset[4] = {NAN, NAN, NAN, NAN}, automatic[4] = {NAN, NAN, NAN, NAN};
  double zoom = NAN, min_zoom = NAN, max_zoom = NAN;
  double snap_interval = NAN, collapse_start = NAN, collapse_end = NAN;
  int snap_alignment = -1, deceleration_kind = 0, over_scroll_mode = 0;
  double deceleration_value = 0, throttle = NAN, refresh_title_font_size = NAN;
  double refresh_base_top_inset = 0, refresh_progress_view_offset = 0;
  bool has_snap_offsets = false;
  std::vector<double> snap_offsets;
  double slot_x = 0, slot_y = 0, slot_version = 0, slot_displacement_y = 0;
  int mirror_owner = 0;
  // the fixed fields before the snap offsets
  static constexpr size_t kSnapCount = 37;
  static constexpr size_t kRefreshBaseTopInset = 38;
  static constexpr size_t kRefreshProgressViewOffset = 39;
  static constexpr size_t kRecordSize = 40;
  static ShellEntry read(const double* record);
};

}  // namespace peach::scroll

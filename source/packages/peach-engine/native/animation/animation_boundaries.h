#ifndef PEACH_ANIMATION_BOUNDARIES_H_
#define PEACH_ANIMATION_BOUNDARIES_H_

// Cross-chunk native C++ declarations expected by the animation chunk.
// Headers, not stubs: bodies live in their owning chunks and link at final
// integration on origin/int/native-cut (t-mwz9jxqm-mbb0).

#include <cstdint>

extern "C" {

// --- Expected from compositor-frame (s330192, t-mwz70k21-k70) ---
void peach_compositor_mark_surface_dirty(uint32_t surface_hash, int32_t scene_slot);
void peach_compositor_present_slots(uint32_t surface_hash, uint32_t generation, int32_t view_tag,
                                    int32_t version_slot, int32_t owner_slot,
                                    uint32_t binding_generation, uint32_t template_revision);
void peach_compositor_clear_presentation(uint32_t surface_hash, uint32_t generation,
                                         int32_t view_tag, uint64_t retirement_id,
                                         int32_t version_slot);
void peach_compositor_create_drive(int32_t drive_id, uint32_t surface_hash, int32_t version_slot,
                                   const int32_t* value_slots, uint32_t value_count,
                                   bool low_priority, bool presentation_only);
void peach_compositor_stop_drive(int32_t drive_id, uint64_t retirement_id);
void peach_compositor_set_drive_visibility(int32_t drive_id, bool visible);
void peach_compositor_channel_inputs_changed(uint32_t surface_hash, uint32_t generation);

// --- Expected from shell (r384247, t-mwz118e4-l3v0) ---
void peach_shell_schedule_render(bool full_overlay);
void peach_shell_emit_inspect_motion(void);
uint32_t peach_shell_surface_generation(uint32_t surface_hash);
bool peach_shell_surface_is_held(uint32_t surface_hash);
void peach_shell_forward_scroll_presentation(uint32_t surface_hash);

// --- Expected from app-worker (r384491, t-mwz116xr-kjx0) ---
void peach_app_refresh_vsync_demand(void);
bool peach_app_current_surface_owner(uint32_t* out_surface_hash, uint32_t* out_generation);
void peach_app_notify_scroll_offset_changed(int32_t scene_slot, double x, double y);

// --- Expected from react (a190451, t-mwz115dm-jt20) ---
// -1 = dead/fragment, 0 = live non-aux, 1 = home, 2 = shell-overlay, 3 = aux app
int8_t peach_scene_node_surface_owner_kind(int32_t scene_slot, int32_t home_root_slot);
int32_t peach_scene_tag_to_slot(int32_t view_tag);
bool peach_scene_write_driven_style_lane(int32_t scene_slot, uint32_t field_id, uint8_t value_kind,
                                         double number_value, uint32_t color_argb);
bool peach_scene_style_field_affects_layout(uint32_t field_id);
void peach_scene_mark_wire_style_changed(int32_t scene_slot);

}  // extern "C"

#endif  // PEACH_ANIMATION_BOUNDARIES_H_

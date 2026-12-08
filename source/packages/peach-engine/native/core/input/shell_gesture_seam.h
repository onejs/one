#pragma once

#include "gesture_arena.h"
#include "shared_input_ring.h"

#include <optional>
#include <span>
#include <string_view>

namespace peach::input {

struct ShellSeamResult {
  bool fed = false;
  bool cancels_responder = false;
  bool cancels_touch = false;
  bool claims_scroll = false;
  bool needs_frame = false;
};

int seam_view_slot(std::string_view surface, int tag);
int seam_surface_root(std::string_view surface);
std::optional<int> seam_handler_slot(int index, int tag);
bool seam_has_simultaneous_native_scroll(int index, int tag);
bool seam_is_native_view_slot(int index, int slot);
bool has_seam_handlers(std::string_view surface);
bool has_active_seam_drag(int pointer);
ShellSeamResult feed_shell_seam(std::string_view surface, int root, int phase, double pointer,
                                const input_ring::PointerSample& sample,
                                bool scroll_claimed, bool can_yield, double epoch_offset,
                                bool hover = false);
std::string_view app_seam_surface(int root);
ShellSeamResult feed_app_seam(std::string_view surface, int root, int phase, int pointer,
                              const input_ring::PointerSample& sample, bool scroll_claimed,
                              double epoch_offset, std::span<const double> path, bool hover);
void feed_gesture_arena(int index, int tag, int phase, const gesture::PointerEvent& event,
                        bool android);
bool publish_shell_seam_recognition(int index, const gesture::Event& event);
void step_shell_seam(double now);
double next_shell_seam_deadline();

}  // namespace peach::input

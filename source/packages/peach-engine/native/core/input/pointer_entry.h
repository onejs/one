#ifndef PEACH_CORE_INPUT_POINTER_ENTRY_H_
#define PEACH_CORE_INPUT_POINTER_ENTRY_H_

#include "gesture_arena.h"
#include <map>
#include <utility>

namespace peach::input {

double framePointerTimers(peach_core* core, double time);

// the scene core's one pointer arena, shared by every surface as one device's
// touches are; created on first use with the scene's device
class PointerArena;

class PointerEntry {
 public:
  explicit PointerEntry(peach_core* core) : core_(core) {}
  int sample(int surface, double window, peach_pointer_phase phase, int root,
             uint32_t pointer, double x, double y, double time, double opacity, int platform,
             peach_node hitNode = PEACH_NODE_NONE);
  void dispose(int surface = -1);

 private:
  struct Contact {
    peach_surface surface;
    peach_pointer_point point;
    double time;
  };
  peach_core* core_;
  std::map<std::pair<int, double>, peach_surface> surfaces_;
  std::map<std::pair<int, uint32_t>, Contact> contacts_;
};
PointerArena& entryArena();
// a released slot leaves the arena with its recognizers
void retireEntrySlot(int slot);
bool hasAnyEntrySlot();
void clearEntryControlPans(int owner, int surface);

}  // namespace peach::input

#endif

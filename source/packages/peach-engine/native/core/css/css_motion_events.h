#pragma once

#include "../peach_core.h"

#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach_core_impl {

class CssHost;

// one CSS animation or transition an element holds, its times in milliseconds
struct CssMotion {
  std::string_view name;
  double start, delay, duration, iterations = 1;
  std::optional<double> pause;
  bool transition = false;
  // when a transition was set, which tells it from the next one of its property
  double set = 0;
};

// the animation and transition events of css-animations-2 and css-transitions-2: once a frame,
// the phase of each motion against its phase in the frame before
class CssMotionEvents {
public:
  void retire(int slot) { if (!slots_.empty()) slots_.erase(slot); }
  bool watches(int slot) const { return slots_.contains(slot); }
  // a heard event is still to come, so frames go on
  bool waiting() const { return waiting_ && !slots_.empty(); }
  void restyled(int slot) { slots_[slot].fresh = waiting_ = true; }
  bool listenersChanged() {
    if (slots_.empty() || listenersDirty_) return false;
    listenersDirty_ = waiting_ = true;
    return true;
  }

  template<class Collect>
  void frame(CssHost& host, double time, Collect collect) {
    waiting_ = false;
    const bool listenersDirty = std::exchange(listenersDirty_, false);
    for (auto at = slots_.begin(); at != slots_.end();) {
      if (listenersDirty) at->second.fresh = true;
      current_.clear();
      collect(at->first, current_);
      if (step(host, at->first, at->second, time)) ++at;
      else at = slots_.erase(at);
    }
    send(host);
  }

private:
  enum class Phase : uint8_t { Before, Active, After };
  struct Tracked {
    std::string name;
    double activeStart, duration;
    std::optional<double> pause;
    bool transition;
    Phase phase;
    double iteration, set;
  };
  struct Element {
    std::vector<Tracked> motions;
    bool fresh = false, heard = false;
  };
  struct Event {
    int slot;
    peach_css_motion_kind kind;
    std::string name;
    double elapsed, scheduled;
  };
  bool step(CssHost&, int slot, Element&, double time);
  void send(CssHost&);

  std::unordered_map<int, Element> slots_;
  std::vector<CssMotion> current_;
  std::vector<Event> events_;
  bool waiting_ = false;
  bool listenersDirty_ = false;
};

}  // namespace peach_core_impl

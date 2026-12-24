#pragma once

#include "gesture_arena.h"
#include "shared_input_ring.h"
#include "../peach_core.h"
#include <array>
#include <memory>
#include <span>

namespace peach::input {

constexpr int kMirrorTouch = -1;
inline double mirror_coordinate(double primary, double center, bool shift) { return shift ? primary : 2 * center - primary; }

struct TouchRecord {
  gesture::Touch current, start, previous;
  peach_node target = PEACH_NODE_NONE;
  double time = 0, start_time = 0, previous_time = 0;
  bool active = false, located = false, placed = false;
  // location in the target, and page coordinates in its touch surface
  using Point = std::array<double, 2>;
  Point location{}, page{}, start_page{}, previous_page{};
};

class TouchState;

struct TouchFrame {
  struct Contact {
    int id;
    int bank_index;
    int32_t target;
    double x, y, page_x, page_y, local_x, local_y, time;
  };
  std::vector<Contact> active, changed;
  double time = 0;
  std::shared_ptr<TouchState> bank;
};

class TouchState : public std::enable_shared_from_this<TouchState> {
 public:
  void center(double x, double y) { center_ = {0, x, y}; }
  void pointer(gesture::Phase phase, int id, double x, double y, peach_node target,
               bool alt, bool shift, double time);
  void seam_pointer(gesture::Phase phase, int id, double x, double y, peach_node target,
                    bool mirrored, bool shift, double time, std::span<const double> group);
  void clear();
  // `place` is the changed contact's, when the composed scene routed it
  void locate_changed(const input_ring::TouchPlace* place = nullptr);
  TouchFrame frame(bool active_only = false);
  const std::vector<TouchRecord>& records() const { return records_; }
  const std::vector<int>& active() const { return active_; }

 private:
  int active_index(int id) const;
  void update(int id, double x, double y, peach_node target, double time, bool start);
  void end(int id);
  void mirror(double x, double y, peach_node target, double time, bool shift, bool start);
  std::vector<TouchRecord> records_;
  std::vector<int> active_, changed_;
  gesture::Touch center_;
  double recent_ = 0;
};

// the number typescript names the state's touch bank by (src/engine/touch/native-touch-bank.ts),
// 0 for no state. each call adds one owner that peach_touch_bank_release drops
int touch_bank_open(const std::shared_ptr<TouchState>& state);
const TouchState* touch_bank_find(int id);

}  // namespace peach::input

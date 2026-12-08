#ifndef PEACH_CORE_LIST_POLICY_H_
#define PEACH_CORE_LIST_POLICY_H_

#include <vector>
#include <memory>
#include <optional>
#include <utility>

namespace peach::list {

struct Window {
  int first = 0;
  int last = -1;
  bool operator==(const Window& other) const { return first == other.first && last == other.last; }
};

struct Region {
  Window window;
  bool spacer;
  double size;
};

struct Config {
  double initial = 10;
  double batch = 10;
  double window = 21;
  double period = 50;
  bool measured = false;
  bool skip = false;
};

class Policy {
 public:
  Policy() = default;
  Policy* fork() const { return new Policy(edge); }
  std::vector<double> cells;
  Config config;
  double total = 0;
  int highest_measured = -1;
  std::vector<Region> regions;
  std::vector<int> sticky_children;

  int count() const { return static_cast<int>(cells.size() / 2); }
  double offset(int index) const;
  double length(int index) const;
  double clamp_offset(double offset, double viewport) const;
  Window window(double offset, double viewport, Window previous, double batch, int pending) const;
  bool priority(double offset, double viewport, Window rendered) const;
  bool needs_fill(double offset, double viewport, Window rendered, int pending) const;
  Window constrain(Window previous, double adjustment) const;
  int pending_after_change(int pending, double adjustment) const;
  void render_regions(Window rendered, double initial_index, bool has_layout, bool header,
                      const double* sticky, int sticky_count);
  bool end_reached(double offset, double viewport, double threshold, Window rendered, int pending);

 private:
  struct EdgeState { double sent_end_length = -1; };
  std::shared_ptr<EdgeState> edge = std::make_shared<EdgeState>();
  explicit Policy(std::shared_ptr<EdgeState> state) : edge(std::move(state)) {}
  int overlapping(double offset) const;
};

class WindowSchedule {
 public:
  WindowSchedule(Window rendered, int pending) : rendered_(rendered), pending_(pending) {}

  Window rendered() const { return rendered_; }
  bool scheduled() const { return deadline_.has_value(); }
  bool acknowledge_scroll();
  bool sample(const Policy& policy, double offset, double viewport, double now, bool layout);
  bool step(const Policy& policy, double offset, double viewport, double now);

 private:
  Window rendered_;
  int pending_;
  std::optional<double> deadline_;
};

double positive(double value, double fallback);
bool viewable(double offset, double length, double scroll, double viewport, bool area, double threshold);

}
#endif

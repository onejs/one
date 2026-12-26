#pragma once

#include "../node_table.h"
#include "../peach_core.h"
#include "../peach_core_list.h"
#include "../input/scroll_physics.h"

#include <algorithm>
#include <cstdint>
#include <utility>

struct peach_list_plan {
  const uint32_t* urgent;
  uint32_t urgent_count;
  const uint32_t* rows;
  uint32_t row_count;
  const uint32_t* prefetch;
  uint32_t prefetch_count;
  bool has_rows;
};

extern "C" int peach_list_plan_read(peach_core* core, peach_node list, uint32_t sequence, peach_list_plan* out);

namespace peach {
struct ListRecord;
}

namespace peach::list {

struct Lists;

struct Host {
  virtual ~Host() = default;
  virtual peach_core_scene::Table& table() = 0;
  virtual bool isScroll(int slot) = 0;
  virtual bool horizontal(int scroll) = 0;
  virtual double scrollOffset(int scroll, bool horizontal) = 0;
  virtual peach::scroll::Range scrollRange(int scroll, bool horizontal, double extentDelta = 0) = 0;
  virtual std::pair<double, double> insets(int, bool) { return {}; }
  virtual double nowMs() = 0;
  virtual uint32_t frameBudget() = 0;
  virtual uint32_t maxFrameBudget() { return frameBudget(); }
  virtual bool expandOverscan() const { return true; }
  virtual double travelLeadSeconds() const { return 1.0 / 60.0; }
  virtual double scrollPixelScale(int scroll) = 0;
  virtual void placeRowHidden(int row) = 0;
  virtual void placeRow(int row, bool horizontal, double start) = 0;
  virtual void placeExtent(int list, bool horizontal, double total) = 0;
  virtual void shiftScroll(int scroll, bool horizontal, double delta, double velocity) = 0;
  // css overflow-anchor: whether content changes above the view keep it in place
  virtual bool overflowAnchor(int scroll) = 0;
  // following the trailing edge replaces the scroll view's layout anchor
  virtual double followingEnd(int scroll, bool horizontal) { return scrollRange(scroll, horizontal).max; }
  virtual void emitRange(int list, const peach_list_range_event& range, double timeMs) = 0;
  virtual void emitProjection(int row, uint32_t change, uint32_t run, bool settled) = 0;
  virtual double progress(int, uint64_t) { return 0; }
  virtual void rowBindChanged(int row, bool bound, bool pinChanged) = 0;
  virtual bool scrolling(int scroll) = 0;
  virtual bool reducedMotion() = 0;
  virtual void presentationChanged(int row) = 0;
  virtual void requestLayout(int list) = 0;
};

peach_status validate(const peach_list_props& props);
peach_status validate(const ListRecord& record);
Lists* create();
void destroy(Lists* lists);
void clear(Lists& lists);
void apply(Lists& lists, Host& host, int slot, const ListRecord& record);
void bind(Lists& lists, Host& host, int slot, uint32_t index);
void transition(Lists& lists, Host& host, int slot, uint32_t flags, const uint8_t* bytes, size_t length);
void transition(Lists& lists, int slot, uint32_t flags, const uint8_t* bytes, size_t length);
void retire(Lists& lists, Host& host, int slot);
// before layout: places bound rows and sizes each list's content
bool place(Lists& lists, Host& host);
// after layout: true when a row's measured extent moved rows, which then
// need placing and laying out again
bool measured(Lists& lists, Host& host);
// a scroll node's offset moved; velocity in points per second
bool scrolled(Lists& lists, Host& host, int scroll, double vx, double vy, bool nativeViewport,
              peach_scroll_source source);
void present(Lists& lists, Host& host);
void scrollPhase(Lists& lists, Host& host, int scroll, peach_scroll_phase phase, double vx = 0, double vy = 0);
bool followingEnd(const Lists& lists, Host& host, int scroll);
struct Presentation {
  double offset = 0, opacity = 1, clip = 0;
  bool horizontal = false, clipping = false;
  double fade = 0;
};
struct RevealEdge {
  double visible, fade;
};

inline RevealEdge revealEdge(double extent, const Presentation& row) {
  const double visible = std::max(0.0, extent - row.clip);
  return {visible, std::min(row.fade, visible)};
}

bool hasPresentation(const Lists& lists);
Presentation presentation(const Lists& lists, int slot, double time);
bool pending(const Lists& lists);
double nextTrim(const Lists& lists);
// an end seek: a critically damped spring from the reader's place and speed (points per
// second) to the scroll end, wherever that end is on each frame. frame time and interval
// come from the shared clock. the host supplies the reader's exact place and scroll end.
void seek(Lists& lists, Host& host, int scroll, double velocity);
enum class SeekState { none, moving, arrived };
SeekState seekFrame(Lists& lists, Host& host, int scroll, double timeMs, double intervalMs, double end,
                    double& position);
void seekStop(Lists& lists, int scroll);
// a reader travelling toward the end who would rest at `rest`, just short of a
// following list's end, lands on it; travelling away never rejoins
bool scrollJoinsEnd(const Lists& lists, Host& host, int scroll, double rest, double travel);
bool pinned(const Lists& lists, int slot);
uint32_t boundIndex(const Lists& lists, int slot);
bool visibleWindow(const Lists& lists, Host& host, int slot, uint32_t& first, uint32_t& end);
bool rowPlan(Lists& lists, Host& host, int slot, uint32_t sequence, peach_list_plan& out);
void frame(Lists& lists, Host& host, double frameTime);
bool scrollNeedsRefill(const Lists& lists, Host& host, int scroll);
bool subtreeAwaitingRows(const Lists& lists, Host& host, int ancestorSlot,
                         bool (*isDescendant)(int slot, int ancestor) = nullptr);
struct ItemTarget {
  uint32_t index;
  uint64_t key = 0;
  peach_node scroll = 0;
};
peach_status readItem(const Lists& lists, Host& host, int listSlot, ItemTarget& target,
                      peach_list_item_record* out);
peach_status readRow(const Lists& lists, Host& host, int rowSlot, peach_list_row_record* out);

}  // namespace peach::list

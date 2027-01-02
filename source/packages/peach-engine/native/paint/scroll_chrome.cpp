#include "scroll_chrome.h"
#include "../core/input/scroll_sticky.h"
#include "../core/input/scroll_indicator.h"
#include "../core/node_geometry_queries.h"
#include "boundary_policy.h"
#include "../layout/layout_tree.h"
#include "paint_values.h"
#include "../core/input/scroll_scene.h"
#include "../core/input/scroll_geometry.h"
#include "../core/input/scroll_personality_rest.h"
#include "../core/scene_slots.h"
#include "../scene_table.h"

#include <emscripten/emscripten.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

extern "C" {
void peach_scene_set_scroll_indicator(int, int, int, double, double, double, double, double, double, double,
                                      double, double, double, double, double, double, int, int);
void peach_scene_set_fading_edges(int, int, double, int);
void peach_scroll_indicator_drop(int, int);
void peach_scroll_indicator_metrics(uintptr_t, int, int, int, int);
void peach_scroll_indicator_scrolled(int);
void peach_scroll_indicator_event(int, int, double);
int peach_scroll_indicators_live_count();
int32_t* peach_scroll_indicators_live();
const double* peach_scene_absolute_position(int, int, int);
}
bool peach_scroll_paint_any();

namespace {
using namespace peach::scroll;
using namespace peach_paint;
using namespace peach_core_scene;

struct Device {
  int platform = PEACH_PERSONALITY_IOS;
  double width = 0, height = 0, scale = 1;
  std::array<double, 4> corners{};
};
Device device;

double jmin(double a, double b) {
  if (std::isnan(a) || std::isnan(b)) return NAN;
  return a == b ? std::signbit(a) ? a : b : a < b ? a : b;
}

struct Overlay {
  std::array<double, 20> inputs;
  peach_node node = PEACH_NODE_NONE;
  bool pending_flash = false;
  bool tracking = false;
  bool released = false;
  bool animating = false;
  bool syncOffset = false;
  bool paints_at_rest = false;
  Overlay() { inputs.fill(NAN); }
};
std::vector<Overlay> overlays;
Overlay& overlay(int slot) {
  if (slot >= static_cast<int>(overlays.size())) overlays.resize(slot + 1);
  auto& state = overlays[slot];
  const auto node = sceneSlots().handle(slot);
  if (state.node != node) {
    state = {};
    state.node = node;
  }
  return state;
}

bool at_rest(int platform, double fading, bool persistent) {
  return fading_edge_length(ScrollPersonality(static_cast<peach_personality>(platform)), fading) > 0 ||
         (platform == PEACH_PERSONALITY_ANDROID && persistent);
}
double number(const PaintValue& value, double otherwise = 0) {
  return value.kind == kNumber ? value.number : otherwise;
}
bool false_prop(const PaintValue& value) {
  return value.kind == kBoolean && value.number == 0;
}
double content_inset(const PaintValue& insets, const char* key) {
  const auto& value = insets.get(key);
  const double resolved = value.kind == kNumber || (value.kind == kBoundScalar && value.text.empty())
      ? value.numericValue() : 0;
  return std::isfinite(resolved) ? resolved : 0;
}

CollapseBand indicatorTitleBand(const NodeRecord& scroll) {
  const auto& config = scroll.scrollConfig;
  if (config.size() <= kScrollCollapseEnd || config[kScrollHasCollapseBand]) return {};
  if (scroll.scrollController) return scroll.scrollController->indicatorTitleBand();
  const double start = config[kScrollCollapseStart], end = config[kScrollCollapseEnd];
  return start < end && end < 0 ? CollapseBand{start, end} : CollapseBand{};
}

struct Track {
  bool horizontal;
  double content, viewport, offset, start, range;
  bool shown;
};
Track track_for(int slot, int platform) {
  const auto& props = nodeProps(slot);
  auto& table = sceneSlots();
  const auto node = table.handle(slot);
  const auto& axis = props.get("horizontal");
  const auto* scroll = table.record(node);
  const bool configured = scroll && scroll->scrollConfig.size() > kScrollRecordOptions;
  const bool horizontal = axis.defined() ? policyTrue(axis)
      : configured && scroll->scrollConfig[0] == 1;
  const auto indicatorMask = horizontal ? PEACH_SCROLL_NO_HORIZONTAL_INDICATOR : PEACH_SCROLL_NO_VERTICAL_INDICATOR;
  const bool hidden = configured && (uint32_t(scroll->scrollConfig[kScrollRecordOptions]) & indicatorMask);
  const auto& shows = props.get(horizontal ? "showsHorizontalScrollIndicator" : "showsVerticalScrollIndicator");
  const auto& insets = props.get("contentInset");
  const auto* lanes = table.doubles(slot);
  const double viewport = lanes[horizontal ? peach_scene::kWidth : peach_scene::kHeight];
  const double offset = lanes[horizontal ? peach_scene::kScrollX : peach_scene::kScrollY];
  const double content = table.recordValue(node, horizontal ? kScrollChildWidth : kScrollChildHeight);
  double leadInset = content_inset(insets, horizontal ? "left" : "top");
  double trailInset = content_inset(insets, horizontal ? "right" : "bottom");
  // the controller resolves SwiftUI layout insets before the mirror receives them.
  if (leadInset == 0 && trailInset == 0 && scroll && scroll->scrollController) {
    const auto inset = adjustedScrollInsets(node);
    leadInset = inset[horizontal ? 1 : 0];
    trailInset = inset[horizontal ? 3 : 2];
  }
  if (leadInset == 0 && trailInset == 0 && scroll && scroll->scrollConfig.size() > 37) {
    // a separately hosted title is outside the viewport and leaves the range when collapsed.
    const bool collapsed = !horizontal && (uint32_t(scroll->scrollConfig[kScrollRecordOptions]) &
        kScrollReservedTitle) && offset >= 0;
    const double cfgLead = collapsed ? 0 : scroll->scrollConfig[horizontal ? 36 : 34];
    const double cfgTrail = scroll->scrollConfig[horizontal ? 37 : 35];
    if (std::isfinite(cfgLead)) leadInset = cfgLead;
    if (std::isfinite(cfgTrail)) trailInset = cfgTrail;
  }
  if (!horizontal && scroll) {
    const auto title = indicatorTitleBand(*scroll);
    // content padding belongs to the scroll range, outside the bar's travel.
    if (title.end < 0)
      leadInset -= large_title_inset_reduction(leadInset, -leadInset, title.end - title.start - leadInset, offset);
  }
  double values[]{content, viewport, leadInset, trailInset, offset, double(platform)};
  if (!horizontal) {
    if (const auto keyboard = reactKeyboardScrollInsets(node, false)) {
      values[2] = (*keyboard)[0];
      values[3] = (*keyboard)[1];
    }
  }
  indicator_track(values);
  return {horizontal, content, viewport, offset, values[0], values[1],
          !hidden && !false_prop(shows) && values[1] > 0};
}

std::array<double, 3> extent_for(int slot, bool horizontal, bool rtl, double margin) {
  auto& table = sceneSlots();
  const auto& props = nodeProps(slot);
  const auto& insets = props.get("scrollIndicatorInsets");
  double input[52]{double(device.platform), double(horizontal), double(rtl),
      number(insets.get("top")), number(insets.get("left")), number(insets.get("bottom")),
      number(insets.get("right")), margin};
  if (device.platform == PEACH_PERSONALITY_IOS) {
    const auto [frame, layout, safeArea] = peach_node_geometry_queries::scrollIndicatorGeometry(table.handle(slot));
    const auto* absolute = peach_scene_absolute_position(slot, 1, 0);
    const double x = absolute[0], y = absolute[1];
    const auto& client = props.get("__scrollIndicatorClientInsets");
    const auto keyboard = horizontal ? std::nullopt : reactKeyboardScrollInsets(table.handle(slot), true);
    const double top = keyboard ? (*keyboard)[0] : number(client.get("top"));
    const double bottom = keyboard ? (*keyboard)[1] : number(client.get("bottom"));
    const double left = keyboard ? (*keyboard)[2] : number(client.get("left"));
    const double right = keyboard ? (*keyboard)[3] : number(client.get("right"));
    if (keyboard) {
      input[3] = top;
      input[4] = left;
      input[5] = bottom;
      input[6] = right;
    }
    const bool adjust = !false_prop(props.get("automaticallyAdjustsScrollIndicatorInsets"));
    int card = -1, parent = -1, viewport = -1;
    for (int at = policyParent(slot), steps = 0; at >= 0 && steps < 512; at = policyParent(at), ++steps) {
      if (!horizontal && viewport < 0) {
        const auto* marker = styleFacts(at).key(paintField("__scrollIndicatorBoundingRadii"));
        if (marker && policyTrue(marker->value)) viewport = at;
      }
      if (!horizontal && card < 0 && nodeProps(at).get("__scrollIndicatorBoundingRadii").truthy()) card = at;
      if (parent == -1 && adjust && (safeArea[0] > 0 || safeArea[1] > 0)) {
        if (policyKind(at, "portal-view")) parent = -2;
        else if (policyKind(at, "scrollview")) parent = at;
      }
    }
    if (!horizontal && adjust && viewport < 0) {
      if (const auto* scroll = table.record(table.handle(slot));
          scroll && scroll->scrollConfig.size() > 37) {
        const auto title = indicatorTitleBand(*scroll);
        const double inset = title.end < 0 ? -title.end : scroll->scrollConfig[kScrollInsetTop];
        if (!(uint32_t(scroll->scrollConfig[kScrollRecordOptions]) & kScrollReservedTitle) &&
            std::isfinite(inset) && inset > 0)
          input[3] = std::max(input[3], inset);
        if (std::isfinite(scroll->scrollConfig[35]) && scroll->scrollConfig[35] > 0)
          input[5] = std::max(input[5], scroll->scrollConfig[35]);
      }
      const auto& sceneDev = peach_core_scene::sceneDevice();
      const double screenX = frame[0] + x - layout[0];
      const double toRight = device.width - screenX - frame[2];
      input[4] += std::max(0.0, sceneDev.safe_left - std::max(0.0, screenX));
      input[6] += std::max(0.0, sceneDev.safe_right - std::max(0.0, toRight));
    }
    const auto bounds = [&](int host) -> std::array<double, 4> {
      if (host < 0) return {};
      const auto* origin = peach_scene_absolute_position(host, 1, 0);
      const auto* lanes = table.doubles(host);
      return {origin[0], origin[1], lanes[peach_scene::kWidth], lanes[peach_scene::kHeight]};
    };
    // an inset sheet has its own viewport, independent of the device rails.
    const auto box = viewport < 0 ? std::array{0., 0., device.width, device.height} : bounds(viewport);
    const auto* corners = viewport < 0 ? device.corners.data() : table.doubles(viewport) + peach_scene::kRadii;
    const auto sheet = bounds(card);
    const auto boundary = bounds(parent);
    const auto* lanes = table.doubles(slot);
    const auto& radius = nodeProps(card).get("__scrollIndicatorBoundingRadii");
    const double extra[]{double(adjust), double(props.get("__scrollViewSafeArea").truthy()),
        top, left, bottom, right, safeArea[0], safeArea[1], double(top || left || bottom || right),
        keyboard ? 3.0 : number(props.get("__scrollIndicatorSafeAreaEdges")),
        frame[0] - box[0], frame[1] - box[1], x, y, layout[0], layout[1],
        box[2], box[3], frame[2], frame[3], corners[0], corners[1],
        corners[3], corners[2], double(card >= 0), sheet[0], sheet[1], sheet[2], sheet[3],
        number(radius.get("topLeft")), number(radius.get("topRight")),
        lanes[peach_scene::kWidth], lanes[peach_scene::kHeight],
        number(radius.get("bottomLeft")), number(radius.get("bottomRight")), double(parent >= 0),
        boundary[0], boundary[1], boundary[2], double(top == 0), double(left == 0), double(bottom == 0),
        double(right == 0), boundary[3]};
    std::copy(std::begin(extra), std::end(extra), input + 8);
  }
  indicator_extent(input);
  return {input[0], input[1], input[2]};
}
bool under(int slot, int root) {
  for (int at = slot, steps = 0; at >= 0 && steps < 512;
       at = peach_scene::scene_integers[at * peach_scene::kI32Stride + peach_scene::kParent], ++steps)
    if (at == root) return true;
  return false;
}
}  // namespace

void peach::scroll::set_chrome_device(int platform, double width, double height, double scale,
                                      const double* cornerRadii) {
  device = {platform, width, height, scale};
  if (cornerRadii) std::copy_n(cornerRadii, 4, device.corners.begin());
}

extern "C" int peach_scroll_chrome_follows(int slot, int platform) {
  const auto& props = nodeProps(slot);
  if (peach::scroll::indicatorPromoted(slot)) {
    return fading_edge_length(ScrollPersonality(static_cast<peach_personality>(platform)),
                              number(props.get("fadingEdgeLength"), NAN)) > 0;
  }
  return at_rest(platform, number(props.get("fadingEdgeLength"), NAN),
                 policyTrue(props.get("persistentScrollbar"))) || track_for(slot, platform).shown;
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_scroll_chrome_flash(int slot) {
  if (slot < 0 || device.platform != PEACH_PERSONALITY_IOS) return 0;
  overlay(slot).pending_flash = true;
  peach_scroll_indicator_scrolled(slot);
  return 1;
}
void peach::scroll::setIndicatorPhase(int slot, bool tracking, bool animating) {
  if (slot < 0 || device.platform != PEACH_PERSONALITY_IOS) return;
  auto& state = overlay(slot);
  // the final offset can arrive with the first idle sample
  state.syncOffset = !tracking && (animating || state.animating);
  state.animating = animating;
  if (state.tracking == tracking) return;
  state.tracking = tracking;
  state.released = !tracking;
  peach_scroll_indicator_scrolled(slot);
}
extern "C" EMSCRIPTEN_KEEPALIVE int peach_scroll_chrome_clear_root(int root, double now) {
  bool changed = false;
  const int count = peach_scroll_indicators_live_count();
  const int32_t* slots = peach_scroll_indicators_live();
  if (count <= 0 || !slots) return 0;
  std::vector<int32_t> snapshot(slots, slots + count);
  for (const int32_t slot : snapshot) if (slot >= 0 && under(slot, root)) {
    overlay(slot).pending_flash = false;
    peach_scroll_indicator_event(slot, 0, now);
    changed = true;
  }
  return changed;
}
void peach::scroll::retire_chrome(int slot) {
  if (slot < 0) return;
  if (peach_scroll_paint_any() || peach_scroll_indicators_live_count() > 0) {
    peach_scroll_indicator_drop(slot, 1);
    peach_scene_set_fading_edges(slot, 0, 0, 0);
  }
  if (slot < static_cast<int>(overlays.size()) && overlays[slot].node != PEACH_NODE_NONE)
    overlays[slot] = {};
}
bool peach::scroll::has_any_chrome() {
  return peach_scroll_paint_any() || peach_scroll_indicators_live_count() > 0 || !overlays.empty();
}
namespace {
std::pair<bool, bool> stamp(int slot, bool has_track, const double* b) {
  Overlay& record = overlay(slot);
  auto& s = record.inputs;
  bool indicatorChanged = false;
  if (has_track) {
    for (int i = 0; i < 17; ++i) if (s[i] != b[i]) indicatorChanged = true;
    if (indicatorChanged) {
      peach_scene_set_scroll_indicator(slot, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7],
                                      b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15], b[16]);
      std::copy(b, b + 17, s.begin());
    }
  } else if (!std::isnan(s[0])) {
    peach_scroll_indicator_drop(slot, 0);
    std::fill(s.begin(), s.begin() + 17, NAN);
    indicatorChanged = true;
  }
  bool fadingChanged = false;
  if (s[17] != b[17] || s[18] != b[18] || s[19] != b[19]) {
    fadingChanged = (std::isfinite(s[19]) && s[19] != 0) || b[19] != 0;
    peach_scene_set_fading_edges(slot, b[17], b[18], b[19]);
    std::copy(b + 17, b + 20, s.begin() + 17);
  }
  return {indicatorChanged, fadingChanged};
}

void fade_edges(double* b, int platform, double content, double viewport, double offset, double requested) {
  const double fade = fading_edge_length(ScrollPersonality(static_cast<peach_personality>(platform)), requested);
  b[0] = 0; b[1] = 0;
  if (fade <= 0 || content <= viewport || viewport <= 0) return;
  const double length = jmin(fade, viewport / 2);
  if (length <= 0) return;
  b[0] = length;
  b[1] = (offset > 0.5 ? 1 : 0) | (offset < content - viewport - 0.5 ? 2 : 0);
}
}  // namespace

bool peach::scroll::chrome_pending(bool (*eligible)(int)) {
  const auto count = peach_scroll_indicators_live_count();
  if (!eligible) return count > 0;
  const auto* slots = peach_scroll_indicators_live();
  return count > 0 && slots && std::any_of(slots, slots + count, eligible);
}

bool peach::scroll::chrome_pending_in_root(int root) {
  const auto count = peach_scroll_indicators_live_count();
  const auto* slots = peach_scroll_indicators_live();
  return root >= 0 && count > 0 && slots &&
      std::any_of(slots, slots + count, [root](int slot) { return under(slot, root); });
}

bool peach::scroll::chrome_pending_at(int slot) {
  const auto count = peach_scroll_indicators_live_count();
  const auto* slots = peach_scroll_indicators_live();
  return count > 0 && slots && std::find(slots, slots + count, slot) != slots + count;
}

peach::scroll::ChromePaint peach::scroll::prepare_chrome(int slot, double now) {
  const auto& props = nodeProps(slot);
  const bool persistent = policyTrue(props.get("persistentScrollbar"));
  const double fading = number(props.get("fadingEdgeLength"), NAN);
  const auto track = track_for(slot, device.platform);
  double values[20]{};
  if (track.shown) {
    bool dark = peach_paint::effectiveDark();
    for (int at = slot, steps = 0; at >= 0 && steps < 512; at = policyParent(at), ++steps) {
      const int style = peach_style_store::visualInterfaceStyle(at);
      if (!style) continue;
      dark = style == 2;
      break;
    }
    const auto& style = props.get("indicatorStyle");
    double metrics[7];
    peach_scroll_indicator_metrics(reinterpret_cast<uintptr_t>(metrics), device.platform, persistent,
        policyText(style, "white") ? 1 : policyText(style, "black") ? 0 : -1, dark);
    const bool rtl = peach_layout_driver::authoredRightToLeft(slot, policyContext.rootRtl);
    const auto [start, end, margin] = extent_for(slot, track.horizontal, rtl, metrics[2]);
    const double input[]{double(track.horizontal), double(device.platform), track.start, track.range,
        track.viewport, start, end, metrics[1], metrics[2], margin, metrics[0], metrics[3], metrics[4],
        std::isnan(metrics[6]) ? 0 : metrics[6], device.scale, metrics[5], double(rtl)};
    std::copy(std::begin(input), std::end(input), values);
  }
  fade_edges(values + 18, device.platform, track.content, track.viewport, track.offset, fading);
  values[17] = values[19] != 0 && track.horizontal;
  if (values[19] == 0) values[18] = 0;
  const auto [indicatorChanged, fadingChanged] = stamp(slot, track.shown, values);
  auto& state = overlay(slot);
  state.paints_at_rest = at_rest(device.platform, fading, persistent);
  const bool flash = state.pending_flash;
  state.pending_flash = false;
  const bool released = state.released;
  state.released = false;
  const bool syncOffset = state.syncOffset;
  state.syncOffset = false;
  if (track.shown) {
    if (syncOffset) peach_scroll_indicator_event(slot, 3, now);
    if (flash) peach_scroll_indicator_event(slot, 1, now);
    if (state.tracking) peach_scroll_indicator_event(slot, 2, now);
    if (released) peach_scroll_indicator_event(slot, 4, now);
    if (device.platform == PEACH_PERSONALITY_IOS) {
      if (const auto* controller = controllerStateAt(slot)) {
        const auto* lanes = controller->lanes;
        const bool indicatorless = lanes[kControllerIndicatorless] == 1;
        if (indicatorless) peach_scroll_indicator_event(slot, 3, now);
        if (lanes[kControllerDragging] == 1 || (lanes[kControllerAnimating] == 1 && !indicatorless))
          peach_scroll_indicator_event(slot, 2, now);
      }
    }
  }
  return {track.shown, indicatorChanged, fadingChanged};
}

bool peach::scroll::prepare_chrome_at_rest(int slot, double now) {
  const auto& props = nodeProps(slot);
  const bool previously = slot < static_cast<int>(overlays.size()) &&
      overlays[slot].node == sceneSlots().handle(slot) && overlays[slot].paints_at_rest;
  if (!previously && !at_rest(device.platform, number(props.get("fadingEdgeLength"), NAN),
                              policyTrue(props.get("persistentScrollbar")))) return false;
  return prepare_chrome(slot, now).track;
}

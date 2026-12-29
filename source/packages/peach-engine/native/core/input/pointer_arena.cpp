#include "pointer_arena.h"
#include "../../paint/portal_frame.h"

#include "scroll_geometry.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

#include "../../paint/walk_order.h"
#include "../../scene_paint_matrix.h"
#include "../../scene_table.h"

namespace peach::input {
namespace {

using namespace peach_scene;

const int32_t* ints(int slot) { return scene_integers + slot * kI32Stride; }
const double* doubles(int slot) { return scene_doubles + slot * kF64Stride; }

bool point_in_parent_depth(int slot, double& x, double& y, int depth);

bool point_in_slot(int slot, double& x, double& y, int depth = 0) {
  return point_in_parent_depth(slot, x, y, depth) &&
    unprojectBoxPoint(slot, x, y);
}

const scroll::ScrollProps kDefaultProps;

void include(std::vector<int>& tags, int tag) {
  if (std::find(tags.begin(), tags.end(), tag) == tags.end()) tags.push_back(tag);
}

bool point_in_parent_depth(int slot, double& x, double& y, int depth) {
  if (depth >= 512) return false;
  const int projected = peach_paint::cssPaintParent(slot);
  const int parent = projected >= 0 ? projected : ints(slot)[kParent];
  if (parent < 0) return true;
  // a portal over the app sits in window coordinates, as the hit test places it
  if (!(peach_portals::overAppPortal(parent) ? unprojectBoxPoint(parent, x, y)
                                             : point_in_slot(parent, x, y, depth + 1)))
    return false;
  const auto* d = doubles(parent);
  x += d[kScrollX];
  y += d[kScrollY];
  if (projected >= 0) {
    const auto place = peach_paint::projectedPlacement(slot);
    x -= place.x;
    y -= place.y;
  }
  return true;
}

}  // namespace

bool point_in_parent(int slot, double& x, double& y) {
  return point_in_parent_depth(slot, x, y, 0);
}

double content_extent(int slot, bool horizontal) {
  const int position = horizontal ? kX : kY, size = horizontal ? kWidth : kHeight;
  double content = 0;
  for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
    content = std::fmax(content, doubles(child)[position] + doubles(child)[size]);
  return content;
}

bool encode_scroll_props(const peach_scroll_props& props, std::vector<uint8_t>& out) {
  constexpr uint32_t known = (PEACH_SCROLL_NESTED * 2 - 1) | PEACH_SCROLL_CONTENT_OFFSET |
      PEACH_SCROLL_NO_HORIZONTAL_INDICATOR | PEACH_SCROLL_NO_VERTICAL_INDICATOR;
  if ((props.flags & ~known) || props.always_bounce > PEACH_TOGGLE_OFF ||
      props.deceleration > PEACH_DECELERATION_RATE || props.snap_alignment > PEACH_SNAP_END ||
      !std::isfinite(props.deceleration_rate) || !std::isfinite(props.snap_interval) || props.snap_interval < 0 ||
      !std::isfinite(props.adjusted_inset_top) || !std::isfinite(props.adjusted_inset_left) ||
      !std::isfinite(props.adjusted_inset_bottom) || !std::isfinite(props.adjusted_inset_right) ||
      !std::isfinite(props.refresh_base_top_inset) || !std::isfinite(props.refresh_progress_view_offset) ||
      ((props.flags & PEACH_SCROLL_CONTENT_OFFSET) &&
       (!std::isfinite(props.content_offset_x) || !std::isfinite(props.content_offset_y))) ||
      (props.snap_offset_count && !props.snap_offsets))
    return false;
  for (size_t i = 0; i < props.snap_offset_count; i++)
    if (!std::isfinite(props.snap_offsets[i])) return false;
  peach_scroll_props head = props;
  head.snap_offsets = nullptr;
  out.resize(sizeof head + props.snap_offset_count * sizeof(double));
  std::memcpy(out.data(), &head, sizeof head);
  if (props.snap_offset_count)
    std::memcpy(out.data() + sizeof head, props.snap_offsets, props.snap_offset_count * sizeof(double));
  return true;
}

scroll::ScrollProps decode_scroll_props(const uint8_t* bytes, size_t length) {
  if (!bytes || length < sizeof(peach_scroll_props)) return {};
  peach_scroll_props head;
  std::memcpy(&head, bytes, sizeof head);
  scroll::ScrollProps props;
  props.horizontal = head.flags & PEACH_SCROLL_HORIZONTAL;
  props.bounces = !(head.flags & PEACH_SCROLL_NO_BOUNCE);
  if (head.always_bounce != PEACH_TOGGLE_DEFAULT) props.always_bounce = head.always_bounce == PEACH_TOGGLE_ON;
  props.paging_enabled = head.flags & PEACH_SCROLL_PAGING;
  props.directional_lock_enabled = head.flags & PEACH_SCROLL_DIRECTIONAL_LOCK;
  props.deceleration_rate.kind = static_cast<scroll::DecelerationRateProp::Kind>(head.deceleration);
  props.deceleration_rate.value = head.deceleration_rate;
  if (head.snap_interval > 0) props.snap_to_interval = head.snap_interval;
  props.snap_to_alignment = static_cast<scroll::SnapAlignment>(head.snap_alignment);
  props.snap_to_offsets.resize((length - sizeof head) / sizeof(double));
  if (!props.snap_to_offsets.empty())
    std::memcpy(props.snap_to_offsets.data(), bytes + sizeof head, props.snap_to_offsets.size() * sizeof(double));
  props.snap_to_start = !(head.flags & PEACH_SCROLL_NO_SNAP_TO_START);
  props.snap_to_end = !(head.flags & PEACH_SCROLL_NO_SNAP_TO_END);
  props.disable_interval_momentum = head.flags & PEACH_SCROLL_DISABLE_INTERVAL_MOMENTUM;
  props.scroll_enabled = !(head.flags & PEACH_SCROLL_DISABLED);
  props.nested_scroll_enabled = head.flags & PEACH_SCROLL_NESTED;
  props.adjusted_inset_top = head.adjusted_inset_top;
  props.adjusted_inset_left = head.adjusted_inset_left;
  props.adjusted_inset_bottom = head.adjusted_inset_bottom;
  props.adjusted_inset_right = head.adjusted_inset_right;
  if (head.flags & PEACH_SCROLL_CONTENT_OFFSET)
    props.content_offset = std::pair(head.content_offset_x, head.content_offset_y);
  return props;
}

PointerArena::PointerArena(const Host& host)
    : host_(host),
      recognizers_(arbitration_,
                   [this](int tag, double x, double y, gesture::Located& out) {
        const int slot = owner(tag);
        if (slot < 0) return false;
        const double surfaceX = x, surfaceY = y;
        int box = slot;
        if (doubles(box)[kWidth] == 0 && doubles(box)[kHeight] == 0) {
          do { box = ints(box)[kParent]; }
          while (box >= 0 && doubles(box)[kWidth] == 0 && doubles(box)[kHeight] == 0);
          if (box < 0) return false;
          // inline spans use their paragraph's glyph hit, not an empty layout box
          int surface = box;
          while (ints(surface)[kParent] >= 0) surface = ints(surface)[kParent];
          int target = host_.hit(host_.user, surface, x, y);
          while (target >= 0 && target != box && target != slot) target = ints(target)[kParent];
          if (target != slot) return false;
        }
        const bool located = host_.css_local_point && peach_layout::usesCssLayout(box)
          ? host_.css_local_point(host_.user, box, x, y)
          : point_in_slot(box, x, y);
        if (!located) return false;
        const auto* d = doubles(box);
        bool hitDescendant = false;
        if (peach_layout::usesCssLayout(slot) &&
            !(x >= 0 && x <= d[kWidth] && y >= 0 && y <= d[kHeight])) {
          int surface = box;
          while (ints(surface)[kParent] >= 0) surface = ints(surface)[kParent];
          int target = host_.hit(host_.user, surface, surfaceX, surfaceY);
          while (target >= 0 && target != slot) target = ints(target)[kParent];
          hitDescendant = target == slot;
        }
        out = {x, y, d[kWidth], d[kHeight], {}, host_.scrolls(host_.user, slot), hitDescendant};
        if (const auto* slop = host_.css_hit_slop ? host_.css_hit_slop(host_.user, slot) : nullptr)
          out.slop = {slop[3], slop[0], slop[1], slop[2], gesture::kUnset, gesture::kUnset, true};
        return true;
      },
      [this](const gesture::Event& event) { emitted(event); },
      [this](int tag, double dx, double dy, bool& vertical, bool& horizontal) {
        pan_scroll_axes(tag, dx, dy, vertical, horizontal);
      }) {}

void PointerArena::set_device(peach_personality personality, double scale) {
  if (personality != personality_) {
    std::vector<peach_pointer_point> points;
    points.reserve(contacts_.size());
    for (const auto& contact : contacts_)
      points.push_back({contact.id, 0, contact.x, contact.y});
    if (!points.empty()) pointers(-1, PEACH_POINTER_CANCEL, points.data(), points.size(), time_);
    while (!nested_.empty()) erase_nested(nested_.size() - 1);
    gestures_.clear();
    animating_.clear();
    active_nested_ = -1;
    if (protocol_target_ >= 0) dispatch_nested(protocol_target_, PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
    protocol_target_ = -1;
  }
  personality_ = personality;
  scale_ = scale;
  recognizers_.set_android(personality == PEACH_PERSONALITY_ANDROID);
}

void PointerArena::set_props(int slot, const scroll::ScrollProps& props) {
  auto& slot_props = props_[slot];
  if (props.content_offset != slot_props.content_offset) {
    if (props.content_offset) pending_content_offsets_.insert(slot);
    else pending_content_offsets_.erase(slot);
  }
  slot_props = props;
}

void PointerArena::apply_content_offsets(double time) {
  for (auto at = pending_content_offsets_.begin(); at != pending_content_offsets_.end();) {
    const int slot = *at;
    const auto found = props_.find(slot);
    if (found == props_.end() || !found->second.content_offset) {
      at = pending_content_offsets_.erase(at);
      continue;
    }
    const double* d = doubles(slot);
    if (d[kWidth] <= 0 || d[kHeight] <= 0) { ++at; continue; }
    const auto [x, y] = *found->second.content_offset;
    at = pending_content_offsets_.erase(at);
    scroll_to(slot, x, y, false, time);
  }
}

const scroll::ScrollProps& PointerArena::props(int slot) const {
  const auto found = props_.find(slot);
  return found != props_.end() ? found->second : kDefaultProps;
}

void PointerArena::add_recognizer(int slot, int tag, const gesture::Config& config) {
  attached_[slot].push_back(tag);
  recognizer_slots_.emplace(tag, slot);
  graphs_.add(tag, config);
}

void PointerArena::update_recognizer(int tag, const gesture::Config& config) { graphs_.update(tag, config); }

int PointerArena::owner(int tag) const {
  const auto found = recognizer_slots_.find(tag);
  return found != recognizer_slots_.end() ? found->second : -1;
}

void PointerArena::remove_recognizer(int tag) {
  const auto found = recognizer_slots_.find(tag);
  if (found == recognizer_slots_.end()) return;
  if (const auto slot_it = attached_.find(found->second); slot_it != attached_.end()) {
    std::erase(slot_it->second, tag);
    if (slot_it->second.empty()) attached_.erase(slot_it);
  }
  recognizer_slots_.erase(found);
  for (Stream& stream : streams_) {
    std::erase(stream.recognizers, tag);
    std::erase(stream.content_recognizers, tag);
    std::erase(stream.undecided, tag);
    std::erase(stream.recognized, tag);
    std::erase_if(stream.after_touch, [tag](const HeldGesture& item) { return item.event.recognizer == tag; });
  }
  graphs_.remove(tag);
  settle(time_);
}

void PointerArena::hover(int root, bool exit, uint32_t id, double x, double y, double time,
                         std::optional<int> hit) {
  time_ = time;
  std::vector<int> next;
  if (!exit) {
    const int target = hit ? *hit : host_.hit(host_.user, root, x, y);
    next = recognizers_on(hit_path(root, target, x, y).path, true);
  }
  recognizers_.hover(static_cast<int>(id), next, x, y, time);
}

bool PointerArena::wheel(int root, gesture::WheelPhase phase, const gesture::WheelEvent& event) {
  time_ = event.time;
  const std::vector<int> path =
      recognizers_on(hit_path(root, host_.hit(host_.user, root, event.x, event.y), event.x, event.y).path, false);
  const bool consumed = recognizers_.wheel(path, phase, event);
  settle(time_);
  return consumed;
}

void PointerArena::set_recognizer_state(int tag, int state, int pointers) {
  recognizers_.set_state(tag, state, pointers);
  settle(time_);
}
bool PointerArena::simultaneous_with_scroll(int tag, int scroll_slot) const {
  const gesture::Config* config = recognizers_.config(tag);
  if (!config || !config->enabled) return false;
  if (config->simultaneous_with_scroll) return true;
  const auto found = attached_.find(scroll_slot);
  if (found == attached_.end()) return false;
  for (const int other : found->second) {
    const gesture::Config* native = recognizers_.config(other);
    if (native && native->enabled && native->kind == gesture::Kind::kNativeView &&
        (other == tag || arbitration_.allows_simultaneous(tag, other)))
      return true;
  }
  return false;
}
bool PointerArena::owns_pan(uint32_t pointer, uint8_t direction) const {
  return has_active_drag(pointer) || std::ranges::any_of(contacts_, [&](const Contact& contact) {
    return contact.id == pointer && !(contact.touch_action & direction);
  });
}
bool PointerArena::has_simultaneous_scroll_recognizer(int slot) const {
  return std::ranges::any_of(contacts_, [&](const Contact& contact) {
    if (slot >= 0 && std::ranges::find(contact.path, slot) == contact.path.end()) return false;
    return std::ranges::any_of(recognizers_on(contact.path), [&](int tag) {
      return simultaneous_with_scroll(tag, slot);
    });
  });
}
void PointerArena::cancel_recognizer_touches(int tag) {
  for (Stream& stream : streams_)
    if (!stream.native_view_touches &&
        std::ranges::find(stream.recognized, tag) != stream.recognized.end())
      cancel_touch(stream, time_);
}

void PointerArena::cancel_scroll_touches(int slot, double time, std::optional<uint32_t> pointer) {
  const auto claim = css_scroll_container(slot) ? ScrollClaim::kCss : ScrollClaim::kNative;
  std::vector<Contact> changed;
  for (Contact& contact : contacts_) {
    if ((pointer && contact.id != *pointer) || contact.scroll_claim == ScrollClaim::kCss ||
        contact.scroll_claim == claim || std::ranges::find(contact.path, slot) == contact.path.end())
      continue;
    changed.push_back(contact);
    contact.scroll_claim = claim;
    contact.scroll_claim_slot = slot;
  }
  if (changed.empty()) return;
  feed(gesture::Phase::kCancel, changed, time, claim, slot);
  for (const Contact& contact : changed) {
    Stream* delivery = stream(contact.id);
    if (!delivery || delivery->done) continue;
    if (claim == ScrollClaim::kCss) {
      if (delivery->native_view_touches && !delivery->began) {
        cancel_touch(*delivery, time);
        continue;
      }
      if (delivery->began)
        feed_content_touch(*delivery, PEACH_TOUCH_CANCELLED, contact.x, contact.y, time);
      delivery->content_recognizers.clear();
      delivery->scrolled = true;
      if (delivery->native_view_touches)
        deliver(*delivery, PEACH_TOUCH_SCROLLED, contact.x, contact.y, time);
      else
        touch(*delivery, PEACH_TOUCH_SCROLLED, contact.x, contact.y, time);
    } else if (!delivery->native_view_touches) {
      cancel_touch(*delivery, time);
    }
  }
}

bool PointerArena::allows_scroll_pan(int slot, uint8_t direction, bool can_scroll) const {
  return std::ranges::all_of(contacts_, [&](const Contact& contact) {
    if (std::ranges::find(contact.path, slot) == contact.path.end()) return true;
    if (!(contact.touch_action & direction)) return false;
    if (can_scroll) return true;
    // rubber-banding at an edge must leave the pointer to a competing page gesture.
    // a tap or long press inside the content does not move the page, and in
    // UIKit a button under the finger never stops the scroll view's bounce.
    return std::ranges::none_of(recognizers_on(contact.path), [&](int tag) {
      const gesture::Config* config = recognizers_.config(tag);
      return config && config->enabled && config->kind != gesture::Kind::kTap &&
          config->kind != gesture::Kind::kLongPress && !simultaneous_with_scroll(tag, slot);
    });
  });
}

void PointerArena::stop_scroll(int slot) {
  if (slot == advancing_timed_slot_) advancing_timed_interrupted_ = true;
  if (!gestures_.erase(slot)) return;
  animating_.erase(slot);
  timed_.erase(slot);
  if (slot == claimed_) claimed_ = -1;
  std::erase(chain_, slot);
}

void PointerArena::retire(int slot) {
  set_owns_tap(slot, false);
  if (slot == advancing_timed_slot_) advancing_timed_interrupted_ = true;
  if (!pending_content_offsets_.empty()) pending_content_offsets_.erase(slot);
  if (!nested_.empty()) stop_nested(slot);
  if (!gestures_.empty() || !animating_.empty() || !timed_.empty() || !chain_.empty() ||
      claimed_ == slot)
    stop_scroll(slot);
  if (protocol_target_ == slot) {
    dispatch_nested(slot, PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
    protocol_target_ = -1;
  }
  props_.erase(slot);
  if (const auto found = attached_.find(slot); found != attached_.end()) {
    const auto tags = found->second;
    for (const int tag : tags) remove_recognizer(tag);
  }
  for (Stream& stream : streams_) {
    if (stream.observer != slot) continue;
    stream.after_touch.clear();
    if (stream.began && !stream.done) cancel_touch(stream, time_);
    stream.observer = -1;
  }
  if (!control_pans_.empty())
    std::erase_if(control_pans_, [slot](const auto& entry) { return entry.second.slot == slot; });
  for (Contact& contact : contacts_) {
    std::erase(contact.path, slot);
    std::erase_if(contact.scroll_starts, [slot](const ScrollStart& s) { return s.slot == slot; });
  }
}

void PointerArena::reset() {
  while (!nested_.empty()) erase_nested(nested_.size() - 1);
  if (protocol_target_ >= 0) dispatch_nested(protocol_target_, PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
  protocol_target_ = -1;
  active_nested_ = -1;
  gestures_.clear();
  animating_.clear();
  timed_.clear();
  advancing_timed_interrupted_ = true;
  props_.clear();
  pending_content_offsets_.clear();
  nested_.clear();
  graphs_.reset();
  attached_.clear();
  recognizer_slots_.clear();
  streams_.clear();
  chain_.clear();
  contacts_.clear();
  control_pans_.clear();
  down_ = stopped_ = false;
  claimed_ = -1;
}

// the host's hit and its ancestors to the root, and the scroll containers on
// that path whose box holds the point, innermost first
PointerArena::Hit PointerArena::hit_path(int root, int hit, double x, double y) const {
  Hit out;
  int projected = -1;
  for (int slot = hit, steps = 0; slot >= 0 && steps < 512; slot = ints(slot)[kParent], ++steps) {
    out.path.push_back(slot);
    if (slot == projected) projected = -1;
    if (projected < 0) {
      gesture::Frame frame;
      if (host_.scrolls(host_.user, slot) && props(slot).scroll_enabled && frame_of(slot, frame) &&
          x >= frame.left && y >= frame.top && x < frame.left + frame.width && y < frame.top + frame.height)
        out.scrolls.push_back(slot);
      projected = peach_paint::scrollParent(slot, -1);
    }
    // a native container mounts its content element as this view, so the element gets the touch too
    if (const int owner = host_.content_owner ? host_.content_owner(host_.user, slot) : -1; owner >= 0)
      out.path.push_back(owner);
    if (slot == root) break;
  }
  return out;
}

bool PointerArena::css_scroll_container(int slot) const {
  return host_.css_scroll_container && host_.css_scroll_container(host_.user, slot);
}

uint8_t PointerArena::effective_touch_action(const std::vector<int>& path) const {
  uint8_t action = touch_action::kAuto;
  if (!host_.touch_action) return action;
  // a box a finger scrolls lifts its ancestors' pan restrictions, as chromium's style adjuster does.
  bool inside_scroller = false;
  for (const int slot : path) {
    uint8_t own = host_.touch_action(host_.user, slot);
    if (inside_scroller) own |= touch_action::kPan;
    action &= own;
    inside_scroller |= (host_.css_user_scrolls && host_.css_user_scrolls(host_.user, slot)) ||
        host_.scrolls(host_.user, slot);
  }
  return action;
}

bool PointerArena::retains(int slot) const {
  return std::any_of(contacts_.begin(), contacts_.end(), [slot](const Contact& contact) {
    return std::find(contact.path.begin(), contact.path.end(), slot) != contact.path.end();
  });
}

void PointerArena::retained_slots(std::vector<int>& slots) const {
  slots.clear();
  for (const auto& contact : contacts_)
    slots.insert(slots.end(), contact.path.begin(), contact.path.end());
  std::ranges::sort(slots);
  slots.erase(std::unique(slots.begin(), slots.end()), slots.end());
}

bool PointerArena::inspect_drag(uint32_t pointer, std::vector<int>* pending, bool leftward) const {
  const auto stream = std::ranges::find_if(streams_, [pointer](const Stream& item) {
    return item.live && item.pointer == pointer;
  });
  if (stream == streams_.end()) return false;
  bool tracking = false;
  for (const int tag : stream->recognizers) {
    const auto* config = recognizers_.config(tag);
    if (!config || !config->enabled) continue;
    const bool two_touch = config->kind == gesture::Kind::kPinch || config->kind == gesture::Kind::kRotation;
    if (config->kind != gesture::Kind::kPan && config->kind != gesture::Kind::kFling && (!two_touch || pending))
      continue;
    const int state = recognizers_.visible(tag);
    if (pending) {
      if (state != gesture::kBegan || config->kind != gesture::Kind::kPan ||
          !std::isfinite(config->active_offset_x[leftward ? 0 : 1])) continue;
    } else if (state != gesture::kActive && !(two_touch && state == gesture::kBegan)) continue;
    const auto* pointers = arbitration_.tracked_pointers(tag);
    if (!pointers || std::ranges::find(*pointers, int(pointer)) == pointers->end()) continue;
    if (!pending) return true;
    include(*pending, tag);
    tracking = true;
  }
  return tracking;
}

bool PointerArena::pans_failed(std::span<const int> tags) const {
  return !tags.empty() && std::ranges::all_of(tags, [this](int tag) {
    return recognizers_.visible(tag) == gesture::kFailed;
  });
}

bool PointerArena::native_gesture_blocked(int slot) const {
  if (slot < 0 || !retains(slot)) return false;
  const auto found = attached_.find(slot);
  if (found == attached_.end()) return false;
  for (const int tag : found->second) {
    const auto* config = recognizers_.config(tag);
    if (config && config->enabled && config->kind == gesture::Kind::kNativeView &&
        arbitration_.blocks_native_input(tag))
      return true;
  }
  return false;
}

// a slot's box on the surface through its ancestors' translations and scroll
// offsets
gesture::Frame scene_frame(int slot) {
  const double* d = doubles(slot);
  const bool shown = ints(slot)[kFlags] & kPresentedBox;
  gesture::Frame frame{d[shown ? kPresentedX : kX] + d[kTranslateX],
                       d[shown ? kPresentedY : kY] + d[kTranslateY], d[kWidth], d[kHeight]};
  for (int at = slot;;) {
    const int projected = peach_paint::cssPaintParent(at);
    const int parent = projected >= 0 ? projected : ints(at)[kParent];
    if (parent < 0) break;
    if (projected >= 0) {
      const auto place = peach_paint::projectedPlacement(at);
      frame.left += place.x;
      frame.top += place.y;
    }
    const double* p = doubles(parent);
    const bool shown = ints(parent)[kFlags] & kPresentedBox;
    frame.left += p[shown ? kPresentedX : kX] + p[kTranslateX] - p[kScrollX];
    frame.top += p[shown ? kPresentedY : kY] + p[kTranslateY] - p[kScrollY];
    // a portal over the app sits in window coordinates, as the hit test places it
    if (peach_portals::overAppPortal(parent)) break;
    at = parent;
  }
  return frame;
}

bool PointerArena::frame_of(int slot, gesture::Frame& frame) const {
  frame = scene_frame(slot);
  return true;
}

scroll::ScrollGesture& PointerArena::gesture(int slot) {
  return gestures_.try_emplace(slot, scroll::ScrollPersonality(personality_)).first->second;
}

// the scroll containers at or under a slot that consume a drag along their
// axis: a bouncing one always does, else one whose content overflows it
void PointerArena::scroll_axes(int slot, bool& vertical, bool& horizontal) const {
  if (host_.scrolls(host_.user, slot) && props(slot).scroll_enabled && !css_scroll_container(slot)) {
    const scroll::ScrollProps& p = props(slot);
    const auto range = scroll_range(slot, p.horizontal);
    if (p.bounces || range.max - range.min > 0.5)
      (p.horizontal ? horizontal : vertical) = true;
  }
  for (int child = ints(slot)[kFirstChild]; child >= 0; child = ints(child)[kNextSibling])
    scroll_axes(child, vertical, horizontal);
}

void PointerArena::pan_scroll_axes(int tag, double dx, double dy, bool& vertical, bool& horizontal) const {
  const int owner_slot = owner(tag);
  if (owner_slot < 0) return;
  if (!host_.scroll_consumes) {
    scroll_axes(owner_slot, vertical, horizontal);
    return;
  }
  if (dx == 0 && dy == 0) return;
  const auto* pointers = arbitration_.tracked_pointers(tag);
  const bool along_x = std::fabs(dx) > std::fabs(dy);
  for (const Contact& contact : contacts_) {
    if (pointers && std::ranges::find(*pointers, int(contact.id)) == pointers->end()) continue;
    const auto owner_it = std::ranges::find(contact.path, owner_slot);
    if (owner_it == contact.path.end()) continue;
    for (const ScrollStart& start : contact.scroll_starts) {
      if (std::find(contact.path.begin(), owner_it + 1, start.slot) == owner_it + 1) continue;
      if (simultaneous_with_scroll(tag, start.slot)) continue;
      if (host_.scroll_consumes(host_.user, start.slot, start.x, start.y, dx, dy)) {
        (along_x ? horizontal : vertical) = true;
        return;
      }
    }
  }
}

double PointerArena::extent(int slot, bool horizontal) const {
  return host_.scroll_extent ? host_.scroll_extent(host_.user, slot, horizontal)
                             : content_extent(slot, horizontal);
}

scroll::Range PointerArena::scroll_range(int slot, bool horizontal, double extraTrailingInset) const {
  const auto& p = props(slot);
  const bool ios = personality_ == PEACH_PERSONALITY_IOS;
  const double min = ios ? -(horizontal ? p.adjusted_inset_left : p.adjusted_inset_top) : 0;
  const double trailing = ios ? (horizontal ? p.adjusted_inset_right : p.adjusted_inset_bottom) : 0;
  const scroll::Range range{min, std::fmax(min,
      extent(slot, horizontal) - doubles(slot)[horizontal ? kWidth : kHeight] + trailing + extraTrailingInset)};
  if (css_scroll_container(slot))
    return horizontal && host_.right_to_left && host_.right_to_left(host_.user, slot)
        ? scroll::Range{-range.max, -range.min} : range;
  // a bounded native offset and the range used to settle it share a pixel grid
  return ios ? scroll::round_ios_scroll_range(range, scale_) : range;
}

void PointerArena::configure(int slot) {
  const scroll::ScrollProps& p = props(slot);
  const double* d = doubles(slot);
  scroll::ScrollGeometry geometry;
  geometry.viewport_width = d[kWidth];
  geometry.viewport_height = d[kHeight];
  const auto range = scroll_range(slot, p.horizontal);
  geometry.content_size = extent(slot, p.horizontal);
  geometry.min = range.min;
  geometry.max = range.max;
  geometry.pixel_scale = scale_;
  gesture(slot).configure(p, geometry);
}

void PointerArena::shift(int slot, double delta, double time) {
  configure(slot);
  gesture(slot).shift(delta);
  publish(slot, time, PEACH_SCROLL_LAYOUT);
}

void PointerArena::end_timed(int slot, double time) {
  if (timed_.erase(slot) && host_.scroll_animation_ended) host_.scroll_animation_ended(host_.user, slot, time);
}

// UIKit animates setContentOffset:animated: over 300 ms (controllers/scroll.cpp)
constexpr double kTimedScrollMs = 300;

void PointerArena::animate_scroll(int slot, double x, double y) {
  if (slot == advancing_timed_slot_) advancing_timed_interrupted_ = true;
  configure(slot);
  auto& motion = gesture(slot);
  motion.scroll_to(motion.offset(), false);
  animating_.erase(slot);
  const auto horizontal = scroll_range(slot, true), vertical = scroll_range(slot, false);
  const double* d = doubles(slot);
  timed_[slot] = {d[kScrollX], d[kScrollY], std::clamp(x, horizontal.min, horizontal.max),
                  std::clamp(y, vertical.min, vertical.max), NAN};
}

void PointerArena::scroll_to(int slot, double x, double y, bool allow_overflow, double time,
                             peach_scroll_source source) {
  const bool own_timed_step = advancing_timed_step_ && slot == advancing_timed_slot_;
  advancing_timed_step_ = false;
  if (!own_timed_step && slot == advancing_timed_slot_) advancing_timed_interrupted_ = true;
  end_timed(slot, time);
  configure(slot);
  const bool horizontal = props(slot).horizontal;
  auto& g = gesture(slot);
  g.scroll_to(horizontal ? x : y, allow_overflow);
  animating_.erase(slot);
  double cross = horizontal ? y : x;
  if (!allow_overflow || personality_ != PEACH_PERSONALITY_IOS) {
    const auto range = scroll_range(slot, !horizontal);
    cross = std::clamp(cross, range.min, range.max);
  }
  cross = scroll::ScrollPersonality(personality_).applied_offset(cross, scale_);
  x = horizontal ? g.offset() : cross;
  y = horizontal ? cross : g.offset();
  if (doubles(slot)[kScrollX] != x || doubles(slot)[kScrollY] != y)
    host_.scrolled(host_.user, slot, x, y, 0, 0, time, source);
  bool stop = false;
  for (auto& nested : nested_) {
    const auto found = std::find(nested->slots.begin(), nested->slots.end(), slot);
    if (found == nested->slots.end()) continue;
    nested->offsets[found - nested->slots.begin()].offset = g.offset();
    configure_nested(*nested);
    double total = 0;
    for (const auto& entry : nested->offsets) total += entry.offset;
    nested->motion.scroll_to(nested->protocol ? nested->motion.offset() : total, false);
    nested->last_offset = nested->motion.offset();
    stop |= nested->non_touch;
  }
  if (stop) stop_nested(slot);
}

void PointerArena::publish(int slot, double time, peach_scroll_source source) {
  const scroll::ScrollGesture& g = gesture(slot);
  const double velocity = g.velocity() / 1000;
  const bool horizontal = props(slot).horizontal;
  const double offset = g.offset();
  if (doubles(slot)[horizontal ? kScrollX : kScrollY] != offset)
    host_.scrolled(host_.user, slot, horizontal ? offset : doubles(slot)[kScrollX],
                   horizontal ? doubles(slot)[kScrollY] : offset, horizontal ? velocity : 0,
                   horizontal ? 0 : velocity, time, source);
}

void PointerArena::settle_scroll(int slot, scroll::ScrollGesture& motion) {
  if (!host_.settle_scroll) return;
  const int axis = props(slot).horizontal ? 0 : 1;
  const double offset = motion.offset();
  const double snapped = host_.settle_scroll(host_.user, slot, axis, offset,
    doubles(slot)[axis ? kScrollX : kScrollY], motion.drag_start_offset());
  if (offset != snapped) motion.scroll_to(snapped, false);
}

void PointerArena::erase_nested(size_t index) {
  const auto nested = nested_[index];
  nested->live = false;
  if (active_nested_ == static_cast<int>(index)) active_nested_ = -1;
  else if (active_nested_ > static_cast<int>(index)) --active_nested_;
  nested_.erase(nested_.begin() + static_cast<std::ptrdiff_t>(index));
  if (nested->protocol)
    dispatch_nested(nested->slots.front(), PEACH_NESTED_STOP,
                    nested->non_touch ? PEACH_NESTED_NON_TOUCH : PEACH_NESTED_TOUCH);
}

bool PointerArena::stop_nested(int slot) {
  bool stopped = false;
  for (size_t i = 0; i < nested_.size();) {
    const auto nested = nested_[i];
    if (std::find(nested->slots.begin(), nested->slots.end(), slot) == nested->slots.end()) { ++i; continue; }
    stopped |= nested->motion.animating();
    if (active_nested_ == static_cast<int>(i)) {
      for (const int member : nested->slots) {
        const auto found = gestures_.find(member);
        if (found == gestures_.end()) continue;
        auto& motion = found->second;
        motion.cancel(time_);
        if (motion.animating()) animating_.insert(member);
        else animating_.erase(member);
      }
      down_ = false;
      chain_.clear();
      claimed_ = -1;
    }
    erase_nested(i);
  }
  return stopped;
}

peach_nested_scroll_result PointerArena::dispatch_nested(int slot, uint32_t phase, uint32_t type,
    double delta, double consumed, bool fling_consumed) {
  peach_nested_scroll_result result{};
  if (!host_.nested_scroll) return result;
  const bool horizontal = props(slot).horizontal;
  peach_nested_scroll_event request{};
  request.phase = phase;
  request.input_type = type;
  request.axes = horizontal ? 1 : 2;
  request.fling_consumed = fling_consumed;
  (horizontal ? request.delta_x : request.delta_y) = delta;
  (horizontal ? request.consumed_x : request.consumed_y) = consumed;
  const auto status = host_.nested_scroll(host_.user, slot, request, result);
  if (nested_status_ == PEACH_OK) nested_status_ = status;
  return result;
}

void PointerArena::configure_nested(NestedScroll& nested) {
  const int first = nested.slots.front();
  const bool horizontal = props(first).horizontal;
  scroll::ScrollGeometry geometry;
  geometry.viewport_width = doubles(first)[kWidth];
  geometry.viewport_height = doubles(first)[kHeight];
  geometry.pixel_scale = scale_;
  bool clamped = false;
  double total = 0;
  for (size_t i = 0; i < nested.slots.size(); ++i) {
    configure(nested.slots[i]);
    const auto range = scroll_range(nested.slots[i], horizontal);
    nested.offsets[i].min = range.min;
    nested.offsets[i].max = range.max;
    const double offset = std::clamp(nested.offsets[i].offset, range.min, range.max);
    clamped |= offset != nested.offsets[i].offset;
    nested.offsets[i].offset = offset;
    total += offset;
    geometry.min += range.min;
    geometry.max += range.max;
  }
  if (nested.protocol) {
    geometry.min = -2147483648.0 / scale_;
    geometry.max = 2147483647.0 / scale_;
  }
  geometry.content_size = geometry.max + (horizontal ? geometry.viewport_width : geometry.viewport_height);
  nested.motion.configure(props(first), geometry);
  if (clamped && !nested.protocol) {
    nested.motion.rebase(total);
    nested.last_offset = nested.motion.offset();
  }
}

bool PointerArena::begin_nested(int slot, double initial_offset, double x, double y, double time) {
  if (personality_ != PEACH_PERSONALITY_ANDROID || !props(slot).nested_scroll_enabled) return false;
  NestedScroll nested;
  nested.protocol = protocol_target_ == slot;
  const bool horizontal = props(slot).horizontal;
  bool accepting = false;
  for (const int candidate : chain_) {
    if (candidate == slot) accepting = true;
    if (!accepting || props(candidate).horizontal != horizontal) continue;
    nested.slots.push_back(candidate);
    nested.offsets.push_back({candidate == slot ? initial_offset : gesture(candidate).offset(), 0, 0});
    if (nested.protocol) break;
    if (!props(candidate).nested_scroll_enabled) break;
  }
  if (nested.slots.size() < 2 && !nested.protocol) return false;
  configure_nested(nested);
  double total = 0;
  for (const auto& entry : nested.offsets) total += entry.offset;
  nested.motion.scroll_to(total, false);
  nested.last_offset = nested.motion.offset();
  nested.motion.begin(down_x_, down_y_, down_time_);
  nested.motion.move(x, y, time, time);
  nested_.push_back(std::make_shared<NestedScroll>(std::move(nested)));
  active_nested_ = static_cast<int>(nested_.size()) - 1;
  const auto route = nested_.back();
  publish_nested(*route, time);
  return true;
}

void PointerArena::publish_nested(NestedScroll& nested, double time) {
  const bool horizontal = props(nested.slots.front()).horizontal;
  double delta = nested.motion.offset() - nested.last_offset;
  nested.last_offset = nested.motion.offset();
  if (nested.protocol) {
    const auto reply = dispatch_nested(nested.slots.front(), PEACH_NESTED_PRE_SCROLL,
        nested.non_touch ? PEACH_NESTED_NON_TOUCH : PEACH_NESTED_TOUCH, delta);
    if (!nested.live || nested_status_ != PEACH_OK) return;
    delta -= horizontal ? reply.consumed_x : reply.consumed_y;
  }
  const double unconsumed = scroll::consume_nested_delta(nested.offsets, delta);
  const double velocity = nested.motion.velocity() / 1000;
  double total = 0;
  for (size_t i = 0; i < nested.slots.size(); ++i) {
    const int slot = nested.slots[i];
    auto& local = gesture(slot);
    local.scroll_to(nested.offsets[i].offset, false);
    animating_.erase(slot);
    const double offset = local.offset();
    nested.offsets[i].offset = offset;
    total += offset;
    if (doubles(slot)[horizontal ? kScrollX : kScrollY] != offset)
      host_.scrolled(host_.user, slot, horizontal ? offset : doubles(slot)[kScrollX],
                    horizontal ? doubles(slot)[kScrollY] : offset, horizontal ? velocity : 0,
                    horizontal ? 0 : velocity, time, PEACH_SCROLL_USER);
  }
  if (nested.protocol) {
    const auto reply = dispatch_nested(nested.slots.front(), PEACH_NESTED_SCROLL,
        nested.non_touch ? PEACH_NESTED_NON_TOUCH : PEACH_NESTED_TOUCH, unconsumed, delta - unconsumed);
    if (!nested.live || nested_status_ != PEACH_OK) return;
    const double remaining = unconsumed - (horizontal ? reply.consumed_x : reply.consumed_y);
    if (nested.non_touch && remaining != 0) nested.motion.scroll_to(nested.motion.offset(), false);
  } else if (total != nested.motion.offset()) nested.motion.rebase(total);
  nested.last_offset = nested.motion.offset();
}

std::vector<int> PointerArena::recognizers_on(const std::vector<int>& path, bool hover) const {
  std::vector<int> tags;
  const bool own_tap = !own_taps_.empty() && !path.empty() && own_taps_.contains(path.front());
  for (const int slot : path)
    if (const auto found = attached_.find(slot); found != attached_.end())
      for (const int tag : found->second) {
        const gesture::Config* c = recognizers_.config(tag);
        if (c && (c->kind == gesture::Kind::kHover) == hover && !(own_tap && c->kind == gesture::Kind::kTap))
          tags.push_back(tag);
      }
  return tags;
}

int PointerArena::tap_target(int hit) const {
  for (const int slot : hit_path(-1, hit, 0, 0).path) {
    const auto found = attached_.find(slot);
    if (found == attached_.end()) continue;
    for (const int tag : found->second) {
      const auto* config = recognizers_.config(tag);
      if (config && config->enabled && config->kind == gesture::Kind::kTap) return slot;
    }
  }
  return hit;
}

bool PointerArena::follows_content_touch(int tag) const {
  const auto* config = recognizers_.config(tag);
  return config && config->kind == gesture::Kind::kManual && config->manual_activation;
}

// contacts_ holds the pointers down after this change
void PointerArena::feed(gesture::Phase phase, const std::vector<Contact>& changed, double time, ScrollClaim claim,
                        int claim_slot) {
  const auto candidates_for = [&](const Contact& contact) {
    auto candidates = recognizers_on(contact.path);
    if (contact.delays_content_touches)
      std::erase_if(candidates, [&](int tag) { return follows_content_touch(tag); });
    if (claim == ScrollClaim::kCss) {
      std::erase_if(candidates, [&](int tag) { return simultaneous_with_scroll(tag, claim_slot); });
      return candidates;
    }
    if (contact.scroll_claim == ScrollClaim::kCss) {
      std::erase_if(candidates, [&](int tag) { return !simultaneous_with_scroll(tag, contact.scroll_claim_slot); });
      return candidates;
    }
    if (claim == ScrollClaim::kNative || contact.scroll_claim == ScrollClaim::kNative) {
      const int scroll_slot = claim == ScrollClaim::kNative ? claim_slot : contact.scroll_claim_slot;
      std::erase_if(candidates, [&](int tag) {
        if (simultaneous_with_scroll(tag, scroll_slot)) return claim == ScrollClaim::kNative;
        const auto kind = recognizers_.config(tag)->kind;
        const bool press = kind == gesture::Kind::kTap || kind == gesture::Kind::kLongPress || kind == gesture::Kind::kManual;
        return claim == ScrollClaim::kNative ? !press || contact.scroll_claim != ScrollClaim::kNone : press;
      });
    }
    return candidates;
  };
  gesture::PointerEvent event;
  event.x = changed.front().x;
  event.y = changed.front().y;
  event.time = time;
  std::vector<int> tags;
  std::vector<gesture::PointerTarget> targets;
  const bool native_scroll_claimed = claimed_ >= 0 && !css_scroll_container(claimed_);
  for (const Contact& contact : changed) {
    event.changed_touches.push_back({static_cast<int>(contact.id), contact.x, contact.y});
    auto candidates = candidates_for(contact);
    for (const int tag : candidates) include(tags, tag);
    const bool claimed = (native_scroll_claimed && std::ranges::find(contact.path, claimed_) != contact.path.end()) ||
                         (stopped_ && down_ && contact.id == pointer_);
    targets.push_back({static_cast<int>(contact.id), std::move(candidates), claimed});
  }
  event.changed = event.changed_touches.front();
  for (const Contact& down : contacts_) {
    const bool keep_css = down.scroll_claim == ScrollClaim::kCss && claim == ScrollClaim::kNone &&
                          !candidates_for(down).empty();
    if ((down.scroll_claim != ScrollClaim::kCss || keep_css) &&
        (claim != ScrollClaim::kNative || down.scroll_claim == ScrollClaim::kNone))
      event.touches.push_back({static_cast<int>(down.id), down.x, down.y});
  }
  const auto notify = [&] {
    if (!host_.gesture_pointers) return;
    for (const int tag : tags) {
      std::vector<peach_pointer_point> points;
      const auto accepts = [&](const Contact& contact) {
        const auto candidates = candidates_for(contact);
        return std::find(candidates.begin(), candidates.end(), tag) != candidates.end();
      };
      for (const Contact& contact : changed)
        if (accepts(contact)) points.push_back({contact.id, 0, contact.x, contact.y});
      for (const Contact& contact : contacts_)
        if (accepts(contact) && std::none_of(changed.begin(), changed.end(), [&](const Contact& value) { return value.id == contact.id; }))
          points.push_back({contact.id, 1, contact.x, contact.y});
      for (const Stream& stream : streams_)
        if (stream.began && !stream.done &&
            std::ranges::find(stream.content_recognizers, tag) != stream.content_recognizers.end())
          points.push_back({stream.pointer, 1, stream.x, stream.y});
      host_.gesture_pointers(host_.user, tag, static_cast<peach_pointer_phase>(phase), points.data(), points.size(), time, false);
    }
  };
  if (phase == gesture::Phase::kMove) notify();
  recognizers_.pointer(tags, phase, event, false, targets);
  if (phase != gesture::Phase::kMove) notify();
}

void PointerArena::feed_content_touch(const Stream& stream, peach_touch_phase phase, double x, double y, double time) {
  if (stream.content_recognizers.empty()) return;
  const auto tags = stream.content_recognizers;
  const uint32_t pointer = stream.pointer;
  const auto pointer_phase = static_cast<peach_pointer_phase>(phase);
  gesture::PointerEvent event;
  event.x = x;
  event.y = y;
  event.time = std::max(time_, time);
  event.changed = {static_cast<int>(pointer), x, y};
  event.changed_touches.push_back(event.changed);
  if (phase != PEACH_TOUCH_ENDED && phase != PEACH_TOUCH_CANCELLED) event.touches.push_back(event.changed);
  for (const Contact& contact : contacts_)
    if (contact.id != pointer && !contact.delays_content_touches && contact.scroll_claim != ScrollClaim::kCss)
      event.touches.push_back({static_cast<int>(contact.id), contact.x, contact.y});
  for (const Stream& other : streams_)
    if (other.pointer != pointer && other.began && !other.done && !other.content_recognizers.empty())
      event.touches.push_back({static_cast<int>(other.pointer), other.x, other.y});
  const auto notify = [&] {
    if (!host_.gesture_pointers) return;
    for (const int tag : tags) {
      std::vector<peach_pointer_point> points{{pointer, 0, x, y}};
      for (const Contact& contact : contacts_) {
        if (contact.id == pointer || contact.delays_content_touches || contact.scroll_claim == ScrollClaim::kCss)
          continue;
        const auto candidates = recognizers_on(contact.path);
        if (std::ranges::find(candidates, tag) != candidates.end()) points.push_back({contact.id, 1, contact.x, contact.y});
      }
      for (const Stream& other : streams_)
        if (other.pointer != pointer && other.began && !other.done &&
            std::ranges::find(other.content_recognizers, tag) != other.content_recognizers.end())
          points.push_back({other.pointer, 1, other.x, other.y});
      host_.gesture_pointers(host_.user, tag, pointer_phase, points.data(), points.size(), event.time, true);
    }
  };
  if (phase == PEACH_TOUCH_MOVED) notify();
  recognizers_.pointer(tags, static_cast<gesture::Phase>(phase), event, false);
  if (phase != PEACH_TOUCH_MOVED) notify();
}

void PointerArena::emitted(gesture::Event event) {
  for (Stream& stream : streams_) {
    if (std::ranges::find(stream.recognizers, event.recognizer) == stream.recognizers.end()) continue;
    if (event.source != gesture::Source::kWheel) event.source = stream.source;
    if (stream.done) continue;
    if (event.state == gesture::kBegan) {
      include(stream.undecided, event.recognizer);
    } else {
      std::erase(stream.undecided, event.recognizer);
      if (event.state == gesture::kActive || (event.state == gesture::kEnded && event.old_state != gesture::kBegan))
        include(stream.recognized, event.recognizer);
    }
  }
  const int slot = owner(event.recognizer);
  if (slot < 0) return;
  const auto* config = recognizers_.config(event.recognizer);
  if (config && config->after_content_touch && event.state == gesture::kEnded) {
    for (Stream& stream : streams_) {
      if (stream.done || !stream.native_view_touches || !stream.delays_content_touches ||
          stream.observer < 0)
        continue;
      const bool down = std::ranges::any_of(contacts_, [&](const Contact& contact) {
        return contact.id == stream.pointer;
      });
      if (down) continue;
      if (std::ranges::find(stream.recognizers, event.recognizer) != stream.recognizers.end()) {
        stream.after_touch.push_back({slot, event});
        return;
      }
    }
  }
  host_.gesture(host_.user, slot, event);
}

// uikit's touch delivery defaults under ios; android always cancels the
// native touch when a recognizer activates and never delays it
bool PointerArena::cancels(int tag) const {
  const gesture::Config* c = recognizers_.config(tag);
  return !recognizers_.target_actions(tag) && (!c || c->cancels_touches_in_view != gesture::Toggle::kOff);
}
bool PointerArena::delays_began(int tag) const {
  const gesture::Config* c = recognizers_.config(tag);
  return !recognizers_.target_actions(tag) && c && c->delays_touches_began == gesture::Toggle::kOn;
}
bool PointerArena::delays_ended(int tag) const {
  const gesture::Config* c = recognizers_.config(tag);
  if (recognizers_.target_actions(tag) || !c) return false;
  if (c->delays_touches_ended != gesture::Toggle::kDefault) {
    return c->delays_touches_ended == gesture::Toggle::kOn;
  }
  // rngh's RNManualRecognizer leaves possible only when driven by the app.
  return personality_ == PEACH_PERSONALITY_IOS &&
         !(c->contract == gesture::Contract::kGestureHandler && c->kind == gesture::Kind::kManual);
}

void PointerArena::deliver(Stream& stream, peach_touch_phase phase, double x, double y, double time) {
  if (phase == PEACH_TOUCH_BEGAN) stream.began = true;
  if (phase == PEACH_TOUCH_ENDED || phase == PEACH_TOUCH_CANCELLED) stream.done = true;
  if (stream.observer >= 0) {
    gesture::Frame frame;
    frame_of(stream.observer, frame);
    host_.touched(host_.user, stream.observer, phase, stream.pointer, x, y, x - frame.left, y - frame.top, time);
  }
  feed_content_touch(stream, phase, x, y, time);
  if (phase == PEACH_TOUCH_ENDED && !stream.after_touch.empty()) {
    auto held = std::move(stream.after_touch);
    stream.after_touch.clear();
    for (const auto& item : held)
      if (owner(item.event.recognizer) == item.slot) host_.gesture(host_.user, item.slot, item.event);
  } else if (phase == PEACH_TOUCH_CANCELLED) {
    stream.after_touch.clear();
  }
}

void PointerArena::touch(Stream& stream, peach_touch_phase phase, double x, double y, double time) {
  stream.x = x;
  stream.y = y;
  if (!stream.done) stream.held.push_back({phase, x, y, time});
}

// a touch the observer began gets a cancel; one it never saw just ends
void PointerArena::cancel_touch(Stream& stream, double time) {
  stream.held.clear();
  stream.after_touch.clear();
  if (stream.began && !stream.done) deliver(stream, PEACH_TOUCH_CANCELLED, stream.x, stream.y, time);
  else stream.done = true;
}

// delivers each stream's held phases as far as its recognizers allow:
// delaysTouchesBegan holds every phase while such a recognizer is undecided,
// delaysTouchesEnded holds the end; a recognizer that recognizes cancels the
// touch when it cancelsTouchesInView, and discards touches it delayed
void PointerArena::settle(double time) {
  const auto any = [](const std::vector<int>& tags, auto&& test) { return std::any_of(tags.begin(), tags.end(), test); };
  for (Stream& stream : streams_) {
    if (stream.done || stream.native_view_touches) continue;
    if (any(stream.recognized, [this](int tag) { return cancels(tag); })) {
      cancel_touch(stream, time);
      continue;
    }
    if (!stream.began && any(stream.recognized, [this](int tag) { return delays_began(tag); })) {
      stream.held.clear();
      stream.done = true;
      continue;
    }
    const bool hold_began = any(stream.undecided, [this](int tag) { return delays_began(tag); });
    const bool hold_ended = hold_began || any(stream.undecided, [this](int tag) { return delays_ended(tag); });
    size_t sent = 0;
    for (; sent < stream.held.size() && !stream.done; ++sent) {
      const Held& held = stream.held[sent];
      if (held.phase == PEACH_TOUCH_ENDED ? hold_ended : hold_began) break;
      deliver(stream, held.phase, held.x, held.y, held.time);
    }
    stream.held.erase(stream.held.begin(), stream.held.begin() + static_cast<std::ptrdiff_t>(sent));
  }
  std::erase_if(streams_, [](const Stream& stream) { return stream.done && !stream.live; });
}

PointerArena::Stream* PointerArena::stream(uint32_t pointer) {
  for (Stream& s : streams_)
    if (s.live && s.pointer == pointer) return &s;
  return nullptr;
}

bool PointerArena::view_touch(uint32_t pointer, peach_touch_phase phase, double x, double y, double time) {
  const auto delivery = std::find_if(streams_.begin(), streams_.end(), [pointer](const Stream& stream) {
    return stream.pointer == pointer && stream.native_view_touches && !stream.done;
  });
  if (delivery == streams_.end()) return false;
  const bool began_content_gesture = phase == PEACH_TOUCH_BEGAN && !delivery->began &&
    !delivery->content_recognizers.empty();
  delivery->x = x;
  delivery->y = y;
  if (phase == PEACH_TOUCH_CANCELLED) cancel_touch(*delivery, time);
  else if ((phase == PEACH_TOUCH_BEGAN) != delivery->began) deliver(*delivery, phase, x, y, time);
  std::erase_if(streams_, [pointer](const Stream& stream) {
    return stream.pointer == pointer && stream.done && !stream.live;
  });
  return began_content_gesture;
}

peach_status PointerArena::pointers(int root, peach_pointer_phase phase, const peach_pointer_point* points,
                                    size_t count, double time, const int* hits, bool native_view_touches,
                                    const uint8_t* delays_content_touches, gesture::Source source) {
  nested_status_ = PEACH_OK;
  for (size_t i = 0; i < count; i++) {
    const auto& point = points[i];
    const bool live = std::any_of(contacts_.begin(), contacts_.end(), [&](const Contact& contact) {
      return contact.id == point.pointer;
    });
    if (point.stationary ? !live : phase == PEACH_POINTER_DOWN && live) return PEACH_E_STATE;
  }
  time_ = time;
  for (size_t i = 0; i < count; i++) {
    const auto& point = points[i];
    if (!point.stationary) continue;
    for (Contact& contact : contacts_)
      if (contact.id == point.pointer) {
        contact.x = point.x;
        contact.y = point.y;
      }
    if (Stream* s = stream(point.pointer)) {
      s->x = point.x;
      s->y = point.y;
    }
  }
  std::vector<Contact> changed;
  changed.reserve(count);
  if (phase == PEACH_POINTER_DOWN) {
    for (size_t i = 0; i < count; i++) {
      const auto& point = points[i];
      if (point.stationary) continue;
      if (native_view_touches) {
        for (Stream& old : streams_) {
          if (!old.live && !old.done && old.native_view_touches &&
              (contacts_.empty() || old.pointer == point.pointer))
            cancel_touch(old, time);
        }
        std::erase_if(streams_, [](const Stream& stream) { return stream.done && !stream.live; });
      }
      const int target = hits ? hits[i] : host_.hit(host_.user, root, point.x, point.y);
      Hit hit = hit_path(root, target, point.x, point.y);
      if (!down_) {
        down_ = true;
        pointer_ = point.pointer;
        chain_ = std::move(hit.scrolls);
        for (const int slot : chain_) end_timed(slot, time);
        claimed_ = -1;
        active_nested_ = -1;
        down_x_ = point.x;
        down_y_ = point.y;
        down_time_ = time;
        stopped_ = false;
        for (const int slot : chain_) {
          stopped_ |= stop_nested(slot);
          configure(slot);
          auto& g = gesture(slot);
          double offset = doubles(slot)[props(slot).horizontal ? kScrollX : kScrollY];
          g.synchronize_offset(offset);
          stopped_ |= g.animating();
          g.touch_down(time);
          g.begin(point.x, point.y, time);
          animating_.erase(slot);
        }
        protocol_target_ = -1;
        if (personality_ == PEACH_PERSONALITY_ANDROID && !chain_.empty() &&
            props(chain_.front()).nested_scroll_enabled) {
          const int target = chain_.front();
          if (dispatch_nested(target, PEACH_NESTED_START, PEACH_NESTED_TOUCH).handled)
            protocol_target_ = target;
        }
      }
      Stream stream;
      stream.pointer = point.pointer;
      stream.source = source;
      stream.live = true;
      stream.native_view_touches = native_view_touches;
      for (const int slot : hit.path)
        if (host_.observes_touch(host_.user, slot)) {
          stream.observer = slot;
          break;
        }
      stream.in_slop = stream.observer >= 0 && host_.holds_touch_slop && host_.holds_touch_slop(host_.user, stream.observer);
      stream.start_x = point.x;
      stream.start_y = point.y;
      stream.recognizers = recognizers_on(hit.path);
      const bool delays = delays_content_touches && (delays_content_touches[i] & 1);
      stream.delays_content_touches = delays;
      if (delays)
        for (const int tag : stream.recognizers)
          if (follows_content_touch(tag)) stream.content_recognizers.push_back(tag);
      stream.done = native_view_touches && stream.observer < 0 && stream.content_recognizers.empty();
      for (const int tag : stream.recognizers)
        if (recognizers_.visible(tag) == gesture::kBegan) include(stream.undecided, tag);
      streams_.push_back(std::move(stream));
      const auto action = effective_touch_action(hit.path);
      std::vector<ScrollStart> scroll_starts;
      if (host_.scroll_offset) {
        for (const int slot : hit.path) {
          double sx = 0, sy = 0;
          if (host_.scroll_offset(host_.user, slot, sx, sy)) scroll_starts.push_back({slot, sx, sy});
        }
      }
      contacts_.push_back({point.pointer, point.x, point.y, std::move(hit.path), std::move(scroll_starts),
                           action, ScrollClaim::kNone, -1, delays});
      changed.push_back(contacts_.back());
    }
  } else {
    for (size_t i = 0; i < count; i++) {
      const auto& point = points[i];
      if (point.stationary) continue;
      const auto found = std::find_if(contacts_.begin(), contacts_.end(), [&](const Contact& c) {
        return c.id == point.pointer;
      });
      if (found == contacts_.end()) continue;
      found->x = point.x;
      found->y = point.y;
      changed.push_back(*found);
      if (phase != PEACH_POINTER_MOVE) contacts_.erase(found);
    }
  }
  if (changed.empty()) return PEACH_OK;
  const auto primary = std::find_if(changed.begin(), changed.end(), [&](const Contact& c) {
    return down_ && c.id == pointer_;
  });
  if (primary != changed.end()) {
    if (phase == PEACH_POINTER_MOVE) {
      if (active_nested_ >= 0) {
        const auto nested = nested_[active_nested_];
        configure_nested(*nested);
        nested->motion.move(primary->x, primary->y, time, time);
        publish_nested(*nested, time);
      } else if (claimed_ >= 0) {
        gesture(claimed_).move(primary->x, primary->y, time, time);
        publish(claimed_, time);
      } else {
        const uint8_t direction = touch_action::pan_direction(primary->x - down_x_, primary->y - down_y_);
        const bool horizontal_move = (direction & touch_action::kPanX) != 0;
        for (size_t i = 0; i < chain_.size(); i++) {
          const int slot = chain_[i];
          auto& motion = gesture(slot);
          if (props(slot).horizontal != horizontal_move && host_.scrolls_both_axes &&
              host_.scrolls_both_axes(host_.user, slot)) {
            props_[slot].horizontal = horizontal_move;
            configure(slot);
            motion.synchronize_offset(doubles(slot)[horizontal_move ? kScrollX : kScrollY]);
            motion.begin(down_x_, down_y_, down_time_);
            animating_.erase(slot);
          }
          const double initial_offset = motion.offset();
          const bool horizontal = props(slot).horizontal;
          const bool css = css_scroll_container(slot);
          if (css) {
            if (horizontal != horizontal_move) continue;
            const auto range = scroll_range(slot, horizontal);
            const bool toward_end = direction & (touch_action::kPanRight | touch_action::kPanDown);
            if (toward_end ? initial_offset >= range.max : initial_offset <= range.min) continue;
          }
          const bool ancestor = std::any_of(chain_.begin() + static_cast<std::ptrdiff_t>(i) + 1, chain_.end(),
                                            [&](int outer) { return props(outer).horizontal == horizontal; });
          if (!motion.move(primary->x, primary->y, time, time, ancestor)) continue;
          // the first motion past slop starts the pan; a direction touch-action
          // leaves out drops the whole gesture's scrolling
          if (!(primary->touch_action & direction)) {
            for (const int other : chain_) gesture(other).cancel(time);
            if (protocol_target_ >= 0) dispatch_nested(protocol_target_, PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
            protocol_target_ = -1;
            chain_.clear();
            break;
          }
          claimed_ = slot;
          if (css) {
            cancel_scroll_touches(slot, time, primary->id);
            primary->scroll_claim = ScrollClaim::kCss;
            primary->scroll_claim_slot = slot;
          }
          if (protocol_target_ >= 0 && protocol_target_ != slot) {
            dispatch_nested(protocol_target_, PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
            protocol_target_ = -1;
          }
          if (!begin_nested(slot, initial_offset, primary->x, primary->y, time)) publish(slot, time);
          break;
        }
      }
    } else if (phase != PEACH_POINTER_DOWN) {
      if (active_nested_ >= 0) {
        const auto nested = nested_[active_nested_];
        if (phase == PEACH_POINTER_UP) nested->motion.end(time, time);
        else nested->motion.cancel(time);
        if (nested->protocol && phase == PEACH_POINTER_UP && nested->motion.velocity() != 0) {
          const int target = nested->slots.front();
          const double velocity = nested->motion.velocity();
          const auto pre = dispatch_nested(target, PEACH_NESTED_PRE_FLING, PEACH_NESTED_TOUCH, velocity);
          if (nested->live && !pre.handled && nested_status_ == PEACH_OK) {
            dispatch_nested(target, PEACH_NESTED_FLING, PEACH_NESTED_TOUCH, velocity, 0, true);
          } else nested->motion.scroll_to(nested->motion.offset(), false);
        } else if (nested->protocol) nested->motion.scroll_to(nested->motion.offset(), false);
        if (nested->live) publish_nested(*nested, time);
        if (nested->protocol && nested->live) {
          if (nested->live && nested->motion.animating() && nested_status_ == PEACH_OK) {
            nested->non_touch = true;
            dispatch_nested(nested->slots.front(), PEACH_NESTED_START, PEACH_NESTED_NON_TOUCH);
          }
          if (nested->live) dispatch_nested(nested->slots.front(), PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
          protocol_target_ = -1;
        }
      }
      for (const int slot : chain_) {
        auto& motion = gesture(slot);
        const bool ownsScroll = active_nested_ < 0 && (claimed_ < 0 || slot == claimed_);
        if (ownsScroll && phase == PEACH_POINTER_UP) {
          if (motion.end(time, time) && !motion.animating()) settle_scroll(slot, motion);
        } else motion.cancel(time);
        if (motion.animating()) animating_.insert(slot);
        else animating_.erase(slot);
        if (ownsScroll) publish(slot, time);
      }
    }
  }
  feed(static_cast<gesture::Phase>(phase), changed, time);
  for (const Contact& contact : changed) {
    if (Stream* s = stream(contact.id)) {
      const bool terminal = phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL;
      s->live = !terminal;
      // the same bound a DOM tap fails past
      const double slop = gesture::touchSlop(personality_ == PEACH_PERSONALITY_ANDROID);
      if (s->in_slop && !terminal && phase != PEACH_POINTER_DOWN &&
          std::hypot(contact.x - s->start_x, contact.y - s->start_y) > slop)
        s->in_slop = false;
      if (!s->native_view_touches)
        touch(*s,
              phase == PEACH_POINTER_DOWN ? PEACH_TOUCH_BEGAN
              : terminal                  ? PEACH_TOUCH_ENDED
              : s->in_slop                ? PEACH_TOUCH_MOVED_IN_SLOP
                                          : PEACH_TOUCH_MOVED,
              contact.x, contact.y, time);
      else {
        s->x = contact.x;
        s->y = contact.y;
      }
      const bool claimed = !s->native_view_touches && contact.id == pointer_ &&
                           (stopped_ || (phase != PEACH_POINTER_DOWN && claimed_ >= 0));
      if (phase == PEACH_POINTER_CANCEL || (claimed && !s->scrolled)) cancel_touch(*s, time);
    }
  }
  if (primary != changed.end() && (phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL)) {
    if (protocol_target_ >= 0) dispatch_nested(protocol_target_, PEACH_NESTED_STOP, PEACH_NESTED_TOUCH);
    protocol_target_ = -1;
    down_ = stopped_ = false;
    chain_.clear();
    claimed_ = -1;
    active_nested_ = -1;
  }
  settle(time);
  return nested_status_;
}

peach_status PointerArena::frame(double now) {
  nested_status_ = PEACH_OK;
  time_ = now;
  recognizers_.advance(now);
  settle(now);
  const auto running = nested_;
  for (const auto& nested : running) {
    if (!nested->live) continue;
    if (nested->motion.animating()) {
      configure_nested(*nested);
      nested->motion.frame(now);
      publish_nested(*nested, now);
    }
    if (!nested->live) continue;
    const auto found = std::find(nested_.begin(), nested_.end(), nested);
    const size_t index = found - nested_.begin();
    if (active_nested_ != static_cast<int>(index) && !nested->motion.animating()) erase_nested(index);
  }
  const auto timed = timed_;
  for (const auto& [slot, scroll] : timed) {
    if (std::isnan(scroll.start)) {
      timed_[slot].start = now;
      continue;
    }
    const double elapsed = now - scroll.start;
    const auto at = [&](double from, double to) {
      return scroll::sample_timed_scroll(from, to, kTimedScrollMs, elapsed, scroll::TimedCurve::ios_set_content_offset);
    };
    timed_.erase(slot);
    advancing_timed_slot_ = slot;
    advancing_timed_interrupted_ = false;
    advancing_timed_step_ = true;
    scroll_to(slot, at(scroll.from_x, scroll.x), at(scroll.from_y, scroll.y), false, now);
    const bool interrupted = advancing_timed_interrupted_;
    advancing_timed_slot_ = -1;
    advancing_timed_interrupted_ = false;
    advancing_timed_step_ = false;
    if (!interrupted) {
      if (elapsed < kTimedScrollMs) timed_[slot] = scroll;
      else if (host_.scroll_animation_ended) host_.scroll_animation_ended(host_.user, slot, now);
    }
  }
  for (auto it = animating_.begin(); it != animating_.end();) {
    const int slot = *it;
    configure(slot);
    const auto found = gestures_.find(slot);
    if (found == gestures_.end()) {
      it = animating_.erase(it);
      continue;
    }
    auto& motion = found->second;
    if (motion.frame(now)) ++it;
    else {
      it = animating_.erase(it);
      settle_scroll(slot, motion);
    }
    publish(slot, now);
  }
  return nested_status_;
}

double PointerArena::next_frame(double now) const {
  for (const auto& nested : nested_) if (nested->motion.animating()) return now;
  if (!animating_.empty() || !timed_.empty()) return now;
  return recognizers_.next_deadline();
}

}  // namespace peach::input

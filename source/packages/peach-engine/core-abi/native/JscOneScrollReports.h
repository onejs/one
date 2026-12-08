#pragma once

#include "JscEventObjects.h"
#include <algorithm>
#include <unordered_set>
#include <utility>

namespace peach::jsc {

class OneScrollReports {
  struct Layout {
    peach_node child = 0;
    JSObjectRef viewport = nullptr;
    JSObjectRef content = nullptr;
    JSObjectRef callback = nullptr;
    double contentWidth = 0, contentHeight = 0;
  };

  const Layout* get(peach_node node) const {
    const auto found = layouts_.find(node);
    return found == layouts_.end() ? nullptr : &found->second;
  }

public:
  void bind(JSContextRef context, peach_node node, peach_node child) {
    auto [found, added] = layouts_.try_emplace(node);
    auto& layout = found->second;
    if (added) {
      replace(context, layout.viewport, 0, 0);
      replace(context, layout.content, 0, 0);
    } else if (layout.child == child) return;
    else owners_.erase(layout.child);
    layout.child = child;
    owners_[child] = node;
  }

  void unbind(JSContextRef context, peach_node node) {
    const auto found = layouts_.find(node);
    if (found == layouts_.end()) return;
    const auto& layout = found->second;
    owners_.erase(layout.child);
    JSValueUnprotect(context, layout.viewport);
    JSValueUnprotect(context, layout.content);
    if (layout.callback) JSValueUnprotect(context, layout.callback);
    active_.erase(node);
    layouts_.erase(found);
  }

  JSValueRef observe(JSContextRef context, size_t count, const JSValueRef* args, JSValueRef* exception) {
    const auto callback = count == 3 && JSValueIsObject(context, args[2])
        ? JSValueToObject(context, args[2], exception) : nullptr;
    const peach_node node = count == 3 ? JSValueToUInt64(context, args[1], exception) : 0;
    if (*exception) return JSValueMakeUndefined(context);
    if (!node || (callback ? !JSObjectIsFunction(context, callback) : !JSValueIsNull(context, args[2]))) {
      *exception = JSValueMakeString(context, eventName<"scroll report requires a node and callback or null">());
    } else if (auto found = layouts_.find(node); found != layouts_.end()) {
      auto& current = found->second.callback;
      if (current != callback) {
        if (callback) JSValueProtect(context, callback);
        if (current) JSValueUnprotect(context, current);
        current = callback;
        if (!callback) active_.erase(node);
      }
    }
    return JSValueMakeUndefined(context);
  }

  template <class Encode>
  JSObjectRef encode(JSContextRef context, const peach_event& event, const Encode& raw,
                     bool& compact, bool routed) {
    if (routed && event.type == PEACH_EVENT_SCROLL)
      if (const auto* layout = get(event.node); layout && layout->callback) {
        const auto report = make(context, event, *layout);
        compact = report != nullptr;
        return report;
      }
    const auto record = raw(event);
    if (record && event.type == PEACH_EVENT_FRAME_CHANGED) frame(context, event, record);
    return record;
  }

  void deliver(JSContextRef context, const AppleEventRoutes::Part& part, JSValueRef* exception) {
    const auto* layout = get(part.scroll);
    if (!layout || !layout->callback) return;
    if (part.phase == PEACH_SCROLL_DRAG_BEGAN || part.phase == PEACH_SCROLL_MOMENTUM_BEGAN)
      active_.insert(part.scroll);
    else if (part.phase == PEACH_SCROLL_DRAG_ENDED || part.phase == PEACH_SCROLL_MOMENTUM_ENDED)
      active_.erase(part.scroll);
    const bool previous = std::exchange(moving_, part.phase == PEACH_SCROLL_MOVED);
    const JSValueRef argument = part.value;
    JSObjectCallAsFunction(context, layout->callback, nullptr, 1, &argument, exception);
    moving_ = previous;
  }

  bool interacting() const { return moving_ || !active_.empty(); }
  void resetInteraction() { active_.clear(); }

  void clear(JSContextRef context) {
    while (!layouts_.empty()) unbind(context, layouts_.begin()->first);
  }

private:
  void frame(JSContextRef context, const peach_event& event, JSObjectRef record) {
    const auto& box = event.data.frame;
    const auto root = layouts_.find(event.node);
    JSObjectRef size;
    if (root != layouts_.end()) {
      replace(context, root->second.viewport, box.width, box.height);
      size = root->second.viewport;
    } else {
      const auto content = owners_.find(event.node);
      if (content == owners_.end()) return;
      auto& layout = layouts_.at(content->second);
      if (layout.contentWidth != box.width || layout.contentHeight != box.height) {
        layout.contentWidth = box.width;
        layout.contentHeight = box.height;
        replace(context, layout.content, box.width, box.height);
      }
      size = layout.content;
    }
    setEventProperty(context, record, eventName<"size">(), size);
  }

  static JSObjectRef make(JSContextRef context, const peach_event& event, const Layout& layout) {
    static const JSStringRef phases[] = {
      eventName<"scroll">(), eventName<"drag-start">(), eventName<"drag-end">(),
      eventName<"momentum-start">(), eventName<"momentum-end">(), eventName<"scroll-to-top">(),
    };
    const auto& scroll = event.data.scroll;
    if (static_cast<unsigned>(scroll.phase) >= std::size(phases)) return nullptr;
    const auto report = JSObjectMake(context, nullptr, nullptr);
    setEventProperty(context, report, eventName<"phase">(), JSValueMakeString(context, phases[scroll.phase]));
    setEventProperty(context, report, eventName<"userInitiated">(), JSValueMakeBoolean(context, scroll.source == PEACH_SCROLL_USER));
    setEventProperty(context, report, eventName<"offset">(), eventPair(context, scroll.x, scroll.y));
    setEventProperty(context, report, eventName<"velocity">(), eventPair(context, scroll.velocity_x, scroll.velocity_y));
    setEventProperty(context, report, eventName<"viewport">(), layout.viewport);
    setEventProperty(context, report, eventName<"content">(), layout.content);
    setEventProperty(context, report, eventName<"followingEnd">(), JSValueMakeBoolean(context, scroll.following_end));
    return report;
  }
  static void replace(JSContextRef context, JSObjectRef& size, double width, double height) {
    const auto previous = size;
    size = JSObjectMake(context, nullptr, nullptr);
    JSValueProtect(context, size);
    setEventProperty(context, size, eventName<"width">(), JSValueMakeNumber(context, width));
    setEventProperty(context, size, eventName<"height">(), JSValueMakeNumber(context, height));
    if (previous) JSValueUnprotect(context, previous);
  }

  std::unordered_set<peach_node> active_;
  bool moving_ = false;
  std::unordered_map<peach_node, Layout> layouts_;
  std::unordered_map<peach_node, peach_node> owners_;
};


inline JSValueRef deliverScrollRoutes(JSContextRef context, const FrameEventCallbacks& callbacks,
    JSObjectRef dispatch, ObserverDelivery& observers, OneScrollReports& reports,
    const AppleEventRoutes& routes, JSObjectRef work, size_t delivered, JSValueRef& exception) {
  const auto root = [&](JSObjectRef events, JSStringRef stage = nullptr) {
    const JSValueRef arguments[]{events, work, stage ? JSValueMakeString(context, stage) : nullptr};
    return JSObjectCallAsFunction(context, dispatch, nullptr, stage ? 3 : 2, arguments, &exception);
  };
  if (routes.parts.size() == 1 && !routes.parts.front().scroll) {
    if (routes.parts.front().appState) reports.resetInteraction();
    return root(routes.parts.front().value);
  }
  for (const auto& part : routes.parts) {
    if (part.scroll) reports.deliver(context, part, &exception);
    else {
      if (part.appState) reports.resetInteraction();
      root(part.value, eventName<"events">());
    }
    if (exception) return nullptr;
  }
  if (observers.pending()) {
    const auto events = JSObjectMakeArray(context, 0, nullptr, &exception);
    if (exception) return nullptr;
    return root(events, delivered ? eventName<"finish">() : nullptr);
  }
  if (!delivered) return nullptr;
  if (!callbacks.needsFlush() &&
      std::ranges::all_of(routes.parts, [](const auto& part) { return part.scroll != 0; }))
    return JSValueMakeUndefined(context);
  return JSObjectCallAsFunction(context, callbacks.flush, nullptr, 0, nullptr, &exception);
}
}

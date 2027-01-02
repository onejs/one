#pragma once

#include "../../native/core/peach_core_accessibility.h"
#include "../../native/core/peach_core_list.h"
#include "../../native/core/peach_core_controls.h"
#include "../../native/core/peach_core_gesture.h"
#include "../../native/core/peach_core_keyboard.h"
#include "../../native/core/peach_core_text.h"
#include <JavaScriptCore/JavaScript.h>
#include <charconv>
#include <cmath>
#include <iterator>
#include <map>
#include <utility>
#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

namespace peach::jsc {
template <size_t Length>
struct EventName {
  char value[Length];
  constexpr EventName(const char (&name)[Length]) : value{} {
    for (size_t i = 0; i < Length; ++i) value[i] = name[i];
  }
};

template <EventName Name>
inline JSStringRef eventName() {
  static const struct Key {
    JSStringRef value = JSStringCreateWithUTF8CString(Name.value);
    ~Key() { JSStringRelease(value); }
  } key;
  return key.value;
}

inline void setEventProperty(JSContextRef context, JSObjectRef object, JSStringRef key, JSValueRef value) {
  JSObjectSetProperty(context, object, key, value, kJSPropertyAttributeNone, nullptr);
}

inline JSObjectRef eventRect(JSContextRef context, const peach_rect& rect, bool screen = false) {
  const auto value = JSObjectMake(context, nullptr, nullptr);
  setEventProperty(context, value, screen ? eventName<"screenX">() : eventName<"x">(), JSValueMakeNumber(context, rect.x));
  setEventProperty(context, value, screen ? eventName<"screenY">() : eventName<"y">(), JSValueMakeNumber(context, rect.y));
  setEventProperty(context, value, eventName<"width">(), JSValueMakeNumber(context, rect.width));
  setEventProperty(context, value, eventName<"height">(), JSValueMakeNumber(context, rect.height));
  return value;
}

inline JSObjectRef eventPair(JSContextRef context, double x, double y) {
  const auto pair = JSObjectMake(context, nullptr, nullptr);
  setEventProperty(context, pair, eventName<"x">(), JSValueMakeNumber(context, x));
  setEventProperty(context, pair, eventName<"y">(), JSValueMakeNumber(context, y));
  return pair;
}

inline JSValueRef eventHandle(JSContextRef context, uint64_t handle) {
  char digits[21];
  *std::to_chars(digits, digits + 20, handle).ptr = '\0';
  const auto text = JSStringCreateWithUTF8CString(digits);
  const auto value = JSValueMakeString(context, text);
  JSStringRelease(text);
  return value;
}

template<class Invoke>
inline void gesturePointers(JSContextRef context, peach_recognizer handle, peach_pointer_phase phase,
                            const peach_gesture_pointer* points, size_t count, bool contentTouch, Invoke invoke) {
  const auto batch = JSObjectMakeArray(context, 0, nullptr, nullptr);
  JSValueProtect(context, batch);
  for (size_t index = 0; index < count; ++index) {
    const auto& point = points[index];
    const auto item = JSObjectMake(context, nullptr, nullptr);
    setEventProperty(context, item, eventName<"pointer">(), JSValueMakeNumber(context, point.pointer));
    setEventProperty(context, item, eventName<"stationary">(), JSValueMakeBoolean(context, point.stationary));
    setEventProperty(context, item, eventName<"x">(), JSValueMakeNumber(context, point.x));
    setEventProperty(context, item, eventName<"y">(), JSValueMakeNumber(context, point.y));
    setEventProperty(context, item, eventName<"surfaceX">(), JSValueMakeNumber(context, point.surface_x));
    setEventProperty(context, item, eventName<"surfaceY">(), JSValueMakeNumber(context, point.surface_y));
    JSObjectSetPropertyAtIndex(context, batch, index, item, nullptr);
  }
  const JSValueRef args[]{eventHandle(context, handle), JSValueMakeNumber(context, phase), batch,
                          JSValueMakeBoolean(context, contentTouch)};
  invoke("peachGesturePointer", std::size(args), args);
  JSValueUnprotect(context, batch);
}

inline void gestureEventFields(JSContextRef context, JSObjectRef value, const peach_gesture_event& gesture) {
  const auto put = [&](JSStringRef name, double item) {
    setEventProperty(context, value, name, JSValueMakeNumber(context, item));
  };
  put(eventName<"recognizer">(), gesture.recognizer);
  put(eventName<"state">(), gesture.state);
  put(eventName<"oldState">(), gesture.old_state);
  put(eventName<"pointers">(), gesture.pointers);
  put(eventName<"x">(), gesture.x);
  put(eventName<"y">(), gesture.y);
  put(eventName<"surfaceX">(), gesture.surface_x);
  put(eventName<"surfaceY">(), gesture.surface_y);
  put(eventName<"translationX">(), gesture.translation_x);
  put(eventName<"translationY">(), gesture.translation_y);
  put(eventName<"velocityX">(), gesture.velocity_x);
  put(eventName<"velocityY">(), gesture.velocity_y);
  put(eventName<"durationMs">(), gesture.duration_ms);
  put(eventName<"scale">(), gesture.scale);
  put(eventName<"rotation">(), gesture.rotation);
  setEventProperty(context, value, eventName<"pointerInside">(),
                   JSValueMakeBoolean(context, (gesture.pointer_inside & PEACH_GESTURE_POINTER_INSIDE) != 0));
  const uint32_t sourceCode = (gesture.pointer_inside >> PEACH_GESTURE_SOURCE_SHIFT) & 3u;
  const JSStringRef sourceStr = sourceCode == PEACH_GESTURE_SOURCE_WHEEL ? eventName<"wheel">()
                              : sourceCode == PEACH_GESTURE_SOURCE_POINTER ? eventName<"pointer">()
                                                                           : eventName<"touch">();
  setEventProperty(context, value, eventName<"source">(), JSValueMakeString(context, sourceStr));
  const bool hover = sourceCode == PEACH_GESTURE_SOURCE_POINTER;
  if (hover && gesture.hover_hit) put(eventName<"hit">(), gesture.hover_hit);
  put(eventName<"focalX">(), hover ? 0 : gesture.focal_x);
  put(eventName<"focalY">(), gesture.focal_y);
}

inline JSObjectRef eventObject(JSContextRef context, const peach_event& event, double timeOriginMs) {
  if (event.type == PEACH_EVENT_PRESS ||
      (event.type == PEACH_EVENT_TOUCH && static_cast<unsigned>(event.data.touch.phase) > PEACH_TOUCH_MOVED_IN_SLOP) ||
      (event.type == PEACH_EVENT_SCROLL && static_cast<unsigned>(event.data.scroll.phase) > PEACH_SCROLL_TO_TOP) ||
      (event.type == PEACH_EVENT_GESTURE && (event.data.gesture.state > PEACH_GESTURE_ENDED ||
                                           event.data.gesture.old_state > PEACH_GESTURE_ENDED))) return nullptr;
  const auto value = JSObjectMake(context, nullptr, nullptr);
  const auto put = [&](JSStringRef name, double item) {
    setEventProperty(context, value, name, JSValueMakeNumber(context, item));
  };
  put(eventName<"type">(), event.type);
  put(eventName<"surface">(), event.surface);
  put(eventName<"timeMs">(), event.time_ms - timeOriginMs);
  put(eventName<"node">(), event.node);
  switch (event.type) {
    case PEACH_EVENT_TEXT_SELECT:
    case PEACH_EVENT_TEXT_LINK:
    case PEACH_EVENT_CONTROL_STYLE:
      break;
    case PEACH_EVENT_CONTEXT_MENU:
      put(eventName<"surfaceX">(), event.data.context_menu.x);
      put(eventName<"surfaceY">(), event.data.context_menu.y);
      break;
    case PEACH_EVENT_FRAME_CHANGED:
      setEventProperty(context, value, eventName<"frame">(), eventRect(context, event.data.frame));
      break;
    case PEACH_EVENT_TOUCH:
      if (event.data.touch.focus_press) put(eventName<"focusPress">(), event.data.touch.focus_press);
      if (event.data.touch.hit) put(eventName<"hit">(), event.data.touch.hit);
      put(eventName<"phase">(), event.data.touch.phase);
      put(eventName<"pointer">(), event.data.touch.pointer);
      put(eventName<"x">(), event.data.touch.x);
      put(eventName<"y">(), event.data.touch.y);
      put(eventName<"surfaceX">(), event.data.touch.surface_x);
      put(eventName<"surfaceY">(), event.data.touch.surface_y);
      break;
    case PEACH_EVENT_WHEEL:
      put(eventName<"surfaceX">(), event.data.wheel.surface_x);
      put(eventName<"surfaceY">(), event.data.wheel.surface_y);
      put(eventName<"deltaX">(), event.data.wheel.dx);
      put(eventName<"deltaY">(), event.data.wheel.dy);
      put(eventName<"held">(), event.data.wheel.held);
      put(eventName<"offsetX">(), event.data.wheel.offset_x);
      put(eventName<"offsetY">(), event.data.wheel.offset_y);
      break;
    case PEACH_EVENT_SCROLL: {
      const auto& scroll = event.data.scroll;
      put(eventName<"phase">(), scroll.phase);
      setEventProperty(context, value, eventName<"offset">(), eventPair(context, scroll.x, scroll.y));
      setEventProperty(context, value, eventName<"velocity">(), eventPair(context, scroll.velocity_x, scroll.velocity_y));
      put(eventName<"origin">(), scroll.source);
      setEventProperty(context, value, eventName<"followingEnd">(),
                       JSValueMakeBoolean(context, scroll.following_end));
      break;
    }
    case PEACH_EVENT_LIST_RANGE: {
      const auto range = peach_event_list_range(&event);
      put(eventName<"first">(), range.first);
      put(eventName<"end">(), range.end);
      put(eventName<"sequence">(), range.sequence);
      put(eventName<"visibleFirst">(), !range.visible_end ? range.first : range.visible_first);
      put(eventName<"visibleEnd">(), !range.visible_end ? range.end : range.visible_end);
      break;
    }
    case PEACH_EVENT_LIST_PROJECTION:
      put(eventName<"change">(), event.data.list_projection.change);
      put(eventName<"run">(), event.data.list_projection.run);
      setEventProperty(context, value, eventName<"settled">(), JSValueMakeBoolean(context, event.data.list_projection.settled));
      break;
    case PEACH_EVENT_GESTURE:
      gestureEventFields(context, value, event.data.gesture);
      break;
    case PEACH_EVENT_RESOURCE_FAILED:
    case PEACH_EVENT_RESOURCE_LOADED:
      put(eventName<"resource">(), event.data.resource.resource);
      put(eventName<"width">(), event.data.resource.width);
      put(eventName<"height">(), event.data.resource.height);
      break;
    case PEACH_EVENT_TEXT_FAILED: {
      const auto status = peach_event_text_status(&event);
      if (static_cast<unsigned>(status) > PEACH_E_HOST) return nullptr;
      put(eventName<"status">(), status);
      break;
    }
    case PEACH_EVENT_CONTROL: {
      const auto& control = event.data.control;
      put(eventName<"kind">(), control.kind);
      put(eventName<"phase">(), control.phase);
      put(eventName<"flags">(), control.flags);
      put(eventName<"report">(), control.report);
      const auto values = JSObjectMakeArray(context, 0, nullptr, nullptr);
      setEventProperty(context, value, eventName<"values">(), values);
      const bool text = control.flags & PEACH_CONTROL_TEXT;
      if (control.count > (text ? std::size(control.payload.text) : std::size(control.payload.values)))
        return nullptr;
      const auto items = text ? JSObjectMakeArray(context, 0, nullptr, nullptr) : values;
      if (text) setEventProperty(context, value, eventName<"textBytes">(), items);
      for (uint16_t i = 0; i < control.count; ++i) {
        const double item = text ? static_cast<unsigned char>(control.payload.text[i])
                                 : control.payload.values[i];
        JSObjectSetPropertyAtIndex(context, items, i, JSValueMakeNumber(context, item), nullptr);
      }
      break;
    }
    case PEACH_EVENT_ACCESSIBILITY_ACTION:
      put(eventName<"action">(), peach_event_accessibility_action(&event));
      break;
    case PEACH_EVENT_INTERSECTION: {
      const auto& [id, geometry] = event.data.intersection;
      put(eventName<"id">(), id);
      const auto measured = JSObjectMake(context, nullptr, nullptr);
      setEventProperty(context, measured, eventName<"bounds">(), eventRect(context, geometry.bounds));
      setEventProperty(context, measured, eventName<"intersection">(), eventRect(context, geometry.intersection));
      setEventProperty(context, measured, eventName<"root">(), eventRect(context, geometry.root));
      setEventProperty(context, measured, eventName<"ratio">(), JSValueMakeNumber(context, geometry.ratio));
      setEventProperty(context, measured, eventName<"intersecting">(), JSValueMakeBoolean(context, geometry.intersecting));
      setEventProperty(context, value, eventName<"geometry">(), measured);
      break;
    }
    case PEACH_EVENT_CSS_ANIMATION_FINISHED:
      put(eventName<"id">(), event.data.animation_id);
      break;
    case PEACH_EVENT_CSS_MOTION: {
      const auto& motion = event.data.css_motion;
      put(eventName<"kind">(), motion.kind);
      put(eventName<"elapsed">(), motion.elapsed);
      const auto text = JSStringCreateWithUTF8CString(std::string(motion.name, motion.length).c_str());
      setEventProperty(context, value, eventName<"name">(), JSValueMakeString(context, text));
      JSStringRelease(text);
      break;
    }
    case PEACH_EVENT_RESIZE:
      break;
    case PEACH_EVENT_APP_STATE: {
      uint32_t state;
      __builtin_memcpy(&state, &event.data, sizeof state);
      if (state > PEACH_APP_BACKGROUND) return nullptr;
      put(eventName<"state">(), state);
      break;
    }
    default:
      return nullptr;
  }
  return value;
}

inline void keyboardEvent(JSContextRef context, JSObjectRef callback,
                          const peach_keyboard_event& keyboard, JSValueRef* exception) {
  static const JSStringRef names[]{
      eventName<"keyboardWillShow">(), eventName<"keyboardDidShow">(),
      eventName<"keyboardWillHide">(), eventName<"keyboardDidHide">(),
      eventName<"keyboardWillChangeFrame">(), eventName<"keyboardDidChangeFrame">()};
  static const JSStringRef curves[]{
      eventName<"keyboard">(), eventName<"easeIn">(), eventName<"easeOut">(), eventName<"linear">()};
  if (static_cast<unsigned>(keyboard.phase) >= std::size(names)) return;
  const auto event = JSObjectMake(context, nullptr, nullptr);
  setEventProperty(context, event, eventName<"startCoordinates">(), eventRect(context, keyboard.begin, true));
  setEventProperty(context, event, eventName<"endCoordinates">(), eventRect(context, keyboard.end, true));
  setEventProperty(context, event, eventName<"duration">(), JSValueMakeNumber(context, keyboard.duration_ms));
  setEventProperty(context, event, eventName<"easing">(),
                   JSValueMakeString(context, curves[keyboard.curve < std::size(curves) ? keyboard.curve : 0]));
  setEventProperty(context, event, eventName<"isEventFromThisApp">(), JSValueMakeBoolean(context, keyboard.local));
  const JSValueRef args[]{JSValueMakeString(context, names[keyboard.phase]), event};
  JSObjectCallAsFunction(context, callback, nullptr, std::size(args), args, exception);
}

class ObserverDelivery {
public:
  enum Kind { resize, intersection };

  void request(JSContextRef context, Kind kind) {
    if (depth_) set(context, kind, true);
  }

  void observe(JSContextRef context, peach_event_type type) {
    if (type == PEACH_EVENT_RESIZE) request(context, resize);
    else if (type == PEACH_EVENT_INTERSECTION) request(context, intersection);
  }

  template<class Dispatch>
  JSValueRef dispatch(JSContextRef context, bool requested, JSValueRef* exception,
                      Dispatch callback) {
    if (!argument_) {
      const JSValueRef clear = JSValueMakeBoolean(context, false);
      const JSValueRef bits[] = {clear, clear};
      argument_ = JSObjectMakeArray(context, std::size(bits), bits, exception);
      if (!argument_) return nullptr;
      JSValueProtect(context, argument_);
    }
    ++depth_;
    if (requested) set(context, resize, true);
    size_t delivered = 0;
    const auto result = callback(argument_, delivered);
    --depth_;
    // keep queued observer work until the root finishes dispatching
    if (!depth_ && result && !*exception) {
      set(context, resize, false);
      if (delivered) set(context, intersection, false);
    }
    return result;
  }

  bool pending() const { return pending_[resize] || pending_[intersection]; }

  void clear(JSContextRef context) {
    if (argument_) JSValueUnprotect(context, std::exchange(argument_, nullptr));
    pending_[resize] = pending_[intersection] = false;
  }

private:
  void set(JSContextRef context, Kind kind, bool requested) {
    if (std::exchange(pending_[kind], requested) != requested)
      JSObjectSetPropertyAtIndex(context, argument_, kind, JSValueMakeBoolean(context, requested), nullptr);
  }

  JSObjectRef argument_ = nullptr;
  unsigned depth_ = 0;
  bool pending_[2] = {};
};

struct FrameEventCallbacks {
  JSObjectRef dispatch = nullptr;
  JSObjectRef keyboard = nullptr;
  JSObjectRef flush = nullptr;
  JSObjectRef urgentWorkState = nullptr;
  const uint8_t* urgentWork = nullptr;

  // zero leaves the existing flush owner in charge (stock or hydrated roots).
  bool needsFlush() const { return !urgentWork || *urgentWork != 1; }

  void clear(JSContextRef context) {
    if (dispatch) JSValueUnprotect(context, dispatch);
    if (keyboard) JSValueUnprotect(context, keyboard);
    if (flush) JSValueUnprotect(context, flush);
    if (urgentWorkState) JSValueUnprotect(context, urgentWorkState);
    dispatch = keyboard = flush = urgentWorkState = nullptr;
    urgentWork = nullptr;
  }

  JSValueRef update(JSContextRef context, size_t count, const JSValueRef* args,
                    JSValueRef* exception, bool shareUrgentWork = false) {
    const auto function = [&](size_t at) -> JSObjectRef {
      if (count != 4 || !JSValueIsObject(context, args[at])) return nullptr;
      const auto value = JSValueToObject(context, args[at], nullptr);
      return value && JSObjectIsFunction(context, value) ? value : nullptr;
    };
    const auto nextDispatch = function(1);
    const auto nextKeyboard = function(2);
    const auto nextFlush = function(3);
    if (nextDispatch && nextKeyboard && nextFlush) {
      JSObjectRef state = nullptr;
      uint8_t* pending = nullptr;
      if (shareUrgentWork) {
        pending = new uint8_t(0);
        state = JSObjectMakeTypedArrayWithBytesNoCopy(context, kJSTypedArrayTypeUint8Array,
            pending, 1, [](void* bytes, void*) { delete static_cast<uint8_t*>(bytes); }, nullptr, exception);
        if (!state) return JSValueMakeUndefined(context);
        JSValueProtect(context, state);
      }
      JSValueProtect(context, nextFlush);
      JSValueProtect(context, nextDispatch);
      JSValueProtect(context, nextKeyboard);
      clear(context);
      dispatch = nextDispatch;
      keyboard = nextKeyboard;
      flush = nextFlush;
      urgentWorkState = state;
      urgentWork = pending;
      if (state) return state;
    } else {
      const auto message = JSStringCreateWithUTF8CString("frame event dispatch requires dispatch, keyboard and flush callbacks");
      *exception = JSValueMakeString(context, message);
      JSStringRelease(message);
    }
    return JSValueMakeUndefined(context);
  }
};

class NodeEventListeners {
  struct Registration {
    peach_event_type kind;
    JSObjectRef function;
  };
  using Callbacks = std::map<uint64_t, Registration>;
  std::unordered_map<peach_node, std::shared_ptr<Callbacks>> targets_;
  uint64_t next_ = 0;

public:
  bool empty() const { return targets_.empty(); }

  void clear(JSContextRef context) {
    for (const auto& target : targets_) {
      for (const auto& registration : *target.second) JSValueUnprotect(context, registration.second.function);
      target.second->clear();
    }
    targets_.clear();
  }

  uint64_t subscribe(JSContextRef context, peach_node node, peach_event_type kind, JSObjectRef callback) {
    auto target = targets_.find(node);
    if (target == targets_.end())
      target = targets_.emplace(node, std::make_shared<Callbacks>()).first;
    auto& callbacks = *target->second;
    for (const auto& [id, existing] : callbacks)
      if (existing.kind == kind && existing.function == callback) return id;
    callbacks.emplace(++next_, Registration{kind, callback});
    JSValueProtect(context, callback);
    return next_;
  }

  void unsubscribe(JSContextRef context, peach_node node, uint64_t id) {
    const auto target = targets_.find(node);
    if (target == targets_.end()) return;
    auto& callbacks = *target->second;
    const auto previous = callbacks.find(id);
    if (previous == callbacks.end()) return;
    JSValueUnprotect(context, previous->second.function);
    callbacks.erase(previous);
    if (callbacks.empty()) targets_.erase(target);
  }

  template <typename Encode>
  void deliver(JSContextRef context, peach_node node, peach_event_type kind,
               JSValueRef event, JSValueRef* exception, Encode encode) const {
    const auto target = targets_.find(node);
    if (target == targets_.end()) return;
    const auto callbacks = target->second;
    for (auto it = callbacks->begin(); it != callbacks->end();) {
      if (it->second.kind != kind) {
        ++it;
        continue;
      }
      const auto [id, callback] = *it;
      if (!event) event = encode();
      if (!event) return;
      JSObjectCallAsFunction(context, callback.function, nullptr, 1, &event, exception);
      if (*exception) return;
      // a listener may remove itself or another listener during delivery.
      it = callbacks->upper_bound(id);
    }
  }
};

inline JSValueRef updateNodeEventListener(JSContextRef context, NodeEventListeners& listeners,
                                         size_t count, const JSValueRef* args, JSValueRef* exception) {
  const auto integer = [&](size_t index) -> uint64_t {
    if (index >= count || !JSValueIsNumber(context, args[index])) return 0;
    const double value = JSValueToNumber(context, args[index], exception);
    return value > 0 && value <= 9007199254740991.0 && std::floor(value) == value
        ? static_cast<uint64_t>(value) : 0;
  };
  const auto node = integer(1);
  if (node && count == 3) {
    if (const auto id = integer(2)) {
      listeners.unsubscribe(context, node, id);
      return JSValueMakeNumber(context, 0);
    }
  }
  if (node && count == 4 && JSValueIsNumber(context, args[2]) && JSValueIsObject(context, args[3])) {
    const double kind = JSValueToNumber(context, args[2], exception);
    const auto callback = JSValueToObject(context, args[3], exception);
    if (kind >= 0 && kind <= static_cast<int>(PEACH_EVENT_TEXT_LINK) && std::floor(kind) == kind &&
        callback && JSObjectIsFunction(context, callback))
      return JSValueMakeNumber(context, listeners.subscribe(context, node, static_cast<peach_event_type>(kind), callback));
  }
  const auto message = JSStringCreateWithUTF8CString("node event listener requires a node and event type with callback or subscription id");
  *exception = JSValueMakeString(context, message);
  JSStringRelease(message);
  return JSValueMakeUndefined(context);
}

class AppleEventRoutes {
public:
  struct Part {
    JSObjectRef value;
    peach_node scroll;
    peach_scroll_phase phase;
    bool appState = false;
  };

  explicit AppleEventRoutes(JSContextRef context) : context_(context) {}
  ~AppleEventRoutes() {
    for (const auto& part : parts) JSValueUnprotect(context_, part.value);
  }

  void append(const peach_event& event, JSObjectRef value, bool direct) {
    if (direct) {
      add({value, event.node, event.data.scroll.phase});
      return;
    }
    const bool appState = event.type == PEACH_EVENT_APP_STATE;
    if (parts.empty() || parts.back().scroll || appState) {
      add({JSObjectMakeArray(context_, 0, nullptr, nullptr), 0, PEACH_SCROLL_MOVED, appState});
      index_ = 0;
    }
    JSObjectSetPropertyAtIndex(context_, parts.back().value, index_++, value, nullptr);
  }

  std::vector<Part> parts;

private:
  void add(Part part) {
    JSValueProtect(context_, part.value);
    parts.push_back(part);
  }

  JSContextRef context_;
  unsigned index_ = 0;
};

template <typename Drain, typename Observe, typename Encode = std::nullptr_t>
JSObjectRef drainHostEvents(JSContextRef context, JSValueRef keyboardListener,
                            JSValueRef* exception, NodeEventListeners& listeners, double timeOriginMs,
                            Drain drain, Observe observe, size_t* delivered = nullptr,
                            ObserverDelivery* observers = nullptr, Encode encode = nullptr, AppleEventRoutes* routes = nullptr) {
  const auto keyboardCallback = keyboardListener && JSValueIsObject(context, keyboardListener)
      ? JSValueToObject(context, keyboardListener, exception) : nullptr;
  if (!keyboardCallback || !JSObjectIsFunction(context, keyboardCallback)) {
    const auto message = JSStringCreateWithUTF8CString("event drain requires a keyboard callback");
    *exception = JSValueMakeString(context, message);
    JSStringRelease(message);
    return nullptr;
  }
  const auto events = routes ? nullptr : JSObjectMakeArray(context, 0, nullptr, nullptr);
  std::vector<peach_keyboard_event> keyboard;
  struct Delivery { peach_node node; peach_event_type kind; unsigned rawIndex; JSObjectRef value; };
  std::vector<Delivery> nodeEvents;
  std::vector<peach_event> compactEvents;
  const auto raw = [&](const peach_event& event) { return eventObject(context, event, timeOriginMs); };
  peach_event batch[64];
  unsigned index = 0;
  size_t count;
  do {
    count = drain(batch, std::size(batch));
    for (size_t i = 0; i < count; ++i) {
      const auto& event = batch[i];
      if (!observe(event)) continue;
      if (event.type == PEACH_EVENT_KEYBOARD) {
        keyboard.push_back(peach_event_keyboard(&event));
        continue;
      }
      JSObjectRef value;
      bool compact = false;
      if constexpr (std::is_same_v<Encode, std::nullptr_t>)
        value = raw(event);
      else
        value = encode(event, raw, compact);
      if (!value) continue;
      if (observers) observers->observe(context, event.type);
      if (routes) routes->append(event, value, compact);
      else JSObjectSetPropertyAtIndex(context, events, index, value, nullptr);
      ++index;
      if (listeners.empty()) continue;
      nodeEvents.push_back({event.node, event.type, static_cast<unsigned>(compactEvents.size()), compact ? nullptr : value});
      if (compact) compactEvents.push_back(event);
    }
  } while (count == std::size(batch));
  if (delivered) *delivered = index;
  for (const auto& event : keyboard) {
    keyboardEvent(context, keyboardCallback, event, exception);
    if (*exception) return events;
  }
  for (const auto& [node, kind, rawIndex, value] : nodeEvents) {
    listeners.deliver(context, node, kind, value, exception, [&] { return raw(compactEvents[rawIndex]); });
    if (*exception) break;
  }
  return events;
}
}

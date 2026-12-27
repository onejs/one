#include "calls.h"

#include "../../native/core/bridge_records.h"
#include "../peach_core_accessibility.h"
#include "../../native/core/dom/geometry.h"
#include "../../native/core/list/plan_value.h"
#include "../input/node_geometry_values.h"
#include "../peach_core_closure.h"
#include "../peach_core_css.h"
#include "../peach_core_dom_route.h"
#include "../peach_core_dom_text.h"
#include "../peach_core_focus.h"
#include "../peach_core_gesture.h"
#include "../peach_core_list.h"
#include "../peach_core_mount.h"
#include "../value/bridge.h"
#include "../peach_core_vector.h"
#include "../../native/core/peach_core_text.h"
#include "../../native/core/polyline_record.h"
#include "../../native/core/style/color_parse.h"
#include "../../native/core/utf.h"
#include "../../native/text/utf8.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <memory>
#include <span>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::core_calls {
namespace {

using peach::value::Lent;
using peach::value::releaseLent;

// the lent storage a value carries, empty when it carries none
std::span<uint8_t> lentOf(const Value& value) {
  if (value.kind != PEACH_SERVICE_RESOURCE || !value.resource || value.resource->release != releaseLent)
    return {};
  const auto* lent = static_cast<const Lent*>(value.resource->user);
  return {lent->data, lent->size};
}

// a surface's focus client, which the core calls back with this as its user
struct FocusTarget {
  peach_core* core;
  Value function;
};

using VideoClock = std::chrono::steady_clock;

struct PublishedVideo {
  VideoSnapshot snapshot;
  VideoClock::time_point sampledAt;
};

struct State {
  Host host;
  std::unordered_map<peach_surface, peach_txn*> transactions;
  std::unordered_map<peach_surface, std::unique_ptr<FocusTarget>> focusClients;
  Value nestedHandler;
  std::unordered_map<peach_node, PublishedVideo> videos;
};

std::unordered_map<peach_core*, State> states;
const char* refusal = "";

peach_status refuse(peach_status status, const char* reason) {
  refusal = reason;
  return status;
}

constexpr bool hostOwned(uint32_t op) {
  switch (static_cast<PeachCoreOp>(op)) {
#define PEACH_HOST_OP(name) case PeachCoreOp::name:
    PEACH_HOST_CORE_OPS(PEACH_HOST_OP)
#undef PEACH_HOST_OP
    return true;
    default: return false;
  }
}

// the call's arguments after the op; an absent or mistyped one reads as zero or empty
struct Args {
  std::span<const Value> items;
  const Value& at(size_t index) const {
    static const Value absent;
    return index < items.size() ? items[index] : absent;
  }
  double number(size_t index) const {
    const auto& item = at(index);
    return item.kind == PEACH_SERVICE_NUMBER || item.kind == PEACH_SERVICE_BOOLEAN ? item.number : 0;
  }
  template<class Handle = peach_node>
  Handle handle(size_t index) const {
    const auto& item = at(index);
    return item.kind == PEACH_SERVICE_NUMBER ? handleFromNumber<Handle>(item.number) : 0;
  }
  std::string_view text(size_t index) const {
    const auto& item = at(index);
    return item.kind == PEACH_SERVICE_TEXT ? std::string_view(item.text) : std::string_view();
  }
  std::span<uint8_t> bytes(size_t index) const { return lentOf(at(index)); }
  bool function(size_t index) const { return peach::value::isFunction(at(index)); }
};

Value rect(const peach_rect& frame) {
  auto object = Value::object();
  object.set("x", frame.x);
  object.set("y", frame.y);
  object.set("width", frame.width);
  object.set("height", frame.height);
  return object;
}

Value numbers(std::span<const double> values) {
  auto array = Value::array();
  array.items.reserve(values.size());
  for (const double value : values) array.items.emplace_back(value);
  return array;
}

Value bytes(const uint8_t* data, size_t size) {
  return peach::value::heldBytes("Uint8Array", std::vector<uint8_t>(data, data + size));
}

bool invoke(State& state, const Value& function, std::span<const Value> args, Value& result) {
  return state.host.invoke && function.defined() &&
      state.host.invoke(state.host.user, function, args, result);
}

bool focusCall(void* user, std::initializer_list<Value> args) {
  const auto& target = *static_cast<const FocusTarget*>(user);
  auto found = states.find(target.core);
  if (found == states.end()) return false;
  Value result;
  return invoke(found->second, target.function, std::span<const Value>(args.begin(), args.size()),
                result) && result.truthy();
}

const peach_focus_client focusClient{
    nullptr,
    +[](void* user, const peach_focus_change* change) {
      const auto found = states.find(static_cast<const FocusTarget*>(user)->core);
      if (found != states.end() && found->second.host.focusMoved) found->second.host.focusMoved(found->second.host.user);
      focusCall(user, {"focus", double(change->previous), double(change->next), bool(change->visible)});
    },
    +[](void* user, peach_node target, const peach_key_event* key) -> uint32_t {
      auto event = Value::object();
      event.set("type", key->phase == PEACH_KEY_DOWN ? "keydown" : "keyup");
      event.set("key", std::string(key->key, key->key_len));
      event.set("code", std::string(key->code, key->code_len));
      event.set("shiftKey", bool(key->modifiers & PEACH_KEY_SHIFT));
      event.set("ctrlKey", bool(key->modifiers & PEACH_KEY_CONTROL));
      event.set("altKey", bool(key->modifiers & PEACH_KEY_ALT));
      event.set("metaKey", bool(key->modifiers & PEACH_KEY_META));
      event.set("repeat", bool(key->repeat));
      event.set("isComposing", bool(key->composing));
      return focusCall(user, {"key", double(target), std::move(event)});
    },
    +[](void* user, peach_node target) {
      focusCall(user, {"activate", double(target)});
    },
    +[](void* user, peach_node target) {
      focusCall(user, {"close", double(target)});
    },
    +[](void* user, peach_node target, uint32_t before, peach_dom_edit_kind kind, const uint16_t* data,
        size_t length) -> uint32_t {
      const Value text = data ? Value(peach::utf8(std::u16string_view(
                                    reinterpret_cast<const char16_t*>(data), length)))
                              : Value::null();
      return focusCall(user, {"text", double(target), bool(before), double(kind), text});
    },
    +[](void* user, const char* utf8, size_t length) {
      auto found = states.find(static_cast<const FocusTarget*>(user)->core);
      if (found != states.end() && found->second.host.copy)
        found->second.host.copy(found->second.host.user, std::string_view(utf8, length));
    },
};

void nested(void* user, const peach_nested_scroll_event* event, peach_nested_scroll_result* reply) {
  static_assert(sizeof(peach_nested_scroll_event) == 72);
  auto found = states.find(static_cast<peach_core*>(user));
  const Value argument = bytes(reinterpret_cast<const uint8_t*>(event), sizeof *event);
  Value result;
  if (found == states.end() ||
      !invoke(found->second, found->second.nestedHandler, std::span<const Value>(&argument, 1), result)) {
    reply->consumed_x = std::nan("");
    return;
  }
  if (result.kind != PEACH_SERVICE_OBJECT) return;
  reply->handled = result["handled"].truthy();
  reply->consumed_x = result["consumedX"].number;
  reply->consumed_y = result["consumedY"].number;
}

peach_status mediaMatch(peach_core* core, std::span<const uint8_t> query, Value& result) {
  uint32_t matches = 0;
  result = query.data() && peach_css_media_match(core, query.data(), query.size(), &matches) == PEACH_OK
      ? Value(bool(matches)) : Value::null();
  return PEACH_OK;
}

peach_status answer(peach_core* core, peach_surface surface, State& state, PeachCoreOp op,
                    const Args& args, Value& result) {
  using Op = PeachCoreOp;
  auto& txn = state.transactions[surface];
  const auto record = [&](size_t index) { return args.bytes(index); };
  switch (op) {
    case Op::abiVersion: result = peach_core_abi_version(); return PEACH_OK;
    case Op::extension: result = peach_core_extension(std::string(args.text(0)).c_str()); return PEACH_OK;
    case Op::styleSchema: result = peach_core_style_schema(core); return PEACH_OK;
    case Op::decodeUtf8: {
      const auto input = record(0);
      const auto* text = reinterpret_cast<const char*>(input.data());
      if (!peach_core_impl::validUtf8(text, input.size()))
        return refuse(PEACH_E_INVALID, "decodeUtf8 requires UTF-8 bytes");
      result = std::string(text, input.size());
      return PEACH_OK;
    }
    case Op::cssMaskSupports: {
      const auto name = args.text(0), value = args.text(1);
      result = bool(peach_css_mask_supports(name.data(), name.size(), value.data(), value.size()));
      return PEACH_OK;
    }
    case Op::cssAnimate: {
      const auto frames = record(1);
      const auto easing = args.text(2);
      result = peach_css_animate(core, args.handle(0), frames.data(), frames.size(), easing.data(),
                                 easing.size(), args.number(3), args.number(4), args.number(5),
                                 args.number(6), args.number(7));
      return PEACH_OK;
    }
    case Op::cssAnimation: {
      double times[2]{};
      const auto animation = peach_css_animation(core, args.handle(0), args.number(1),
                                             static_cast<peach_animation_command>(args.number(2)),
                                             args.number(3), times);
      result = numbers(std::vector<double>{double(animation), times[0], times[1]});
      return PEACH_OK;
    }
    case Op::animationTimes: {
      const auto target = args.handle(0);
      std::vector<double> times(peach_node_css_animation_times(core, target, nullptr, 0));
      if (!times.empty()) peach_node_css_animation_times(core, target, times.data(), times.size());
      result = numbers(times);
      return PEACH_OK;
    }
    case Op::cssReadState: {
      uint32_t value = 0;
      result = peach_css_read_state(core, args.handle(0), &value) == PEACH_OK ? Value(value) : Value::null();
      return PEACH_OK;
    }
    case Op::cssState:
      return peach_css_state(core, surface, args.handle(0), args.number(1), args.number(2));
    case Op::mediaMatch: return mediaMatch(core, record(0), result);
    case Op::querySelector: {
      const auto target = args.handle(0);
      const auto query = static_cast<peach_selector_query>(args.number(1));
      const auto selector = record(2);
      std::vector<peach_node> matches(
          peach_css_query_selector(core, target, query, selector.data(), selector.size(), nullptr, 0));
      if (!matches.empty())
        peach_css_query_selector(core, target, query, selector.data(), selector.size(), matches.data(),
                                 matches.size());
      result = Value::array();
      for (const auto match : matches) result.items.emplace_back(double(match));
      return PEACH_OK;
    }
    case Op::computedStyle: {
      const auto target = args.handle(0);
      std::vector<uint8_t> style(peach_node_computed_style(core, target, nullptr, 0));
      if (!style.empty()) peach_node_computed_style(core, target, style.data(), style.size());
      result = peach::value::heldBytes("Uint8Array", std::move(style));
      return PEACH_OK;
    }
    case Op::computedValue: {
      const auto target = args.handle(0);
      const auto property = args.text(1);
      std::string computed(
          peach_node_computed_value(core, target, property.data(), property.size(), nullptr, 0), '\0');
      peach_node_computed_value(core, target, property.data(), property.size(), computed.data(),
                                computed.size());
      result = std::move(computed);
      return PEACH_OK;
    }
    case Op::domText: {
      const auto request = record(2);
      const std::vector<uint8_t> copy(request.begin(), request.end());
      const auto reply = record(3);
      result = peach_dom_text(core, args.handle(0), static_cast<peach_dom_text_command>(args.number(1)),
                              copy.data(), copy.size(), reply.data(), reply.size());
      return PEACH_OK;
    }
    case Op::domRoute: {
      const auto out = record(3);
      result = peach_dom_route(core, args.handle(0), args.number(1), args.number(2),
                               reinterpret_cast<peach_dom_route_step*>(out.data()),
                               out.size() / sizeof(peach_dom_route_step), args.handle(4));
      return PEACH_OK;
    }
    case Op::videoState: {
      const auto video = state.videos.find(args.handle(0));
      if (video == state.videos.end()) {
        result = Value::null();
        return PEACH_OK;
      }
      const auto& [snapshot, sampledAt] = video->second;
      const double elapsed = std::chrono::duration<double>(VideoClock::now() - sampledAt).count();
      const double position = std::max(0.0, snapshot.currentTime + snapshot.rate * elapsed);
      const bool hasDuration = std::isfinite(snapshot.duration);
      result = peach::services::record({
          {"currentTime", hasDuration ? std::min(position, snapshot.duration) : position},
          {"duration", hasDuration ? Value(snapshot.duration) : Value::null()},
          {"videoWidth", snapshot.width},
          {"videoHeight", snapshot.height},
          {"paused", snapshot.paused},
          {"playing", snapshot.playing},
          {"muted", snapshot.muted},
          {"loop", snapshot.loop},
          {"playsInline", snapshot.playsInline},
          {"seeking", snapshot.seeking},
          {"ended", snapshot.ended},
      });
      return PEACH_OK;
    }
    case Op::selection: {
      const auto request = record(1);
      const std::vector<uint8_t> copy(request.begin(), request.end());
      const auto reply = record(2);
      result = peach_selection_io(core, surface, args.number(0), copy.data(), copy.size(), reply.data(),
                                  reply.size());
      return PEACH_OK;
    }
    case Op::nodeFrame:
    case Op::nodeBoundingClientRect: {
      peach_rect frame{};
      const auto status = op == Op::nodeFrame ? peach_node_frame(core, args.handle(0), &frame)
                                              : peach_node_bounding_client_rect(core, args.handle(0), &frame);
      result = rect(frame);
      return status;
    }
    case Op::nodeContentSize: {
      double size[2];
      if (!peach_node_content_size(core, args.handle(0), size)) return PEACH_OK;
      result = Value::object();
      result.set("width", size[0]);
      result.set("height", size[1]);
      return PEACH_OK;
    }
    case Op::nodeClientRects: result = numbers(peachClientRectsValues(core, args.handle(0))); return PEACH_OK;
    case Op::nodeGeometry: {
      double values[kNodeGeometryValues];
      result = peachNodeGeometryValues(core, args.handle(0), values) ? numbers(values) : Value::null();
      return PEACH_OK;
    }
    case Op::resizeBox: {
      peach_resize_box box{};
      const auto status = peach_node_resize_box(core, args.handle(0), &box);
      if (status != PEACH_OK) return status;
      const double values[] = {box.content.x, box.content.y, box.content.width, box.content.height,
          box.border_width, box.border_height, box.pixel_width, box.pixel_height};
      result = numbers(values);
      return PEACH_OK;
    }
    case Op::nodeVector: {
      const uint8_t* data = nullptr;
      size_t size = 0;
      uint64_t revision = 0;
      if (peach_vector_read(core, args.handle(0), &data, &size, &revision) == PEACH_OK) result = bytes(data, size);
      return PEACH_OK;
    }
    case Op::scrollIntoView:
      result = numbers(peachScrollIntoViewValues(core, args.handle(0), args.number(1), args.number(2)));
      return PEACH_OK;
    case Op::observeIntersection: {
      const auto options = record(3);
      return peachObserveIntersectionRecord(core, args.number(0), args.handle(1), args.handle(2),
                                            options.data(), options.size());
    }
    case Op::unobserveIntersection: return peach_core_unobserve_intersection(core, args.number(0));
    case Op::sliderParts: {
      double values[1 + PEACH_SLIDER_THUMB_VALUES]{};
      values[0] = peach_node_slider_parts(core, args.handle(0), values + 1);
      result = values[0] ? numbers(values) : Value::null();
      return PEACH_OK;
    }
    case Op::readIntersection: {
      double values[kIntersectionValues];
      result = peachIntersectionValues(core, args.number(0), values) ? numbers(values) : Value::null();
      return PEACH_OK;
    }
    case Op::resourceCreate: {
      const auto url = args.text(0);
      peach_resource resource = 0;
      const auto status = peach_resource_create(core, url.data(), url.size(), &resource);
      result = double(resource);
      return status;
    }
    case Op::resourceRelease: peach_resource_release(core, args.handle<peach_resource>(0)); return PEACH_OK;
    case Op::resourceRead: {
      peach_resource_info info{};
      result = peach_resource_read(core, args.handle<peach_resource>(0), &info) == PEACH_OK
          ? numbers(std::vector<double>{double(info.state), double(info.width), double(info.height)})
          : Value::null();
      return PEACH_OK;
    }
    case Op::font: {
      const auto data = record(0);
      const auto family = args.text(1);
      peach_atom atom = 0;
      if (state.host.registerFont && !state.host.registerFont(state.host.user, data)) return PEACH_E_INVALID;
      auto status = peach_core_atom(core, family.data(), family.size(), &atom);
      if (status != PEACH_OK) return status;
      return state.host.registerFont ? peach_core_font_registered(core, atom)
                                     : peach_closure_font(core, atom, data.data(), data.size());
    }
    case Op::fontZeroAdvance: {
      const auto family = args.text(0);
      result = peach_closure_zero_advance(core, family.data(), family.size(), args.number(1), args.number(2),
                                          args.number(3));
      return PEACH_OK;
    }
    case Op::platformValue: {
      const auto& field = args.at(0);
      if (field.kind != PEACH_SERVICE_NUMBER) return PEACH_E_INVALID;
      peach_value value = 0;
      const auto status = value_bridge::platform(core, field.number, &value);
      result = std::to_string(value);
      return status;
    }
    case Op::hitTest:
      result = double(peach_mount_hit_test_in_root(core, surface, args.handle(2), args.number(0), args.number(1)));
      return PEACH_OK;
    case Op::accessibilityName: {
      const auto read = [&](auto property) {
        std::string value(property(core, args.handle(0), nullptr, 0), '\0');
        if (!value.empty()) property(core, args.handle(0), value.data(), value.size());
        return Value(value);
      };
      result = Value::array();
      result.items = {read(peach_accessibility_label), read(peach_accessibility_description)};
      return PEACH_OK;
    }
    case Op::focus: {
      const double origin = args.number(1);
      if (!(origin >= double(PEACH_FOCUS_ORIGIN_SCRIPT) && origin <= double(PEACH_FOCUS_ORIGIN_PRESS_CANCEL))) return PEACH_E_INVALID;
      peach_focus_change change{};
      const auto status =
          peach_focus_set(core, surface, args.handle(0), static_cast<peach_focus_origin>(origin), &change);
      if (status == PEACH_OK && origin <= double(PEACH_FOCUS_ORIGIN_NATIVE) &&
          change.previous != change.next && state.host.focusMoved)
        state.host.focusMoved(state.host.user);
      result = Value::array();
      result.items = {double(change.previous), double(change.next), bool(change.visible)};
      return status;
    }
    case Op::focused: {
      uint32_t visible = 0;
      const auto node = peach_focus_current(core, surface, &visible);
      result = Value::array();
      result.items = {double(node), bool(visible)};
      return PEACH_OK;
    }
    case Op::setFocusClient: {
      if (args.at(0).truthy() && !args.function(0)) return PEACH_E_INVALID;
      if (!args.function(0)) {
        state.focusClients.erase(surface);
        return peach_focus_set_client(core, nullptr);
      }
      auto& target = state.focusClients[surface];
      if (!target) target = std::make_unique<FocusTarget>(FocusTarget{core, {}});
      target->function = args.at(0);
      peach_focus_client client = focusClient;
      client.user = target.get();
      return peach_focus_set_client(core, &client);
    }
    case Op::setNestedScrollHandler: {
      if (args.at(0).truthy() && !args.function(0)) return PEACH_E_INVALID;
      state.nestedHandler = args.function(0) ? args.at(0) : Value();
      return peach_core_set_nested_scroll_handler(core, state.nestedHandler.defined() ? nested : nullptr, core);
    }
    case Op::nestedScroll: {
      const auto input = record(0);
      peach_nested_scroll_event request{};
      peach_nested_scroll_result reply{};
      if (input.size() != sizeof request) return PEACH_E_INVALID;
      std::memcpy(&request, input.data(), sizeof request);
      const auto status = peach_core_nested_scroll(core, &request, &reply);
      result = Value::object();
      result.set("handled", bool(reply.handled));
      result.set("consumedX", reply.consumed_x);
      result.set("consumedY", reply.consumed_y);
      result.set("offsetX", reply.offset_x);
      result.set("offsetY", reply.offset_y);
      return status;
    }
    case Op::setScrollOffset:
      return peach_core_scroll_to(core, args.handle(0), args.number(1), args.number(2), args.number(3));
    case Op::pointer:
      return peach_input_pointer(core, surface, static_cast<peach_pointer_phase>(args.number(0)),
                                 args.number(1), args.number(2), args.number(3), args.number(4));
    case Op::pointers: {
      static_assert(sizeof(peach_pointer_point) == 24);
      const auto input = record(1);
      if (input.size() % sizeof(peach_pointer_point)) return PEACH_E_INVALID;
      std::vector<peach_pointer_point> points(input.size() / sizeof(peach_pointer_point));
      if (!points.empty()) std::memcpy(points.data(), input.data(), input.size());
      return peach_input_pointers(core, surface, static_cast<peach_pointer_phase>(args.number(0)),
                                  points.data(), points.size(), args.number(2));
    }
    case Op::hover:
      return peach_input_hover(core, surface, static_cast<peach_hover_phase>(args.number(0)), args.number(1),
                               args.number(2), args.number(3), args.number(4));
    case Op::motion: {
      const auto input = record(1);
      const peach::MotionRecord kernel(input.data(), input.size());
      return kernel.bind(core, args.handle(0), args.number(2), args.handle(3), args.number(4));
    }
    case Op::drainEventRecords: {
      static_assert(sizeof(peach_event) == 152 && offsetof(peach_event, data) == 24);
      constexpr size_t capacity = 64;
      const auto out = record(0);
      if (out.size() != capacity * sizeof(peach_event))
        return refuse(PEACH_E_INVALID, "drainEventRecords requires a 64-event buffer");
      peach_event events[capacity];
      size_t drained = 0;
      while (drained < capacity) {
        const size_t room = capacity - drained;
        const size_t taken = peach_core_drain_surface_events(core, surface, events + drained, room);
        drained += state.host.drained ? state.host.drained(state.host.user, events + drained, taken) : taken;
        if (taken < room) break;
      }
      std::memcpy(out.data(), events, drained * sizeof(peach_event));
      result = drained;
      return PEACH_OK;
    }
    case Op::setRecognizerState:
      return peach_core_set_recognizer_state(core, args.handle(0), static_cast<peach_gesture_state>(args.number(1)),
                                             args.number(2));
    case Op::setRoot: return peach_surface_set_root(core, surface, args.handle(0));
    case Op::listItemFrame: {
      peach_list_item_record item{};
      const auto status = peach_list_item_read(core, args.handle(0), static_cast<uint32_t>(args.number(1)), &item);
      if (status != PEACH_OK) return status;
      result = rect(item.frame);
      result.set("measured", item.measured != 0);
      return PEACH_OK;
    }
    case Op::listPlan: {
      const double sequence = args.number(1);
      if (!(sequence >= 0 && sequence <= UINT32_MAX && sequence == std::floor(sequence)))
        return PEACH_E_INVALID;
      result = peach::list::planValue(core, args.handle(0), uint32_t(sequence));
      return PEACH_OK;
    }
    case Op::scrollAnchor: {
      const double index = args.number(2), threshold = args.number(3);
      if (!(index >= 0 && index <= UINT32_MAX && index == std::floor(index)) || !std::isfinite(threshold))
        return PEACH_E_INVALID;
      return peach_mount_scroll_anchor(core, args.handle(0), args.handle(1), static_cast<uint32_t>(index),
                                       threshold);
    }
    case Op::uiMeasureLayout: {
      peach_rect frame{};
      result = peach_mount_measure_layout(core, args.handle(0), args.handle(1), &frame) == PEACH_OK
          ? rect(frame) : Value::null();
      return PEACH_OK;
    }
    case Op::normalizeBarColor: {
      const auto color = peach_style_store::packCssColor(args.text(0));
      result = color ? Value(*color) : Value::null();
      return PEACH_OK;
    }
    case Op::gestureResponder: {
      const auto target = args.handle(0);
      const double phase = args.number(1);
      if (!args.function(2) || !target || (phase != 0 && phase != 1)) return PEACH_E_INVALID;
      struct Negotiation {
        State& state;
        const Value& function;
      } negotiation{state, args.at(2)};
      peach_node responder = PEACH_NODE_NONE;
      const auto status = peach_core_negotiate_responder(
          core, target, static_cast<uint32_t>(phase),
          [](void* user, peach_node node, uint32_t action, uint32_t phase) -> int {
            auto& call = *static_cast<Negotiation*>(user);
            const Value values[]{double(node), double(action), double(phase)};
            Value reply;
            if (!invoke(call.state, call.function, values, reply)) return 0;
            const double answer = reply.number;
            return answer == 1 || answer == 2 || answer == 3 ? static_cast<int>(answer) : 0;
          },
          &negotiation, &responder);
      result = double(responder);
      return status;
    }
    case Op::gestureCurrentResponder: result = double(peach_core_current_responder(core)); return PEACH_OK;
    case Op::gestureClearResponder: peach_core_clear_responder(core); return PEACH_OK;

    case Op::begin: return peach_txn_begin(core, surface, &txn);
    case Op::abandon:
      peach_txn_abandon(std::exchange(txn, nullptr));
      if (state.host.transactionEnded) state.host.transactionEnded(state.host.user, false);
      return PEACH_OK;
    case Op::commit: {
      if (!txn) return PEACH_E_STATE;
      if (state.host.beforeCommit) state.host.beforeCommit(state.host.user, txn);
      const auto status = peach_txn_commit(txn);
      if (status != PEACH_OK) return status;
      txn = nullptr;
      if (state.host.transactionEnded) state.host.transactionEnded(state.host.user, true);
      return PEACH_OK;
    }
    case Op::create: {
      peach_node created = 0;
      const auto status = peach_txn_create(txn, static_cast<peach_node_kind>(args.number(0)), &created);
      result = double(created);
      return status;
    }
    case Op::insert: return peach_txn_insert(txn, args.handle(0), args.handle(1), args.handle(2));
    case Op::remove: return peach_txn_remove(txn, args.handle(0));
    case Op::release: {
      const auto target = args.handle(0);
      const auto status = peach_txn_release(txn, target);
      if (status == PEACH_OK && state.host.scrolls)
        state.host.scrolls->release(state.host.scrolls->context, target);
      return status;
    }
    case Op::setStyle: {
      const auto input = record(1);
      return (args.number(2) ? peach_txn_replace_style : peach_txn_set_style)(txn, args.handle(0), input.data(),
                                                                               input.size());
    }
    case Op::setCssElement: {
      const auto input = record(1);
      return peach_txn_css_element(txn, args.handle(0), input.data(), input.size());
    }
    case Op::setCssSheet: {
      const auto input = record(3);
      return peach_txn_css_sheet(txn, static_cast<peach_css_sheet_op>(args.number(0)),
                                 static_cast<uint32_t>(args.number(1)), static_cast<int32_t>(args.number(2)),
                                 input.data(), input.size());
    }
    case Op::setAccessibility: {
      const auto input = record(1);
      return peach_txn_set_accessibility(txn, args.handle(0), input.data(), input.size());
    }
    case Op::setVector: {
      const auto input = record(1);
      return peach_txn_set_vector(txn, args.handle(0), input.data(), input.size());
    }
    case Op::setPolyline: {
      const auto input = record(1);
      const PolylineRecord props(input.data(), input.size());
      return props.valid ? peach_txn_set_polyline(txn, args.handle(0), &props.value) : PEACH_E_INVALID;
    }
    case Op::setText: {
      const auto text = args.text(1);
      return peach_txn_set_text(txn, args.handle(0), text.data(), text.size());
    }
    case Op::setImage: {
      const auto& image = args.at(1);
      const auto resource = handleFromNumber<peach_resource>(image.number);
      if (image.kind != PEACH_SERVICE_NUMBER || image.number != resource) return PEACH_E_INVALID;
      return peach_txn_set_image(txn, args.handle(0), resource);
    }
    case Op::observe: return peach_txn_observe(txn, args.handle(0), args.number(1));
    case Op::setFocus: {
      const peach_focus_record focus{static_cast<uint32_t>(args.number(1)), static_cast<int32_t>(args.number(2))};
      return peach_txn_set_focus(txn, args.handle(0), &focus);
    }
    case Op::setList: {
      const auto input = record(1);
      return peach_txn_list_set_record(txn, args.handle(0), input.data(), input.size());
    }
    case Op::bindList: return peach_txn_list_bind(txn, args.handle(0), static_cast<uint32_t>(args.number(1)));
    case Op::setParagraph: {
      const auto input = record(1);
      if (input.size() != sizeof(peach_paragraph_props)) return PEACH_E_INVALID;
      const auto props = peach::BridgeRecord(input.data(), input.size()).read<peach_paragraph_props>(0);
      return peach_txn_set_paragraph(txn, args.handle(0), &props);
    }
    case Op::setScroll: {
      const auto target = args.handle(0);
      const auto input = record(1);
      const peach::ScrollRecord props(input.data(), input.size());
      if (!props.valid) return PEACH_E_INVALID;
      const auto status = peach_txn_set_scroll(txn, target, &props.value);
      if (status == PEACH_OK && state.host.scrolls)
        state.host.scrolls->set(state.host.scrolls->context, target, props.value);
      return status;
    }
    case Op::addRecognizer:
    case Op::setRecognizer: {
      const auto input = record(1);
      const peach::RecognizerRecord desc(input.data(), input.size(), [](peach_recognizer value) { return value; });
      if (!desc.valid) return PEACH_E_INVALID;
      if (op == Op::setRecognizer) return peach_txn_set_recognizer(txn, args.handle(0), &desc.value);
      peach_recognizer created = 0;
      const auto status = peach_txn_add_recognizer(txn, args.handle(0), &desc.value, &created);
      result = double(created);
      return status;
    }
    case Op::removeRecognizer: return peach_txn_remove_recognizer(txn, args.handle(0));
    default: return refuse(PEACH_E_INVALID, "the host answers this call");
  }
}

}  // namespace

void attach(peach_core* core, const Host& host) { states[core].host = host; }

void detachSurface(peach_core* core, peach_surface surface) {
  const auto found = states.find(core);
  if (found == states.end()) return;
  auto& state = found->second;
  if (auto txn = state.transactions.extract(surface); txn && txn.mapped()) peach_txn_abandon(txn.mapped());
  if (auto client = state.focusClients.extract(surface)) peach_focus_set_client(core, nullptr);
}

void detach(peach_core* core) {
  const auto found = states.find(core);
  if (found == states.end()) return;
  for (auto& [surface, txn] : found->second.transactions)
    if (txn) peach_txn_abandon(txn);
  if (!found->second.focusClients.empty()) peach_focus_set_client(core, nullptr);
  if (found->second.nestedHandler.defined()) peach_core_set_nested_scroll_handler(core, nullptr, nullptr);
  states.erase(found);
}

void publishVideoState(peach_core* core, peach_node node, const VideoSnapshot& snapshot) {
  const auto state = states.find(core);
  if (state != states.end()) state->second.videos.insert_or_assign(node, PublishedVideo{snapshot, VideoClock::now()});
}

void clearVideoState(peach_core* core, peach_node node) {
  const auto state = states.find(core);
  if (state != states.end()) state->second.videos.erase(node);
}

bool answers(uint32_t op) { return peach_core_op_known(op) && !hostOwned(op); }

const char* name(uint32_t op) {
  switch (static_cast<PeachCoreOp>(op)) {
#define PEACH_CORE_OP(name) case PeachCoreOp::name: return #name;
    PEACH_CORE_OPS(PEACH_CORE_OP)
#undef PEACH_CORE_OP
  }
  return "unknown";
}

peach_status call(peach_core* core, peach_surface surface, uint32_t op, std::span<const Value> args,
                  Value& result) {
  refusal = "";
  const auto found = states.find(core);
  if (found == states.end()) return refuse(PEACH_E_STATE, "the core has no attached host");
  if (!answers(op)) return refuse(PEACH_E_INVALID, "the host answers this call");
  return answer(core, surface, found->second, static_cast<PeachCoreOp>(op), Args{args}, result);
}

std::string_view refused() { return refusal; }

peach_txn* transaction(peach_core* core, peach_surface surface) {
  const auto found = states.find(core);
  if (found == states.end()) return nullptr;
  const auto txn = found->second.transactions.find(surface);
  return txn == found->second.transactions.end() ? nullptr : txn->second;
}

}  // namespace peach::core_calls

#pragma once

// a camera's frames for its frame processor, which runs in a background worker.
// the worker asks for each frame with __peachNextFrame(channel, width), which
// returns a promise. the camera fills a frame only while that promise is
// pending, so frames that arrive while the processor runs are dropped, never
// queued, and the app thread never sees them. a channel's bytes are reused for
// its next frame, which is why a frame's data is valid only until the worker
// asks again. the app allocates channels (Camera's frameChannel prop).

#include "embed.h"

#include <JavaScriptCore/JavaScript.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::frames {

using Bytes = std::shared_ptr<std::vector<uint8_t>>;

struct Waiter {
  uint32_t context = 0;
  JSObjectRef resolve = nullptr;
};

struct Channel {
  // set while the worker waits, taken when a frame or the end reaches it
  Waiter waiter;
  uint32_t width = 0;
  bool filling = false;
  Bytes bytes;
  uint32_t frameWidth = 0, frameHeight = 0;
};

struct Registry {
  std::mutex lock;
  std::unordered_map<uint32_t, Channel> channels;
  // the app numbers channels consecutively. remember inclusive ranges for late worker requests.
  std::map<uint32_t, uint32_t> closed;

  bool isClosed(uint32_t id) const {
    const auto next = closed.upper_bound(id);
    return next != closed.begin() && std::prev(next)->second >= id;
  }

  void markClosed(uint32_t id) {
    const auto next = closed.upper_bound(id);
    auto range = next != closed.begin() && std::prev(next)->second >= id - 1
        ? std::prev(next) : closed.emplace_hint(next, id, id);
    range->second = std::max(range->second, id);
    if (next != closed.end() && next->first == id + 1) {
      range->second = next->second;
      closed.erase(next);
    }
  }
};

inline Registry& registry() {
  static Registry* shared = new Registry;
  return *shared;
}

struct Delivery {
  uint32_t channel;
  Waiter waiter;
  // null resolves the worker's promise with undefined
  Bytes bytes;
  uint32_t width = 0, height = 0;
  double timestampUs = 0;
};

inline void setNumber(JSContextRef context, JSObjectRef object, const char* name, double value) {
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSObjectSetProperty(context, object, key, JSValueMakeNumber(context, value), kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
}

inline void setValue(JSContextRef context, JSObjectRef object, const char* name, JSValueRef value) {
  JSStringRef key = JSStringCreateWithUTF8CString(name);
  JSObjectSetProperty(context, object, key, value, kJSPropertyAttributeNone, nullptr);
  JSStringRelease(key);
}

// the worker's thread, or no context when the worker is gone
inline void deliver(JSGlobalContextRef context, void* data) {
  std::unique_ptr<Delivery> delivery(static_cast<Delivery*>(data));
  if (!context) {
    // the worker ended: its promise and channel go with it
    auto& shared = registry();
    std::lock_guard guard(shared.lock);
    auto found = shared.channels.find(delivery->channel);
    if (found != shared.channels.end() && !found->second.waiter.resolve && !found->second.filling)
      shared.channels.erase(found);
    return;
  }
  JSValueRef frame = JSValueMakeUndefined(context);
  if (delivery->bytes) {
    auto* holder = new Bytes(delivery->bytes);
    const size_t length = size_t(delivery->width) * delivery->height * 4;
    JSObjectRef data = JSObjectMakeTypedArrayWithBytesNoCopy(
      context, kJSTypedArrayTypeUint8Array, (*holder)->data(), length,
      [](void*, void* holder) { delete static_cast<Bytes*>(holder); }, holder, nullptr);
    JSObjectRef object = JSObjectMake(context, nullptr, nullptr);
    setNumber(context, object, "width", delivery->width);
    setNumber(context, object, "height", delivery->height);
    JSStringRef rgba = JSStringCreateWithUTF8CString("RGBA");
    setValue(context, object, "format", JSValueMakeString(context, rgba));
    JSStringRelease(rgba);
    setNumber(context, object, "bytesPerRow", delivery->width * 4.0);
    setValue(context, object, "data", data);
    setNumber(context, object, "timestamp", delivery->timestampUs);
    frame = object;
  }
  JSObjectCallAsFunction(context, delivery->waiter.resolve, nullptr, 1, &frame, nullptr);
  JSValueUnprotect(context, delivery->waiter.resolve);
}

inline void post(Delivery* delivery) {
  bun_embed_post(delivery->waiter.context, deliver, delivery);
}

// __peachNextFrame(channel, width) on a worker: a promise of the channel's next frame, or of
// undefined once its camera stops
inline JSValueRef nextFrame(JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
    const JSValueRef arguments[], JSValueRef* exception) {
  const double channel = count > 0 ? JSValueToNumber(context, arguments[0], exception) : NAN;
  const double width = count > 1 ? JSValueToNumber(context, arguments[1], exception) : NAN;
  if (*exception) return nullptr;
  if (!(channel >= 1 && channel <= UINT32_MAX && std::trunc(channel) == channel) ||
      !(width >= 1 && width <= 8192 && std::trunc(width) == width)) {
    JSStringRef message = JSStringCreateWithUTF8CString("__peachNextFrame takes a channel and a width");
    JSValueRef reason = JSValueMakeString(context, message);
    JSStringRelease(message);
    *exception = JSObjectMakeError(context, 1, &reason, nullptr);
    return nullptr;
  }
  JSObjectRef resolve = nullptr, reject = nullptr;
  JSObjectRef promise = JSObjectMakeDeferredPromise(context, &resolve, &reject, exception);
  if (!promise) return nullptr;
  auto& shared = registry();
  std::lock_guard guard(shared.lock);
  const auto id = uint32_t(channel);
  if (shared.isClosed(id)) {
    JSValueRef none = JSValueMakeUndefined(context);
    JSObjectCallAsFunction(context, resolve, nullptr, 1, &none, nullptr);
    return promise;
  }
  auto& entry = shared.channels[id];
  if (entry.waiter.resolve || entry.filling) {
    JSStringRef message = JSStringCreateWithUTF8CString("a camera frame is already pending");
    JSValueRef reason = JSValueMakeString(context, message);
    JSStringRelease(message);
    *exception = JSObjectMakeError(context, 1, &reason, nullptr);
    return nullptr;
  }
  JSValueProtect(context, resolve);
  entry.waiter = {uint32_t(uintptr_t(JSObjectGetPrivate(function))), resolve};
  entry.width = uint32_t(width);
  return promise;
}

inline void workerStarted(JSGlobalContextRef context, uint32_t id, void*) {
  static JSClassRef type = [] {
    JSClassDefinition definition = kJSClassDefinitionEmpty;
    definition.className = "NextFrame";
    definition.callAsFunction = nextFrame;
    return JSClassCreate(&definition);
  }();
  JSObjectRef function = JSObjectMake(context, type, reinterpret_cast<void*>(uintptr_t(id)));
  JSStringRef name = JSStringCreateWithUTF8CString("__peachNextFrame");
  JSObjectSetProperty(context, JSContextGetGlobalObject(context), name, function,
    kJSPropertyAttributeDontEnum, nullptr);
  JSStringRelease(name);
}

// the app thread, once, before the app starts a worker
inline void install() { bun_embed_set_worker_started(workerStarted, nullptr); }

// a camera thread. while the channel's worker waits, the RGBA bytes of a frame scaled to its
// width (rows of width * 4 bytes, the height keeping the source's aspect), to fill and commit;
// null drops this frame
inline uint8_t* begin(uint32_t channel, uint32_t sourceWidth, uint32_t sourceHeight,
    uint32_t* width, uint32_t* height) {
  if (!sourceWidth || !sourceHeight) return nullptr;
  auto& shared = registry();
  std::lock_guard guard(shared.lock);
  auto found = shared.channels.find(channel);
  if (found == shared.channels.end() || !found->second.waiter.resolve || found->second.filling)
    return nullptr;
  auto& entry = found->second;
  *width = entry.width;
  *height = std::max<uint32_t>(1, uint32_t(std::lround(double(entry.width) * sourceHeight / sourceWidth)));
  const size_t length = size_t(*width) * *height * 4;
  if (!entry.bytes || entry.bytes->size() != length) entry.bytes = std::make_shared<std::vector<uint8_t>>(length);
  entry.filling = true;
  entry.frameWidth = *width;
  entry.frameHeight = *height;
  return entry.bytes->data();
}

// finish a fill from begin; an empty timestamp leaves the worker waiting for another frame
inline void commit(uint32_t channel, std::optional<double> timestampUs) {
  Delivery* delivery;
  {
    auto& shared = registry();
    std::lock_guard guard(shared.lock);
    auto found = shared.channels.find(channel);
    if (found == shared.channels.end() || !found->second.filling) return;
    auto& entry = found->second;
    if (!entry.waiter.resolve) {
      shared.channels.erase(found);
      return;
    }
    entry.filling = false;
    if (!timestampUs) return;
    delivery = new Delivery{channel, std::exchange(entry.waiter, {}), entry.bytes, entry.frameWidth,
      entry.frameHeight, *timestampUs};
  }
  post(delivery);
}

// the camera left the channel: its worker's pending promise and every later one resolve undefined
inline void close(uint32_t channel) {
  Delivery* delivery = nullptr;
  {
    auto& shared = registry();
    std::lock_guard guard(shared.lock);
    shared.markClosed(channel);
    auto found = shared.channels.find(channel);
    if (found == shared.channels.end()) return;
    if (found->second.waiter.resolve)
      delivery = new Delivery{channel, std::exchange(found->second.waiter, {}), nullptr};
    if (!found->second.filling) shared.channels.erase(found);
  }
  if (delivery) post(delivery);
}

}  // namespace peach::frames

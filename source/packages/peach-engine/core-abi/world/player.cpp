#include "player.h"
#include "object-jsc.h"
#include "player-records.h"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <deque>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>

namespace peach::world {
using jsc::Object;

namespace {

using Rows = std::array<double, 9>;
constexpr size_t kStats = 256;
void wakePlayer(uint32_t id);

// a one/game world drawn on its host's device into its node's canvas. the host sends it the node's
// pointers and asks for a frame each surface frame, as the browser preview does
struct Player {
  PlayerHost host;
  peach_node node;
  uint32_t id;
  std::unique_ptr<peach_world, decltype(&peach_world_destroy)> world;
  Interaction interaction;
  std::unique_ptr<Renderer> renderer;
  wgpu::Device device;
  std::optional<SceneSettings> settings;
  RenderTargets targets;
  uint32_t width = 0, height = 0;
  std::vector<double> pointers;
  std::vector<uint32_t> assetRequests;
  std::deque<Rows> stats;
  bool active = false;
  bool dirty = true;
  uint64_t lastRenderedTick = UINT64_MAX;
  bool onDemand = false;
  bool wakeOnStats = false;
  double lastFrame = 0;
  JSObjectRef inputWake = nullptr;

  Player(PlayerHost owner, peach_node at, uint32_t key, peach_world* source, const RenderSchema& schema)
      : host(std::move(owner)), node(at), id(key), world(source, peach_world_destroy),
        interaction(schema.transform, schema.pickable, schema.hidden, schema.pointerTarget,
            schema.pointerBackground, schema.orbitController) {
    peach_world_retain(source);
    // a step published while nothing else draws asks the surface for the frame that shows it
    observeTick(source, [](void* key) { wakePlayer(uint32_t(uintptr_t(key))); }, reinterpret_cast<void*>(uintptr_t(key)));
  }

  ~Player() {
    observeTick(world.get(), nullptr, nullptr);
    if (inputWake) JSValueUnprotect(host.context, inputWake);
  }

  bool hasPendingWork() const {
    return !assetRequests.empty() || (wakeOnStats && !stats.empty()) || interaction.hasPendingInput();
  }

  void wake() { host.wake(node, id, false); }

  // the simulation sleeps until input, asset requests or stats it asked for arrive
  void wakeInput() {
    if (!inputWake || !hasPendingWork()) return;
    wakeOnStats = false;
    host.invoke(std::exchange(inputWake, nullptr));
  }

  // perf: a capped view publishes each pose, so light probe and taa frames between
  // its ticks draw the same picture twice. they wait until the simulation sleeps.
  bool settling() const { return renderer->settling() && (!onDemand || inputWake); }

  bool frame(double time) {
    if (!active || !settings || !renderer) return false;
    const bool running = (!onDemand && settings->speed > 0) || interaction.hasCameraMotion();
    const auto ticks = readTicks(world.get());
    if (!ticks.current) return running;
    const bool changed = dirty || running || ticks.current->number != lastRenderedTick;
    if (!changed && !settling()) return false;
    const auto texture = host.acquire(node, device, width, height);
    if (!texture) return running;
    if (changed) renderer->wake();
    const auto started = std::chrono::steady_clock::now();
    const auto result = renderer->draw(ticks, *settings, targets, texture, started, interaction);
    if (!result) return running;
    interaction.publish(ticks, *result);
    host.present(node, device, texture);
    dirty = false;
    lastRenderedTick = ticks.current->number;
    auto requested = renderer->takeAssetRequests();
    if (!requested.empty()) assetRequests = std::move(requested);
    const double interval = lastFrame ? time - lastFrame : 0;
    lastFrame = time;
    const auto elapsed =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    const auto timestamp = std::chrono::duration<double, std::milli>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    if (stats.size() == kStats) stats.pop_front();
    stats.push_back({interval, elapsed, double(result->draws), double(result->instances), timestamp,
        std::atan2(-result->camera.forward[0], -result->camera.forward[2]), double(result->tilesUsed),
        double(result->lightsDropped), double(result->cachedSkips)});
    wakeInput();
    return running || settling();
  }

  JSValueRef call(JSContextRef context, size_t count, const JSValueRef args[], JSValueRef* exception);
};

std::unordered_map<uint32_t, std::unique_ptr<Player>> players;
uint32_t nextPlayer = 1;

void wakePlayer(uint32_t id) {
  if (const auto found = players.find(id); found != players.end()) found->second->wake();
}

double event(uint32_t owner, WebWorldOp op, double a, double b, double c, double d, double e,
    double f, double g) {
  const auto found = players.find(owner);
  if (found == players.end()) return 0;
  auto& player = *found->second;
  switch (op) {
    case WebWorldOp::pointer:
      player.interaction.pointer(peach_pointer_phase(a), uint32_t(b), c, d, e, f, g);
      player.wakeInput();
      break;
    case WebWorldOp::frame:
      return player.frame(a);
    case WebWorldOp::detach:
      player.active = false;
      break;
    case WebWorldOp::destroy:
      players.erase(found);
      break;
    case WebWorldOp::cancel:
      player.interaction.cancel();
      player.wakeInput();
      break;
    case WebWorldOp::drain:
    case WebWorldOp::presented:
      break;
  }
  return 0;
}

JSValueRef typed(JSContextRef context, JSTypedArrayType type, const void* bytes, size_t count, size_t size,
    JSValueRef* exception) {
  const auto array = JSObjectMakeTypedArray(context, type, count, exception);
  if (array && count) std::memcpy(JSObjectGetTypedArrayBytesPtr(context, array, exception), bytes, count * size);
  return array;
}

JSValueRef Player::call(JSContextRef context, size_t count, const JSValueRef args[], JSValueRef* exception) {
  double op;
  if (!count || !jsc::integer(context, args[0], 17, op))
    return jsc::failure(context, exception, PEACH_E_INVALID);
  const auto undefined = JSValueMakeUndefined(context);
  switch (uint32_t(op)) {
    case 0: {
      double w, h;
      RenderTargets next;
      std::vector<RenderOutput> outputs;
      if (count != 4 || !jsc::integer(context, args[1], UINT32_MAX, w) ||
          !jsc::integer(context, args[2], UINT32_MAX, h) || !w || !h ||
          !peach::world::targets(Object{context, args[3], exception}, next) ||
          !peach::world::outputAssets(Object{context, args[3], exception}, outputs) || !renderer)
        break;
      width = uint32_t(w);
      height = uint32_t(h);
      targets = std::move(next);
      renderer->updateOutputs(std::move(outputs));
      active = true;
      dirty = true;
      wake();
      return undefined;
    }
    case 1: {
      std::array<float, 6> words;
      std::array<uint32_t, kFrameSlots> cameras;
      if (count != 4 || !Object{context, args[1], exception}.typed(kJSTypedArrayTypeFloat32Array, words) ||
          !Object{context, args[2], exception}.typed(kJSTypedArrayTypeUint32Array, cameras))
        break;
      const auto next = sceneSettings(words, cameras);
      if (!next) break;
      if (JSValueToBoolean(context, args[3]) && settings) interaction.acknowledge(settings->speed);
      settings = next;
      dirty = true;
      wake();
      return undefined;
    }
    case 2: {
      std::vector<Rows> rows(stats.begin(), stats.end());
      stats.clear();
      return typed(context, kJSTypedArrayTypeFloat64Array, rows.data(), rows.size() * Rows{}.size(),
          sizeof(double), exception);
    }
    case 3:
      active = false;
      host.wake(node, id, true);
      players.erase(id);
      return undefined;
    case 4:
      active = false;
      return undefined;
    case 5:
      if (count != 2 || !jsc::readLabels(context, args[1], interaction, exception)) break;
      return undefined;
    case 6: {
      RenderAssets next;
      if (count != 2 || !renderer || !peach::world::assets(Object{context, args[1], exception}, next)) break;
      renderer->updateResources(std::move(next));
      dirty = true;
      wake();
      return undefined;
    }
    case 7:
      if (count == 1) return jsc::drainPointers(context, interaction, exception);
      break;
    case 8:
      if (count != 1) break;
      interaction.cancel();
      return undefined;
    case 9: {
      if (count != 1) break;
      const auto camera = interaction.presented();
      if (!camera) return typed(context, kJSTypedArrayTypeFloat32Array, nullptr, 0, sizeof(float), exception);
      const std::array<float, 12> values{camera->position[0], camera->position[1], camera->position[2],
          camera->rotation[0], camera->rotation[1], camera->rotation[2], camera->rotation[3], camera->fov,
          camera->near, camera->far, camera->viewOffset[0], camera->viewOffset[1]};
      return typed(context, kJSTypedArrayTypeFloat32Array, values.data(), values.size(), sizeof(float), exception);
    }
    case 10:
      if (count != 2) break;
      onDemand = JSValueToBoolean(context, args[1]);
      dirty = true;
      wake();
      return undefined;
    case 11: {
      if (count == 1) {
        wakeOnStats = false;
        if (inputWake) JSValueUnprotect(host.context, std::exchange(inputWake, nullptr));
        return undefined;
      }
      if (count != 3 || !JSValueIsObject(context, args[1])) break;
      const auto callback = JSValueToObject(context, args[1], nullptr);
      if (!JSObjectIsFunction(context, callback) || inputWake) break;
      wakeOnStats = JSValueToBoolean(context, args[2]);
      if (hasPendingWork()) {
        wakeOnStats = false;
        return JSValueMakeBoolean(context, false);
      }
      JSValueProtect(host.context, callback);
      inputWake = callback;
      if (renderer && settling()) wake();
      return JSValueMakeBoolean(context, true);
    }
    case 12: {
      double entity;
      if (count != 2 || !jsc::integer(context, args[1], UINT32_MAX, entity)) break;
      const auto snapshot = interaction.snapshot(uint32_t(entity));
      return typed(context, kJSTypedArrayTypeFloat32Array, snapshot ? snapshot->data() : nullptr,
          snapshot ? snapshot->size() : 0, sizeof(float), exception);
    }
    case 13: {
      if (count != 1) break;
      if (assetRequests.empty()) return undefined;
      const auto ids = std::exchange(assetRequests, {});
      return typed(context, kJSTypedArrayTypeUint32Array, ids.data(), ids.size(), sizeof(uint32_t), exception);
    }
    case 14:
      // these hosts read no game controllers, so a world sees none connected
      if (count == 1) return typed(context, kJSTypedArrayTypeFloat32Array, nullptr, 0, sizeof(float), exception);
      break;
    case 15: {
      // a canvas pointer event the page forwards: phase, id, x, y, width, height, time, type, button, buttons
      std::array<double, 10> v;
      if (count != 11) break;
      for (size_t i = 0; i < v.size(); i++)
        if (!JSValueIsNumber(context, args[i + 1])) return jsc::failure(context, exception, PEACH_E_INVALID);
        else v[i] = JSValueToNumber(context, args[i + 1], exception);
      interaction.pointer(peach_pointer_phase(v[0]), uint32_t(v[1]), v[2], v[3], v[4], v[5], v[6],
          uint32_t(v[7]), int32_t(v[8]), uint32_t(v[9]));
      wakeInput();
      wake();
      return undefined;
    }
    case 16:
      if (count != 2) break;
      if (renderer) renderer->setProfiling(JSValueToBoolean(context, args[1]));
      return undefined;
    case 17: {
      if (count != 1) break;
      const auto passes = renderer ? renderer->profile() : std::span<const PassTiming>{};
      return typed(context, kJSTypedArrayTypeFloat32Array, passes.data(), passes.size() * 4,
          sizeof(float), exception);
    }
  }
  return *exception ? undefined : jsc::failure(context, exception, PEACH_E_INVALID);
}

JSClassRef playerClass() {
  static const auto klass = [] {
    auto definition = kJSClassDefinitionEmpty;
    definition.callAsFunction = [](JSContextRef context, JSObjectRef function, JSObjectRef, size_t count,
        const JSValueRef args[], JSValueRef* exception) -> JSValueRef {
      const auto found = players.find(uint32_t(uintptr_t(JSObjectGetPrivate(function))));
      if (found == players.end()) return jsc::failure(context, exception, PEACH_E_STATE);
      return found->second->call(context, count, args, exception);
    };
    return JSClassCreate(&definition);
  }();
  return klass;
}

}  // namespace

JSValueRef startPlayer(JSContextRef context, size_t count, const JSValueRef args[], PlayerHost host,
    uint32_t& id, JSValueRef* exception) {
  double value;
  std::array<uint32_t, RenderSchema::words> ids;
  RenderResources resource;
  if (count != 5 || !jsc::integer(context, args[0], 9007199254740991.0, value) || !value ||
      !JSValueIsString(context, args[2]) ||
      !Object{context, args[3], exception}.words(ids, RenderSchema::published) ||
      !std::all_of(ids.begin(), ids.end(), [](uint32_t id) { return id < 256; }) ||
      !resources(Object{context, args[4], exception}, resource))
    return *exception ? JSValueMakeUndefined(context) : jsc::failure(context, exception, PEACH_E_INVALID);
  auto* world = jsc::unwrap(context, args[1]);
  if (!world) return jsc::failure(context, exception, PEACH_E_INVALID);
  const auto shaderString = JSValueToStringCopy(context, args[2], exception);
  if (!shaderString) return JSValueMakeUndefined(context);
  std::string shader(JSStringGetMaximumUTF8CStringSize(shaderString), '\0');
  shader.resize(JSStringGetUTF8CString(shaderString, shader.data(), shader.size()) - 1);
  JSStringRelease(shaderString);
  const auto schema = RenderSchema::fromIds(ids);
  id = nextPlayer++;
  const bool pagePointers = host.pagePointers;
  auto player = std::make_unique<Player>(std::move(host), static_cast<peach_node>(value), id, world, schema);
  player->device = resource.device;
  player->renderer = std::make_unique<Renderer>(std::move(resource), schema,
      wgpu::StringView(shader.data(), shader.size()));
  player->interaction.setOnInput([key = id] { wakePlayer(key); });
  players.emplace(id, std::move(player));
  const auto function = JSObjectMake(context, playerClass(), reinterpret_cast<void*>(uintptr_t(id)));
  if (pagePointers) {
    const auto key = JSStringCreateWithUTF8CString("pagePointers");
    JSObjectSetProperty(context, function, key, JSValueMakeBoolean(context, true), kJSPropertyAttributeReadOnly, nullptr);
    JSStringRelease(key);
  }
  return function;
}

double playerEvent(uint32_t owner, WebWorldOp op, double a, double b, double c, double d, double e,
    double f, double g) {
  return event(owner, op, a, b, c, d, e, f, g);
}

bool playerFrames(double time) {
  bool running = false;
  for (auto& [id, player] : players) running |= player->frame(time);
  return running;
}

}  // namespace peach::world

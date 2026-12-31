#include "interaction.h"
#include "player-records.h"
#include "../../native/core/input/world_web.h"

#include <algorithm>
#include <array>
#include <cstring>
#include <emscripten.h>
#include <limits>

using namespace peach::world;

using Ref = __externref_t;

extern "C" {
void* peach_webgpu_import(Ref);
Ref peach_webgpu_ref(const void*);
void peach_webgpu_release(void*);
WGPUTexture peach_webgpu_canvas_texture(const void*);
bool __attribute__((import_name("peach_gpu_sameValue"))) sameValue(Ref, Ref);
Ref __attribute__((import_name("peach_gpu_apply"))) apply(Ref, Ref, Ref);
bool __attribute__((import_name("peach_gpu_setValue"))) setValue(Ref, Ref, Ref);
bool __attribute__((import_name("peach_gpu_setIndex"))) setIndex(Ref, uint32_t, Ref);
Ref world_property(Ref, const char*, size_t);
Ref world_index(Ref, uint32_t);
double world_number(Ref);
bool world_boolean(Ref);
bool world_absent(Ref);
bool world_is_array(Ref);
void world_invoke(Ref);
void world_read_timestamps(Ref, uint32_t, uint64_t*, void*, uint32_t);
}

namespace {

struct Release {
  void operator()(void* handle) const { peach_webgpu_release(handle); }
};
using Handle = std::unique_ptr<void, Release>;

Handle retain(Ref value) {
  return Handle(peach_webgpu_import(value));
}

struct Object {
  Handle handle;
  explicit Object(Ref value) : handle(retain(value)) {}
  Ref ref() const { return peach_webgpu_ref(handle.get()); }
  Object get(std::string_view name) const { return Object(world_property(ref(), name.data(), name.size())); }
  Object at(uint32_t index) const { return Object(world_index(ref(), index)); }
  uint32_t count() const { return world_is_array(ref()) ? get("length").number() : 0; }
  uint32_t number() const {
    const double number = world_number(ref());
    return number >= 0 && number <= UINT32_MAX && std::trunc(number) == number ? uint32_t(number) : 0;
  }
  float scalar() const { return float(world_number(ref())); }
  bool boolean() const { return world_boolean(ref()); }
  bool absent() const { return world_absent(ref()); }

  template <typename T>
  bool gpu(T& out, bool optional = false) && {
    if (absent()) return optional;
    out = T::Acquire(static_cast<decltype(out.Get())>(handle.release()));
    return out != nullptr;
  }
};

bool sameBinding(const void* a, const void* b) {
  return sameValue(peach_webgpu_ref(a), peach_webgpu_ref(b));
}

// importing the same browser object twice gives it two native handles.
// resolve shared bindings once at asset load so draw passes can compare handles.
void shareBindings(RenderAssets& assets) {
  const auto share = [](auto& binding, const auto& previous) {
    if (binding && previous && sameBinding(binding.Get(), previous.Get()))
      binding = previous;
  };
  const auto sharePasses = [&](auto& material, const auto& previous) {
    share(material.scene, previous.scene);
    share(material.reflection, previous.reflection);
    share(material.motion, previous.motion);
    share(material.display, previous.display);
  };
  for (size_t i = 1; i < assets.meshes.size(); ++i)
    share(assets.meshes[i].attrs, assets.meshes[i - 1].attrs);
  for (size_t i = 1; i < assets.materials.size(); ++i) {
    auto& material = assets.materials[i];
    const auto& previous = assets.materials[i - 1];
    sharePasses(material, previous);
    if (material.skin && previous.skin) sharePasses(*material.skin, *previous.skin);
    for (size_t j = 0; j < material.shadowVariants.size(); ++j)
      share(material.shadowVariants[j], previous.shadowVariants[j]);
  }
}

using Rows = std::array<double, 9>;

struct Player {
  explicit Player(peach_world* source, const uint32_t* schema, uint32_t pickable,
      uint32_t target, uint32_t background, uint32_t orbit)
      : world(source, peach_world_destroy),
        interaction(schema[0], pickable, schema[2], target, background, orbit) {
    peach_world_retain(source);
  }

  std::unique_ptr<peach_world, decltype(&peach_world_destroy)> world;
  Interaction interaction;
  std::unique_ptr<Renderer> renderer;
  std::optional<SceneSettings> settings;
  RenderTargets target;
  std::vector<double> pointers;
  std::vector<uint32_t> assetRequests;
  std::vector<Rows> stats;
  uint32_t statsAt = 0;
  bool active = false;
  bool dirty = true;
  bool onDemand = false;
  bool wakeOnStats = false;
  uint32_t maxInFlight = 0;
  uint32_t sentFrames = 0;
  uint32_t ackedFrames = 0;
  bool waitingCapacity = false;
  double lastFrame = 0;
  Handle context, canvas, port, transfer, post, message, transferList, messageArgs;
  Handle bitmapKey, emptyArgs, inputWake;

  bool hasPendingWork() {
    return !assetRequests.empty() || (wakeOnStats && !stats.empty()) || interaction.hasPendingInput();
  }

  void wakeInput() {
    if (!inputWake || !hasPendingWork()) return;
    const auto wake = std::move(inputWake);
    world_invoke(peach_webgpu_ref(wake.get()));
  }

  void publish() const {
    const auto image = apply(peach_webgpu_ref(transfer.get()), peach_webgpu_ref(canvas.get()),
        peach_webgpu_ref(emptyArgs.get()));
    const auto args = peach_webgpu_ref(messageArgs.get());
    const auto value = peach_webgpu_ref(message.get());
    const auto key = peach_webgpu_ref(bitmapKey.get());
    setValue(value, key, image);
    const auto list = peach_webgpu_ref(transferList.get());
    setIndex(list, 0, image);
    apply(peach_webgpu_ref(post.get()), peach_webgpu_ref(port.get()), args);
    setValue(value, key, __builtin_wasm_ref_null_extern());
    setIndex(list, 0, __builtin_wasm_ref_null_extern());
  }

  bool isRunning() const {
    return (!onDemand && settings->speed > 0) || interaction.hasCameraMotion();
  }

  // perf: a capped view publishes each pose. extra light probe and taa
  // frames are only needed once its simulation has armed an idle wake.
  bool settling() const {
    return renderer->settling() && (!onDemand || inputWake);
  }

  bool hasPendingFrame() const {
    return active && settings && (dirty || isRunning() || settling());
  }

  bool overCapacity() const {
    return maxInFlight && uint32_t(sentFrames - ackedFrames) >= maxInFlight;
  }

  bool frame(double time) {
    if (!hasPendingFrame()) return false;
    if (overCapacity()) {
      waitingCapacity = true;
      return false;
    }
    waitingCapacity = false;
    const bool running = isRunning();
    if (dirty || running) renderer->wake();
    dirty = false;
    const auto ticks = readTicks(world.get());
    if (!ticks.current) return running;
    const auto started = std::chrono::steady_clock::now();
    const auto texture = wgpu::Texture::Acquire(peach_webgpu_canvas_texture(context.get()));
    const auto result = renderer->draw(ticks, *settings, target, texture, started, interaction);
    if (!result) return running;
    interaction.publish(ticks, *result);
    auto requested = renderer->takeAssetRequests();
    if (!requested.empty()) assetRequests = std::move(requested);
    if (port) {
      if (maxInFlight) ++sentFrames;
      publish();
    }
    const double interval = lastFrame ? time - lastFrame : 0;
    lastFrame = time;
    const auto elapsed = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    const auto timestamp = std::chrono::duration<double, std::milli>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    const Rows sample{interval, elapsed, double(result->draws), double(result->instances), timestamp,
        std::atan2(-result->camera.forward[0], -result->camera.forward[2]),
        double(result->tilesUsed), double(result->lightsDropped), double(result->cachedSkips)};
    if (stats.size() == 256) {
      stats[statsAt] = sample;
      statsAt = (statsAt + 1) % stats.size();
    } else {
      stats.push_back(sample);
    }
    wakeInput();
    const bool more = running || settling();
    if (more && overCapacity()) {
      waitingCapacity = true;
      return false;
    }
    return more;
  }
};

bool validSchema(const uint32_t* schema, size_t count) {
  return schema && std::all_of(schema, schema + count, [](uint32_t id) { return id < 256; });
}

}

extern "C" {

EMSCRIPTEN_KEEPALIVE peach_world* peach_web_world_create(uint32_t capacity) {
  peach_world* world = nullptr;
  return create(capacity, &world) == PEACH_OK ? world : nullptr;
}

EMSCRIPTEN_KEEPALIVE peach_status peach_web_world_animation_asset(peach_world* world, uint32_t id,
    const uint32_t* words, size_t count) {
  return animationAsset(world, id, {words, count});
}

EMSCRIPTEN_KEEPALIVE peach_status peach_web_world_animate(peach_world* world, float dt,
    uint32_t* words, size_t count) {
  return animate(world, dt, {words, count});
}

EMSCRIPTEN_KEEPALIVE Player* peach_web_world_renderer(peach_world* world, const uint32_t* schema,
    size_t schemaWords, const char* shader, size_t shaderLength, Ref input, Ref canvas, Ref context, Ref port, Ref args,
    Ref bitmapKey, Ref emptyArgs) {
  RenderResources render;
  if (!world || schemaWords < RenderSchema::published || !validSchema(schema, std::min(schemaWords, RenderSchema::words)) ||
      !shaderLength || !resources(Object(input), render))
    return nullptr;
  render.directDraws = Object(input).get("directDraws").boolean();
  render.adaptiveDirect = Object(input).get("adaptiveDirect").boolean();
  render.sameBinding = sameBinding;
  shareBindings(render);
  const std::span<const uint32_t> renderIds(schema, schemaWords);
  const auto renderSchema = RenderSchema::fromIds(renderIds);
  const uint32_t interactionBase[]{renderSchema.transform, 0, renderSchema.hidden};
  auto player = std::make_unique<Player>(world, interactionBase, renderSchema.pickable,
      renderSchema.pointerTarget, renderSchema.pointerBackground, renderSchema.orbitController);
  render.readTimestamps = [](WGPUBuffer buffer, uint32_t bytes, uint64_t* out, void* ctx, uint32_t slot) {
    world_read_timestamps(peach_webgpu_ref(buffer), bytes, out, ctx, slot);
  };
  render.timestampContext = player.get();
  player->renderer = std::make_unique<Renderer>(std::move(render),
      renderSchema, wgpu::StringView(shader, shaderLength));
  player->canvas = retain(canvas);
  player->context = retain(context);
  if (!world_absent(port)) {
    player->port = retain(port);
    player->transfer = Object(canvas).get("transferToImageBitmap").handle;
    player->post = Object(port).get("postMessage").handle;
    player->messageArgs = retain(args);
    player->message = retain(world_index(args, 0));
    player->transferList = retain(world_index(args, 1));
    player->bitmapKey = retain(bitmapKey);
    player->emptyArgs = retain(emptyArgs);
  }
  return player.release();
}

EMSCRIPTEN_KEEPALIVE int peach_web_world_targets(Player* player, Ref input) {
  RenderTargets render;
  std::vector<RenderOutput> outputs;
  if (!player->renderer || !targets(Object(input), render) || !outputAssets(Object(input), outputs))
    return PEACH_E_INVALID;
  player->target = std::move(render);
  player->renderer->updateOutputs(std::move(outputs));
  player->active = true;
  player->dirty = true;
  return PEACH_OK;
}

EMSCRIPTEN_KEEPALIVE int peach_web_world_settings(Player* player, const float* words,
    const uint32_t* cameras, bool acknowledged) {
  const auto next = sceneSettings(std::span<const float, 6>(words, 6),
      std::span<const uint32_t, kFrameSlots>(cameras, kFrameSlots));
  if (!next) return PEACH_E_INVALID;
  if (acknowledged && player->settings) player->interaction.acknowledge(player->settings->speed);
  player->settings = next;
  player->dirty = true;
  return PEACH_OK;
}

EMSCRIPTEN_KEEPALIVE size_t peach_web_world_snapshot(Player* player, uint32_t entity, float* out) {
  const auto snapshot = player->interaction.snapshot(entity);
  if (!snapshot) return 0;
  std::memcpy(out, snapshot->data(), sizeof(*snapshot));
  return snapshot->size();
}

EMSCRIPTEN_KEEPALIVE int peach_web_world_assets(Player* player, Ref input) {
  RenderAssets render;
  if (!player->renderer || !assets(Object(input), render)) return PEACH_E_INVALID;
  shareBindings(render);
  player->renderer->updateResources(std::move(render));
  // the view requests a tick for asset changes. settings publish the updated
  // pose, so a sleeping player needn't present the old one in between.
  return PEACH_OK;
}

EMSCRIPTEN_KEEPALIVE void peach_web_world_labels(Player* player, const uint32_t* rows, size_t count,
    const char* bytes) {
  std::map<uint32_t, std::string> labels;
  for (size_t i = 0; i < count; ++i) {
    const auto* row = rows + 3 * i;
    if (row[2]) labels.emplace(row[0], std::string(bytes + row[1], row[2]));
  }
  player->interaction.labels(std::move(labels));
}

EMSCRIPTEN_KEEPALIVE size_t peach_web_world_stats(Player* player, double* out) {
  auto& stats = player->stats;
  const size_t count = stats.size() * std::tuple_size_v<Rows>;
  if (count) {
    const auto at = player->statsAt;
    const auto tail = stats.size() - at;
    auto* rows = reinterpret_cast<Rows*>(out);
    std::memcpy(rows, stats.data() + at, tail * sizeof(Rows));
    if (at) std::memcpy(rows + tail, stats.data(), at * sizeof(Rows));
  }
  stats.clear();
  player->statsAt = 0;
  return count;
}

EMSCRIPTEN_KEEPALIVE void peach_web_world_pause(Player* player) { player->active = false; }

EMSCRIPTEN_KEEPALIVE void peach_web_world_demand(Player* player, bool onDemand) {
  player->onDemand = onDemand;
  player->dirty = true;
}

EMSCRIPTEN_KEEPALIVE void peach_web_world_frame_limit(Player* player, uint32_t maxInFlight) {
  player->maxInFlight = maxInFlight;
}

// the simulation and port both sample progress: -1 full, 0 ready, 1 ready and needs a wake.
EMSCRIPTEN_KEEPALIVE int peach_web_world_ack_frame(Player* player, uint32_t count) {
  if (int32_t(count - player->ackedFrames) > 0) player->ackedFrames = count;
  if (player->overCapacity()) return -1;
  if (!player->waitingCapacity) return 0;
  player->waitingCapacity = false;
  return player->hasPendingFrame();
}

EMSCRIPTEN_KEEPALIVE bool peach_web_world_input_wake(Player* player, Ref callback, bool report) {
  if (world_absent(callback)) {
    player->inputWake.reset();
    return false;
  }
  player->wakeOnStats = report;
  if (player->hasPendingWork()) return false;
  player->inputWake = retain(callback);
  return true;
}

EMSCRIPTEN_KEEPALIVE size_t peach_web_world_asset_requests(Player* player, uint32_t* out) {
  const auto length = player->assetRequests.size();
  if (length && out) {
    std::memcpy(out, player->assetRequests.data(), length * sizeof(uint32_t));
    player->assetRequests.clear();
  }
  return length;
}

EMSCRIPTEN_KEEPALIVE void peach_web_world_profile_enable(Player* player, bool enabled) {
  if (player->renderer) player->renderer->setProfiling(enabled);
}

EMSCRIPTEN_KEEPALIVE void peach_web_world_profile_done(Player* player, uint32_t slot, bool ok) {
  if (player->renderer) player->renderer->completeProfileSlot(slot, ok);
}

EMSCRIPTEN_KEEPALIVE size_t peach_web_world_profile(Player* player, float* out) {
  if (!player->renderer) return 0;
  const auto passes = player->renderer->profile();
  if (out && !passes.empty()) std::memcpy(out, passes.data(), passes.size_bytes());
  return passes.size() * 4;
}

EMSCRIPTEN_KEEPALIVE void peach_web_world_browser_pointer(Player* player, peach_pointer_phase phase,
    uint32_t id, double x, double y, double width, double height, double time, uint32_t type,
    int32_t button, uint32_t buttons) {
  player->interaction.pointer(phase, id, x, y, width, height, time, type, button, buttons);
  player->wakeInput();
}

EMSCRIPTEN_KEEPALIVE double peach_web_world_event(uint32_t owner, WebWorldOp op,
    double a, double b, double c, double d, double e, double f, double g) {
  auto* player = reinterpret_cast<Player*>(owner);
  switch (op) {
    case WebWorldOp::pointer:
      player->interaction.pointer(peach_pointer_phase(a), uint32_t(b), c, d, e, f, g);
      player->wakeInput();
      break;
    case WebWorldOp::frame:
      return player->frame(a);
    case WebWorldOp::detach:
      player->active = false;
      break;
    case WebWorldOp::destroy:
      delete player;
      break;
    case WebWorldOp::drain:
      if (!a) {
        player->pointers = player->interaction.drain();
        return player->pointers.size();
      }
      std::memcpy(reinterpret_cast<void*>(uint32_t(a)), player->pointers.data(),
          player->pointers.size() * sizeof(double));
      player->pointers.clear();
      break;
    case WebWorldOp::cancel:
      player->interaction.cancel();
      player->wakeInput();
      break;
    case WebWorldOp::presented: {
      const auto camera = player->interaction.presented();
      if (!camera) return 0;
      const std::array<float, 12> values{camera->position[0], camera->position[1], camera->position[2],
          camera->rotation[0], camera->rotation[1], camera->rotation[2], camera->rotation[3],
          camera->fov, camera->near, camera->far, camera->viewOffset[0], camera->viewOffset[1]};
      std::memcpy(reinterpret_cast<void*>(uint32_t(a)), values.data(), sizeof(values));
      return values.size();
    }
  }
  return 0;
}
}

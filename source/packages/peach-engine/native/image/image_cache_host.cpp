// the image cache's engine side: the node and key bookkeeping in
// image_cache.cpp, the images nodes hold for native paint, and the reads and
// writes src/engine/native-image-pipeline.ts makes. every promise, browser
// image and host object lives in that typescript file; images held here come
// with their typescript object as a handle and their SkImage pointer.
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "../core/atomic_word.h"
#include "image_cache.h"
#include "../animation/animation_clock.h"
#include "bitmap_gamut.h"
#include "image_frames.h"
#include "image_geometry.h"
#include "image_gpu_bridge.h"
#include "image_node_lifecycle.h"
#ifndef PEACH_GUEST
#include "image_paint_host.h"
#include "../paint/image_paint.h"
#endif
#include "image_request.h"
#include "../core/host_handle.h"
#include "../core/host_import.h"
#include "../core/image_record.h"
#include "../core/inspect_visibility_host.h"
#include "../core/node_record_columns.h"
#include "../core/pixel_surface.h"
#include "../core/scene_client.h"
#include "../core/scene_slots.h"
#include "../core/style/layout_style.h"
#include "../core/style/style_store.h"
#include "../core/style/visual_style.h"
#include "../core/txn.h"
#include "../core/value_codec.h"
#include "../gif/abi.h"
#include "src/core/SkChecksum.h"
#include "../layout/style_record.h"
#include "../paint/boundary_policy.h"
#include "../paint/paint_facts.h"
#include "../paint/paint_values.h"
#include "../paint/walk_order.h"
#include "texture_mips.h"
#include "../scene_table.h"
#include "include/core/SkColorSpace.h"
#include "include/core/SkData.h"
#include "include/core/SkImage.h"
#include "include/core/SkImageGenerator.h"
#include "include/core/SkPixmap.h"
#include "../core/uikit_commit.h"
#include "include/codec/SkCodec.h"
#ifdef PEACH_GUEST
#include "include/core/SkCanvas.h"
#include "include/core/SkStream.h"
#include "include/core/SkSurface.h"
#include "modules/svg/include/SkSVGDOM.h"
#endif

extern "C" int peach_scene_dirty(int slot, int kind, int geometry);
extern "C" bool peach_scene_image_is_live(int slot);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
extern "C" __attribute__((weak)) void peach_compositor_mark_surface_dirty(
    uint32_t surface, int slot);
extern "C" void peach_image_invalidate_retained(int slot);
extern "C" __attribute__((weak)) SkImage* peach_gpu_bridge_pixel_image(
    const uint8_t* pixels, uint32_t width, uint32_t height, int opaque, bool mipmapped);
extern "C" __attribute__((weak)) SkImage* peach_gpu_bridge_texture_image(
    void* texture, uint32_t width, uint32_t height);
namespace peach_image {
__attribute__((weak)) void retireCachedBitmap(const std::string& key, const SkImage* image);
}
#endif
extern "C" void peach_scene_mark_paint_dirty(int slot, int kind, int geometry);
extern "C" void peach_scene_drop_leaf(int slot);
extern "C" void peach_host_release_unpainted_images();
extern "C" int peach_image_node_policy(int kind, int slot);
extern "C" int peach_host_edit_boundary(peach_node node, int mutation, int invalidate, int cause);
extern "C" uint32_t peach_paint_intern(const char* bytes, int length);

namespace peach::composite {
// hosts without a compositor own no captures; apple's linker rejects a missing weak symbol
__attribute__((weak)) std::pair<uint32_t, int> webViewFrameOwner(int) { return {}; }
__attribute__((weak)) void damageWebViewOwner(std::string_view surfaceId, int generation, int slot);
}  // namespace peach::composite

int peach_image::cache_node_id(int slot, int tag) {
  return peach_core_scene::sceneImported(slot) ? ~slot : tag;
}

bool peach_image::own_screen_detached(int slot) {
  if (slot < 0) return false;
  const auto& facts = peach_paint::nodeFacts(slot);
  return (facts.flags & (peach_paint::kNodeHidden | peach_paint::kNodeDetached)) ||
      peach_style_store::visualDisplay(slot) == peach_layout_style::kEnum_display_none;
}

bool peach_image::in_detached_screen(int slot) {
  auto* nodes = peach_core_txn::sceneNodeTable();
  if (!nodes) return false;
  for (int depth = 0; slot >= 0 && depth < 1024; ++depth) {
    if (peach_image::own_screen_detached(slot)) return true;
    const auto* current = nodes->record(nodes->handle(slot));
    if (!current) break;
    slot = nodes->resolve(current->parent);
  }
  return false;
}

namespace {
using peach::services::Value;

peach_image::ImageCache& cache() { return peach_image::image_cache(); }
peach_image::ImageRequests& requests() { return peach_image::image_requests(); }
int image_kit_version = 0;
double image_render_dpr = 0;
bool queue_kicked = false;
#ifndef PEACH_GUEST
uint64_t image_kick_cursor = 0;
bool image_kick_has_runnable = false;
std::unordered_map<int, double> image_queued_dpr;

void note_queued_node(int id) {
  image_kick_has_runnable = true;
  if (image_render_dpr > 0) image_queued_dpr[id] = image_render_dpr;
}

bool set_queued_node(int id, bool queued) {
  if (queued) {
    if (cache().node_detached(id) && cache().load_state(id).ended && !cache().active_load(id))
      return false;
    if (cache().node_queue(id)) note_queued_node(id);
    else if (image_render_dpr > 0) image_queued_dpr.try_emplace(id, image_render_dpr);
    return true;
  }
  image_queued_dpr.erase(id);
  return cache().node_set_queued(id, false);
}

int cache_node_slot(int id);

double queued_node_render_dpr(int id, double fallback_dpr) {
  if (auto* table = peach_core_txn::sceneNodeTable()) {
    const int slot = cache_node_slot(id);
    for (int cur = slot; cur >= 0 && size_t(cur) < table->capacity();
         cur = table->integers(cur)[peach_scene::kParent]) {
      if (const auto it = peach_paint::paintRootFacts.find(cur);
          it != peach_paint::paintRootFacts.end() && it->second.imageDpr > 0) {
        return it->second.imageDpr;
      }
    }
  }
  if (const auto it = image_queued_dpr.find(id); it != image_queued_dpr.end() && it->second > 0)
    return it->second;
  return fallback_dpr;
}
#endif
#ifndef PEACH_GUEST
bool image_replaced = false;
#ifdef __EMSCRIPTEN__
int image_host_state = 0;
#else
int image_host_state = -1;
#endif
#endif

const bool image_refs = [] {
  cache().retain_image = [](void* image) { static_cast<SkImage*>(image)->ref(); };
  cache().release_image = [](const std::string& key, void* image) {
    auto* prior = static_cast<SkImage*>(image);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
    if (peach_image::retireCachedBitmap) peach_image::retireCachedBitmap(key, prior);
#endif
    prior->unref();
  };
  return true;
}();

std::string text(const uint8_t* bytes) { return peach::value::decode(bytes).text; }
std::optional<std::string> optional_text(const Value& value) {
  return value.kind == PEACH_SERVICE_TEXT ? std::optional<std::string>(value.text) : std::nullopt;
}
Value optional_value(const std::optional<std::string>& value) { return value ? Value(*value) : Value(); }
#ifndef PEACH_GUEST
int host_flags() {
  return image_host_state >= 0 ? image_host_state : 3;
}
bool host_bound() { return (host_flags() & 1) != 0; }
bool host_loads() { return (host_flags() & 3) == 3; }
#endif

struct HostHeldImage : peach_image::HeldImage {
  HostHeldImage(peach_handle handle, SkImage* pointer, int version, bool mipmapped)
      : HeldImage{pointer, version, mipmapped}, wrapper(handle), retained(sk_ref_sp(pointer)) {}
  peach::HostHandle wrapper;
  sk_sp<SkImage> retained;
};

std::unordered_map<std::string, std::shared_ptr<peach_image::DeviceFrameSlot>> device_frames;
// scoped keys handed out for a channel before anything presented to it
std::unordered_map<std::string, std::unordered_set<std::string>> unpresented_scopes;

const HostHeldImage* held_image(int id) { return static_cast<const HostHeldImage*>(cache().held_image(id)); }

int cache_node_slot(int id) {
  const auto* table = peach_core_txn::sceneNodeTable();
  if (!table) return -1;
  if (id >= 0) return table->authoredSlot(id);
  const int slot = ~id;
  return peach_core_scene::sceneImported(slot) && table->resolve(table->handle(slot)) == slot ? slot : -1;
}

bool queued_node_in_root(int id, int root) {
  if (root < 0) return true;
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table) return false;
  const int slot = cache_node_slot(id);
  for (int cur = slot, depth = 0; cur >= 0 && size_t(cur) < table->capacity() && depth < 1024;
       cur = table->integers(cur)[peach_scene::kParent], ++depth) {
    if (cur == root) return true;
  }
  return false;
}

int has_queued_node_in_root(int root) {
  const int count = *cache().queued_count_address();
  if (!count) return 0;
  if (root < 0) return count;
  for (const auto& [_, id] : cache().queued_nodes())
    if (queued_node_in_root(id, root)) return 1;
  return 0;
}

#ifndef PEACH_GUEST
bool native_image_reveal(int slot) {
  return (host_flags() & 8) && peach_inspect_host::imageNodeVisibleReveal(slot);
}

bool host_image_reveal(int id) {
  return native_image_reveal(cache_node_slot(id));
}
#endif

int cached_held_entry(const peach_image::HeldImage* held, const std::string& key) {
  if (!held || held->version != image_kit_version) return 0;
  const int entry = cache().cached_entry(key);
  return entry && cache().entry_image(entry) == held->image ? entry : 0;
}

// a live channel can go quiet and resume without a paint to bind its readers again.
void clear_held_image(int id, int slot, const std::string& waitingKey = {}) {
  if (cache().held_image(id) && slot >= 0) peach_scene_drop_leaf(slot);
  cache().set_held_image(id, nullptr);
  cache().node_hold(id, waitingKey, false, false);
}

void flush_detached_images() {
  auto* table = peach_core_txn::sceneNodeTable();
  for (const int id : cache().take_detached()) {
    const int slot = cache_node_slot(id);
    clear_held_image(id, slot);
    if (slot >= 0) {
      static const int cause = peach_paint_intern("image-evict", sizeof("image-evict") - 1);
      peach_host_edit_boundary(table->handle(slot), 0, 1, cause);
    }
  }
}

bool drop_cache_entry(const std::string& key) {
  if (!cache().drop_cache(key)) return false;
  flush_detached_images();
  return true;
}

bool demote_cache_entry(const std::string& key) {
  if (!cache().demote(key)) return false;
  flush_detached_images();
  return true;
}

void drop_cached_image(const std::string& key) {
  drop_cache_entry(key);
}
void drop_pending_image(const std::string& key) {
  cache().drop_pending(key);
}
void demote_cached_image(const std::string& key) {
  demote_cache_entry(key);
}

std::unordered_map<std::string, int> deferred_demote_keys;

void defer_demote_cached_image(const std::string& key) {
  if (key.empty()) return;
  deferred_demote_keys[key] = cache().entry_paint_owner(key);
}

void flush_deferred_demotes(int finished_owner) {
  for (auto it = deferred_demote_keys.begin(); it != deferred_demote_keys.end();) {
    if (it->second != 0 && finished_owner != 0 && it->second != finished_owner) {
      ++it;
      continue;
    }
    std::string key = it->first;
    it = deferred_demote_keys.erase(it);
    if (!cache().key_active(key) && !peach_image::hasIndependentImageLifetime(key))
      demote_cached_image(key);
  }
}

void finish_eviction() {
#ifdef PEACH_GUEST
  while (cache().job_next([](int) { return false; })) flush_detached_images();
#else
  const auto visible = [](int id) {
    const int slot = cache_node_slot(id);
    return peach_inspect_host::imageNodeReachesWindow(slot) || native_image_reveal(slot);
  };
  while (cache().job_next(visible)) flush_detached_images();
#endif
}

void evict_images(const std::string& key) {
  if (!cache().needs_evict()) return;
  const auto& device = peach_core_scene::sceneDevice();
  cache().job_evict(key, device.width * device.height * device.scale * device.scale);
  finish_eviction();
}

void clear_current(int id, int slot) {
  clear_held_image(id, slot);
  const auto file = cache().load_state(id).file_source_key;
  if (file) {
    for (const auto& key : cache().prefix_keys(*file)) drop_cached_image(key);
    const auto request = cache().load_state(id).request_key;
    if (request) drop_pending_image(*request);
  }
  cache().load_clear_file(id);
}

void abort_node_load(int id) {
  const auto load = cache().active_load(id);
  if (!load) return;
  cache().set_active_load(id, 0);
#if !defined(PEACH_GUEST) && !defined(PEACH_CORE_ABI)
  peach_image::cancelNodeDecode(id);
#endif
}

void invalidate_request(int id) {
  abort_node_load(id);
  cache().load_invalidate(id);
}

#ifndef PEACH_GUEST
void queue_root_images(int root) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || !host_loads() || size_t(root) >= table->capacity() ||
      !table->record(table->handle(root))) return;
  const auto image = peach_paint::paintField("image");
  std::vector<int> ordered;
  std::vector<int> pending{root};
  while (!pending.empty()) {
    const int slot = pending.back();
    pending.pop_back();
    const auto* node = table->integers(slot);
    if (node[peach_scene::kTag] > 0 && peach_paint::nodeFacts(slot).kind == image)
      ordered.push_back(peach_image::cache_node_id(slot, node[peach_scene::kTag]));
    for (int child = node[peach_scene::kFirstChild]; child >= 0;
         child = table->integers(child)[peach_scene::kNextSibling])
      pending.push_back(child);
  }
  std::sort(ordered.begin(), ordered.end());
  for (int id : ordered) set_queued_node(id, true);
}

bool image_load_in_flight(int root) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || root == -1) return false;
  const auto ancestor = root < 0 ? PEACH_NODE_NONE : table->handle(root);
  for (const auto& [_, id] : cache().queued_nodes()) {
    const int slot = cache_node_slot(id);
    if (slot < 0) continue;
    const auto& load = cache().load_state(id);
    if (root >= 0) {
      if (!ancestor || !cache().node_reached(id) ||
          (load.source_key && requests().retry_pending(*load.source_key))) continue;
      auto node = table->handle(slot);
      while (node && node != ancestor) {
        const auto* record = table->record(node);
        node = record ? record->parent : PEACH_NODE_NONE;
      }
      if (!node) continue;
    }
    if (cache().active_load(id) ||
        (load.request_key &&
#ifndef PEACH_CORE_ABI
         peach_image::hasPendingDecodeForKey(*load.request_key)
#else
         false
#endif
        ))
      return true;
  }
  return false;
}

#endif

bool has_authored_image_source(const peach_paint::PaintValue& value) {
  return value.kind != peach_paint::kUndefined && value.kind != peach_paint::kNull;
}

const peach_paint::PaintValue& authored_image_source(int slot) {
  const auto& props = peach_paint::nodeProps(slot);
  for (const auto* key : {"posterSource", "poster", "source"}) {
    const auto& value = props.get(key);
    if (has_authored_image_source(value)) return value;
  }
  return props.get("src");
}

const std::string* image_source_uri(const peach_paint::PaintValue& source) {
  using namespace peach_paint;
  if (source.kind == kString) return &source.text;
  if (source.kind != kObject) return nullptr;
  const auto& primary = source.get("uri");
  if (primary.kind == kString) return &primary.text;
  const auto& fallback = source.get("default");
  return fallback.kind == kString ? &fallback.text : nullptr;
}

peach_image::RemoteImageHeaders image_source_headers(const peach_paint::PaintValue& source) {
  const auto& entries = source.get("headers").elements;
  peach_image::RemoteImageHeaders headers;
  headers.reserve(entries.size() / 2);
  for (size_t i = 1; i < entries.size(); i += 2)
    headers.emplace_back(entries[i - 1].text, entries[i].text);
  return headers;
}

std::string scoped_device_frame_key(int slot, std::string_view uri) {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  if (const uint32_t receiver = peach_core_scene::remoteReceiver(slot)) {
    // the app's WebGPU stream outlives the image scopes of its scene
    auto streamed = "live:" + peach_image::scopedLiveFrameChannel(
        peach_image::gpuStreamScope(receiver), uri.substr(5));
    const auto* scope = peach_core_scene::remoteImageScope(slot);
    if (!scope || device_frames.contains(streamed)) return streamed;
    auto key = "live:" + peach_image::scopedLiveFrameChannel(*scope, uri.substr(5));
    if (!device_frames.contains(key)) unpresented_scopes[std::move(streamed)].insert(key);
    return key;
  }
#endif
  return {};
}

bool bind_device_frame_slot(int id, int slot, bool drop_on_change, std::string* out_uri,
                            std::shared_ptr<const peach_image::DeviceFrameSlot>* out_slot) {
  const auto& authored = authored_image_source(slot);
  const auto& source = authored.kind == peach_paint::kArray && authored.elements.size() == 1
      ? authored.elements.front() : authored;
  const auto* uri = image_source_uri(source);
  auto* table = peach_core_txn::sceneNodeTable();
  const auto* layout = table ? table->doubles(slot) : nullptr;
  if (!uri || !source.get("headers").elements.empty() || !layout ||
      (layout[peach_scene::kWidth] == 0 && layout[peach_scene::kHeight] == 0)) return false;
  const bool live = uri->starts_with("live:");
  const auto scoped = live ? scoped_device_frame_key(slot, *uri) : std::string{};
  const auto& key = scoped.empty() ? *uri : scoped;
  if (live && cache().node_key(id) != key) {
    clear_held_image(id, slot);
    cache().load_source(id, *uri, *uri, std::nullopt);
    cache().load_start(id);
    cache().node_hold(id, key, false, false);
  }
  const auto& load = cache().load_state(id);
  if (!load.started || !load.uri || *load.uri != *uri || !load.source_key ||
      *load.uri != *load.source_key) return false;
  const auto frame = device_frames.find(key);
  const bool empty = frame == device_frames.end();
  if (empty) {
    // a registered reader has nothing to upload until its channel publishes.
    if (!live || held_image(id)) return false;
  } else if (!frame->second || !frame->second->held ||
             frame->second->held->version != image_kit_version) return false;
  if (empty) {
    if (out_slot) out_slot->reset();
    return true;
  }
  const auto* held = held_image(id);
  const auto& next = frame->second->held;
  if (!held || held->image != next->image || held->version != next->version) {
    cache().set_held_image(id, next);
    if (cache().node_key(id) != key) cache().node_hold(id, key, false, true);
    if (drop_on_change) peach_scene_drop_leaf(slot);
  } else if (cache().node_key(id) != key) {
    cache().node_hold(id, key, false, true);
  }
  if (out_uri) *out_uri = key;
  if (out_slot) *out_slot = frame->second;
  return true;
}

const peach_paint::PaintValue& select_authored_image(int slot, double scale, bool rtl = false) {
  using namespace peach_paint;
  const auto& source = authored_image_source(slot);
  if (source.kind != kArray) return source;
  if (source.elements.size() == 1) return source.elements.front();
  const auto* frame = peach_core_txn::sceneNodeTable()->doubles(slot);
  double padding[4];
  peach_style_store::layoutStyleEdges(slot, false, rtl, padding);
  const auto border = peach_style_store::borderBox(slot, false);
  const double width = frame[peach_scene::kWidth] - padding[0] - padding[2] - border.widths[1] - border.widths[3];
  const double height = frame[peach_scene::kHeight] - padding[1] - padding[3] - border.widths[0] - border.widths[2];
  const PaintValue* best = nullptr;
  const PaintValue* fallback = nullptr;
  const bool hasTarget = width > 0 && height > 0 && scale > 0 &&
      std::isfinite(width) && std::isfinite(height) && std::isfinite(scale);
  const double target = hasTarget ? width * height * scale * scale : 0;
  double error = INFINITY;
  for (const auto& candidate : source.elements) {
    if (candidate.kind != kObject) continue;
    if (!fallback) fallback = &candidate;
    if (!hasTarget) continue;
    const auto& w = candidate.get("width");
    const auto& h = candidate.get("height");
    const auto& density = candidate.get("scale");
    double area = (w.kind == kNumber ? w.number : 0) * (h.kind == kNumber ? h.number : 0);
    if (density.kind == kNumber) {
      const double pixelRatio = density.number != 0 ? density.number : scale;
      area *= pixelRatio * pixelRatio;
    }
    const double fit = std::abs(1 - area / target);
    if (fit < error) { error = fit; best = &candidate; }
  }
  static const PaintValue empty;
  return best ? *best : fallback ? *fallback : empty;
}

struct WebViewFrameKey {
  uint32_t surface_atom = 0;
  int generation = 0;
  std::string instance;
};

struct WebViewFrameKeyRef {
  uint32_t surface_atom = 0;
  int generation = 0;
  std::string_view instance;
};

struct WebViewFrameKeyHash {
  using is_transparent = void;
  static size_t mix(uint32_t surface_atom, int generation, std::string_view instance) noexcept {
    size_t h = std::hash<uint32_t>{}(surface_atom);
    h ^= std::hash<int>{}(generation) + 0x9e3779b9u + (h << 6) + (h >> 2);
    h ^= std::hash<std::string_view>{}(instance) + 0x9e3779b9u + (h << 6) + (h >> 2);
    return h;
  }
  size_t operator()(const WebViewFrameKey& k) const noexcept {
    return mix(k.surface_atom, k.generation, k.instance);
  }
  size_t operator()(const WebViewFrameKeyRef& k) const noexcept {
    return mix(k.surface_atom, k.generation, k.instance);
  }
};

struct WebViewFrameKeyEq {
  using is_transparent = void;
  bool operator()(const WebViewFrameKey& a, const WebViewFrameKey& b) const noexcept {
    return a.surface_atom == b.surface_atom && a.generation == b.generation &&
        a.instance == b.instance;
  }
  bool operator()(const WebViewFrameKey& a, const WebViewFrameKeyRef& b) const noexcept {
    return a.surface_atom == b.surface_atom && a.generation == b.generation &&
        std::string_view(a.instance) == b.instance;
  }
  bool operator()(const WebViewFrameKeyRef& a, const WebViewFrameKey& b) const noexcept {
    return a.surface_atom == b.surface_atom && a.generation == b.generation &&
        a.instance == std::string_view(b.instance);
  }
};

struct WebViewFrameEntry {
  peach::HostHandle wrapper;
  sk_sp<SkImage> image;
  double content_width = 0;
  double content_height = 0;
};

constexpr uint64_t kWebViewPixelProcess = 0x57564350504f4f4cULL;
constexpr size_t kWebViewPoolSlots = 16;

struct WebViewPixelPool {
  std::array<peach_pixel_surface::Entry, kWebViewPoolSlots> entries{};
  std::array<std::vector<uint8_t>, kWebViewPoolSlots> buffers;
  std::array<uint32_t, kWebViewPoolSlots> revisions{};
  std::array<bool, kWebViewPoolSlots> inFlight{};
  bool attached = false;

  bool ensureAttached() {
    if (attached) return true;
    auto binding = std::make_shared<peach_pixel_surface::Binding>();
    binding->localTable = {entries.data(), entries.size()};
    binding->localMemory = {
        0,
        [](void*) -> uint64_t { return std::numeric_limits<uint64_t>::max(); },
        {},
    };
    attached = peach_pixel_surface::attach(0, kWebViewPixelProcess, std::move(binding));
    return attached;
  }

  uint8_t* acquire(size_t bytes, int* outSlot) {
    if (bytes == 0 || !ensureAttached()) return nullptr;
    for (size_t i = 0; i < kWebViewPoolSlots; ++i) {
      if (inFlight[i]) continue;
      const uint64_t state = peach::AtomicWord(entries[i].state).load(std::memory_order_acquire);
      if ((state >> 32) != 0) continue;
      if (buffers[i].size() < bytes) buffers[i].resize(bytes);
      inFlight[i] = true;
      if (outSlot) *outSlot = static_cast<int>(i);
      return buffers[i].data();
    }
    return nullptr;
  }

  uint8_t* data(int slot, size_t* outSize) {
    if (slot < 0 || static_cast<size_t>(slot) >= kWebViewPoolSlots || !inFlight[slot]) {
      if (outSize) *outSize = 0;
      return nullptr;
    }
    if (outSize) *outSize = buffers[slot].size();
    return buffers[slot].data();
  }

  void release(int slot) {
    if (slot < 0 || static_cast<size_t>(slot) >= kWebViewPoolSlots) return;
    inFlight[slot] = false;
  }
};

WebViewPixelPool& webviewPixelPool() {
  static WebViewPixelPool pool;
  return pool;
}

std::unordered_map<int, WebViewFrameKey> webview_watch_keys;
std::unordered_multimap<WebViewFrameKey, int, WebViewFrameKeyHash, WebViewFrameKeyEq> webview_watchers;
std::unordered_map<WebViewFrameKey, WebViewFrameEntry, WebViewFrameKeyHash, WebViewFrameKeyEq> webview_frames;

void dirty_webview_watchers(const WebViewFrameKey& key, std::string_view surfaceId) {
#ifndef PEACH_GUEST
  const auto [first, last] = webview_watchers.equal_range(key);
  bool dirty = false;
  bool hadWatcher = false;
  for (auto it = first; it != last; ++it) {
    hadWatcher = true;
    dirty |= peach_scene_dirty(it->second, 1, 0) != 0;
    if (peach::composite::damageWebViewOwner) {
      peach::composite::damageWebViewOwner(surfaceId, key.generation, it->second);
    }
  }
  if (!hadWatcher && peach::composite::damageWebViewOwner) {
    peach::composite::damageWebViewOwner(surfaceId, key.generation, -1);
  }
  if (dirty) peach_scene_client::yieldFrame();
#else
  (void)key;
  (void)surfaceId;
#endif
}

void forget_webview_watch(int slot) {
  if (webview_watch_keys.empty()) return;
  const auto found = webview_watch_keys.find(slot);
  if (found == webview_watch_keys.end()) return;
  const auto [first, last] = webview_watchers.equal_range(found->second);
  for (auto it = first; it != last; ++it) {
    if (it->second != slot) continue;
    webview_watchers.erase(it);
    break;
  }
  webview_watch_keys.erase(found);
}
}  // namespace

namespace {
sk_sp<SkImage> decodedPixelImage(const uint8_t* bytes, uint32_t length, uint32_t width,
                                uint32_t height, bool opaque, bool mipmapped) {
  if (uint64_t(width) * height * 4 != length) return nullptr;
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  if (peach_gpu_bridge_pixel_image) {
    if (auto* image = peach_gpu_bridge_pixel_image(bytes, width, height, opaque, mipmapped))
      return sk_sp<SkImage>(image);
  }
#endif
  const auto info = SkImageInfo::Make(width, height, kRGBA_8888_SkColorType,
      opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
  return SkImages::RasterFromData(info, SkData::MakeWithCopy(bytes, length), info.minRowBytes());
}

sk_sp<SkImage> decodeStaticImage(const uint8_t* bytes, size_t length) {
    if (!bytes || !length || length > peach_uikit::kMaxBytes) return nullptr;
    const auto fits = [](double width, double height) {
        return width >= 1 && height >= 1 && width * height * 4 <= peach_uikit::kMaxBytes;
    };
    auto data = SkData::MakeWithoutCopy(bytes, length);
    if (auto codec = SkCodec::MakeFromData(data)) {
        const auto dimensions = codec->dimensions();
        if (!fits(dimensions.width(), dimensions.height())) return nullptr;
        auto [image, status] = codec->getImage();
        return status == SkCodec::kSuccess ? std::move(image) : nullptr;
    }
#ifdef PEACH_GUEST
    SkMemoryStream stream(std::move(data));
    const auto svg = SkSVGDOM::MakeFromStream(stream);
    if (!svg) return nullptr;
    const auto size = svg->containerSize();
    const auto width = std::ceil(size.width()), height = std::ceil(size.height());
    if (!fits(width, height)) return nullptr;
    const auto surface = SkSurfaces::Raster(SkImageInfo::MakeN32Premul(width, height));
    if (!surface) return nullptr;
    surface->getCanvas()->clear(SK_ColorTRANSPARENT);
    svg->render(surface->getCanvas());
    return surface->makeImageSnapshot();
#else
    return nullptr;
#endif
}
}
#ifdef PEACH_GUEST
bool peach_image::installGuestMarkerImage(const std::string& source, const uint8_t* bytes, size_t length) {
    if (source.empty()) return false;
    const auto image = decodeStaticImage(bytes, length);
    if (!image) return false;
    const double pixels = double(image->width()) * image->height();
    cache().cache_insert(source, pixels * 4, pixels, false, 1,
        false, 0, image.get(), image->uniqueID(), false, image->width());
    flush_detached_images();
    evict_images(source);
    return true;
}
#endif

#ifndef PEACH_GUEST
// a node can still paint its decoded image after the cache replaces the same key.
void peach_image::holdDecodedImage(int id, const std::string& key, SkImage* image) {
  if (image) {
    cache().set_held_image(id, std::make_shared<HostHeldImage>(
        0, image, image_kit_version, image->hasMipmaps()));
  }
  cache().node_hold(id, key, image != nullptr, image != nullptr);
}
#endif

#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
namespace {
// a shared scene raster is named by its content, so every scope holding one
// shares a single decode: the scoped keys each shared raster is cached under
std::unordered_map<std::string, std::vector<std::string>> sharedRasterKeys;
// remote encoded assets currently decoding off-worker; restoreRemoteSceneImage
// skips synchronous decodeStaticImage until the pixel upload or fallback arrives
std::unordered_set<std::string> pendingDeferredRemoteDecodes;

std::string_view sharedRasterUri(std::string_view key) {
  const auto at = key.find(peach_image_record::kSharedRasterPrefix);
  return at == std::string_view::npos ? std::string_view{} : key.substr(at);
}

// the decode another scope holds of the shared raster `key` names, preferring a GPU texture
sk_sp<SkImage> heldSharedRaster(const std::string& key) {
  const auto uri = sharedRasterUri(key);
  if (uri.empty()) return nullptr;
  const auto found = sharedRasterKeys.find(std::string(uri));
  if (found == sharedRasterKeys.end()) return nullptr;
  auto& keys = found->second;
  std::erase_if(keys, [](const std::string& held) { return !cache().cached_entry(held); });
  sk_sp<SkImage> fallback;
  for (const auto& held : keys) {
    if (auto* image = static_cast<SkImage*>(cache().entry_image(cache().cached_entry(held)))) {
      if (image->isTextureBacked()) return sk_ref_sp(image);
      if (!fallback) fallback = sk_ref_sp(image);
    }
  }
  if (keys.empty()) sharedRasterKeys.erase(found);
  return fallback;
}

void cacheRemoteSceneImage(const std::string& key, SkImage& image) {
  const auto uri = sharedRasterUri(key);
  bool alias = false;
  if (!uri.empty()) {
    if (const auto found = sharedRasterKeys.find(std::string(uri)); found != sharedRasterKeys.end()) {
      for (const auto& held : found->second) {
        if (held == key) continue;
        if (cache().entry_image(cache().cached_entry(held)) == &image) {
          alias = true;
          break;
        }
      }
    }
  }
  const double pixels = alias ? 0.0 : double(image.width()) * image.height();
  const auto bytes = alias ? 0 : peach::image::rgbaTextureBytes(
      image.width(), image.height(), image.hasMipmaps());
  cache().cache_insert(key, bytes, pixels, false, 1, false, 0, &image,
      image_kit_version, false, image.width());
  flush_detached_images();
  if (!uri.empty()) {
    auto& keys = sharedRasterKeys[std::string(uri)];
    if (std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
  }
}

// a shared scene raster, compact until Skia draws it: packed pixels, or a remote
// picture's encoded image
sk_sp<SkImage> decodeSharedRaster(const uint8_t* bytes, size_t length) {
  if (auto image = peach_image_paint::remoteRasterImage(bytes, length)) return image;
  return peach_image_paint::encodedPictureImage(bytes, length);
}

sk_sp<SkImage> restoreRemoteSceneImage(const std::string& key) {
  if (auto shared = heldSharedRaster(key)) return shared;
  if (auto image = peach_image::recordedRasterImage(key)) return image;
  if (pendingDeferredRemoteDecodes.count(key)) return nullptr;
  if (const auto* bytes = peach_image::recordedEncodedBytes(key))
    return decodeStaticImage(bytes->data(), bytes->size());
  return nullptr;
}

bool bindCachedRemoteImage(int id, const std::string& key, bool draw = false);

bool rebindRemoteSceneHolders(const std::string& key, const std::vector<int>& nodes) {
  bool woken = false;
  for (const int id : nodes) {
    const int slot = cache_node_slot(id);
    if (slot < 0) continue;
    bindCachedRemoteImage(id, key);
    peach_scene_drop_leaf(slot);
    peach_image_invalidate_retained(slot);
    peach_scene_mark_paint_dirty(slot, 1, 0);
    if (peach_compositor_mark_surface_dirty) peach_compositor_mark_surface_dirty(0, slot);
    woken = true;
  }
  return woken;
}

// pixels decoded off this thread for a shared raster its encoded bytes installed: every
// scope holding it draws them from one texture, so no paint decodes the image, and the
// encoded image stays the source an evicted entry restores from
bool upgradeSharedRaster(const std::string& key, const uint8_t* pixels, uint32_t length,
                         uint32_t width, uint32_t height, bool opaque) {
  const auto uri = sharedRasterUri(key);
  if (uri.empty() || uint64_t(width) * height * 4 != length || !peach_gpu_bridge_pixel_image)
    return false;
  const sk_sp<SkImage> image(peach_gpu_bridge_pixel_image(pixels, width, height, opaque, true));
  if (!image) return false;
  std::vector<std::string> targets;
  if (const auto held = sharedRasterKeys.find(std::string(uri)); held != sharedRasterKeys.end()) {
    targets = held->second;
  }
  if (std::find(targets.begin(), targets.end(), key) == targets.end()) targets.push_back(key);
  bool woken = false;
  for (const auto& scoped : targets) {
    if (scoped != key && !cache().cached_entry(scoped)) continue;
    const auto nodes = cache().holders(scoped);
    cacheRemoteSceneImage(scoped, *image);
    woken |= rebindRemoteSceneHolders(scoped, nodes);
  }
  if (woken) peach_frame_request(peach::animation::kDemandPaint);
  return true;
}

bool bindCachedRemoteImage(int id, const std::string& key, bool draw) {
  auto* image = static_cast<SkImage*>(cache().entry_image(cache().cached_entry(key)));
  sk_sp<SkImage> restored;
  if (!image) {
    restored = restoreRemoteSceneImage(key);
    if (restored) {
      cacheRemoteSceneImage(key, *restored);
      image = restored.get();
    }
  }
  peach_image::holdDecodedImage(id, key, image);
  if (draw && image) cache().node_draw(id, cache().recording_picture(), false);
  return image != nullptr;
}
}

bool peach_image::bindRemoteSceneImageKey(int id, const std::string& key) {
  if (!id || key.empty()) return false;
  if (cache().node_key(id) == key && cache().held_image(id) && cache().node_entry(id)) {
    cache().node_draw(id, cache().recording_picture(), false);
    return true;
  }
  if (cache().node_key(id) != key) {
    clear_current(id, -1);
    invalidate_request(id);
  }
  return bindCachedRemoteImage(id, key, true);
}

bool peach_image::bindRemoteSceneImage(int slot, int id) {
  const auto* scope = peach_core_scene::remoteImageScope(slot);
  if (!scope) return false;
  const auto record = peach_image_record::read(slot);
  const auto rawKey = record.length ? record.key() : std::string_view{};
  const auto& oldKey = cache().node_key(id);
  if (rawKey.starts_with(peach_image_record::kSharedRasterPrefix)) {
    if (remoteImageKeyMatches(oldKey, *scope, rawKey)) {
      if (!cache().held_image(id) || !cache().node_entry(id))
        bindCachedRemoteImage(id, std::string(oldKey));
      return true;
    }
    const auto key = remoteImageKey(*scope, rawKey, {});
    if (oldKey != key) {
      clear_current(id, slot);
      invalidate_request(id);
    }
    if (!cache().held_image(id) || !cache().cached_entry(key))
      bindCachedRemoteImage(id, key);
    return true;
  }
  if (assetScopeContains(*scope, oldKey)) {
    if (!cache().held_image(id) || !cache().node_entry(id))
      bindCachedRemoteImage(id, std::string(oldKey));
    return true;
  }
  const auto& source = select_authored_image(slot, image_render_dpr);
  const auto* uri = image_source_uri(source);
  const auto imageUri = uri ? std::string_view(*uri) : rawKey;
  if (!isRemoteImageUri(imageUri)) return false;
  auto headers = image_source_headers(source);
  clear_current(id, slot);
  invalidate_request(id);
  bindCachedRemoteImage(id, remoteImageKey(*scope, imageUri, std::move(headers)));
  return true;
}

int peach_image::installRemoteSceneImage(const std::string& key, const uint8_t* bytes,
                                        uint32_t length, uint32_t width, uint32_t height,
                                        bool opaque, bool packedRaster, bool recorded,
                                        bool deferDecode) {
  (void)recorded;
  if (packedRaster && width && height)
    return upgradeSharedRaster(key, bytes, length, width, height, opaque) ? 1 : 0;
  if (deferDecode && !packedRaster && !width && !height) {
    if (!bytes || !length || length > peach_uikit::kMaxBytes) return 0;
    recordEncodedBytes(key, bytes, length);
    pendingDeferredRemoteDecodes.insert(key);
    return 1;
  }
  pendingDeferredRemoteDecodes.erase(key);
  sk_sp<SkImage> image;
  if (packedRaster) {
    image = heldSharedRaster(key);
    if (!image) image = decodeSharedRaster(bytes, length);
  } else if (width && height) {
    image = decodedPixelImage(bytes, length, width, height, opaque, true);
  } else {
    image = decodeStaticImage(bytes, length);
  }
  if (!image) return 0;
  const bool onTexture = image->isTextureBacked();
  const bool hasEncodedSource = !packedRaster && width && height &&
      peach_image::recordedEncodedBytes(key) != nullptr;
  // streams send each asset once per scope. keep its source through cache eviction.
  if (width && height && !packedRaster && !hasEncodedSource) {
    if (!onTexture) {
      const auto packed = peach_image_paint::rasterImage(image.get(), true);
      if (packed && packed->size() < length) {
        if (auto compact = peach_image_paint::remoteRasterImage(packed->data(), packed->size()))
          image = std::move(compact);
      }
    } else {
      const auto info = SkImageInfo::Make(width, height, kRGBA_8888_SkColorType,
          opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
      auto raster = SkImages::RasterFromData(info, SkData::MakeWithCopy(bytes, length), info.minRowBytes());
      if (raster) {
        const auto packed = peach_image_paint::rasterImage(raster.get(), true);
        if (packed && packed->size() < length) {
          if (auto compact = peach_image_paint::remoteRasterImage(packed->data(), packed->size()))
            raster = std::move(compact);
        }
        recordRasterImage(key, std::move(raster));
      }
    }
  }
  if (packedRaster || (width && height && !hasEncodedSource && !onTexture))
    recordRasterImage(key, onTexture ? decodeSharedRaster(bytes, length) : image);
  else if (!packedRaster && !width && !height)
    recordEncodedBytes(key, bytes, length);
  const auto nodes = cache().holders(key);
  cacheRemoteSceneImage(key, *image);
  if (rebindRemoteSceneHolders(key, nodes)) peach_frame_request(peach::animation::kDemandPaint);
  if (cache().bytes() > 2 * cache().pixel_budget()) evict_images(key);
  return onTexture ? 2 : 1;
}

sk_sp<SkImage> peach_image::sharedSceneRaster(const std::string& scope, std::string_view uri) {
  const auto key = remoteImageKey(scope, uri, {});
  if (auto* image = static_cast<SkImage*>(cache().entry_image(cache().cached_entry(key))))
    return sk_ref_sp(image);
  auto restored = restoreRemoteSceneImage(key);
  if (restored) cacheRemoteSceneImage(key, *restored);
  return restored;
}

void peach_image::dropRemoteSceneImages(const std::string& scope) {
  for (const auto& uri : disposeAssetScope(scope)) {
    if (!pendingDeferredRemoteDecodes.empty()) {
      for (auto it = pendingDeferredRemoteDecodes.begin();
           it != pendingDeferredRemoteDecodes.end();) {
        if (*it == uri || (it->size() > uri.size() &&
            it->compare(0, uri.size(), uri) == 0 && (*it)[uri.size()] == '\0'))
          it = pendingDeferredRemoteDecodes.erase(it);
        else ++it;
      }
    }
    for (const auto& key : cache().source_keys(uri, false)) drop_cache_entry(key);
  }
}
#endif

bool peach_image::hasIndependentImageLifetime(const std::string& key) {
  if (cache().has_independent_owner(key)) return true;
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  return peach_image::isScopedAssetUri(key);
#else
  return false;
#endif
}

peach_image::StaticImageRequest peach_image::held_static_image_request(int node) {
  const auto& key = cache().node_key(node);
  const auto* held = cache().held_image(node);
  const int entry = cached_held_entry(held, key);
  if (!entry) return {};
  const auto token = cache().load_held_token(node);
  if (!token) return {};
  cache().touch_cache(key);
  return {held->image, *token, entry, held->mipmapped};
}

bool peach_image::resolve_ready_device_frame(
    int node, int slot, std::string& out_uri,
    std::shared_ptr<const peach_image::DeviceFrameSlot>& out_slot) {
  return slot >= 0 && bind_device_frame_slot(node, slot, false, &out_uri, &out_slot);
}

void* peach_image::bind_imported_live_frame(int cacheId, std::string_view uri) {
  if (!uri.starts_with("live:")) return nullptr;
  auto key = scoped_device_frame_key(cache_node_slot(cacheId), uri);
  if (key.empty()) key.assign(uri);
  if (cacheId != 0 && cache().node_key(cacheId) != key) {
    cache().node_hold(cacheId, key, false, false);
  }
  const auto found = device_frames.find(key);
  if (found == device_frames.end() || !found->second || !found->second->held ||
      found->second->held->version != image_kit_version) {
    // retiring live drawables (metal- / one-world-) leave device_frames before their view
    // unmounts; keep returning the node's held drawable across re-imports until detach.
    if (cacheId != 0 && cache().node_key(cacheId) == key) {
      if (const auto* held = held_image(cacheId);
          held && held->image && held->version == image_kit_version) {
        return held->image;
      }
    }
    return nullptr;
  }
  if (cacheId != 0) {
    cache().set_held_image(cacheId, found->second->held);
    cache().node_hold(cacheId, key, false, true);
  }
  found->second->drawn = true;
  return found->second->held->image;
}

uint64_t peach_image::live_frame_revision(const std::string& key) {
  const auto found = device_frames.find(key);
  return found != device_frames.end() && found->second ? found->second->revision : 0;
}

std::string peach_image::imageRequestUri(int slot, RemoteImageHeaders* headers) {
  const auto& source = select_authored_image(slot, peach_core_scene::sceneDevice().scale);
  if (headers) *headers = image_source_headers(source);
  if (const auto* uri = image_source_uri(source); uri && !uri->empty()) return *uri;
  const auto key = peach_image_record::read(slot).loadUri();
  return key.starts_with("live:") ? std::string{} : std::string(key);
}

void peach_image::queue_node(int slot) {
  peach_image_node_policy(2, slot);
}

void peach_image::clear_node_pixels(int tag, int slot) {
  clear_held_image(cache_node_id(slot, tag), slot);
}

// a released node gives up its key, and a key no live node shows is demoted
void peach_image::release_node(int id, std::string_view replacement_key) {
  if (!replacement_key.empty() && cache().node_key(id) == replacement_key &&
      cache().node_entry(id)) return;
  const auto key = cache().node_key(id);
  clear_current(id, -1);
  invalidate_request(id);
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  image_queued_dpr.erase(id);
#endif
  cache().node_release(id);
  // defer demotion until the owning surface completes its next paint so
  // publisher handoffs and recycled views can rebind still-decoded pixels
  if (!key.empty() && !cache().key_active(key) && !hasIndependentImageLifetime(key))
    defer_demote_cached_image(key);
}

void peach_image::set_screen_attached(peach_node root, bool attached) {
#ifndef PEACH_GUEST
  if (!host_bound()) return;
#endif
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table) return;
  const int slot = table->resolve(root);
  if (slot < 0) return;
  bool releasePixels = !attached &&
      peach_style_store::visualDisplay(slot) != peach_layout_style::kEnum_display_none;
  if (releasePixels) {
    for (auto current = root; const auto* record = table->record(current); current = record->parent) {
      if (record->values[peach_core_scene::kClippedSubview]) {
        releasePixels = false;
        break;
      }
    }
  }
  set_subtree_attached(root, attached, releasePixels);
}

void peach_image::set_subtree_attached(peach_node root, bool attached, bool releasePixels) {
#ifndef PEACH_GUEST
  if (!host_bound()) return;
#endif
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || (attached && in_detached_screen(table->resolve(root)))) return;
  static std::vector<peach_node> stack;
  stack.clear();
  stack.push_back(root);
  std::unordered_set<std::string> seen;
  std::vector<std::string> keys;
  const auto addKey = [&](const std::string& key) {
    if (!key.empty() && seen.insert(key).second) keys.push_back(key);
  };
  while (!stack.empty()) {
    const auto node = stack.back();
    stack.pop_back();
    const int slot = table->resolve(node);
    if (slot < 0 || (attached && node != root && own_screen_detached(slot))) continue;
    const auto* record = table->slot(slot).record.get();
    if (!record) continue;
    if (table->integers(slot)[peach_scene::kFlags] & peach_scene::kImageNode) {
      const int id = cache_node_id(slot, record->tag);
      cache().node_set_detached(id, !attached);
      if (!attached) {
        addKey(cache().node_key(id));
        const auto& request = cache().load_state(id).request_key;
        if (request) addKey(*request);
        cache().node_clear(id);
        peach_scene_drop_leaf(slot);
        cache().set_held_image(id, nullptr);
        cache().node_hold(id, "", false, false);
        if (cache().load_state(id).ended && !cache().active_load(id)) {
#ifndef PEACH_GUEST
          set_queued_node(id, false);
#else
          cache().node_set_queued(id, false);
#endif
        }
#ifndef PEACH_GUEST
      } else if (!cache().held_image(id) && has_authored_image_source(authored_image_source(slot))) {
        static const int cause = peach_paint_intern("image-attach", sizeof("image-attach") - 1);
        peach_host_edit_boundary(node, 0, 1, cause);
        if (table->resolve(node) == slot && !cache().load_state(id).ended && host_loads()) {
          set_queued_node(id, true);
        }
#endif
      }
      record = table->record(node);
    }
    if (record && !record->children.empty()) {
      for (auto it = record->children.rbegin(); it != record->children.rend(); ++it) {
        if (table->resolve(*it) >= 0) stack.push_back(*it);
      }
    }
  }
  for (const auto& key : keys) {
    if (cache().key_active(key) || hasIndependentImageLifetime(key)) continue;
    if (releasePixels) {
      drop_cached_image(key);
      drop_pending_image(key);
    } else demote_cached_image(key);
  }
}

void peach_image::settle_paint_entry(int id) {
#ifndef PEACH_GUEST
  if (!host_bound()) return;
#endif
  evict_images(cache().key_text(id));
}

extern "C" {

#ifndef PEACH_GUEST
static bool image_kick_tx_active = false;
static uint64_t image_kick_tx_id = 0;
static uint64_t image_kick_budget_tx_id = 0;
static double image_kick_tx_deadline = 0;
static double image_kick_fallback_frame = -1;
static double image_kick_fallback_deadline = 0;

void peach_image_queue_begin_budget() {
  image_kick_tx_active = true;
  ++image_kick_tx_id;
}

void peach_image_queue_end_budget() {
  image_kick_tx_active = false;
}

int peach_image_queue_pending() {
  return host_bound() && *cache().queued_count_address() > 0 &&
                 (image_kick_cursor != 0 || image_kick_has_runnable)
             ? 1
             : 0;
}

struct KickGuard {
  double saved_dpr;
  KickGuard() : saved_dpr(image_render_dpr) { cache().set_kick(true); }
  ~KickGuard() {
    image_render_dpr = saved_dpr;
    cache().set_kick(false);
  }
};

void drain_image_queue(int root, int sliced) {
  queue_kicked = true;
  if (!*cache().queued_count_address() || !host_bound()) {
    image_kick_cursor = 0;
    image_kick_has_runnable = false;
    return;
  }
  const bool scoped = root >= 0;
  if (scoped && !has_queued_node_in_root(root)) return;
  double deadline = 0;
  const bool sliceByWallClock =
      sliced && peach_frame_mode() != peach::animation::kFrameModeDeterministic;
  if (sliceByWallClock) {
    const double now = emscripten_get_now();
    if (image_kick_tx_active) {
      if (image_kick_budget_tx_id == image_kick_tx_id) {
        if (now >= image_kick_tx_deadline) {
          image_kick_has_runnable = true;
          peach_scene_client::yieldFrame();
          return;
        }
        deadline = image_kick_tx_deadline;
      } else {
        image_kick_budget_tx_id = image_kick_tx_id;
        image_kick_tx_deadline = deadline = now + 5;
      }
    } else {
      const double frame = peach_paint::policyContext.frameTime;
      if (frame > 0 && frame == image_kick_fallback_frame &&
          now < image_kick_fallback_deadline + 8) {
        if (now >= image_kick_fallback_deadline) {
          image_kick_has_runnable = true;
          peach_scene_client::yieldFrame();
          return;
        }
        deadline = image_kick_fallback_deadline;
      } else {
        image_kick_fallback_frame = frame;
        image_kick_fallback_deadline = deadline = now + 5;
      }
    }
  }
  if (!scoped) image_kick_has_runnable = false;
  uint64_t cursor = (!scoped && sliced) ? image_kick_cursor : 0;
  if (!scoped) image_kick_cursor = 0;
  bool yielded = false;
  {
    KickGuard guard;
    bool kicked_any = false;
    while (const auto next = cache().queued_next(cursor)) {
      if (kicked_any && deadline && emscripten_get_now() >= deadline) {
        if (scoped) {
          image_kick_has_runnable = true;
        } else {
          image_kick_cursor = cursor;
        }
        yielded = true;
        break;
      }
      cursor = next->first;
      const int id = next->second;
      if (scoped && !queued_node_in_root(id, root)) continue;
      kicked_any = true;
      const double node_dpr = queued_node_render_dpr(id, guard.saved_dpr);
      image_render_dpr = node_dpr > 0 ? node_dpr : guard.saved_dpr;
      const int has_parent = peach_image::kickQueuedNodeDecode(id);
      if (has_parent < 0) continue;
      const auto& load = cache().load_state(id);
      if (!load.request_key ||
          (cache().node_key(id) == *load.request_key &&
           cached_held_entry(cache().held_image(id), *load.request_key)) ||
          (load.ended && !cache().active_load(id) &&
           (load.failed_key == *load.request_key ||
            (has_parent && !cache().node_reached(id) && !host_image_reveal(id)) ||
            cache().node_detached(id)))) {
        set_queued_node(id, false);
      }
    }
  }
  if (!*cache().queued_count_address()) {
    image_kick_cursor = 0;
    image_kick_has_runnable = false;
  }
  if (yielded) peach_scene_client::yieldFrame();
}

EMSCRIPTEN_KEEPALIVE void peach_image_queue(int sliced) {
  drain_image_queue(-1, sliced);
}

void peach_image_queue_root(int root, int sliced) {
  drain_image_queue(root, sliced);
}
#endif

int peach_image_queued_count() {
  return *cache().queued_count_address();
}

int peach_image_queued_count_for_root(int root) {
  return has_queued_node_in_root(root);
}

// 1 when the node still needs a load, which the pipeline starts; flags as
// loadImage in src/engine/image-host.ts writes them
EMSCRIPTEN_KEEPALIVE int peach_image_load_paint(int tag, int slot, int flags) {
  const int id = peach_image::cache_node_id(slot, tag);
  const bool recording = cache().recording_picture();
  const bool withContext = flags & 16;
  if (!(flags & 48)) {
    cache().node_draw(id, recording, false);
    return 0;
  }
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  if (withContext && peach_image::bindRemoteSceneImage(slot, id)) {
    if (!(flags & 32)) cache().node_draw(id, recording, false);
    return 0;
  }
#endif
  if (flags & 8) {
    if (cache().node_draw(id, recording, withContext) || !withContext) return 0;
  }
  if (withContext && slot >= 0 && bind_device_frame_slot(id, slot, true, nullptr, nullptr)) {
    if (!(flags & 32)) cache().node_draw(id, recording, false);
    return 0;
  }
  // skip the load upcall without an authored source or a cold imported URI.
  if (slot >= 0 && !has_authored_image_source(authored_image_source(slot)) &&
      !cache().held_image(id) && !cache().load_state(id).started &&
      peach_image_record::read(slot).loadUri().empty()) return 0;
#ifdef PEACH_GUEST
  return 0;
#else
  // a cold image has no cache key for node_draw to stamp. the paint already
  // reached it, even if a moving viewport still clips its layout frame.
  if ((flags & 8) && !recording && cache().in_paint()) cache().node_mark(id, -1);
  return host_bound();
#endif
}

EMSCRIPTEN_KEEPALIVE int peach_image_paint_lifecycle(int op, int owner, bool full) {
  switch (op) {
    case 0: cache().paint_begin(owner, full); return 0;
    case 1: cache().paint_resume(full); return 0;
    case 2: return cache().in_paint();
    case 4: return !deferred_demote_keys.empty();
    case 3: break;
    default: return 0;
  }
  const int finished_owner = cache().paint_owner();
  if (cache().paint_end()) peach_host_release_unpainted_images();
  flush_deferred_demotes(finished_owner);
  peach_image::settle_paint_entry();
  return 0;
}

EMSCRIPTEN_KEEPALIVE int peach_image_kit_version() { return image_kit_version; }

EMSCRIPTEN_KEEPALIVE void peach_image_render_scale(double scale) {
  if (scale > 0) image_render_dpr = scale;
}

EMSCRIPTEN_KEEPALIVE double peach_image_render_dpr() { return image_render_dpr; }

EMSCRIPTEN_KEEPALIVE int peach_image_node_policy(int kind, int slot) {
  if (kind == 0) return peach_image::own_screen_detached(slot);
  if (kind == 1) return peach_image::in_detached_screen(slot);
#ifndef PEACH_GUEST
  if (kind == 5) return native_image_reveal(slot);
  if (kind == 4) return image_load_in_flight(slot);
  if (kind == 3) { queue_root_images(slot); return 0; }
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0 || size_t(slot) >= table->capacity()) return 0;
  const auto* record = table->record(table->handle(slot));
  return record && host_loads() &&
      set_queued_node(peach_image::cache_node_id(slot, record->tag), true);
#else
  return 0;
#endif
}

#ifndef PEACH_GUEST
// this module's cache moved to another module (its checkpoint restored there)
EMSCRIPTEN_KEEPALIVE void peach_image_set_replaced(int replaced) {
  if (replaced < 0) image_host_state = -replaced - 1;
  else image_replaced = replaced != 0;
}
#endif

EMSCRIPTEN_KEEPALIVE int peach_image_cache_id(int slot, int tag) { return peach_image::cache_node_id(slot, tag); }

static void drop_svg_roots(int slot) {
  using peach_paint::nodeFacts;
  using peach_paint::paintField;
  if (slot < 0 || nodeFacts(slot).kind != paintField("svg-image")) return;
  auto* table = peach_core_txn::sceneNodeTable();
  for (int parent = table->integers(slot)[peach_scene::kParent]; parent >= 0;
       parent = table->integers(parent)[peach_scene::kParent]) {
    if (nodeFacts(parent).kind != paintField("svg-root")) continue;
    peach_scene_drop_leaf(parent);
    peach_scene_dirty(parent, 1, 0);
  }
}

EMSCRIPTEN_KEEPALIVE void peach_image_invalidate_retained(int slot) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0) return;
  const auto node = table->handle(slot);
  auto* record = table->record(node);
  if (!record) return;
  drop_svg_roots(slot);
  static const int cause = peach_paint_intern("unknown", sizeof("unknown") - 1);
  peach_host_edit_boundary(node, 0, 1, cause);
  const double contentEpoch = record->read(peach_core_scene::kContentEpoch) + 1;
  record->write(peach_core_scene::kContentEpoch, contentEpoch);
  peach_paint::ensurePaintCapacity(static_cast<size_t>(slot) + 1);
  peach_paint::paintNodeFacts[slot].contentEpoch = contentEpoch;
  peach_scene_mark_paint_dirty(slot, 1, 0);
}

// held images: `wrapper` is the typescript image (adopted, 0 for none) and
// `image` its SkImage. dropping a changed image's leaf repaints it
EMSCRIPTEN_KEEPALIVE void peach_image_hold(int id, int slot, peach_handle wrapper, uintptr_t image,
                                           int version, int mipmapped) {
  peach::HostHandle adopted(wrapper);
  const auto* held = held_image(id);
  const bool changed = !peach::sameHandle(held ? held->wrapper.id() : 0, wrapper);
  cache().set_held_image(id, wrapper ? std::make_shared<HostHeldImage>(
      adopted.take(), reinterpret_cast<SkImage*>(image), version, mipmapped != 0) : nullptr);
  if (changed && slot >= 0) peach_scene_drop_leaf(slot);
}

// node state
EMSCRIPTEN_KEEPALIVE int peach_image_node_hold(int id, const uint8_t* key, int cached, int has_image) {
  return cache().node_hold(id, text(key), cached, has_image);
}
// the load start (start 1) or end edge: {ok, uri}
EMSCRIPTEN_KEEPALIVE const uint8_t* peach_image_load_edge(int id, int start) {
  const auto result = start ? cache().load_start(id) : cache().load_end(id);
  return peach::value::result(peach::services::record({{"ok", result.first}, {"uri", optional_value(result.second)}}));
}
// {node, source}
EMSCRIPTEN_KEEPALIVE int peach_image_load_source_current(const uint8_t* bytes) {
  const auto input = peach::value::decode(bytes);
  return cache().load_source_current(static_cast<int>(input["node"].number), input["source"].text);
}
// {node, uri, source, file?}
EMSCRIPTEN_KEEPALIVE void peach_image_load_source(const uint8_t* bytes) {
  const auto input = peach::value::decode(bytes);
  cache().load_source(static_cast<int>(input["node"].number), input["uri"].text, input["source"].text,
      optional_text(input["file"]));
}

// keys and entries
EMSCRIPTEN_KEEPALIVE int peach_image_contains(const uint8_t* key) { return cache().contains(text(key)); }
EMSCRIPTEN_KEEPALIVE int peach_image_drop_cache(const uint8_t* key) { return drop_cache_entry(text(key)); }
EMSCRIPTEN_KEEPALIVE int peach_image_drop_pending(const uint8_t* key) { return cache().drop_pending(text(key)); }
// {key, image, mipmapped, hasScale, scale, retained, retainedBytes, version, scalePresent,
// intrinsicWidth};
// `image` is the entry's SkImage
EMSCRIPTEN_KEEPALIVE void peach_image_cache_insert(const uint8_t* bytes) {
  const auto input = peach::value::decode(bytes);
  auto* image = reinterpret_cast<SkImage*>(static_cast<uintptr_t>(input["image"].number));
  const double pixels = static_cast<double>(image->width()) * image->height();
  const auto size = peach::image::rgbaTextureBytes(image->width(), image->height(), input["mipmapped"].truthy());
  cache().cache_insert(input["key"].text, size, pixels, input["hasScale"].truthy(), input["scale"].number,
      input["retained"].truthy(), input["retainedBytes"].number, image, input["version"].number,
      input["scalePresent"].truthy(), input["intrinsicWidth"].number);
  flush_detached_images();
}
EMSCRIPTEN_KEEPALIVE void peach_image_job_trim(double fraction) {
  cache().job_trim(fraction);
  finish_eviction();
}

// a node's load in paint, before its uri resolves: whether it stops (hidden or
// deferred while empty), and the source its props select
EMSCRIPTEN_KEEPALIVE const uint8_t* peach_image_load_plan(int id, int slot, int rtl, double render_scale) {
  using namespace peach_paint;
  const auto* frame = slot >= 0 ? peach_core_txn::sceneNodeTable()->doubles(slot) : nullptr;
  const auto& native_props = nodeProps(slot);
  const auto& react_image = native_props.get("__rnImage");
  const bool rn = react_image.kind == kBoolean && react_image.truthy();
  const bool defer_empty = native_props.get("sootsimDeferEmptyImageBounds").truthy();
  const int mode = peach_image::authoredResizeMode(peach_style_store::visualObjectFitMode(slot),
      native_props.get("resizeMode").text, peach_style_store::visualResizeMode(slot));
  const double width = frame ? frame[peach_scene::kWidth] : 0, height = frame ? frame[peach_scene::kHeight] : 0;
  auto out = peach::services::record({{"rn", rn}, {"sourceRect", native_props.get("sootsimSourceRect").defined()},
      {"mode", Value(std::string(peach_image::kResizeNames[mode]))}, {"width", width}, {"height", height}});
  if (width == 0 && height == 0 && (cache().held_image(id) || (cache().load_flags(id) & 4))) {
    bool hidden = false;
    auto* table = peach_core_txn::sceneNodeTable();
    for (int at = slot; at >= 0 && !hidden;) {
      hidden = peach_style_store::visualDisplay(at) == peach_layout_style::kEnum_display_none;
      const auto* current = table->record(table->handle(at));
      at = current ? table->resolve(current->parent) : -1;
    }
    const bool invalidate = hidden && cache().node_reached_flag(id);
    if (invalidate) cache().node_clear(id);
    out.set("invalidateHidden", invalidate);
    if (hidden || defer_empty) {
      out.set("stop", true);
      return peach::value::result(out);
    }
  }
  const auto& source = select_authored_image(slot, render_scale, rtl);
  if (const auto entries = image_source_headers(source); !entries.empty()) {
    auto headers = Value::object();
    for (const auto& [name, value] : entries) headers.set(name, value);
    out.set("headers", headers);
  }
  if (const auto* uri = image_source_uri(source)) out.set("uri", *uri);
  else if (source.kind == kNumber) out.set("asset", source.number);
  else if (slot >= 0) {
    if (const auto uri = peach_image_record::read(slot).loadUri(); !uri.empty()) {
      out.set("uri", std::string(uri));
      out.set("imported", true);
    }
  }
  return peach::value::result(out);
}

// {source, width, height, intrinsic}: {source?, width, height}
EMSCRIPTEN_KEEPALIVE const uint8_t* peach_image_prepare_svg(const uint8_t* bytes) {
  const auto input = peach::value::decode(bytes);
  const auto prepared = peach_image::ImageRequests::prepare_svg(input["source"].text, input["width"].number,
      input["height"].number, input["intrinsic"].truthy());
  return peach::value::result(peach::services::record({{"source", optional_value(prepared.source)},
      {"width", prepared.width}, {"height", prepared.height}}));
}
}  // extern "C"

namespace peach_image {
bool readWebViewFrame(int slot, SkImage** outImage, double* outWidth, double* outHeight) {
  const auto& instance = peach_paint::nodeProps(slot).get("__peachNativeSurfaceId");
  if (instance.kind != peach_paint::kString) return false;
  const auto [surfaceAtom, generation] = peach::composite::webViewFrameOwner(slot);
  if (!surfaceAtom) return false;
  const WebViewFrameKeyRef keyRef{surfaceAtom, generation, instance.text};
  const auto existing = webview_watch_keys.find(slot);
  if (existing == webview_watch_keys.end() ||
      existing->second.surface_atom != keyRef.surface_atom ||
      existing->second.generation != keyRef.generation ||
      std::string_view(existing->second.instance) != keyRef.instance) {
    forget_webview_watch(slot);
    WebViewFrameKey owned{keyRef.surface_atom, keyRef.generation, instance.text};
    webview_watch_keys.emplace(slot, owned);
    webview_watchers.emplace(std::move(owned), slot);
  }
  const auto it = webview_frames.find(keyRef);
  if (it == webview_frames.end() || !it->second.image) return false;
  *outImage = it->second.image.get();
  *outWidth = it->second.content_width;
  *outHeight = it->second.content_height;
  return true;
}

bool publishWebViewPixelSurface(uint32_t surfaceAtom, std::string_view surfaceId,
                                int generation, std::string_view instance,
                                const peach_pixel_surface::Pin* pixels,
                                double contentWidth, double contentHeight) {
  if (surfaceAtom == 0 || instance.empty()) return false;
  WebViewFrameKey key{surfaceAtom, generation, std::string(instance)};
  if (!pixels) {
    webview_frames.erase(key);
    dirty_webview_watchers(key, surfaceId);
    return true;
  }
  sk_sp<SkImage> image = sk_ref_sp(sharedPixelImage(*pixels));
  if (!image) return false;
  webview_frames.insert_or_assign(
      key, WebViewFrameEntry{{}, std::move(image), contentWidth, contentHeight});
  dirty_webview_watchers(key, surfaceId);
  return true;
}

void clearWebViewFrame(uint32_t surfaceAtom, std::string_view surfaceId,
                       int generation, std::string_view instance) {
  if (surfaceAtom == 0 || instance.empty()) return;
  WebViewFrameKey key{surfaceAtom, generation, std::string(instance)};
  if (webview_frames.erase(key) > 0) dirty_webview_watchers(key, surfaceId);
}

uint8_t* webviewPixelSlotAcquire(size_t bytes, int* outSlot) {
  return webviewPixelPool().acquire(bytes, outSlot);
}

uint8_t* webviewPixelSlotData(int slot, size_t* outSize) {
  return webviewPixelPool().data(slot, outSize);
}

void webviewPixelSlotRelease(int slot) {
  webviewPixelPool().release(slot);
}

bool publishWebViewPixelSlot(int slot, uint32_t surfaceAtom, std::string_view surfaceId,
                             int generation, std::string_view instance,
                             int width, int croppedHeight,
                             double contentWidth, double contentHeight) {
  auto& pool = webviewPixelPool();
  size_t avail = 0;
  uint8_t* data = pool.data(slot, &avail);
  if (!data || surfaceAtom == 0 || instance.empty() || width <= 0 || croppedHeight <= 0) {
    pool.release(slot);
    return false;
  }
  const size_t stride = static_cast<size_t>(width) * 4u;
  const size_t totalBytes = static_cast<size_t>(croppedHeight) * stride;
  if (avail < totalBytes) {
    pool.release(slot);
    return false;
  }
  bool opaque = true;
  for (size_t i = 0; i < totalBytes; i += 4u) {
    const uint8_t a = data[i + 3];
    if (a == 255) continue;
    opaque = false;
    if (a == 0) {
      data[i] = 0;
      data[i + 1] = 0;
      data[i + 2] = 0;
    } else {
      data[i] = static_cast<uint8_t>((static_cast<uint32_t>(data[i]) * a + 127u) / 255u);
      data[i + 1] = static_cast<uint8_t>((static_cast<uint32_t>(data[i + 1]) * a + 127u) / 255u);
      data[i + 2] = static_cast<uint8_t>((static_cast<uint32_t>(data[i + 2]) * a + 127u) / 255u);
    }
  }
  auto& entry = pool.entries[static_cast<size_t>(slot)];
  entry.pixels = {
      reinterpret_cast<uintptr_t>(data),
      static_cast<uint64_t>(totalBytes),
      static_cast<uint32_t>(stride),
      peach_pixel_surface::Format::rgba8,
      static_cast<uint32_t>(width),
      static_cast<uint32_t>(croppedHeight),
      opaque ? 1u : 0u,
      0u,
  };
  uint32_t rev = ++pool.revisions[static_cast<size_t>(slot)];
  if (rev == 0) rev = ++pool.revisions[static_cast<size_t>(slot)];
  peach::AtomicWord state(entry.state);
  state.store((uint64_t{1} << 32) | rev, std::memory_order_release);
  const peach_pixel_surface::Reference ref{
      kWebViewPixelProcess, static_cast<uint32_t>(slot + 1), rev};
  bool published = false;
  if (auto pin = peach_pixel_surface::retain(ref)) {
    published = publishWebViewPixelSurface(
        surfaceAtom, surfaceId, generation, instance, pin.get(), contentWidth, contentHeight);
  }
  state.fetch_sub(uint64_t{1} << 32, std::memory_order_release);
  pool.release(slot);
  return published;
}

namespace {
// a Display P3 layer bitmap converts to sRGB the first time this instance draws it: a compositor
// that replays the scene uploads the shared pixels with their P3 tag, so a producer that never
// draws them never converts them. the converted pixels stay with the generator.
class DisplayP3Pixels final : public SkImageGenerator {
 public:
  DisplayP3Pixels(const SkImageInfo& target, const uint8_t* source, size_t stride, bool opaque,
                  bool sourceBgra, sk_sp<SkData> owned,
                  std::unique_ptr<peach_pixel_surface::Pin::LocalLease> lease)
      : SkImageGenerator(target), source_(source), stride_(stride), opaque_(opaque),
        sourceBgra_(sourceBgra), owned_(std::move(owned)), lease_(std::move(lease)) {}

 private:
  bool onGetPixels(const SkImageInfo& info, void* out, size_t rowBytes, const Options&) override {
    const auto& target = getInfo();
    const auto row = target.minRowBytes();
    if (!converted_) {
      auto converted = SkData::MakeUninitialized(target.computeByteSize(row));
      if (!converted ||
          !peach::convertBitmapGamut(static_cast<uint8_t*>(converted->writable_data()), row,
              source_, stride_, target.width(), target.height(), -1, opaque_, sourceBgra_,
              target.colorType() == kBGRA_8888_SkColorType))
        return false;
      converted_ = std::move(converted);
      owned_.reset();
      lease_.reset();
    }
    return SkPixmap(target, converted_->data(), row).readPixels(info, out, rowBytes);
  }

  const uint8_t* source_;
  size_t stride_;
  bool opaque_;
  bool sourceBgra_;
  sk_sp<SkData> owned_;
  std::unique_ptr<peach_pixel_surface::Pin::LocalLease> lease_;
  sk_sp<SkData> converted_;
};
}  // namespace

sk_sp<SkImage> sharedPixelRaster(const peach_pixel_surface::Pin& pixels) {
  using namespace peach_pixel_surface;
  if (pixels.image && !pixels.image->isTextureBacked()) return sk_ref_sp(pixels.image.get());
  const auto* data = pixels.localData();
  const auto& source = pixels.pixels();
  if (source.format == Format::encoded) {
#ifdef __EMSCRIPTEN__
    if (!peach_gif_require_picture_decoder()) return nullptr;
#endif
    if (source.length > SIZE_MAX) return nullptr;
    auto file = SkData::MakeUninitialized(static_cast<size_t>(source.length));
    if (!file || !pixels.copyPixels({static_cast<uint8_t*>(file->writable_data()), file->size()}))
      return nullptr;
    auto codec = SkCodec::MakeFromData(std::move(file));
    return codec ? SkCodecs::DeferredImage(std::move(codec)) : nullptr;
  }
  if (pixels.image && (data || !makeImage)) return sk_ref_sp(pixels.image.get());
  const bool opaque = source.flags & kOpaque;
  const bool displayP3 = source.flags & kDisplayP3;
  const bool swizzle = opaque && source.format == Format::bgra8;
  const auto color = source.format == Format::alpha8 ? kAlpha_8_SkColorType
      : source.format == Format::bgra8 ? kBGRA_8888_SkColorType
      : opaque ? kRGB_888x_SkColorType : kRGBA_8888_SkColorType;
  const auto alpha = swizzle ? kUnpremul_SkAlphaType
      : opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType;
  auto colorSpace = displayP3
      ? SkColorSpace::MakeRGB(SkNamedTransferFn::kSRGB, SkNamedGamut::kDisplayP3) : nullptr;
  const auto info = SkImageInfo::Make(source.width, source.height, color, alpha, std::move(colorSpace));
  sk_sp<SkData> owned;
  if (!data) {
    if (source.length > SIZE_MAX) return nullptr;
    owned = SkData::MakeUninitialized(static_cast<size_t>(source.length));
    if (!owned || !pixels.copyPixels({static_cast<uint8_t*>(owned->writable_data()), owned->size()}))
      return nullptr;
    data = owned->data();
  }
  const SkPixmap pixmap(info, data, source.stride);
  if (displayP3 && source.format != Format::alpha8) {
    std::unique_ptr<Pin::LocalLease> lease;
    if (!owned && !(lease = pixels.retainLocalPixels())) return nullptr;
    const auto target = SkImageInfo::Make(source.width, source.height,
        swizzle ? kRGB_888x_SkColorType : color,
        opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType, SkColorSpace::MakeSRGB());
    return SkImages::DeferredFromGenerator(std::make_unique<DisplayP3Pixels>(target,
        static_cast<const uint8_t*>(data), source.stride, opaque, source.format == Format::bgra8,
        std::move(owned), std::move(lease)));
  }
  // untagged raster targets keep source rgb values.
  if (swizzle || displayP3) {
    const auto target = SkImageInfo::Make(source.width, source.height,
        swizzle ? kRGB_888x_SkColorType : color,
        opaque ? kOpaque_SkAlphaType : kPremul_SkAlphaType,
        displayP3 ? SkColorSpace::MakeSRGB() : nullptr);
    const auto row = target.minRowBytes();
    auto converted = SkData::MakeUninitialized(target.computeByteSize(row));
    if (!converted) return nullptr;
    auto* out = static_cast<uint8_t*>(converted->writable_data());
    if (!pixmap.readPixels(target, out, row)) return nullptr;
    return SkImages::RasterFromData(target, std::move(converted), row);
  }
  if (owned) return SkImages::RasterFromData(info, std::move(owned), source.stride);
  auto lease = pixels.retainLocalPixels();
  if (!lease) return nullptr;
  auto image = SkImages::RasterFromPixmap(pixmap, [](const void*, void* ctx) {
    delete static_cast<Pin::LocalLease*>(ctx);
  }, lease.get());
  if (image) lease.release();
  return image;
}

sk_sp<SkImage> encodedSurfaceImage(const peach_pixel_surface::Pin& pixels, int waitingSlot, int width) {
  if (pixels.image && pixels.image->width() >= width) return sk_ref_sp(pixels.image.get());
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  const auto& source = pixels.pixels();
  if (source.length > SIZE_MAX) return nullptr;
  std::vector<uint8_t> file;
  const auto read = [&]() -> const uint8_t* {
    file.resize(static_cast<size_t>(source.length));
    return pixels.copyPixels(file) ? file.data() : nullptr;
  };
  if (!pixels.fileHash) {
    if (!read()) return nullptr;
    pixels.fileHash = SkChecksum::Hash64(file.data(), file.size());
  }
  SkISize size = SkISize::Make(source.width, source.height);
  while (size.width() / 2 >= width && size.width() > 1)
    size = {size.width() / 2, std::max(1, size.height() / 2)};
  bool pending = false;
  if (auto image = offThreadDecodedImage(pixels.fileHash, static_cast<size_t>(source.length), size, waitingSlot, pending, read)) {
    pixels.image.reset(SkRef(image.get()), [](SkImage* held) { held->unref(); });
    return image;
  }
  if (pending) return sk_ref_sp(pixels.image.get());
#endif
  // a host without an off-thread decoder, or a file it refused, decodes here.
  return sharedPixelRaster(pixels);
}

SkImage* sharedPixelImage(const peach_pixel_surface::Pin& pixels) {
  if (pixels.image) return pixels.image.get();
  const auto& source = pixels.pixels();
  // a picture's file is decoded, never uploaded as pixels.
  const bool fits = source.format != peach_pixel_surface::Format::encoded &&
      std::max(source.width, source.height) <= peach_pixel_surface::maxImageSide;
  auto image = !pixels.localData() && peach_pixel_surface::makeImage && fits
      ? sk_sp<SkImage>(peach_pixel_surface::makeImage(pixels)) : sharedPixelRaster(pixels);
  if (image) pixels.image.reset(image.release(), [](SkImage* img) { img->unref(); });
  return pixels.image.get();
}

std::string gpuStreamScope(uint32_t receiver) {
  return "gpu-" + std::to_string(receiver);
}

std::string scopedLiveFrameChannel(std::string_view scope, std::string_view channel) {
  std::string key(scope);
  key.append(1, '\0').append(channel);
  return key;
}

void visitNativeLiveFrames(int root, void* context,
                           void (*visit)(void*, std::string_view, SkImage*, int slot)) {
  for (const auto& [uri, frame] : device_frames) {
    if (!frame->held) continue;
    int slot = -1, shown = 0;
    for (const int id : cache().holders(uri))
      if (queued_node_in_root(id, root) && !shown++) slot = cache_node_slot(id);
    if (!shown) continue;
    auto channel = std::string_view(uri).substr(5);
    if (const auto split = channel.find('\0'); split != std::string_view::npos)
      channel.remove_prefix(split + 1);
    visit(context, channel, static_cast<SkImage*>(frame->held->image), shown == 1 ? slot : -1);
  }
}

void visitNativeLayerSlots(std::string_view channel, void* context, void (*visit)(void*, int slot)) {
  for (const auto& [uri, frame] : device_frames) {
    const auto name = std::string_view(uri).substr(5);
    if (channel.empty() ? !name.starts_with("metal-") : name != channel) continue;
    for (const int id : cache().holders(uri))
      if (const int slot = cache_node_slot(id); slot >= 0 && cache().node_key(id) == uri) visit(context, slot);
  }
}

bool installNativeLiveFrame(std::string_view channel, const uint8_t* bytes, uint32_t length,
                            uint32_t width, uint32_t height, bool opaque,
                            void (*damage)(void*, int slot), void* context) {
  sk_sp<SkImage> image;
  if (length && width && height) {
    image = decodedPixelImage(bytes, length, width, height, opaque, false);
  } else if (length) {
    image = decodeStaticImage(bytes, length);
  }
  return (!length || image) && publishNativeLiveImage(channel, image.get(), damage, context);
}

sk_sp<SkImage> liveTextureImage(void* texture, uint32_t width, uint32_t height) {
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
  if (texture && peach_gpu_bridge_texture_image)
    return sk_sp<SkImage>(peach_gpu_bridge_texture_image(texture, width, height));
#endif
  return nullptr;
}

bool publishNativeLiveFrame(std::string_view channel,
                            const peach_pixel_surface::Pin* pixels,
                            void (*damage)(void*, int slot),
                            void* context) {
  if (!pixels) return publishNativeLiveImage(channel, nullptr, damage, context);
  auto* image = sharedPixelImage(*pixels);
  return image && publishNativeLiveImage(channel, image, damage, context);
}

SkImage* findNativeLiveImage(std::string_view channel) {
  if (channel.empty()) return nullptr;
  const std::string uri = std::string("live:") + std::string(channel);
  const auto found = device_frames.find(uri);
  if (found == device_frames.end() || !found->second || !found->second->held) return nullptr;
  return static_cast<SkImage*>(found->second->held->image);
}

bool retireImagePort(uint32_t imagePort, void (*damage)(void*, int slot), void* context) {
  if (!imagePort) return false;
  bool changed = false;
  for (auto it = device_frames.begin(); it != device_frames.end();) {
    const auto& [uri, frame] = *it++;
    if (frame->imagePort == imagePort)
      changed |= publishNativeLiveImage(std::string_view(uri).substr(5), nullptr,
                                        damage, context, imagePort);
  }
  return changed;
}

bool publishNativeLiveImage(std::string_view channel, SkImage* image,
                            void (*damage)(void*, int slot), void* context, uint32_t imagePort) {
  if (channel.empty()) return false;
  const std::string key(channel);
  const std::string uri = std::string("live:") + key;
  if (!image) {
    // a late clear from a replaced producer must leave the new drawable alone.
    const auto found = device_frames.find(uri);
    if (imagePort && (found == device_frames.end() || found->second->imagePort != imagePort)) return false;
    peach_image::live_frames().apply(peach_image::LiveFrames::kClear, key, 0);
    // a retiring scene or Metal layer keeps its last drawable until its view leaves the tree.
    const auto tail = channel.substr(channel.rfind('\0') + 1);
    if (tail.starts_with("one-world-") || tail.starts_with("metal-")) {
      device_frames.erase(uri);
      return true;
    }
    if (found != device_frames.end()) {
      found->second->held.reset();
      ++found->second->revision;
      device_frames.erase(found);
    }
    for (const int id : cache().holders(uri)) {
      const int slot = cache_node_slot(id);
      if (cache().node_key(id) == uri) clear_held_image(id, slot, uri);
      if (slot >= 0) {
        peach_scene_dirty(slot, 1, 0);
        if (damage) damage(context, slot);
      }
    }
    return true;
  }
  peach_image::live_frames().apply(peach_image::LiveFrames::kPresent, key, 0);
  auto& frameSlot = device_frames[uri];
  if (!frameSlot) {
    frameSlot = std::make_shared<peach_image::DeviceFrameSlot>();
    // views laid out before a stream's first frame wait under their scoped keys
    if (const auto waiting = unpresented_scopes.extract(uri)) {
      for (const auto& scoped : waiting.mapped()) {
        if (device_frames.contains(scoped)) continue;
        for (const int id : cache().holders(scoped)) cache().node_hold(id, uri, false, false);
      }
    }
  }
  frameSlot->imagePort = imagePort;
  frameSlot->held = std::make_shared<HostHeldImage>(0, image, image_kit_version, image->hasMipmaps());
  frameSlot->drawn = false;
  ++frameSlot->revision;
  for (const int id : cache().holders(uri)) {
    if (cache().node_key(id) != uri) continue;
    const int slot = cache_node_slot(id);
    if (slot < 0) continue;
    cache().set_held_image(id, frameSlot->held);
    if (!peach_scene_image_is_live(slot)) {
      peach_scene_drop_leaf(slot);
      peach_scene_dirty(slot, 1, 0);
    }
#if defined(__EMSCRIPTEN__) && !defined(PEACH_GUEST)
    peach_image_invalidate_retained(slot);
#endif
    if (damage) damage(context, slot);
  }
  return true;
}
}  // namespace peach_image

extern "C" {
void peach_webview_frame_retire(int slot) { forget_webview_watch(slot); }
int peach_webview_has_any() { return !webview_watch_keys.empty(); }
}

#include "resources.h"

#include "../image/image_geometry.h"
#include "../layout/block_layout.h"
#include "../layout/layout.h"
#include "../scene_table.h"
#include "style/slot_records.h"
#include "style/style_entries.h"
#include "style/visual_style.h"
#include "utf.h"

#include <algorithm>
#include <cmath>
#include <set>
#include <unordered_map>
#include <utility>
#include <vector>

namespace peach::resources {
namespace {

constexpr double kFadeMs = 300;
constexpr uint32_t kResizeModeCover = 0;
constexpr uint32_t kResizeModeStretch = 2;
constexpr uint32_t kResizeModeRepeat = 4;
constexpr uint32_t kResizeModeCount = 6;

constexpr uint32_t kObjectFitCover = 1;
constexpr uint32_t kObjectFitFill = 2;
constexpr uint32_t kObjectFitScaleDown = 3;
constexpr uint32_t kObjectFitNone = 4;

struct ImageNode {
  // the picture the element shows, and the one it waits for
  peach_resource image = 0, next = 0;
  uint32_t mode = kResizeModeCover;
  float tint[4]{};
  bool tinted = false;
  bool modeSet = false;
  bool positionSet = false;
  float position[4]{};
  // its row took another item, whose picture follows none
  bool recycled = false;
  enum Fade : uint8_t { unseen, drawn, fading, shown } fade = unseen;
  double fadeStart = 0;
};

bool validUtf8String(const char* bytes, size_t len) {
  for (size_t i = 0; i < len;) {
    const uint8_t lead = static_cast<uint8_t>(bytes[i]);
    if (lead < 0x80) { ++i; continue; }
    size_t extra = 0;
    uint32_t cp = 0;
    if ((lead & 0xe0) == 0xc0) { extra = 1; cp = lead & 0x1f; }
    else if ((lead & 0xf0) == 0xe0) { extra = 2; cp = lead & 0x0f; }
    else if ((lead & 0xf8) == 0xf0) { extra = 3; cp = lead & 0x07; }
    else return false;
    if (i + extra >= len) return false;
    for (size_t k = 1; k <= extra; ++k) {
      const uint8_t c = static_cast<uint8_t>(bytes[i + k]);
      if ((c & 0xc0) != 0x80) return false;
      cp = (cp << 6) | (c & 0x3f);
    }
    if ((extra == 1 && cp < 0x80) || (extra == 2 && cp < 0x800) || (extra == 3 && cp < 0x10000) ||
        cp > 0x10ffff || (cp >= 0xd800 && cp <= 0xdfff))
      return false;
    i += extra + 1;
  }
  return true;
}

bool validColorEntry(const peach_closure_style_entry& entry) {
  if (entry.unit != PEACH_STYLE_NUMBER && entry.unit != PEACH_STYLE_DARK) return false;
  for (double c : entry.value) if (!std::isfinite(c) || c < 0 || c > 1) return false;
  return true;
}

}  // namespace

struct Store {
  std::unordered_map<peach_resource, Resource> byId;
  // the id map owns the resources and the strings indexed here.
  std::unordered_map<std::string_view, Resource*> byUrl;
  peach_resource next = 1;
  peach_style_store::SlotRecords<ImageNode> nodes;
  std::set<int> fading;
  struct AppearanceWatch {
    peach_resource resource;
    bool resize;
    ImageAppearance stage;
  };
  std::unordered_map<int, AppearanceWatch> appearances;
  std::set<int> readyAppearances;
  peach_resource_cancel_fn cancel = nullptr;
  void* cancelUser = nullptr;
};

namespace {

ImageNode& nodeOf(Store& store, int slot) {
  if (static_cast<size_t>(slot) >= store.nodes.size()) store.nodes.resize(static_cast<size_t>(slot) + 1);
  return store.nodes.write(static_cast<size_t>(slot));
}

void dropUnused(Store& store, Host& host, Resource* resource) {
  if (resource->refs || resource->users) return;
  if (resource->state == Resource::loading && store.cancel)
    store.cancel(store.cancelUser, resource->id);
  host.onDropped(resource->id);
  store.byUrl.erase(resource->url);
  store.byId.erase(resource->id);
}

void letGo(Store& store, Host& host, peach_resource id) {
  auto* resource = find(store, id);
  if (!resource) return;
  resource->users--;
  dropUnused(store, host, resource);
}

// the picture the element was last given
peach_resource asked(const ImageNode& node) { return node.next ? node.next : node.image; }

bool settled(const Resource& resource) {
  return resource.state == Resource::loaded || resource.state == Resource::failed;
}

void replace(Store& store, Host& host, int slot, ImageNode& node, peach_resource image) {
  letGo(store, host, std::exchange(node.image, image));
  node.fade = ImageNode::unseen;
  store.fading.erase(slot);
}

void report(Host& host, peach_surface surface, int slot, const Resource& resource) {
  peach_event value{resource.state == Resource::loaded ? PEACH_EVENT_RESOURCE_LOADED
                                                       : PEACH_EVENT_RESOURCE_FAILED,
                    surface, host.table().handle(slot), host.timeFor(surface)};
  value.data.resource = {resource.id, resource.width, resource.height};
  host.emitEvent(surface, value);
}

bool appearanceReady(Store& store, int slot, const Resource& resource) {
  const auto watch = store.appearances.find(slot);
  if (watch == store.appearances.end()) return false;
  if (watch->second.resize || resource.state == Resource::failed) {
    store.readyAppearances.insert(slot);
  } else {
    store.readyAppearances.erase(slot);
    store.appearances.erase(watch);
  }
  return true;
}

void settle(Store& store, Host& host, Resource& resource, uint32_t width, uint32_t height,
            bool first = true) {
  resource.state = width && height ? Resource::loaded : Resource::failed;
  resource.width = width;
  resource.height = height;
  if (first) host.onSettled(resource.id);
  std::set<peach_surface> changedLayouts;
  std::vector<int> matching;
  store.nodes.forEach([&](int slot, const ImageNode& node) {
    if ((node.image == resource.id || node.next == resource.id) && host.slotLive(slot)) matching.push_back(slot);
  });
  for (const int slot : matching) {
    if (auto& node = nodeOf(store, slot); node.next == resource.id)
      replace(store, host, slot, node, std::exchange(node.next, 0));
    const auto surface = host.slotSurface(slot);
    const bool layoutChanged = peach_layout::setReplacedSize(
        slot, resource.state == Resource::loaded ? width : 0,
        resource.state == Resource::loaded ? height : 0);
    if (layoutChanged) changedLayouts.insert(surface);
    if (first && !appearanceReady(store, slot, resource)) report(host, surface, slot, resource);
    host.onNodeSettled(slot, surface, resource, first, layoutChanged);
  }
  for (const auto surface : changedLayouts) host.relayout(surface);
}

}  // namespace

Store* create() { return new Store; }
void destroy(Store* store) { delete store; }

Resource* find(Store& store, peach_resource id) {
  const auto found = store.byId.find(id);
  return found == store.byId.end() ? nullptr : &found->second;
}

bool isNativeImageUrl(std::string_view url) {
  return url.starts_with("snapshot:") || url.starts_with("live:");
}

bool startLoad(Host& host, Resource& resource) {
  if (resource.state != Resource::idle || !host.hasLoader()) return false;
  resource.state = Resource::loading;
  host.loadResource(resource.id, resource.url);
  return true;
}

void resumeLoads(const Store& store, const peach_host_services& services) {
  for (const auto& [id, resource] : store.byId)
    if (resource.state == Resource::loading)
      services.load_resource(services.user, id, resource.url.data(), resource.url.size());
}

peach_status createResource(Store& store, Host& host, const char* url, size_t len,
                            peach_resource* out) {
  if (!url || !len || !out || !validUtf8String(url, len)) return PEACH_E_INVALID;
  const std::string_view source(url, len);
  if (const auto found = store.byUrl.find(source); found != store.byUrl.end()) {
    ++found->second->refs;
    *out = found->second->id;
    return PEACH_OK;
  }
  if (!store.next) return host.failNoMemory("resource ids exhausted");
  const auto id = store.next++;
  auto& resource = store.byId.try_emplace(id).first->second;
  resource.id = id;
  resource.url.assign(source);
  resource.refs = 1;
  if (isNativeImageUrl(source)) resource.state = Resource::loaded;
  store.byUrl.emplace(resource.url, &resource);
  *out = id;
  return PEACH_OK;
}

void releaseResource(Store& store, Host& host, peach_resource id) {
  auto* resource = find(store, id);
  if (!resource || !resource->refs) return;
  resource->refs--;
  dropUnused(store, host, resource);
}

peach_status readResource(Store& store, peach_resource id, peach_resource_info* out) {
  if (!out) return PEACH_E_INVALID;
  auto* resource = find(store, id);
  if (!resource) return PEACH_E_STALE_HANDLE;
  const bool loaded = resource->state == Resource::loaded;
  *out = {resource->state, loaded ? resource->width : 0, loaded ? resource->height : 0};
  return PEACH_OK;
}

void setCanceller(Store& store, peach_resource_cancel_fn cancel, void* user) {
  store.cancel = cancel;
  store.cancelUser = user;
}

peach_status decoded(Store& store, Host& host, peach_resource id, uint32_t width, uint32_t height,
                     const uint8_t* rgba, size_t len) {
  auto* resource = find(store, id);
  if (!resource) return PEACH_E_STALE_HANDLE;
  const bool first = resource->state == Resource::loading;
  if (!first && (resource->state != Resource::loaded || resource->svg || !width || !height))
    return PEACH_E_STATE;
  if (width && height) {
    const auto oldWidth = resource->width, oldHeight = resource->height;
    resource->width = width;
    resource->height = height;
    const auto status = host.onDecoded(*resource, rgba, len);
    if (status != PEACH_OK) {
      resource->width = oldWidth;
      resource->height = oldHeight;
      return status;
    }
  }
  settle(store, host, *resource, width, height, first);
  return PEACH_OK;
}

peach_status ready(Store& store, Host& host, peach_resource id, const uint8_t* bytes, size_t len) {
  auto* resource = find(store, id);
  if (!resource) return PEACH_E_STALE_HANDLE;
  if (resource->state != Resource::loading) return PEACH_E_STATE;
  if (!bytes || !len) return PEACH_E_INVALID;
  const auto status = host.onEncoded(*resource, bytes, len);
  if (status != PEACH_OK) return status;
  settle(store, host, *resource, static_cast<uint32_t>(resource->width),
         static_cast<uint32_t>(resource->height));
  return PEACH_OK;
}

peach_status sized(Store& store, Host& host, peach_resource id, uint32_t width, uint32_t height,
                   double scale) {
  auto* resource = find(store, id);
  if (!resource) return PEACH_E_STALE_HANDLE;
  if (resource->state != Resource::loading) return PEACH_E_STATE;
  if (!std::isfinite(scale) || scale < 0) return PEACH_E_INVALID;
  resource->scale = scale;
  settle(store, host, *resource, width, height);
  return PEACH_OK;
}

void show(Store& store, Host& host, int slot, peach_resource image, bool startNow) {
  if (slot < 0) return;
  auto& node = nodeOf(store, slot);
  const bool recycled = std::exchange(node.recycled, false);
  if (asked(node) == image) return;
  store.appearances.erase(slot);
  store.readyAppearances.erase(slot);
  letGo(store, host, std::exchange(node.next, 0));
  auto* next = find(store, image);
  if (next && node.image != image) next->users++;
  // an <img> shows its picture until the next one is at hand
  // https://html.spec.whatwg.org/multipage/images.html#updating-the-image-data
  const auto* current = find(store, node.image);
  if (next && !settled(*next) && current && current->state == Resource::loaded && !recycled &&
      peach_layout::usesCssLayout(slot)) {
    node.next = image;
  } else if (node.image != image) {
    replace(store, host, slot, node, next ? image : 0);
    const bool loaded = next && next->state == Resource::loaded;
    peach_layout::setReplacedSize(slot, loaded ? next->width : 0, loaded ? next->height : 0);
  }
  if (!next) return;
  if (settled(*next)) report(host, host.slotSurface(slot), slot, *next);
  else if (startNow) startLoad(host, *next);
}

void recycle(Store& store, int slot) {
  if (auto* node = slot >= 0 ? store.nodes.find(static_cast<size_t>(slot)) : nullptr) node->recycled = true;
}

bool ensureLoaded(Store& store, Host& host, int slot) {
  auto* res = find(store, slot < 0 ? 0 : asked(store.nodes.read(static_cast<size_t>(slot))));
  if (!res) return false;
  if (res->state == Resource::idle) return startLoad(host, *res);
  return true;
}

void retireNode(Store& store, Host& host, int slot) {
  if (slot < 0 || !store.nodes.find(static_cast<size_t>(slot))) return;
  show(store, host, slot, 0);
  store.nodes.reset(static_cast<size_t>(slot));
}

peach_resource shown(const Store& store, int slot) {
  return slot >= 0 ? store.nodes.read(static_cast<size_t>(slot)).image : 0;
}

void watchAppearance(Store& store, Host& host, int slot, bool resize, ImageAppearance appearance) {
  if (!host.slotLive(slot)) return;
  if (!appearance) {
    store.readyAppearances.erase(slot);
    store.appearances.erase(slot);
    return;
  }
  const auto* resource = find(store, slot < 0 ? 0 : asked(store.nodes.read(static_cast<size_t>(slot))));
  if (!resource) return;
  store.appearances.insert_or_assign(slot, Store::AppearanceWatch{resource->id, resize, std::move(appearance)});
  if (resource->state == Resource::loaded || resource->state == Resource::failed) {
    appearanceReady(store, slot, *resource);
  }
}

void applyAppearance(Store& store, Host& host, peach_core* core, peach_surface surface) {
  if (store.readyAppearances.empty()) return;
  std::vector<int> ready(store.readyAppearances.begin(), store.readyAppearances.end());
  std::vector<int> applied;
  peach_txn* txn = nullptr;
  for (const int slot : ready) {
    if (host.slotSurface(slot) != surface) continue;
    const auto found = store.appearances.find(slot);
    if (found == store.appearances.end()) {
      applied.push_back(slot);
      continue;
    }
    const auto watchResource = found->second.resource;
    const auto stage = found->second.stage;
    const auto* resource = find(store, watchResource);
    if (resource) {
      if (!txn && peach_txn_begin(core, surface, &txn) != PEACH_OK) return;
      const auto status = stage(txn, *resource);
      if (status != PEACH_OK) {
        peach_txn_abandon(txn);
        return;
      }
    }
    applied.push_back(slot);
  }
  if (txn && peach_txn_commit(txn) != PEACH_OK) {
    peach_txn_abandon(txn);
    return;
  }
  for (const int slot : applied) {
    store.readyAppearances.erase(slot);
    store.appearances.erase(slot);
  }
}

bool styleValid(const peach_closure_style_entry& entry) {
  using peach_style_store::field;
  if (entry.field == field("resizeMode"))
    return entry.unit == PEACH_STYLE_UNSET ||
           (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] >= 0 &&
            entry.value[0] < kResizeModeCount &&
            entry.value[0] == static_cast<uint32_t>(entry.value[0]));
  if (entry.field == field("tintColor"))
    return entry.unit == PEACH_STYLE_UNSET || validColorEntry(entry);
  if (entry.field == field("objectPosition")) {
    if (entry.unit == PEACH_STYLE_UNSET) return true;
    if (entry.unit != PEACH_STYLE_NUMBER) return false;
    for (double component : entry.value)
      if (!std::isfinite(component)) return false;
    return true;
  }
  return false;
}

bool applyStyle(Store& store, int slot, const peach_closure_style_entry& entry) {
  if (slot < 0) return false;
  using peach_style_store::field;
  auto& image = nodeOf(store, slot);
  if (entry.field == field("resizeMode")) {
    image.modeSet = entry.unit != PEACH_STYLE_UNSET;
    image.mode = image.modeSet ? static_cast<uint32_t>(entry.value[0]) : kResizeModeCover;
  } else if (entry.field == field("tintColor")) {
    image.tinted = entry.unit != PEACH_STYLE_UNSET;
    for (int channel = 0; channel < 4; ++channel)
      image.tint[channel] = static_cast<float>(entry.value[channel]);
  } else if (entry.field == field("objectPosition")) {
    image.positionSet = entry.unit != PEACH_STYLE_UNSET;
    for (int component = 0; component < 4; ++component)
      image.position[component] = static_cast<float>(entry.value[component]);
  } else {
    return false;
  }
  return true;
}

bool draw(Store& store, Host& host, int slot, ImageDraw& out) {
  auto* imagePtr = slot >= 0 ? store.nodes.find(static_cast<size_t>(slot)) : nullptr;
  if (!imagePtr) return false;
  auto& image = *imagePtr;
  const auto* resource = find(store, image.image);
  const auto* d = host.table().doubles(slot);
  if (!resource || resource->state != Resource::loaded || resource->width <= 0 ||
      resource->height <= 0 || d[peach_scene::kWidth] <= 0 || d[peach_scene::kHeight] <= 0)
    return false;
  const auto* content = peach_layout::replacedContent(slot);
  out.clip = content ? peach_rect{content->x, content->y, content->width, content->height}
                     : peach_rect{0, 0, d[peach_scene::kWidth], d[peach_scene::kHeight]};
  const double w = out.clip.width, h = out.clip.height;
  const uint32_t mode = content && !image.modeSet ? kResizeModeStretch : image.mode;
  if (w <= 0 || h <= 0) return false;
  const double imgW = resource->width, imgH = resource->height;
  out.image = image.image;
  out.imageWidth = imgW;
  out.imageHeight = imgH;
  out.pixelated = !resource->svg && peach_style_store::visualPixelatedImages(slot);
  if (peach_layout::usesCssLayout(slot)) {
    uint32_t fit = kObjectFitFill;
    host.hasObjectFit(slot, fit);
    double width = w, height = h;
    if (fit != kObjectFitFill) {
      const double contain = std::min(w / imgW, h / imgH);
      const double scale = fit == kObjectFitCover ? std::max(w / imgW, h / imgH)
          : fit == kObjectFitScaleDown ? std::min(1.0, contain)
          : fit == kObjectFitNone ? 1 : contain;
      width = imgW * scale;
      height = imgH * scale;
    }
    const double x = image.positionSet ? (w - width) * image.position[0] / 100 + image.position[1]
                                       : (w - width) / 2;
    const double y = image.positionSet ? (h - height) * image.position[2] / 100 + image.position[3]
                                       : (h - height) / 2;
    out.place = {out.clip.x + x, out.clip.y + y, width, height};
    return true;
  }
  out.repeat = mode == kResizeModeRepeat;
  out.resizeMode = mode;
  if (image.tinted) std::copy(std::begin(image.tint), std::end(image.tint), out.tint);
  const auto surface = host.slotSurface(slot);
  const auto device = host.deviceFor(surface);
  const bool ios = device.personality == PEACH_PERSONALITY_IOS;
  const double displayScale = ios ? device.scale : 1;
  out.imageScale = ios && resource->scale > 0 ? resource->scale : displayScale;
  double input[26];
  std::fill_n(input, 26, NAN);
  input[0] = mode; input[1] = ios;
  input[2] = imgW; input[3] = imgH; input[4] = w; input[5] = h;
  input[6] = out.imageScale;
  input[7] = input[24] = input[25] = 0;
  double placement[14] = {};
  peach_image::place(input, placement, displayScale);
  out.place = {out.clip.x + placement[4], out.clip.y + placement[6], placement[8], placement[9]};
  out.alpha = 1;
  if (device.personality == PEACH_PERSONALITY_ANDROID) {
    if (image.fade == ImageNode::unseen) {
      image.fade = ImageNode::drawn;
      store.fading.insert(slot);
    }
    const double elapsed = (host.timeFor(surface) - image.fadeStart) / kFadeMs;
    out.alpha = image.fade == ImageNode::drawn
                    ? 0
                    : std::isfinite(elapsed) ? std::clamp(elapsed, 0.0, 1.0) : 1.0;
  }
  return true;
}

bool pixelated(const Store& store, int slot) {
  if (!peach_style_store::visualPixelatedImages(slot)) return false;
  const auto found = store.byId.find(shown(store, slot));
  return found != store.byId.end() && !found->second.svg;
}

void frame(Store& store, Host& host) {
  const auto surface = host.activeSurface();
  const double time = host.timeFor(surface);
  std::vector<int> changed;
  for (auto it = store.fading.begin(); it != store.fading.end();) {
    const int slot = *it;
    auto* imagePtr = slot >= 0 ? store.nodes.find(static_cast<size_t>(slot)) : nullptr;
    if (!imagePtr) {
      it = store.fading.erase(it);
      continue;
    }
    if (!host.slotOnActiveSurface(slot)) { ++it; continue; }
    auto& image = *imagePtr;
    if (image.fade == ImageNode::drawn) {
      image.fade = ImageNode::fading;
      image.fadeStart = time;
    }
    if (!std::isfinite(time) || time - image.fadeStart >= kFadeMs) {
      image.fade = ImageNode::shown;
      it = store.fading.erase(it);
    } else ++it;
    changed.push_back(slot);
  }
  for (const int slot : changed) host.onNodeFadeChanged(slot);
}

const Resource* loading(const Store& store, int slot) {
  const auto* node = store.nodes.find(static_cast<size_t>(slot));
  if (!node) return nullptr;
  const auto found = store.byId.find(asked(*node));
  return found != store.byId.end() && found->second.state == Resource::loading ? &found->second : nullptr;
}

bool animating(const Store& store, Host& host) {
  return std::any_of(store.fading.begin(), store.fading.end(),
                     [&](int slot) { return host.slotOnActiveSurface(slot); });
}

}  // namespace peach::resources

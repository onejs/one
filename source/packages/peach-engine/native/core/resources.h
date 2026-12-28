#pragma once

// shared image resource table and placement (peach_core.h resources + peach_core_image.h),
// compiled into both closure links and shipping wasm over a thin Host adapter.

#include "node_table.h"
#include "peach_core_closure.h"
#include "peach_core_image.h"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace peach_paint { struct SvgImage; }

namespace peach::resources {

struct Resource {
  enum State : uint8_t { idle, loading, loaded, failed };
  peach_resource id = 0;
  std::string url;
  uint32_t refs = 0, users = 0;
  State state = idle;
  double width = 0, height = 0;
  double scale = 0;
  bool animated = false;
  std::shared_ptr<peach_paint::SvgImage> svg;
  std::shared_ptr<const void> hostImage;
};

struct ImageDraw {
  peach_resource image = 0;
  double imageWidth = 0, imageHeight = 0;
  double imageScale = 1;
  peach_rect place{};
  peach_rect clip{};
  bool repeat = false;
  bool pixelated = false;
  uint32_t resizeMode = 0;
  float tint[4] = {0, 0, 0, -1};
  double alpha = 1;
};

struct Store;
using ImageAppearance = std::function<peach_status(peach_txn*, const Resource&)>;

struct Host {
  virtual ~Host() = default;
  virtual peach_core_scene::Table& table() = 0;
  virtual bool slotLive(int slot) = 0;
  virtual bool slotOnActiveSurface(int slot) = 0;
  virtual peach_surface slotSurface(int slot) = 0;
  virtual peach_surface activeSurface() = 0;
  virtual peach_device deviceFor(peach_surface surface) = 0;
  virtual double timeFor(peach_surface surface) = 0;
  virtual bool hasObjectFit(int slot, uint32_t& fitOut) = 0;
  virtual bool hasLoader() = 0;
  virtual void loadResource(peach_resource id, std::string_view url) = 0;
  virtual peach_status onDecoded(Resource& resource, const uint8_t* rgba, size_t len) = 0;
  virtual peach_status onEncoded(Resource& resource, const uint8_t* bytes, size_t len) = 0;
  virtual void onDropped(peach_resource id) = 0;
  virtual void onSettled(peach_resource id) = 0;
  virtual void onNodeSettled(int slot, peach_surface surface, const Resource& resource,
                             bool first, bool layoutChanged) = 0;
  virtual void onNodeFadeChanged(int slot) = 0;
  virtual void emitEvent(peach_surface surface, const peach_event& event) = 0;
  virtual void relayout(peach_surface surface) = 0;
  virtual peach_status failNoMemory(const char* message) = 0;
};

Store* create();
void destroy(Store* store);
Resource* find(Store& store, peach_resource id);
bool isNativeImageUrl(std::string_view url);
bool startLoad(Host& host, Resource& resource);
void resumeLoads(const Store& store, const peach_host_services& services);

peach_status createResource(Store& store, Host& host, const char* url, size_t len,
                            peach_resource* out);
void releaseResource(Store& store, Host& host, peach_resource id);
peach_status readResource(Store& store, peach_resource id, peach_resource_info* out);
void setCanceller(Store& store, peach_resource_cancel_fn cancel, void* user);

peach_status decoded(Store& store, Host& host, peach_resource id, uint32_t width, uint32_t height,
                     const uint8_t* rgba, size_t len);
peach_status ready(Store& store, Host& host, peach_resource id, const uint8_t* bytes, size_t len);
peach_status sized(Store& store, Host& host, peach_resource id, uint32_t width, uint32_t height,
                   double scale);

void show(Store& store, Host& host, int slot, peach_resource image, bool startNow = true);
// the slot's next picture is of another item, so it waits for none
void recycle(Store& store, int slot);
bool ensureLoaded(Store& store, Host& host, int slot);
void retireNode(Store& store, Host& host, int slot);
peach_resource shown(const Store& store, int slot);
void watchAppearance(Store& store, Host& host, int slot, bool resize, ImageAppearance appearance);
void applyAppearance(Store& store, Host& host, peach_core* core, peach_surface surface);

bool styleValid(const peach_closure_style_entry& entry);
bool applyStyle(Store& store, int slot, const peach_closure_style_entry& entry);
bool draw(Store& store, Host& host, int slot, ImageDraw& out);
bool pixelated(const Store& store, int slot);
void frame(Store& store, Host& host);
bool animating(const Store& store, Host& host);
// an image the slot waits for, or nullptr
const Resource* loading(const Store& store, int slot);

}  // namespace peach::resources

namespace peach_core_impl {
void watchImageAppearance(peach_core* core, peach_node node, bool resize,
                          peach::resources::ImageAppearance appearance);
}

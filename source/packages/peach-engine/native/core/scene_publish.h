#ifndef PEACH_CORE_SCENE_PUBLISH_H_
#define PEACH_CORE_SCENE_PUBLISH_H_

#include "node_table.h"
#include "peach_core_list.h"
#include "../animation/lottie_intents.h"
#include "leaf_record.h"
#include "node_paint_state.h"
#include "peach_core_scene.h"
#include "pixel_surface.h"
#include <array>
#include <cstring>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace peach_core_scene {

// a publish costs what changed: the walk enters only a subtree whose wire or
// frame stamp moved since the owner's last publish, and what it sent of a node
// is one fixed-size entry indexed by slot
class ScenePublisher {
 public:
  enum class Route { current, incremental, requestFull, publish };
  using PresentedScrolls = std::map<peach_node, std::array<double, 2>>;
  struct BitmapPublication {
    uint64_t id = 0;
    std::span<const uint8_t> record;
    std::shared_ptr<peach_pixel_surface::Pin> pin;
  };
  // the slot blocks a remote viewer moves this publisher's scroll views through,
  // numbered from 1 within the viewer's range so every importer of the stream
  // maps a view to the same block
  struct RemoteSlots {
    double next = 0, end = 0, block = 0;
    std::vector<double> released;
    std::unordered_map<int32_t, double> bases;
    double take(int32_t tag) {
      if (const auto found = bases.find(tag); found != bases.end()) return found->second;
      double base = 0;
      if (!released.empty()) {
        base = released.back();
        released.pop_back();
      } else if (block > 0 && next + block <= end) {
        base = std::exchange(next, next + block);
      }
      if (base > 0) bases.emplace(tag, base);
      return base;
    }
    void release(int32_t tag) {
      const auto found = bases.find(tag);
      if (found == bases.end()) return;
      released.push_back(found->second);
      bases.erase(found);
    }
  };
  struct RemoteScroll {
    RemoteSlots* slots = nullptr;
    std::vector<double>& offsets;
    std::vector<double>* rasterOffers = nullptr;
    PresentedScrolls* presented = nullptr;
    // the pixels per point the receiver shows this scene at
    double pixelsPerPoint = 0;
    bool deferredImages = false;
  };
  struct PackedSpan {
    std::span<const uint8_t> bytes;
    uint64_t hash = 0;
  };
  struct PackedPaintProps {
    std::span<const uint8_t> bytes;
    bool defaultValues = false;
    uint64_t hash = 0;
  };
  struct Source {
    void* user;
    std::span<const peach_style_entry> (*style)(void*, uint32_t);
    std::vector<peach_style_entry> (*oneTransform)(void*, int);
    uint32_t (*textRevision)(void*, int);
    std::string_view (*text)(void*, int);
    // the slot's leaf paint record (native/core/leaf_record.h)
    peach_leaf_record::View (*leaf)(void*, int);
    std::optional<std::array<double, 2>> (*boundScroll)(int);
    std::vector<double> (*glassProgram)(void*, int);
    peach_scene_scroll_paint_record (*scrollPaint)(void*, int);
    std::vector<double> (*backdropGroup)(void*, int);
    std::vector<double> (*caret)(void*, int);
    std::vector<double> (*editMenu)(void*, int);
    std::vector<uint8_t> (*glassContent)(void*, int);
    std::span<const uint8_t> (*hit)(void*, int);
    bool (*scrollPosition)(void*, int, peach_scene_scroll_position_record&);
    const peach_scene_centered_record* (*centeredPlacement)(int);
    std::optional<BitmapPublication> (*guestBitmap)(std::string_view) = nullptr;
    std::optional<std::array<double, 4>> (*flexTransform)(void*, int) = nullptr;
    std::optional<peach_scene_glass_glow_record> (*glassGlow)(void*, int) = nullptr;
    float (*foregroundMix)(void*, int) = nullptr;
    // the slot's graph presentation template (graph_presentation.h), empty for none
    std::span<const uint8_t> (*graphPresentation)(int, size_t& clockBytes) = nullptr;
    // the slot's media intents after a sequence (animation/lottie_intents.h)
    std::vector<peach_lottie_tenant::MediaIntent> (*mediaIntents)(int, uint32_t) = nullptr;
    // the slot's running layout transition and its config, or null
    const peach_scene_layout_transition_record* (*layoutTransition)(int, std::span<const uint8_t>&) = nullptr;
    // a node's children with the removed children held for their exits
    std::span<const peach_node> (*withExits)(peach_node, std::span<const peach_node>,
                                             std::vector<peach_node>&) = nullptr;
    // the width a guest bitmap leaf packs at for a box of this size, and its packed pixels
    int (*guestBitmapRasterWidth)(const peach_pixel_surface::Pin&, const double*, double, double) = nullptr;
    std::span<const uint8_t> (*guestBitmapRaster)(const peach_pixel_surface::Pin&, double*, int, std::string_view*) = nullptr;
    std::span<const uint8_t> (*sharedInlineRaster)(std::span<const uint8_t>, std::string_view*) = nullptr;
    // a picture leaf as a remote viewer receives it, its images offered as shared
    // rasters at the size it shows them (paint/text_transport.h), and the count of
    // image variants made, which a picture that named a coarser one waits on
    std::span<const uint8_t> (*remotePicture)(int, std::span<const uint8_t>, std::vector<double>*, double,
                                              bool*) = nullptr;
    uint64_t (*remotePictureVariantsMade)() = nullptr;
    uint32_t packetByteLimit = UINT32_MAX;
    RemoteScroll* remoteScroll = nullptr;
    bool (*hasRemoteAssetProps)(int) = nullptr;
    peach_list_presentation (*listRow)(int) = nullptr;
    std::vector<uint8_t> (*layerShader)(int) = nullptr;
    std::span<const uint8_t> (*hostMetadata)(peach_node) = nullptr;
    bool (*isOneNode)(int) = nullptr;
    bool (*isSwiftLayout)(int) = nullptr;
    std::span<const uint8_t> (*oneAccessibility)(int) = nullptr;
    // the slot's own opacity where the reader presents another over it, nan for the one it shows
    double (*ownOpacity)(int) = nullptr;
    // the style an animation shows on the slot in place of its own, empty for none
    std::vector<peach_style_entry> (*presentedStyle)(int) = nullptr;
    // the frame time a layout transition is sent at, for a reader on another clock
    double layoutSampleMs = NAN;
    bool publishImported = false;
    // optional direct view of per-slot 16-byte TextLane records (uint32_t revision at offset 12)
    const uint8_t* textLaneBytes = nullptr;
    size_t textLaneCount = 0;
    bool directLeaf = false;
  };
  struct Result {
    peach_status status;
    const uint8_t* bytes = nullptr;
    size_t length = 0;
    bool full = false;
    std::span<const int32_t> removed{};
    std::span<const uint32_t> changed{};
    const char* reason = nullptr;
    std::span<const uint32_t> changedMeta{};
    uint64_t sequence = 0;
    std::span<const peach_node> mediaNodes{};
  };
  struct PacketBuffer {
    std::unique_ptr<uint8_t[]> ptr;
    size_t len = 0;
    size_t cap = 0;
    uint8_t* data() { return ptr.get(); }
    size_t size() const { return len; }
    size_t capacity() const { return cap; }
    void clear() { len = 0; }
    void release() { ptr.reset(); len = cap = 0; }
    [[gnu::noinline]] void reserve(size_t need) {
      if (need <= cap) return;
      size_t next = cap ? cap : 4096;
      while (next < need) next = next > (SIZE_MAX >> 1) ? need : next * 2;
      auto buf = std::unique_ptr<uint8_t[]>(new uint8_t[next]);
      if (len) std::memcpy(buf.get(), ptr.get(), len);
      ptr = std::move(buf);
      cap = next;
    }
    [[gnu::always_inline]] inline uint8_t* extend(size_t add) {
      const size_t at = len;
      const size_t next = at + add;
      if (__builtin_expect(next > cap, 0)) reserve(next);
      len = next;
      return ptr.get() + at;
    }
  };
  struct PacketTarget {
    size_t capacity;
#ifdef PEACH_GUEST
    uint8_t* bytes;
#else
    void (*write)(size_t, const void*, size_t);
#endif
    void store(size_t offset, const void* data, size_t size) const;
  };
  explicit ScenePublisher(Table& table) : table_(table) {}
  // a node's guest props, or false when they are not ready yet; the publish
  // then leaves its guest for a later one
  using NativeGuestEncode = bool (*)(int slot, const NodeRecord& record, std::vector<uint8_t>& out);
  static void setNativeGuestCodec(NativeGuestEncode encode);
  Result publish(const peach_scene_batch& request, const Source& source,
                 bool includeGuests = false, const PacketTarget* target = nullptr);
  Result publishMetadata(peach_scene_owner owner, const PacketTarget& target, peach_node node,
                         std::span<const uint8_t> graph);
  // a reader lost this publisher's stream: every surface's next packet is full
  void requestFull(uint64_t publisher);
  uint32_t route(uint64_t publisher, std::string_view name, Route op, uint32_t generation,
                 bool hasRoot);
  void snapshot(SnapshotWriter& out) const;
  void restore(SnapshotReader& in);

 private:
  struct Listing {
    uint32_t first = 0, count = 0;
    int32_t tag = 0;
  };
  // what the receiver holds of one node: revisions where the store keeps one,
  // a hash of the record bytes where it does not
  struct Entry {
    peach_node handle = PEACH_NODE_NONE;
    // the owner's identity at its last full publish; a full publish takes a
    // new one, which forgets every entry of the old tree at once
    uint32_t owner = 0;
    // the publish that last reached it or listed it as a child
    uint64_t seen = 0;
    // the publish that last walked it
    uint64_t reached = 0;
    std::array<double, 4> frame{};
    double children = 0;
    uint64_t style = 0, leaf = 0;
    uint64_t lanes = 0, paintProps = 0, paintStyle = 0;
    double notifiedStyle = 0;
    uint64_t guestPropsRevision = 0;
    double fabricTextEpsilon = 0;
    uint32_t text = 0;
    Listing listing;
    uint32_t hostFlags = 0;
    peach_node_kind kind{};
    bool hasCold = false;
  };
  // lazily allocated per-slot state for fields that are zero on most nodes
  struct ColdEntry {
    uint64_t bitmap = 0, stacking = 0, hit = 0, scrollPosition = 0;
    uint64_t pictureVariants = 0, scroll = 0, modelScroll = 0, paintState = 0;
    uint64_t layoutPlacement = 0, controllerLayout = 0, guestView = 0, sharedLayout = 0;
    uint64_t controllerAccessibility = 0, hostMetadata = 0, oneAccessibility = 0;
    // the pixels per point its picture's shared images were sized for, 0 for none
    double pictureDensity = 0;
    // the width its guest bitmap was packed at, 0 for none
    int rasterWidth = 0;
  };
  // lazily allocated per-slot state for optional publisher callbacks
  struct OptionalEntry {
    uint64_t backgroundImages = 0, textFade = 0, listRow = 0, layerShader = 0;
    uint64_t glassProgram = 0, scrollPaint = 0, backdropGroup = 0, caret = 0, editMenu = 0, glassContent = 0;
    uint64_t cssPaintParent = 0;
    uint64_t flexTransform = 0, glassGlow = 0, foregroundMix = 0, graphPresentation = 0;
    uint64_t layoutTransition = 0, centered = 0, oneTransform = 0, presentedStyle = 0;
    // the last media intent sequence the receiver holds
    uint32_t mediaIntent = 0;
  };
  struct Owner {
    uint32_t generation = 0;
    uint64_t sequence = 0;
    bool full = true, retired = false;
    uint32_t id = 0;
    peach_node root = PEACH_NODE_NONE;
    // the wire and frame clocks at the last publish
    double wire = 0, frame = 0;
    std::vector<peach_node> lists;
    // a reused slot can leave its previous generation on screen for several publishes
    std::map<peach_node, Listing> replaced;
    size_t dead = 0;
  };
  Table& table_;
  std::map<std::pair<uint64_t, uint32_t>, Owner> owners_;
  std::map<uint64_t, std::map<std::string, uint32_t, std::less<>>> namedSurfaces_;
  std::vector<Entry> entries_;
  std::vector<ColdEntry> coldEntries_;
  std::vector<OptionalEntry> optionalEntries_;
  PacketBuffer bytes_;
  std::vector<int32_t> removed_;
  std::vector<uint32_t> changed_;
  std::vector<uint32_t> changedControls_;
  std::vector<uint32_t> changedExclusions_;
  std::vector<uint32_t> changedMeta_;
  std::vector<peach_node> mediaNodes_;
  bool changedHasSplits_ = false;
  struct Visit {
    peach_node handle;
    int slot;
    bool transparent = false;
  };
  std::vector<Visit> pending_;
  std::vector<peach_node> orphans_, stacking_;
  // nodes whose leaf pictures name shared images
  std::vector<peach_node> sharedPictures_;
  uint32_t ids_ = 0;
  uint32_t lastNamedSurface_ = 0;
  uint64_t serial_ = 0;
  bool publishing_ = false;
};

}  // namespace peach_core_scene

#endif

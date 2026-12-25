#include "../text/word_fade_ink.h"
#include "scene_publish.h"
#include "scene_import.h"
#include "one_surface.h"
#include "paint_props_record.h"
#include "paint_style_record.h"
#include "image_record.h"
#include "style/gradient_style.h"
#include "style/style_entries.h"
#include "../paint/paint_facts.h"
#include "../paint/walk_order.h"
#include <charconv>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <set>

namespace peach_core_scene {
namespace {

ScenePublisher::NativeGuestEncode nativeGuestEncode = nullptr;

inline constexpr uint32_t defaultPaintKindForNodeKind(peach_node_kind kind) {
  switch (kind) {
    case PEACH_NODE_TEXT: return peach_paint::paintField("text");
    case PEACH_NODE_IMAGE: return peach_paint::paintField("image");
    case PEACH_NODE_SCROLL: return peach_paint::paintField("scrollview");
    case PEACH_NODE_VECTOR: return peach_paint::paintField("svg-root");
    default: return peach_paint::paintField("view");
  }
}

std::span<const peach_node> sceneChildren(Table& table, int slot, const NodeRecord& node,
                                         std::vector<peach_node>& scratch, bool& hasGenerated) {
  hasGenerated = false;
  if (!table.hasGeneratedRecords()) return node.children;
  for (int child = table.integers(slot)[peach_scene::kFirstChild]; child >= 0;
       child = table.integers(child)[peach_scene::kNextSibling]) {
    if (table.slot(child).record->flags & kGeneratedRecord) {
      hasGenerated = true;
      break;
    }
  }
  if (!hasGenerated) return node.children;
  scratch.clear();
  if (!(node.flags & kAuthoredChildren)) {
    for (int child = table.integers(slot)[peach_scene::kFirstChild]; child >= 0;
         child = table.integers(child)[peach_scene::kNextSibling])
      scratch.push_back(table.handle(child));
    return scratch;
  }
  for (int child = table.integers(slot)[peach_scene::kFirstChild]; child >= 0;
       child = table.integers(child)[peach_scene::kNextSibling]) {
    const auto flags = table.slot(child).record->flags;
    if (!(flags & kGeneratedRecord)) break;
    if (!(flags & kGeneratedAfter)) scratch.push_back(table.handle(child));
  }
  scratch.insert(scratch.end(), node.children.begin(), node.children.end());
  for (int child = table.integers(slot)[peach_scene::kFirstChild]; child >= 0;
       child = table.integers(child)[peach_scene::kNextSibling]) {
    if (table.slot(child).record->flags & kGeneratedAfter) scratch.push_back(table.handle(child));
  }
  return scratch;
}

inline uint64_t hashStep(uint64_t value, const uint8_t* bytes, size_t length) {
  const auto mix = [&](uint64_t word) {
    value = (value ^ word) * 0xff51afd7ed558ccdull;
    value ^= value >> 32;
  };
  for (; length >= 8; bytes += 8, length -= 8) {
    uint64_t word;
    std::memcpy(&word, bytes, 8);
    mix(word);
  }
  if (length) {
    uint64_t tail = 0;
    std::memcpy(&tail, bytes, length);
    mix(tail);
  }
  return value;
}

uint64_t hash(const void* input, size_t length) {
  return hashStep(0x9e3779b97f4a7c15ull ^ length, static_cast<const uint8_t*>(input), length);
}

inline uint64_t hashPresent(const void* input, size_t length) {
  return hash(input, length) | 1ull;
}

struct Records {
  ScenePublisher::PacketBuffer& bytes;
  const ScenePublisher::PacketTarget* target;
  size_t capacity = UINT32_MAX;
  size_t length = sizeof(peach_scene_batch);
  uint32_t count = 0;
  bool valid = true;

  void append(const void* data, size_t size) {
    if (!size) return;
    if (target) {
      target->store(length, data, size);
    } else {
      std::memcpy(bytes.extend(size), data, size);
    }
    length += size;
  }

  [[gnu::noinline]] void addTarget(const peach_scene_record& head, const void* input,
                                   size_t length, size_t pad) {
    constexpr std::array<uint8_t, 7> padding{};
    append(&head, sizeof head);
    append(input, length);
    append(padding.data(), pad);
  }

  [[gnu::noinline]] void addTargetPair(const peach_scene_record& head, const void* input,
                                       size_t length, const void* tail, size_t tailLength,
                                       size_t pad) {
    constexpr std::array<uint8_t, 7> padding{};
    append(&head, sizeof head);
    append(input, length);
    append(tail, tailLength);
    append(padding.data(), pad);
  }

  template <typename T>
  inline void addFixed(uint32_t op, peach_node node, const T& value) {
    static_assert(sizeof(T) % 8 == 0);
    constexpr size_t size = sizeof(peach_scene_record) + sizeof(T);
    if (__builtin_expect(!valid || this->length > capacity || size > capacity - this->length ||
                             count == std::numeric_limits<uint32_t>::max(), 0)) {
      valid = false;
      return;
    }
    const peach_scene_record head{static_cast<uint16_t>(op), 0, static_cast<uint32_t>(size), node};
    if (__builtin_expect(target != nullptr, 0)) {
      addTarget(head, &value, sizeof value, 0);
    } else {
      uint8_t* dst = bytes.extend(size);
      std::memcpy(dst, &head, sizeof head);
      std::memcpy(dst + sizeof head, &value, sizeof value);
      this->length += size;
    }
    ++count;
  }

  void addHot(uint32_t op, peach_node node, const void* input, size_t length) {
    constexpr size_t limit = std::numeric_limits<uint32_t>::max();
    if (__builtin_expect(!valid || length > limit - sizeof(peach_scene_record) - 7, 0)) {
      valid = false;
      return;
    }
    const size_t padded = (length + 7) & ~size_t(7);
    const size_t size = sizeof(peach_scene_record) + padded;
    if (__builtin_expect(this->length > capacity || size > capacity - this->length || count == limit, 0)) {
      valid = false;
      return;
    }
    const peach_scene_record head{static_cast<uint16_t>(op), 0, static_cast<uint32_t>(size), node};
    const size_t pad = padded - length;
    if (__builtin_expect(target != nullptr, 0)) {
      addTarget(head, input, length, pad);
    } else {
      uint8_t* dst = bytes.extend(size);
      std::memcpy(dst, &head, sizeof head);
      if (length) std::memcpy(dst + sizeof head, input, length);
      if (pad) std::memset(dst + sizeof head + length, 0, pad);
      this->length += size;
    }
    ++count;
  }

  void add(uint32_t op, peach_node node, const void* input, size_t length) {
    addHot(op, node, input, length);
  }

  void addHotPair(uint32_t op, peach_node node, const void* input,
                  size_t length, const void* tail, size_t tailLength) {
    constexpr size_t limit = std::numeric_limits<uint32_t>::max();
    if (__builtin_expect(!valid || length > limit - sizeof(peach_scene_record) - 7 ||
                             tailLength > limit - sizeof(peach_scene_record) - 7 - length, 0)) {
      valid = false;
      return;
    }
    const size_t payload = length + tailLength;
    const size_t padded = (payload + 7) & ~size_t(7);
    const size_t size = sizeof(peach_scene_record) + padded;
    if (__builtin_expect(this->length > capacity || size > capacity - this->length || count == limit, 0)) {
      valid = false;
      return;
    }
    const peach_scene_record head{static_cast<uint16_t>(op), 0, static_cast<uint32_t>(size), node};
    const size_t pad = padded - payload;
    if (__builtin_expect(target != nullptr, 0)) {
      addTargetPair(head, input, length, tail, tailLength, pad);
    } else {
      uint8_t* dst = bytes.extend(size);
      std::memcpy(dst, &head, sizeof head);
      dst += sizeof head;
      if (length) {
        std::memcpy(dst, input, length);
        dst += length;
      }
      if (tailLength) {
        std::memcpy(dst, tail, tailLength);
        dst += tailLength;
      }
      if (pad) std::memset(dst, 0, pad);
      this->length += size;
    }
    ++count;
  }

  void add(uint32_t op, peach_node node, const void* input, size_t length,
           const void* tail, size_t tailLength) {
    addHotPair(op, node, input, length, tail, tailLength);
  }

  void writeHeader(const peach_scene_batch& header) {
    if (target) target->store(0, &header, sizeof header);
    else std::memcpy(bytes.data(), &header, sizeof header);
  }
};

}  // namespace

void ScenePublisher::PacketTarget::store(size_t offset, const void* data, size_t size) const {
#ifdef PEACH_GUEST
  std::memcpy(bytes + offset, data, size);
#else
  write(offset, data, size);
#endif
}

ScenePublisher& Table::publisher() {
  if (!publisher_) publisher_ = std::make_unique<ScenePublisher>(*this);
  return *publisher_;
}

void ScenePublisher::setNativeGuestCodec(NativeGuestEncode encode) {
  nativeGuestEncode = encode;
}

ScenePublisher::Result ScenePublisher::publish(const peach_scene_batch& request,
                                               const Source& source,
                                               bool includeGuests,
                                               const PacketTarget* target) {
  if (publishing_) return {PEACH_E_STATE, nullptr, 0, false, {}, {}, "publisher busy"};
  struct PublishScope {
    bool& active;
    ~PublishScope() { active = false; }
  } scope{publishing_};
  publishing_ = true;
  if (request.version != 1 || request.bytes != sizeof request || request.sequence ||
      request.operations || !request.owner.publisher || !request.owner.surface ||
      !request.owner.generation ||
      (request.flags != 0 && request.flags != PEACH_SCENE_FULL && request.flags != PEACH_SCENE_RETIRE) ||
      !source.style || !source.textRevision || !source.text || !source.leaf ||
      !source.hit || !source.scrollPosition)
    return {PEACH_E_SCHEMA, nullptr, 0, false, {}, {}, "invalid publish request"};
  const auto key = std::make_pair(request.owner.publisher, request.owner.surface);
  const auto found = owners_.find(key);
  const Owner empty;
  const Owner& previous = found == owners_.end() ? empty : found->second;
  if (request.owner.generation < previous.generation ||
      (request.owner.generation == previous.generation && previous.retired))
    return {PEACH_E_STALE_HANDLE, nullptr, 0, false, {}, {}, "stale owner generation"};
  if (target && target->capacity < sizeof(peach_scene_batch))
    return {PEACH_E_NO_MEMORY, nullptr, 0, false, {}, {}, "scene packet ring full"};
  const bool fresh = request.owner.generation != previous.generation;
  const bool retire = request.flags == PEACH_SCENE_RETIRE;
  if ((retire && request.root) || (!fresh && previous.sequence == std::numeric_limits<uint64_t>::max()))
    return {PEACH_E_STATE, nullptr, 0, false, {}, {}, "invalid retire or sequence overflow"};
  const bool full = fresh || previous.full || request.flags == PEACH_SCENE_FULL;
  const auto sequence = fresh ? 1 : previous.sequence + 1;
  Owner& owner = owners_[key];
  // a refused publish leaves entries half written, so the next one sends the whole tree
  const auto fail = [&](peach_status status, const char* reason = nullptr) {
    owner.full = true;
    return Result{status, nullptr, 0, false, {}, {}, reason};
  };
  if (full || retire) {
    owner.id = ++ids_;
    owner.lists.clear();
    owner.replaced.clear();
    if (full && !retire && owner.lists.capacity() < table_.capacity())
      owner.lists.reserve(table_.capacity());
    owner.dead = 0;
    if (source.remoteScroll && source.remoteScroll->presented)
      source.remoteScroll->presented->clear();
  }
  if (entries_.size() < table_.capacity()) entries_.resize(table_.capacity());
  // a picture whose shared images were sized for a lower density than the
  // receiver now shows, or that named a coarser variant before the one it shows
  // was made, sends its leaf again; marking it puts this walk through it
  const double density = source.remoteScroll ? source.remoteScroll->pixelsPerPoint : 0;
  const auto pictureStale = [&](const ColdEntry* cold) {
    return cold && cold->pictureDensity &&
        (density > cold->pictureDensity ||
         (cold->pictureVariants && cold->pictureVariants != source.remotePictureVariantsMade()));
  };
  if (!sharedPictures_.empty()) {
    std::erase_if(sharedPictures_, [&](peach_node handle) {
      const auto slot = table_.resolve(handle);
      if (slot < 0 || size_t(slot) >= entries_.size()) return true;
      const Entry& entry = entries_[slot];
      const ColdEntry* cold =
          entry.hasCold && size_t(slot) < coldEntries_.size() ? &coldEntries_[slot] : nullptr;
      if (entry.handle != handle || entry.owner != owner.id || !cold || !cold->pictureDensity)
        return true;
      if (pictureStale(cold)) table_.markWire(handle, ++table_.clocks[2], false, false);
      return false;
    });
  }
  const auto coldAt = [&](int s) -> ColdEntry& {
    if (coldEntries_.size() < table_.capacity()) coldEntries_.resize(table_.capacity());
    entries_[s].hasCold = true;
    return coldEntries_[s];
  };
  const auto coldConst = [&](int s) -> const ColdEntry* {
    return entries_[s].hasCold ? &coldEntries_[s] : nullptr;
  };
  const uint64_t serial = ++serial_;
  // a frame mark carries the layout clock, so taking the next epoch here puts
  // every later mark past this publish
  const double wire = table_.clocks[2], frameClock = table_.clocks[7]++;
  pending_.clear();
  orphans_.clear();
  removed_.clear();
  changed_.clear();
  changedControls_.clear();
  changedExclusions_.clear();
  changedMeta_.clear();
  mediaNodes_.clear();
  changedHasSplits_ = false;
  const auto dropChildren = [&](const Listing& listing) {
    orphans_.insert(orphans_.end(), owner.lists.begin() + listing.first,
                    owner.lists.begin() + listing.first + listing.count);
    owner.dead += listing.count;
  };
  if (!full && !retire && owner.root && owner.root != request.root) orphans_.push_back(owner.root);
  if (request.root) {
    const auto rootSlot = table_.resolve(request.root);
    if (rootSlot < 0) return fail(PEACH_E_STALE_HANDLE, "stale node in scene walk");
    pending_.emplace_back(request.root, rootSlot);
  }
  const size_t capacity = target ? std::min<size_t>(source.packetByteLimit, target->capacity)
                                 : source.packetByteLimit;
  if (!target) {
    if (bytes_.capacity() > (8u << 20)) bytes_.release();
    bytes_.clear();
    if (full && !retire) {
      const size_t est = std::min<size_t>(capacity, std::min<size_t>(table_.capacity() * 256, 8u << 20));
      if (est > bytes_.capacity()) bytes_.reserve(est);
    }
    bytes_.extend(sizeof(peach_scene_batch));
  }
  Records records{bytes_, target, capacity};
  // the layout animation configs this batch's transitions named, written once on its root
  std::vector<uint32_t> sentConfigs;
  std::vector<peach_node> sceneChildrenScratch, exitsScratch;
  std::vector<uint8_t> nativeGuestScratch;
  std::vector<double> scrollScratch;
  const bool hasOverflowClipStyle = peach_scene::hasAnyOverflowClipStyle();
  const bool hasBackgroundImages = peach_style_store::hasAnyBackgroundImages();
  const bool hasCssPaintParents =
      !peach_paint::cssPaintParents.empty() || !peach_paint::zeroStackingItems.empty();
  const bool hasWordFadeInk = !peach_text::wordFadeInk.empty();
  const bool hasOptionalCallbacks =
      hasBackgroundImages || hasCssPaintParents || hasWordFadeInk ||
      source.oneTransform || source.glassProgram || source.centeredPlacement ||
      source.scrollPaint || source.backdropGroup || source.listRow ||
      source.caret || source.editMenu || source.glassContent || source.flexTransform ||
      source.glassGlow || source.foregroundMix || source.graphPresentation ||
      source.layoutTransition || source.mediaIntents || source.layerShader || source.presentedStyle;
  if ((hasOptionalCallbacks || !optionalEntries_.empty()) &&
      optionalEntries_.size() < table_.capacity())
    optionalEntries_.resize(table_.capacity());
  const bool checkOptional = hasOptionalCallbacks || !optionalEntries_.empty();
  const bool hasAnyGenerated = table_.hasGeneratedRecords();
  const bool remotePresentedScroll = source.remoteScroll && source.remoteScroll->presented;
  const bool isRemote = source.remoteScroll != nullptr;
  const bool hasLayoutNodes = peach_layout::hasAnyNode();
  const bool hasCanvasProps = peach_paint::hasAnyCanvasProps();
  const bool hasAnyPaintState = anyPaintStateWrittenRef();
  const bool hasAnySharedLayout = anySharedLayoutSlotWrittenRef();
  peach_paint_record::Bytes paintPropsScratch;
  peach_paint_record::Bytes paintStyleScratch;
#if defined(__EMSCRIPTEN__) || defined(PEACH_STANDALONE_CORE) || defined(PEACH_GUEST)
  const bool hasAnyLeaf = peach_leaf_record::hasAny();
#endif
  if (!pending_.empty()) peach_paint::ensurePaintCapacity(table_.capacity());
  Entry* const entriesBase = entries_.data();
  const Slot* const slotsBase = table_.slotsData();
  const double* const doublesBase = table_.capacity() ? table_.doubles(0) : nullptr;
  const int32_t* const intsBase = table_.capacity() ? table_.integers(0) : nullptr;
  const peach_paint::PaintNodeFacts* const factsBase =
      peach_paint::paintNodeFacts.empty() ? nullptr : peach_paint::paintNodeFacts.data();
  while (!pending_.empty()) {
    const auto [handle, slot, transparent] = pending_.back();
    pending_.pop_back();
    const auto& slotMeta = slotsBase[slot];
    const auto* node = slotMeta.record.get();
    Entry& entry = entriesBase[slot];
    auto& listing = entry.listing;
    const bool held = entry.handle == handle && entry.owner == owner.id;
    if (node->origin && !source.publishImported)
      return fail(PEACH_E_STATE, "imported node in authored scene");
    if (held && entry.reached == serial) return fail(PEACH_E_STATE, "duplicate node in scene tree");
    const bool create = full || !held;
    const bool hasGuestClient = node->clients != 0 && !(node->flags & kFragmentRecord);
    const bool emitGuestView = includeGuests && !isRemote;
    const uint64_t prevGuestView = held && emitGuestView && entry.hasCold ? coldEntries_[slot].guestView : 0;
    bool updateGuest = emitGuestView && (hasGuestClient || prevGuestView != 0) &&
        (create || entry.guestPropsRevision != node->guestPropsRevision);
    std::span<const uint8_t> guest;
    if (updateGuest) {
      if (nativeGuestEncode && nativeGuestEncode(slot, *node, nativeGuestScratch))
        guest = nativeGuestScratch;
      else
        updateGuest = false;
    }
    const bool remoteGuestPropsChanged = includeGuests && isRemote && hasGuestClient &&
        (create || entry.guestPropsRevision != node->guestPropsRevision);
    const double nodeStyleEpoch = node->values[kStyleEpoch];
    const bool guestChanged = includeGuests && hasGuestClient &&
        (updateGuest || remoteGuestPropsChanged || entry.notifiedStyle != nodeStyleEpoch);
    if (guestChanged) {
      const auto changedTag = uint32_t(node->tag);
      changed_.push_back(changedTag);
      const uint8_t sf = node->surfaceChangeFlags;
      if (sf) {
        if (sf & NodeRecord::kSurfaceChangeControl) changedControls_.push_back(changedTag);
        if (sf & NodeRecord::kSurfaceChangeSplit) changedHasSplits_ = true;
        if (sf & NodeRecord::kSurfaceChangeExclusion) changedExclusions_.push_back(changedTag);
      }
    }
    const auto* lanes = doublesBase + size_t(slot) * peach_scene::kF64Stride;
    const std::array<double, 4> frame{lanes[peach_scene::kX], lanes[peach_scene::kY],
        lanes[peach_scene::kWidth], lanes[peach_scene::kHeight]};
    if (node->tag < 0 || !std::isfinite(frame[0]) || !std::isfinite(frame[1]) ||
        !std::isfinite(frame[2]) || frame[2] < 0 || !std::isfinite(frame[3]) || frame[3] < 0)
      return fail(PEACH_E_SCHEMA, "invalid node tag or frame");
    if (!held) {
      if (entry.owner == owner.id && entry.handle) owner.replaced.emplace(entry.handle, listing);
      if (entry.owner != 0) {
        if (entry.hasCold) {
          coldEntries_[slot] = ColdEntry{};
          entry.hasCold = false;
        }
        listing.count = 0;
        entry.style = 0;
        entry.text = 0;
        entry.leaf = 0;
        entry.notifiedStyle = 0;
        entry.guestPropsRevision = 0;
        if (!optionalEntries_.empty()) optionalEntries_[slot] = OptionalEntry{};
      }
      entry.handle = handle;
      entry.owner = owner.id;
    }
    entry.seen = entry.reached = serial;
    if (create && static_cast<size_t>(slot) < peach_paint::cssStackingMembers.size()) {
      for (const int32_t member : peach_paint::cssStackingMembers[slot]) {
        if (member < 0 || peach_paint::nativePlacementParent(member) != slot) continue;
        if (static_cast<size_t>(member) < optionalEntries_.size())
          optionalEntries_[member].cssPaintParent = 0;
        const peach_node memberHandle = table_.handle(member);
        if (!memberHandle) continue;
        table_.markWire(memberHandle, ++table_.clocks[2], false, false);
        if (static_cast<size_t>(member) < entries_.size()) {
          const auto& memberEntry = entries_[member];
          if (memberEntry.handle == memberHandle && memberEntry.owner == owner.id &&
              memberEntry.seen == serial && memberEntry.reached != serial)
            pending_.emplace_back(memberHandle, member, false);
        }
      }
    }
    const auto kind = slotMeta.kind;
    const auto& paintFacts = factsBase[slot];
    auto projection = peach_paint::cssPaintProjection(slot);
    const bool awaitingPlacement = projection.containing == slot && projection.host >= 0 &&
        !table_.within(table_.handle(projection.host), request.root);
    if (awaitingPlacement) {
      // UIKit may attach the placement view in a later commit than its Fabric child.
      projection = {};
      table_.markWire(handle, ++table_.clocks[2], false, false);
    }
    uint32_t hostFlags =
        (paintFacts.coreAnimationLayer ? kNodeHostCoreAnimationLayer : 0u) |
        (node->flags & kRotationUsesArrivingFrame ? kNodeHostRotationUsesArrivingFrame : 0u) |
        (node->flags & kReactAuthoredRecord ? kNodeHostReactAuthored : 0u) |
        (awaitingPlacement || (node->flags & kFabricDrawnByParent) ? kNodeHostFabricDrawnByParent : 0u) |
        ((node->values[kHidden] || node->values[kClippedSubview]) ? kNodeHostIntrinsicHidden : 0u);
    double fabricTextEpsilon = 0;
    if (node->scalarBits) {
      hostFlags |=
          (node->read(kRenderer) != 0 ? kNodeHostPaper : 0u) |
          (node->read(kAndroidLinearText) != 0 ? kNodeHostAndroidLinearText : 0u) |
          (node->read(kSvgColorUsesPaintOpacity) != 0 ? kNodeHostSvgColorUsesPaintOpacity : 0u);
      fabricTextEpsilon = node->read(kFabricTextEpsilon);
    }
    if (create || entry.kind != kind || listing.tag != node->tag ||
        entry.hostFlags != hostFlags || entry.fabricTextEpsilon != fabricTextEpsilon) {
      const peach_scene_node_record value{
          static_cast<uint32_t>(kind), node->tag, hostFlags, 0, fabricTextEpsilon};
      records.addFixed(PEACH_SCENE_NODE, handle, value);
      entry.kind = kind;
      listing.tag = node->tag;
      entry.hostFlags = hostFlags;
      entry.fabricTextEpsilon = fabricTextEpsilon;
    }
    bool hasGenerated = false;
    std::span<const peach_node> children = hasAnyGenerated
        ? sceneChildren(table_, slot, *node, sceneChildrenScratch, hasGenerated)
        : std::span<const peach_node>(node->children);
    if (source.withExits) children = source.withExits(handle, children, exitsScratch);
    if (create || entry.children != node->childrenRevision || listing.count != children.size() ||
        (hasGenerated &&
         !std::equal(children.begin(), children.end(), owner.lists.begin() + listing.first))) {
      if (listing.count) dropChildren(listing);
      listing.first = static_cast<uint32_t>(owner.lists.size());
      listing.count = static_cast<uint32_t>(children.size());
      if (children.size() == 1)
        owner.lists.push_back(children[0]);
      else if (!children.empty())
        owner.lists.insert(owner.lists.end(), children.begin(), children.end());
      // a fresh full import creates every node empty; re-sync full packets clear surviving children.
      if (!fresh || !children.empty())
        records.addHot(PEACH_SCENE_CHILDREN, handle, children.data(),
                       children.size() * sizeof(peach_node));
      entry.children = node->childrenRevision;
    }
    if (create || entry.frame != frame) {
      const peach_rect value{frame[0], frame[1], frame[2], frame[3]};
      records.addFixed(PEACH_SCENE_FRAME, handle, value);
      entry.frame = frame;
    }
    const auto* integers = intsBase + size_t(slot) * peach_scene::kI32Stride;
    peach_scene_scroll_position_record scrollPosition;
    const bool hasScroll = (node->scrollController || node->origin || remotePresentedScroll) &&
        (scrollPosition = {}, source.scrollPosition(source.user, slot, scrollPosition));
    // a viewer with slots for the stream moves the view through its own and hears
    // this side's offsets as scrollTo, so offsets alone resend nothing
    if (hasScroll && isRemote && source.remoteScroll->slots)
      scrollPosition.slotBase = source.remoteScroll->slots->take(node->tag);
    const bool mirroredScroll = hasScroll && (remotePresentedScroll || scrollPosition.slotBase > 0);
    const auto send = [&](uint64_t& sent, uint64_t value) {
      const bool changed = create || sent != value;
      sent = value;
      return changed;
    };
    // a record most nodes lack or leave at defaults is sent only when non-default or changed
    const auto sendOptional = [&](uint64_t& sent, uint64_t value, bool present) {
      const bool changed = create ? present : sent != value;
      sent = value;
      return changed;
    };
    if (hasScroll && isRemote) {
      if (auto* presented = source.remoteScroll->presented) {
        if (create)
          presented->try_emplace(handle, std::array{scrollPosition.x, scrollPosition.y});
      } else if (send(coldAt(slot).modelScroll,
                      hash(&scrollPosition, offsetof(peach_scene_scroll_position_record, displacementY)))) {
        auto& offsets = source.remoteScroll->offsets;
        offsets.insert(offsets.end(), {double(node->tag), scrollPosition.x, scrollPosition.y});
      }
    }
    const int32_t laneFlags = integers[peach_scene::kFlags] & ~kRealmFlags;
    const double ownOpacity = source.ownOpacity ? source.ownOpacity(slot) : NAN;
    const double laneOpacity = std::isfinite(ownOpacity) ? ownOpacity : lanes[peach_scene::kOpacity];
    const double laneShadowOpacity = lanes[peach_scene::kShadowOpacity];
    const double laneZIndex = lanes[peach_scene::kZIndex];
    // a slot-bound view's offset moves through its slots, so its lanes keep
    // the offset it was bound at
    const double laneScrollX = (hasScroll && scrollPosition.slotBase > 0) ? scrollPosition.x : lanes[peach_scene::kScrollX];
    const double laneScrollY = (hasScroll && scrollPosition.slotBase > 0) ? scrollPosition.y : lanes[peach_scene::kScrollY];
    const double laneZoomScale = lanes[peach_scene::kZoomScale];
    const double laneStickyHidden = lanes[peach_scene::kStickyHidden];
    const uint16_t laneTextRole = uint16_t(integers[peach_scene::kTextRole]);
    const uint8_t laneClipAxis = uint8_t(integers[peach_scene::kOverflowClipAxis]);
    const uint8_t laneClipMode = paintFacts.clipMode;
    std::optional<std::array<double, 4>> customClipInsets;
    if (hasOverflowClipStyle && (laneFlags & peach_scene::kOverflowClip) &&
        !(integers[peach_scene::kPaintBits] & peach_scene::kPaintClipBorderBox)) {
      customClipInsets = peach_scene::customOverflowClipInsets(slot, lanes + peach_scene::kBorderWidths);
    }
    const int32_t defaultLaneFlags = kind == PEACH_NODE_TEXT ? peach_scene::kTextNode
        : kind == PEACH_NODE_IMAGE ? peach_scene::kImageNode : 0;
    const bool hasCustomLanes = customClipInsets.has_value() ||
        laneOpacity != 1.0 || laneShadowOpacity != 1.0 || laneZIndex != 0.0 ||
        laneScrollX != 0.0 || laneScrollY != 0.0 || laneZoomScale != 0.0 ||
        laneStickyHidden != 0.0 || laneFlags != defaultLaneFlags ||
        laneTextRole != 0 || laneClipAxis != 0 || laneClipMode != 0;
    if (hasCustomLanes || (!create && entry.lanes != 0)) {
      peach_scene_lanes_record state;
      state.opacity = laneOpacity;
      state.shadowOpacity = laneShadowOpacity;
      state.zIndex = laneZIndex;
      state.scrollX = laneScrollX;
      state.scrollY = laneScrollY;
      state.zoomScale = laneZoomScale;
      state.flags = laneFlags;
      state.textRole = laneTextRole;
      state.clipAxis = laneClipAxis;
      state.clipMode = laneClipMode;
      state.stickyHidden = laneStickyHidden;
      size_t laneBytes = offsetof(peach_scene_lanes_record, clipInsets);
      if (customClipInsets) {
        std::copy(customClipInsets->begin(), customClipInsets->end(), state.clipInsets);
        laneBytes = sizeof state;
      }
      uint64_t laneHash = 0;
      if (hasCustomLanes) {
        if (mirroredScroll) {
          auto laneShape = state;
          laneShape.scrollX = laneShape.scrollY = 0;
          laneHash = hashPresent(&laneShape, laneBytes);
        } else {
          laneHash = hashPresent(&state, laneBytes);
        }
      }
      if (sendOptional(entry.lanes, laneHash, hasCustomLanes))
        records.addHot(PEACH_SCENE_LANES, handle, &state, laneBytes);
    } else {
      entry.lanes = 0;
    }
    const uint32_t styleId = peach_style_store::authoredStyleId(slot);
    bool styleSent = false;
    const auto shown = source.presentedStyle ? source.presentedStyle(slot)
                                             : std::vector<peach_style_entry>{};
    const uint64_t shownHash = shown.empty() ? 0
        : hashPresent(shown.data(), shown.size() * sizeof(peach_style_entry));
    const bool shownChanged = checkOptional &&
        std::exchange(optionalEntries_[slot].presentedStyle, shownHash) != shownHash;
    if (shownHash ? create || shownChanged
                  : create ? styleId != 0 : entry.style != styleId || shownChanged) {
      const auto style = shownHash ? std::span<const peach_style_entry>(shown)
                                   : source.style(source.user, styleId);
      if (!create || !style.empty()) {
        records.addHot(PEACH_SCENE_STYLE, handle, style.data(),
                       style.size() * sizeof(peach_style_entry));
        styleSent = true;
      }
      entry.style = styleId;
    }
    uint32_t textRevision;
    if (source.textLaneBytes && static_cast<size_t>(slot) < source.textLaneCount)
      std::memcpy(&textRevision, source.textLaneBytes + static_cast<size_t>(slot) * 16 + 12,
                  sizeof textRevision);
    else
      textRevision = source.textRevision(source.user, slot);
    if (create ? textRevision != 0 : entry.text != textRevision) {
      const auto text = source.text(source.user, slot);
      if (!create || !text.empty()) {
        const peach_scene_text_record header{static_cast<uint32_t>(text.size()), 0};
        records.addHotPair(PEACH_SCENE_TEXT, handle, &header, sizeof header, text.data(), text.size());
      }
      entry.text = textRevision;
    }
    if (hasAnyPaintState || (entry.hasCold && coldEntries_[slot].paintState)) {
      const bool hasPaintState = hasAnyPaintState && peach_node_paint_state::hasAny(*node);
      if (hasPaintState) {
        const auto paintState = peach_node_paint_state::read(*node);
        if (sendOptional(coldAt(slot).paintState, hashPresent(paintState.data(), sizeof paintState), true))
          records.addHot(PEACH_SCENE_PAINT_STATE, handle, paintState.data(), sizeof paintState);
      } else if (entry.hasCold && sendOptional(coldEntries_[slot].paintState, 0, false)) {
        const auto paintState = peach_node_paint_state::read(*node);
        records.addHot(PEACH_SCENE_PAINT_STATE, handle, paintState.data(), sizeof paintState);
      }
    }
    const auto boundScroll = (!isRemote && (node->origin || node->scrollController) && source.boundScroll)
        ? source.boundScroll(slot) : std::nullopt;
    const auto packedPaintProps = peach_paint_record::packSpan(
        paintPropsScratch, *node, slot, boundScroll, isRemote,
        defaultPaintKindForNodeKind(kind), hasLayoutNodes, hasCanvasProps);
    const auto paintProps = packedPaintProps.bytes;
    const bool hasCustomPaintProps = packedPaintProps.hash != 0;
    const uint64_t paintHash = [&]() -> uint64_t {
      if (!hasCustomPaintProps) return 0;
      if (!mirroredScroll || packedPaintProps.defaultValues) return packedPaintProps.hash;
      std::vector<uint8_t> shape(paintProps.begin(), paintProps.end());
      peach_paint_record::clearScrollOffset(shape);
      return peach_paint_record::hashPacked(shape, false);
    }();
    const bool paintPropsChanged = sendOptional(entry.paintProps, paintHash, hasCustomPaintProps);
    if (paintPropsChanged) {
      records.addHot(PEACH_SCENE_PAINT_PROPS, handle, paintProps.data(), paintProps.size());
    }
    const auto packedPaintStyle = peach_paint_style_record::packSpan(slot, isRemote, paintStyleScratch);
    const auto paintStyle = packedPaintStyle.bytes;
    const bool hasCustomPaintStyle = packedPaintStyle.hash != 0;
    const bool paintStyleSent = sendOptional(entry.paintStyle, packedPaintStyle.hash, hasCustomPaintStyle);
    if (paintStyleSent)
      records.addHot(PEACH_SCENE_PAINT_STYLE, handle, paintStyle.data(), paintStyle.size());
    if ((hasAnySharedLayout && !source.guestBitmapRaster) ||
        (entry.hasCold && coldEntries_[slot].sharedLayout)) {
      const double layoutSlot =
          !source.guestBitmapRaster ? node->values[kSharedLayoutSlot] : NAN;
      if (!std::isnan(layoutSlot) || (entry.hasCold && coldEntries_[slot].sharedLayout)) {
        peach_scene_shared_layout_record layout{};
        if (!std::isnan(layoutSlot)) {
          layout.slotPlusOne = uint32_t(layoutSlot) + 1;
          layout.textRevision = int32_t(node->read(kTextLayoutRevision));
        }
        const uint64_t layoutStamp = (uint64_t(layout.slotPlusOne) << 32) |
            uint32_t(layout.textRevision);
        auto& sentLayout = coldAt(slot).sharedLayout;
        if (sentLayout != layoutStamp) {
          records.add(PEACH_SCENE_SHARED_LAYOUT, handle, &layout, sizeof layout);
          sentLayout = layoutStamp;
        }
      }
    }
    if (updateGuest) {
      const uint64_t guestHash = guest.empty() ? 0 : hashPresent(guest.data(), guest.size());
      if (guestHash || entry.hasCold) {
        if (sendOptional(coldAt(slot).guestView, guestHash, !guest.empty())) {
          const peach_scene_guest_view_record empty{};
          if (guest.empty()) records.add(PEACH_SCENE_GUEST_VIEW, handle, &empty, sizeof empty);
          else records.add(PEACH_SCENE_GUEST_VIEW, handle, guest.data(), guest.size());
        }
      }
      entry.guestPropsRevision = node->guestPropsRevision;
    } else if (remoteGuestPropsChanged) {
      entry.guestPropsRevision = node->guestPropsRevision;
    }
    if (includeGuests) entry.notifiedStyle = nodeStyleEpoch;
    // a viewer that pans scroll views hit tests the scene to pick the one under a finger
    if ((!isRemote || source.remoteScroll->slots) &&
        (node->hit || (entry.hasCold && coldEntries_[slot].hit))) {
      const auto hit = source.hit(source.user, slot);
      if (sendOptional(coldAt(slot).hit, hit.empty() ? 0 : hashPresent(hit.data(), hit.size()), !hit.empty()))
        records.add(PEACH_SCENE_HIT, handle, hit.data(), hit.size());
    }
    if (hasScroll) {
      auto scrollShape = scrollPosition;
      if (mirroredScroll) scrollShape.x = scrollShape.y = 0;
      if (send(coldAt(slot).scrollPosition, hash(&scrollShape, sizeof scrollShape)))
        records.add(PEACH_SCENE_SCROLL_POSITION, handle, &scrollPosition, sizeof scrollPosition);
    }
    if (!isRemote) {
      if (const auto* hook = node->hookPlacement.get();
          hook || (!create && entry.hasCold && coldEntries_[slot].layoutPlacement)) {
        peach_scene_layout_placement_record placement{};
        if (hook) {
          std::copy(hook->values.begin(), hook->values.end(), placement.values);
          placement.mask = hook->mask;
        }
        if (sendOptional(coldAt(slot).layoutPlacement,
                         hook ? hashPresent(&placement, sizeof placement) : 0, hook != nullptr))
          records.add(PEACH_SCENE_LAYOUT_PLACEMENT, handle, &placement, hook ? sizeof placement : 0);
      }
    }
    if (const auto* controllerLayout = node->controllerLayout.get();
        controllerLayout || (!create && entry.hasCold && coldEntries_[slot].controllerLayout)) {
      const size_t layoutBytes = controllerLayout ? sizeof(*controllerLayout) : 0;
      if (sendOptional(coldAt(slot).controllerLayout,
                       layoutBytes ? hashPresent(controllerLayout, layoutBytes) : 0,
                       controllerLayout != nullptr))
        records.add(PEACH_SCENE_CONTROLLER_LAYOUT, handle, controllerLayout, layoutBytes);
    }
    // the local UI worker answers accessibility queries for the guest.
    if (emitGuestView && !source.publishImported) {
      std::span<const uint8_t> ax;
      if (node->controllerAppearance) ax = node->controllerAppearance->accessibility;
      if ((!ax.empty() || (!create && entry.hasCold && coldEntries_[slot].controllerAccessibility)) &&
          sendOptional(coldAt(slot).controllerAccessibility,
                       ax.empty() ? 0 : hashPresent(ax.data(), ax.size()), !ax.empty()))
        records.add(PEACH_SCENE_CONTROLLER_ACCESSIBILITY, handle, ax.data(), ax.size());
    }
    // the compositor has no UIKit adoption table. send both ends of the
    // stacking relation on the view that actually paints the children.
    auto stackingHost = node->stacking.host;
    std::span<const peach_node> order;
    if (node->stacking.hasOrder) order = node->stacking.order();
#ifndef PEACH_CORE_ABI
    if (source.publishImported && stackingHost) {
      const int view = peach::one::reactAdoptingView(table_.resolve(stackingHost));
      if (view >= 0) stackingHost = table_.handle(view);
    }
    if (source.publishImported && (integers[peach_scene::kFlags] & peach_scene::kHoistHost)) {
      const int parent = peach::one::reactAdoptedOwner(slot);
      if (parent >= 0) order = slotsBase[parent].record->stacking.order();
      else if (!order.empty() && peach::one::reactAdoptingView(slot) >= 0) order = {};
    }
#endif
    if (const bool hasStacking = stackingHost != PEACH_NODE_NONE || !order.empty();
        hasStacking || (!create && entry.hasCold && coldEntries_[slot].stacking)) {
      if (hasStacking) {
        stacking_.assign(1, stackingHost);
        for (auto member : order)
          if (member) stacking_.push_back(member);
        const bool present = stacking_.size() > 1 || stacking_[0] != PEACH_NODE_NONE;
        if (sendOptional(coldAt(slot).stacking,
                         present ? hashPresent(stacking_.data(), stacking_.size() * sizeof(peach_node)) : 0,
                         present))
          records.add(PEACH_SCENE_STACKING, handle, stacking_.data(), stacking_.size() * sizeof(peach_node));
      } else if (entry.hasCold && sendOptional(coldEntries_[slot].stacking, 0, false)) {
        const peach_node none = PEACH_NODE_NONE;
        records.add(PEACH_SCENE_STACKING, handle, &none, sizeof none);
      }
    }
    if (std::span<const double> scroll = node->scrollConfig;
        !scroll.empty() || (!create && entry.hasCold && coldEntries_[slot].scroll)) {
      if (node->scrollController)
        scroll = node->scrollController->publishedConfig(scroll, scrollScratch);
      if (sendOptional(coldAt(slot).scroll,
                       scroll.empty() ? 0 : hashPresent(scroll.data(), scroll.size() * sizeof(double)),
                       !scroll.empty()) &&
          !scroll.empty())
        records.add(PEACH_SCENE_SCROLL, handle, scroll.data(), scroll.size() * sizeof(double));
    }
    if (__builtin_expect(checkOptional, 0)) {
      OptionalEntry& opt = optionalEntries_[slot];
      if (hasBackgroundImages || opt.backgroundImages) {
        const auto backgroundRevision = peach_style_store::backgroundImagesRevision(slot);
        if (backgroundRevision || opt.backgroundImages) {
          const auto backgroundImages = peach_style_store::backgroundImagesBytes(slot);
          const bool backgroundChanged = send(opt.backgroundImages, backgroundRevision);
          if ((backgroundChanged && backgroundRevision) ||
              (!backgroundImages.empty() && (styleSent || paintStyleSent))) {
            records.add(PEACH_SCENE_BACKGROUND_IMAGES, handle, backgroundImages.data(), backgroundImages.size());
          }
        }
      }
      // an imported style record resets the receiver's transform, so One's follows it
      if (source.oneTransform) {
        const auto oneTransform = source.oneTransform(source.user, slot);
        const bool oneTransformChanged = sendOptional(opt.oneTransform,
            oneTransform.empty() ? 0 : hashPresent(oneTransform.data(), oneTransform.size() * sizeof(peach_style_entry)), !oneTransform.empty());
        if (!oneTransform.empty() && (oneTransformChanged || styleSent))
          records.add(PEACH_SCENE_ONE_TRANSFORM, handle, oneTransform.data(),
                      oneTransform.size() * sizeof(peach_style_entry));
      } else if (opt.oneTransform) {
        opt.oneTransform = 0;
      }
      if (source.glassProgram) {
        const auto glassProgram = source.glassProgram(source.user, slot);
        if (sendOptional(opt.glassProgram,
                         glassProgram.empty() ? 0 : hashPresent(glassProgram.data(), glassProgram.size() * sizeof(double)),
                         !glassProgram.empty()))
          records.add(PEACH_SCENE_GLASS_PROGRAM, handle, glassProgram.data(),
                      glassProgram.size() * sizeof(double));
      } else if (opt.glassProgram) {
        opt.glassProgram = 0;
        records.add(PEACH_SCENE_GLASS_PROGRAM, handle, nullptr, 0);
      }
      if (source.layerShader) {
        const auto layerShader = source.layerShader(slot);
        if (sendOptional(opt.layerShader,
                         layerShader.empty() ? 0 : hashPresent(layerShader.data(), layerShader.size()),
                         !layerShader.empty()))
          records.add(PEACH_SCENE_LAYER_SHADER, handle, layerShader.data(), layerShader.size());
      } else if (opt.layerShader) {
        opt.layerShader = 0;
        records.add(PEACH_SCENE_LAYER_SHADER, handle, nullptr, 0);
      }
      if (source.centeredPlacement) {
        const auto* centered = source.centeredPlacement(slot);
        if (sendOptional(opt.centered, centered ? hashPresent(centered, sizeof *centered) : 0, centered))
          records.add(PEACH_SCENE_CENTERED, handle, centered, centered ? sizeof *centered : 0);
      } else if (opt.centered) {
        opt.centered = 0;
        records.add(PEACH_SCENE_CENTERED, handle, nullptr, 0);
      }
      if (source.scrollPaint) {
        const auto scrollPaint = source.scrollPaint(source.user, slot);
        const bool hasScrollPaint = scrollPaint.alpha > 0 || scrollPaint.fadingEdges;
        if (sendOptional(opt.scrollPaint, hasScrollPaint ? hashPresent(&scrollPaint, sizeof scrollPaint) : 0,
                         hasScrollPaint))
          records.add(PEACH_SCENE_SCROLL_PAINT, handle, &scrollPaint, sizeof scrollPaint);
      } else if (opt.scrollPaint) {
        opt.scrollPaint = 0;
        const peach_scene_scroll_paint_record empty{};
        records.add(PEACH_SCENE_SCROLL_PAINT, handle, &empty, sizeof empty);
      }
      if (source.backdropGroup) {
        const auto backdropGroup = source.backdropGroup(source.user, slot);
        if (sendOptional(opt.backdropGroup,
                         backdropGroup.empty() ? 0 : hashPresent(backdropGroup.data(), backdropGroup.size() * sizeof(double)),
                         !backdropGroup.empty()))
          records.add(PEACH_SCENE_BACKDROP_GROUP, handle, backdropGroup.data(),
                      backdropGroup.size() * sizeof(double));
      } else if (opt.backdropGroup) {
        opt.backdropGroup = 0;
        records.add(PEACH_SCENE_BACKDROP_GROUP, handle, nullptr, 0);
      }
      if (source.listRow) {
        const auto row = source.listRow(slot);
        const bool moving = row.offset != 0 || row.opacity != 1 || row.clipping;
        if (sendOptional(opt.listRow, moving ? hashPresent(&row, sizeof row) : 0, moving))
          records.add(PEACH_SCENE_LIST_ROW_PRESENTATION, handle, &row, moving ? sizeof row : 0);
      } else if (opt.listRow) {
        opt.listRow = 0;
        records.add(PEACH_SCENE_LIST_ROW_PRESENTATION, handle, nullptr, 0);
      }
      if (hasWordFadeInk) {
        const auto ink = peach_text::fadeInk(slot);
        if (sendOptional(opt.textFade, ink.empty() ? 0 : hashPresent(ink.data(), ink.size_bytes()), !ink.empty()))
          records.add(PEACH_SCENE_TEXT_FADE, handle, ink.data(), ink.size_bytes());
      } else if (opt.textFade) {
        opt.textFade = 0;
        records.add(PEACH_SCENE_TEXT_FADE, handle, nullptr, 0);
      }
      if (source.caret) {
        const auto caret = source.caret(source.user, slot);
        if (sendOptional(opt.caret, caret.empty() ? 0 : hashPresent(caret.data(), caret.size() * sizeof(double)), !caret.empty()))
          records.add(PEACH_SCENE_CARET, handle, caret.data(), caret.size() * sizeof(double));
      } else if (opt.caret) {
        opt.caret = 0;
        records.add(PEACH_SCENE_CARET, handle, nullptr, 0);
      }
      if (source.editMenu) {
        const auto menu = source.editMenu(source.user, slot);
        if (sendOptional(opt.editMenu, menu.empty() ? 0 : hashPresent(menu.data(), menu.size() * sizeof(double)), !menu.empty()))
          records.add(PEACH_SCENE_EDIT_MENU, handle, menu.data(), menu.size() * sizeof(double));
      } else if (opt.editMenu) {
        opt.editMenu = 0;
        records.add(PEACH_SCENE_EDIT_MENU, handle, nullptr, 0);
      }
      if (source.glassContent) {
        const auto glassContent = source.glassContent(source.user, slot);
        if (sendOptional(opt.glassContent,
                         glassContent.empty() ? 0 : hashPresent(glassContent.data(), glassContent.size()),
                         !glassContent.empty()))
          records.add(PEACH_SCENE_GLASS_CONTENT, handle, glassContent.data(), glassContent.size());
      } else if (opt.glassContent) {
        opt.glassContent = 0;
        records.add(PEACH_SCENE_GLASS_CONTENT, handle, nullptr, 0);
      }
      if (source.flexTransform) {
        const auto flex = source.flexTransform(source.user, slot);
        peach_scene_flex_transform_record flexRec{};
        if (flex) std::copy(flex->begin(), flex->end(), flexRec.pose);
        if (sendOptional(opt.flexTransform, flex ? hash(&flexRec, sizeof flexRec) : 0, flex.has_value()))
          records.add(PEACH_SCENE_FLEX_TRANSFORM, handle, &flexRec, flex ? sizeof flexRec : 0);
      } else if (opt.flexTransform) {
        opt.flexTransform = 0;
        records.add(PEACH_SCENE_FLEX_TRANSFORM, handle, nullptr, 0);
      }
      if (source.glassGlow) {
        const auto glow = source.glassGlow(source.user, slot);
        peach_scene_glass_glow_record glowRec{};
        if (glow) glowRec = *glow;
        if (sendOptional(opt.glassGlow, glow ? hash(&glowRec, sizeof glowRec) : 0, glow.has_value()))
          records.add(PEACH_SCENE_GLASS_GLOW, handle, &glowRec, glow ? sizeof glowRec : 0);
      } else if (opt.glassGlow) {
        opt.glassGlow = 0;
        records.add(PEACH_SCENE_GLASS_GLOW, handle, nullptr, 0);
      }
      if (source.foregroundMix) {
        const double mix = source.foregroundMix(source.user, slot);
        const bool hasMix = mix > 0;
        if (sendOptional(opt.foregroundMix, hasMix ? hash(&mix, sizeof mix) : 0, hasMix))
          records.add(PEACH_SCENE_FOREGROUND_MIX, handle, &mix, hasMix ? sizeof mix : 0);
      } else if (opt.foregroundMix) {
        opt.foregroundMix = 0;
        records.add(PEACH_SCENE_FOREGROUND_MIX, handle, nullptr, 0);
      }
      if (source.graphPresentation) {
        // a template begins or updates the presentation; its absence after one ends it
        size_t clockBytes = 0;
        const auto graph = source.graphPresentation(slot, clockBytes);
        const uint64_t graphHash = graph.empty() ? 0 : hash(graph.data(), graph.size() - clockBytes);
        if (graphHash != opt.graphPresentation) {
          const peach_scene_graph_presentation_record presentation{
              graph.empty() ? uint32_t(PEACH_GRAPH_PRESENTATION_ENDED)
                            : uint32_t(PEACH_GRAPH_PRESENTATION_ACTIVE),
              uint32_t(graph.size()), 0, 0};
          records.add(PEACH_SCENE_GRAPH_PRESENTATION, handle, &presentation, sizeof presentation,
                      graph.data(), graph.size());
          opt.graphPresentation = graphHash;
        }
      } else if (opt.graphPresentation) {
        const peach_scene_graph_presentation_record presentation{
            uint32_t(PEACH_GRAPH_PRESENTATION_ENDED), 0, 0, 0};
        records.add(PEACH_SCENE_GRAPH_PRESENTATION, handle, &presentation, sizeof presentation);
        opt.graphPresentation = 0;
      }
      if (source.layoutTransition) {
        const auto* transition = source.layoutTransition(slot);
        if (sendOptional(opt.layoutTransition,
                         transition ? hash(transition, sizeof *transition) : 0, transition != nullptr)) {
          const auto config = transition && source.layoutAnimationConfig
              ? source.layoutAnimationConfig(transition->configId)
              : std::span<const uint8_t>{};
          if (!config.empty() && std::find(sentConfigs.begin(), sentConfigs.end(),
                                           transition->configId) == sentConfigs.end()) {
            records.add(PEACH_SCENE_LAYOUT_ANIMATION_CONFIG, request.root, config.data(), config.size());
            sentConfigs.push_back(transition->configId);
          }
          peach_scene_layout_transition_record sent{};
          if (transition) sent = *transition;
          if (std::isfinite(source.layoutSampleMs)) {
            sent.phase |= PEACH_LAYOUT_TRANSITION_SAMPLED;
            sent.startMs -= source.layoutSampleMs;
          }
          records.add(PEACH_SCENE_LAYOUT_TRANSITION, handle, &sent, transition ? sizeof sent : 0);
        }
      } else if (opt.layoutTransition) {
        opt.layoutTransition = 0;
        records.add(PEACH_SCENE_LAYOUT_TRANSITION, handle, nullptr, 0);
      }
      if (source.mediaIntents) {
        const auto intents = source.mediaIntents(slot, opt.mediaIntent);
        if (source.publishImported && !intents.empty()) mediaNodes_.push_back(handle);
        for (const auto& media : intents) {
          records.add(PEACH_SCENE_MEDIA_INTENT, handle, &media.record, sizeof media.record,
                      media.name.data(), media.name.size());
          opt.mediaIntent = media.record.intentSeq;
        }
      }
      // the css paint projection the realm laying the box out chose, which a walk
      // over the imported tree reads in place of laying it out again
      if (hasCssPaintParents || opt.cssPaintParent) {
        const peach_scene_css_paint_parent_record css{
            projection.host >= 0 ? table_.handle(projection.host) : PEACH_NODE_NONE,
            projection.host >= 0 && projection.containing >= 0 ? table_.handle(projection.containing)
                                                               : PEACH_NODE_NONE,
            peach_paint::hasZeroStacking(slot) ? peach_paint::zeroStackingItems[slot] : 0u, 0};
        const bool hasCssPaint = css.host || css.zeroStacking;
        if (sendOptional(opt.cssPaintParent, hasCssPaint ? hashPresent(&css, sizeof css) : 0, hasCssPaint))
          records.add(PEACH_SCENE_CSS_PAINT_PARENT, handle, &css, hasCssPaint ? sizeof css : 0);
      }
    }
#if defined(__EMSCRIPTEN__) || defined(PEACH_STANDALONE_CORE) || defined(PEACH_GUEST)
    if (!hasAnyLeaf && !entry.leaf) {
      if (!guestChanged && source.hasRemoteAssetProps &&
          paintPropsChanged && source.hasRemoteAssetProps(slot))
        changed_.push_back(uint32_t(node->tag));
    } else {
      const auto leaf = source.directLeaf ? peach_leaf_record::read(slot) : source.leaf(source.user, slot);
#else
    {
      const auto leaf = source.directLeaf ? peach_leaf_record::read(slot) : source.leaf(source.user, slot);
#endif
    const auto imageKey = leaf.type == PEACH_SCENE_IMAGE && leaf.length
        ? peach_image_record::View{leaf}.key() : std::string_view{};
    const ColdEntry* leafCold = coldConst(slot);
    const bool leafChanged = send(entry.leaf, leaf.revision);
    BitmapPublication bitmap{};
    const bool packedBefore = leafCold && leafCold->rasterWidth;
    if ((leafChanged || packedBefore) && imageKey.starts_with(peach_image_record::kGuestBitmapPrefix)) {
      // the compositor owns an imported image through its leaf; a composed UI worker also
      // authors local guest bitmaps (publishImported=true, surface=false).
      if (source.publishImported && peach_image_record::View{leaf}.surface()) {
        bitmap.pin = peach_leaf_record::pixels(slot);
        if (!bitmap.pin) return fail(PEACH_E_STATE, "imported bitmap has no pinned pixels");
      } else if (const auto found = source.guestBitmap ? source.guestBitmap(imageKey) : std::nullopt) {
        bitmap = *found;
      } else if (!source.publishImported) {
        return fail(PEACH_E_STATE, "guest bitmap pixels are missing from the scene publisher");
      }
    }
    const int rasterWidth = bitmap.pin && source.guestBitmapRaster
        ? source.guestBitmapRasterWidth(*bitmap.pin, peach_image_record::View{leaf}.lanes(), frame[2], frame[3])
        : 0;
    const bool outgrown = packedBefore && rasterWidth > leafCold->rasterWidth;
    const bool pictureRefresh = leaf.type == PEACH_SCENE_SVG_PICTURE && pictureStale(leafCold);
    if (!guestChanged && source.hasRemoteAssetProps &&
        ((leafChanged && !imageKey.empty()) || (paintPropsChanged && source.hasRemoteAssetProps(slot))))
      changed_.push_back(uint32_t(node->tag));
    if ((leafChanged || outgrown || pictureRefresh) && leaf.revision) {
      const uint64_t prevBitmap = leafCold ? leafCold->bitmap : 0;
      if (entry.hasCold) {
        auto& cold = coldEntries_[slot];
        cold.rasterWidth = 0;
        cold.pictureDensity = 0;
        cold.pictureVariants = 0;
      }
      if (rasterWidth) {
        auto* offers = source.remoteScroll->rasterOffers;
        std::string_view uri;
        std::array<double, peach_image_record::kLanes> lanes;
        std::memcpy(lanes.data(), leaf.bytes, sizeof lanes);
        const auto raster = source.guestBitmapRaster(*bitmap.pin, lanes.data(), rasterWidth, offers ? &uri : nullptr);
        if (raster.empty())
          return fail(PEACH_E_STATE, "guest bitmap raster is missing from the scene publisher");
        coldAt(slot).rasterWidth = rasterWidth;
        if (transparent && !uri.empty()) {
          // cache the encoding now. send it behind the visible scene without
          // charging the next input for the first encode of a hidden subtree.
          entry.leaf = 0;
          table_.markWire(handle, ++table_.clocks[2], false, false);
          source.remoteScroll->deferredImages = true;
        } else if (!uri.empty()) {
          offers->insert(offers->end(), {double(reinterpret_cast<uintptr_t>(uri.data())),
              double(uri.size()), double(reinterpret_cast<uintptr_t>(raster.data())),
              double(raster.size())});
          lanes[peach_image_record::kKeyLength] = double(uri.size());
          records.add(leaf.type, handle, lanes.data(), sizeof lanes, uri.data(), uri.size());
        } else {
          lanes[peach_image_record::kKeyLength] = -double(raster.size());
          records.add(leaf.type, handle, lanes.data(), sizeof lanes, raster.data(), raster.size());
        }
      } else {
        const auto trailer = bitmap.id != prevBitmap ? bitmap.record : std::span<const uint8_t>{};
        auto bytes = std::span<const uint8_t>(leaf.bytes, leaf.length);
        auto* offers = source.remoteScroll ? source.remoteScroll->rasterOffers : nullptr;
        bool emitted = false;
        if (source.remoteScroll && node->origin && imageKey.starts_with(peach_image_record::kPageCopy)) {
          // the key names its page by the author's node, and this stream names nodes by ours
          peach_node page = PEACH_NODE_NONE;
          std::from_chars(imageKey.data() + peach_image_record::kPageCopy.size(),
                          imageKey.data() + imageKey.size(), page);
          const auto key = std::string(peach_image_record::kPageCopy) +
              std::to_string(table_.imports().resolve({node->origin->owner, page}));
          std::array<double, peach_image_record::kLanes> lanes;
          std::memcpy(lanes.data(), leaf.bytes, sizeof lanes);
          lanes[peach_image_record::kKeyLength] = double(key.size());
          records.add(leaf.type, handle, lanes.data(), sizeof lanes, key.data(), key.size());
          emitted = true;
        } else if (leaf.type == PEACH_SCENE_IMAGE && imageKey.empty() && offers && source.sharedInlineRaster) {
          const auto inlineRaster = peach_image_record::View{leaf}.raster();
          if (inlineRaster.size() >= 4096) {
            std::string_view uri;
            const auto shared = source.sharedInlineRaster(inlineRaster, &uri);
            if (!shared.empty() && !uri.empty()) {
              offers->insert(offers->end(), {double(reinterpret_cast<uintptr_t>(uri.data())),
                  double(uri.size()), double(reinterpret_cast<uintptr_t>(shared.data())),
                  double(shared.size())});
              std::array<double, peach_image_record::kLanes> lanes;
              std::memcpy(lanes.data(), leaf.bytes, sizeof lanes);
              lanes[peach_image_record::kKeyLength] = double(uri.size());
              records.add(leaf.type, handle, lanes.data(), sizeof lanes, uri.data(), uri.size());
              emitted = true;
            }
          }
        }
        if (!emitted) {
          if (leaf.type == PEACH_SCENE_SVG_PICTURE && source.remotePicture && offers && density > 0) {
            bool provisional = false;
            const auto shared = source.remotePicture(bytes, *offers, density, &provisional);
            if (shared.data() != bytes.data()) {
              auto& cold = coldAt(slot);
              cold.pictureDensity = density;
              cold.pictureVariants = provisional ? source.remotePictureVariantsMade() : 0;
              if (std::find(sharedPictures_.begin(), sharedPictures_.end(), handle) ==
                  sharedPictures_.end())
                sharedPictures_.push_back(handle);
            }
            bytes = shared;
          }
          records.add(leaf.type, handle, bytes.data(), bytes.size(), trailer.data(), trailer.size());
          if (peach_pixel_surface::publishingPins &&
              (!trailer.empty() || !peach_image_record::View{leaf}.surfaceTrailer().empty()) &&
              bitmap.pin)
            peach_pixel_surface::publishingPins->push_back(std::move(bitmap.pin));
        }
      }
      if (bitmap.id || entry.hasCold) coldAt(slot).bitmap = bitmap.id;
    }
    }
    if (full) {
      const bool hideImages = transparent ||
          (fresh && source.remoteScroll && source.remoteScroll->rasterOffers && laneOpacity == 0 &&
           (!checkOptional || (!optionalEntries_[slot].graphPresentation &&
                              !optionalEntries_[slot].layoutTransition)));
      for (auto child = children.rbegin(); child != children.rend(); ++child) {
        const auto childSlot = table_.resolve(*child);
        if (childSlot < 0) return fail(PEACH_E_STALE_HANDLE, "stale child in scene walk");
        pending_.emplace_back(*child, childSlot, hideImages);
      }
    } else {
      for (auto child = children.rbegin(); child != children.rend(); ++child) {
        const auto childSlot = table_.resolve(*child);
        if (childSlot < 0) return fail(PEACH_E_STALE_HANDLE, "stale child in scene walk");
        Entry& listed = entries_[childSlot];
        const bool sent = listed.handle == *child && listed.owner == owner.id;
        const auto& stamps = table_.slot(childSlot).record->values;
        if (!sent || stamps[kWireSubtreeRevision] > owner.wire ||
            stamps[kSubtreeFrameEpoch] > owner.frame) {
          pending_.emplace_back(*child, childSlot);
        } else {
          // only skipped children need a visit when their placement host appears later.
          listed.seen = serial;
        }
      }
    }
  }
  // a node an edited list dropped left the tree unless another list took it
  // in; it releases with what it had listed
  std::set<peach_node> released;
  for (size_t index = 0; index < orphans_.size(); ++index) {
    const peach_node node = orphans_[index];
    const auto slot = static_cast<uint32_t>(node);
    Entry* entry = slot < entries_.size() ? &entries_[slot] : nullptr;
    const bool current = entry && entry->handle == node && entry->owner == owner.id;
    if ((current && entry->seen == serial) || !released.insert(node).second) continue;
    records.add(PEACH_SCENE_RELEASE, node, nullptr, 0);
    if (slot < peach_paint::cssStackingMembers.size()) {
      for (const int32_t member : peach_paint::cssStackingMembers[slot]) {
        if (member < 0 || peach_paint::nativePlacementParent(member) != int32_t(slot)) continue;
        if (static_cast<size_t>(member) < optionalEntries_.size())
          optionalEntries_[member].cssPaintParent = 0;
      }
    }
    if (source.remoteScroll && source.remoteScroll->presented)
      source.remoteScroll->presented->erase(node);
    Listing removed;
    if (current) {
      removed = entry->listing;
      if (entry->hasCold) coldEntries_[slot] = ColdEntry{};
      *entry = Entry{};
      if (slot < optionalEntries_.size()) optionalEntries_[slot] = OptionalEntry{};
    } else {
      auto old = owner.replaced.extract(node);
      if (!old) continue;
      removed = old.mapped();
    }
    removed_.push_back(removed.tag);
    dropChildren(removed);
  }
  if (!records.valid)
    return fail(PEACH_E_NO_MEMORY, target ? "scene packet ring full" : "scene packet size overflow");
  owner.wire = wire;
  owner.frame = frameClock;
  if (owner.dead > 4096 && owner.dead > owner.lists.size() / 2) {
    std::vector<peach_node> lists;
    lists.reserve(owner.lists.size() - owner.dead);
    const auto compact = [&](Listing& listing) {
      const auto first = static_cast<uint32_t>(lists.size());
      lists.insert(lists.end(), owner.lists.begin() + listing.first,
                   owner.lists.begin() + listing.first + listing.count);
      listing.first = first;
    };
    for (Entry& entry : entries_)
      if (entry.owner == owner.id && entry.handle) compact(entry.listing);
    for (auto& [_, listing] : owner.replaced) compact(listing);
    owner.lists.swap(lists);
    owner.dead = 0;
  }
  const auto packChangedMeta = [&]() -> std::span<const uint32_t> {
    if (changed_.empty()) return {};
    changedMeta_.clear();
    changedMeta_.reserve(3 + changedControls_.size() + changedExclusions_.size());
    changedMeta_.push_back(changedHasSplits_ ? 1u : 0u);
    changedMeta_.push_back(uint32_t(changedControls_.size()));
    changedMeta_.push_back(uint32_t(changedExclusions_.size()));
    changedMeta_.insert(changedMeta_.end(), changedControls_.begin(), changedControls_.end());
    changedMeta_.insert(changedMeta_.end(), changedExclusions_.begin(), changedExclusions_.end());
    return changedMeta_;
  };
  if (!records.count && !full && !retire)
    return {PEACH_OK, nullptr, 0, false, {}, changed_, nullptr, packChangedMeta()};
  const peach_scene_batch header{1, static_cast<uint32_t>(records.length), request.owner,
      sequence, request.root, retire ? PEACH_SCENE_RETIRE : full ? PEACH_SCENE_FULL : 0u, records.count};
  records.writeHeader(header);
  owner.generation = request.owner.generation;
  owner.sequence = sequence;
  owner.full = false;
  owner.retired = retire;
  owner.root = request.root;
  if (retire) {
    const auto names = namedSurfaces_.find(request.owner.publisher);
    if (names != namedSurfaces_.end()) {
      auto& surfaces = names->second;
      const auto found = std::find_if(surfaces.begin(), surfaces.end(), [&](const auto& pair) {
        return pair.second == request.owner.surface;
      });
      if (found != surfaces.end()) surfaces.erase(found);
      if (surfaces.empty()) namedSurfaces_.erase(names);
    }
  }
  return {PEACH_OK, target ? nullptr : bytes_.data(), records.length, full || retire,
          removed_, changed_, nullptr, packChangedMeta(), sequence, mediaNodes_};
}

ScenePublisher::Result ScenePublisher::publishMetadata(peach_scene_owner owner,
                                                       const PacketTarget& target) {
  const auto found = owners_.find({owner.publisher, owner.surface});
  if (found == owners_.end() || found->second.generation != owner.generation ||
      found->second.retired)
    return {PEACH_E_STALE_HANDLE};
  auto& active = found->second;
  if (publishing_ || active.full ||
      active.sequence == std::numeric_limits<uint64_t>::max())
    return {PEACH_E_STATE};
  if (target.capacity < sizeof(peach_scene_batch)) return {PEACH_E_NO_MEMORY};
  const peach_scene_batch header{1, sizeof(peach_scene_batch), owner,
                                 active.sequence + 1, active.root, 0, 0};
  target.store(0, &header, sizeof(header));
  active.sequence = header.sequence;
  return {PEACH_OK, nullptr, sizeof(header), false, {}, {}, nullptr, {}, header.sequence};
}

void ScenePublisher::requestFull(uint64_t publisher) {
  for (auto it = owners_.lower_bound({publisher, 0}); it != owners_.end() && it->first.first == publisher; ++it)
    it->second.full = true;
}

uint32_t ScenePublisher::route(uint64_t publisher, std::string_view name, Route op,
                              uint32_t generation, bool hasRoot) {
  if (!publisher || name.empty()) return 0;
  uint32_t surface = 0;
  if (const auto names = namedSurfaces_.find(publisher); names != namedSurfaces_.end()) {
    const auto found = names->second.find(name);
    if (found != names->second.end()) surface = found->second;
  }
  const auto found = owners_.find({publisher, surface});
  auto* active = found != owners_.end() && found->second.generation && !found->second.retired
      ? &found->second : nullptr;
  switch (op) {
    case Route::current: return active ? surface : 0;
    case Route::incremental: return active && active->generation == generation && !active->full;
    case Route::requestFull:
      if (active) active->full = true;
      return 0;
    case Route::publish:
      if (!hasRoot) return active && active->generation == generation ? surface : 0;
      if (surface) return surface;
      if (name == "app:one" || name == "app:two") {
        const uint32_t aux = name == "app:one" ? 1 : 2;
        namedSurfaces_[publisher].emplace(name, aux);
        return aux;
      }
      lastNamedSurface_ = std::max(lastNamedSurface_, uint32_t{2});
      while (lastNamedSurface_ != std::numeric_limits<uint32_t>::max()) {
        const auto next = ++lastNamedSurface_;
        if (owners_.contains({publisher, next})) continue;
        namedSurfaces_[publisher].emplace(name, next);
        return next;
      }
      return 0;
  }
  return 0;
}

void ScenePublisher::snapshot(SnapshotWriter& out) const {
  out.value(static_cast<uint32_t>(owners_.size()));
  for (const auto& [key, owner] : owners_) {
    out.value(key.first); out.value(key.second);
    out.value(owner.generation); out.value(owner.sequence); out.value(owner.retired);
  }
  out.value(lastNamedSurface_);
  out.value(static_cast<uint32_t>(namedSurfaces_.size()));
  for (const auto& [publisher, surfaces] : namedSurfaces_) {
    out.value(publisher);
    out.value(static_cast<uint32_t>(surfaces.size()));
    for (const auto& [name, surface] : surfaces) {
      out.string(name);
      out.value(surface);
    }
  }
}

void ScenePublisher::restore(SnapshotReader& in) {
  owners_.clear();
  const auto count = in.value<uint32_t>();
  for (uint32_t index = 0; index < count; ++index) {
    const auto publisher = in.value<uint64_t>();
    const auto surface = in.value<uint32_t>();
    auto& owner = owners_[{publisher, surface}];
    owner.generation = in.value<uint32_t>(); owner.sequence = in.value<uint64_t>();
    owner.retired = in.value<bool>();
  }
  lastNamedSurface_ = in.value<uint32_t>();
  namedSurfaces_.clear();
  const auto publishers = in.value<uint32_t>();
  for (uint32_t index = 0; index < publishers; ++index) {
    auto& names = namedSurfaces_[in.value<uint64_t>()];
    const auto surfaces = in.value<uint32_t>();
    for (uint32_t surface = 0; surface < surfaces; ++surface) {
      auto name = in.string();
      names.emplace(std::move(name), in.value<uint32_t>());
    }
  }
}

}  // namespace peach_core_scene

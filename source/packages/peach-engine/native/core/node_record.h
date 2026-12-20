#ifndef PEACH_CORE_NODE_RECORD_H_
#define PEACH_CORE_NODE_RECORD_H_

#include "peach_core.h"
#include "peach_core_scene.h"
#include "node_record_columns.h"
#include "node_kinds.h"
#include "../scene_table.h"
#include "node_stacking_record.h"
#include "node_props_record.h"
#include "node_drive.h"
#include "input/scroll_sticky.h"
#include "input/scroll_scene.h"
#include "input/hit_test.h"
#include "../layout/style_record.h"
#include "../paint/paint_values.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace peach_text { struct TextLayoutLines; }

namespace peach_core_scene {

inline uint64_t& scrollPresentationRevisionRef() {
  static uint64_t rev = 0;
  return rev;
}
inline uint64_t scrollPresentationRevision() { return scrollPresentationRevisionRef(); }
inline void bumpScrollPresentationRevision() { ++scrollPresentationRevisionRef(); }
inline bool& anyPaintStateWrittenRef() {
  static bool flag = false;
  return flag;
}
inline bool& anySharedLayoutSlotWrittenRef() {
  static bool flag = false;
  return flag;
}

enum InteractionFacts {
  kInputText = 1, kInputEditableFalse = 2, kInputParked = 8,
  kInputToolbarGroup = 16, kInputMounted = 32, kInputAutoFocus = 64, kInputPreservesFocus = 128,
  kScrollDismissesAndSwallowsTaps = 256, kScrollDismissesUnhandledTaps = 512,
  kPressStartResponder = 2048, kPressMenuLongAction = 4096, kPressCustomLongDelay = 8192,
  kRemoveClippedSubviews = 1u << 29, kStickyHiddenOnScroll = 1u << 30
};

enum RecordFlags {
  kFragmentRecord = 1, kPortalRecord = 2, kAuthoredParent = 4,
  kAuthoredChildren = 8, kTextHostRecord = 16, kYogaFrameRecord = 32,
  kReleasingClient = 64, kSelectionClipProp = 128,
  kNativePlacementChild = 256, kNativePlacementOrigin = 512, kReplayRecord = 1024,
  kDetachingClient = 2048, kShellPressRecord = 4096,
  kGeneratedBefore = 8192, kGeneratedAfter = 16384, kGeneratedContent = 32768,
  kGeneratedMarker = 65536, kGeneratedPlaceholder = 131072, kKeepsStackingChildren = 262144,
  kControllerSurfaceRecord = 524288, kImportedTextPaint = 1048576,
  kInsetOwningContainer = 2097152, kGeneratedFirstLetter = 4194304, kFabricDrawnByParent = 8388608,
  kSwiftGeometryReader = 1u << 24, kSwiftGeometrySource = 1u << 25, kSwiftGeometrySafeArea = 1u << 26,
  kSwiftGeometryFlags = kSwiftGeometryReader | kSwiftGeometrySource | kSwiftGeometrySafeArea,
  kFabricMaskSlot = 1u << 27,
  kRotationUsesArrivingFrame = 1u << 28,
  kImportedReactChild = 1u << 29,
  kFieldPlaceholder = 1u << 30,
  kImportedFabricDrawnByParent = 1u << 31,
  kReactAuthoredRecord = kAuthoredChildren | kImportedReactChild,
  kGeneratedRecord = kGeneratedBefore | kGeneratedAfter | kGeneratedContent |
      kGeneratedMarker | kGeneratedPlaceholder | kGeneratedFirstLetter
};

inline constexpr unsigned kGuestCallbackShift = 16;
static_assert([] {
  for (const auto& column : recordColumns)
    if (column.storage == RecordStorage::packed &&
        (column.shift >= kGuestCallbackShift || column.packedMask() << column.shift >= (1u << kGuestCallbackShift)))
      return false;
  return true;
}());

struct GeometryMemo {
  double version = 0;
  uint64_t failure = 0;
  std::array<double, 2> position{};
  // the node's frame facts and whether its transform may be active, which hold for the query
  std::array<double, 8> facts{};
  std::vector<peach_node> chain;
  bool hasPosition = false;
  bool hasChain = false;
  bool hasFacts = false;
  int sized = -1;
  int active = -1;
};

struct PendingStyleWire {
  uint32_t revision = 0;
  std::vector<double> values;
};

struct SparseNodeScalars {
  struct Number { int column; double value; };
  // address is double(uintptr_t) of units, which javascript reads
  struct Text { int column; std::vector<uint16_t> units; double address = 0; };
  std::vector<Number> numbers;
  std::vector<Text> texts;
  // numbers address and count, texts address and count, addresses as double(uintptr_t)
  std::array<double, 4> readView{};

  void refreshReadView() {
    readView = {double(reinterpret_cast<uintptr_t>(numbers.data())), double(numbers.size()),
                double(reinterpret_cast<uintptr_t>(texts.data())), double(texts.size())};
  }
};

struct LayoutTextState {
  std::optional<std::u16string> content;
  std::shared_ptr<const peach_text::TextLayoutLines> measuredLines, pendingLines;
  std::array<double, 3> guides{NAN, NAN, NAN};
  std::array<double, 3> spacing{NAN, NAN, NAN};
  double generation = -1;
};

struct HookPlacement {
  static constexpr unsigned kRetainFrame = 1u << 5;
  static constexpr unsigned kAbsoluteFrame = 1u << 6;
  static constexpr unsigned kValidMask = (kAbsoluteFrame << 1) - 1;
  unsigned mask;
  std::array<double, 5> values;
  bool operator==(const HookPlacement&) const = default;
};

struct InteractiveGlassGlow {
  double opacity, littleOpacity, scale, x, y;
  double cornerRadius = NAN;
  bool operator==(const InteractiveGlassGlow&) const = default;
};

inline uint32_t liveControllerGlassCount = 0;
inline uint32_t liveControllerGlowCount = 0;

struct ControllerAppearance {
  std::vector<uint8_t> accessibility;
  std::vector<double> glass;
  ControllerAppearance() = default;
  ControllerAppearance(const ControllerAppearance&) = delete;
  ControllerAppearance& operator=(const ControllerAppearance&) = delete;
  ~ControllerAppearance() {
    if (!glass.empty()) --liveControllerGlassCount;
    if (glow_) --liveControllerGlowCount;
  }
  void setGlass(const double* data, size_t count) {
    const bool had = !glass.empty();
    glass.resize(count);
    if (count) std::memcpy(glass.data(), data, count * sizeof(double));
    const bool has = !glass.empty();
    if (had != has) liveControllerGlassCount += has ? 1u : static_cast<uint32_t>(-1);
  }
  const std::optional<InteractiveGlassGlow>& glow() const { return glow_; }
  void setGlow(const std::optional<InteractiveGlassGlow>& next) {
    if (bool(glow_) != bool(next)) liveControllerGlowCount += next ? 1u : static_cast<uint32_t>(-1);
    glow_ = next;
  }
  void clearGlow() { setGlow(std::nullopt); }

 private:
  // written only through setGlow so liveControllerGlowCount stays exact
  std::optional<InteractiveGlassGlow> glow_;
};

struct GuestViewSlice {
  std::shared_ptr<const std::vector<uint8_t>> owner;
  uint32_t offset = 0;
  uint32_t length = 0;

  explicit operator bool() const { return owner && length > 0; }
  const uint8_t* data() const { return owner ? owner->data() + offset : nullptr; }
  size_t size() const { return length; }
  void reset() {
    owner.reset();
    offset = 0;
    length = 0;
  }
};

struct NodeRecord {
  // hot fields accessed on every imported/authored node lifecycle packed together
  std::optional<peach_scene_identity> origin;
  peach_node parent = PEACH_NODE_NONE;
  uint32_t flags = 0;
  uint32_t clients = 0;
  int32_t tag = 0;
  uint32_t textChildren = 0;
  uint32_t scalarBits = 0;
  int8_t retainedBase = -1;
  bool extendedValuesDirty = false;
  bool fabricPlacedRemotely = false;
  uint8_t surfaceChangeFlags = 0;
  uint8_t geometryRecent = 0;
  uint8_t styleFamilyReady = 0, styleFamilyPresent = 0, styleFamilySampled = 0;
  std::vector<peach_node> children;
  double childrenRevision = 0;
  std::unique_ptr<peach::hit::Record> hit;
  std::shared_ptr<peach::scroll::SceneController> scrollController;
  std::unique_ptr<peach::scroll::ChromeState> scrollChrome;
  const double* scalarReadView = nullptr;
  uint64_t guestPropsRevision = 1;
  int styleLeaseHandle = 0;
  uint32_t layoutSlotPrepGen = 0;
  int32_t layoutSlotParent = -2;
  double layoutSlotPreparedWire = -1;
  double layoutSlotTreeClock = -1;
  double textAdmissionRevision = std::numeric_limits<double>::quiet_NaN();
  double driveRevision = 0;
  double scrollRuntimeViewportWidth = std::numeric_limits<double>::quiet_NaN();
  double scrollRuntimeViewportHeight = std::numeric_limits<double>::quiet_NaN();
  std::unique_ptr<HookPlacement> hookPlacement;
  std::unique_ptr<peach_layout_style::Authored> controllerLayout;
  std::unique_ptr<ControllerAppearance> controllerAppearance;
  std::unique_ptr<LayoutTextState> layoutText;
  GuestViewSlice guestView;
  std::unique_ptr<std::vector<uint8_t>> tenantStyle;
  std::unique_ptr<std::array<double, 4>> previousLayout;
  std::unique_ptr<std::array<GeometryMemo, 2>> geometry;
  std::unique_ptr<peach_paint::PaintValue> hitProps;
  std::unique_ptr<PendingStyleWire> authoredStyleWire;
  std::unique_ptr<std::vector<uint8_t>> styleWireBytes;
  std::unique_ptr<SparseNodeScalars> scalars;
  std::vector<peach_node_drive::Input> driveInputs;
  std::vector<double> scrollConfig;
  // a text's inline attachments, which its paragraph placed
  std::vector<peach_node> inlineEmbeds;
  StackingRecord stacking;
  NodePropsRecord props;
  std::array<double, kDenseRecordColumns> values = denseRecordDefaults;

  static constexpr uint8_t kSurfaceChangeControl = 1u << 0;
  static constexpr uint8_t kSurfaceChangeSplit = 1u << 1;
  static constexpr uint8_t kSurfaceChangeExclusion = 1u << 3;

  bool hasGuestCallback(unsigned family) const {
    return scalarBits & (uint32_t(1) << (kGuestCallbackShift + family));
  }
  void setGuestCallback(unsigned family, bool present) {
    const auto bit = uint32_t(1) << (kGuestCallbackShift + family);
    scalarBits = present ? scalarBits | bit : scalarBits & ~bit;
  }

  void refreshScalarReadView() {
    if (scalars) scalars->refreshReadView();
    scalarReadView = scalars ? scalars->readView.data() : nullptr;
  }

  ~NodeRecord() { if (scrollController) scrollController->retire(); }
  void resetForReuse(bool clearedByRetire = false) {
    origin.reset();
    parent = PEACH_NODE_NONE;
    flags = 0;
    clients = 0;
    tag = 0;
    textChildren = 0;
    scalarBits = 0;
    retainedBase = -1;
    fabricPlacedRemotely = false;
    surfaceChangeFlags = 0;
    geometryRecent = 0;
    styleFamilyReady = 0;
    styleFamilyPresent = 0;
    styleFamilySampled = 0;
    if (children.capacity() > 64) std::vector<peach_node>().swap(children);
    else children.clear();
    childrenRevision = 0;
    if (!clearedByRetire) {
      if (hit) hit.reset();
      if (scrollChrome) scrollChrome.reset();
      if (scrollController) {
        scrollController->retire();
        scrollController.reset();
      }
    }
    scalarReadView = nullptr;
    guestPropsRevision = 1;
    styleLeaseHandle = 0;
    if (__builtin_expect(layoutSlotPrepGen != 0, 0)) {
      layoutSlotPrepGen = 0;
      layoutSlotParent = -2;
      layoutSlotPreparedWire = -1;
      layoutSlotTreeClock = -1;
    }
    textAdmissionRevision = std::numeric_limits<double>::quiet_NaN();
    driveRevision = 0;
    scrollRuntimeViewportWidth = std::numeric_limits<double>::quiet_NaN();
    scrollRuntimeViewportHeight = std::numeric_limits<double>::quiet_NaN();
    if (__builtin_expect((reinterpret_cast<uintptr_t>(hookPlacement.get()) |
         reinterpret_cast<uintptr_t>(controllerLayout.get()) |
         reinterpret_cast<uintptr_t>(controllerAppearance.get()) |
         reinterpret_cast<uintptr_t>(layoutText.get()) |
         reinterpret_cast<uintptr_t>(tenantStyle.get()) |
         reinterpret_cast<uintptr_t>(previousLayout.get()) |
         reinterpret_cast<uintptr_t>(geometry.get()) |
         reinterpret_cast<uintptr_t>(hitProps.get()) |
         reinterpret_cast<uintptr_t>(authoredStyleWire.get()) |
         reinterpret_cast<uintptr_t>(styleWireBytes.get()) |
         reinterpret_cast<uintptr_t>(scalars.get())) != 0, 0)) {
      if (hookPlacement) hookPlacement.reset();
      if (controllerLayout) controllerLayout.reset();
      if (controllerAppearance) controllerAppearance.reset();
      if (layoutText) layoutText.reset();
      if (tenantStyle) tenantStyle.reset();
      if (previousLayout) previousLayout.reset();
      if (geometry) geometry.reset();
      if (hitProps) hitProps.reset();
      if (authoredStyleWire) authoredStyleWire.reset();
      if (styleWireBytes) styleWireBytes.reset();
      if (scalars) scalars.reset();
    }
    if (__builtin_expect(guestView.owner != nullptr, 0)) guestView.reset();
    else if (guestView.offset | guestView.length) { guestView.offset = 0; guestView.length = 0; }
    if (__builtin_expect(driveInputs.capacity() > 0, 0))
      std::vector<peach_node_drive::Input>().swap(driveInputs);
    if (__builtin_expect(scrollConfig.capacity() > 0, 0))
      std::vector<double>().swap(scrollConfig);
    if (__builtin_expect(inlineEmbeds.capacity() > 0, 0))
      std::vector<peach_node>().swap(inlineEmbeds);
    if (__builtin_expect(stacking.values.initialDirty, 0)) {
      stacking.values.initial = {};
      stacking.values.initialDirty = false;
    }
    if (__builtin_expect(stacking.values.owner || stacking.values.bound || stacking.host ||
        stacking.parent || stacking.children || stacking.hasMembers || stacking.hasOrder ||
        stacking.members, 0)) {
      stacking.values.owner = PEACH_NODE_NONE;
      stacking.values.bound = false;
      stacking.host = PEACH_NODE_NONE;
      stacking.parent = PEACH_NODE_NONE;
      stacking.children = 0;
      stacking.hasMembers = false;
      stacking.hasOrder = false;
      if (stacking.members) stacking.members.reset();
    }
    if (__builtin_expect((props.fields[0] | props.fields[1] | props.fields[2] |
                          props.fields[3] | props.fields[4]) != 0, 0))
      props.fields = {};
    if (__builtin_expect(props.overlays != nullptr, 0)) props.overlays.reset();
    if (__builtin_expect(extendedValuesDirty, 0)) {
      values = denseRecordDefaults;
      extendedValuesDirty = false;
    } else {
      std::memcpy(values.data(), denseRecordDefaults.data(), kSelectionStart * sizeof(double));
    }
  }
  double sparseNumber(int column) const {
    if (scalars)
      for (const auto& item : scalars->numbers)
        if (item.column == column) return item.value;
    return recordColumns[column].defaultValue();
  }
  double read(int column) const {
    const auto& spec = recordColumns[column];
    switch (spec.storage) {
      case RecordStorage::dense:
        if (spec.type == RecordType::inheritedBoolean && std::isnan(values[column]))
          return bool(flags & kSelectionClipProp);
        return values[column];
      case RecordStorage::packed: {
        const unsigned code = (scalarBits >> spec.shift) & spec.packedMask();
        if (spec.type == RecordType::epsilon)
          return code == 2 ? sparseNumber(column) : code ? 0.001 : 0;
        if (!spec.packsPresence()) return code;
        if (!code) return spec.defaultValue();
        return code == 3 ? -1 : int(code) - 1;
      }
      case RecordStorage::sparse:
        return sparseNumber(column);
      case RecordStorage::text:
        if (scalars)
          for (const auto& item : scalars->texts)
            if (item.column == column) return reinterpret_cast<uintptr_t>(item.units.data());
        return 0;
    }
    return 0;
  }
  static bool sameScalar(double before, double after) {
    return (before == after && std::signbit(before) == std::signbit(after)) ||
        (std::isnan(before) && std::isnan(after));
  }
  void writeSparseNumber(int column, double value, bool clear) {
    if (!scalars) {
      if (clear) return;
      scalars = std::make_unique<SparseNodeScalars>();
    }
    auto& numbers = scalars->numbers;
    auto found = std::find_if(numbers.begin(), numbers.end(),
        [column](const auto& item) { return item.column == column; });
    if (clear) {
      if (found != numbers.end()) numbers.erase(found);
      if (numbers.empty() && scalars->texts.empty()) scalars.reset();
    } else if (found == numbers.end()) {
      numbers.push_back({column, value});
    } else {
      found->value = value;
    }
    refreshScalarReadView();
  }
  bool write(int column, double value) {
    const double prev = read(column);
    if (sameScalar(prev, value)) return false;
    const auto& spec = recordColumns[column];
    switch (spec.storage) {
      case RecordStorage::dense:
        values[column] = value;
        if (column >= kSelectionStart) extendedValuesDirty = true;
        break;
      case RecordStorage::packed: {
        unsigned code;
        if (spec.type == RecordType::epsilon) {
          code = sameScalar(value, 0) ? 0 : value == 0.001 ? 1 : 2;
          writeSparseNumber(column, value, code != 2);
        } else {
          code = !spec.packsPresence() ? unsigned(value) :
              std::isnan(value) ? 0 : value < 0 ? 3 : unsigned(value) + 1;
        }
        scalarBits = (scalarBits & ~(spec.packedMask() << spec.shift)) | (code << spec.shift);
        break;
      }
      case RecordStorage::sparse:
        writeSparseNumber(column, value, sameScalar(spec.defaultValue(), value));
        break;
      case RecordStorage::text: return false;
    }
    if ((column >= kSelectionStart && column <= kSelectionTrailingHandleClipped) ||
        (column >= kTextFontScale && column <= kAccessibilityBoldText)) {
      anyPaintStateWrittenRef() = true;
    } else if (column == kSharedLayoutSlot) {
      anySharedLayoutSlotWrittenRef() = true;
    }
    if (column == kSelectionTrailingHandleClipped || column == kRenderer ||
        column == kFabricTextEpsilon || column == kAndroidLinearText ||
        column == kSvgColorUsesPaintOpacity) {
      ++guestPropsRevision;
    }
    if (column == kZoomScaleSet ||
        (column == peach_core_scene::kZoomScale && values[kZoomScaleSet] != 0) ||
        (column == kRefreshHolding && ((prev == 1.0) != (value == 1.0))) ||
        (column == kRefreshPullProgress &&
         ((std::isfinite(prev) && prev > 0.0) || (std::isfinite(value) && value > 0.0)))) {
      bumpScrollPresentationRevision();
    }
    return true;
  }
  bool writeText(int column, const uint16_t* units, int length) {
    if (!scalars) {
      if (length < 0) return false;
      scalars = std::make_unique<SparseNodeScalars>();
    }
    auto& texts = scalars->texts;
    auto found = std::find_if(texts.begin(), texts.end(),
        [column](const auto& item) { return item.column == column; });
    if (length < 0) {
      if (found == texts.end()) return false;
      texts.erase(found);
      if (texts.empty() && scalars->numbers.empty()) scalars.reset();
      refreshScalarReadView();
      return true;
    }
    if (found == texts.end()) {
      texts.push_back({column, {}});
      found = std::prev(texts.end());
    } else if (found->units.size() == size_t(length) + 2 &&
               std::equal(units, units + length, found->units.begin() + 2)) {
      return false;
    }
    auto& stored = found->units;
    stored.resize(length + 2);
    stored[0] = uint16_t(length);
    stored[1] = uint16_t(uint32_t(length) >> 16);
    std::copy_n(units, length, stored.begin() + 2);
    found->address = double(reinterpret_cast<uintptr_t>(stored.data()));
    refreshScalarReadView();
    return true;
  }
  int inlineAttachmentRole(int role) const {
    if (role == peach_scene::kTextSpan || role == peach_scene::kTextFragment) return role;
    return std::isnan(values[kInlineEmbedX]) ? 0 : peach_scene::kTextAttachment;
  }
  void sizeInlineAttachment(double width, double height) {
    extendedValuesDirty = true;
    if (std::isnan(values[kInlineEmbedX])) values[kInlineEmbedX] = values[kInlineEmbedY] = 0;
    values[kInlineEmbedWidth] = width;
    values[kInlineEmbedHeight] = height;
  }
  const double* lastLayout(const double* current) const {
    return flags & kYogaFrameRecord ? current : previousLayout ? previousLayout->data() : nullptr;
  }
  void saveLayout(const double* frame) {
    flags &= ~kYogaFrameRecord;
    if (!previousLayout) previousLayout = std::make_unique<std::array<double, 4>>();
    std::copy_n(frame, 4, previousLayout->begin());
  }
  bool isScrollView() const {
    // imported nodes carry scroll configuration in the scene packet
    return origin ? !scrollConfig.empty() : kNodeKindNames[int(values[kNodeKind])] == "scrollview";
  }
  bool hidden() const { return values[kHidden] || values[kClippedSubview] || (flags & kFabricDrawnByParent); }
};

inline std::vector<std::unique_ptr<peach::hit::Record>>& hitRecordPool() {
  static std::vector<std::unique_ptr<peach::hit::Record>> pool;
  return pool;
}

inline std::unique_ptr<peach::hit::Record> acquireHitRecord() {
  auto& pool = hitRecordPool();
  if (!pool.empty()) {
    auto rec = std::move(pool.back());
    pool.pop_back();
    rec->flags = 0;
    rec->gesture = 0;
    rec->press = 0;
    rec->touchListeners = 0;
    rec->localTouchPhases = 0;
    rec->responderNegotiation = 0;
    rec->scrollCallbacks = 0;
    std::memset(rec->slop, 0, sizeof(rec->slop));
    std::memset(rec->padding, 0, sizeof(rec->padding));
    std::memset(rec->textInset, 0, sizeof(rec->textInset));
    rec->zoom = 1;
    rec->viewTag = NAN;
    return rec;
  }
  return std::make_unique<peach::hit::Record>();
}

inline void recycleHitRecord(std::unique_ptr<peach::hit::Record>& hit) {
  if (!hit) return;
  auto& pool = hitRecordPool();
  if (pool.size() < 8192) {
    if (hit->path.capacity() > 64) std::string().swap(hit->path);
    else hit->path.clear();
    pool.push_back(std::move(hit));
  } else {
    hit.reset();
  }
}

}  // namespace peach_core_scene
#endif

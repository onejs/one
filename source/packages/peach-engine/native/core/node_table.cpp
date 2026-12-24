#include "node_table.h"
#include "one_surface.h"
#include "tenant_counters.h"
#include "node_kinds.h"
#include "node_paint_state.h"
#include "scene_slots.h"
#include "scene_import.h"
#include "scene_publish.h"
#include "trace.h"
#include "txn.h"
#include "../paint/walk_order.h"
#include "../scene_table.h"

#include <algorithm>
#include <cstring>
#include <emscripten/emscripten.h>

extern "C" int peach_scene_flags_write(int slot, int kind, int value, int on);

namespace peach_core_scene {

// only the Apple hosts stream commits (core-abi/ios/PeachCommit.h), so the
// detached-subtree paths compile out of every other build
#if defined(__APPLE__)
constexpr bool kDetachedCommits = true;
#else
constexpr bool kDetachedCommits = false;
#endif

using namespace peach_scene;

const double* sceneRecordValues(int slot) {
  return sceneSlots().slot(slot).record->values.data();
}

static const NodeRecord* recordAt(int slot) {
  const auto* table = peach_core_txn::sceneNodeTable();
  return table && slot >= 0 && static_cast<size_t>(slot) < table->capacity() ?
      table->slot(slot).record.get() : nullptr;
}

const ControllerAppearance* controllerAppearanceAt(int slot) {
  const auto* record = recordAt(slot);
  return record ? record->controllerAppearance.get() : nullptr;
}

bool hasAnyControllerGlass() { return liveControllerGlassCount != 0; }
bool hasAnyControllerGlow() { return liveControllerGlowCount != 0; }

std::span<const double> controllerGlass(int slot) {
  if (!liveControllerGlassCount) return {};
  const auto* appearance = controllerAppearanceAt(slot);
  return appearance ? std::span<const double>(appearance->glass) : std::span<const double>{};
}

bool sceneController(int slot) {
  const auto* record = recordAt(slot);
  return record && (record->flags & kControllerSurfaceRecord);
}

bool sceneImported(int slot) {
  const auto* record = recordAt(slot);
  return record && record->origin;
}

// a leaf drawn from the native paint record a scene packet or a guest commit carried
bool sceneReplayed(int slot) {
  const auto* record = recordAt(slot);
  return record && (record->flags & kReplayRecord);
}

bool sceneReplaysText(int slot) {
  const auto* record = recordAt(slot);
  return record && (record->flags & kImportedTextPaint);
}

void setSceneInlineEmbeds(int slot, const int32_t* embeds, int count) {
  auto& table = sceneSlots();
  auto& placed = table.slot(slot).record->inlineEmbeds;
  placed.clear();
  for (int index = 0; index < count; index++) placed.push_back(table.handle(embeds[index]));
}

void sceneInlineEmbeds(int slot, std::vector<int>& slots, std::vector<int32_t>* tags) {
  auto& table = sceneSlots();
  slots.clear();
  if (tags) tags->clear();
  for (const peach_node embed : table.slot(slot).record->inlineEmbeds) {
    const int live = table.resolve(embed);
    if (live < 0) continue;
    slots.push_back(live);
    if (tags) tags->push_back(table.record(embed)->tag);
  }
}

void writeVisibilityScan(uint64_t node, double revision, double keysRevision, bool candidate) {
  auto& table = sceneSlots();
  if (table.resolve(node) < 0) return;
  auto& record = *table.record(node);
  record.write(kNativeAnimationScanRevision, revision);
  record.write(kNativeAnimationScanKeysRevision, keysRevision);
  record.write(kNativeAnimationScanMayMark, candidate);
}

extern "C" EMSCRIPTEN_KEEPALIVE peach_node peach_scene_node_handle(int slot) {
  return sceneSlots().handle(slot);
}

extern "C" int peach_scene_node_valid(peach_node node) {
  return sceneSlots().resolve(node) >= 0;
}

extern "C" EMSCRIPTEN_KEEPALIVE double peach_node_clock(int column, double delta) {
  return sceneSlots().clocks[column] += delta;
}

namespace {

int32_t slotOf(peach_node node) {
  return node == PEACH_NODE_NONE ? -1 : static_cast<int32_t>(static_cast<uint32_t>(node));
}

int32_t generationOf(peach_node node) { return static_cast<int32_t>(node >> 32); }

// a refusal's integers: reason, command index, op, slot, generation, parent
// slot, sibling slot, surface
void refuse(peach_trace::Refusal reason, size_t index, int32_t op, peach_node node,
            peach_node parent, peach_node sibling, peach_surface surface) {
  peach_trace::Record& last = peach_trace::refusal;
  last = peach_trace::Record{};
  last.t = peach_trace::clock ? peach_trace::clock() : 0;
  last.kind = peach_trace::kRefused;
  const int32_t values[8] = {reason,          static_cast<int32_t>(index), op,
                             slotOf(node),    generationOf(node),          slotOf(parent),
                             slotOf(sibling), static_cast<int32_t>(surface)};
  std::copy(values, values + 8, last.i);
  if (!peach_trace::on(peach_trace::kTxn)) return;
  peach_trace::Record& record = peach_trace::push(peach_trace::kTxn, peach_trace::kRefused);
  std::copy(values, values + 8, record.i);
}

void writeRecord(SnapshotWriter& out, const NodeRecord& record) {
  out.value(bool(record.origin));
  if (record.origin) out.value(*record.origin);
  out.value(bool(record.guestView));
  if (record.guestView)
    out.string({reinterpret_cast<const char*>(record.guestView.data()), record.guestView.size()});
  out.value(bool(record.tenantStyle));
  if (record.tenantStyle) out.vector(*record.tenantStyle);
  out.value(record.values);
  out.value(record.scalarBits);
  out.value(bool(record.scalars));
  if (record.scalars) {
    out.vector(record.scalars->numbers);
    out.value(static_cast<uint32_t>(record.scalars->texts.size()));
    for (const auto& text : record.scalars->texts) {
      out.value(text.column);
      out.vector(text.units);
    }
  }
  out.value(record.parent);
  out.value(record.flags & ~kSwiftGeometryFlags);
  out.value(bool(record.previousLayout));
  if (record.previousLayout) out.value(*record.previousLayout);
  out.value(bool(record.hookPlacement));
  if (record.hookPlacement) {
    out.value(record.hookPlacement->mask);
    out.value(record.hookPlacement->values);
  }
  out.value(bool(record.controllerLayout));
  if (record.controllerLayout) out.value(*record.controllerLayout);
  out.value(bool(record.controllerAppearance));
  if (record.controllerAppearance) {
    out.vector(record.controllerAppearance->accessibility);
    out.vector(record.controllerAppearance->glass);
  }
  out.value(record.clients);
  out.value(record.tag);
  out.value(record.childrenRevision);
  out.value(record.textChildren);
  out.vector(record.children);
  out.vector(record.driveInputs);
  out.value(record.driveRevision);
  record.stacking.write(out);
  record.props.write(out);
  out.value(bool(record.authoredStyleWire));
  if (record.authoredStyleWire) {
    out.value(record.authoredStyleWire->revision);
    out.vector(record.authoredStyleWire->values);
  }
  out.value(bool(record.styleWireBytes));
  if (record.styleWireBytes) out.vector(*record.styleWireBytes);
  out.vector(record.scrollConfig);
  out.value(bool(record.scrollChrome));
  if (record.scrollChrome) {
    const auto& state = *record.scrollChrome;
    out.value(state.refresh_started.has_value());
    if (state.refresh_started) out.value(*state.refresh_started);
    out.value(state.hidden_started);
    out.value(state.hidden_input);
    out.value(state.hidden);
    out.value(state.indicatorRevision);
    out.value(state.indicatorFrame);
    out.value(bool(state.visible_anchor));
    if (state.visible_anchor) out.value(*state.visible_anchor);
    out.value(bool(state.edge));
    if (state.edge) out.value(*state.edge);
  }
}

std::unique_ptr<NodeRecord> readRecord(SnapshotReader& in) {
  auto record = std::make_unique<NodeRecord>();
  if (in.value<bool>())
    record->origin.emplace(in.value<peach_scene_identity>());
  if (in.value<bool>()) {
    auto view = std::make_shared<std::vector<uint8_t>>();
    in.vector(*view);
    const auto len = static_cast<uint32_t>(view->size());
    record->guestView = {std::move(view), 0, len};
  }
  if (in.value<bool>()) {
    record->tenantStyle = std::make_unique<std::vector<uint8_t>>();
    in.vector(*record->tenantStyle);
  }
  record->values = in.value<decltype(record->values)>();
  record->extendedValuesDirty = true;
  if (peach_node_paint_state::hasAny(*record)) anyPaintStateWrittenRef() = true;
  if (!std::isnan(record->values[kSharedLayoutSlot])) anySharedLayoutSlotWrittenRef() = true;
  record->scalarBits = in.value<uint32_t>();
  if (in.value<bool>()) {
    auto& scalars = *(record->scalars = std::make_unique<SparseNodeScalars>());
    in.vector(scalars.numbers);
    scalars.texts.resize(in.value<uint32_t>());
    for (auto& text : scalars.texts) {
      text.column = in.value<int>();
      in.vector(text.units);
      text.address = double(reinterpret_cast<uintptr_t>(text.units.data()));
    }
    record->refreshScalarReadView();
  }
  record->parent = in.value<peach_node>();
  record->flags = in.value<uint32_t>() & ~kSwiftGeometryFlags;
  if (in.value<bool>())
    record->previousLayout = std::make_unique<std::array<double, 4>>(
        in.value<std::array<double, 4>>());
  if (in.value<bool>()) {
    auto& hook = *(record->hookPlacement = std::make_unique<HookPlacement>());
    hook.mask = in.value<unsigned>();
    hook.values = in.value<std::array<double, 5>>();
  }
  if (in.value<bool>())
    record->controllerLayout = std::make_unique<peach_layout_style::Authored>(
        in.value<peach_layout_style::Authored>());
  if (in.value<bool>()) {
    record->controllerAppearance = std::make_unique<ControllerAppearance>();
    in.vector(record->controllerAppearance->accessibility);
    std::vector<double> restoredGlass;
    in.vector(restoredGlass);
    if (!restoredGlass.empty())
      record->controllerAppearance->setGlass(restoredGlass.data(), restoredGlass.size());
  }
  record->clients = in.value<uint32_t>();
  record->tag = in.value<int32_t>();
  record->childrenRevision = in.value<double>();
  record->textChildren = in.value<uint32_t>();
  in.vector(record->children);
  in.vector(record->driveInputs);
  record->driveRevision = in.value<double>();
  record->stacking.read(in);
  record->props.read(in);
  if (in.value<bool>()) {
    record->authoredStyleWire = std::make_unique<PendingStyleWire>();
    record->authoredStyleWire->revision = in.value<uint32_t>();
    in.vector(record->authoredStyleWire->values);
  }
  if (in.value<bool>()) {
    record->styleWireBytes = std::make_unique<std::vector<uint8_t>>();
    in.vector(*record->styleWireBytes);
  }
  in.vector(record->scrollConfig);
  if (in.value<bool>()) {
    auto& state = *(record->scrollChrome = std::make_unique<peach::scroll::ChromeState>());
    if (in.value<bool>()) state.refresh_started = in.value<double>();
    state.hidden_started = in.value<bool>();
    state.hidden_input = in.value<double>();
    state.hidden = in.value<double>();
    state.indicatorRevision = in.value<double>();
    state.indicatorFrame = in.value<std::array<double, 4>>();
    if (in.value<bool>())
      state.visible_anchor = std::make_unique<peach::scroll::ControllerAnchor>(
          in.value<peach::scroll::ControllerAnchor>());
    if (in.value<bool>())
      state.edge = std::make_unique<peach::edge_effect::State>(in.value<peach::edge_effect::State>());
  }
  return record;
}

}  // namespace

Table::Table(const Hooks& hooks) : hooks_(hooks) { grow(1); }

Table::~Table() {
  for (NodeRecord* raw : recordPool_) delete raw;
  recordPool_.clear();
  if (hooks_.buffers) hooks_.buffers(hooks_.user, 0, nullptr, nullptr, nullptr, nullptr);
}

int Table::placeholderChild(int slot) {
  const auto childFlag = slots_[slot].record->flags & kGeneratedPlaceholder
      ? kGeneratedContent : kGeneratedPlaceholder;
  for (int child = integers(slot)[kFirstChild]; child >= 0;
       child = integers(child)[kNextSibling]) {
    const auto flags = slots_[child].record->flags;
    if (!(flags & kGeneratedRecord)) break;
    if (flags & childFlag) return child;
  }
  return -1;
}

void Table::setKind(peach_node node, int kind) {
  auto* authored = record(node);
  const auto name = kNodeKindNames[kind];
  const bool text = name == "text";
  if (text != bool(authored->flags & kTextHostRecord) && authored->parent) {
    auto* parent = record(authored->parent);
    if (std::find(parent->children.begin(), parent->children.end(), node) != parent->children.end()) {
      if (text) ++parent->textChildren;
      else --parent->textChildren;
    }
  }
  authored->values[kNodeKind] = kind;
  authored->flags = (authored->flags & ~(kPortalRecord | kTextHostRecord)) |
    (name == "portal-view" ? kPortalRecord : 0) | (text ? kTextHostRecord : 0);
}

double* Table::layoutMatrix(int slot, bool create) {
  auto& matrix = slots_[slot].layoutMatrix;
  if (!matrix && create) matrix = std::make_unique<std::array<double, kLayoutMatrixStride>>();
  return matrix ? matrix->data() : nullptr;
}

namespace {
bool anyMotionLanesWritten = false;
constexpr std::array<double, kF64Stride> kAdoptedDoubles = [] {
  std::array<double, kF64Stride> d{};
  d[kOpacity] = 1;
  d[kKindStamp] = d[kPaintInputStamp] = d[kBoundedVersion] = -1;
  d[kGlassMotionSpeed] = 240;
  d[kGlassMotionHoldMs] = 80;
  d[kGlassMotionDivisor] = 4;
  d[kShape] = d[kFillShape] = -1;
  d[kShadowOpacity] = 1;
  d[kMatrix] = d[kMatrix + 4] = d[kMatrix + 8] = 1;
  return d;
}();
}  // namespace

extern "C" void peach_scene_note_motion_lanes() {
  anyMotionLanesWritten = true;
}

void Table::clearLanes(int slot) {
  int32_t* ints = integers(slot);
  const int32_t prevFlags = ints[kFlags];
  const int32_t prevPaintKind = ints[kPaintKind];
  const int32_t prevPaintBits = ints[kPaintBits];
  const bool hadOps = ints[kOpCount] != 0;
  std::memset(ints, 0, kI32Stride * sizeof(int32_t));
  ints[kParent] = ints[kFirstChild] = ints[kNextSibling] = -1;
  double* d = doubles(slot);
  if (__builtin_expect(!hadOps && prevPaintKind == 0 &&
      (prevFlags & (kTransform | kTransformStyle | kPresentationLayerTransform |
                    kExtentTransform | kPresentedBox | kPresentationStyle)) == 0 &&
      d[kKindStamp] == -1 && d[kBoundedVersion] == -1 && !anyMotionLanesWritten, 1)) {
    std::memset(d, 0, kTransformOps * sizeof(double));
    d[kOpacity] = 1;
    d[kZIndex] = 0;
    d[kSelfGen] = 0;
    d[kSubGen] = 0;
    d[kBoundsGen] = 0;
    d[peach_scene::kZoomScale] = 0;
    d[kStickyHidden] = 0;
    d[kPaintInputStamp] = -1;
    d[kShadowOpacity] = 1;
    return;
  }
  if (!anyMotionLanesWritten) {
    if (hadOps) {
      std::memcpy(d, kAdoptedDoubles.data(), kGlassMotionSpeed * sizeof(double));
    } else {
      std::memset(d, 0, kTransformOps * sizeof(double));
      std::memcpy(d + kOpacity, kAdoptedDoubles.data() + kOpacity,
                  (kGlassMotionSpeed - kOpacity) * sizeof(double));
    }
    d[kShadowOpacity] = 1;
    if (prevPaintKind != 0 && (prevPaintBits & (kPaintFill | kPaintBorder)))
      std::memset(floats(slot), 0, kF32Stride * sizeof(float));
    return;
  }
  if (hadOps) {
    std::memcpy(d, kAdoptedDoubles.data(), kF64Stride * sizeof(double));
  } else {
    std::memset(d, 0, kTransformOps * sizeof(double));
    std::memcpy(d + kOpacity, kAdoptedDoubles.data() + kOpacity,
                (kF64Stride - kOpacity) * sizeof(double));
  }
  std::memset(floats(slot), 0, kF32Stride * sizeof(float));
}

bool Table::ensureFreeSlots(size_t count) {
  if (free_.size() >= count) return false;
  grow(count - free_.size());
  return true;
}

// every lane is initialized to capacity, so past a list screen's worth of slots growth
// adds a quarter, stepping to half past multi-tile canvas scale to curb realloc storms
constexpr size_t kQuarterGrowthSlots = 2048;
constexpr size_t kHalfGrowthSlots = 8192;
constexpr size_t kRecordPoolLimit = 512;

size_t Table::grownCapacity() const {
  const size_t from = slots_.size();
  if (from >= kHalfGrowthSlots) return from + from / 2;
  return from >= kQuarterGrowthSlots ? from + from / 4 : std::max<size_t>(64, from * 2);
}

bool Table::prepareFreeSlots(size_t count) {
  if (free_.size() >= count) return true;
  const auto to = grownCapacity();
  // allocate and initialize the lanes separately while the published slot count stays fixed.
  switch (growthStep_++) {
    case 0: slots_.reserve(to); readSlots_.reserve(to); break;
    case 1: integers_.reserve(to * kI32Stride); break;
    case 2: integers_.resize(to * kI32Stride); break;
    case 3: doubles_.reserve(to * kF64Stride); break;
    case 4: doubles_.resize(to * kF64Stride); break;
    case 5: floats_.reserve(to * kF32Stride); break;
    case 6: floats_.resize(to * kF32Stride); break;
    default: grow(0); return false;
  }
  publish();
  return false;
}

void Table::resizeSlots(size_t count) {
  slots_.resize(count);
  readSlots_.resize(count);
  // a single commit can retire every live slot.
  free_.reserve(count);
  recordPool_.reserve(std::min(count, kRecordPoolLimit));
}

void Table::grow(size_t needed) {
  growthStep_ = 0;
  const size_t from = slots_.size();
  const bool large = from >= kQuarterGrowthSlots;
  const size_t to = from + std::max(needed, grownCapacity() - from);
  if (large) {
    // reserve explicitly so vector growth doesn't double the backing storage
    slots_.reserve(to);
    stageOf_.reserve(to);
    parents_.reserve(to);
    previousSiblings_.reserve(to);
    lastChild_.reserve(to);
    integers_.reserve(to * kI32Stride);
    doubles_.reserve(to * kF64Stride);
    floats_.reserve(to * kF32Stride);
  }
  resizeSlots(to);
  stageOf_.resize(to, -1);
  parents_.resize(to, -1);
  previousSiblings_.resize(to, -1);
  lastChild_.resize(to, -1);
  integers_.resize(to * kI32Stride);
  doubles_.resize(to * kF64Stride);
  floats_.resize(to * kF32Stride);
  const size_t existing = free_.size();
  for (size_t slot = to; slot-- > from;) {
    auto* topology = integers(static_cast<int>(slot));
    topology[kParent] = topology[kFirstChild] = topology[kNextSibling] = -1;
    std::memcpy(doubles(static_cast<int>(slot)) + kOpacity, kAdoptedDoubles.data() + kOpacity,
                (kF64Stride - kOpacity) * sizeof(double));
    free_.push_back(static_cast<int32_t>(slot));
  }
  if (existing) std::rotate(free_.begin(), free_.begin() + existing, free_.end());
  publish();
}

void Table::publish() {
  if (hooks_.buffers)
    hooks_.buffers(hooks_.user, slots_.size(), integers_.data(), doubles_.data(), floats_.data(),
                   readSlots_.data());
}

int Table::allocateLive(peach_node_kind kind, peach_surface surface) {
  const int slot = allocate(kind, surface);
  slots_[slot].state = State::live;
  ++liveness_;
  if (hooks_.adopt) hooks_.adopt(hooks_.user, slot);
  return slot;
}

void Table::setScreenCard(peach_node node, bool presented) {
  const auto held = std::find(screenCards_.begin(), screenCards_.end(), node);
  if (presented) {
    if (held == screenCards_.end()) screenCards_.push_back(node);
  } else if (held != screenCards_.end()) {
    screenCards_.erase(held);
    if (screenCards_.empty()) std::vector<peach_node>().swap(screenCards_);
  }
}

int Table::coveringScreenCard(peach_node root) {
  if (resolve(root) < 0) return -1;
  int presented = -1;
  std::vector<size_t> top;
  std::vector<size_t> path;
  for (const auto node : screenCards_) {
    path.clear();
    auto current = node;
    while (current != root && resolve(current) >= 0) {
      const auto parent = record(current)->parent;
      if (resolve(parent) < 0) break;
      const auto& children = record(parent)->children;
      const auto found = std::find(children.begin(), children.end(), current);
      if (found == children.end()) break;
      path.push_back(found - children.begin());
      current = parent;
    }
    if (current == root && (presented < 0 ||
        std::lexicographical_compare(top.rbegin(), top.rend(), path.rbegin(), path.rend()))) {
      presented = resolve(node);
      top.swap(path);
    }
  }
  return presented;
}

int32_t Table::nextAuthoredTag() const {
  return lastAuthoredTag_ == std::numeric_limits<int32_t>::max() ? 0 : lastAuthoredTag_ + 1;
}

int32_t Table::reserveAuthoredTag() {
  const auto tag = nextAuthoredTag();
  if (tag) lastAuthoredTag_ = tag;
  return tag;
}

void Table::setAuthoredTagFloor(int32_t floor) {
  if (lastAuthoredTag_ < floor) lastAuthoredTag_ = floor;
}

int Table::authoredSlot(int32_t tag) const {
  const auto found = authoredTags_.find(tag);
  return found == authoredTags_.end() ? -1 : resolve(found->second);
}

void Table::nameAuthoredClient(peach_node node, int32_t tag) {
  auto* entry = record(node);
  entry->clients = 1;
  entry->tag = tag;
  integers(resolve(node))[kTag] = tag;
  authoredTags_.emplace(tag, node);
  lastAuthoredTag_ = std::max(lastAuthoredTag_, tag);
}

void Table::setParent(peach_node node, peach_node parent) {
  auto& entry=*record(node);
  const bool moved=entry.parent!=parent;
  entry.parent=parent;
  entry.flags|=kAuthoredParent;
  if (moved && !(entry.flags&kFragmentRecord)) {
    ++clocks[1];
    frameChanged(node);
  }
  if (moved && hooks_.parentChanged) hooks_.parentChanged(hooks_.user, node);
}

std::vector<peach_node> Table::orphanedNodes() {
  std::vector<peach_node> nodes;
  for (size_t slot=0;slot<slots_.size();++slot) {
    if (slots_[slot].state!=State::live || !slots_[slot].record ||
        !slots_[slot].record->clients || integers(slot)[kTag]<0) continue;
    const auto node=handle(slot);
    auto top=node;
    while (resolve(top)>=0 && record(top)->parent) top=record(top)->parent;
    if (resolve(top)<0 || record(top)->flags&kFragmentRecord ||
        kNodeKindNames[int(record(top)->values[kNodeKind])]!="root") nodes.push_back(node);
  }
  return nodes;
}

void Table::visitRecords(void (*visit)(peach_node)) {
  for (size_t slot=0;slot<slots_.size();++slot) if (slots_[slot].record) visit(handle(slot));
}

peach::scroll::ChromeState* Table::scrollChrome(peach_node node, bool create) {
  const int slot = resolve(node);
  if (slot < 0) return nullptr;
  auto& state = slots_[slot].record->scrollChrome;
  if (!state && create) state = std::make_unique<peach::scroll::ChromeState>();
  return state.get();
}

Table::WireBatch::WireBatch(Table& table) : table_(table) {
  if (++table_.wireBatchDepth_ == 1) {
    table_.wireBatchRevision_ = 0;
    table_.styleBatchEpoch_ = 0;
  }
}

Table::WireBatch::~WireBatch() {
  --table_.wireBatchDepth_;
}

double Table::nextWireRevision() {
  if (!wireBatchDepth_) return ++clocks[2];
  // text and other writers can advance the wire clock during the batch.
  if (!wireBatchRevision_ || wireBatchRevision_ != clocks[2]) wireBatchRevision_ = ++clocks[2];
  return wireBatchRevision_;
}

void Table::markWire(peach_node node, double revision, bool content, bool shape) {
  NodeRecord* entry = record(node);
  if (!entry) return;
  entry->values[kWireRevision] = revision;
  if (entry->flags & kFragmentRecord) {
    if (entry->values[kWireSubtreeRevision] < revision)
      entry->values[kWireSubtreeRevision] = revision;
    if (content && entry->values[kWireContentRevision] < revision)
      entry->values[kWireContentRevision] = revision;
    entry = record(entry->parent);
  }
  for (; entry; entry = record(entry->parent)) {
    const bool needSub = entry->values[kWireSubtreeRevision] < revision;
    const bool needContent = content && entry->values[kWireContentRevision] < revision;
    const bool needShape = shape && entry->values[kWireShapeRevision] < revision;
    if (!needSub && !needContent && !needShape) break;
    if (needSub) entry->values[kWireSubtreeRevision] = revision;
    if (needContent) entry->values[kWireContentRevision] = revision;
    if (needShape) entry->values[kWireShapeRevision] = revision;
  }
}

void Table::markStyle(peach_node node) {
  NodeRecord* entry = record(node);
  if (!entry) return;
  entry->styleWireBytes.reset();
  ++entry->values[kStyleEpoch];
  double epoch;
  if (wireBatchDepth_) {
    if (!styleBatchEpoch_) styleBatchEpoch_ = ++styleEpochClock_;
    epoch = styleBatchEpoch_;
  } else {
    epoch = ++styleEpochClock_;
  }
  for (; entry && entry->values[kSubtreeStyleEpoch] < epoch; entry = record(entry->parent))
    entry->values[kSubtreeStyleEpoch] = epoch;
}

void Table::markFrame(peach_node node, double epoch) {
  for (NodeRecord* entry = record(node);
       entry && entry->values[kSubtreeFrameEpoch] != epoch; entry = record(entry->parent))
    entry->values[kSubtreeFrameEpoch] = epoch;
}

void Table::markFrameSlot(int slot, double epoch) {
  for (int s = slot; s >= 0;) {
    auto* entry = slots_[s].record.get();
    if (!entry || entry->values[kSubtreeFrameEpoch] == epoch) break;
    entry->values[kSubtreeFrameEpoch] = epoch;
    s = (entry->flags & kAuthoredParent) ? resolve(entry->parent) : parents_[s];
  }
}

void Table::frameChanged(peach_node node) {
  auto* entry = record(node);
  if (!entry) return;
  entry->write(kFrameRevision, ++clocks[5]);
  markFrame(node, clocks[7]);
  if (hooks_.frameChanged) hooks_.frameChanged(hooks_.user, node, entry->flags);
}

double Table::ancestorFrameRevision(peach_node node) {
  NodeRecord* entry = record(node);
  if (!entry) return 0;
  double revision = entry->values[kFrameRevision];
  while ((entry = record(entry->parent))) {
    revision = std::max(revision, entry->values[kFrameRevision]);
    if (entry->flags & kPortalRecord) break;
  }
  return revision;
}

bool Table::within(peach_node node, peach_node ancestor) {
  for (; const auto* entry = record(node); node = entry->parent)
    if (node == ancestor) return true;
  return false;
}

int Table::editChildren(peach_node parent, peach_node child, peach_node before, int op) {
  NodeRecord& entry = *record(parent);
  auto& children = entry.children;
  if (op == 3) {
    children.clear();
    ++entry.childrenRevision;
    entry.textChildren = 0;
    if (hooks_.authoredChildren) hooks_.authoredChildren(hooks_.user, parent);
    return -1;
  }
  auto at = std::find(children.begin(), children.end(), op == 0 ? before : child);
  if (op != 0 && at == children.end()) return -2;
  int previous = -1;
  for (auto prior = at; prior != children.begin() && previous < 0;)
    previous = resolve(*--prior);
  if (op == 2) return previous;
  const NodeRecord* item = record(child);
  const bool text = item && item->flags & kTextHostRecord;
  if (op == 0) {
    children.insert(at, child);
    entry.textChildren += text;
  } else {
    children.erase(at);
    entry.textChildren -= text;
  }
  ++entry.childrenRevision;
  if (hooks_.authoredChildren) hooks_.authoredChildren(hooks_.user, parent);
  return previous;
}

void Table::snapshot(SnapshotWriter& out) const {
  out.value(clocks);
  out.value(treeChangedAt);
  out.value(geometryEpoch);
  out.value(lastQuietReader);
  out.value(uint32_t(quietReaders.size()));
  for (const auto& [handle, reader] : quietReaders) {
    out.value(handle);
    out.value(reader.seenAt);
    out.vector(reader.roots);
  }
  out.value(lastAuthoredTag_);
  out.vector(screenCards_);
  out.value(static_cast<uint32_t>(slots_.size()));
  for (const Slot& slot : slots_) {
    out.value(slot.generation);
    out.value(slot.state);
    out.value(slot.kind);
    out.value(slot.surface);
    out.value(bool(slot.record));
    if (slot.record) writeRecord(out, *slot.record);
    out.value(bool(slot.layoutMatrix));
    if (slot.layoutMatrix) out.value(*slot.layoutMatrix);
  }
  size_t next = slots_.size();
  while (next && slots_[next - 1].state == State::free && slots_[next - 1].generation == 1)
    --next;
  std::vector<int32_t> free, parents(slots_.size(), -1);
  for (size_t slot = slots_.size(); slot-- > next;) free.push_back(static_cast<int32_t>(slot));
  for (size_t slot = 0; slot < next; ++slot) {
    if (slots_[slot].state == State::free && slots_[slot].generation)
      free.push_back(static_cast<int32_t>(slot));
    parents[slot] = integers_[slot * kI32Stride + kParent];
  }
  out.vector(free);
  out.vector(parents);
  out.range(std::span<const int32_t>(integers_).first(slots_.size() * kI32Stride));
  out.range(std::span<const double>(doubles_).first(slots_.size() * kF64Stride));
  out.range(std::span<const float>(floats_).first(slots_.size() * kF32Stride));
  out.value(bool(imports_));
  if (imports_) imports_->snapshot(out);
  out.value(bool(publisher_));
  if (publisher_) publisher_->snapshot(out);
}

void Table::restore(SnapshotReader& in) {
  growthStep_ = 0;
  wireBatchDepth_ = 0;
  wireBatchRevision_ = 0;
  styleEpochClock_ = 0;
  styleBatchEpoch_ = 0;
  hasGeneratedRecords_ = false;
  clocks = in.value<decltype(clocks)>();
  treeChangedAt = in.value<double>();
  geometryEpoch = in.value<uint64_t>();
  lastQuietReader = in.value<uint32_t>();
  quietReaders.clear();
  for (uint32_t remaining = in.value<uint32_t>(); remaining; --remaining) {
    const auto handle = in.value<uint32_t>();
    auto& reader = quietReaders[handle];
    reader.seenAt = in.value<double>();
    in.vector(reader.roots);
  }
  lastAuthoredTag_ = in.value<int32_t>();
  in.vector(screenCards_);
  authoredTags_.clear();
  slots_.clear();
  readSlots_.clear();
  resizeSlots(in.value<uint32_t>());
  for (Slot& slot : slots_) {
    slot.generation = in.value<uint32_t>();
    slot.state = in.value<State>();
    slot.kind = in.value<peach_node_kind>();
    slot.surface = in.value<peach_surface>();
    if (in.value<bool>()) {
      slot.record = readRecord(in);
      if (slot.record->flags & kGeneratedRecord) hasGeneratedRecords_ = true;
      if (slot.record->values[kSubtreeStyleEpoch] > styleEpochClock_)
        styleEpochClock_ = slot.record->values[kSubtreeStyleEpoch];
    }
    if (in.value<bool>())
      slot.layoutMatrix = std::make_unique<std::array<double, kLayoutMatrixStride>>(
          in.value<std::array<double, kLayoutMatrixStride>>());
  }
  for (size_t at = 0; at < slots_.size(); ++at) {
    const auto& entry = slots_[at];
    if (entry.record) readSlots_[at] = {entry.generation, entry.record.get()};
    if (entry.state == State::live && entry.record && entry.record->clients && !entry.record->origin)
      authoredTags_.emplace(entry.record->tag, handle(at));
  }
  in.vector(free_);
  in.vector(parents_);
  in.vector(integers_);
  in.vector(doubles_);
  in.vector(floats_);
  previousSiblings_.assign(slots_.size(), -1);
  lastChild_.assign(slots_.size(), -1);
  for (const int32_t slot : free_)
    if (slots_[slot].generation == 1) clearLanes(slot);
  for (size_t slot = 0; slot < slots_.size(); ++slot) {
    if (const int next = integers(slot)[kNextSibling]; next >= 0)
      previousSiblings_[next] = static_cast<int32_t>(slot);
    else if (slots_[slot].state != State::free && parents_[slot] >= 0)
      lastChild_[parents_[slot]] = static_cast<int32_t>(slot);
  }
  imports_.reset();
  if (in.value<bool>()) imports().restore(in);
  publisher_.reset();
  if (in.value<bool>()) publisher().restore(in);
  stageOf_.assign(slots_.size(), -1);
  stages_.clear();
  publish();
}

int Table::allocate(peach_node_kind kind, peach_surface surface) {
  if (free_.empty()) grow(1);
  const int slot = free_.back();
  free_.pop_back();
  auto& entry = slots_[slot];
  // growth and snapshot restore initialize generation one rows.
  if (entry.generation != 1) clearLanes(slot);
  entry.state = State::speculative;
  entry.kind = kind;
  entry.surface = surface;
  if (!recordPool_.empty()) {
    NodeRecord* raw = recordPool_.back();
    recordPool_.pop_back();
    entry.record.reset(raw);
  } else {
    entry.record = std::make_unique<NodeRecord>();
  }
  readSlots_[slot] = {entry.generation, entry.record.get()};
  return slot;
}

void Table::retire(int slot, bool live, bool clearOverflowClip, bool dropRecord,
                   bool notifyImports, bool notifyInputObserver) {
  ++liveness_;
  if (imports_) {
    if (notifyImports && !imports_->bulkRetiring()) {
      imports_->retired(handle(slot));
    } else if (notifyInputObserver && importedInputPropsObserver.retire &&
               (!importedInputPropsObserver.hasAny || importedInputPropsObserver.hasAny())) {
      importedInputPropsObserver.retire(handle(slot));
    }
  }
  if (hooks_.retire) hooks_.retire(hooks_.user, slot, live);
  if (clearOverflowClip) setOverflowClipStyle(slot, {});
  Slot& entry = slots_[slot];
  const uint32_t generation = entry.generation + 1;
  if (entry.record) {
    if (entry.record->clients && !entry.record->origin) {
      setScreenCard(handle(slot), false);
      authoredTags_.erase(entry.record->tag);
      if (authoredTags_.bucket_count() > std::max<size_t>(64, authoredTags_.size() * 4))
        authoredTags_.rehash(authoredTags_.size() * 2);
    }
    if (entry.record->scrollController) {
      entry.record->scrollController->retire();
      entry.record->scrollController.reset();
    }
    if (entry.record->scrollChrome) entry.record->scrollChrome.reset();
    if (entry.record->hit) recycleHitRecord(entry.record->hit);
  }
  readSlots_[slot] = {};
  if (dropRecord && hooks_.dropRecord) hooks_.dropRecord(hooks_.user, handle(slot));
  if (entry.record && recordPool_.size() < kRecordPoolLimit) {
    NodeRecord* recycled = entry.record.release();
    recycled->resetForReuse(true);
    recordPool_.push_back(recycled);
  }
  if (entry.record) entry.record.reset();
  if (entry.layoutMatrix) entry.layoutMatrix.reset();
  entry.state = State::free;
  entry.kind = PEACH_NODE_BOX;
  entry.surface = 0;
  entry.generation = generation < PEACH_HANDLE_GENERATIONS ? generation : 0;
  int32_t* ints = integers(slot);
  ints[kParent] = ints[kFirstChild] = ints[kNextSibling] = -1;
  parents_[slot] = previousSiblings_[slot] = lastChild_[slot] = -1;
  if (entry.generation) free_.push_back(slot);
}

void Table::releaseSurface(peach_surface surface) {
  std::vector<int32_t> owned;
  for (size_t slot = 0; slot < slots_.size(); ++slot)
    if (slots_[slot].state != State::free && slots_[slot].surface == surface)
      owned.push_back(static_cast<int32_t>(slot));
  // children leave their orders before their parents retire
  for (const int32_t slot : owned) {
    if (slots_[slot].state == State::live && integers(slot)[kFirstChild] >= 0 &&
        hooks_.children)
      hooks_.children(hooks_.user, slot, nullptr, 0);
  }
  if (hooks_.retireBatch && owned.size() > 1)
    hooks_.retireBatch(hooks_.user, true, owned.data(), owned.size());
  for (const int32_t slot : owned) retire(slot, slots_[slot].state == State::live);
  if (hooks_.retireBatch && owned.size() > 1)
    hooks_.retireBatch(hooks_.user, false, owned.data(), owned.size());
}

peach_status Table::retireBulk(std::vector<int32_t> retireList, peach_surface surface,
                               bool* hadScrollSlots) {
  if (retireList.empty()) return PEACH_OK;
  size_t explicitCount = 0;
  bool anyNonImported = false;
  size_t totalRetiredChildren = 0;
  bool canSkipChildWalk = !hasGeneratedRecords_;
  for (size_t i = 0; i < retireList.size(); ++i) {
    const int32_t slot = retireList[i];
    if (slot < 0 || static_cast<size_t>(slot) >= slots_.size() ||
        slots_[slot].state == State::free)
      continue;
    if (slots_[slot].surface != surface) {
      for (size_t j = 0; j < explicitCount; ++j) stageOf_[retireList[j]] = -1;
      refuse(peach_trace::kOtherSurface, i, static_cast<int32_t>(Txn::Op::release), handle(slot),
             PEACH_NODE_NONE, PEACH_NODE_NONE, surface);
      return PEACH_E_INVALID;
    }
    if (stageOf_[slot] == 1) continue;
    stageOf_[slot] = 1;
    const NodeRecord* rec = slots_[slot].record.get();
    if (!rec || !rec->origin) anyNonImported = true;
    if (hadScrollSlots && !*hadScrollSlots &&
        __builtin_expect(rec && rec->extendedValuesDirty, 0) &&
        rec->values[kScrollSlotBase] > 0)
      *hadScrollSlots = true;
    if (canSkipChildWalk) {
      if (!rec || (rec->flags & kAuthoredChildren)) canSkipChildWalk = false;
      else totalRetiredChildren += rec->children.size();
    }
    retireList[explicitCount++] = slot;
  }
  retireList.resize(explicitCount);
  if (peach_trace::on(peach_trace::kTxn) && explicitCount) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kTxn, peach_trace::kCommit);
    record.i[0] = static_cast<int32_t>(explicitCount);
    record.i[1] = 0;
    record.i[2] = 0;
    record.i[3] = -1;
    record.i[7] = static_cast<int32_t>(surface);
    for (size_t i = 0; i < explicitCount; ++i) {
      const peach_node node = handle(retireList[i]);
      peach_trace::Record& op = peach_trace::push(peach_trace::kTxn, peach_trace::kRelease);
      const int32_t values[8] = {
          static_cast<int32_t>(Txn::Op::release), slotOf(node), generationOf(node),
          slotOf(PEACH_NODE_NONE), 0, slotOf(PEACH_NODE_NONE), 0, static_cast<int32_t>(surface)};
      std::copy(values, values + 8, op.i);
    }
  }
  if (hasGeneratedRecords_) {
    for (size_t idx = 0; idx < retireList.size(); ++idx) {
      for (int child = integers(retireList[idx])[kFirstChild]; child >= 0;
           child = integers(child)[kNextSibling]) {
        if ((slots_[child].record->flags & kGeneratedRecord) && stageOf_[child] != 1) {
          stageOf_[child] = 1;
          if (!slots_[child].record || !slots_[child].record->origin) anyNonImported = true;
          retireList.push_back(child);
        }
      }
    }
  }
  std::vector<int32_t> changedParents;
  size_t retiredInternalEdges = 0;
  for (const int32_t slot : retireList) {
    const int parent = parents_[slot];
    if (parent >= 0) {
      if (stageOf_[parent] == 1) {
        ++retiredInternalEdges;
      } else {
        const int prev = previousSiblings_[slot];
        const int next = integers(slot)[kNextSibling];
        if (prev >= 0) integers(prev)[kNextSibling] = next;
        else integers(parent)[kFirstChild] = next;
        if (next >= 0) previousSiblings_[next] = prev;
        else lastChild_[parent] = prev;
        integers(slot)[kParent] = parents_[slot] = -1;
        integers(slot)[kNextSibling] = previousSiblings_[slot] = -1;
        if (stageOf_[parent] != -2) {
          stageOf_[parent] = -2;
          changedParents.push_back(parent);
        }
      }
    }
  }
  if (!canSkipChildWalk || totalRetiredChildren != retiredInternalEdges) {
    for (const int32_t slot : retireList) {
      for (int child = integers(slot)[kFirstChild]; child >= 0;) {
        const int next = integers(child)[kNextSibling];
        if (stageOf_[child] != 1) {
          integers(child)[kParent] = parents_[child] = -1;
          integers(child)[kNextSibling] = previousSiblings_[child] = -1;
          NodeRecord* rec = slots_[child].record.get();
          if (rec && !(rec->flags & kAuthoredParent) && rec->parent != PEACH_NODE_NONE) {
            rec->parent = PEACH_NODE_NONE;
            if ((rec->flags & kSwiftGeometrySource) && hooks_.parentChanged)
              hooks_.parentChanged(hooks_.user, handle(child));
          }
        }
        child = next;
      }
    }
  }
  for (const int32_t slot : retireList) stageOf_[slot] = -1;
  for (const int32_t parent : changedParents) stageOf_[parent] = -1;
  for (const int32_t parent : changedParents) {
    if (slots_[parent].state != State::live) continue;
    NodeRecord& record = *slots_[parent].record;
    order_.clear();
    for (int child = integers(parent)[kFirstChild]; child >= 0;
         child = integers(child)[kNextSibling])
      order_.push_back(child);
    if (!(record.flags & kAuthoredChildren)) {
      auto& children = childrenScratch_;
      children.clear();
      int textChildren = 0;
      for (const int child : order_) {
        const uint32_t childFlags = slots_[child].record->flags;
        if (childFlags & kGeneratedRecord) continue;
        children.push_back(handle(child));
        textChildren += bool(childFlags & kTextHostRecord);
      }
      if (children != record.children) {
        record.children.assign(children.begin(), children.end());
        record.textChildren = textChildren;
        ++record.childrenRevision;
        if (hooks_.authoredChildren) hooks_.authoredChildren(hooks_.user, handle(parent));
      }
    }
    if (hooks_.children) hooks_.children(hooks_.user, parent, order_.data(), order_.size());
  }
  if (hooks_.children && anyNonImported) {
    for (const int32_t slot : retireList) {
      if (slots_[slot].state == State::live && integers(slot)[kFirstChild] >= 0 &&
          (!slots_[slot].record || !slots_[slot].record->origin))
        hooks_.children(hooks_.user, slot, nullptr, 0);
    }
  }
  ++peach::diagnostics::tenant[kNodeTransactionsApplied];
  peach::diagnostics::tenant[kNodeSlotsStaged] += retireList.size();
  if (hooks_.retireBatch && retireList.size() > 1)
    hooks_.retireBatch(hooks_.user, true, retireList.data(), retireList.size());
  const bool clearOverflowClip = peach_scene::hasAnyOverflowClipStyle();
  const bool dropRecord = hooks_.dropRecord && peach_node_author::hasAny();
  const bool bulkRetiring = imports_ && imports_->bulkRetiring();
  const bool notifyImports = imports_ && !bulkRetiring;
  const bool notifyInputObserver = bulkRetiring && importedInputPropsObserver.retire &&
      (!importedInputPropsObserver.hasAny || importedInputPropsObserver.hasAny());
  const bool canBulkRetire = !anyNonImported && !notifyImports && hooks_.retireSlotsBulk &&
      retireList.size() > 1;
  bool usedBulkRetire = false;
  if (canBulkRetire) {
    constexpr size_t kRetireChunk = 256;
    const size_t total = retireList.size();
    const size_t firstChunk = std::min(total, kRetireChunk);
    if (hooks_.retireSlotsBulk(hooks_.user, retireList.data(), firstChunk)) {
      usedBulkRetire = true;
      liveness_ += total;
      Slot* const slotsData = slots_.data();
      NodeRecordReadSlot* const readData = readSlots_.data();
      int32_t* const intsData = integers_.data();
      int32_t* const parentsData = parents_.data();
      int32_t* const prevSibsData = previousSiblings_.data();
      int32_t* const lastChildData = lastChild_.data();
      for (size_t off = 0; off < total; off += kRetireChunk) {
        const size_t len = std::min(kRetireChunk, total - off);
        const int32_t* chunk = retireList.data() + off;
        if (off > 0) hooks_.retireSlotsBulk(hooks_.user, chunk, len);
        if (__builtin_expect(notifyInputObserver, 0)) {
          for (size_t i = 0; i < len; ++i)
            importedInputPropsObserver.retire(handle(chunk[i]));
        }
        if (__builtin_expect(clearOverflowClip, 0)) {
          for (size_t i = 0; i < len; ++i) setOverflowClipStyle(chunk[i], {});
        }
        if (__builtin_expect(dropRecord, 0)) {
          for (size_t i = 0; i < len; ++i) hooks_.dropRecord(hooks_.user, handle(chunk[i]));
        }
        for (size_t i = 0; i < len; ++i) {
          const int32_t slot = chunk[i];
          Slot& entry = slotsData[slot];
          if (entry.state == State::free) continue;
          const uint32_t generation = entry.generation + 1;
          if (entry.record) {
            NodeRecord* rec = entry.record.get();
            if (__builtin_expect(rec->scrollController != nullptr, 0)) {
              rec->scrollController->retire();
              rec->scrollController.reset();
            }
            if (__builtin_expect(rec->scrollChrome != nullptr, 0)) rec->scrollChrome.reset();
            if (rec->hit) recycleHitRecord(rec->hit);
            if (recordPool_.size() < kRecordPoolLimit) {
              entry.record.release();
              rec->resetForReuse(true);
              recordPool_.push_back(rec);
            } else {
              entry.record.reset();
            }
          }
          readData[slot] = {};
          if (__builtin_expect(entry.layoutMatrix != nullptr, 0)) entry.layoutMatrix.reset();
          entry.state = State::free;
          entry.kind = PEACH_NODE_BOX;
          entry.surface = 0;
          entry.generation = generation < PEACH_HANDLE_GENERATIONS ? generation : 0;
          int32_t* ints = intsData + slot * kI32Stride;
          ints[kParent] = ints[kFirstChild] = ints[kNextSibling] = -1;
          parentsData[slot] = prevSibsData[slot] = lastChildData[slot] = -1;
          if (entry.generation) free_.push_back(slot);
        }
      }
    }
  }
  if (!usedBulkRetire) {
    for (const int32_t slot : retireList)
      if (slots_[slot].state != State::free)
        retire(slot, slots_[slot].state == State::live, clearOverflowClip, dropRecord,
               notifyImports, notifyInputObserver);
  }
  if (hooks_.retireBatch && retireList.size() > 1)
    hooks_.retireBatch(hooks_.user, false, retireList.data(), retireList.size());
  return PEACH_OK;
}

int Table::stageIndex(int slot) {
  int idx = stageOf_[slot];
  if (idx < 0) {
    idx = static_cast<int>(stages_.size());
    stageOf_[slot] = idx;
    const int32_t* i = integers(slot);
    stages_.push_back({slot, parents_[slot], i[kFirstChild], lastChild_[slot], i[kNextSibling],
                       previousSiblings_[slot], slots_[slot].state != State::free, false});
  }
  return idx;
}

Table::Stage& Table::stage(int slot) {
  return stages_[stageIndex(slot)];
}

void Table::detach(int slot) {
  const Stage snap = stage(slot);
  if (snap.parent >= 0) {
    if (snap.previous >= 0) stage(snap.previous).next = snap.next;
    else stage(snap.parent).first = snap.next;
    if (snap.next >= 0) stage(snap.next).previous = snap.previous;
    else stage(snap.parent).last = snap.previous;
    stage(snap.parent).changed = true;
  }
  Stage& node = stage(slot);
  node.parent = node.next = node.previous = -1;
}

void Table::detachChildren(int parentSlot) {
  for (int child = stage(parentSlot).first; child >= 0;) {
    const int childIdx = stageIndex(child);
    const int next = stages_[childIdx].next;
    stages_[childIdx].parent = stages_[childIdx].next = stages_[childIdx].previous = -1;
    if (slots_[child].record->flags & kGeneratedRecord) {
      detachChildren(child);
      stages_[childIdx].live = false;
    }
    child = next;
  }
  Stage& ref = stage(parentSlot);
  ref.changed |= ref.first >= 0;
  ref.first = ref.last = -1;
}

bool Table::liveAfter(int slot) {
  return stageOf_[slot] >= 0 ? stages_[stageOf_[slot]].live : slots_[slot].state != State::free;
}

void Table::resetStages() {
  for (const Stage& node : stages_) stageOf_[node.slot] = -1;
  stages_.clear();
}

peach_status Txn::resolve(peach_node node, int* slot) const {
  *slot = table_.resolve(node);
  if (*slot < 0) return PEACH_E_STALE_HANDLE;
  return table_.slots_[*slot].surface == surface_ ? PEACH_OK : PEACH_E_INVALID;
}

peach_status Txn::refused(peach_status status, Op op, peach_node node, peach_node parent,
                          peach_node sibling) const {
  if (status != PEACH_OK)
    refuse(status == PEACH_E_STALE_HANDLE ? peach_trace::kStaleHandle : peach_trace::kOtherSurface,
           commands_.size(), static_cast<int32_t>(op), node, parent, sibling, surface_);
  return status;
}

// a transaction that reserves again, as a streamed commit does per chunk, grows
// the table for as many slots as it has reserved in all, so the table regrows a
// few times per commit rather than once per chunk
void Txn::reserve(size_t count) {
  reserved_ += count;
  if (table_.free_.size() < count) table_.ensureFreeSlots(std::max(count, reserved_));
}

peach_status Txn::create(peach_node_kind kind, peach_node* out) {
  if (!out || kind < PEACH_NODE_BOX || kind > PEACH_NODE_VECTOR) {
    refuse(peach_trace::kBadKind, commands_.size(), -1, PEACH_NODE_NONE, PEACH_NODE_NONE,
           PEACH_NODE_NONE, surface_);
    return PEACH_E_INVALID;
  }
  const int slot = table_.allocate(kind, surface_);
  created_.push_back(slot);
  *out = table_.handle(slot);
  return PEACH_OK;
}

void Txn::createFreshBatch(const uint8_t* kinds, size_t count, peach_node* outHandles) {
  if (!count) return;
  table_.ensureFreeSlots(count);
  const size_t base = created_.size();
  created_.resize(base + count);
  int32_t* const createdDst = created_.data() + base;
  Slot* const slotsData = table_.slots_.data();
  NodeRecordReadSlot* const readData = table_.readSlots_.data();
  int32_t* const freeData = table_.free_.data();
  size_t freeEnd = table_.free_.size();
  NodeRecord** const poolData = table_.recordPool_.data();
  size_t poolEnd = table_.recordPool_.size();
  for (size_t i = 0; i < count; ++i) {
    const int32_t slot = freeData[--freeEnd];
    Slot& entry = slotsData[slot];
    if (entry.generation != 1) table_.clearLanes(slot);
    entry.state = State::speculative;
    entry.kind = static_cast<peach_node_kind>(kinds[i]);
    entry.surface = surface_;
    NodeRecord* raw = poolEnd ? poolData[--poolEnd] : new NodeRecord();
    entry.record.reset(raw);
    readData[slot] = {entry.generation, raw};
    createdDst[i] = slot;
    outHandles[i] = (uint64_t(entry.generation) << 32) | uint32_t(slot);
  }
  table_.free_.resize(freeEnd);
  table_.recordPool_.resize(poolEnd);
}

peach_status Txn::createGenerated(peach_node_kind kind, RecordFlags position, peach_node* out) {
  const auto status = create(kind, out);
  if (status == PEACH_OK) {
    table_.record(*out)->flags |= position;
    table_.hasGeneratedRecords_ = true;
  }
  return status;
}

peach_status Txn::insert(peach_node parent, peach_node child, peach_node before) {
  int slot;
  peach_status status = resolve(parent, &slot);
  if (status == PEACH_OK) status = resolve(child, &slot);
  if (status == PEACH_OK && before != PEACH_NODE_NONE) status = resolve(before, &slot);
  if (status != PEACH_OK) return refused(status, Op::insert, child, parent, before);
  commands_.push_back({Op::insert, child, parent, before});
  return PEACH_OK;
}

peach_status Txn::insertAfter(peach_node parent, peach_node child, peach_node previous) {
  int slot;
  peach_status status = resolve(parent, &slot);
  if (status == PEACH_OK) status = resolve(child, &slot);
  if (status == PEACH_OK && previous != PEACH_NODE_NONE) status = resolve(previous, &slot);
  if (status == PEACH_OK) commands_.push_back({Op::insertAfter, child, parent, previous});
  return refused(status, Op::insertAfter, child, parent, previous);
}

peach_status Txn::insertAfterVerified(peach_node parent, peach_node child, peach_node previous) {
  commands_.push_back({Op::insertAfter, child, parent, previous});
  return PEACH_OK;
}

peach_status Txn::removeAfter(peach_node child, peach_node previous) {
  int slot;
  peach_status status = resolve(child, &slot);
  if (status == PEACH_OK && previous != PEACH_NODE_NONE) status = resolve(previous, &slot);
  if (status == PEACH_OK) commands_.push_back({Op::removeAfter, child, 0, previous});
  return refused(status, Op::removeAfter, child, PEACH_NODE_NONE, previous);
}

peach_status Txn::remove(peach_node child) {
  int slot;
  const peach_status status = resolve(child, &slot);
  if (status == PEACH_OK) commands_.push_back({Op::remove, child, 0, 0});
  return refused(status, Op::remove, child, PEACH_NODE_NONE, PEACH_NODE_NONE);
}

peach_status Txn::release(peach_node node) {
  int slot;
  const peach_status status = resolve(node, &slot);
  if (status == PEACH_OK) commands_.push_back({Op::release, node, 0, 0});
  return refused(status, Op::release, node, PEACH_NODE_NONE, PEACH_NODE_NONE);
}

peach_status Txn::apply(const peach_command* commands, size_t count) {
  if (!commands && count) return PEACH_E_INVALID;
  for (size_t index = 0; index < count; ++index) {
    const peach_command& command = commands[index];
    failed_ = commands_.size();
    const peach_status status =
        command.op == PEACH_COMMAND_INSERT_AFTER
            ? insertAfter(command.parent, command.node, command.sibling)
        : command.op == PEACH_COMMAND_REMOVE_AFTER ? removeAfter(command.node, command.sibling)
        : command.op == PEACH_COMMAND_RELEASE      ? release(command.node)
                                                   : PEACH_E_INVALID;
    if (status != PEACH_OK) return status;
  }
  return PEACH_OK;
}

peach_status Txn::payload(uint32_t type, peach_node node, uint32_t value, const void* bytes,
                          size_t length) {
  return stagePayload(type, node, value, bytes, length, false);
}

peach_status Txn::stagePayload(uint32_t type, peach_node node, uint32_t value, const void* bytes,
                              size_t length, bool fromPacket) {
  int slot;
  const peach_status status = resolve(node, &slot);
  if (status != PEACH_OK) return refused(status, Op::payload, node, PEACH_NODE_NONE, PEACH_NODE_NONE);
  return stagePayloadVerified(type, node, value, bytes, length, fromPacket);
}

peach_status Txn::stagePayloadVerified(uint32_t type, peach_node node, uint32_t value,
                                       const void* bytes, size_t length, bool fromPacket) {
  auto& storage = payloads_.bytes;
  const auto* data = static_cast<const uint8_t*>(bytes);
  // payload records are read as double lanes, so each starts on an 8-byte boundary
  if (!fromPacket) storage.resize((storage.size() + 7) & ~size_t(7));
  const size_t offset = fromPacket ? size_t(data - packet_) : storage.size();
  if (length > UINT32_MAX - offset) {
    refuse(peach_trace::kPayloadTooLarge, commands_.size(), static_cast<int32_t>(Op::payload), node,
           PEACH_NODE_NONE, PEACH_NODE_NONE, surface_);
    return PEACH_E_NO_MEMORY;
  }
  payloads_.entries.push_back({type, node, value, static_cast<uint32_t>(offset),
                               static_cast<uint32_t>(length), fromPacket});
  if (!fromPacket && length) storage.insert(storage.end(), data, data + length);
  return PEACH_OK;
}

bool Txn::onlyPayload(uint32_t type) const {
  return commands_.empty() && created_.empty() && authoredPayloads_ == 0 && !payloads_.entries.empty() &&
         std::all_of(payloads_.entries.begin(), payloads_.entries.end(),
                     [type](const Payload& payload) { return payload.type == type; });
}

bool Txn::onlyReleases(void* user, bool (*matches)(void*, peach_node)) const {
  return !commands_.empty() && created_.empty() && controllerRoots_.empty() &&
      authoredPayloads_ == 0 && payloads_.entries.empty() &&
      std::ranges::all_of(commands_, [&](const Command& command) {
        return command.op == Op::release && matches(user, command.node);
      });
}

peach_status Txn::authoredPayload(peach_node node, int& slot) {
  const auto status = resolve(node, &slot);
  if (status == PEACH_OK) ++authoredPayloads_;
  return refused(status, Op::payload, node, PEACH_NODE_NONE, PEACH_NODE_NONE);
}

peach_status Txn::retainControllerRoot(peach_node node) {
  int slot;
  const auto status = resolve(node, &slot);
  if (status == PEACH_OK) controllerRoots_.push_back(slot);
  return status;
}

peach_status Txn::commit(int root, Apply apply, void* user, bool requireAttachedCreates) {
  return commitStaged(root, apply, user, requireAttachedCreates, false);
}

bool Txn::commitDetached(Apply apply, void* user) {
  if (!kDetachedCommits) return false;
  Table& t = table_;
  detachedLive_.resize(t.slots_.size());
  const auto owned = [&](peach_node node) {
    if (!node) return true;
    const int slot = t.resolve(node);
    return slot >= 0 && (t.slots_[slot].state == State::speculative || detachedLive_[slot]);
  };
  if (!std::ranges::all_of(commands_, [&](const Command& command) {
        return owned(command.node) && owned(command.parent) && owned(command.before);
      }))
    return false;
  return commitStaged(-1, apply, user, false, true) == PEACH_OK;
}

peach_status Txn::commitStaged(int root, Apply apply, void* user, bool requireAttachedCreates,
                               bool detached) {
  detached = kDetachedCommits && detached;
  Table& t = table_;
  const auto parentAfter = [&](int slot) {
    const auto staged = t.stageOf_[slot];
    return staged < 0 ? t.parents_[slot] : t.stages_[staged].parent;
  };
  const auto fail = [&](peach_status status, peach_trace::Refusal reason, Op op, peach_node node,
                        peach_node parent, peach_node sibling) {
    refuse(reason, failed_, static_cast<int32_t>(op), node, parent, sibling, surface_);
    t.resetStages();
    ++peach::diagnostics::tenant[kNodeTransactionsRejected];
    return status;
  };
  t.stages_.reserve(std::min(t.slots_.size(), commands_.size() + created_.size() + 16));
  for (const Command& command : commands_) {
    failed_ = static_cast<size_t>(&command - commands_.data());
    const auto refuseState = [&](peach_trace::Refusal reason) {
      return fail(PEACH_E_STATE, reason, command.op, command.node, command.parent, command.before);
    };
    const int slot = t.resolve(command.node);
    if (slot < 0 || !t.liveAfter(slot))
      return fail(PEACH_E_STALE_HANDLE,
                  slot < 0 ? peach_trace::kStaleHandle : peach_trace::kNodeGone, command.op,
                  command.node, command.parent, command.before);
    const int nodeIdx = t.stageIndex(slot);
    if (command.op == Op::release) {
      t.detachChildren(slot);
      if (t.stages_[nodeIdx].parent >= 0) t.detach(slot);
      t.stages_[nodeIdx].live = false;
      continue;
    }
    if (command.op == Op::remove || command.op == Op::removeAfter) {
      if (t.stages_[nodeIdx].parent >= 0) t.detach(slot);
      continue;
    }
    const int parentSlot = t.resolve(command.parent);
    const int target = parentSlot >= 0 && t.hooks_.adoptedParent
        ? t.hooks_.adoptedParent(t.hooks_.user, parentSlot, slot)
        : parentSlot;
    const bool after = command.op == Op::insertAfter;
    const int before = command.before ? t.resolve(command.before) : -1;
    if (target < 0 || !t.liveAfter(target)) return refuseState(peach_trace::kParentGone);
    if (t.hooks_.allowsChildren && !t.hooks_.allowsChildren(t.hooks_.user, target))
      return refuseState(peach_trace::kParentLeaf);
    int beforeIdx = -1;
    if (command.before) {
      if (before < 0 || before == slot || !t.liveAfter(before))
        return refuseState(peach_trace::kSiblingNotChild);
      beforeIdx = t.stageIndex(before);
      if (t.stages_[beforeIdx].parent != target)
        return refuseState(peach_trace::kSiblingNotChild);
    }
    // `before` holds the previous sibling for insertAfter
    if (target == slot) return refuseState(peach_trace::kCycle);
    if (t.stages_[nodeIdx].first >= 0)
      for (int ancestor = parentAfter(target); ancestor >= 0; ancestor = parentAfter(ancestor)) {
        if (ancestor != slot) continue;
        // a transaction applies whole, so a link one of its later commands replaces is no cycle:
        // recycled views can trade places, the old child taking its old parent
        const auto later = commands_.begin() + static_cast<ptrdiff_t>(failed_) + 1;
        int moving = target;
        while (moving != slot && std::none_of(later, commands_.end(), [&](const Command& next) {
                 return t.resolve(next.node) == moving;
               })) moving = parentAfter(moving);
        if (moving == slot) return refuseState(peach_trace::kCycle);
        t.detach(moving);
        break;
      }
    if (t.stages_[nodeIdx].parent >= 0) t.detach(slot);
    const bool authored = !(t.slots_[slot].record->flags & kGeneratedRecord);
    const int targetIdx = t.stageIndex(target);
    int previous = -1;
    if (after) {
      previous = before;
      if (previous < 0 && authored && t.stages_[targetIdx].first >= 0) {
        for (int child = t.stages_[targetIdx].first; child >= 0 &&
             (t.slots_[child].record->flags & (kGeneratedBefore | kGeneratedMarker | kGeneratedPlaceholder));
             child = t.stage(child).next) previous = child;
      }
    } else if (before >= 0) {
      previous = t.stages_[beforeIdx].previous;
    } else {
      previous = t.stages_[targetIdx].last;
      if (authored) {
        while (previous >= 0 && (t.slots_[previous].record->flags & kGeneratedAfter))
          previous = t.stage(previous).previous;
      }
    }
    const int prevIdx = previous >= 0
        ? (previous == before && beforeIdx >= 0 ? beforeIdx : t.stageIndex(previous))
        : -1;
    const int next = prevIdx >= 0 ? t.stages_[prevIdx].next : t.stages_[targetIdx].first;
    const int nextIdx = next >= 0 ? t.stageIndex(next) : -1;
    if (prevIdx >= 0) t.stages_[prevIdx].next = slot;
    else t.stages_[targetIdx].first = slot;
    if (nextIdx >= 0) t.stages_[nextIdx].previous = slot;
    else t.stages_[targetIdx].last = slot;
    Table::Stage& linked = t.stages_[nodeIdx];
    linked.next = next;
    linked.previous = previous;
    linked.parent = target;
    t.stages_[targetIdx].changed = true;
  }
  failed_ = commands_.size();
  if (root >= 0 && (!t.liveAfter(root) || t.stage(root).parent >= 0))
    return fail(PEACH_E_STATE, peach_trace::kRootInvalid, Op::insert, t.handle(root),
                t.stage(root).parent >= 0 ? t.handle(t.stage(root).parent) : PEACH_NODE_NONE,
                PEACH_NODE_NONE);
  // a subtree commitDetached made live goes as its created nodes would have,
  // unless something now holds it
  for (const int32_t top : detachedTops_) {
    if (!kDetachedCommits) break;
    if (detached || top == root || !t.liveAfter(top) || parentAfter(top) >= 0 ||
        std::find(controllerRoots_.begin(), controllerRoots_.end(), top) != controllerRoots_.end())
      continue;
    if (requireAttachedCreates)
      return fail(PEACH_E_STATE, peach_trace::kOrphaned, Op::insert, t.handle(top),
                  PEACH_NODE_NONE, PEACH_NODE_NONE);
    std::vector<int32_t> pending{top};
    while (!pending.empty()) {
      const int slot = pending.back();
      pending.pop_back();
      for (int child = t.stage(slot).first; child >= 0; child = t.stage(child).next)
        pending.push_back(child);
      t.detachChildren(slot);
      t.stage(slot).live = false;
    }
  }
  // a created node is released with the commit unless it ends up the root or
  // under a node that already existed
  const auto confirmedAttached = [&](int slot) {
    const auto staged = t.stageOf_[slot];
    return staged >= 0 && t.stages_[staged].confirmedAttached;
  };
  for (const int32_t slot : created_) {
    if (detached || !t.liveAfter(slot)) continue;
    int top = slot;
    while (!confirmedAttached(top)) {
      const int parent = parentAfter(top);
      if (parent < 0) break;
      top = parent;
    }
    if (!confirmedAttached(top) && top != root && t.slots_[top].state == State::speculative &&
        std::find(controllerRoots_.begin(), controllerRoots_.end(), top) == controllerRoots_.end()) {
      if (requireAttachedCreates)
        return fail(PEACH_E_STATE, peach_trace::kOrphaned, Op::insert, t.handle(slot),
                    PEACH_NODE_NONE, PEACH_NODE_NONE);
      t.stage(slot).live = false;
      continue;
    }
    for (int part = slot; part >= 0 && !confirmedAttached(part); part = parentAfter(part)) {
      const auto staged = t.stageOf_[part];
      if (staged >= 0) t.stages_[staged].confirmedAttached = true;
    }
  }
  for (const Table::Stage& node : t.stages_)
    if (node.live && node.parent >= 0 && !t.liveAfter(node.parent))
      return fail(PEACH_E_STATE, peach_trace::kOrphaned, Op::insert, t.handle(node.slot),
                  t.handle(node.parent), PEACH_NODE_NONE);

  ++peach::diagnostics::tenant[kNodeTransactionsApplied];
  peach::diagnostics::tenant[kNodeSlotsStaged] += t.stages_.size();
  // validated: publish. a traced commit lists its commands while their
  // handles still resolve, before releases retire them
  if (peach_trace::on(peach_trace::kTxn)) {
    peach_trace::Record& record = peach_trace::push(peach_trace::kTxn, peach_trace::kCommit);
    record.i[0] = static_cast<int32_t>(commands_.size());
    record.i[1] = static_cast<int32_t>(payloads_.entries.size() + authoredPayloads_);
    record.i[2] = static_cast<int32_t>(created_.size());
    record.i[3] = root;
    record.i[7] = static_cast<int32_t>(surface_);
    for (const Command& command : commands_) {
      const bool unlink = command.op == Op::remove || command.op == Op::removeAfter;
      peach_trace::Record& op = peach_trace::push(
          peach_trace::kTxn, command.op == Op::release ? peach_trace::kRelease
                             : unlink                 ? peach_trace::kUnlink
                                                      : peach_trace::kLink);
      const int32_t values[8] = {static_cast<int32_t>(command.op), slotOf(command.node),
                                 generationOf(command.node),       slotOf(command.parent),
                                 generationOf(command.parent),     slotOf(command.before),
                                 generationOf(command.before),     static_cast<int32_t>(surface_)};
      std::copy(values, values + 8, op.i);
    }
  }
  for (const int32_t slot : created_) {
    if (!t.liveAfter(slot)) continue;
    t.slots_[slot].state = State::live;
    if (detached) detachedLive_[slot] = true;
    ++t.liveness_;
    if (t.hooks_.adopt) t.hooks_.adopt(t.hooks_.user, slot);
  }
  for (const Table::Stage& node : t.stages_) {
    if (!node.live) continue;
    int32_t* i = t.integers(node.slot);
    i[kParent] = t.parents_[node.slot] = node.parent;
    NodeRecord* record = t.slots_[node.slot].record.get();
    if (!(record->flags & kAuthoredParent)) {
      const auto parent = node.parent < 0 ? PEACH_NODE_NONE : t.handle(node.parent);
      if (record->parent != parent) {
        record->parent = parent;
        if ((record->flags & kSwiftGeometrySource) && t.hooks_.parentChanged)
          t.hooks_.parentChanged(t.hooks_.user, t.handle(node.slot));
      }
    }
    i[kFirstChild] = node.first;
    t.lastChild_[node.slot] = node.last;
    i[kNextSibling] = node.next;
    t.previousSiblings_[node.slot] = node.previous;
  }
  const bool bulkRetiring = t.imports_ && t.imports_->bulkRetiring();
  for (const Table::Stage& node : t.stages_) {
    if (!node.changed || t.slots_[node.slot].state != State::live)
      continue;
    NodeRecord& record = *t.slots_[node.slot].record;
    if (!node.live && bulkRetiring && record.origin) continue;
    t.order_.clear();
    if (node.live)
      for (int child = node.first; child >= 0; child = t.integers(child)[kNextSibling])
        t.order_.push_back(child);
    if (node.live || !record.origin) {
      if (!(record.flags & kAuthoredChildren)) {
        if (record.children.empty()) {
          int textChildren = 0;
          record.children.reserve(t.order_.size());
          for (int child : t.order_) {
            const uint32_t childFlags = t.slots_[child].record->flags;
            if (childFlags & kGeneratedRecord) continue;
            record.children.push_back(t.handle(child));
            textChildren += bool(childFlags & kTextHostRecord);
          }
          if (!record.children.empty()) {
            record.textChildren = textChildren;
            ++record.childrenRevision;
            if (t.hooks_.authoredChildren)
              t.hooks_.authoredChildren(t.hooks_.user, t.handle(node.slot));
          }
        } else {
          // a restaged parent whose children come out in the same order is unchanged
          auto& children = t.childrenScratch_;
          children.clear();
          int textChildren = 0;
          for (int child : t.order_) {
            const uint32_t childFlags = t.slots_[child].record->flags;
            if (childFlags & kGeneratedRecord) continue;
            children.push_back(t.handle(child));
            textChildren += bool(childFlags & kTextHostRecord);
          }
          if (children != record.children) {
            record.children.assign(children.begin(), children.end());
            record.textChildren = textChildren;
            ++record.childrenRevision;
            if (t.hooks_.authoredChildren)
              t.hooks_.authoredChildren(t.hooks_.user, t.handle(node.slot));
          }
        }
      }
    }
    if (t.hooks_.children)
      t.hooks_.children(t.hooks_.user, node.slot, t.order_.data(), t.order_.size());
  }
  for (const Table::Stage& node : t.stages_)
    if (!node.live && t.slots_[node.slot].state != State::free)
      t.retire(node.slot, t.slots_[node.slot].state == State::live);
  t.resetStages();
  const auto applyPayload = [&](const Payload& payload, int slot) {
    if (slot < 0 || t.slots_[slot].state != State::live || !apply) return;
    const auto* bytes = payload.fromPacket ? packet_ : payloads_.bytes.data();
    apply(user, slot, payload, bytes ? bytes + payload.offset : nullptr);
  };
  if (detached) {
    // payloads on nodes outside the detached subtrees wait for the final commit
    std::vector<Payload> staged;
    for (const Payload& payload : payloads_.entries) {
      const int slot = t.resolve(payload.node);
      if (slot < 0 || !detachedLive_[slot]) staged.push_back(payload);
      else applyPayload(payload, slot);
    }
    for (const int32_t slot : created_)
      if (t.slots_[slot].state == State::live && t.parents_[slot] < 0) detachedTops_.push_back(slot);
    payloads_.entries = std::move(staged);
    if (payloads_.entries.empty()) payloads_.bytes.clear();
  } else {
    for (const Payload& payload : payloads_.entries) applyPayload(payload, t.resolve(payload.node));
    detachedTops_.clear();
    detachedLive_.clear();
    payloads_.entries.clear();
    payloads_.bytes.clear();
    authoredPayloads_ = 0;
  }
  commands_.clear();
  created_.clear();
  return PEACH_OK;
}

peach_status Txn::commitFreshTree(int root, const std::vector<uint32_t>& overrideStamp,
                                  uint32_t epoch,
                                  const std::vector<std::pair<uint32_t, uint32_t>>& overrideSpan,
                                  const std::vector<int32_t>& resolvedChildren,
                                  const std::vector<int32_t>& freshParents, Apply apply,
                                  void* user, size_t extraPayloads,
                                  bool skipChildrenHook, bool skipAuthoredChildrenHook) {
  Table& t = table_;
  const size_t stampSize = overrideStamp.size();
  const uint32_t* const stampBase = overrideStamp.data();
  const auto* const spanBase = overrideSpan.data();
  const int32_t* const childBase = resolvedChildren.data();
  int32_t* const stageBase = t.stageOf_.data();
  // validate reachability from root, absence of cycles, and child policy before linking
  if (!created_.empty()) {
    if (root < 0 || static_cast<size_t>(root) >= t.slots_.size() ||
        t.slots_[root].state != State::speculative) {
      refuse(peach_trace::kOrphaned, 0, static_cast<int32_t>(Op::insert),
             root >= 0 && static_cast<size_t>(root) < t.slots_.size() ? t.handle(root)
                                                                      : PEACH_NODE_NONE,
             PEACH_NODE_NONE, PEACH_NODE_NONE, surface_);
      ++peach::diagnostics::tenant[kNodeTransactionsRejected];
      return PEACH_E_STATE;
    }
    auto& visited = t.visitScratch_;
    visited.clear();
    if (visited.capacity() < created_.size()) visited.reserve(created_.size());
    stageBase[root] = 1;
    visited.push_back(root);
    bool cycle = false;
    peach_node badNode = PEACH_NODE_NONE;
    peach_node badParent = PEACH_NODE_NONE;
    const auto allowsChildren = t.hooks_.allowsChildren;
    for (size_t idx = 0; idx < visited.size(); ++idx) {
      const int32_t u = visited[idx];
      if (static_cast<size_t>(u) >= stampSize || stampBase[u] != epoch) continue;
      const auto [start, count] = spanBase[u];
      if (!count) continue;
      if (__builtin_expect(allowsChildren != nullptr, 0) && !allowsChildren(t.hooks_.user, u)) {
        for (const int32_t s : visited) stageBase[s] = -1;
        refuse(peach_trace::kParentLeaf, idx, static_cast<int32_t>(Op::insertAfter),
               t.handle(childBase[start]), t.handle(u), PEACH_NODE_NONE, surface_);
        ++peach::diagnostics::tenant[kNodeTransactionsRejected];
        return PEACH_E_STATE;
      }
      const int32_t* kids = childBase + start;
      for (uint32_t j = 0; j < count; ++j) {
        const int32_t c = kids[j];
        if (__builtin_expect(stageBase[c] == 1, 0)) {
          cycle = true;
          badNode = t.handle(c);
          badParent = t.handle(u);
          break;
        }
        stageBase[c] = 1;
        visited.push_back(c);
      }
      if (cycle) break;
    }
    if (cycle || visited.size() != created_.size()) {
      peach_node orphan = PEACH_NODE_NONE;
      if (!cycle) {
        for (const int32_t s : created_) {
          if (stageBase[s] != 1) {
            orphan = t.handle(s);
            break;
          }
        }
      }
      for (const int32_t s : visited) stageBase[s] = -1;
      refuse(cycle ? peach_trace::kCycle : peach_trace::kOrphaned, 0,
             static_cast<int32_t>(Op::insertAfter), cycle ? badNode : orphan,
             cycle ? badParent : PEACH_NODE_NONE, PEACH_NODE_NONE, surface_);
      ++peach::diagnostics::tenant[kNodeTransactionsRejected];
      return PEACH_E_STATE;
    }
    for (const int32_t s : visited) stageBase[s] = -1;
  }
  ++peach::diagnostics::tenant[kNodeTransactionsApplied];
  peach::diagnostics::tenant[kNodeSlotsStaged] += created_.size();
  if (peach_trace::on(peach_trace::kTxn)) {
    size_t linkCount = 0;
    for (const int32_t parent : freshParents) {
      if (static_cast<size_t>(parent) < stampSize && stampBase[parent] == epoch)
        linkCount += spanBase[parent].second;
    }
    peach_trace::Record& record = peach_trace::push(peach_trace::kTxn, peach_trace::kCommit);
    record.i[0] = static_cast<int32_t>(linkCount);
    record.i[1] = static_cast<int32_t>(payloads_.entries.size() + authoredPayloads_ + extraPayloads);
    record.i[2] = static_cast<int32_t>(created_.size());
    record.i[3] = root;
    record.i[7] = static_cast<int32_t>(surface_);
    for (const int32_t parent : freshParents) {
      if (static_cast<size_t>(parent) >= stampSize || stampBase[parent] != epoch) continue;
      const auto [start, count] = spanBase[parent];
      if (!count) continue;
      const int32_t* kids = childBase + start;
      const peach_node pHandle = t.handle(parent);
      peach_node prevHandle = PEACH_NODE_NONE;
      for (uint32_t j = 0; j < count; ++j) {
        const peach_node cHandle = t.handle(kids[j]);
        peach_trace::Record& op = peach_trace::push(peach_trace::kTxn, peach_trace::kLink);
        const int32_t values[8] = {
            static_cast<int32_t>(Op::insertAfter), slotOf(cHandle), generationOf(cHandle),
            slotOf(pHandle), generationOf(pHandle), slotOf(prevHandle), generationOf(prevHandle),
            static_cast<int32_t>(surface_)};
        std::copy(values, values + 8, op.i);
        prevHandle = cHandle;
      }
    }
  }
  t.liveness_ += created_.size();
  Slot* const slotsBase = t.slots_.data();
  if (t.hooks_.adoptBatch) {
    for (const int32_t slot : created_) slotsBase[slot].state = State::live;
    t.hooks_.adoptBatch(t.hooks_.user, created_.data(), created_.size());
  } else {
    for (const int32_t slot : created_) {
      slotsBase[slot].state = State::live;
      if (t.hooks_.adopt) t.hooks_.adopt(t.hooks_.user, slot);
    }
  }
  int32_t* const intBase = t.integers_.data();
  int32_t* const parentsBase = t.parents_.data();
  int32_t* const prevSibBase = t.previousSiblings_.data();
  int32_t* const lastChildBase = t.lastChild_.data();
  const bool hasGenerated = t.hasGeneratedRecords_;
  const auto authoredChildrenHook = skipAuthoredChildrenHook ? nullptr : t.hooks_.authoredChildren;
  const auto childrenHook = skipChildrenHook ? nullptr : t.hooks_.children;
  for (const int32_t parent : freshParents) {
    const auto [start, count] = spanBase[parent];
    if (!count) continue;
    const int32_t* kids = childBase + start;
    int32_t* pi = intBase + parent * kI32Stride;
    pi[kFirstChild] = kids[0];
    lastChildBase[parent] = kids[count - 1];
    const Slot& pSlot = slotsBase[parent];
    NodeRecord& pRec = *pSlot.record;
    const peach_node pHandle = (uint64_t(pSlot.generation) << 32) | uint32_t(parent);
    int textChildren = 0;
    if (!hasGenerated) {
      pRec.children.resize(count);
      peach_node* dstChildren = pRec.children.data();
      for (uint32_t j = 0; j < count; ++j) {
        const int32_t c = kids[j];
        int32_t* ci = intBase + c * kI32Stride;
        ci[kParent] = parentsBase[c] = parent;
        ci[kNextSibling] = j + 1 < count ? kids[j + 1] : -1;
        prevSibBase[c] = j > 0 ? kids[j - 1] : -1;
        const Slot& cSlot = slotsBase[c];
        const peach_node cHandle = (uint64_t(cSlot.generation) << 32) | uint32_t(c);
        NodeRecord& cRec = *cSlot.record;
        cRec.parent = pHandle;
        dstChildren[j] = cHandle;
        if (__builtin_expect(cRec.flags != 0, 0)) {
          if ((cRec.flags & kSwiftGeometrySource) && t.hooks_.parentChanged)
            t.hooks_.parentChanged(t.hooks_.user, cHandle);
          textChildren += bool(cRec.flags & kTextHostRecord);
        }
      }
    } else {
      pRec.children.reserve(count);
      for (uint32_t j = 0; j < count; ++j) {
        const int32_t c = kids[j];
        int32_t* ci = intBase + c * kI32Stride;
        ci[kParent] = parentsBase[c] = parent;
        ci[kNextSibling] = j + 1 < count ? kids[j + 1] : -1;
        prevSibBase[c] = j > 0 ? kids[j - 1] : -1;
        const Slot& cSlot = slotsBase[c];
        const peach_node cHandle = (uint64_t(cSlot.generation) << 32) | uint32_t(c);
        NodeRecord& cRec = *cSlot.record;
        cRec.parent = pHandle;
        if ((cRec.flags & kSwiftGeometrySource) && t.hooks_.parentChanged)
          t.hooks_.parentChanged(t.hooks_.user, cHandle);
        if (!(cRec.flags & kGeneratedRecord)) {
          pRec.children.push_back(cHandle);
          textChildren += bool(cRec.flags & kTextHostRecord);
        }
      }
    }
    if (!pRec.children.empty()) {
      pRec.textChildren = textChildren;
      ++pRec.childrenRevision;
      if (authoredChildrenHook) authoredChildrenHook(t.hooks_.user, pHandle);
    }
    if (childrenHook) childrenHook(t.hooks_.user, parent, kids, count);
  }
  if (apply) {
    for (const Payload& payload : payloads_.entries) {
      const int slot = t.resolve(payload.node);
      if (slot < 0 || t.slots_[slot].state != State::live) continue;
      const auto* bytes = payload.fromPacket ? packet_ : payloads_.bytes.data();
      apply(user, slot, payload, bytes ? bytes + payload.offset : nullptr);
    }
  }
  detachedTops_.clear();
  detachedLive_.clear();
  payloads_.entries.clear();
  payloads_.bytes.clear();
  authoredPayloads_ = 0;
  commands_.clear();
  created_.clear();
  return PEACH_OK;
}

void Txn::abandon() {
  Table& t = table_;
  for (const int32_t slot : created_)
    if (t.slots_[slot].state == State::speculative) t.retire(slot, false);
  if (kDetachedCommits) {
    // the subtrees commitDetached made live leave as releasing them would
    std::vector<int32_t> tree;
    for (const int32_t top : detachedTops_) {
      if (t.slots_[top].state != State::live || t.parents_[top] >= 0) continue;
      const size_t from = tree.size();
      tree.push_back(top);
      for (size_t at = from; at < tree.size(); ++at)
        for (int child = t.integers(tree[at])[kFirstChild]; child >= 0;
             child = t.integers(child)[kNextSibling])
          tree.push_back(child);
    }
    for (const int32_t slot : tree)
      if (t.integers(slot)[kFirstChild] >= 0 && t.hooks_.children)
        t.hooks_.children(t.hooks_.user, slot, nullptr, 0);
    for (const int32_t slot : tree) t.retire(slot, true);
    detachedTops_.clear();
    detachedLive_.clear();
  }
  commands_.clear();
  payloads_.entries.clear();
  payloads_.bytes.clear();
  authoredPayloads_ = 0;
  created_.clear();
}

}  // namespace peach_core_scene

extern "C" void peach_scene_child_order_changed(int parent);

namespace {
void fabricHoistState(int slot, std::vector<int32_t>* append, bool* hoisted, bool* host) {
#ifndef PEACH_CORE_ABI
  if (slot < 0) return;
  auto& scene = peach_core_scene::sceneSlots();
  if (size_t(slot) >= scene.capacity()) return;
  const auto* record = scene.slot(slot).record.get();
  if (!record) return;
  const auto& members = record->origin ? record->stacking.order() : record->stacking.memberNodes();
  if (append) {
    const auto handle = scene.handle(slot);
    for (const auto member : members) {
      const int live = scene.resolve(member);
      if (live >= 0 && scene.slot(live).record->stacking.host == handle)
        append->push_back(live);
    }
  }
  if (hoisted) *hoisted |= scene.resolve(record->stacking.host) >= 0;
  if (host) *host |= !members.empty();
  // the UIKit view holding a React owner's children also holds what hoists to the owner
  if (const int owner = peach::one::reactAdoptedOwner(slot); owner >= 0)
    fabricHoistState(owner, append, nullptr, host);
#else
  (void)slot;
  (void)append;
  (void)hoisted;
  (void)host;
#endif
}
}  // namespace

void peach_paint::appendHoistedMembers(int slot, std::vector<int32_t>& children) {
  if (size_t(slot) < cssStackingMembers.size()) {
    const auto& members = cssStackingMembers[slot];
    children.insert(children.end(), members.begin(), members.end());
  }
  fabricHoistState(slot, &children, nullptr, nullptr);
}

bool peach_paint::hasFabricHoistMembers(int slot) {
  bool host = false;
  fabricHoistState(slot, nullptr, nullptr, &host);
  return host;
}

bool peach_paint::syncHoistFlags(int slot) {
  if (slot < 0) return false;
  bool hoisted = cssPaintParent(slot) >= 0;
  bool host = size_t(slot) < cssStackingMembers.size() && !cssStackingMembers[slot].empty();
  fabricHoistState(slot, nullptr, &hoisted, &host);
  const bool member = peach_scene_flags_write(slot, 2, peach_scene::kHoisted, hoisted);
  const bool changed = peach_scene_flags_write(slot, 2, peach_scene::kHoistHost, host) || member;
  if (const int view = peach::one::reactAdoptingView(slot); view >= 0) {
    syncHoistFlags(view);
    peach_scene_child_order_changed(view);
  }
  return changed;
}

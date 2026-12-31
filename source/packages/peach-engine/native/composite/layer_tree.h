#ifndef PEACH_COMPOSITE_LAYER_TREE_H_
#define PEACH_COMPOSITE_LAYER_TREE_H_

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "layer_types.h"
#include "../animation/reanimated_store.h"

// the render thread's retained layer tree (plans/peach/perf/gpu-render-server-mac-thread.md R5),
// core animation's render server model: the compositor sends transactions of deltas, the render
// thread applies each whole between two composites and draws the tree every tick with the frame
// and glass programs. portable c++ like frame_program.h, so a browser compositor worker can hold
// the same tree.
//
// a transaction is one Float64Array of ops, each an opcode followed by its operands:
//
//   kOpCreate      id, kind                      a new layer, unparented, at its model defaults
//   kOpDestroy     id                            gone with its bindings; its children stay,
//                                                unparented, until reparented or destroyed
//   kOpParent      id, parent, index             under parent (kRootLayer for the surface,
//                                                kNoParent to detach) at index among its
//                                                children, bottom first; -1 or past the end on top
//   kOpContents    id, backing, generation,      a backing layer's contents: the backing id
//                  sx, sy, sw, sh                (0 for none), the generation of its pixels, and
//                                                the sampled rectangle in texels
//   kOpSet         id, field, value              a field's model value
//   kOpSetRange    id, field, count, values...   count fields' model values from field
//   kOpProgram     program, endEpochMs,          a kernel replacing one of the same id; native
//                  inputCount, recordWords,      animation records carry owner, length and command;
//                  kernelWords, inputs...,      the kernel moves until endEpochMs on its clock
//                  records..., kernel...
//   kOpBind        id, field, program, value,    the field reads the scaled program value while
//                  factor                        it moves, then its model value again
//   kOpUnbind      id, field
//   kOpDropProgram program                       and every binding to it
//   kOpMaterial    id, dpr, kUIKitValues values  a material layer's uikit glass (glass_rows.h)
//   kOpSurface     width, height, premultiplied  the surface's size in pixels and alpha
//   kOpVariableBlur id, dpr, kVariableValues      a material layer's variable blur (glass_rows.h)
//                  values
//   kOpCapture     id                            a material layer's backdrop group capture
//   kOpClock       offsetMs                      the animation epoch minus the render thread's
//                                                wall epoch: every program samples at the
//                                                render thread's time plus it, so leaf start
//                                                epochs inside programs stay as the sender wrote
//                                                them
//   kOpHitRegions  id, count, values...          the layer's hit regions, replacing its last:
//                                                count values, kHitRegionValues per region
//                                                (HitRegionValue), bottom first; 0 for none
//   kOpScrollNode  id, count, values...          the layer as a scroll view's viewport, its
//                                                sublayers its content: count values, the
//                                                kScrollValues of ScrollValue and then its snap
//                                                offsets; 0 for none
//   kOpPaint       id, count, values...          own paint beneath sublayers, replacing its last;
//                                                count values, items [kind, length, values...].
//                                                0 values clears the paint. requires a host that
//                                                draws paint (UIKit); browser senders use contents.
//                                                paint and backing contents replace one another.
//   kOpScrollContent id, node, target, scale, x, y, w, h
//                                                a backing follows a scroll node sampled by
//                                                the render owner. x and y are the recorded
//                                                origin in content pixels. w and h are the
//                                                travel available inside the backing. target
//                                                is the frame layer or a projected content root.
//                                                node 0 clears the binding.
//
// layer ids and program ids are the sender's, any integer from 2 below 2^32; kFrameLayer is the
// layer the host creates for the worker's own frame, parented under the root at the bottom, which
// the sender may reorder or reparent like any other. fields are frame_program.h's LayerField
// slots: kKind is fixed at create and kBindingCount is unused. kTexture is a group's GroupEffect,
// set with kOpSet; a backing layer's comes from kOpContents and a material's is its own id. a
// material layer's fields from kEffectParams are glass_rows.h's MaterialField and a displacement
// group's its DisplacementField.
//
// geometry is core animation's: a layer's kMatrix takes its layer pixels to its parent's (the
// surface's pixels under the root), after its scale about its anchor and before its translation,
// and its sublayers draw over its contents in its own space. a backing or material layer's opacity
// multiplies into its sublayers'; a group draws its sublayers into an offscreen composited through
// its own shape, effect and opacity, which also clips them to that shape. a layer draws only while
// reachable from the root.
//
// hit testing reads the model tree, as uikit's hitTest does: a point in surface pixels meets the
// regions and scroll viewports under it, topmost first, through every layer's model geometry with
// scroll presentation offsets. a layer's sublayers hit over its regions, and its regions over its scroll
// viewport. a group or scroll viewport clips the hits of its sublayers to its size, as it clips
// their pixels; the sender resolves pointer eligibility. a visibility-only region tracks a
// noninteractive animation without taking touches.
//
// a transaction that is malformed (an unknown opcode, an operand out of range, a truncated op, an
// invalid program) is refused whole; an op naming a layer or program that does not exist is
// skipped and counted in errors().
namespace peach_composite {

enum TreeOp : int {
  kOpCreate = 1,
  kOpDestroy = 2,
  kOpParent = 3,
  kOpContents = 4,
  kOpSet = 5,
  kOpSetRange = 6,
  kOpProgram = 7,
  kOpBind = 8,
  kOpUnbind = 9,
  kOpDropProgram = 10,
  kOpMaterial = 11,
  kOpSurface = 12,
  kOpClock = 13,
  kOpVariableBlur = 14,
  kOpCapture = 15,
  kOpHitRegions = 16,
  kOpScrollNode = 17,
  kOpPaint = 18,
  kOpScrollContent = 19,
};
// one hit region: the sender's id for it, its rectangle in layer pixels and the sender's flags,
// handed back with each hit
enum HitRegionValue : int {
  kHitId = 0,
  kHitX = 1,
  kHitY = 2,
  kHitWidth = 3,
  kHitHeight = 4,
  kHitFlags = 5,
  kHitRegionValues = 6,
};
constexpr uint32_t kHitVisibilityOnly = 0x80000000u;
// scroll lengths are in points, unset optional numbers are NaN and booleans
// are in kScrollFlags. the layer gives the viewport.
enum ScrollValue : int {
  kScrollNodeId = 0,
  kScrollParentNodeId = 1,  // -1 for the outermost
  // the shared slots its live values are in
  kScrollSlotX = 2,
  kScrollSlotY = 3,
  kScrollSlotZoom = 4,
  kScrollSlotVersion = 5,
  kScrollSlotSampleTime = 6,
  kScrollSlotDragStartTime = 7,
  kScrollSlotPresentationDisplacementY = 8,
  kScrollSlotContentShiftX = 9,
  kScrollSlotContentShiftY = 10,
  kScrollSlotContentShiftVersion = 11,
  kScrollSlotLayoutRevision = 12,
  kScrollContentShiftX = 13,
  kScrollContentShiftY = 14,
  kScrollContentWidth = 15,
  kScrollContentHeight = 16,
  kScrollContentInset = 17,           // 4: top, left, bottom, right
  kScrollAutomaticContentInset = 21,  // 4: top, left, bottom, right
  kScrollZoomScale = 25,
  kScrollMinimumZoomScale = 26,
  kScrollMaximumZoomScale = 27,
  kScrollSnapToInterval = 28,
  kScrollSnapToAlignment = 29,  // 0 start, 1 center, 2 end
  kScrollCollapseStart = 30,    // the collapse band
  kScrollCollapseEnd = 31,
  kScrollDecelerationKind = 32,  // as the core reads it (scroll-platform.ts decelerationKind)
  kScrollDecelerationRate = 33,
  kScrollEventThrottle = 34,
  kScrollOverScrollMode = 35,  // as the core reads it (scroll-platform.ts overScrollModeCode)
  kScrollRefreshTitleFontSize = 36,
  kScrollFlags = 37,  // ScrollFlag bits
  kScrollAlwaysBounce = 38,  // NaN default, 1 on, 0 off, along the scroll axis
  kScrollIndicatorInset = 39,  // 4: top, left, bottom, right
  kScrollValues = 43,
};
// the entry's booleans as its readers take an unset one: kScrollBounces and
// kScrollRequiresGestureClaim are set unless theirs is false, every other flag only when its
// field is true
enum ScrollFlag : int {
  kScrollHorizontal = 1 << 0,
  kScrollRtl = 1 << 1,
  kScrollDirectionalLockEnabled = 1 << 2,
  kScrollAxisFlipped = 1 << 3,
  kScrollEnabled = 1 << 4,
  kScrollNestedScrollEnabled = 1 << 5,
  kScrollPagingEnabled = 1 << 6,
  kScrollSnapToStart = 1 << 7,
  kScrollSnapToEnd = 1 << 8,
  kScrollDisableIntervalMomentum = 1 << 9,
  kScrollViewAlignedSnap = 1 << 10,
  kScrollRefreshPresent = 1 << 11,
  kScrollRefreshEnabled = 1 << 12,
  kScrollRefreshing = 1 << 13,
  kScrollRefreshHasTitle = 1 << 14,
  kScrollBounces = 1 << 15,
  kScrollRequiresGestureClaim = 1 << 16,
  kScrollIgnoresStationaryTouches = 1 << 17,
  kScrollCssUserX = 1 << 18,
  kScrollCssUserY = 1 << 19,
  kScrollCssSnapX = 1 << 20,
  kScrollCssSnapY = 1 << 21,
  kScrollCssBounceX = 1 << 22,
  kScrollCssBounceY = 1 << 23,
  kScrollCssHideIndicators = 1 << 24,
};
// what a point meets: a hit region, its id and flags, or a scroll viewport, its node id and
// ScrollFlag bits; at its layer's point in layer pixels
struct Hit {
  enum Kind : int { kRegion = 0, kScroll = 1 } kind;
  uint32_t layer;
  double id;
  double flags;
  double x, y;
};
struct VisibleRegion {
  Hit::Kind kind;
  uint32_t layer;
  double id, flags, x, y, width, height, opacity;
};
constexpr uint32_t kRootLayer = 0;
constexpr uint32_t kFrameLayer = 1;
constexpr double kNoParent = -1;

// pointers borrow the model until its next apply or commit.
struct LayerModel {
  int kind;
  uint32_t parent;
  const double* fields;
  const std::vector<uint32_t>* children;
  const std::vector<double>* paint;
  const std::vector<double>* scroll;
};

class LayerTree {
 public:
  static constexpr auto defaults = [] {
    std::array<double, kLayerFields> model{};
    model[kOpacity] = model[kScale] = 1;
    for (int k = 0; k < 4; k++) model[kMatrix + k * 5] = 1;
    return model;
  }();

  LayerTree() { create(kFrameLayer, kBackingLayer); parent(kFrameLayer, kRootLayer, 0); }
#ifndef PEACH_NO_REANIMATED
  ~LayerTree() { animations_.retain(animationInputs_,{}); }
#endif

  // applies one transaction; false, with the tree unchanged, when it is malformed
  bool apply(const double* ops, size_t length, bool* rootChanged = nullptr) {
    if (!wellFormed(ops, length)) return false;
    for (size_t at = 0; at < length;) {
      const int op = static_cast<int>(ops[at]);
      const double* o = ops + at + 1;
      const size_t n = operands(ops, at);
      at += 1 + n;
      const uint32_t id = op == kOpClock ? kRootLayer : static_cast<uint32_t>(o[0]);
      if (rootChanged && !*rootChanged) {
        switch (op) {
          case kOpCreate:
          case kOpDestroy:
          case kOpHitRegions:
          case kOpScrollNode:
            break;
          case kOpSurface:
            *rootChanged = o[0] != width_ || o[1] != height_ || (o[2] != 0) != premultiplied_;
            break;
          case kOpClock:
            *rootChanged = o[0] != clockMs_;
            break;
          case kOpProgram:
          case kOpDropProgram:
            *rootChanged = true;
            break;
          case kOpParent:
            *rootChanged = reachesRoot(id) || (o[1] >= 0 && reachesRoot(static_cast<uint32_t>(o[1])));
            break;
          default:
            *rootChanged = reachesRoot(id);
            break;
        }
      }
      switch (op) {
        case kOpCreate:
          if (!create(id, static_cast<int>(o[1]))) errors_++;
          break;
        case kOpDestroy: {
          const size_t first = at - 2;
          while (at < length && ops[at] == kOpDestroy) at += 2;
          if (at == first + 2) {
            if (rootChanged && !*rootChanged) *rootChanged = reachesRoot(id);
            if (!destroy(id)) errors_++;
          } else {
            std::unordered_set<uint32_t> parents;
            for (size_t next = first + 1; next < at; next += 2) {
              const uint32_t child = static_cast<uint32_t>(ops[next]);
              if (rootChanged && !*rootChanged) *rootChanged = reachesRoot(child);
              if (!destroy(child, &parents)) errors_++;
            }
            for (uint32_t parent : parents) {
              if (auto* children = childrenOf(parent))
                std::erase_if(*children, [&](uint32_t child) { return !find(child); });
            }
          }
          break;
        }
        case kOpParent:
          if (!parent(id, o[1] < 0 ? kNoLayer : static_cast<uint32_t>(o[1]), o[2])) errors_++;
          break;
        case kOpContents:
          if (TreeLayer* l = find(id); l && l->kind == kBackingLayer) {
            l->paint.clear();
            l->model[kTexture] = o[1];
            l->generation = static_cast<uint64_t>(o[2]);
            std::copy(o + 3, o + 7, l->model + kSource);
            content_++;
          } else {
            errors_++;
          }
          break;
        case kOpPaint:
          if (TreeLayer* l = find(id); l && l->kind == kBackingLayer) {
            l->paint.assign(o + 2, o + 2 + static_cast<size_t>(o[1]));
            l->model[kTexture] = 0;
            content_++;
          } else errors_++;
          break;
        case kOpSet:
          if (!set(id, static_cast<int>(o[1]), o + 2, 1)) errors_++;
          break;
        case kOpSetRange:
          if (!set(id, static_cast<int>(o[1]), o + 3, static_cast<int>(o[2]))) errors_++;
          break;
        case kOpProgram:
          program(id, o[1], o + 2);
          break;
        case kOpBind:
          if (!bind(id, static_cast<int>(o[1]), static_cast<uint32_t>(o[2]), static_cast<int>(o[3]), o[4])) errors_++;
          break;
        case kOpUnbind:
          if (TreeLayer* l = find(id)) unbind(*l, static_cast<int>(o[1]));
          else errors_++;
          break;
        case kOpDropProgram:
          if (!programs_.erase(id)) errors_++;
#ifndef PEACH_NO_REANIMATED
          std::erase_if(commands_, [&](const auto& command) { return command.second.first == id; });
#endif
          for (auto& [_, l] : layers_)
            l.bindings.erase(std::remove_if(l.bindings.begin(), l.bindings.end(),
                                            [&](const Bound& b) { return b.program == id; }),
                             l.bindings.end());
          break;
        case kOpMaterial:
          if (TreeLayer* l = find(id); l && l->kind == kMaterialLayer) {
            auto material = std::make_shared<GlassMaterial>();
            material->dpr = o[1];
            std::copy(o + 2, o + 2 + kUIKitValues, material->values.begin());
            materials_[id] = std::move(material);
            content_++;
          } else {
            errors_++;
          }
          break;
        case kOpVariableBlur:
          if (TreeLayer* l = find(id); l && l->kind == kMaterialLayer) {
            auto material = std::make_shared<GlassMaterial>();
            material->dpr = o[1];
            material->variable.assign(o + 2, o + 2 + kVariableValues);
            materials_[id] = std::move(material);
            content_++;
          } else {
            errors_++;
          }
          break;
        case kOpCapture:
          if (TreeLayer* l = find(id); l && l->kind == kMaterialLayer) {
            auto material = std::make_shared<GlassMaterial>();
            material->capture = true;
            materials_[id] = std::move(material);
            content_++;
          } else {
            errors_++;
          }
          break;
        case kOpSurface:
          width_ = static_cast<uint32_t>(o[0]);
          height_ = static_cast<uint32_t>(o[1]);
          premultiplied_ = o[2] != 0;
          break;
        case kOpClock:
          clockMs_ = o[0];
          break;
        case kOpHitRegions:
          if (TreeLayer* l = find(id)) l->regions.assign(o + 2, o + 2 + static_cast<size_t>(o[1]));
          else errors_++;
          break;
        case kOpScrollNode:
          if (TreeLayer* l = find(id)) l->scroll.assign(o + 2, o + 2 + static_cast<size_t>(o[1]));
          else errors_++;
          break;
        case kOpScrollContent:
          if (!bindScrollContent(id, o + 1)) errors_++;
          break;
      }
    }
#ifndef PEACH_NO_REANIMATED
    std::vector<int> inputs;
    for (const auto& [id, program] : programs_)
      inputs.insert(inputs.end(),program.inputSlots.begin(),program.inputSlots.end());
    animations_.retain(animationInputs_,inputs);
    animationInputs_ = std::move(inputs);
#endif
    return true;
  }

  // what the surface point x, y in pixels meets, topmost first
  void hitTest(double x, double y, std::vector<Hit>& out) const {
    out.clear();
    static const double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    for (auto child = root_.rbegin(); child != root_.rend(); ++child) hit(*child, identity, x, y, out);
  }

  // the layer's scroll node values, kScrollValues and then its snap offsets, or null
  const std::vector<double>* scrollNode(uint32_t id) const {
    const auto found = layers_.find(id);
    return found == layers_.end() || found->second.scroll.empty() ? nullptr : &found->second.scroll;
  }

  // samples update presentation geometry without changing the model or backing generation
  uint32_t scrollOffset(uint32_t node, double x, double y) {
    if (!std::isfinite(x) || !std::isfinite(y)) return 0;
    uint32_t target = 0;
    for (auto& scroll : scrollContents_) {
      if (scroll.node != node) continue;
      const double tx = translation(scroll.x, scroll.scale, x, scroll.width);
      const double ty = translation(scroll.y, scroll.scale, y, scroll.height);
      const auto& layer = layers_.at(scroll.layer);
      const double previousX = std::isnan(scroll.tx) ? layer.model[kMatrix + 12] : scroll.tx;
      const double previousY = std::isnan(scroll.ty) ? layer.model[kMatrix + 13] : scroll.ty;
      if ((tx != previousX || ty != previousY) &&
          reachesRoot(scroll.layer, scroll.target == kFrameLayer ? kRootLayer : scroll.target))
        target = scroll.target;
      scroll.offsetX = x;
      scroll.offsetY = y;
      scroll.tx = tx;
      scroll.ty = ty;
    }
    return target;
  }

  uint32_t scrollTarget(uint32_t node) const {
    for (const auto& scroll : scrollContents_)
      if (scroll.node == node) return scroll.target;
    return 0;
  }

  bool hasScrollContent() const { return !scrollContents_.empty(); }

  double scrollAncestor(uint32_t id) const {
    for (auto found = layers_.find(id); found != layers_.end(); found = layers_.find(found->second.parent))
      if (!found->second.scroll.empty()) return found->first;
    return -1;
  }

  void visibleRegions(double epochMs, std::vector<VisibleRegion>& out) {
    out.clear();
    sample(epochMs);
    static const double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const Polygon viewport = {{0, 0}, {static_cast<double>(width_), 0},
                              {static_cast<double>(width_), static_cast<double>(height_)},
                              {0, static_cast<double>(height_)}};
    if (!width_ || !height_) return;
    for (uint32_t child : root_) visible(child, identity, 1, viewport, out);
  }

  // a row's layer and the generation of its pixels
  struct RowKey {
    uint32_t id;
    uint64_t generation;
  };

  // samples every program at epochMs and walks the tree in draw order into frame_program.h rows
  // with surface matrices beside each row's backing id (0 for none) and, when asked, its key.
  // returns true while a program bound to a layer in this pass still moves.
  bool flatten(double epochMs, std::vector<Layer>& rows, std::vector<uint32_t>& backings,
               uint32_t subtree = kRootLayer, std::vector<RowKey>* keys = nullptr) {
    rows.clear();
    backings.clear();
    if (keys) keys->clear();
    bool moving = false;
    if (subtree == kRootLayer || !programs_.empty()) sample(epochMs);
    static const double identity[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    if (subtree != kRootLayer) return walk(subtree, identity, 1, rows, backings, keys);
    for (uint32_t child : root_) moving |= walk(child, identity, 1, rows, backings, keys);
    return moving;
  }

  const GlassMaterials& materials() const { return materials_; }
  // moves whenever a layer's contents or material change
  uint64_t content() const { return content_; }
  uint32_t width() const { return width_; }
  uint32_t height() const { return height_; }
  bool premultiplied() const { return premultiplied_; }
  uint64_t errors() const { return errors_; }
  // the layers the tree holds, the frame layer among them
  size_t layers() const { return layers_.size(); }
  bool frameOnly() const { return layers_.size() == 1 && layers_.contains(kFrameLayer); }
  bool model(uint32_t id, LayerModel& out) const {
    const auto found = layers_.find(id);
    if (found == layers_.end()) return false;
    const auto& layer = found->second;
    out = {layer.kind, layer.parent, layer.model, &layer.children, &layer.paint, &layer.scroll};
    return true;
  }
  const std::vector<uint32_t>& roots() const { return root_; }

  // a transaction that rebuilds this tree on a fresh one, for a host whose history is too long
  // to replay; a program's animations restart from the last command each one took
  void snapshot(std::vector<double>& out) const {
    out.insert(out.end(), {kOpSurface, double(width_), double(height_), premultiplied_ ? 1.0 : 0.0,
                           kOpClock, clockMs_});
    const auto frame = layers_.find(kFrameLayer);
    if (frame == layers_.end()) out.insert(out.end(), {kOpDestroy, double(kFrameLayer)});
    else if (frame->second.parent == kNoLayer)
      out.insert(out.end(), {kOpParent, double(kFrameLayer), kNoParent, -1});
    for (const auto& [id, l] : layers_)
      if (id != kFrameLayer) out.insert(out.end(), {kOpCreate, double(id), double(l.kind)});
    for (const auto& [id, p] : programs_) {
      std::vector<double> records;
#ifndef PEACH_NO_REANIMATED
      for (const auto& [_, command] : commands_)
        if (command.first == id) records.insert(records.end(), command.second.begin(), command.second.end());
#endif
      out.insert(out.end(), {kOpProgram, double(id), p.endEpochMs, double(p.inputSlots.size()),
                             double(records.size()), double(p.words.size())});
      out.insert(out.end(), p.inputSlots.begin(), p.inputSlots.end());
      out.insert(out.end(), records.begin(), records.end());
      out.insert(out.end(), p.words.begin(), p.words.end());
    }
    for (const auto& [id, material] : materials_) {
      if (material->capture) {
        out.insert(out.end(), {kOpCapture, double(id)});
      } else if (!material->variable.empty()) {
        out.insert(out.end(), {kOpVariableBlur, double(id), material->dpr});
        out.insert(out.end(), material->variable.begin(), material->variable.end());
      } else {
        out.insert(out.end(), {kOpMaterial, double(id), material->dpr});
        out.insert(out.end(), material->values.begin(), material->values.end());
      }
    }
    for (const auto& [id, l] : layers_) {
      // a backing's texture comes from its contents and a material's is its own
      const int first = l.kind == kGroupLayer ? kTexture : kTexture + 1;
      out.insert(out.end(), {kOpSetRange, double(id), double(first), double(kBindingCount - first)});
      out.insert(out.end(), l.model + first, l.model + kBindingCount);
      if (l.kind == kBackingLayer && l.model[kTexture] > 0) {
        out.insert(out.end(), {kOpContents, double(id), l.model[kTexture], double(l.generation)});
        out.insert(out.end(), l.model + kSource, l.model + kSource + 4);
      }
      if (l.scrollContent) {
        const auto& scroll = scrollContents_[l.scrollContent - 1];
        out.insert(out.end(), {kOpScrollContent, double(id), double(scroll.node), double(scroll.target), scroll.scale,
                               scroll.x, scroll.y, scroll.width, scroll.height});
      }
      for (const auto& [op, values] : {std::pair{kOpPaint, &l.paint}, std::pair{kOpHitRegions, &l.regions},
                                       std::pair{kOpScrollNode, &l.scroll}}) {
        if (values->empty()) continue;
        out.insert(out.end(), {double(op), double(id), double(values->size())});
        out.insert(out.end(), values->begin(), values->end());
      }
      for (const Bound& b : l.bindings)
        out.insert(out.end(), {kOpBind, double(id), double(b.field), double(b.program), double(b.source), b.factor});
    }
    for (uint32_t child : root_) out.insert(out.end(), {kOpParent, double(child), double(kRootLayer), -1});
    for (const auto& [id, l] : layers_)
      for (uint32_t child : l.children) out.insert(out.end(), {kOpParent, double(child), double(id), -1});
  }
  // every backing a layer names, drawn or not
  template <class F>
  void eachBacking(F&& f) const {
    for (const auto& [_, l] : layers_)
      if (l.kind == kBackingLayer && l.model[kTexture] > 0) f(static_cast<uint32_t>(l.model[kTexture]));
  }

 private:
  static constexpr uint32_t kNoLayer = 0xffffffffu;
  struct Bound {
    int field;
    uint32_t program;
    int value, source;
    double factor;
  };
  struct TreeLayer {
    int kind = kBackingLayer;
    uint32_t parent = kNoLayer;
    std::vector<uint32_t> children;
    double model[kLayerFields] = {};
    uint64_t generation = 0;
    size_t scrollContent = 0;
    std::vector<Bound> bindings;
    std::vector<double> regions;
    std::vector<double> scroll;
    std::vector<double> paint;
  };
  struct ScrollContent {
    uint32_t layer, node, target;
    double scale, x, y, width, height;
    double offsetX = NAN, offsetY = NAN;
    double tx = NAN, ty = NAN;
  };
  struct Program {
    peach_kernel_ir::Kernel kernel;
    std::vector<int> inputSlots;
    // the kernel as its last kOpProgram gave it, before any binding scaled a value
    std::vector<double> words;
    std::vector<double> inputs;
    double endEpochMs = 0;
    bool live = false, dirty = false;
    int sourceCount = 0;
    std::map<std::pair<int, uint64_t>, int> scaled;
  };
  struct Point { double x, y; };
  using Polygon = std::vector<Point>;

  void sample(double epochMs) {
    epochMs += clockMs_;
#ifndef PEACH_NO_REANIMATED
    animations_.step(epochMs);
#endif
    for (auto& [_, p] : programs_) {
      p.live = epochMs < p.endEpochMs;
      if (p.live) {
        if (p.dirty) {
          peach_kernel_ir::compile(p.kernel, static_cast<int>(p.inputs.size()));
          p.dirty = false;
        }
        p.inputs[0] = epochMs;
#ifndef PEACH_NO_REANIMATED
        for (size_t at=0;at<p.inputSlots.size();++at) p.inputs[at+1] = animations_.value(p.inputSlots[at]);
#endif
        peach_kernel_ir::run(p.kernel, p.inputs.data());
      }
    }
  }

  bool presented(const TreeLayer& l, double* fields) const {
    std::copy(l.model, l.model + kLayerFields, fields);
    bool moving = false;
    for (const Bound& b : l.bindings) {
      const auto p = programs_.find(b.program);
      if (p != programs_.end() && p->second.live) {
        fields[b.field] = p->second.kernel.values[b.value];
        moving = true;
      }
    }
    applyScrollContent(l, fields);
    return moving;
  }

  void applyScrollContent(const TreeLayer& l, double* fields) const {
    if (!l.scrollContent) return;
    const auto& scroll = scrollContents_[l.scrollContent - 1];
    if (std::isnan(scroll.tx)) return;
    fields[kMatrix + 12] = scroll.tx + (fields[kMatrix + 12] - l.model[kMatrix + 12]);
    fields[kMatrix + 13] = scroll.ty + (fields[kMatrix + 13] - l.model[kMatrix + 13]);
  }

  static double translation(double origin, double scale, double offset, double travel) {
    return std::clamp(std::round(origin - offset * scale), -travel, 0.0);
  }

  static bool whole(double v, double low, double below) { return v >= low && v < below && v == std::floor(v); }
  static bool layerId(double v) { return whole(v, 0, 4294967296.0); }

 public:
  // the operand count of the op at `at`, which wellFormed has checked
  static size_t operands(const double* ops, size_t at) {
    switch (static_cast<int>(ops[at])) {
      case kOpCreate: return 2;
      case kOpDestroy: return 1;
      case kOpParent: return 3;
      case kOpContents: return 7;
      case kOpSet: return 3;
      case kOpSetRange: return 3 + static_cast<size_t>(ops[at + 3]);
      case kOpProgram:
        return 5 + static_cast<size_t>(ops[at+3]) + static_cast<size_t>(ops[at+4]) + static_cast<size_t>(ops[at+5]);
      case kOpBind: return 5;
      case kOpUnbind: return 2;
      case kOpDropProgram: return 1;
      case kOpMaterial: return 2 + kUIKitValues;
      case kOpSurface: return 3;
      case kOpClock: return 1;
      case kOpVariableBlur: return 2 + kVariableValues;
      case kOpCapture: return 1;
      case kOpScrollContent: return 8;
      case kOpHitRegions:
      case kOpScrollNode:
      case kOpPaint: return 2 + static_cast<size_t>(ops[at + 2]);
    }
    return 0;
  }

 public:
  static bool settable(double field) { return whole(field, kKind + 1, kBindingCount); }

  // whether apply would take the transaction, without applying it
  static bool wellFormed(const double* ops, size_t length, double layerLimit = 4294967296.0) {
    for (size_t at = 0; at < length;) {
      const double code = ops[at];
      if (!whole(code, kOpCreate, kOpScrollContent + 1)) return false;
      const int op = static_cast<int>(code);
      // the counted ops read their count before their length is known
      const size_t fixed = op == kOpSetRange ? 3 : op == kOpProgram ? 5 : op == kOpHitRegions || op == kOpScrollNode || op == kOpPaint ? 2 : 0;
      if (fixed && length - at < 1 + fixed) return false;
      if (op == kOpHitRegions && (!whole(ops[at + 2], 0, 1 << 24) || static_cast<int>(ops[at + 2]) % kHitRegionValues))
        return false;
      if (op == kOpScrollNode && !(ops[at + 2] == 0 || whole(ops[at + 2], kScrollValues, 1 << 24))) return false;
      if (op == kOpPaint && !whole(ops[at + 2], 0, 1 << 24)) return false;
      if (op == kOpSetRange && !whole(ops[at + 3], 1, kLayerFields)) return false;
      if (op == kOpProgram && (!whole(ops[at + 3], 0, 1 << 16) || !whole(ops[at + 4], 0, 1 << 24) || !whole(ops[at + 5], 2, 1 << 24))) return false;
      const size_t n = operands(ops, at);
      if (length - at < 1 + n) return false;
      const double* o = ops + at + 1;
      if (op != kOpProgram && op != kOpDropProgram && op != kOpSurface && op != kOpClock &&
          o[0] >= layerLimit)
        return false;
      if ((op == kOpParent || op == kOpContents) && o[1] >= layerLimit) return false;
      switch (op) {
        case kOpCreate:
          if (!layerId(o[0]) || o[0] <= kFrameLayer || !whole(o[1], kBackingLayer, kGroupLayer + 1)) return false;
          break;
        case kOpDestroy:
        case kOpDropProgram:
          if (!layerId(o[0])) return false;
          break;
        case kOpParent:
          if (!layerId(o[0]) || (o[1] != kNoParent && !layerId(o[1])) || !whole(o[2], -1, 4294967296.0)) return false;
          break;
        case kOpContents:
          if (!layerId(o[0]) || !layerId(o[1]) || !whole(o[2], 0, 9007199254740992.0)) return false;
          for (int k = 3; k < 7; k++)
            if (!std::isfinite(o[k])) return false;
          break;
        case kOpSet:
          if (!layerId(o[0]) || !settable(o[1]) || !std::isfinite(o[2]))
            return false;
          break;
        case kOpSetRange:
          if (!layerId(o[0]) || !settable(o[1]) || !settable(o[1] + o[2] - 1))
            return false;
          for (size_t k = 0; k < static_cast<size_t>(o[2]); k++)
            if (!std::isfinite(o[3 + k])) return false;
          break;
        case kOpProgram: {
          if (!layerId(o[0]) || std::isnan(o[1])) return false;
          const size_t inputs=o[2], animations=o[3], words=o[4];
          const double* records=o+5+inputs;
#ifdef PEACH_NO_REANIMATED
          if (inputs || animations) return false;
#else
          for (size_t i=0;i<inputs;++i) if (!whole(o[5+i],0,2147483648.)) return false;
          for (size_t i=0;i<animations;) {
            if (animations-i < 3 || !whole(records[i],0,4294967296.) || !whole(records[i+1],0,4294967296.) || !whole(records[i+2],8,animations-i-2)) return false;
            const size_t length=records[i+2];
            peach_reanimated_program::Command command;
            if (!peach_reanimated_program::readCommand(records+i+3,length,command)) return false;
            i+=3+length;
          }
#endif
          peach_kernel_ir::Kernel kernel;
          if (peach_kernel_ir::read(records+animations,words,kernel,1+inputs) != words) return false;
          break;
        }
        case kOpBind:
          if (!layerId(o[0]) || !settable(o[1]) ||
              !layerId(o[2]) || !whole(o[3], 0, 1 << 16) || !std::isfinite(o[4]))
            return false;
          break;
        case kOpUnbind:
          if (!layerId(o[0]) || !whole(o[1], 0, kLayerFields)) return false;
          break;
        case kOpMaterial:
          if (!layerId(o[0]) || !(o[1] > 0)) return false;
          for (int k = 0; k < kUIKitValues; k++)
            if (!std::isfinite(o[2 + k])) return false;
          break;
        case kOpCapture:
          if (!layerId(o[0])) return false;
          break;
        case kOpVariableBlur:
          if (!layerId(o[0]) || !(o[1] > 0) || !(o[2 + kVariableFactor] > 0)) return false;
          for (int k = 0; k < kVariableValues; k++)
            if (!std::isfinite(o[2 + k])) return false;
          break;
        case kOpSurface:
          if (!whole(o[0], 0, 16385) || !whole(o[1], 0, 16385)) return false;
          break;
        case kOpClock:
          if (!std::isfinite(o[0])) return false;
          break;
        case kOpScrollContent:
          if (!layerId(o[0]) || !layerId(o[1]) || !layerId(o[2])) return false;
          for (int k = 3; k <= 7; ++k)
            if (!std::isfinite(o[k])) return false;
          if (o[1] && (!o[2] || o[3] <= 0 || o[6] < 0 || o[7] < 0)) return false;
          break;
        case kOpHitRegions:
          if (!layerId(o[0])) return false;
          for (size_t k = 0; k < static_cast<size_t>(o[1]); k += kHitRegionValues) {
            const double* r = o + 2 + k;
            if (!layerId(r[kHitId]) || !layerId(r[kHitFlags]) || r[kHitWidth] < 0 || r[kHitHeight] < 0) return false;
            for (int field = kHitX; field <= kHitHeight; ++field)
              if (!std::isfinite(r[field])) return false;
          }
          break;
        case kOpScrollNode:
          if (!layerId(o[0])) return false;
          if (o[1] > 0) {
            const double* s = o + 2;
            if (!layerId(s[kScrollNodeId]) || (s[kScrollParentNodeId] != -1 && !layerId(s[kScrollParentNodeId]))) return false;
            for (int field = kScrollSlotX; field <= kScrollSlotLayoutRevision; ++field)
              if (!layerId(s[field])) return false;
            if (!(s[kScrollContentWidth] >= 0) || !(s[kScrollContentHeight] >= 0) ||
                !whole(s[kScrollFlags], 0, (kScrollCssHideIndicators << 1) - 1) || !whole(s[kScrollDecelerationKind], 0, 4) ||
                !whole(s[kScrollOverScrollMode], 0, 3) ||
                (!std::isnan(s[kScrollAlwaysBounce]) && s[kScrollAlwaysBounce] != 0 && s[kScrollAlwaysBounce] != 1) ||
                (!std::isnan(s[kScrollSnapToAlignment]) && !whole(s[kScrollSnapToAlignment], 0, 3))) return false;
            for (size_t k = 0; k < static_cast<size_t>(o[1]); k++)
              if (std::isinf(s[k]) || (k >= kScrollValues && !std::isfinite(s[k]))) return false;
          }
          break;
        case kOpPaint:
          if (!layerId(o[0])) return false;
          for (size_t k = 0, count = static_cast<size_t>(o[1]); k < count;) {
            if (count - k < 2 || !whole(o[k + 2], 0, 4294967296.0) ||
                !whole(o[k + 3], 0, double(count - k - 1))) return false;
            const size_t size = static_cast<size_t>(o[k + 3]);
            const double* value = o + k + 4;
            for (size_t field = 0; field < size; ++field) if (!std::isfinite(value[field])) return false;
            const auto rawKind = uint32_t(o[k + 2]);
            const uint32_t kind = rawKind & kPaintKindMask;
            const bool backgroundImage = kind == kPaintBackgroundImageItem;
            const bool gradientMask = o[k + 2] == double(kPaintGradientMaskItem);
            const bool imageMask = o[k + 2] == double(kPaintImageMaskItem);
            const bool image = backgroundImage || imageMask;
            if ((rawKind & kPaintBackgroundClips) && !backgroundImage &&
                kind != kPaintFillItem && kind != kPaintGradientItem) return false;
            if (const auto mode = (rawKind & kPaintBlendMask) >> kPaintBlendShift;
                mode && ((!backgroundImage && kind != kPaintGradientItem) || mode < 14 || mode > 28)) return false;
            if ((rawKind & kPaintNearest) && !backgroundImage &&
                kind != kPaintCssBorderImageItem && kind != kPaintImageItem) return false;
            if (kind == kPaintBorderAreaMaskItem && (size != 2 || !whole(value[0], 0, 2147483648.0)))
              return false;
            if (kind == kPaintBlendedBackgroundItem &&
                (size != 3 || !whole(value[0], 0, 2147483648.0) || !whole(value[2], 0, 2))) return false;
            if (image || gradientMask || kind == kPaintGradientItem) {
              const size_t prefix = imageMask ? 6 : gradientMask ? 5 : 0;
              if (prefix && (!size || (value[0] != 0 && value[0] != 2))) return false;
              if (gradientMask && size == 1) { k += size + 2; continue; }
              if (prefix && (size < prefix || value[3] <= 0 || value[4] <= 0)) return false;
              if (imageMask && !whole(value[5], 0, 2)) return false;
              const size_t length = size - prefix;
              const double* gradient = value + prefix;
              if (image) {
                if ((length != 9 && (!backgroundImage || length != 13)) ||
                    !whole(gradient[0], 1, 4294967296.0)) return false;
              } else if (length < 10 || !whole(gradient[4], 1, (1 << 20) + 1)) return false;
              const size_t stopsEnd = image ? 1 : 5 + size_t(gradient[4]) * 5;
              if (length < stopsEnd) return false;
              const GradientPaintGeometry geometry{stopsEnd, length - stopsEnd};
              if (geometry.size() != geometry.extra || (prefix && geometry.clipped())) return false;
              if (geometry.shaped()) {
                const double shape = gradient[stopsEnd];
                if (shape == double(kGradientRadial)) {
                  if (gradient[2] <= gradient[0] || gradient[3] <= gradient[1]) return false;
                } else if (shape != double(kGradientConic) ||
                    (gradient[2] == gradient[0] && gradient[3] == gradient[1])) return false;
              }
              if (geometry.tiled()) {
                const double* tile = geometry.tile(gradient);
                if (tile[2] <= 0 || tile[3] <= 0 || tile[6] <= 0 || tile[7] <= 0 ||
                    !whole(tile[4], 1, 2147483648.0) || !whole(tile[5], 1, 2147483648.0)) return false;
              }
              if (geometry.clipped() &&
                  std::any_of(geometry.clip(gradient), value + size, [](double inset) { return inset < 0; }))
                return false;
            }
            if (kind == kPaintFillItem &&
                (size != 4 && (size != 8 || std::any_of(value + 4, value + size,
                    [](double inset) { return inset < 0; })))) return false;
            if (o[k + 2] == kPaintPolylineItem) {
              if (size < 15 || !whole(value[10], 2, (1 << 20) + 1) || size != 11 + size_t(value[10]) * 2 ||
                  !whole(value[5], 0, 3) || !whole(value[6], 0, 3) || value[4] < 0 || value[7] < 1 ||
                  value[8] < 0 || value[9] > 1 || value[8] > value[9]) return false;
              for (int channel = 0; channel < 4; ++channel)
                if (value[channel] < 0 || value[channel] > 1) return false;
            }
            if (o[k + 2] == double(kPaintOutlineItem) &&
                (size != 7 || value[0] <= 0 || !whole(value[6], 0, 4))) return false;
            if (o[k + 2] == double(kPaintHideBackfaceItem) && size != 0) return false;
#if defined(__APPLE__)
            if (o[k + 2] == double(kPaintPreserveDepthItem) && size != 0) return false;
            if (kind == kPaintCornerRadiiItem &&
                ((size != 8 && size != 12) ||
                 std::any_of(value, value + 8, [](double radius) { return radius < 0; })))
              return false;
#endif
            if (o[k + 2] == kPaintClipPathItem || o[k + 2] == kPaintBackgroundTextClipItem) {
              if (!size || !whole(value[0], 0, 2) || (size > 1 && value[1] != kClipMove)) return false;
              for (size_t at = 1; at < size;) {
                if (!whole(value[at], kClipMove, kClipClose + 1)) return false;
                at += 1 + kClipCoordinates[int(value[at])];
                if (at > size) return false;
              }
            }
#if defined(__APPLE__)
            if (kind == kPaintCssBorderImageItem || kind == kPaintGeneratedBorderImageItem) {
              const bool generated = kind == kPaintGeneratedBorderImageItem;
              if (size < kBorderImageHeader || size > kBorderImageHeader + 9 * kBorderImagePiece ||
                  (size - kBorderImageHeader) % kBorderImagePiece ||
                  !whole(value[4], generated ? 0 : 1, generated ? 2147483648.0 : 4294967296.0) ||
                  !whole(value[5], 0, 4294967296.0))
                return false;
              for (size_t at = kBorderImageHeader; at < size; at += kBorderImagePiece) {
                const auto* piece = value + at;
                if (piece[6] <= 0 || piece[7] <= 0 || piece[10] <= 0 || piece[11] <= 0 ||
                    !whole(piece[12], 1, 2147483648.0) || !whole(piece[13], 1, 2147483648.0) ||
                    piece[14] <= 0 || piece[15] <= 0) return false;
              }
            }
#endif
            if (o[k + 2] == double(kPaintBackdropItem) && size != 0) return false;
#if defined(__APPLE__)
            if (o[k + 2] == double(kPaintFilterImageItem) && size != 1) return false;
            if (o[k + 2] == double(kPaintRasterMaskItem) &&
                (size != 2 || !whole(value[0], 0, 2147483648.0))) return false;
#endif
            if (o[k + 2] == double(kPaintFilterFillItem)) {
              if (size != 4 && size != 10) return false;
              const auto outsideChannel = [](double channel) { return channel < 0 || channel > 1; };
              if (std::any_of(value, value + 4, outsideChannel) ||
                  (size == 10 && std::any_of(value + 6, value + 10, outsideChannel))) return false;
            }
            k += size + 2;
          }
          break;
      }
      at += 1 + n;
    }
    return true;
  }

 private:
  bool reachesRoot(uint32_t id, uint32_t root = kRootLayer) const {
    while (id != root) {
      const auto found = layers_.find(id);
      if (found == layers_.end()) return false;
      id = found->second.parent;
    }
    return true;
  }

  TreeLayer* find(uint32_t id) {
    const auto found = layers_.find(id);
    return found == layers_.end() ? nullptr : &found->second;
  }

  std::vector<uint32_t>* childrenOf(uint32_t id) {
    if (id == kRootLayer) return &root_;
    TreeLayer* l = find(id);
    return l ? &l->children : nullptr;
  }

  bool create(uint32_t id, int kind) {
    if (id == kRootLayer || layers_.count(id)) return false;
    TreeLayer& l = layers_[id];
    l.kind = kind;
    std::copy(defaults.begin(), defaults.end(), l.model);
    if (kind == kMaterialLayer) l.model[kTexture] = id;
    return true;
  }

  void detach(uint32_t id, TreeLayer& l) {
    if (l.parent == kNoLayer) return;
    if (std::vector<uint32_t>* siblings = childrenOf(l.parent); siblings && !siblings->empty()) {
      if (siblings->back() == id) siblings->pop_back();
      else if (const auto found = std::ranges::find(*siblings, id); found != siblings->end())
        siblings->erase(found);
    }
    l.parent = kNoLayer;
  }

  bool destroy(uint32_t id, std::unordered_set<uint32_t>* parents = nullptr) {
    TreeLayer* l = find(id);
    if (!l) return false;
    if (!parents) detach(id, *l);
    else if (l->parent != kNoLayer) parents->insert(l->parent);
    for (uint32_t child : l->children)
      if (TreeLayer* c = find(child)) c->parent = kNoLayer;
    if (l->scrollContent) unbindScrollContent(*l);
    materials_.erase(id);
    layers_.erase(id);
    content_++;
    return true;
  }

  void unbindScrollContent(TreeLayer& layer) {
    const size_t index = layer.scrollContent - 1;
    if (index != scrollContents_.size() - 1) {
      scrollContents_[index] = scrollContents_.back();
      layers_.at(scrollContents_[index].layer).scrollContent = layer.scrollContent;
    }
    scrollContents_.pop_back();
    layer.scrollContent = 0;
  }

  bool bindScrollContent(uint32_t id, const double* values) {
    TreeLayer* layer = find(id);
    if (!layer || layer->kind != kBackingLayer) return false;
    const auto node = uint32_t(values[0]);
    if (!node) {
      if (layer->scrollContent) unbindScrollContent(*layer);
      return true;
    }
    ScrollContent scroll{id, node, uint32_t(values[1]), values[2], values[3], values[4], values[5], values[6]};
    if (layer->scrollContent) {
      auto& previous = scrollContents_[layer->scrollContent - 1];
      if (previous.node == node && !std::isnan(previous.offsetX)) {
        scroll.offsetX = previous.offsetX;
        scroll.offsetY = previous.offsetY;
        scroll.tx = translation(scroll.x, scroll.scale, scroll.offsetX, scroll.width);
        scroll.ty = translation(scroll.y, scroll.scale, scroll.offsetY, scroll.height);
      }
      previous = scroll;
    } else {
      scrollContents_.push_back(scroll);
      layer->scrollContent = scrollContents_.size();
    }
    return true;
  }

  bool parent(uint32_t id, uint32_t to, double index) {
    TreeLayer* l = find(id);
    if (!l) return false;
    if (to == kNoLayer) {
      detach(id, *l);
      return true;
    }
    // a layer never goes under itself or its own sublayers
    for (uint32_t up = to; up != kRootLayer && up != kNoLayer;) {
      if (up == id) return false;
      TreeLayer* u = find(up);
      if (!u) return false;
      up = u->parent;
    }
    std::vector<uint32_t>* siblings = childrenOf(to);
    if (!siblings) return false;
    if (l->parent == to && !siblings->empty()) {
      const size_t current = index < 0 ? siblings->size() - 1 :
          std::min(siblings->size() - 1, static_cast<size_t>(index));
      if ((*siblings)[current] == id) return true;
    }
    detach(id, *l);
    const size_t at = index < 0 ? siblings->size() : std::min(siblings->size(), static_cast<size_t>(index));
    siblings->insert(siblings->begin() + at, id);
    l->parent = to;
    return true;
  }

  bool set(uint32_t id, int field, const double* values, int count) {
    TreeLayer* l = find(id);
    if (!l) return false;
    // a backing layer's texture is its contents' and a material's its own
    if (field <= kTexture && field + count > kTexture && l->kind != kGroupLayer) return false;
    std::copy(values, values + count, l->model + field);
    return true;
  }

  static int scaledValue(Program& program, int source, double factor) {
    if (factor == 1) return source;
    uint64_t bits;
    std::memcpy(&bits, &factor, sizeof(bits));
    const auto key = std::make_pair(source, bits);
    const auto found = program.scaled.find(key);
    if (found != program.scaled.end()) return found->second;
    const int constant = static_cast<int>(program.kernel.code.size());
    program.kernel.code.push_back({peach_kernel_ir::kConst, 0, 0, 0, factor});
    program.kernel.code.push_back({peach_kernel_ir::kMul, source, constant, 0, 0});
    program.dirty = true;
    program.scaled.emplace(key, constant + 1);
    return constant + 1;
  }

  void program(uint32_t id, double endEpochMs, const double* data) {
    Program& p = programs_[id];
    const size_t inputs=data[0], animations=data[1], words=data[2];
    p.inputSlots.assign(data+3,data+3+inputs);
    p.inputs.resize(1+inputs);
    const double* records=data+3+inputs;
#ifndef PEACH_NO_REANIMATED
    for (size_t at=0;at<animations;) {
      const uint64_t owner=uint64_t(records[at]) | (uint64_t(records[at+1])<<32);
      const size_t length=records[at+2];
      peach_reanimated_program::Command command;
      peach_reanimated_program::readCommand(records+at+3,length,command);
      animations_.apply(owner,std::move(command));
      commands_[owner] = {id, std::vector<double>(records+at, records+at+3+length)};
      at+=3+length;
    }
#endif
    peach_kernel_ir::read(records+animations,words,p.kernel,1+inputs);
    p.words.assign(records+animations, records+animations+words);
    p.sourceCount = static_cast<int>(p.kernel.code.size());
    p.endEpochMs = endEpochMs;
    p.scaled.clear();
    p.dirty = false;
    for (auto& [_, l] : layers_) {
      l.bindings.erase(std::remove_if(l.bindings.begin(), l.bindings.end(),
                                      [&](const Bound& b) { return b.program == id && b.source >= p.sourceCount; }),
                       l.bindings.end());
      for (auto& binding : l.bindings)
        if (binding.program == id) binding.value = scaledValue(p, binding.source, binding.factor);
    }
  }

  void unbind(TreeLayer& l, int field) {
    l.bindings.erase(std::remove_if(l.bindings.begin(), l.bindings.end(),
                                    [&](const Bound& b) { return b.field == field; }),
                     l.bindings.end());
  }

  bool bind(uint32_t id, int field, uint32_t program, int value, double factor) {
    TreeLayer* l = find(id);
    const auto p = programs_.find(program);
    if (!l || p == programs_.end() || value >= p->second.sourceCount) return false;
    if (field == kTexture && l->kind != kGroupLayer) return false;
    unbind(*l, field);
    l->bindings.push_back({field, program, scaledValue(p->second, value, factor), value, factor});
    return true;
  }

  // translation in the parent's space, then the matrix, then scale about the anchor, all under the
  // parent's
  static void surfaceMatrix(const double* f, const double* parentMatrix, double* out) {
    const double s = f[kScale], ax = f[kAnchorX], ay = f[kAnchorY];
    const double local[16] = {s, 0, 0, 0, 0, s, 0, 0, 0, 0, 1, 0, ax - s * ax, ay - s * ay, 0, 1};
    const double moved[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, f[kTranslateX], f[kTranslateY], 0, 1};
    multiply(f + kMatrix, local, out);
    multiply(moved, out, out);
    multiply(parentMatrix, out, out);
  }

  void hit(uint32_t id, const double* parentMatrix, double x, double y, std::vector<Hit>& out) const {
    const auto found = layers_.find(id);
    if (found == layers_.end()) return;
    const TreeLayer& l = found->second;
    double m[16];
    if (l.scrollContent) {
      double fields[kLayerFields];
      std::copy(l.model, l.model + kLayerFields, fields);
      applyScrollContent(l, fields);
      surfaceMatrix(fields, parentMatrix, m);
    } else surfaceMatrix(l.model, parentMatrix, m);
    // the layer point on the z = 0 plane that m projects to x, y
    const double a = m[0] - x * m[3], b = m[4] - x * m[7], c = m[1] - y * m[3], d = m[5] - y * m[7];
    const double det = a * d - b * c;
    if (det == 0) return;
    const double ex = x * m[15] - m[12], ey = y * m[15] - m[13];
    const double u = (ex * d - b * ey) / det, v = (a * ey - ex * c) / det;
    const bool inside = u >= 0 && v >= 0 && u < l.model[kWidth] && v < l.model[kHeight];
    if (inside || (l.kind != kGroupLayer && l.scroll.empty()))
      for (auto child = l.children.rbegin(); child != l.children.rend(); ++child) hit(*child, m, x, y, out);
    for (size_t at = l.regions.size(); at >= kHitRegionValues; at -= kHitRegionValues) {
      const double* r = l.regions.data() + at - kHitRegionValues;
      if (static_cast<uint32_t>(r[kHitFlags]) & kHitVisibilityOnly) continue;
      if (u >= r[kHitX] && v >= r[kHitY] && u < r[kHitX] + r[kHitWidth] && v < r[kHitY] + r[kHitHeight])
        out.push_back({Hit::kRegion, id, r[kHitId], r[kHitFlags], u, v});
    }
    if (inside && !l.scroll.empty())
      out.push_back({Hit::kScroll, id, l.scroll[kScrollNodeId], l.scroll[kScrollFlags], u, v});
  }

  static Polygon rectangle(const double* m, double x, double y, double width, double height) {
    if (!(width > 0 && height > 0)) return {};
    Polygon points;
    for (const Point p : {Point{x, y}, Point{x + width, y}, Point{x + width, y + height}, Point{x, y + height}}) {
      const double w = m[3] * p.x + m[7] * p.y + m[15];
      if (!(w > 0)) return {};
      points.push_back({(m[0] * p.x + m[4] * p.y + m[12]) / w,
                        (m[1] * p.x + m[5] * p.y + m[13]) / w});
    }
    return points;
  }

  static double side(Point a, Point b, Point p) {
    return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x);
  }

  static Polygon intersect(Polygon points, const Polygon& clip) {
    if (clip.size() < 3) return {};
    double area = 0;
    for (size_t i = 0; i < clip.size(); ++i) {
      const Point a = clip[i], b = clip[(i + 1) % clip.size()];
      area += a.x * b.y - a.y * b.x;
    }
    if (area == 0) return {};
    const double direction = area > 0 ? 1 : -1;
    for (size_t i = 0; i < clip.size() && !points.empty(); ++i) {
      Polygon next;
      const Point a = clip[i], b = clip[(i + 1) % clip.size()];
      Point previous = points.back();
      double before = direction * side(a, b, previous);
      for (Point p : points) {
        const double after = direction * side(a, b, p);
        if ((before >= 0) != (after >= 0)) {
          const double t = before / (before - after);
          next.push_back({previous.x + t * (p.x - previous.x), previous.y + t * (p.y - previous.y)});
        }
        if (after >= 0) next.push_back(p);
        previous = p;
        before = after;
      }
      points = std::move(next);
    }
    return points;
  }

  void visible(uint32_t id, const double* parentMatrix, double parentOpacity, const Polygon& clip,
               std::vector<VisibleRegion>& out) const {
    const auto found = layers_.find(id);
    if (found == layers_.end()) return;
    const TreeLayer& l = found->second;
    double fields[kLayerFields], matrix[16];
    presented(l, fields);
    const double opacity = parentOpacity * fields[kOpacity];
    if (!(opacity > 0)) return;
    surfaceMatrix(fields, parentMatrix, matrix);
    const auto add = [&](Hit::Kind kind, double regionId, double flags, double x, double y, double w, double h) {
      const Polygon points = intersect(rectangle(matrix, x, y, w, h), clip);
      if (points.size() < 3) return;
      double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
      for (Point p : points) {
        left = std::min(left, p.x);
        top = std::min(top, p.y);
        right = std::max(right, p.x);
        bottom = std::max(bottom, p.y);
      }
      if (right > left && bottom > top)
        out.push_back({kind, id, regionId, flags, left, top, right - left, bottom - top, opacity});
    };
    for (size_t at = 0; at < l.regions.size(); at += kHitRegionValues) {
      const double* r = l.regions.data() + at;
      add(Hit::kRegion, r[kHitId], r[kHitFlags], r[kHitX], r[kHitY], r[kHitWidth], r[kHitHeight]);
    }
    if (!l.scroll.empty())
      add(Hit::kScroll, l.scroll[kScrollNodeId], l.scroll[kScrollFlags], 0, 0, fields[kWidth], fields[kHeight]);
    const Polygon below = l.kind == kGroupLayer || !l.scroll.empty()
                              ? intersect(rectangle(matrix, 0, 0, fields[kWidth], fields[kHeight]), clip)
                              : clip;
    if (below.empty()) return;
    for (uint32_t child : l.children) visible(child, matrix, opacity, below, out);
  }

  bool walk(uint32_t id, const double* parentMatrix, double parentOpacity, std::vector<Layer>& rows,
            std::vector<uint32_t>& backings, std::vector<RowKey>* keys) {
    TreeLayer* l = find(id);
    if (!l) return false;
    Layer row;
    bool moving = presented(*l, row.fields);
    double* f = row.fields;
    f[kKind] = l->kind;
    f[kBindingCount] = 0;
    // the row carries its surface matrix, which is also the space its sublayers draw in
    double below[16];
    surfaceMatrix(f, parentMatrix, below);
    std::copy(below, below + 16, f + kMatrix);
    f[kScale] = 1;
    f[kTranslateX] = f[kTranslateY] = 0;
    const bool group = l->kind == kGroupLayer;
    const double own = f[kOpacity];
    f[kOpacity] = own * parentOpacity;
    rows.push_back(row);
    backings.push_back(l->kind == kBackingLayer ? static_cast<uint32_t>(f[kTexture]) : 0);
    if (keys) keys->push_back({id, l->generation});
    const double inherited = group ? 1 : own * parentOpacity;
    const double local[16] = {1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
    const double* childMatrix = group && f[kTexture] == kSurfaceGroup ? local : below;
    for (uint32_t child : l->children) moving |= walk(child, childMatrix, inherited, rows, backings, keys);
    if (group) {
      Layer end;
      end.fields[kKind] = kGroupEnd;
      rows.push_back(end);
      backings.push_back(0);
      if (keys) keys->push_back({id, 0});
    }
    return moving;
  }

  std::unordered_map<uint32_t, TreeLayer> layers_;
  std::vector<ScrollContent> scrollContents_;
  std::unordered_map<uint32_t, Program> programs_;
#ifndef PEACH_NO_REANIMATED
  std::vector<int> animationInputs_;
  // each animation's last command and the program that carried it, for snapshot
  std::map<uint64_t, std::pair<uint32_t, std::vector<double>>> commands_;
  peach_reanimated_program::Store& animations_ = peach_reanimated_program::realmStore();
#endif
  std::vector<uint32_t> root_;
  GlassMaterials materials_;
  uint64_t content_ = 0;
  uint64_t errors_ = 0;
  double clockMs_ = 0;
  uint32_t width_ = 0, height_ = 0;
  bool premultiplied_ = false;
};

}  // namespace peach_composite

#endif  // PEACH_COMPOSITE_LAYER_TREE_H_

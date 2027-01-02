#include "core.h"
#include "../../native/core/style/visual_style.h"
#include "bridge-records.h"
#include "dom_host.h"
#include "../../native/animation/animation_clock.h"
#include "../../native/core/dom/geometry.h"
#include "../../native/core/host_now.h"
#include "../value/values.h"
#include "../paint/polyline.h"
#include "../input/host_scroll.h"
#include "../style/paint_style.h"
#include "../style/transform_style.h"
#include "../style/border_style.h"
#include "../style/shadow_style.h"
#include "../style/text_style.h"
#include "../style/outline_style.h"
#include "../style/visual_style.h"
#include "../../native/core/style/cascade/rule_set.h"
#include "../text/text_record.h"
#include "../accessibility/accessibility.h"
#include "../mount/stream.h"
#include "../peach_core_mount.h"
#ifndef __EMSCRIPTEN__
#include "../peach_core_world.h"
#endif
#include "../../native/core/style/gradient_style.h"
#include "../../native/core/style/color_parse.h"
#include "../../native/core/style/style_entries.h"
#include "../../native/core/style/style_snapshot.h"
#include "../../native/core/style/slot_records.h"
#include "../../native/core/style/style_store.h"
#include "../../native/core/scene_slots.h"
#include "../../native/core/txn.h"
#include "../../native/layout/block_layout.h"
#include "../../native/layout/grid_layout.h"
#include "../../native/layout/layout.h"
#include "../../native/paint/walk_order.h"
#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(__APPLE__) && TARGET_OS_IOS
#include "../../native/paint/css_backdrop.h"
#endif
#include "peach_core_closure_fields.h"
#include "../../native/scene_table.h"
#include "../../native/scene_transform.h"

#include <algorithm>
#include <initializer_list>
#include <utility>
#include <cmath>
#include <cstring>
#include <forward_list>
#include <new>
#include <unordered_set>

using namespace peach_scene;
using namespace peach_core_impl;
using peach_core_scene::Payload;
using peach_core_scene::State;

extern "C" {
void peach_scene_set_buffers(const int32_t*, const double*, const float*);
void peach_layout_node_new(int32_t, float, int);
void peach_layout_node_free(int32_t);
int peach_layout_bind(uint64_t, int32_t, int, double, int);
float* peach_layout_values();
uint8_t* peach_layout_units();
uint8_t* peach_layout_enums();
void peach_layout_apply(int32_t);
int32_t* peach_layout_children_input(uint32_t);
uint32_t peach_layout_sync_children(int32_t);
int32_t* peach_layout_removed_children();
int32_t peach_layout_owner(int32_t);
void peach_layout_calculate(int32_t, float, float, int);
const char* peach_layout_take_error();
double* peach_layout_commit(double, double, double);
void peach_scene_drop_leaf(int);
void peach_scene_child_order_changed(int);
void peach_scene_bounds_changed(int);
}

namespace {
peach_core* owner = nullptr;

// typed hosts consume native resize wakes and scene row plans.
#ifdef __EMSCRIPTEN__
constexpr bool kTypedHost = false;
#else
constexpr bool kTypedHost = true;
#endif

Surface* findSurface(peach_core* core, peach_surface id) {
  if (!core || !id) return nullptr;
  const auto found = core->surfaces.find(id);
  return found == core->surfaces.end() ? nullptr : found->second.get();
}

peach_node handleOf(peach_core* core, int slot) { return core->table->handle(slot); }
int32_t* ints(peach_core* core, int slot) { return core->table->integers(slot); }
double* lanes(peach_core* core, int slot) { return core->table->doubles(slot); }
bool validDevice(const peach_device* device) {
  return device && (device->personality >= PEACH_PERSONALITY_NONE && device->personality <= PEACH_PERSONALITY_ANDROID) &&
    std::isfinite(device->width) && std::isfinite(device->height) &&
    std::isfinite(device->scale) && device->width > 0 &&
    device->height > 0 && device->scale > 0 && device->scale <= 4 &&
    std::all_of(std::begin(device->corner_radii), std::end(device->corner_radii),
                [](double radius) { return std::isfinite(radius) && radius >= 0; });
}

void hookBuffers(void* user, size_t count, int32_t* integers, double* doubles, float* floats,
                 const peach_core_scene::NodeRecordReadSlot*) {
  auto* core = static_cast<peach_core*>(user);
  core->cold.resize(count);
  peach_scene_set_buffers(integers, doubles, floats);
}
void hookAdopt(void* user, int slot) {
  auto* core = static_cast<peach_core*>(user);
  const auto kind = core->table->slot(slot).kind;
  const bool text = kind == PEACH_NODE_TEXT;
  peach_layout_node_new(slot, core->active->device.scale, text || kind == PEACH_NODE_LEAF);
  if (kind == PEACH_NODE_LEAF && core->leafMeasurer.measure)
    peach_layout_text_policy(slot, peach_layout::kMeasureHost, core->active->device.scale);
  ints(core, slot)[kTag] = static_cast<int32_t>(core->table->slot(slot).generation);
  if (text) ints(core, slot)[kFlags] |= kTextNode;
  if (kind == PEACH_NODE_IMAGE) {
    ints(core, slot)[kFlags] |= kImageNode;
    peach_layout::setReplacedSize(slot, 0, 0);
  }
  if (kind == PEACH_NODE_SCROLL) {
    core->active->nativeScrollNodes.push_back(slot);
    ints(core, slot)[kFlags] |= kOverflowClip | kVerticalScroll;
  }
  ints(core, slot)[kPaintKind] = text ? kKindText : kind == PEACH_NODE_IMAGE ? kKindImage : kKindBox;
  ints(core, slot)[kPaintBits] = kPaintAntialias | kPaintSizeFree;
  // the walk clips by paint bit: ios at the border box, android at the padding edge
  if (core->table->slot(slot).kind == PEACH_NODE_SCROLL)
    ints(core, slot)[kPaintBits] |= kPaintClip | (core->active->device.personality == PEACH_PERSONALITY_ANDROID ? 0 : kPaintClipBorderBox);
  lanes(core, slot)[kOpacity] = 1;
  lanes(core, slot)[kBoundedVersion] = -1;
  lanes(core, slot)[kShape] = lanes(core, slot)[kFillShape] = -1;
  peach_layout_bind(handleOf(core, slot), ints(core, slot)[kTag], 0, core->active->device.scale, 0);
  paintStyleAdopt(core, slot);
  transformStyleAdopt(core, slot);
  core->cold[slot].layoutDirty = true;
  core->active->layoutDirty.push_back(slot);
  if (text) {
    if (!(core->table->slot(slot).record->flags & peach_core_scene::kGeneratedContent))
      core->active->textNodes.insert(slot);
    markTextDirty(core, slot);
  }
  markLayoutPaint(core, slot);
  layersChanged(core, slot);
}
bool hookAllowsChildren(void* user, int parent) {
  const auto kind = static_cast<peach_core*>(user)->table->slot(parent).kind;
  // a text node's children are its spans and inline views (core-abi text-v1)
  return kind != PEACH_NODE_IMAGE && kind != PEACH_NODE_LEAF && kind != PEACH_NODE_VECTOR;
}
void skipContentChild(peach_core* core, int child, bool hidden) {
  auto& node = core->cold[child];
  if (node.hiddenByParent == hidden) return;
  node.hiddenByParent = hidden;
  if (!node.layoutDirty) core->active->layoutDirty.push_back(child);
  node.layoutDirty = true;
  const auto& layout = node.layout();
  const auto key = peach_core_style::k_display;
  const uint32_t unit = hidden || layout.unit[key] ? PEACH_STYLE_NUMBER : PEACH_STYLE_UNSET;
  const peach_style_entry display{PEACH_FIELD_display,
      unit,
      {hidden ? PEACH_ENUM_display_none : layout.value[key], 0, 0, 0}};
  painterStyle(core, child, display, 1);
  peach_scene_child_order_changed(child);
  layersChanged(core, child);
}
void hookChildren(void* user, int parent, const int32_t* children, size_t count) {
  auto* core = static_cast<peach_core*>(user);
  ++core->topologyRevision;
#ifndef PEACH_NO_CSS_CASCADE
  cssStyleChildren(core, parent);
#endif
  // a text node lays out as one measured leaf: its nested Text children are
  // spans of its record and paint nothing themselves
  const bool text = core->table->slot(parent).kind == PEACH_NODE_TEXT;
  markLayoutPaint(core, parent);
  layersChanged(core, parent);
  const bool hidden = core->cold[parent].contentsHidden;
  for (size_t index = 0; index < count; ++index) {
    const int child = children[index];
    skipContentChild(core, child, hidden);
    if (core->table->slot(child).kind == PEACH_NODE_TEXT) {
      const auto paintKind = text ? kKindSkip : kKindText;
      if (ints(core, child)[kPaintKind] != paintKind) {
        ints(core, child)[kPaintKind] = paintKind;
        markTextDirty(core, child);
        markLayoutPaint(core, child);
      }
    }
    if (!text) {
      core->cold[child].textAttachmentClipped = false;
      if (peach_layout_owner(child) != parent) {
        core->active->transformReparented.push_back(child);
        cssProjectionSubtreeChanged(core, child);
      }
    }
  }
  if (text) {
    markTextDirty(core, parent);
    count = 0;
  }
  if (count) std::memcpy(peach_layout_children_input(static_cast<uint32_t>(count)), children, count * sizeof *children);
  else peach_layout_children_input(0);
  const auto removed = peach_layout_sync_children(parent);
  const int32_t* detached = peach_layout_removed_children();
  for (uint32_t index = 0; index < removed; ++index) {
    core->active->transformReparented.push_back(detached[index]);
    cssProjectionSubtreeChanged(core, detached[index]);
  }
  peach_scene_child_order_changed(parent);
  paintStyleChildren(core, parent, count);
}
void hookRetire(void* user, int slot, bool wasLive) {
  auto* core = static_cast<peach_core*>(user);
  valuesRetire(core, handleOf(core, slot));
  if (!core->textLinks.empty()) core->textLinks.erase(handleOf(core, slot));
  if (core->cold[slot].observe & PEACH_CLOSURE_WHEEL) --core->active->wheelObservers;
#if defined(__APPLE__)
  if (core->cold[slot].activityHidden) --core->active->hiddenActivityRoots;
#endif
  if (wasLive) {
    ++core->topologyRevision;
    core->active->inputPagers.erase(slot);
    const auto kind = core->table->slot(slot).kind;
    if (kind == PEACH_NODE_TEXT) core->active->textNodes.erase(slot);
    if (kind == PEACH_NODE_IMAGE && !core->active->recycledImages.empty())
      core->active->recycledImages.erase(slot);
    if (kind == PEACH_NODE_SCROLL) std::erase(core->active->nativeScrollNodes, slot);
#ifndef PEACH_NO_CSS_CASCADE
    cssStyleRetire(core, slot);
#endif
    nestedRetire(core, handleOf(core, slot));
    cssPositionRetire(core, slot);
    layersRetire(core, slot);
    core->active->input->retire(slot);
#ifndef __EMSCRIPTEN__
    if (const auto node = handleOf(core, slot); core->active->worlds.erase(node))
      std::erase_if(core->active->worldPointers, [node](const auto& entry) { return entry.second == node; });
#endif
    recognizersRetire(core, slot);
    peach_scene_drop_leaf(slot);
    peach_layout_node_free(slot);
    peach_grid::retireStyle(slot);
    peach_style_store::resetAuthored(slot);
  }
  listRetire(core, slot);
  polylineRetire(core, slot);
  paintStyleRetire(core, slot);
  transformStyleRetire(core, slot);
  borderStyleRetire(core->borderStyles, slot);
  shadowStyleRetire(core->shadowStyles, slot);
  textStyleRetire(core->textStyles, slot);
  textRecordRetire(core, slot);
  outlineStyleRetire(core->outlineStyles, slot);
  visualStyleRetire(core->visualStyles, slot);
  focusRetire(core, slot);
  imageRetire(core, slot);
  painterRetire(core, slot);
  if (!core->scrollContentPadding.empty()) core->scrollContentPadding.erase(slot);
  if (!core->interactionTags.empty()) core->interactionTags.erase(slot);
  if (!core->domListen.empty()) core->domListen.erase(slot);
  if (!core->active->scrollAnchors.empty()) core->active->scrollAnchors.erase(slot);
  if (!core->active->layoutScrollAnchors.empty()) core->active->layoutScrollAnchors.erase(slot);
  if (!core->active->scrollShifts.empty()) core->active->scrollShifts.erase(slot);
  if (!core->active->scrollKeyboardInsets.empty()) core->active->scrollKeyboardInsets.erase(slot);
  core->layoutStyles.release(core->cold[slot].layoutStyle);
  core->cold[slot] = Cold{};
}

bool textPaintField(uint32_t field) {
  switch (field) {
    case PEACH_FIELD_filter:
    case PEACH_FIELD_backdropFilter:
    case PEACH_FIELD_clipPath:
    case PEACH_FIELD_maskComposite:
      return true;
    default:
      return false;
  }
}
bool validPaint(const peach_closure_style_entry& entry, std::string_view text) {
  switch (entry.field) {
    case PEACH_FIELD_backgroundColor: return validColor(entry);
    case PEACH_FIELD_imageRendering:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER &&
          entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_imageRendering_COUNT &&
          std::trunc(entry.value[0]) == entry.value[0]);
    case PEACH_FIELD_filter:
    case PEACH_FIELD_backdropFilter:
      return entry.unit == PEACH_STYLE_UNSET || entry.unit == PEACH_STYLE_TEXT ||
          (entry.unit == PEACH_STYLE_NUMBER && entry.value[3] == 0 &&
           ((entry.value[2] == 0 && (entry.value[1] == 0 || entry.value[1] == 1)) ||
            (entry.value[2] == 1 && entry.value[0] >= 0)));
    case PEACH_FIELD_tableLayout:
    case PEACH_FIELD_borderCollapse:
    case PEACH_FIELD_captionSide:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER &&
          (entry.value[0] == 0 || entry.value[0] == 1));
    case PEACH_FIELD_borderSpacing:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER &&
          entry.value[0] >= 0 && entry.value[1] >= 0 &&
          std::isfinite(static_cast<float>(entry.value[0])) && std::isfinite(static_cast<float>(entry.value[1])));
    case PEACH_FIELD__tableSpan:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER &&
          entry.value[0] >= 1 && entry.value[0] <= 1000 && entry.value[1] >= 0 && entry.value[1] <= 65534 &&
          std::trunc(entry.value[0]) == entry.value[0] && std::trunc(entry.value[1]) == entry.value[1]);
    case PEACH_FIELD__tableHiddenBorders:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER &&
          entry.value[0] >= 0 && entry.value[0] <= 15 && std::trunc(entry.value[0]) == entry.value[0]);
    case PEACH_FIELD__cssReplacedSize:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER &&
          entry.value[0] >= 0 && entry.value[1] >= 0 && entry.value[2] >= 0);
    case PEACH_FIELD__cssReplacedRatio:
      return entry.unit == PEACH_STYLE_UNSET || (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] > 0);
    case PEACH_FIELD_initialLetter:
      return peach_block::kInlineLayout && (entry.unit == PEACH_STYLE_UNSET ||
          (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] >= 1 && entry.value[0] <= 2147483647 &&
           entry.value[1] >= 1 && entry.value[1] <= 2147483647 && std::trunc(entry.value[1]) == entry.value[1] &&
           entry.value[2] >= 0 && entry.value[2] <= 3 && std::trunc(entry.value[2]) == entry.value[2] &&
           entry.value[3] == 0));
    case PEACH_FIELD_shapeOutside:
      return entry.unit == PEACH_STYLE_UNSET ||
          (entry.unit == PEACH_STYLE_TEXT && (!peach_block::kInlineLayout || peach_block::parseFloatShape(text).has_value()));
    case PEACH_FIELD_shapeMargin:
      return entry.unit == PEACH_STYLE_UNSET || ((entry.unit == PEACH_STYLE_POINT || entry.unit == PEACH_STYLE_PERCENT) &&
          entry.value[0] >= 0 && std::isfinite(static_cast<float>(entry.value[0])));
    default:
      if (textPaintField(entry.field)) return entry.unit == PEACH_STYLE_UNSET || entry.unit == PEACH_STYLE_TEXT;
      if (paintStyleOwns(entry)) return paintStyleValid(entry);
      if (transformStyleOwns(entry)) return transformStyleValid(entry);
      if (borderStyleOwns(entry)) return borderStyleValid(entry);
      if (shadowStyleOwns(entry)) return shadowStyleValid(entry);
      if (textStyleOwns(entry)) return textStyleValid(entry, text);
      if (outlineStyleOwns(entry)) return outlineStyleValid(entry);
      if (visualStyleOwns(entry)) return visualStyleValid(entry);
      return imageStyleValid(entry);
  }
}
bool isCanvasStyleField(uint32_t field) {
  return field == PEACH_FIELD__canvasRole || field == PEACH_FIELD__canvasMinZoom ||
         field == PEACH_FIELD__canvasCaptionLift || field == PEACH_FIELD__canvasRimShadowZoom ||
         field == PEACH_FIELD__canvasOutlineWidth || field == PEACH_FIELD__canvasOutlineRadius ||
         field == PEACH_FIELD__canvasOutlineMaxRadius || field == PEACH_FIELD__canvasLabelWidth ||
         field == PEACH_FIELD__canvasLabelClearance;
}
// a canvas camera, anchor or sprite layer and its label metrics, read by the paint walk and the
// layer mount's anchor projection (native/scene_paint_matrix.h)
void applyCanvasStyle(peach_core* core, int slot, const peach_closure_style_entry& entry) {
  const bool unset = entry.unit == PEACH_STYLE_UNSET;
  const auto value = static_cast<float>(entry.value[0]);
  auto facts = peach_paint::nodeFacts(slot);
  if (entry.field == PEACH_FIELD__canvasRole) {
    const auto role = unset ? PEACH_ENUM__canvasRole_none : static_cast<uint32_t>(entry.value[0]);
    facts.noteScale = role == PEACH_ENUM__canvasRole_camera ? peach_paint::CanvasNoteScale::camera
        : role == PEACH_ENUM__canvasRole_anchor ? peach_paint::CanvasNoteScale::anchor
        : peach_paint::CanvasNoteScale::none;
  } else {
    auto props = peach_paint::canvasProps(slot);
    switch (entry.field) {
      case PEACH_FIELD__canvasMinZoom: props.minZoom = unset ? 0 : value; break;
      case PEACH_FIELD__canvasCaptionLift: props.captionLift = unset ? 0 : value; break;
      case PEACH_FIELD__canvasRimShadowZoom: props.rimShadowZoom = unset ? 0 : value; break;
      case PEACH_FIELD__canvasOutlineWidth: props.outlineWidth = unset ? 0 : value; break;
      case PEACH_FIELD__canvasOutlineRadius: props.outlineRadius = unset ? 0 : value; break;
      case PEACH_FIELD__canvasOutlineMaxRadius: props.outlineMaxRadius = unset ? -1 : std::max(0.0f, value); break;
      case PEACH_FIELD__canvasLabelWidth: props.labelWidth = unset ? -1 : value; break;
      case PEACH_FIELD__canvasLabelClearance: props.labelClearance = unset ? INFINITY : value; break;
    }
    peach_paint::setCanvasProps(slot, props);
    facts.canvasOutline = props.outlineWidth > 0;
  }
  peach_paint::setPaintNode(slot, facts);
  if (entry.field == PEACH_FIELD__canvasRole) transformStyleAnchor(core, slot);
  layersChanged(core, slot);
}
bool validStyle(const peach_closure_style_entry& entry, std::string_view text) {
  for (double value : entry.value) if (!std::isfinite(value)) return false;
  if (entry.field == PEACH_FIELD__canvasRole)
    return entry.unit == PEACH_STYLE_UNSET ||
           (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] >= 0 &&
            entry.value[0] < PEACH_ENUM__canvasRole_COUNT &&
            std::trunc(entry.value[0]) == entry.value[0]);
  if (isCanvasStyleField(entry.field))
    return entry.unit == PEACH_STYLE_UNSET || entry.unit == PEACH_STYLE_NUMBER;
  if (entry.field == PEACH_FIELD__cssLayout)
    return entry.unit == PEACH_STYLE_UNSET ||
           (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] == 1);
  if (entry.field == PEACH_FIELD_userSelect)
    return entry.unit == PEACH_STYLE_UNSET ||
           (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] >= 0 &&
            entry.value[0] < PEACH_ENUM_userSelect_COUNT &&
            std::trunc(entry.value[0]) == entry.value[0]);
  if (entry.field == PEACH_FIELD_containerType)
    return entry.unit == PEACH_STYLE_UNSET ||
           (entry.unit == PEACH_STYLE_NUMBER && entry.value[0] >= 0 &&
            entry.value[0] < PEACH_ENUM_containerType_COUNT &&
            std::trunc(entry.value[0]) == entry.value[0]);
  const auto key = peach_core_style::layoutKey(entry.field);
  if (key == peach_core_style::kLayoutKeyCount) return validPaint(entry, text);
  peach_core_style::Authored scratch;
  peach_core_style::clear(scratch);
  return entry.unit <= PEACH_STYLE_UNSET && peach_core_style::set(scratch, key, entry.unit, entry.value[0]);
}
// each head entry of a style record with the entries its payload spans, or
// false when the record overruns; an unaligned record is walked from a copy
template <class Visit>
bool walkStyle(const uint8_t* bytes, size_t len, Visit visit) {
  if (!len) return true;
  if (len % sizeof(peach_style_entry)) return false;
  const size_t count = len / sizeof(peach_style_entry);
  std::vector<peach_style_entry> copy;
  const auto* entries = reinterpret_cast<const peach_style_entry*>(bytes);
  if (reinterpret_cast<uintptr_t>(bytes) % alignof(peach_style_entry)) {
    copy.resize(count);
    std::memcpy(copy.data(), bytes, len);
    entries = copy.data();
  }
  for (size_t index = 0; index < count;) {
    const size_t span = peach_style_store::styleSpan(entries + index, count - index);
    if (!span || !visit(entries[index], span)) return false;
    index += span;
  }
  return true;
}
enum class StyleRoute : uint8_t { General, Transform, Select, Grid, BoxShadow, Gradient, Painter, Shape };
enum class StampStore : uint8_t { None, Layout, Text };

struct StyleWrite {
  size_t offset, count;
  peach_closure_style_entry entry;
  StyleRoute route = StyleRoute::General;
  peach_grid::Field grid = peach_grid::Field::None;
  peach_core_style::BoxStyle box = peach_core_style::BoxStyle::None;
  peach_core_style::LayoutKey layout = peach_core_style::kLayoutKeyCount;
  // the per-node record a stamped node takes this write's value from, when it has no other effect
  StampStore stamp = StampStore::None;
};

// the follow-up text paint a css text field queues for its node
CssTextPaint cssTextPaintFor(uint32_t field, bool textNode) {
  switch (field) {
    case PEACH_FIELD_textDecorationLine: case PEACH_FIELD_textDecorationStyle:
    case PEACH_FIELD_textDecorationThickness: case PEACH_FIELD_textDecorationColor:
    case PEACH_FIELD_textUnderlineOffset:
      return CssTextPaint::Decoration;
    case PEACH_FIELD_color: case PEACH_FIELD_textFillColor:
      return textNode ? CssTextPaint::Tint : CssTextPaint::None;
    case PEACH_FIELD_textShadowColor: case PEACH_FIELD_textShadowOffset: case PEACH_FIELD_textShadowRadius:
    case PEACH_FIELD_WebkitFontSmoothing:
      return textNode ? CssTextPaint::Face : CssTextPaint::None;
    default:
      return CssTextPaint::None;
  }
}

// a layout field whose write reaches past the node's layout record
bool layoutFieldFollowsUp(const peach_closure_style_entry& entry) {
  switch (entry.field) {
    case PEACH_FIELD_display: case PEACH_FIELD_position: case PEACH_FIELD_boxSizing:
    case PEACH_FIELD_overflow: case PEACH_FIELD_direction:
      return true;
    default:
      return borderStyleOwns(entry);
  }
}

StyleWrite prepareStyleWrite(peach_core* core, const peach_style_entry& head,
                             size_t offset, size_t count) {
  StyleWrite write{offset, count, {head.field, head.unit,
      {head.value[0], head.value[1], head.value[2], head.value[3]}}};
  const auto field = head.field;
  if (transformStyleOwns(write.entry)) write.route = StyleRoute::Transform;
  else if (field == PEACH_FIELD_userSelect) write.route = StyleRoute::Select;
  else if ((write.grid = peach_grid::styleField(field)) != peach_grid::Field::None)
    write.route = StyleRoute::Grid;
  else if (field == PEACH_FIELD_boxShadow) write.route = StyleRoute::BoxShadow;
  else if (peach_style_store::gradientStyleOwns(field)) write.route = StyleRoute::Gradient;
  else if (textPaintField(field) || field == PEACH_FIELD_imageRendering) write.route = StyleRoute::Painter;
  else if (field == PEACH_FIELD_shapeOutside || field == PEACH_FIELD_shapeMargin)
    write.route = StyleRoute::Shape;
  else {
    write.box = peach_core_style::boxStyle(field);
    write.layout = peach_core_style::layoutKey(field);
    if (head.unit == PEACH_STYLE_TEXT)
      write.entry.value[0] = write.layout == peach_core_style::kLayoutKeyCount
          ? textAtom(core, peach_style_store::styleText(head)) : head.value[1];
    // the routes applyStyle tries ahead of the layout and text records
    const bool earlier = write.box != peach_core_style::BoxStyle::None || field == PEACH_FIELD__cssLayout ||
        field == PEACH_FIELD_contentVisibility || isCanvasStyleField(field);
    if (earlier || !painterStyleQueues(field)) return write;
    if (write.layout != peach_core_style::kLayoutKeyCount) {
      if (!layoutFieldFollowsUp(write.entry)) write.stamp = StampStore::Layout;
    } else if (!paintStyleOwns(write.entry) && !borderStyleOwns(write.entry) && !shadowStyleOwns(write.entry) &&
               textStyleOwns(write.entry) && field != PEACH_FIELD_writingDirection) {
      write.stamp = StampStore::Text;
    }
  }
  return write;
}

// a node without its own pointerEvents takes its hit mode from its ancestors
// (hitStyle), so a change reaches every such descendant until one sets auto
void pointerEventsChanged(peach_core* core, int slot) {
  layersChanged(core, slot);
  std::vector<int> pending{ints(core, slot)[kFirstChild]};
  while (!pending.empty()) {
    const int child = pending.back();
    pending.pop_back();
    if (child < 0) continue;
    pending.push_back(ints(core, child)[kNextSibling]);
    const auto& own = visualStyleRecord(core->visualStyles, core, child);
    if (own.hasPointerEvents && own.pointerEvents == PEACH_ENUM_pointerEvents_auto) continue;
    layersHitChanged(core, child);
    pending.push_back(ints(core, child)[kFirstChild]);
  }
}

// layoutEdit is null when the node took its layout record from a stamp
void applyStyle(peach_core* core, int slot, const StyleWrite& write,
                std::optional<peach_core_style::Authored>* layoutEdit) {
  const auto& entry = write.entry;
  auto& node = core->cold[slot];
  if (isCanvasStyleField(entry.field)) {
    applyCanvasStyle(core, slot, entry);
    return;
  }
  if (entry.field == PEACH_FIELD__cssLayout) {
    peach_layout::setCssLayout(slot, entry.unit != PEACH_STYLE_UNSET);
    paintStylePosition(core, slot);
    paintStyleOrderChanged(core, slot);
    paintStyleOrderChanged(core, ints(core, slot)[kParent]);
    if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
    node.layoutDirty = true;
    return;
  }
  if (write.box != peach_core_style::BoxStyle::None) {
    peach_core_style::applyBoxStyle(slot, write.box, entry.unit, entry.value);
    if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
    node.layoutDirty = true;
    return;
  }
  if (entry.field == PEACH_FIELD_contentVisibility) {
    const bool hidden = entry.unit != PEACH_STYLE_UNSET &&
        entry.value[0] == PEACH_ENUM_contentVisibility_hidden;
    if (node.contentsHidden != hidden) {
      node.contentsHidden = hidden;
      for (int child = ints(core, slot)[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling])
        skipContentChild(core, child, hidden);
      if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
      node.layoutDirty = true;
    }
    return;
  }
  const auto key = write.layout;
  if (key != peach_core_style::kLayoutKeyCount) {
    if (layoutEdit) {
      if (!*layoutEdit) node.layoutStyle = &layoutEdit->emplace(node.layout());
      peach_core_style::set(**layoutEdit, key, entry.unit, entry.value[0]);
    }
    if (entry.field == PEACH_FIELD_display) {
      layersChanged(core, slot);
      if (peach_layout::usesCssLayout(slot)) {
        peach_scene_child_order_changed(slot);
        cssProjectionSubtreeChanged(core, slot);
      }
      paintStyleDisplay(core, slot);
    }
    if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
    node.layoutDirty = true;
    if (entry.field == PEACH_FIELD_position) {
      paintStylePosition(core, slot);
      if (peach_layout::usesCssLayout(slot)) paintStyleOrderChanged(core, ints(core, slot)[kParent]);
    }
    if (entry.field == PEACH_FIELD_boxSizing) visualStyle(core->visualStyles, core, slot, entry);
    if (entry.field == PEACH_FIELD_overflow) {
      layersChanged(core, slot);
      const bool isScroll = core->table->slot(slot).kind == PEACH_NODE_SCROLL;
      const bool clip = entry.unit == peach_core_style::kUnitUnset
                            ? isScroll
                            : (entry.value[0] == PEACH_ENUM_overflow_hidden ||
                               entry.value[0] == PEACH_ENUM_overflow_scroll ||
                               entry.value[0] == PEACH_ENUM_overflow_auto ||
                               entry.value[0] == PEACH_ENUM_overflow_clip);
      auto& flags = ints(core, slot)[kFlags];
      if (static_cast<bool>(flags & kOverflowClip) != clip) peach_layout::inlineContentChanged(slot);
      auto& bits = ints(core, slot)[kPaintBits];
      const int32_t clipBits = kPaintClip | kPaintClipBorderBox;
      if (clip) {
        flags |= kOverflowClip;
        bits |= kPaintClip;
        if (core->active->device.personality == PEACH_PERSONALITY_ANDROID || peach_layout::usesCssLayout(slot))
          bits &= ~kPaintClipBorderBox;
        else bits |= kPaintClipBorderBox;
      } else {
        flags &= ~kOverflowClip;
        bits &= ~clipBits;
      }
    }
    if (entry.field == PEACH_FIELD_direction)
      borderStyleDirection(core->borderStyles, core, slot,
                           entry.unit != peach_core_style::kUnitUnset && entry.value[0] == PEACH_ENUM_direction_rtl);
    if (borderStyleOwns(entry)) borderStyle(core->borderStyles, core, slot, entry);
    return;
  }
  if (paintStyleOwns(entry)) {
    paintStyle(core, slot, entry);
    return;
  }
  if (borderStyleOwns(entry)) {
    constexpr int stroke = kPaintBorderStyleMask << kPaintBorderStyleShift;
    const int previous = ints(core, slot)[kPaintBits] & stroke;
    borderStyle(core->borderStyles, core, slot, entry);
    if (entry.field == PEACH_FIELD_borderStyle && previous != (ints(core, slot)[kPaintBits] & stroke) &&
        peach_layout::collapsesTableBorder(slot)) {
      peach_layout::inlineContentChanged(slot);
      if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
      node.layoutDirty = true;
    }
    return;
  }
  if (shadowStyleOwns(entry)) {
    shadowStyle(core->shadowStyles, core, slot, entry);
    return;
  }
  if (textStyleOwns(entry)) {
    textStyle(core->textStyles, core, slot, entry);
    if (entry.field == PEACH_FIELD_writingDirection) {
      const bool rtl = entry.unit != peach_core_style::kUnitUnset && entry.value[0] == PEACH_ENUM_writingDirection_rtl;
      borderStyleDirection(core->borderStyles, core, slot, rtl);
    }
    return;
  }
  if (outlineStyleOwns(entry)) {
    outlineStyle(core->outlineStyles, core, slot, entry);
    return;
  }
  if (visualStyleOwns(entry)) {
    visualStyle(core->visualStyles, core, slot, entry);
    if (entry.field == PEACH_FIELD_pointerEvents) pointerEventsChanged(core, slot);
    return;
  }
  if (imageStyle(core, slot, entry)) return;
  switch (entry.field) {
    case PEACH_FIELD_backgroundColor:
    {
      const bool unset = entry.unit == peach_core_style::kUnitUnset;
      for (int channel = 0; channel < 4; ++channel)
        core->table->floats(slot)[kFill + channel] = unset ? 0.f : static_cast<float>(entry.value[channel]);
      if (unset) ints(core, slot)[kPaintBits] &= ~kPaintFill;
      else ints(core, slot)[kPaintBits] |= kPaintFill;
      paintStyleFill(core, slot);
      break;
    }
  }
}
}  // namespace

int peach_core_impl::originSlot(peach_core* core, int slot) {
  while (slot >= 0 && (core->table->slot(slot).record->flags & peach_core_scene::kGeneratedRecord))
    slot = ints(core, slot)[kParent];
  return slot;
}

void peach_core_impl::queueCssTextPaint(peach_core* core, int slot, CssTextPaint paint) {
  auto& dirty = core->cold[slot].cssTextPaint;
  if (dirty == CssTextPaint::None) core->active->cssTextPaint.push_back(slot);
  dirty = std::max(dirty, paint);
}

namespace {
void refreshCssTextPaint(peach_core* core) {
  textSelectionRefresh(core);
  std::vector<int> descendants;
  for (const int root : core->active->cssTextPaint) {
    if (!live(core, root)) continue;
    const auto paint = std::exchange(core->cold[root].cssTextPaint, CssTextPaint::None);
    if (paint == CssTextPaint::None) continue;
    descendants.push_back(root);
    while (!descendants.empty()) {
      const int slot = descendants.back();
      descendants.pop_back();
      if (slot != root && peach_layout::stopsTextDecoration(slot)) continue;
      if (core->table->slot(slot).kind == PEACH_NODE_TEXT) {
        const auto* d = lanes(core, slot);
        painterText(core, slot, {d[kX], d[kY], d[kWidth], d[kHeight]}, paint == CssTextPaint::Tint);
        paintChanged(core, slot);
        if (paint == CssTextPaint::Tint && peach_layout::inBlockFlow(slot))
          layersInlineTintChanged(core, slot);
        else layersChanged(core, slot);
      } else if (paint == CssTextPaint::Decoration) {
        for (int child = ints(core, slot)[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling])
          descendants.push_back(child);
      }
    }
  }
  core->active->cssTextPaint.clear();
  painterLayoutTextClips(core);
}
}  // namespace

namespace {
struct PainterStyleBatches {
  struct Batch {
    std::vector<peach_style_entry> entries;
    peach_style_store::StylePatch patch;
  };
  std::forward_list<Batch> batches;
  bool ready = false;
};

// a node's text face, color and size, compared and copied as bytes
struct TextRecord {
  TextFace face;
  float color[4];
  double fontSize;

  TextRecord(peach_core* core, int slot) : fontSize(core->cold[slot].fontSize) {
    std::memcpy(&face, &textStyleFace(core->textStyles, core, slot), sizeof face);
    std::memcpy(color, core->cold[slot].color, sizeof color);
  }
  bool matches(peach_core* core, int slot) const {
    const auto& node = core->cold[slot];
    return std::memcmp(&face, &textStyleFace(core->textStyles, core, slot), sizeof face) == 0 &&
        std::memcmp(color, node.color, sizeof color) == 0 &&
        std::memcmp(&fontSize, &node.fontSize, sizeof fontSize) == 0;
  }
};

// a text record before and after the first apply of a computed style that started from it
struct TextStamp {
  TextRecord before, after;
};

struct PreparedStyle {
  std::vector<StyleWrite> writes;
  // the writes each stamp store covers, by StampStore
  std::array<size_t, 3> stamped{};
  // whether the stamped text writes change the paragraph's measure, and the text paint they queue
  // on a node that is not text and on one that is
  bool textMeasures = false;
  std::array<CssTextPaint, 2> textPaint{};
  std::array<PainterStyleBatches, 2> painter;
  // the layout record the first node with the default record ended with
  std::optional<peach_core_style::LayoutPool::Hold> layout;
  std::optional<TextStamp> text;
};
}  // namespace

class peach_core_impl::PainterStyleQueue {
 public:
  PainterStyleQueue(std::vector<peach_style_entry>& entries, PainterStyleBatches* prepared)
      : entries_(entries), prepared_(prepared) {
    if (prepared_) cursor_ = prepared_->batches.before_begin();
  }

  void append(const peach_style_entry& entry, size_t count) {
    if (!prepared_ || !prepared_->ready) entries_.insert(entries_.end(), &entry, &entry + count);
  }

  void flush(int slot) {
    if (prepared_) {
      if (prepared_->ready) ++cursor_;
      else cursor_ = prepared_->batches.emplace_after(cursor_, entries_);
      auto& batch = *cursor_;
      if (!batch.entries.empty()) batch.patch.apply(slot, batch.entries.data(), batch.entries.size());
    } else if (!entries_.empty()) {
      peach_style_store::applyStyleEntries(slot, entries_.data(), entries_.size());
    }
    entries_.clear();
  }

  void finish(int slot) {
    flush(slot);
    if (prepared_) prepared_->ready = true;
  }

 private:
  std::vector<peach_style_entry>& entries_;
  PainterStyleBatches* prepared_;
  std::forward_list<PainterStyleBatches::Batch>::iterator cursor_;
};

void peach_core_impl::queuePainterStyle(PainterStyleQueue& queue, const peach_style_entry& entry, size_t count) {
  queue.append(entry, count);
}

void peach_core_impl::flushPainterStyles(int slot, PainterStyleQueue& queue) {
  queue.flush(slot);
}

#ifdef PEACH_CHECKED
static void verifyStampedStyle(peach_core* core, int slot, std::span<const uint8_t> bytes);
#endif

// what a node's own style has to say on whether tab reaches it, or anything in it (native/core/dom/focus.cpp)
struct ShownToFocus {
  bool displayed, visible;
  ShownToFocus(peach_core* core, int slot) {
    const auto& layout = core->cold[slot].layout();
    displayed = !layout.unit[peach_core_style::k_display] ||
        layout.value[peach_core_style::k_display] != PEACH_ENUM_display_none;
    visible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  }
  bool operator==(const ShownToFocus&) const = default;
};

static void applyStyleRecords(peach_core* core, int slot, std::span<const uint8_t> bytes,
                              bool& layout, bool& transform, bool conservative,
                              std::vector<peach_style_entry>& painterEntries,
                              PreparedStyle* prepared = nullptr) {
  if (bytes.size() == sizeof(peach_style_entry)) {
    peach_style_entry head;
    std::memcpy(&head, bytes.data(), sizeof head);
    if (head.field == PEACH_FIELD_opacity) conservative = false;
    if (!conservative && (head.field == PEACH_FIELD_color || head.field == PEACH_FIELD_textFillColor) &&
        (head.unit == PEACH_STYLE_NUMBER || head.unit == PEACH_STYLE_UNSET)) {
      const auto kind = core->table->slot(slot).kind;
      const bool inlineTint = kind == PEACH_NODE_TEXT && peach_layout::inBlockFlow(slot);
      constexpr int unpainted = kPaintAntialias | kPaintFold | kPaintLayer | kPaintSizeFree;
      const bool inheritedColor = head.field == PEACH_FIELD_color && kind == PEACH_NODE_BOX &&
          !(ints(core, slot)[kPaintBits] & ~unpainted) && peach_layout::usesCssLayout(slot) &&
          !peach_layout::inlineBoxPainted(slot) &&
          textStyleFace(core->textStyles, core, slot).textDecorationLine == PEACH_ENUM_textDecorationLine_none;
      if (inlineTint || inheritedColor) {
        const peach_closure_style_entry tint{head.field, head.unit,
          {head.value[0], head.value[1], head.value[2], head.value[3]}};
        textStyle(core->textStyles, core, slot, tint);
        painterStyle(core, slot, head, 1);
        if (inlineTint) queueCssTextPaint(core, slot, CssTextPaint::Tint);
        else paintChanged(core, slot);
        layout |= core->cold[slot].layoutDirty;
          return;
      }
    }
  }
  const auto shown = layersWatchTabStops(core) ? std::optional(ShownToFocus(core, slot)) : std::nullopt;
  const bool tracksProjection = !conservative && peach_layout::usesCssLayout(slot);
  const bool stacked = tracksProjection && cssStackingContext(core, slot);
  std::span<const peach_style_entry> transforms;
  const peach_style_entry* opacity = nullptr;
  const auto kind = core->table->slot(slot).kind;
  auto& node = core->cold[slot];
  const auto* previousLayout = node.layoutStyle;
  std::optional<peach_core_style::Authored> layoutEdit;
  bool captureLayout = false, stampedLayout = false, stamped = false;
  const int parent = ints(core, slot)[kParent];
  const bool image = tracksProjection && kind == PEACH_NODE_IMAGE && !node.layoutDirty &&
      !node.paintDirty && parent >= 0 && !(ints(core, parent)[kFlags] & kDisplayContents) &&
      core->table->slot(parent).kind != PEACH_NODE_TEXT && ints(core, slot)[kFirstChild] < 0;
  if (!conservative && bytes.size() >= sizeof(peach_style_entry) &&
      bytes.size() % sizeof(peach_style_entry) == 0 &&
      reinterpret_cast<uintptr_t>(bytes.data()) % alignof(peach_style_entry) == 0) {
    auto entries = std::span(reinterpret_cast<const peach_style_entry*>(bytes.data()),
                             bytes.size() / sizeof(peach_style_entry));
    if (image && entries.front().field == PEACH_FIELD_opacity &&
        (entries.front().unit == PEACH_STYLE_NUMBER || entries.front().unit == PEACH_STYLE_UNSET)) {
      opacity = entries.data();
      entries = entries.subspan(1);
    }
    if (std::ranges::all_of(entries, [](const auto& entry) {
          return entry.field == PEACH_FIELD_transform &&
                 peach_style_store::styleSpan(&entry, 1) == 1;
        })) transforms = entries;
  }
  const bool placementOnly = !transforms.empty();
  bool backgroundPositionOnly = false;
  if (!conservative && !placementOnly && !node.layoutDirty && bytes.size() >= sizeof(peach_style_entry) &&
      bytes.size() % sizeof(peach_style_entry) == 0 &&
      reinterpret_cast<uintptr_t>(bytes.data()) % alignof(peach_style_entry) == 0) {
    backgroundPositionOnly = true;
    walkStyle(bytes.data(), bytes.size(), [&](const peach_style_entry& head, size_t) {
      if (head.field != PEACH_FIELD_experimental_backgroundPosition) {
        backgroundPositionOnly = false;
        return false;
      }
      return true;
    });
  }
  const bool retainImagePaint = placementOnly && image && transformStyleRetainsImagePaint(core, slot) &&
      std::ranges::none_of(transforms, [](const auto& entry) { return entry.unit == PEACH_STYLE_UNSET; });
  if (!retainImagePaint) {
    markLayoutPaint(core, slot);
    if (backgroundPositionOnly) layersPaintChanged(core, slot);
    else if (!placementOnly || opacity) layersChanged(core, slot);
  }
  if (!conservative) paintChanged(core, slot, backgroundPositionOnly ? PaintChange::Content : PaintChange::Transform);
  if (kind == PEACH_NODE_TEXT && textSpan(core, slot)) markTextDirty(core, slot);
  const bool paintedInline = peach_layout::inlineBoxPainted(slot);
  bool transformChanged = placementOnly;
  bool hasTransformList = false;
  if (placementOnly && (!opacity || retainImagePaint)) {
    if (opacity) {
      const double beforeOpacity = lanes(core, slot)[kOpacity];
      const peach_closure_style_entry alpha{opacity->field, opacity->unit,
          {opacity->value[0], opacity->value[1], opacity->value[2], opacity->value[3]}};
      paintStyle(core, slot, alpha);
      painterStyle(core, slot, *opacity, 1);
      if ((beforeOpacity < 1) != (lanes(core, slot)[kOpacity] < 1)) layersChanged(core, slot);
    }
    transformStyleReplace(core, slot, transforms);
  } else {
    PainterStyleQueue painterQueue(painterEntries, prepared ? &prepared->painter[node.hiddenByParent] : nullptr);
    auto* pendingPainter = conservative ? nullptr : &painterQueue;
    const auto apply = [&](const peach_style_entry& head, const StyleWrite& write) {
      const auto& entry = write.entry;
      const size_t count = write.count;
      if (write.route == StyleRoute::Transform) {
        const bool transformList = entry.field == PEACH_FIELD_transform;
        transformStyle(core, slot, entry, transformList && !hasTransformList);
        hasTransformList |= transformList;
        transformChanged = true;
        return;
      }
      if (!conservative) core->cold[slot].localPaintRevision = lanes(core, slot)[kSelfGen];
      if (write.route == StyleRoute::Select) {
        const auto value = entry.unit == PEACH_STYLE_NUMBER ? uint8_t(entry.value[0]) : 0;
        if (std::exchange(node.userSelect, value) != value) core->active->selection.dirty = true;
        return;
      }
      layout |= conservative && entry.field != PEACH_FIELD_pointerEvents && entry.field != PEACH_FIELD_appRegion;
      if (write.route == StyleRoute::Grid) {
        const auto gridField = write.grid;
        const auto text = head.unit == PEACH_STYLE_TEXT
            ? peach_style_store::styleText(head) : std::string_view{};
        if (peach_grid::writeStyle(slot, gridField, head.unit, head.value[0], text)) {
          const int parent = ints(core, slot)[kParent];
          if (gridField == peach_grid::Field::Order && peach_layout::isCssFlexContainer(parent)) {
            paintStyleOrderChanged(core, parent);
            paintStyleOrderChanged(core, peach_paint::cssPaintParent(slot));
          }
          auto& node = core->cold[slot];
          if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
          node.layoutDirty = node.inlineDirty = true;
        }
        return;
      }
      if (write.route == StyleRoute::BoxShadow) {
        boxShadowStyle(core->shadowStyles, core, slot, head);
        painterStyle(core, slot, head, count, pendingPainter);
        return;
      }
      if (write.route == StyleRoute::Gradient) {
        painterQueue.flush(slot);
        painterGradient(core, slot, head, count);
        return;
      }
      if (write.route == StyleRoute::Painter) {
        painterStyle(core, slot, head, count, pendingPainter);
        return;
      }
      if (write.route == StyleRoute::Shape) {
        const bool unset = head.unit == PEACH_STYLE_UNSET;
        if (head.field == PEACH_FIELD_shapeOutside)
          peach_layout::setFloatShape(slot, unset ? std::string_view{} : peach_style_store::styleText(head));
        else
          peach_layout::setShapeMargin(slot, static_cast<uint8_t>(unset ? PEACH_STYLE_POINT : head.unit),
                                      unset ? 0.f : static_cast<float>(head.value[0]));
        auto& node = core->cold[slot];
        if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
        node.layoutDirty = true;
        return;
      }
      applyStyle(core, slot, write, stampedLayout ? nullptr : &layoutEdit);
      if (!conservative) {
        const auto paint = cssTextPaintFor(entry.field, core->table->slot(slot).kind == PEACH_NODE_TEXT);
        if (paint != CssTextPaint::None) queueCssTextPaint(core, slot, paint);
      }
      if (entry.field != PEACH_FIELD_display || !core->cold[slot].hiddenByParent)
        painterStyle(core, slot, head, count, pendingPainter);
    };
    if (prepared) {
      const auto* entries = reinterpret_cast<const peach_style_entry*>(bytes.data());
      if (prepared->writes.empty()) {
        walkStyle(bytes.data(), bytes.size(), [&](const peach_style_entry& head, size_t count) {
          const auto& write = prepared->writes.emplace_back(prepareStyleWrite(core, head, &head - entries, count));
          ++prepared->stamped[size_t(write.stamp)];
          if (write.stamp == StampStore::Text) {
            prepared->textMeasures |= textStyleMeasures(write.entry.field);
            for (const bool textNode : {false, true})
              prepared->textPaint[textNode] = std::max(prepared->textPaint[textNode],
                                                       cssTextPaintFor(write.entry.field, textNode));
          }
          return true;
        });
      }
      const size_t layoutWrites = prepared->stamped[size_t(StampStore::Layout)];
      const size_t textWrites = prepared->stamped[size_t(StampStore::Text)];
      const bool ready = prepared->painter[node.hiddenByParent].ready;
      // a node still on the default layout record takes the record the first such node ended with
      const bool freshLayout = previousLayout == &peach_core_style::kDefaultLayout;
      captureLayout = freshLayout && !prepared->layout;
      if (ready && freshLayout && prepared->layout) {
        stampedLayout = true;
        node.layoutStyle = peach_core_style::LayoutPool::retain(*prepared->layout);
        if (layoutWrites && !node.layoutDirty) core->active->layoutDirty.push_back(slot);
        node.layoutDirty |= layoutWrites != 0;
      }
      // a node whose text record matches the one the first node started from takes the record it ended with
      std::optional<TextRecord> textBefore;
      if (!prepared->text) textBefore.emplace(core, slot);
      const bool stampedText = ready && textWrites && prepared->text && prepared->text->before.matches(core, slot);
      if (stampedText) {
        const auto& after = prepared->text->after;
        textStyleStamp(core->textStyles, core, slot, after.face, prepared->textMeasures);
        std::memcpy(node.color, after.color, sizeof node.color);
        node.fontSize = after.fontSize;
        const auto paint = prepared->textPaint[kind == PEACH_NODE_TEXT];
        if (paint != CssTextPaint::None) queueCssTextPaint(core, slot, paint);
      }
      for (const auto& write : prepared->writes) {
        if ((stampedLayout && write.stamp == StampStore::Layout) || (stampedText && write.stamp == StampStore::Text))
          continue;
        apply(entries[write.offset], write);
      }
      if ((stampedLayout && layoutWrites) || (stampedText && textWrites))
        node.localPaintRevision = lanes(core, slot)[kSelfGen];
      if (textBefore) prepared->text = TextStamp{*textBefore, TextRecord(core, slot)};
      stamped = stampedLayout || stampedText;
    } else {
      walkStyle(bytes.data(), bytes.size(), [&](const peach_style_entry& head, size_t count) {
        apply(head, prepareStyleWrite(core, head, 0, count));
        return true;
      });
    }
    painterQueue.finish(slot);
  }
  if (layoutEdit)
    core->cold[slot].layoutStyle = core->layoutStyles.replace(previousLayout, *layoutEdit);
  if (captureLayout) prepared->layout = core->layoutStyles.hold(node.layoutStyle);
  if (shown && *shown != ShownToFocus(core, slot)) layersTabStopsChanged(core);
  if (transformChanged) {
    transform = true;
    transformStyleCommit(core, slot, placementOnly && (!opacity || retainImagePaint), !retainImagePaint);
  }
  const bool stackingChanged = tracksProjection && stacked != cssStackingContext(core, slot);
  if (!backgroundPositionOnly && (!placementOnly || (opacity && !retainImagePaint) || !tracksProjection || stackingChanged))
    cssPositionStyleChanged(core, slot);
  core->active->cssPositionProjectionDirty |= stackingChanged;
  if (paintedInline != peach_layout::inlineBoxPainted(slot)) {
    peach_layout::inlineContentChanged(slot);
    layout = true;
  }
  layout |= core->cold[slot].layoutDirty;
#ifdef PEACH_CHECKED
  if (stamped) verifyStampedStyle(core, slot, bytes);
#endif
}

#ifdef PEACH_CHECKED
#include <cstddef>
#include <cstdio>
#include <cstdlib>

namespace {
// everything a stamp may write for a node, compared byte for byte
struct StampedSlotState {
  peach_core_style::Authored layout;
  int32_t ints[kI32Stride];
  double doubles[kF64Stride];
  float floats[kF32Stride];
  TextFace face;
  double fontSize, localPaintRevision;
  float color[4];
  CssTextPaint cssTextPaint;
  bool layoutDirty, inlineDirty, textDirty;

  StampedSlotState(peach_core* core, int slot) {
    std::memset(this, 0, sizeof *this);
    const auto& node = core->cold[slot];
    std::memcpy(&layout, &node.layout(), sizeof layout);
    std::memcpy(ints, core->table->integers(slot), sizeof ints);
    std::memcpy(doubles, core->table->doubles(slot), sizeof doubles);
    std::memcpy(floats, core->table->floats(slot), sizeof floats);
    std::memcpy(&face, &textStyleFace(core->textStyles, core, slot), sizeof face);
    fontSize = node.fontSize;
    // a full apply over a stamp bumps the paint generations again, so revisions compare relative to them
    localPaintRevision = node.localPaintRevision - doubles[kSelfGen];
    for (const int generation : {kSelfGen, kSubGen, kKindStamp, kBoundedVersion, kBoundsGen, kPaintInputStamp}) doubles[generation] = 0;
    std::memcpy(color, node.color, sizeof color);
    cssTextPaint = node.cssTextPaint;
    layoutDirty = node.layoutDirty;
    inlineDirty = node.inlineDirty;
    textDirty = node.textDirty;
  }
};
}  // namespace

// a stamped node also runs the full apply, which must leave every byte a stamp can write unchanged
static void verifyStampedStyle(peach_core* core, int slot, std::span<const uint8_t> bytes) {
  const StampedSlotState stamped(core, slot);
  bool layout = false, transform = false;
  std::vector<peach_style_entry> painterEntries;
  applyStyleRecords(core, slot, bytes, layout, transform, false, painterEntries);
  const StampedSlotState full(core, slot);
  const auto* a = reinterpret_cast<const uint8_t*>(&stamped);
  const auto* b = reinterpret_cast<const uint8_t*>(&full);
  for (size_t at = 0; at < sizeof stamped; ++at) {
    if (a[at] == b[at]) continue;
    std::fprintf(stderr, "style stamp for slot %d differs from its full apply at byte %zu of %zu "
                 "(layout %zu, ints %zu, doubles %zu, floats %zu, face %zu)\n", slot, at, sizeof stamped,
                 offsetof(StampedSlotState, layout), offsetof(StampedSlotState, ints),
                 offsetof(StampedSlotState, doubles), offsetof(StampedSlotState, floats),
                 offsetof(StampedSlotState, face));
    std::abort();
  }
}
#endif

void peach_core_impl::applyStyleEntries(peach_core* core, int slot, std::span<const uint8_t> bytes,
                                        bool& layout, bool& transform, bool conservative) {
  std::vector<peach_style_entry> painterEntries;
  applyStyleRecords(core, slot, bytes, layout, transform, conservative, painterEntries);
}

namespace {
#ifndef PEACH_NO_CSS_CASCADE
void hitSubtreeChanged(peach_core* core, int slot) {
  layersChanged(core, slot);
  for (int child = ints(core, slot)[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling])
    hitSubtreeChanged(core, child);
}
#endif
void domOwnListenChanged(peach_core* core, int slot);

void applyPayload(void* user, int slot, const Payload& payload, const uint8_t* bytes) {
  auto* core = static_cast<peach_core*>(user);
  auto& txn = *core->active->transaction;
#ifndef PEACH_NO_CSS_CASCADE
  if (payload.type == kPayloadCssElement) {
    const bool inert = cssInert(core, slot);
    cssStyleElement(core, slot, {bytes, payload.length});
    ++core->css.generation;
    if (inert != cssInert(core, slot)) hitSubtreeChanged(core, slot);
    return;
  }
  if (payload.type == kPayloadCssSheet) {
    cssStyleSheet(core, {bytes, payload.length});
    return;
  }
#endif
  if (payload.type == kPayloadFocus) {
    int32_t tabIndex;
    std::memcpy(&tabIndex, bytes, sizeof tabIndex);
    focusApply(core, slot, payload.value, tabIndex);
    return;
  }
#if defined(__APPLE__)
  if (payload.type == kPayloadActivityVisibility) {
    auto& hidden = core->cold[slot].activityHidden;
    const bool next = payload.value != 0;
    if (std::exchange(hidden, next) == next) return;
    if (next) ++core->active->hiddenActivityRoots;
    else --core->active->hiddenActivityRoots;
    layersChanged(core, slot);
    return;
  }
#endif
  if (payload.type == kPayloadInteraction) {
    interactionApply(core, slot, payload.value, bytes, payload.length);
    return;
  }
  if (payload.type == kPayloadDomListen) {
    if (domListenApply(core->domListen, slot, payload.value, bytes, payload.length))
      domOwnListenChanged(core, slot);
#ifndef PEACH_NO_CSS_CASCADE
    const auto listen = core->domListen.find(slot);
    const bool owned = listen != core->domListen.end() && listen->second.owner;
    cssStyleOwner(core, slot, owned ? slotOf(core, listen->second.owner) : -1,
        owned && listen->second.after ? slotOf(core, listen->second.after) : -1);
#endif
    return;
  }
  if (payload.type != kPayloadStyle) {
    markLayoutPaint(core, slot);
    txn.requiresLayout = true;
    layersChanged(core, slot);
  }
  if (payload.type == kPayloadObserve) {
    auto& observe = core->cold[slot].observe;
    if (kTypedHost && ((observe | payload.value) & PEACH_CLOSURE_RESIZE))
      resizeTargetObserve(core, handleOf(core, slot), payload.value & PEACH_CLOSURE_RESIZE);
    if ((observe ^ payload.value) & PEACH_CLOSURE_WHEEL) {
      if (payload.value & PEACH_CLOSURE_WHEEL) ++core->active->wheelObservers;
      else --core->active->wheelObservers;
    }
    observe = payload.value;
  } else if (payload.type == kPayloadVector) {
#ifndef PEACH_NO_CSS_CASCADE
    if (cssStyleVector(core, slot, {bytes, payload.length})) return;
#endif
    auto& content = core->cold[slot].ensureRare();
    if (payload.length) content.vector.assign(bytes, bytes + payload.length);
    else content.vector.clear();
    ++content.vectorRevision;
  } else if (payload.type == kPayloadPolyline) {
    polylineApply(core, slot, bytes, payload.length);
  } else if (payload.type == kPayloadScroll) {
    if (payload.value == PEACH_SCROLL_CSS_SNAP) {
      if (payload.length) std::memcpy(&core->css.snapStyles[slot], bytes, sizeof(CssSnapStyle));
      else core->css.snapStyles.erase(slot);
    } else {
      const auto props = peach::input::decode_scroll_props(bytes, payload.length);
      auto& flags = ints(core, slot)[kFlags];
      flags = props.horizontal ? flags & ~kVerticalScroll : flags | kVerticalScroll;
      auto& input = *core->active->input;
      const auto& previous = input.props(slot);
      const double before = props.horizontal ? previous.adjusted_inset_left : previous.adjusted_inset_top;
      const double after = props.horizontal ? props.adjusted_inset_left : props.adjusted_inset_top;
      const double* d = lanes(core, slot);
      // the host scroll view moves a reader resting at the leading edge to the new edge as it
      // mounts (PeachScrollView), and reports that only after the mount pass; the core takes the
      // same edge now so layout in between never anchors a resting list as scrolled
      const bool followStart = core->active->hostScroll &&
        core->active->device.personality == PEACH_PERSONALITY_IOS && before != after && !input.scrolling(slot) &&
        std::abs(d[props.horizontal ? kScrollX : kScrollY] + before) < 1;
      input.set_props(slot, props);
      if (followStart)
        scrolled(core, slot, props.horizontal ? -after : d[kScrollX], props.horizontal ? d[kScrollY] : -after,
                 0, 0, core->active->time, PEACH_SCROLL_LAYOUT);
    }
  } else if (payload.type == kPayloadList) {
    const peach::ListRecord record(bytes, payload.length);
    if (record.valid) listApply(core, slot, record);
  } else if (payload.type == kPayloadListBind) {
    if (payload.length) listTransition(core, slot, payload.value, bytes, payload.length);
    else listBind(core, slot, payload.value);
  } else if (payload.type == kPayloadImage) {
    showImage(core, slot, payload.value);
  } else if (payload.type == kPayloadRecognizer) {
    recognizerApply(core, slot, payload.value);
  } else if (payload.type == kPayloadParagraph) {
    textParagraphApply(core, slot, bytes, payload.length);
  } else if (payload.type == kPayloadAccessibility) {
    accessibilityApply(core, slot, bytes, payload.length);
  } else if (payload.type == kPayloadTextLink) {
    core->textLinks.emplace(handleOf(core, slot), std::string(reinterpret_cast<const char*>(bytes), payload.length));
  } else if (payload.type == kPayloadText) {
    auto& node = core->cold[slot];
    const std::string_view text{reinterpret_cast<const char*>(bytes), payload.length};
#ifndef PEACH_NO_CSS_CASCADE
    if (payload.value) cssStyleChildren(core, ints(core, slot)[kParent]);
#endif
    node.text.assign(text);
    if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
    node.layoutDirty = node.inlineDirty = true;
    markTextDirty(core, slot);
  } else {
    applyStyleEntries(core, slot, {bytes, payload.length}, txn.requiresLayout, txn.transformUpdate, true);
  }
}
bool inputScrolls(void* user, int slot) {
  auto* core = static_cast<peach_core*>(user);
  if (core->table->slot(slot).kind == PEACH_NODE_SCROLL) return !core->active->hostScroll;
  if (core->active->hostCssScroll) return false;
  const auto* css = cssScrollFor(core, slot);
  return css && css->userAxes;
}
bool inputObservesTouch(void* user, int slot) {
  return static_cast<peach_core*>(user)->cold[slot].observe & PEACH_CLOSURE_TOUCH;
}
// the Text a touch at x, y in a root Text's box lands on: the root or a nested
// span, -1 for none
int textTarget(peach_core* core, int slot, double x, double y) {
  if (core->table->slot(slot).kind != PEACH_NODE_TEXT || textSpan(core, slot)) return -1;
  const peach_text_record* record = textRecord(core, slot);
  if (!record) return -1;
  const double* insets = record->content_insets;
  x -= insets[3];
  y -= insets[0];
  size_t run = SIZE_MAX, offset = SIZE_MAX;
  if (const peach_text_shaper* shaper = textShaper(core)) {
    const double* d = lanes(core, slot);
    if (shaper->hit(shaper->user, record, std::max(0.0, d[kWidth] - insets[1] - insets[3]),
            std::max(0.0, d[kHeight] - insets[0] - insets[2]), x, y, &run, &offset) != PEACH_OK)
      return -1;
  } else if (painterTextHit(core, slot, x, y, &offset)) {
    for (size_t index = 0; index < record->run_count && run == SIZE_MAX; ++index)
      if (offset >= record->runs[index].start && offset < record->runs[index].end) run = index;
  }
  if (run >= record->run_count || record->runs[run].kind != PEACH_TEXT_RUN_TEXT) return -1;
  return slotOf(core, record->runs[run].node);
}
struct HitProjection {
  TransformMatrix matrix;
  double x, y;
};
struct HitResult {
  int slot = -1;
  double depth = 0;
};
const double* inputHitSlop(void* user, int slot) {
#ifndef PEACH_NO_CSS_CASCADE
  return cssStyleHitSlop(static_cast<peach_core*>(user), slot);
#else
  return nullptr;
#endif
}
bool hitSlopContains(peach_core* core, int slot, double x, double y) {
  const auto* slop = inputHitSlop(core, slot);
  if (slop) {
    const auto* d = lanes(core, slot);
    return x >= -slop[3] && y >= -slop[0] &&
        x < d[kWidth] + slop[1] && y < d[kHeight] + slop[2];
  }
  return false;
}
struct HitBounds {
  double left = 0, top = 0, right = 0, bottom = 0;
  double boundsGen = -1, subGen = -1;
  size_t pagerCount = 0;
  int32_t tag = -1;
  bool bounded = false;
};
std::unordered_map<const peach_core*, peach_style_store::SlotRecords<HitBounds>> gHitBounds;

void invalidateHitBounds(peach_core* core, int slot) {
  const auto found = gHitBounds.find(core);
  if (found == gHitBounds.end()) return;
  auto& records = found->second;
  for (int at = slot; at >= 0; at = ints(core, at)[kParent]) {
    if (auto* hb = records.find(static_cast<size_t>(at))) hb->tag = -1;
  }
}

const HitBounds& subtreeHitBounds(peach_core* core, peach_style_store::SlotRecords<HitBounds>& records, int slot) {
  const auto* i = ints(core, slot);
  const auto* d = lanes(core, slot);
  if (static_cast<size_t>(slot) >= records.size()) records.resize(static_cast<size_t>(capacity(core)));
  auto& hb = records.write(static_cast<size_t>(slot));
  const size_t pagers = core->active->inputPagers.size();
  if (hb.tag == i[kTag] && hb.boundsGen == d[kBoundsGen] && hb.subGen == d[kSubGen] &&
      hb.pagerCount == pagers)
    return hb;
  hb.tag = i[kTag];
  hb.boundsGen = d[kBoundsGen];
  hb.subGen = d[kSubGen];
  hb.pagerCount = pagers;
  const int32_t flags = i[kFlags];
  constexpr int32_t kUnbounded = kTransform | kPresentedBox | kTransformStyle | kDisplayContents |
      kHoistHost | kPortalView | kStickyHeader;
  const bool span = i[kPaintKind] == kKindSkip && textShaper(core);
  if (span || (flags & kUnbounded) || transformStylePreservesDepth(core, slot) ||
      (pagers && (core->active->inputPagers.contains(slot) || inputPagerPage(core, slot)))) {
    hb.bounded = false;
    return hb;
  }
  double l = 0, t = 0, r = d[kWidth], b = d[kHeight];
  if (const auto* slop = inputHitSlop(core, slot)) {
    l = std::min(l, -slop[3]);
    t = std::min(t, -slop[0]);
    r = std::max(r, d[kWidth] + slop[1]);
    b = std::max(b, d[kHeight] + slop[2]);
  }
  const bool clipsAll = (flags & kOverflowClip) && i[kOverflowClipAxis] == 0;
  if (!clipsAll) {
    const double sx = d[kScrollX], sy = d[kScrollY];
    for (int child = i[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling]) {
      if (peach_paint::cssPaintParent(child) >= 0) continue;
      const auto& ch = subtreeHitBounds(core, records, child);
      if (!ch.bounded) {
        hb.bounded = false;
        return hb;
      }
      const auto* cd = lanes(core, child);
      const double ox = cd[kX] + cd[kTranslateX] - sx;
      const double oy = cd[kY] + cd[kTranslateY] - sy;
      l = std::min(l, ox + ch.left);
      t = std::min(t, oy + ch.top);
      r = std::max(r, ox + ch.right);
      b = std::max(b, oy + ch.bottom);
    }
  }
  hb.left = l;
  hb.top = t;
  hb.right = r;
  hb.bottom = b;
  hb.bounded = true;
  return hb;
}

// the deepest node under the point, topmost child first, through each
// ancestor's transform and scroll offset; a clipping node hides children
// outside its box. a nested Text has no box of its own: the root's text layout
// finds it, as Fabric targets the span's event emitter
HitResult hitWalk(peach_core* core, peach_style_store::SlotRecords<HitBounds>& hitBounds, int slot,
                  double x, double y, const HitProjection* parent = nullptr,
                  double offsetX = 0, double offsetY = 0) {
  const auto* i = ints(core, slot);
  const auto* d = lanes(core, slot);
  const int32_t flags = i[kFlags];
  const bool span = i[kPaintKind] == kKindSkip && textShaper(core);
  if (!parent && !span && !(flags & (kTransform | kPresentedBox | kTransformStyle | kDisplayContents))) {
    const double lx = x - d[kX] - d[kTranslateX];
    const double ly = y - d[kY] - d[kTranslateY];
    if (lx < 0 || ly < 0 || lx >= d[kWidth] || ly >= d[kHeight]) {
      const auto& hb = subtreeHitBounds(core, hitBounds, slot);
      if (hb.bounded && (lx < hb.left || ly < hb.top || lx >= hb.right || ly >= hb.bottom)) return {};
    }
  }
  const auto style = hitStyle(core, slot).input;
  if (style.hidden || transformStyleSingular(core, slot) || transformStyleHidesBackface(core, slot)) return {};
  const bool preserve = transformStylePreservesDepth(core, slot) ||
      (parent && (flags & kDisplayContents));
  HitProjection projection;
  double depth = 0;
  bool onPlane;
  if (parent || preserve) {
    projection.x = x = parent ? parent->x : x;
    projection.y = y = parent ? parent->y : y;
    onPlane = transformStyleDepthHit(core, slot, parent ? &parent->matrix : nullptr,
        offsetX, offsetY, projection.matrix, x, y, depth);
  } else {
    onPlane = span || unprojectBoxPoint(d, flags, x, y);
  }
  if (!onPlane && !preserve) return {};
  if (onPlane && !span && !painterClipContains(slot, d, x, y)) return {};
  const bool inside = onPlane && !span && x >= 0 && y >= 0 && x < d[kWidth] && y < d[kHeight];
  const bool hasPagers = !core->active->inputPagers.empty();
  const bool pagerViewport = hasPagers && core->active->inputPagers.contains(slot);
  if (!inside && (pagerViewport || (hasPagers && inputPagerPage(core, slot)))) return {};
  if (!preserve && !inside && onPlane && !span) {
    const auto& hb = subtreeHitBounds(core, hitBounds, slot);
    if (hb.bounded && (x < hb.left || y < hb.top || x >= hb.right || y >= hb.bottom)) return {};
  }
  const bool clips = !span && (flags & kOverflowClip);
  const int clipAxis = i[kOverflowClipAxis];
  bool visibleChildren = true;
  if (clips) {
    const auto edges = overflowClipInsets(slot, d + kBorderWidths,
        (i[kPaintBits] & kPaintClipBorderBox) || !peach_layout::usesCssLayout(slot));
    visibleChildren = onPlane &&
        (clipAxis == ClipY || (x >= edges[3] && x < d[kWidth] - edges[1])) &&
        (clipAxis == ClipX || (y >= edges[0] && y < d[kHeight] - edges[2]));
  }
  constexpr double depthEpsilon = 1e-7;
  HitResult took;
  int hitChild = -1;
  const double* hitLanes = nullptr;
  const auto hitAt = [&](int child, double originX, double originY) {
    if (pagerViewport && !inputPageOffset(core, child, originX, originY)) return HitResult{};
    const double shiftX = originX - d[kScrollX], shiftY = originY - d[kScrollY];
    return hitWalk(core, hitBounds, child, x - shiftX, y - shiftY, preserve ? &projection : nullptr,
        preserve ? shiftX : 0, preserve ? shiftY : 0);
  };
  if (style.children && visibleChildren && (flags & kHoistHost)) {
    std::vector<int32_t> scratch;
    const auto children = painterChildOrder(core, slot, scratch);
    for (auto at = children.rbegin(); at != children.rend(); ++at) {
      const auto p = peach_paint::projectedPlacement(*at);
      const double localX = x + d[kScrollX], localY = y + d[kScrollY];
      if ((p.clips && !onPlane) || !p.contains(localX, localY)) continue;
      const auto hit = hitAt(*at, p.x, p.y);
      if (hit.slot < 0) continue;
      bool childrenAllowed = true;
      for (int ancestor = ints(core, *at)[kParent]; ancestor >= 0 && ancestor != slot && childrenAllowed;
           ancestor = ints(core, ancestor)[kParent]) {
        const auto ancestorStyle = hitStyle(core, ancestor).input;
        childrenAllowed = !ancestorStyle.hidden && ancestorStyle.children;
      }
      if (!childrenAllowed) continue;
      if (!preserve) return {hit.slot, depth};
      if (took.slot < 0 || hit.depth > took.depth + depthEpsilon) took = hit;
    }
  } else if (style.children && visibleChildren) {
    const bool flex = peach_layout::isCssFlexContainer(slot);
    // walk back-to-front so topmost siblings hit first and skip occluded earlier siblings.
    for (int child = core->table->lastChild(slot); child >= 0; child = core->table->previousSibling(child)) {
      if (peach_paint::cssPaintParent(child) >= 0) continue;
      const auto* childLanes = lanes(core, child);
      const bool paintsLater = !hitLanes ||
          peach_paint::childPaintOrderLess(hitChild, hitLanes, child, childLanes, flex);
      if (!preserve && !paintsLater) continue;
      const auto hit = hitAt(child, 0, 0);
      if (hit.slot < 0) continue;
      const double difference = preserve ? hit.depth - took.depth : 0;
      if (took.slot >= 0 && (difference < -depthEpsilon ||
          (difference <= depthEpsilon && !paintsLater))) continue;
      took = hit;
      hitLanes = childLanes;
      hitChild = child;
    }
  }
  if (took.slot >= 0 && !preserve) return {took.slot, depth};
  if (!style.self || (took.slot >= 0 && depth <= took.depth + depthEpsilon)) return took;
  if (!inside) {
    if (onPlane && !span && hitSlopContains(core, slot, x, y)) return {slot, depth};
    return took;
  }
  if (const auto* fragments = peach_layout::inlineFragments(slot);
      fragments && !std::any_of(fragments->begin(), fragments->end(), [&](const auto& piece) {
        const double dx = x - piece.x, dy = y - piece.y;
        return dx >= 0 && dy >= 0 && dx < piece.width && dy < piece.height;
      })) return took;
  const int target = textTarget(core, slot, x, y);
  return {target >= 0 ? target : slot, depth};
}
HitResult hitWalk(peach_core* core, int slot, double x, double y) {
  auto& hitBounds = gHitBounds[core];
  const size_t cap = static_cast<size_t>(capacity(core));
  if (hitBounds.size() < cap) hitBounds.resize(cap);
  return hitWalk(core, hitBounds, slot, x, y);
}

int inputHit(void* user, int root, double x, double y) {
  if (!peach::input::point_in_parent(root, x, y)) return -1;
  auto* core = static_cast<peach_core*>(user);
  return originSlot(core, hitWalk(core, root, x, y).slot);
}
// the scroll gesture measures points per millisecond
void inputScrolled(void* user, int slot, double x, double y, double vx, double vy, double time, peach_scroll_source source) {
  auto* core = static_cast<peach_core*>(user);
  scrolled(core, slot, x, y, vx * 1000, vy * 1000, time, source);
  // native scroll views own their offset between mounts, including during selection autoscroll
  if (core->active->requestScroll && core->table->slot(slot).kind == PEACH_NODE_SCROLL)
    core->active->requestScroll(handleOf(core, slot), x, y);
}
void inputTouched(void* user, int slot, peach_touch_phase phase, uint32_t pointer, double x, double y,
    double localX, double localY, double time) {
  auto* core = static_cast<peach_core*>(user);
  peach_event value{PEACH_EVENT_TOUCH, core->active->surface, handleOf(core, slot), time};
  value.data.touch = {localX, localY, x, y, phase, pointer};
  event(core, value);
}
}  // namespace

namespace peach_core_impl {
void markTextDirty(peach_core* core, int slot) {
  if (!std::exchange(core->cold[slot].textDirty, true)) core->active->textDirty.push_back(slot);
}
void markLayoutPaint(peach_core* core, int slot) {
  if (std::exchange(core->cold[slot].paintDirty, true)) return;
  core->active->paintDirty.push_back(slot);
  textAttachmentLayoutChanged(core, slot);
}
// drops paint marks no layout will consume; a batch or owed layout still paints them
void clearLayoutPaint(peach_core* core) {
  const auto& active = *core->active;
  if (active.layoutBatch || active.leafLayoutPending || active.commitLayoutPending) return;
  for (const int slot : core->active->paintDirty) core->cold[slot].paintDirty = false;
  core->active->paintDirty.clear();
}
void paintChanged(peach_core* core, int slot, PaintChange change) {
  const double stamp = ++core->paintGen;
#if defined(PEACH_CORE_GPU)
  auto& writes = core->active->backingWrites;
  if (writes.recording) {
    ++writes.paints;
    if (writes.slots.empty() || writes.slots.back() != slot) writes.slots.push_back(slot);
  }
#endif
  if (change == PaintChange::Content) core->cold[slot].localPaintRevision = stamp;
  auto* d = lanes(core, slot);
  d[kSelfGen] = d[kKindStamp] = d[kPaintInputStamp] = stamp;
  for (int current = slot; current >= 0; current = ints(core, current)[kParent])
    lanes(core, current)[kSubGen] = stamp;
}
HitStyle hitStyle(peach_core* core, int slot) {
  const auto& own = visualStyleRecord(core->visualStyles, core, slot);
  auto pointer = own.pointerEvents;
  bool cssPointerNone = false;
#ifndef PEACH_NO_CSS_CASCADE
  if (const auto* css = core->active->cssStyle) {
    if (own.hasPointerEvents) {
      cssPointerNone = pointer == PEACH_ENUM_pointerEvents_box_none &&
          cssStylePointerNone(*css, slot).value_or(false);
    } else {
      for (int at = ints(core, slot)[kParent]; at >= 0; at = ints(core, at)[kParent]) {
        const auto& ancestor = visualStyleRecord(core->visualStyles, core, at);
        if (ancestor.hasPointerEvents && ancestor.pointerEvents == PEACH_ENUM_pointerEvents_auto) break;
        const auto none = cssStylePointerNone(*css, at);
        if (!none) continue;
        cssPointerNone = *none;
        if (cssPointerNone) pointer = PEACH_ENUM_pointerEvents_box_none;
        break;
      }
    }
  }
#endif
  const auto& layout = core->cold[slot].layout();
  const auto display = layout.unit[peach_core_style::k_display]
      ? static_cast<uint32_t>(layout.value[peach_core_style::k_display]) : PEACH_ENUM_display_flex;
  const bool contents = display == PEACH_ENUM_display_contents;
  const peach::input::HitStyle input{
    pointer != PEACH_ENUM_pointerEvents_box_none && !contents &&
      peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible,
    !core->cold[slot].contentsHidden && (pointer != PEACH_ENUM_pointerEvents_box_only || contents),
    core->cold[slot].hiddenByParent || core->cold[slot].textAttachmentClipped || pointer == PEACH_ENUM_pointerEvents_none ||
      display == PEACH_ENUM_display_none || cssInert(core, slot) ||
      (core->active->device.personality == PEACH_PERSONALITY_IOS && lanes(core, slot)[kOpacity] < 0.01)};
  return {input, input.hidden ? 0u :
    (input.self ? PEACH_MOUNT_HIT_SELF : 0u) |
    (input.children ? PEACH_MOUNT_HIT_CHILDREN : 0u) |
    (cssPointerNone ? PEACH_MOUNT_HIT_CSS_POINTER_NONE : 0u)};
}

bool inputPagerPage(peach_core* core, int slot) {
  return !core->active->inputPagers.empty() &&
      core->active->inputPagers.contains(ints(core, slot)[kParent]);
}

bool inputPageOffset(peach_core* core, int slot, double& x, double& y) {
  if (!inputPagerPage(core, slot)) return true;
  auto& surface = *core->active;
  double dx = 0, dy = 0;
  if (!surface.readInputPage(surface.inputPageHost, handleOf(core, slot), dx, dy)) return false;
  x += dx;
  y += dy;
  return true;
}
void reportScrollMove(peach_core* core, int slot, double x, double y, double vx, double vy,
                      double time, peach_scroll_source source, peach_event* deferredMove) {
  if (!(core->cold[slot].observe & PEACH_CLOSURE_SCROLL)) return;
  peach_event value{PEACH_EVENT_SCROLL, core->active->surface, handleOf(core, slot), time};
  value.data.scroll = {x, y, vx, vy, PEACH_SCROLL_MOVED, source};
  if (deferredMove) *deferredMove = value;
  else event(core, value);
}
// as the javascript scene table's writeScroll
void scrolled(peach_core* core, int slot, double x, double y, double vx, double vy, double time,
              peach_scroll_source source, bool native, peach_event* deferredMove,
              const std::array<double, 2>* reportedOffset) {
  if (source != PEACH_SCROLL_LAYOUT && !core->active->layoutScrollAnchors.empty())
    core->active->layoutScrollAnchors.erase(slot);
  paintChanged(core, slot);
  peach_scene_bounds_changed(slot);
  const double bounds = ++core->boundsGen;
#if defined(__ANDROID__)
  // the scroll view already applied this offset. any dependent changes stamp their own revisions.
  if (native && core->table->slot(slot).kind == PEACH_NODE_SCROLL)
    ++core->active->nativeScrollGeneration;
#endif
  for (int current = slot; current >= 0; current = ints(core, current)[kParent]) {
    lanes(core, current)[kBoundsGen] = bounds;
    lanes(core, current)[kBoundedVersion] = -1;
  }
  lanes(core, slot)[kScrollX] = x;
  lanes(core, slot)[kScrollY] = y;
  core->active->intersectionsDirty = true;
#if defined(PEACH_CORE_GPU)
  if (core->active->backingWrites.recording) ++core->active->backingWrites.scrolls;
  painterScrollMoved(core, slot);
#endif
  transformStyleScroll(core, slot);
  const bool nativeIOS = native && core->active->device.personality == PEACH_PERSONALITY_IOS;
  if (auto* css = cssScrollFor(core, slot); css && !nativeIOS) css->offsetDirty = true;
#ifndef PEACH_NO_CSS_CASCADE
  cssStyleScrollChanged(core);
#endif
  if (nativeIOS)
    layersNativeScrolled(core, slot, x, y);
  else if (native && core->table->slot(slot).kind == PEACH_NODE_SCROLL &&
           layersDrawsContent(core, core->table->handle(slot))) {
    layersNativeScrolled(core, slot, x, y);
    if (core->services.request_frame)
      core->services.request_frame(core->services.user, core->active->surface);
  } else
    layersChanged(core, slot);
  positionCssSticky(core, slot);
  cssProjectedScrollChanged(core, slot);
  reportScrollMove(core, slot, reportedOffset ? (*reportedOffset)[0] : x,
      reportedOffset ? (*reportedOffset)[1] : y, vx, vy, time, source, deferredMove);
  // a native scroll view moves without a frame, so a list window or an
  // intersection change asks for one
  const bool nativeViewport = nativeIOS && core->table->slot(slot).kind == PEACH_NODE_SCROLL;
  const bool listChanged = listsScrolled(core, slot, vx, vy, nativeViewport, source);
  if (native && (listChanged | intersectionsUpdate(core)) && core->services.request_frame)
    core->services.request_frame(core->services.user, core->active->surface);
}
bool validColor(const peach_closure_style_entry& entry) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  return entry.unit == 0 && std::all_of(std::begin(entry.value), std::end(entry.value),
    [](double value) { return value >= 0 && value <= 1; });
}
void event(peach_core* core, const peach_event& value) {
  auto* surface = findSurface(core, value.surface);
  if (!surface) return;
  const bool first = surface->pendingEvents++ == 0;
  core->events.push_back(value);
  if (first && core->services.request_frame) core->services.request_frame(core->services.user, value.surface);
}
peach_status fail(peach_core* core, peach_status status, const char* message) {
  if (core) core->error = message;
  return status;
}
int slotOf(peach_core* core, peach_node handle) { return core ? core->table->resolve(handle) : -1; }
peach_surface nodeSurface(peach_core* core, peach_node node) {
  const int slot = slotOf(core, node);
  return slot >= 0 ? core->table->slot(slot).surface : 0;
}
bool rightToLeft(peach_core* core, int slot) {
  for (int at = slot; at >= 0; at = ints(core, at)[kParent]) {
    const auto& style = core->cold[at].layout();
    if (style.unit[peach_core_style::k_direction] != peach_core_style::kUnitNumber + 1) continue;
    const auto direction = style.value[peach_core_style::k_direction];
    if (direction == PEACH_ENUM_direction_rtl) return true;
    if (direction == PEACH_ENUM_direction_ltr) return false;
  }
  return false;
}

bool live(peach_core* core, int slot) {
  return core && slot >= 0 && slot < capacity(core) && core->table->slot(slot).state == State::live;
}
uint64_t livenessRevision(peach_core* core) { return core->table->livenessRevision(); }
int capacity(peach_core* core) { return static_cast<int>(core->table->capacity()); }
int surfaceSlot(peach_core* core, peach_node node) {
  const int slot = slotOf(core, node);
  return slot >= 0 && surfaceOwns(core, slot) ? slot : -1;
}

bool surfaceOwns(const peach_core* core, int slot) {
  return core && slot >= 0 && slot < static_cast<int>(core->table->capacity()) &&
         core->table->slot(slot).surface == core->active->surface;
}

SurfaceScope::SurfaceScope(peach_core* core, peach_surface id)
    : core_(core), previous_(core ? core->active->surface : 0),
      surface_(id && id == previous_ ? core->active : findSurface(core, id)) {
  if (!surface_ || core->active == surface_) return;
  core->active = surface_;
  painterUseDevice(surface_->device);
}

SurfaceScope::SurfaceScope(peach_core* core, peach_node node)
    : SurfaceScope(core, nodeSurface(core, node)) {}

SurfaceScope::~SurfaceScope() {
  if (!surface_ || core_->active->surface == previous_) return;
  auto* previous = findSurface(core_, previous_);
  core_->active = previous ? previous : core_->surfaces.empty() ? &core_->detached : core_->surfaces.begin()->second.get();
  painterUseDevice(core_->active->device);
}
void applyLayout(peach_core* core) {
  auto* values = peach_layout_values();
  auto* units = peach_layout_units();
  auto* enums = peach_layout_enums();
  struct EncodedLayout {
    const peach_core_style::Authored* style = nullptr;
    bool css = false;
    float values[peach_core_style::kRecordValues];
    uint8_t units[peach_core_style::kRecordUnits];
    uint8_t enums[peach_core_style::kRecordEnums];
  } records[32];
#ifndef PEACH_NO_CSS_CASCADE
  const bool hasAnchors = cssStyleHasAnchors(core);
#endif
  const auto apply = [&](int32_t slot, const ScrollContentPadding* padding) {
    auto& node = core->cold[slot];
    const auto* layout = &node.layout();
#ifndef PEACH_NO_CSS_CASCADE
    peach_core_style::Authored anchored;
    if (hasAnchors && cssStyleAnchorLayout(core, slot, anchored)) layout = &anchored;
#endif
    node.layoutDirty = false;
    markLayoutPaint(core, slot);
    const bool css = peach_layout::usesCssLayout(slot);
    const uint32_t encodeFlags = css ? peach_layout_style::kCssLayout : 0u;
    if (layout == node.layoutStyle) {
      const auto address = reinterpret_cast<uintptr_t>(layout);
      auto& cached = records[((address >> 4) ^ (address >> 11)) % std::size(records)];
      if (layout != cached.style || cached.css != css) {
        peach_core_style::encode(*layout, cached.values, cached.units, cached.enums, encodeFlags);
        cached.style = layout;
        cached.css = css;
      }
      std::memcpy(values, cached.values, sizeof cached.values);
      std::memcpy(units, cached.units, sizeof cached.units);
      std::memcpy(enums, cached.enums, sizeof cached.enums);
    } else peach_core_style::encode(*layout, values, units, enums, encodeFlags);
    if (node.hiddenByParent)
      enums[peach_layout_style::kRecordDisplay] = peach_layout_style::kRecordDisplayNone;
    if (padding)
      peach_layout_style::adjustScrollPadding(values, units, padding->edges.data(), padding->rtl);
    takeCssStickyStyle(core, slot);
    const bool inlineOwner = peach_layout::establishesBlockFlow(slot) || peach_layout::isCssFlexContainer(slot);
    peach_layout_apply(slot);
    if (inlineOwner != (peach_layout::establishesBlockFlow(slot) || peach_layout::isCssFlexContainer(slot))) {
      const auto updateText = [&](auto&& update, int parent) -> void {
        for (int child = ints(core, parent)[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling]) {
          if (core->table->slot(child).kind == PEACH_NODE_TEXT) {
            markTextDirty(core, child);
            markLayoutPaint(core, child);
          } else if (const auto& style = core->cold[child].layout();
              style.unit[peach_core_style::k_display] &&
              style.value[peach_core_style::k_display] == PEACH_ENUM_display_contents) {
            update(update, child);
          }
        }
      };
      updateText(updateText, slot);
    }
    cssScrollStyleChanged(core, slot);
    cssPositionStyleChanged(core, slot);
    if (peach_grid::updateCommonStyle(slot, node.layout()) || node.inlineDirty)
      peach_layout::inlineContentChanged(slot, core->active->captureAnchorsFromFrames &&
          core->table->slot(slot).kind == PEACH_NODE_TEXT);
    node.inlineDirty = false;
  };
  auto& dirty = core->active->layoutDirty;
  const size_t dirtyCount = dirty.size();
  for (auto& [slot, padding] : core->scrollContentPadding) {
    const bool rtl = rightToLeft(core, slot);
    if (core->cold[slot].layoutDirty || padding.rtl != rtl) {
      if (!core->cold[slot].layoutDirty) dirty.push_back(slot);
      padding.rtl = rtl;
      apply(slot, &padding);
    }
  }
  for (size_t index = 0; index < dirtyCount; ++index) {
    const int32_t slot = dirty[index];
    if (core->cold[slot].layoutDirty && live(core, slot)) apply(slot, nullptr);
  }
  for (const int32_t slot : dirty)
    if (live(core, slot)) transformStylePrepareLayout(core, slot, false);
  dirty.clear();
  for (const int32_t slot : core->active->transformReparented)
    if (live(core, slot)) transformStylePrepareLayout(core, slot, true);
  core->active->transformReparented.clear();
}
// the layout's one host measure: a shaped root Text measures through the host
// shaper
int hostMeasure(void* user, int32_t slot, double width, int widthMode, double height, int heightMode, double* out) {
  auto* core = static_cast<peach_core*>(user);
  if (core->table->slot(slot).kind == PEACH_NODE_LEAF) {
    std::fill(out, out + peach_layout::kHostMeasureResultCount, NAN);
    if (domTextSize(core, slot, width, out)) return 0;
    if (!core->leafMeasurer.measure) return -1;
    return core->leafMeasurer.measure(core->leafMeasurer.user, core->table->handle(slot),
      width, static_cast<peach_measure_mode>(widthMode), height, static_cast<peach_measure_mode>(heightMode),
      out, out + 1);
  }
  const auto status = textMeasure(core, slot, width, widthMode, height, heightMode, out);
  if (status == PEACH_OK && core->leafMeasurer.measure_text_input) {
    double intrinsicHeight;
    if (core->leafMeasurer.measure_text_input(core->leafMeasurer.user, core->table->handle(slot),
        width, static_cast<peach_measure_mode>(widthMode), &intrinsicHeight))
      out[1] = intrinsicHeight;
  }
  return status;
}
static void calculateLayout(peach_core* core, bool placedLists) {
  const CorePhaseScope layoutPhase(core, CorePhase::Layout);
  core->active->leafLayoutPending = false;
  const int root = slotOf(core, core->active->container);
  if (root < 0 || !live(core, root)) return;
  auto& availableFrames = core->active->layoutFrames;
  auto frames = std::exchange(availableFrames, {});
  const bool captureAnchors = std::exchange(core->active->captureAnchorsFromFrames, false);
  std::unordered_set<int> visitedAnchors;
  bool localGeometry = captureAnchors && !placedLists;
  int calcPasses = 0;
  bool attachmentFrames = false;
  const auto calculate = [&] {
    ++calcPasses;
    textLayoutBegin(core);
    peach_layout_calculate(root, core->active->device.width, core->active->device.height, 1);
    if (const char* error = peach_layout_take_error()) core->error = error;
    const auto start = frames.size();
    peach_layout::readNativeFrames(root, frames);
    if (captureAnchors) captureScrollAnchors(core, std::span(frames).subspan(start), visitedAnchors);
    const double* result = peach_layout_commit(core->paintGen, core->boundsGen, 1e12);
    core->paintGen = result[1];
    core->boundsGen = result[2];
  };
  for (;;) {
    const size_t firstFrame = frames.size();
    calculate();
#ifndef PEACH_NO_CSS_CASCADE
    if (cssStyleMeasureContainers(core) && cssStyleRestyle(core)) {
      localGeometry = false;
      applyLayout(core);
      calculate();
    }
    if (cssStyleMeasureAnchors(core)) {
      localGeometry = false;
      applyLayout(core);
      calculate();
    }
#endif
    const size_t beforeAttachments = frames.size();
    textPlaceAttachments(core, frames, firstFrame);
    if (frames.size() != beforeAttachments) attachmentFrames = true;
    // measured extents settle before any row geometry or paint is published.
    if (!listsMeasured(core)) break;
    localGeometry = false;
    listsPlace(core);
    applyLayout(core);
    core->active->leafLayoutPending = false;
  }
  const bool singlePass = calcPasses == 1 && !attachmentFrames;
  if (!singlePass) {
    for (const int slot : core->active->paintDirty)
      if (live(core, slot) && core->cold[slot].paintDirty)
        frames.push_back({slot, false, false, {}});
    core->active->paintDirty.clear();
  }
  std::unordered_set<int> affectedScrolls;
  if (localGeometry && !core->active->cssScrolls.empty()) {
    for (const auto& frame : frames)
      for (int at = frame.slot; at >= 0 && affectedScrolls.insert(at).second;
           at = ints(core, at)[kParent]) {}
    if (singlePass) {
      for (const int slot : core->active->paintDirty)
        if (live(core, slot) && core->cold[slot].paintDirty)
          for (int at = slot; at >= 0 && affectedScrolls.insert(at).second;
               at = ints(core, at)[kParent]) {}
    }
  }
  bool containerMoved = false;
  const auto publishFrame = [&](int slot, const peach_layout::NativeFrame* firstMove, bool forced) {
    if (!live(core, slot)) return;
    const auto* d = lanes(core, slot);
    const bool moved = firstMove &&
        !std::equal(std::begin(firstMove->previous), std::end(firstMove->previous), d);
    if (moved && ints(core, slot)[kFirstChild] >= 0) containerMoved = true;
    const peach_rect rect{d[0], d[1], d[2], d[3]};
    const auto kind = core->table->slot(slot).kind;
    const bool inlineText = kind == PEACH_NODE_TEXT && peach_layout::inBlockFlow(slot);
    const bool changed = std::exchange(core->cold[slot].paintDirty, false);
    const bool paint = moved || changed || forced || inlineText;
    if (paint) paintChanged(core, slot);
    if (paint || core->cold[slot].hasTransform) transformStyleLayout(core, slot);
    if (moved || changed) transformStyleScroll(core, slot);
    // a wrapped inline box can move a line without moving its frame
    if (moved || inlineText || (forced && (ints(core, slot)[kPaintBits] & (kPaintFill | kPaintBorder)) &&
        peach_layout::inlineFragments(slot))) layersChanged(core, slot);
    if (moved && (core->cold[slot].observe & PEACH_CLOSURE_FRAME)) {
      peach_event value{PEACH_EVENT_FRAME_CHANGED, core->active->surface, handleOf(core, slot), core->active->time};
      value.data.frame = rect;
      event(core, value);
    }
    if (kind == PEACH_NODE_TEXT && (inlineText || !textSpan(core, slot))) {
      if (!inlineText) textInsetsSettle(core, slot);
      if (paint) {
        painterText(core, slot, rect);
        if (std::exchange(core->cold[slot].cssTextPaint, CssTextPaint::None) != CssTextPaint::None &&
            !(moved || inlineText))
          layersChanged(core, slot);
      }
    }
    if (paint && kind == PEACH_NODE_IMAGE) painterImage(core, slot);
    else if (paint && kind != PEACH_NODE_TEXT) painterBox(core, slot);
  };
  if (singlePass) {
    for (const auto& frame : frames)
      publishFrame(frame.slot, frame.moved ? &frame : nullptr, frame.forced);
    for (const int slot : core->active->paintDirty)
      if (live(core, slot) && core->cold[slot].paintDirty)
        publishFrame(slot, nullptr, false);
    core->active->paintDirty.clear();
  } else {
  const auto bySlot = [](const auto& a, const auto& b) { return a.slot < b.slot; };
  bool dense = false;
  if (frames.size() >= 128 && frames.size() <= UINT32_MAX) {
    const auto [first, last] = std::minmax_element(frames.begin(), frames.end(), bySlot);
    const int start = first->slot;
    const auto range = size_t(last->slot - start) + 1;
    if (range / 2 <= frames.size()) {
      dense = true;
      struct Selection {
        uint32_t firstMove = 0;
        bool present = false;
        bool forced = false;
      };
      std::vector<Selection> selections(range);
      for (size_t i = 0; i < frames.size(); ++i) {
        const auto& frame = frames[i];
        auto& selection = selections[frame.slot - start];
        selection.present = true;
        selection.forced |= frame.forced;
        if (frame.moved && !selection.firstMove) selection.firstMove = uint32_t(i + 1);
      }
      for (size_t i = 0; i < range; ++i) {
        const auto& selection = selections[i];
        if (!selection.present) continue;
        const auto* firstMove = selection.firstMove ? &frames[selection.firstMove - 1] : nullptr;
        publishFrame(start + int(i), firstMove, selection.forced);
      }
    }
  }
  if (!dense) {
    if (frames.size() == 1) {
      const auto& frame = frames[0];
      publishFrame(frame.slot, frame.moved ? &frame : nullptr, frame.forced);
    } else if (!frames.empty()) {
      std::vector<uint64_t> order;
      order.reserve(frames.size());
      for (uint32_t i = 0; i < frames.size(); ++i)
        order.push_back((uint64_t(uint32_t(frames[i].slot) ^ 0x80000000u) << 32) | i);
      std::sort(order.begin(), order.end());
      for (size_t index = 0; index < order.size();) {
        const uint32_t key = uint32_t(order[index] >> 32);
        const int slot = int32_t(key ^ 0x80000000u);
        const peach_layout::NativeFrame* firstMove = nullptr;
        bool forced = false;
        do {
          const auto& frame = frames[uint32_t(order[index++])];
          forced |= frame.forced;
          if (frame.moved && !firstMove) firstMove = &frame;
        } while (index < order.size() && uint32_t(order[index] >> 32) == key);
        publishFrame(slot, firstMove, forced);
      }
    }
  }
  }
  constexpr size_t kRetainedLayoutFrames = 4096;
  if (frames.capacity() <= kRetainedLayoutFrames && frames.capacity() > availableFrames.capacity()) {
    frames.clear();
    frames.swap(availableFrames);
  }
  refreshCssTextPaint(core);
  cssScrollAndPositionLayoutChanged(core, containerMoved, localGeometry ? &affectedScrolls : nullptr);
  refreshCssStickyLayout(core);
#ifndef PEACH_NO_CSS_CASCADE
  cssStylePositionBackground(core);
#endif
  textFailuresReport(core);
  if (kTypedHost) resizeTargetsUpdate(core);
  if (core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
}
#ifndef PEACH_NO_CSS_CASCADE
void cssStyleRefresh(peach_core* core) {
  if (core->active->transaction) return;
  if (!cssStyleHasWork(core)) return;
  if (cssStyleRestyle(core)) {
    if (core->active->commitLayoutPending) return;
    applyLayout(core);
    relayout(core);
  } else {
    refreshCssTextPaint(core);
    clearLayoutPaint(core);
    if (core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  }
}
#endif

void relayout(peach_core* core) {
  core->active->intersectionsDirty = true;
  const bool committed = std::exchange(core->active->commitLayoutPending, false);
  bool placedLists = false;
  if (committed) {
    placedLists = listsPlace(core);
    applyLayout(core);
  }
  if (!committed) {
    core->active->captureAnchorsFromFrames = false;
    captureScrollAnchors(core);
  }
  calculateLayout(core, placedLists);
  restoreScrollAnchors(core);
  core->active->input->apply_content_offsets(core->active->time);
  listsPresent(core);
}

void relayoutAfterFontChange(peach_core* core) {
  for (const auto& [id, surface] : core->surfaces) {
    const SurfaceScope scope(core, id);
#ifndef PEACH_NO_CSS_CASCADE
    if (cssStyleFontMetricsChanged(core) && !surface->commitLayoutPending) applyLayout(core);
#endif
    if (!surface->transaction) relayout(core);
  }
}

static void scheduleCommitLayout(peach_core* core) {
  if (!std::exchange(core->active->commitLayoutPending, true) && core->services.request_frame)
    core->services.request_frame(core->services.user, core->active->surface);
}

static void scheduleIntrinsicLayout(peach_core* core) {
  if (auto& batch = core->active->layoutBatch) {
    batch->required = true;
  } else if (!std::exchange(core->active->leafLayoutPending, true) && core->services.request_frame) {
    core->services.request_frame(core->services.user, core->active->surface);
  }
}

void finishLayoutBatch(peach_core* core) {
  if (std::exchange(core->active->layoutBatch, std::nullopt)->required) scheduleCommitLayout(core);
}

bool txnCommitDetached(peach_txn* txn) {
  const SurfaceScope scope(txn->core, txn->surface);
  return scope && txn->txn.commitDetached(applyPayload, txn->core);
}
}  // namespace peach_core_impl

extern "C" peach_status peach_mount_layout_batch_begin(peach_core* core, peach_surface surface) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  if (core->active->transaction || core->active->layoutBatch) return PEACH_E_STATE;
  core->active->layoutBatch.emplace();
  return PEACH_OK;
}

extern "C" peach_status peach_mount_layout_batch_end(peach_core* core, peach_surface surface) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  if (core->active->transaction || !core->active->layoutBatch) return PEACH_E_STATE;
  finishLayoutBatch(core);
  return PEACH_OK;
}

extern "C" uint32_t peach_core_abi_version() { return PEACH_CORE_ABI_MINOR; }
extern "C" uint32_t peach_core_extension(const char* name) {
  if (!name) return 0;
#ifndef __EMSCRIPTEN__
  if (!std::strcmp(name, "world-v1") || !std::strcmp(name, "device-services-v1") ||
      !std::strcmp(name, "settings-client-v1") || !std::strcmp(name, "audio-v1") ||
      !std::strcmp(name, "permissions-v1")) return 1;
#endif
#ifndef PEACH_NO_CSS_CASCADE
  if (!std::strcmp(name, "css-cascade-v1") || !std::strcmp(name, "packed-css-creation-v1")) return 1;
#if defined(__APPLE__)
  if (!std::strcmp(name, "css-commit-text-v1") || !std::strcmp(name, "resident-css-classes-v1") ||
      !std::strcmp(name, "resident-css-classes-v2")) return 1;
#endif
#endif
  return !std::strcmp(name, "style-snapshot-v1") || !std::strcmp(name, "list-v1") || !std::strcmp(name, "paint-v1") ||
      !std::strcmp(name, "accessibility-v1") ||
      !std::strcmp(name, "leaf-v1") || !std::strcmp(name, "vector-v1") ? 1 : painterExtension(name);
}
static std::unique_ptr<peach::input::PointerArena> makeInput(peach_core* core) {
  return std::make_unique<peach::input::PointerArena>(
      peach::input::Host{core, inputScrolls, inputObservesTouch, inputHit, inputScrolled, inputTouched,
          recognizerEvent, recognizerPointers, inputNestedScroll,
          [](void* user, int slot, bool horizontal) {
            return scrollContentExtent(static_cast<peach_core*>(user), slot, horizontal);
          },
          [](void* user, int slot) {
            auto* core = static_cast<peach_core*>(user);
            const auto* css = cssScrollFor(core, slot);
            const auto* d = lanes(core, slot);
            return css && css->userAxes == 3 && css->content[0] > d[kWidth] && css->content[1] > d[kHeight];
          },
          [](void* user, int slot, int axis, double goal, double cross, double start) {
            return cssSnapOffset(static_cast<peach_core*>(user), slot, axis, goal, cross, start);
          }, transformStyleLocalPoint,
          [](void* user, int slot) {
            auto* core = static_cast<peach_core*>(user);
            return core->table->slot(slot).kind != PEACH_NODE_SCROLL && isScrollContainer(core, slot);
          },
          [](void* user, int slot, double time) {
            auto* core = static_cast<peach_core*>(user);
            if (!(core->cold[slot].observe & PEACH_CLOSURE_SCROLL)) return;
            const auto* d = lanes(core, slot);
            peach_event value{PEACH_EVENT_SCROLL, core->active->surface, handleOf(core, slot), time};
            value.data.scroll = {d[kScrollX], d[kScrollY], 0, 0, PEACH_SCROLL_MOMENTUM_ENDED, PEACH_SCROLL_PROGRAMMATIC};
            event(core, value);
          },
#ifndef PEACH_NO_CSS_CASCADE
          [](void* user, int slot) { return cssStyleTouchAction(static_cast<peach_core*>(user), slot); },
#else
          nullptr,
#endif
          [](void* user, int slot) {
            const auto* css = cssScrollFor(static_cast<peach_core*>(user), slot);
            return css && css->userAxes;
          },
          [](void* user, int slot) {
            return (static_cast<peach_core*>(user)->cold[slot].observe & PEACH_CLOSURE_TOUCH_SLOP) != 0;
          }, inputHitSlop,
          [](void* user, int slot) { return rightToLeft(static_cast<peach_core*>(user), slot); }});
}

extern "C" peach_status peach_core_create(const peach_host_services* services, peach_core** out) {
  if (!out) return PEACH_E_INVALID;
  *out = nullptr;
  if (owner) return PEACH_E_STATE;
  auto* core = new (std::nothrow) peach_core;
  if (!core) return PEACH_E_NO_MEMORY;
  if (services) core->services = *services;
  owner = core;
  peach_layout_set_host_measure(hostMeasure, core);
  peach_core_scene::Hooks hooks;
  hooks.user = core;
  hooks.buffers = hookBuffers;
  hooks.adopt = hookAdopt;
  hooks.children = hookChildren;
  hooks.allowsChildren = hookAllowsChildren;
  hooks.retire = hookRetire;
  core->values = valuesCreate();
  core->table = std::make_unique<peach_core_scene::Table>(hooks);
  core->resources = resourcesCreate();
  core->paintStyles = paintStylesCreate();
  core->transformStyles = transformStylesCreate();
  core->borderStyles = borderStylesCreate();
  core->shadowStyles = shadowStylesCreate();
  core->textStyles = textStylesCreate();
  core->textModel = textModelCreate();
  core->outlineStyles = outlineStylesCreate();
  core->visualStyles = visualStylesCreate();
  core->painter = painterCreate(core);
  *out = core;
  return PEACH_OK;
}

extern "C" peach_status peach_core_set_leaf_measurer(peach_core* core, const peach_leaf_measurer* measurer) {
  if (!core || (measurer && !measurer->measure)) return PEACH_E_INVALID;
  for (const auto& [id, surface] : core->surfaces)
    if (surface->transaction || surface->root) return PEACH_E_STATE;
  core->leafMeasurer = measurer ? *measurer : peach_leaf_measurer{};
  return PEACH_OK;
}

extern "C" peach_status peach_leaf_invalidate(peach_core* core, peach_node node) {
  if (!core) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  if (!scope) return PEACH_E_STALE_HANDLE;
  if (core->active->transaction) return PEACH_E_STATE;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot)) return PEACH_E_INVALID;
  const auto kind = core->table->slot(slot).kind;
  if (kind != PEACH_NODE_LEAF &&
      (kind != PEACH_NODE_TEXT || !core->leafMeasurer.measure_text_input || textSpan(core, slot)))
    return PEACH_E_INVALID;
  peach_layout_mark_dirty(slot);
  markLayoutPaint(core, slot);
  scheduleIntrinsicLayout(core);
  return PEACH_OK;
}
extern "C" void peach_core_destroy(peach_core* core) {
  if (!core || core != owner) return;
  gHitBounds.erase(core);
  peach_layout_set_host_measure(nullptr, nullptr);
  while (!core->surfaces.empty()) peach_surface_destroy(core, core->surfaces.begin()->first);
  core->table.reset();
  painterDestroy(core->painter);
  valuesDestroy(core->values);
  resourcesDestroy(core->resources);
  paintStylesDestroy(core->paintStyles);
  transformStylesDestroy(core->transformStyles);
  borderStylesDestroy(core->borderStyles);
  shadowStylesDestroy(core->shadowStyles);
  textStylesDestroy(core->textStyles);
  textModelDestroy(core->textModel);
  outlineStylesDestroy(core->outlineStyles);
  visualStylesDestroy(core->visualStyles);
  polylinesDestroy(core->polylines);
  delete core;
  owner = nullptr;
}
extern "C" size_t peach_core_last_error(peach_core* core, char* buffer, size_t cap) {
  if (!core) return 0;
  const size_t len = std::strlen(core->error);
  if (buffer && cap) { const size_t copied = std::min(len, cap - 1); std::memcpy(buffer, core->error, copied); buffer[copied] = 0; }
  return len;
}
extern "C" peach_status peach_surface_create(peach_core* core, const peach_device* device, peach_surface* out) {
  if (!core || !out || !validDevice(device)) return PEACH_E_INVALID;
  const auto id = core->nextSurface++;
  auto surface = std::make_unique<Surface>();
  surface->surface = id;
  surface->device = *device;
  surface->input = makeInput(core);
  surface->lists = listsCreate();
  surface->focus.client = core->detached.focus.client;
  surface->focus.native = core->detached.focus.native;
  surface->focus.nativeUser = core->detached.focus.nativeUser;
  auto* state = surface.get();
  core->surfaces.emplace(id, std::move(surface));
  auto status = peach_surface_set_device(core, id, device);
  peach_txn* txn = nullptr;
  if (status == PEACH_OK) status = peach_txn_begin(core, id, &txn);
  if (status == PEACH_OK) status = txn->txn.create(PEACH_NODE_BOX, &state->container);
  if (status == PEACH_OK) status = peach_txn_commit(txn);
  if (status != PEACH_OK) { peach_surface_destroy(core, id); return status; }
  *out = id;
  return PEACH_OK;
}
extern "C" peach_status peach_surface_set_device(peach_core* core, peach_surface surface, const peach_device* device) {
  const SurfaceScope scope(core, surface);
  if (!scope || !validDevice(device)) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  const auto status = painterDevice(core, *device);
  if (status != PEACH_OK) return status;
  // viewport-dependent styles are invalidated by the cascade below.
  const auto& previous = core->active->device;
  const bool sizeOnly = (previous.width != device->width || previous.height != device->height) &&
      previous.personality == device->personality && previous.scale == device->scale &&
      previous.dark == device->dark && previous.safe_top == device->safe_top &&
      previous.safe_right == device->safe_right && previous.safe_bottom == device->safe_bottom &&
      previous.safe_left == device->safe_left &&
      std::equal(std::begin(previous.corner_radii), std::end(previous.corner_radii), device->corner_radii);
  if (!sizeOnly)
    for (const int slot : core->active->textNodes) markTextDirty(core, slot);
  const bool shrank = device->height < previous.height;
  core->active->device = *device;
  core->active->intersectionsDirty = true;
  valuesDevice(core);
  core->active->input->set_device(device->personality, device->scale);
#ifndef PEACH_NO_CSS_CASCADE
  if (cssStyleRestyle(core)) applyLayout(core);
#endif
  relayout(core);
  // a keyboard that shortens the window leaves a focused native field inside the core's
  // scrollers, which its host cannot scroll; chromium reveals the focused field on that resize
  const int focused = core->active->focus.slot;
  if (shrank && focused >= 0 && (core->cold[focused].focusFlags & PEACH_FOCUS_NATIVE))
    revealNode(core, focused);
  return PEACH_OK;
}
extern "C" peach_status peach_surface_set_root(peach_core* core, peach_surface surface, peach_node root) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  const int slot = surfaceSlot(core, root);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  const int container = slotOf(core, core->active->container);
  if (slot == container) return PEACH_E_INVALID;
  if (ints(core, slot)[kParent] >= 0 && ints(core, slot)[kParent] != container) return PEACH_E_STATE;
  peach_txn* txn = core->active->transaction;
  const bool own = !txn;
  if (own) {
    const auto status = peach_txn_begin(core, surface, &txn);
    if (status != PEACH_OK) return status;
  }
  const peach_node previous = txn->root ? txn->root : core->active->root;
  auto status = previous && previous != root && slotOf(core, previous) >= 0
      ? txn->txn.remove(previous) : PEACH_OK;
  if (status == PEACH_OK) status = txn->txn.insert(core->active->container, root, 0);
  if (status == PEACH_OK) txn->root = root;
  if (own) {
    if (status == PEACH_OK) status = peach_txn_commit(txn);
    if (status != PEACH_OK) peach_txn_abandon(txn);
  }
  return status;
}
extern "C" void peach_surface_destroy(peach_core* core, peach_surface surface) {
  {
    const SurfaceScope scope(core, surface);
    if (!scope) return;
    if (core->active->transaction) peach_txn_abandon(core->active->transaction);
#ifndef PEACH_NO_CSS_CASCADE
    cssStyleDestroy(core);
#endif
    recognizersReset(core);
    listsDestroy(core->active->lists);
    core->active->lists = nullptr;
    core->active->textNodes.clear();
    core->active->nativeScrollNodes.clear();
    core->active->inputPagers.clear();
    core->active->scrollAnchors.clear();
    core->active->layoutScrollAnchors.clear();
    core->active->scrollShifts.clear();
    core->active->scrollKeyboardInsets.clear();
    core->table->releaseSurface(surface);
    valuesCloseSurface(core);
    layersDestroy(core);
    painterSurfaceDestroyed(core);
    intersectionsDestroy(core);
    if (kTypedHost) resizeTargetsDestroy(core);
  }
  core->events.erase(std::remove_if(core->events.begin() + core->eventHead, core->events.end(),
      [surface](const peach_event& value) { return value.surface == surface; }), core->events.end());
  const bool active = core->active->surface == surface;
  core->surfaces.erase(surface);
  if (active) {
    core->active = core->surfaces.empty() ? &core->detached : core->surfaces.begin()->second.get();
    painterUseDevice(core->active->device);
  }
}
extern "C" peach_status peach_txn_begin(peach_core* core, peach_surface surface, peach_txn** out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  auto* txn = new (std::nothrow) peach_txn{
      core, surface, peach_core_scene::Txn(*core->table, surface, std::move(core->active->transactionPayloads))};
  if (!txn) return PEACH_E_NO_MEMORY;
  *out = core->active->transaction = txn;
#if defined(__APPLE__) && !defined(PEACH_NO_CSS_CASCADE)
  txn->cssElements.resident = &core->active->residentCssClasses;
#endif
  ++core->active->transactionGeneration;
  return PEACH_OK;
}
peach_core_scene::Txn* peach_core_txn::scene(peach_txn* txn) { return txn ? &txn->txn : nullptr; }
peach_core_scene::Table& peach_core_scene::sceneSlots() { return *owner->table; }

peach_core_scene::Table* peach_core_txn::sceneNodeTable() {
  return owner ? owner->table.get() : nullptr;
}

const peach_device& peach_core_scene::sceneDevice() { return owner->active->device; }

uint64_t peach_core_scene::topologyRevision() { return owner->topologyRevision; }

std::string_view peach_core_scene::sceneText(int slot) { return peach_scene::text(slot); }

extern "C" uintptr_t peach_scene_slots_lanes(int which) {
  auto& table = peach_core_scene::sceneSlots();
  if (!table.capacity()) return 0;
  switch (which) {
    case 0: return table.capacity();
    case 1: return reinterpret_cast<uintptr_t>(table.integers(0));
    case 2: return reinterpret_cast<uintptr_t>(table.doubles(0));
    case 3: return reinterpret_cast<uintptr_t>(table.floats(0));
    default: return 0;
  }
}

extern "C" void peach_scene_node_flag(int slot, int flag, int on) {
  if (slot < 0) return;
  auto& flags = peach_core_scene::sceneSlots().integers(slot)[kFlags];
  flags = on ? flags | flag : flags & ~flag;
}
peach_core_scene::Table* peach_core_txn::table(peach_core* core, peach_surface& surface) {
  return findSurface(core, surface) ? core->table.get() : nullptr;
}
static const char* styleFieldName(uint32_t field) {
  switch (field) {
#define PEACH_STYLE_FIELD_NAME(key) case PEACH_FIELD_##key: return #key;
    PEACH_CLOSURE_STYLE_FIELDS(PEACH_STYLE_FIELD_NAME)
#undef PEACH_STYLE_FIELD_NAME
  }
  return nullptr;
}
static peach_status setStyle(peach_txn* txn, peach_node node, const uint8_t* record, size_t len, bool snapshot) {
  if (!txn || (!record && len)) return PEACH_E_INVALID;
  const int slot = slotOf(txn->core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  uint32_t matrixColumn = 0;
  std::optional<peach_style_entry> refused;
  const bool valid = walkStyle(record, len, [&](const peach_style_entry& head, size_t span) {
    const bool accepted = [&] {
      const bool matrix = head.field == PEACH_FIELD_transform && head.unit >= PEACH_TRANSFORM_MATRIX_0 && head.unit <= PEACH_TRANSFORM_MATRIX_3;
      if ((matrixColumn && (!matrix || head.unit != matrixColumn)) || (matrix && !matrixColumn && head.unit != PEACH_TRANSFORM_MATRIX_0)) return false;
      if (matrix) matrixColumn = head.unit == PEACH_TRANSFORM_MATRIX_3 ? 0 : head.unit + 1;
      const peach_closure_style_entry entry{head.field, head.unit, {head.value[0], head.value[1], head.value[2], head.value[3]}};
      if (head.field == PEACH_FIELD_boxShadow) return boxShadowStyleValid(head, span);
      if (peach_style_store::gradientStyleOwns(head.field)) return painterGradientValid(head, span);
      const auto text = head.unit == PEACH_STYLE_TEXT
          ? peach_style_store::styleText(head) : std::string_view{};
      const auto gridField = peach_grid::styleField(head.field);
      if (gridField != peach_grid::Field::None)
        return validUtf8(text.data(), text.size()) && peach_grid::validStyle(gridField, head.unit, head.value[0]);
      return validUtf8(text.data(), text.size()) && validStyle(entry, text);
    }();
    if (!accepted) refused = head;
    return accepted;
  });
  if (!valid || matrixColumn) {
    if (!refused) return PEACH_E_SCHEMA;
    const char* name = styleFieldName(refused->field);
    char value[48] = " has an invalid value";
    if (refused->unit != PEACH_STYLE_TEXT && refused->unit != PEACH_STYLE_UNSET)
      std::snprintf(value, sizeof value, " cannot be %g", refused->value[0]);
    auto& text = txn->core->errorText;
    text = std::string(name ? name : "a style field") + value;
    return fail(txn->core, PEACH_E_SCHEMA, text.c_str());
  }
  if (snapshot) {
    const auto pending = txn->styleSnapshots.find(node);
    const auto& previous = pending == txn->styleSnapshots.end() ? txn->core->cold[slot].authoredStyle() : pending->second;
    if (peach_style_store::matchesStyleSnapshot(previous, record, len)) return PEACH_OK;
    std::vector<peach_style_entry> next(len / sizeof(peach_style_entry));
    if (len) std::memcpy(next.data(), record, len);
    const auto changes = peach_style_store::styleSnapshotChanges(previous, next);
    if (!changes.empty()) {
      const auto* bytes = reinterpret_cast<const uint8_t*>(changes.data());
      const auto length = changes.size() * sizeof(peach_style_entry);
      const auto status = txn->txn.payload(kPayloadStyle, node, 0, bytes, length);
      if (status != PEACH_OK) return status;
      valuesOverrideStyle(txn, node, bytes, length);
    }
    txn->styleSnapshots.insert_or_assign(node, std::move(next));
    return PEACH_OK;
  }
  const auto status = txn->txn.payload(kPayloadStyle, node, 0, record, len);
  if (status == PEACH_OK) valuesOverrideStyle(txn, node, record, len);
  return status;
}
extern "C" peach_status peach_txn_set_style(peach_txn* txn, peach_node node, const uint8_t* record, size_t len) {
  return setStyle(txn, node, record, len, false);
}
extern "C" peach_status peach_txn_replace_style(peach_txn* txn, peach_node node, const uint8_t* record, size_t len) {
  return setStyle(txn, node, record, len, true);
}
extern "C" peach_status peach_txn_set_text(peach_txn* txn, peach_node handle, const char* utf8, size_t len) {
  if (!txn || (!utf8 && len)) return PEACH_E_INVALID;
  const int slot = slotOf(txn->core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (txn->core->table->slot(slot).kind != PEACH_NODE_TEXT ||
      !validUtf8(utf8, len)) return PEACH_E_INVALID;
  bool restyle = false;
#ifndef PEACH_NO_CSS_CASCADE
  const SurfaceScope scope(txn->core, txn->surface);
  restyle = cssTextRequiresRestyle(txn->core, slot, std::string_view{utf8, len});
#endif
  const auto status = txn->txn.payload(kPayloadText, handle, restyle, utf8, len);
  txn->textRestyle |= restyle;
  if (status == PEACH_OK) valuesOverride(txn, handle, 0);
  return status;
}
namespace peach::markdown {
peach_status setTextLink(peach_txn* txn, peach_node node, std::string_view url) {
  return txn->txn.payload(peach_core_impl::kPayloadTextLink, node, 0, url.data(), url.size());
}
}

extern "C" peach_status peach_txn_set_scroll(peach_txn* txn, peach_node handle, const peach_scroll_props* props) {
  if (!txn || !props) return PEACH_E_INVALID;
  const int slot = slotOf(txn->core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (props->flags == PEACH_SCROLL_CSS_SNAP) {
    static_assert(sizeof(CssSnapStyle) == 17 * sizeof(double));
    if (txn->core->table->slot(slot).kind == PEACH_NODE_SCROLL) return PEACH_E_INVALID;
    const auto count = props->snap_offset_count;
    const auto* data = props->snap_offsets;
    if (count && (!data || count != 17 ||
        !std::all_of(data, data + count, [](double value) { return std::isfinite(value); })))
      return PEACH_E_INVALID;
    if (count) for (int i = 0; i < 5; ++i)
      if (data[i] < 0 || data[i] > (i == 1 || i == 4 ? 1 : 3) || std::floor(data[i]) != data[i])
        return PEACH_E_INVALID;
    return txn->txn.payload(kPayloadScroll, handle, PEACH_SCROLL_CSS_SNAP,
      reinterpret_cast<const uint8_t*>(data), count * sizeof(double));
  }
  std::vector<uint8_t> bytes;
  if (txn->core->table->slot(slot).kind != PEACH_NODE_SCROLL || !peach::input::encode_scroll_props(*props, bytes))
    return PEACH_E_INVALID;
  return txn->txn.payload(kPayloadScroll, handle, 0, bytes.data(), bytes.size());
}
extern "C" peach_status peach_txn_observe(peach_txn* txn, peach_node handle, uint32_t observe) {
  if (!txn || observe >= (PEACH_CLOSURE_RESIZE << 1)) return PEACH_E_INVALID;
  return txn->txn.payload(kPayloadObserve, handle, observe, nullptr, 0);
}
extern "C" peach_status peach_txn_dom_listen(peach_txn* txn, peach_node handle, peach_node parent,
    peach_node owner, peach_node after, uint32_t flags, const peach_dom_listen* listen) {
  if (!txn || !listen || (flags & ~PEACH_DOM_LISTEN_FLAGS)) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  const DomListen record{*listen, parent, owner, after, flags};
  return txn->txn.payload(kPayloadDomListen, handle, flags,
      reinterpret_cast<const uint8_t*>(&record), sizeof record);
}
extern "C" peach_status peach_txn_list_set(peach_txn* txn, peach_node handle, const peach_list_props* props) {
  if (!txn || !props || peach::list::validate(*props) != PEACH_OK) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  const auto bytes = peach::ListRecord::encode(*props);
  return txn->txn.payload(kPayloadList, handle, 0, bytes.data(), bytes.size());
}
extern "C" peach_status peach_txn_list_set_record(peach_txn* txn, peach_node handle,
                                                   const uint8_t* bytes, size_t length) {
  if (!txn || peach::list::validate(peach::ListRecord(bytes, length)) != PEACH_OK) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  return txn->txn.payload(kPayloadList, handle, 0, bytes, length);
}
extern "C" peach_status peach_txn_list_bind(peach_txn* txn, peach_node handle, uint32_t index) {
  if (!txn) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  return txn->txn.payload(kPayloadListBind, handle, index, nullptr, 0);
}
extern "C" peach_status peach_txn_list_transition(peach_txn* txn, peach_node handle, uint32_t flags,
                                                   const uint8_t* bytes, size_t length) {
  if (!txn || !bytes || !length) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  return txn->txn.payload(kPayloadListBind, handle, flags, bytes, length);
}
extern "C" peach_status peach_txn_commit(peach_txn* txn) {
  if (!txn) return PEACH_E_INVALID;
  auto* core = txn->core;
  const SurfaceScope scope(core, txn->surface);
  auto& batch = core->active->layoutBatch;
  const auto topology = core->topologyRevision;
  auto status = valuesPrepare(core, txn);
  if (status != PEACH_OK) return status;
  const bool detachedCleanup = !txn->root && txn->txn.onlyReleases(core, [](void* host, peach_node node) {
    return layersAwaitRetirement(static_cast<peach_core*>(host), node);
  });
  const bool needsLayout = !core->active->layoutDirty.empty() || valuesPending(core) ||
      (!detachedCleanup && !txn->txn.onlyPayload(kPayloadRecognizer));
  const bool pendingLayout = (batch && batch->required) || core->active->commitLayoutPending;
  // text edits that preserve css state can capture anchors from the changed frames.
  bool frameAnchors = !txn->textRestyle && !valuesPending(core) && txn->txn.onlyPayload(kPayloadText);
#ifndef PEACH_NO_CSS_CASCADE
  frameAnchors = frameAnchors && !cssStyleHasWork(core);
#endif
  if (needsLayout && !frameAnchors && (!pendingLayout || core->active->captureAnchorsFromFrames)) {
    core->active->captureAnchorsFromFrames = false;
    captureScrollAnchors(core, &txn->txn);
  }
  core->active->input->begin_recognizer_batch();
  status = txn->txn.commit(slotOf(core, core->active->container), applyPayload, core);
  if (status != PEACH_OK) {
    core->active->input->end_recognizer_batch();
    return status;
  }
  if (needsLayout && !pendingLayout && frameAnchors)
    core->active->captureAnchorsFromFrames = true;
  if (txn->root) core->active->root = txn->root;
  for (const auto root : txn->retiringBranches) {
    const int slot = surfaceSlot(core, root);
    if (slot < 0 || root == core->active->root || core->table->integers(slot)[kParent] >= 0) continue;
#ifndef PEACH_NO_CSS_CASCADE
    cssStyleExcludeRetiringBranch(core, slot);
#endif
    layersDetachForRetirement(core, root);
  }
  for (auto& [node, entries] : txn->styleSnapshots)
    if (const int slot = slotOf(core, node); slot >= 0) {
      if (!entries.empty() || core->cold[slot].rare)
        core->cold[slot].ensureRare().authoredStyle = std::move(entries);
    }
#ifndef PEACH_NO_CSS_CASCADE
  {
    const CorePhaseScope cssPhase(core, CorePhase::Css);
    cssStyleRestyle(core);
  }
#endif
  valuesCommitted(core);
  recognizersCommitted(core, txn);
  core->active->input->end_recognizer_batch();
  const bool transformOnly = txn->transformUpdate && !txn->requiresLayout &&
                             topology == core->topologyRevision && core->active->layoutDirty.empty();
  const bool layoutRequired = needsLayout && !transformOnly &&
      (!core->active->cssStyle || txn->requiresLayout || topology != core->topologyRevision ||
       !core->active->layoutDirty.empty());
  if (transformOnly) {
    refreshCssTextPaint(core);
    if (txn->transformStyleChanged) core->active->cssPositionProjectionDirty = true;
    if (core->active->cssPositionProjectionDirty) refreshCssPositionProjection(core, false);
    refreshCssTransformOverflow(core);
  }
  const bool deferLayout = txn->deferLayout;
  core->active->transaction = nullptr;
  core->active->transactionPayloads = txn->txn.takePayloadStorage();
#if defined(__APPLE__) && !defined(PEACH_NO_CSS_CASCADE)
  txn->cssElements.commitClasses();
#endif
  delete txn;
  if (layoutRequired && batch) {
    batch->required = true;
  } else if (layoutRequired && deferLayout) {
    scheduleCommitLayout(core);
  } else if (layoutRequired) {
    core->active->commitLayoutPending = true;
    relayout(core);
  } else {
    if (!transformOnly) refreshCssTextPaint(core);
    clearLayoutPaint(core);
    if (core->active->cssPositionProjectionDirty) refreshCssPositionProjection(core, false);
    if (core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  }
  core->active->intersectionsDirty = true;
  focusCommitted(core);
  return PEACH_OK;
}
extern "C" void peach_txn_abandon(peach_txn* txn) {
  if (!txn) return;
  const SurfaceScope scope(txn->core, txn->surface);
  valuesAbandoned(txn->core);
  recognizersAbandoned(txn);
  txn->txn.abandon();
  txn->core->active->transaction = nullptr;
  txn->core->active->transactionPayloads = txn->txn.takePayloadStorage();
  delete txn;
}
extern "C" uint32_t peach_core_style_schema(peach_core*) { return PEACH_CLOSURE_SCHEMA; }
extern "C" void peach_mount_scroll_content_padding(peach_core* core, peach_node scroll, const float edges[4]) {
  const peach_core_impl::SurfaceScope scope(core, scroll);
  const int slot = slotOf(core, scroll);
  if (slot < 0 || !live(core, slot) || core->active->transaction) return;
  const int content = ints(core, slot)[kFirstChild];
  if (content < 0 || core->table->slot(content).kind != PEACH_NODE_BOX) return;
  const std::array<float, 4> effective = {edges[0], edges[1], edges[2], edges[3]};
  if (effective == std::array<float, 4>{}) {
    if (!core->scrollContentPadding.erase(content)) return;
  } else {
    auto& padding = core->scrollContentPadding[content];
    if (padding.edges == effective) return;
    padding.edges = effective;
  }
  if (!core->cold[content].layoutDirty) core->active->layoutDirty.push_back(content);
  core->cold[content].layoutDirty = true;
  applyLayout(core);
  relayout(core);
}

extern "C" peach_status peach_node_frame(peach_core* core, peach_node handle, peach_rect* out) {
  const peach_core_impl::SurfaceScope scope(core, handle);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || !(core->cold[slot].observe & PEACH_CLOSURE_FRAME)) return PEACH_E_STATE;
  peach_core_impl::settleLayout(core);
  const auto* d = lanes(core, slot);
  *out = {d[0], d[1], d[2], d[3]};
  return PEACH_OK;
}
extern "C" int peach_node_content_size(peach_core* core, peach_node handle, double out[2]) {
  const peach_core_impl::SurfaceScope scope(core, handle);
  if (!core || !out) return 0;
  const int slot = slotOf(core, handle);
  if (slot < 0 || !live(core, slot)) return 0;
  settleLayout(core);
  return peach_layout::containedContentSize(slot, out);
}
extern "C" peach_status peach_core_scroll_to(peach_core* core, peach_node handle, double x, double y,
    uint32_t allow_overflow) {
  const peach_core_impl::SurfaceScope scope(core, handle);
  if (!core || !std::isfinite(x) || !std::isfinite(y) || allow_overflow > 1) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot)) return PEACH_E_STATE;
  settleLayout(core);
  const bool native = core->table->slot(slot).kind == PEACH_NODE_SCROLL;
  if (!native && !isScrollContainer(core, slot))
    return peach_layout::usesCssLayout(slot) ? PEACH_OK : PEACH_E_INVALID;
  if (!native) {
    if (auto* css = cssScrollFor(core, slot)) css->wheelEnd = 0;
    x = cssSnapOffset(core, slot, 0, x, y, NAN);
    y = cssSnapOffset(core, slot, 1, y, x, NAN);
  }
  programScroll(core, slot, x, y, native && allow_overflow);
  return PEACH_OK;
}
bool peach_core_impl::keyScroll(peach_core* core, int slot, int axis, ScrollStep step, double sign) {
  settleLayout(core);
  for (int at = slot; at >= 0;) {
    if (userScroll(core, at).axes & (1 << axis)) {
      const auto* bounds = lanes(core, at);
      const double before[2] = {bounds[kScrollX], bounds[kScrollY]};
      const double length = bounds[2 + axis];
      const double distance = step == ScrollStep::line ? scrollLine
        : step == ScrollStep::page ? scrollPage(length)
        : scrollContentExtent(core, at, axis == 0);
      double target[2] = {before[0], before[1]};
      target[axis] += sign * distance;
      core->active->input->scroll_to(at, target[0], target[1], false, core->active->time, PEACH_SCROLL_USER);
      if (bounds[kScrollX] != before[0] || bounds[kScrollY] != before[1]) return true;
    }
    at = peach_paint::scrollParent(at, ints(core, at)[kParent]);
  }
  return false;
}

extern "C" peach_status peach_core_animate_scroll(peach_core* core, peach_node handle, double x, double y) {
  const peach_core_impl::SurfaceScope scope(core, handle);
  if (!core || !std::isfinite(x) || !std::isfinite(y)) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot)) return PEACH_E_STATE;
  settleLayout(core);
  if (core->table->slot(slot).kind != PEACH_NODE_SCROLL) {
    if (!isScrollContainer(core, slot)) return peach_layout::usesCssLayout(slot) ? PEACH_OK : PEACH_E_INVALID;
    x = cssSnapOffset(core, slot, 0, x, y, NAN);
    y = cssSnapOffset(core, slot, 1, y, x, NAN);
  }
  core->active->input->animate_scroll(slot, x, y);
  if (core->services.request_frame) core->services.request_frame(core->services.user, core->active->surface);
  return PEACH_OK;
}
namespace {
// each scroller under the point takes what it can, innermost first
peach_wheel_result wheelScroll(peach_core* core, int hit, double dx, double dy, double time) {
  if (core->active->hostCssScroll) return PEACH_WHEEL_PASSED;
  bool moved = false;
  for (int at = hit; at >= 0 && (dx || dy);) {
    const auto [axes, css] = userScroll(core, at);
    if ((dx && (axes & 1)) || (dy && (axes & 2))) {
      const auto* bounds = lanes(core, at);
      const double beforeX = bounds[kScrollX], beforeY = bounds[kScrollY];
      core->active->input->scroll_to(at, beforeX + (axes & 1 ? dx : 0),
          beforeY + (axes & 2 ? dy : 0), false, time, PEACH_SCROLL_USER);
      const double consumedX = bounds[kScrollX] - beforeX, consumedY = bounds[kScrollY] - beforeY;
      dx -= consumedX;
      dy -= consumedY;
      moved |= consumedX != 0 || consumedY != 0;
      if (css && (consumedX || consumedY)) cssSnapWheel(core, *css, beforeX, beforeY, time);
    }
    at = peach_paint::scrollParent(at, ints(core, at)[kParent]);
  }
  return moved ? PEACH_WHEEL_SCROLLED : PEACH_WHEEL_PASSED;
}
}  // namespace

extern "C" peach_wheel_result peach_input_wheel(peach_core* core, peach_surface surface, double x, double y,
    double dx, double dy, double time, uint32_t* held) {
  return wheelInput(core, surface, PEACH_NODE_NONE, x, y, dx, dy, time, held);
}

peach_wheel_result peach_core_impl::wheelInput(peach_core* core, peach_surface surface, peach_node subtree,
    double x, double y, double dx, double dy, double time, uint32_t* held) {
  if (!held) return PEACH_WHEEL_PASSED;
  const uint32_t inputMode = *held;
  *held = 0;
  const SurfaceScope scope(core, surface);
  if (!scope || core->active->transaction || !std::isfinite(x) || !std::isfinite(y) ||
      !std::isfinite(dx) || !std::isfinite(dy) || !std::isfinite(time)) return PEACH_WHEEL_PASSED;
  const bool zoom = inputMode & PEACH_WHEEL_MAGNIFY_FLAG;
  const auto phase = peach::recognizers::wheelPhase(inputMode);
  const bool magnify = phase != peach::input::gesture::WheelPhase::kDelta;
  const bool wantsGestureWheel = core->active->input->wants_wheel();
  if (!wantsGestureWheel && (magnify || (!core->active->wheelObservers && core->active->hostCssScroll)))
    return PEACH_WHEEL_PASSED;
  settleLayout(core);
  const int root = surfaceSlot(core, subtree ? subtree : core->active->container);
  if (root < 0) return PEACH_WHEEL_PASSED;
  const auto gesture = [&] {
    if (!core->active->input->wheel(root, phase, {x, y, dx, dy, time, zoom})) return false;
    if (core->services.request_frame)
      core->services.request_frame(core->services.user, core->active->surface);
    return true;
  };
  // unclaimed ctrl+wheel deltas can scroll. native magnify events carry scale.
  if (zoom && wantsGestureWheel && gesture()) return PEACH_WHEEL_PREVENTED;
  if (magnify) return PEACH_WHEEL_PASSED;
  const int hit = (core->active->wheelObservers || !core->active->hostCssScroll)
      ? hitWalk(core, root, x, y).slot : -1;
  if (core->active->wheelObservers) {
    int observer = -1;
    bool blocking = false;
    for (int at = hit; at >= 0; at = ints(core, at)[kParent]) {
      const uint32_t observe = core->cold[at].observe;
      if (!(observe & PEACH_CLOSURE_WHEEL)) continue;
      if (observer < 0) observer = at;
      blocking |= (observe & PEACH_CLOSURE_WHEEL_BLOCKING) != 0;
    }
    const int target = observer >= 0 ? domPointerTarget(core, hit) : -1;
    if (target >= 0) {
      if (blocking) {
        *held = ++core->active->nextHeldWheel;
        core->active->heldWheels.push_back({*held, x, y, dx, dy, time});
      }
      const peach_node node = handleOf(core, target);
      peach_rect bounds{};
      peach_node_bounding_client_rect(core, node, &bounds);
      peach_event value{PEACH_EVENT_WHEEL, core->active->surface, node, time};
      value.data.wheel = {x, y, dx, dy, *held, x - bounds.x, y - bounds.y};
      event(core, value);
      if (blocking) return PEACH_WHEEL_HELD;
    }
  }
  if (!zoom && wantsGestureWheel && gesture()) return PEACH_WHEEL_PREVENTED;
  if (core->active->hostCssScroll) return PEACH_WHEEL_PASSED;
  return wheelScroll(core, hit, dx, dy, time);
}
extern "C" peach_wheel_result peach_input_wheel_resolve(peach_core* core, peach_surface surface, uint32_t held,
    int prevented) {
  const SurfaceScope scope(core, surface);
  if (!scope || core->active->transaction) return PEACH_WHEEL_HELD;
  const auto found = std::find_if(core->active->heldWheels.begin(), core->active->heldWheels.end(),
      [held](const auto& wheel) { return wheel.id == held; });
  if (found == core->active->heldWheels.end()) return PEACH_WHEEL_PREVENTED;
  const auto wheel = *found;
  core->active->heldWheels.erase(found);
  if (prevented) return PEACH_WHEEL_PREVENTED;
  settleLayout(core);
  const int root = slotOf(core, core->active->container);
  if (root < 0) return PEACH_WHEEL_PASSED;
  return wheelScroll(core, hitWalk(core, root, wheel.x, wheel.y).slot, wheel.dx, wheel.dy, wheel.time);
}
extern "C" peach_status peach_input_pointer(peach_core* core, peach_surface surface, peach_pointer_phase phase,
    uint32_t pointer, double x, double y, double time) {
  const peach_pointer_point point{pointer, 0, x, y};
  return peach_input_pointers(core, surface, phase, &point, 1, time);
}
extern "C" peach_node peach_mount_hit_test(peach_core* core, peach_surface surface, double x, double y) {
  return peach_mount_hit_test_in_root(core, surface, 0, x, y);
}
namespace {
bool hasHoistedDescendantAbove(peach_core* core, int root, int container) {
  for (const int projected : core->active->cssProjectedNodes) {
    const int host = peach_paint::cssPaintParent(projected);
    if (host < 0) continue;
    for (int at = projected; at >= 0 && at != host; at = ints(core, at)[kParent])
      if (at == root) return true;
  }
  std::vector<int32_t> members;
  for (int up = ints(core, root)[kParent]; up >= 0; up = ints(core, up)[kParent]) {
    if (transformStylePreservesDepth(core, up)) return true;
    if ((ints(core, up)[kFlags] & kHoistHost) && peach_paint::hasFabricHoistMembers(up)) {
      members.clear();
      peach_paint::appendHoistedMembers(up, members);
      for (const int member : members) {
        for (int at = member; at >= 0 && at != up; at = ints(core, at)[kParent])
          if (at == root) return true;
      }
    }
    if (up == container) break;
  }
  return false;
}
}  // namespace

extern "C" peach_node peach_mount_hit_test_in_root(peach_core* core, peach_surface surface, peach_node subtree,
    double x, double y) {
  const SurfaceScope scope(core, surface);
  if (!scope || !std::isfinite(x) || !std::isfinite(y)) return 0;
  settleLayout(core);
  // a native host's subtree hit-tests on its own: sibling hosts (other tabs, stacked screens) share
  // its coordinates in the core but are not on screen where uikit delivered the touch. a descendant
  // hoisted above the subtree hit-tests in its stacking host, so walk the container only when a
  // strict ancestor actually hosts a member from this subtree.
  const int root = surfaceSlot(core, subtree ? subtree : core->active->container);
  if (root < 0) return 0;
  const int container = slotOf(core, core->active->container);
  if (!core->active->inputPagers.empty()) {
    for (int ancestor = root; ancestor >= 0; ancestor = ints(core, ancestor)[kParent]) {
      if (!inputPagerPage(core, ancestor)) continue;
      const int hit = inputHit(core, container, x, y);
      for (int at = hit; at >= 0; at = ints(core, at)[kParent])
        if (at == root) return handleOf(core, hit);
      return 0;
    }
  }
  if (root != container && container >= 0 && hasHoistedDescendantAbove(core, root, container)) {
    const int hoisted = inputHit(core, container, x, y);
    for (int at = hoisted; at >= 0; at = ints(core, at)[kParent])
      if (at == root) return handleOf(core, hoisted);
  }
  const int hit = inputHit(core, root, x, y);
  return hit < 0 ? 0 : handleOf(core, hit);
}
extern "C" int peach_mount_native_gesture_blocked(peach_core* core, peach_node node) {
  if (!core) return 0;
  const SurfaceScope scope(core, node);
  return scope && core->active->input->native_gesture_blocked(slotOf(core, node));
}
extern "C" int peach_mount_hit_slop_contains(peach_core* core, peach_node node, double x, double y) {
  if (!core) return 0;
  const SurfaceScope scope(core, node);
  const int slot = slotOf(core, node);
  if (slot < 0 || !live(core, slot)) return 0;
  settleLayout(core);
  return !(ints(core, slot)[kFlags] & kOverflowClip) &&
      hitSlopContains(core, slot, x, y) && painterClipContains(slot, lanes(core, slot), x, y);
}

#ifndef __EMSCRIPTEN__
namespace {
std::optional<peach::hit::WorldHit> pickWorld(peach_core* core, int slot, const peach::hit::WorldTarget& world,
    double x, double y) {
  const auto* box = lanes(core, slot);
  if (!(box[kWidth] > 0) || !(box[kHeight] > 0)) return {};
  return world.pick(2 * x / box[kWidth] - 1, 1 - 2 * y / box[kHeight]);
}

void worldPointers(peach_core* core, int root, peach_pointer_phase phase,
    const peach_pointer_point* points, size_t count, double time, const std::vector<int>& hits) {
  auto& worlds = core->active->worlds;
  auto& pointers = core->active->worldPointers;
  if (worlds.empty()) return;
  const bool terminal = phase == PEACH_POINTER_UP || phase == PEACH_POINTER_CANCEL;
  for (size_t i = 0; i < count; ++i) {
    const auto point = points[i];
    if (point.stationary) continue;
    if (phase == PEACH_POINTER_DOWN) {
      const int hit = hits.empty() ? inputHit(core, root, point.x, point.y) : hits[i];
      pointers.erase(point.pointer);
      if (hit >= 0) {
        const auto node = handleOf(core, hit);
        if (worlds.contains(node)) pointers.emplace(point.pointer, node);
      }
    }
    const auto found = pointers.find(point.pointer);
    if (found == pointers.end()) continue;
    const auto node = found->second;
    const int slot = slotOf(core, node);
    const auto& world = worlds.at(node);
    const auto* box = lanes(core, slot);
    if (terminal) pointers.erase(found);
    double x = point.x, y = point.y;
    if (!transformStyleLocalPoint(core, slot, x, y)) {
      world->pointer(PEACH_POINTER_CANCEL, point.pointer, 0, 0, box[kWidth], box[kHeight], time);
      pointers.erase(point.pointer);
      continue;
    }
    world->pointer(phase, point.pointer, x, y, box[kWidth], box[kHeight], time);
  }
}
}

extern "C" peach_status peach_world_pick(peach_core* core, peach_surface surface, double x, double y,
    peach_world_hit* out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !out || !std::isfinite(x) || !std::isfinite(y)) return PEACH_E_INVALID;
  *out = {};
  if (core->active->worlds.empty()) return PEACH_E_STATE;
  settleLayout(core);
  const int root = slotOf(core, core->active->container);
  const int slot = root < 0 ? -1 : inputHit(core, root, x, y);
  if (slot < 0) return PEACH_E_STATE;
  const auto node = handleOf(core, slot);
  const auto found = core->active->worlds.find(node);
  if (found == core->active->worlds.end() || !transformStyleLocalPoint(core, slot, x, y)) return PEACH_E_STATE;
  const auto hit = pickWorld(core, slot, *found->second, x, y);
  if (!hit) return PEACH_E_STATE;
  *out = {node, hit->entity, {hit->point[0], hit->point[1], hit->point[2]}};
  return PEACH_OK;
}

bool peach::hit::setWorldTarget(peach_core* core, peach_node node, std::shared_ptr<WorldTarget> target) {
  const SurfaceScope scope(core, node);
  if (!scope) return false;
  const int slot = slotOf(core, node);
  if (slot < 0 || !live(core, slot)) return false;
  auto& worlds = core->active->worlds;
  std::erase_if(core->active->worldPointers, [node](const auto& entry) { return entry.second == node; });
  if (target) worlds.insert_or_assign(node, std::move(target));
  else worlds.erase(node);
  return true;
}

std::vector<peach::hit::WorldElement> peach::hit::worldElements(peach_core* core, peach_node node) {
  const SurfaceScope scope(core, node);
  if (!scope) return {};
  const auto& worlds = core->active->worlds;
  const auto found = worlds.find(node);
  return found == worlds.end() ? std::vector<WorldElement>{} : found->second->elements();
}

bool peach::hit::activateWorldEntity(peach_core* core, peach_node node, uint32_t entity) {
  const auto elements = worldElements(core, node);
  const auto item = std::ranges::find(elements, entity, [](const auto& value) { return value.hit.entity; });
  if (item == elements.end()) return false;
  const SurfaceScope scope(core, node);
  if (!scope) return false;
  const auto found = core->active->worlds.find(node);
  if (found == core->active->worlds.end()) return false;
  const auto* box = lanes(core, slotOf(core, node));
  found->second->activate(entity, box[kWidth], box[kHeight], core->active->time);
  return true;
}
#endif

#ifndef PEACH_NO_CSS_CASCADE
static void updateCssPress(peach_core* core, peach_pointer_phase phase, const peach_pointer_point& point,
    int root, double time) {
  auto& surface = *core->active;
  auto& pending = surface.cssPressPending;
  const auto press = std::ranges::find(pending, point.pointer, &Surface::CssPress::pointer);
  if (press == pending.end()) return;
  if (phase == PEACH_POINTER_MOVE || (phase == PEACH_POINTER_UP && press->delay)) {
    const int target = surfaceSlot(core, press->target);
    if (target >= 0) {
      int hit = inputHit(core, root, point.x, point.y);
      while (hit >= 0 && hit != target) hit = ints(core, hit)[kParent];
      if (hit == target) {
        // uikit can deliver a delayed began after the recognizers have seen the lift.
        if (phase == PEACH_POINTER_UP) {
          press->releaseAt = time + 90.0;
          if (core->services.request_frame) core->services.request_frame(core->services.user, surface.surface);
        }
          return;
      }
    }
  }
  pending.erase(press);
  peach_mount_input_highlight(core, surface.surface, point.pointer, false);
}
#endif

static peach_status inputPointers(peach_core* core, peach_surface surface, peach_pointer_phase phase,
    const peach_pointer_point* points, size_t count, double time, const peach_node* hits, bool nativeViewTouches,
    const uint8_t* delaysContentTouches = nullptr, peach_node subtree = 0) {
  const SurfaceScope scope(core, surface);
  if (!scope || !points || !count || !std::isfinite(time) ||
      phase < PEACH_POINTER_DOWN || phase > PEACH_POINTER_CANCEL) return PEACH_E_INVALID;
  for (size_t i = 0; i < count; i++) {
    if (points[i].stationary > 1 || !std::isfinite(points[i].x) || !std::isfinite(points[i].y)) return PEACH_E_INVALID;
    for (size_t j = 0; j < i; j++)
      if (points[j].pointer == points[i].pointer) return PEACH_E_INVALID;
  }
  if (slotOf(core, core->active->root) < 0) return PEACH_E_STATE;
  settleLayout(core);
  const int root = surfaceSlot(core, subtree ? subtree : core->active->container);
  if (root < 0 || !live(core, root)) return PEACH_E_STALE_HANDLE;
  std::vector<int> hitSlots;
  if ((hits || subtree) && phase == PEACH_POINTER_DOWN) {
    hitSlots.assign(count, -1);
    for (size_t i = 0; i < count; ++i) {
      if (points[i].stationary) continue;
      const peach_node hit = hits ? hits[i]
          : peach_mount_hit_test_in_root(core, surface, subtree, points[i].x, points[i].y);
      if (!hit) continue;
      const int slot = surfaceSlot(core, hit);
      if (slot < 0 || !live(core, slot)) return PEACH_E_STALE_HANDLE;
      hitSlots[i] = slot;
    }
  }
  // UIKit's range recognizer owns text selection on native touch streams.
  if (!nativeViewTouches && count == 1 &&
      (phase == PEACH_POINTER_DOWN || core->active->selection.press)) {
    const int hit = hitSlots.empty() ? inputHit(core, root, points[0].x, points[0].y) : hitSlots[0];
    const auto result = textSelectionPointer(core, phase, points[0], hit, time);
    if (result == TextPointer::Consume) return PEACH_OK;
    if (result == TextPointer::Cancel) phase = PEACH_POINTER_CANCEL;
  } else if (phase == PEACH_POINTER_DOWN || phase == PEACH_POINTER_CANCEL) {
    core->active->selection.press.reset();
  }
  const size_t before = core->events.size();
  // a separate window limits hit testing, but the path still reaches the document
  const int container = subtree ? slotOf(core, core->active->container) : root;
  const auto status = core->active->input->pointers(container, phase, points, count, time,
      hitSlots.empty() ? nullptr : hitSlots.data(), nativeViewTouches, delaysContentTouches);
  for (size_t i = before; i < core->events.size() && phase == PEACH_POINTER_DOWN; ++i) {
    if (core->events[i].type != PEACH_EVENT_TOUCH) continue;
    auto& touch = core->events[i].data.touch;
    const auto at = std::find_if(points, points + count, [&](const auto& point) { return point.pointer == touch.pointer; });
    if (at == points + count) continue;
    const int hit = hitSlots.empty() ? inputHit(core, root, at->x, at->y) : hitSlots[at - points];
    touch.hit = hit < 0 ? PEACH_NODE_NONE : handleOf(core, hit);
  }
#ifndef __EMSCRIPTEN__
  if (status == PEACH_OK) worldPointers(core, root, phase, points, count, time, hitSlots);
#endif
  if (status == PEACH_OK) {
    int hit = -1;
    for (size_t i = 0; i < count && phase == PEACH_POINTER_DOWN; ++i)
      if (!points[i].stationary) {
        hit = hitSlots.empty() ? inputHit(core, root, points[i].x, points[i].y) : hitSlots[i];
        break;
      }
    focusPointers(core, phase, {points, count}, hit, time, before);
  }
#ifndef PEACH_NO_CSS_CASCADE
  if (status == PEACH_OK && core->active->cssStyle && phase != PEACH_POINTER_MOVE && !nativeViewTouches) {
    int hit = -1;
    if (phase == PEACH_POINTER_DOWN) {
      for (size_t i = 0; i < count; ++i) {
        if (points[i].stationary) continue;
        hit = hitSlots.empty() ? inputHit(core, root, points[i].x, points[i].y) : hitSlots[i];
        break;
      }
    }
    cssStylePointer(core, hit, true);
    cssStyleRefresh(core);
  } else if (status == PEACH_OK && core->active->cssStyle && nativeViewTouches) {
    auto& pending = core->active->cssPressPending;
    for (size_t i = 0; i < count; ++i) {
      if (points[i].stationary) continue;
      if (phase != PEACH_POINTER_DOWN) {
        updateCssPress(core, phase, points[i], root, time);
        continue;
      }
      const uint32_t pointer = points[i].pointer;
      const auto owner = core->active->cssPressOwner;
      bool cancelHighlight = false;
      std::erase_if(pending, [&](const auto& press) {
        if (press.pointer != pointer && !std::isfinite(press.releaseAt)) return false;
        cancelHighlight |= press.pointer == owner;
        return true;
      });
      if (cancelHighlight) peach_mount_input_highlight(core, surface, owner, false);
      const auto hit = hitSlots.empty() ? inputHit(core, root, points[i].x, points[i].y) : hitSlots[i];
      if (hit >= 0) {
        // the active chain starts at the hit child, but crossing siblings stays within the tap target.
        const int target = core->active->input->tap_target(hit);
        pending.push_back({pointer, handleOf(core, hit), handleOf(core, target),
          delaysContentTouches ? delaysContentTouches[i] : uint8_t{0}});
      }
    }
  }
#endif
  return status;
}
extern "C" peach_status peach_input_pointers(peach_core* core, peach_surface surface, peach_pointer_phase phase,
    const peach_pointer_point* points, size_t count, double time) {
  return inputPointers(core, surface, phase, points, count, time, nullptr, false);
}
extern "C" peach_status peach_mount_input_pointers(peach_core* core, peach_surface surface, peach_pointer_phase phase,
    const peach_pointer_point* points, size_t count, double time, const peach_node* hits,
    const uint8_t* delaysContentTouches) {
  return inputPointers(core, surface, phase, points, count, time, hits, true, delaysContentTouches);
}
extern "C" peach_status peach_mount_input_pointers_in_root(peach_core* core, peach_surface surface, peach_node root,
    peach_pointer_phase phase, const peach_pointer_point* points, size_t count, double time) {
  return inputPointers(core, surface, phase, points, count, time, nullptr, false, nullptr, root);
}
extern "C" void peach_mount_input_highlight(peach_core* core, peach_surface surface, uint32_t pointer, int highlighted) {
#ifndef PEACH_NO_CSS_CASCADE
  const SurfaceScope scope(core, surface);
  if (!scope || !core->active->cssStyle) return;
  if (highlighted) {
    if (core->active->cssPressOwner) return;
    const auto& pending = core->active->cssPressPending;
    const auto press = std::ranges::find(pending, pointer, &peach_core_impl::Surface::CssPress::pointer);
    if (press == pending.end()) return;
    const int hit = surfaceSlot(core, press->hit);
    if (hit < 0 || !live(core, hit)) return;
    core->active->cssPressOwner = pointer;
    cssStylePointer(core, -1, false);
    cssStylePointer(core, hit, true);
    cssStyleRefresh(core);
  } else {
    if (core->active->cssPressOwner != pointer) return;
    // a delayed scroll-view tap holds :active until releaseAt so a UIControl
    // firing setHighlighted:YES then NO in one turn still paints its press.
    const auto& pending = core->active->cssPressPending;
    const auto press = std::ranges::find(pending, pointer, &peach_core_impl::Surface::CssPress::pointer);
    if (press != pending.end() && std::isfinite(press->releaseAt) && core->active->time < press->releaseAt) {
      return;
    }
    core->active->cssPressOwner = 0;
    cssStylePointer(core, -1, true);
    cssStyleRefresh(core);
  }
#endif
}
extern "C" peach_status peach_mount_input_view_touches(peach_core* core, peach_surface surface, peach_touch_phase phase,
    const peach_pointer_point* points, size_t count, double time, uint32_t* began_content_gesture) {
  const SurfaceScope scope(core, surface);
  if (!scope || !points || !count || !std::isfinite(time) ||
      phase < PEACH_TOUCH_BEGAN || phase > PEACH_TOUCH_CANCELLED || !began_content_gesture) return PEACH_E_INVALID;
  for (size_t i = 0; i < count; ++i)
    if (!std::isfinite(points[i].x) || !std::isfinite(points[i].y)) return PEACH_E_INVALID;
  *began_content_gesture = 0;
  for (size_t i = 0; i < count; ++i) {
    *began_content_gesture |= core->active->input->view_touch(points[i].pointer, phase, points[i].x, points[i].y, time);
#ifndef PEACH_NO_CSS_CASCADE
    if (!core->active->cssStyle) continue;
    const uint32_t pointer = points[i].pointer;
    if (phase == PEACH_TOUCH_BEGAN) {
      // a control reports touches immediately, but only uikit knows when to highlight it in a scroll view.
      const auto& pending = core->active->cssPressPending;
      const auto press = std::ranges::find(pending, pointer, &Surface::CssPress::pointer);
      if (press != pending.end() && press->delay != 2) peach_mount_input_highlight(core, surface, pointer, true);
    } else if (phase == PEACH_TOUCH_CANCELLED) {
      updateCssPress(core, PEACH_POINTER_CANCEL, points[i], -1, time);
    }
#endif
  }
  return PEACH_OK;
}
extern "C" peach_status peach_input_hover(peach_core* core, peach_surface surface, peach_hover_phase phase,
    uint32_t pointer, double x, double y, double time) {
  return hoverInput(core, surface, phase, pointer, x, y, time, std::nullopt);
}

peach_status peach_core_impl::hoverInput(peach_core* core, peach_surface surface, peach_hover_phase phase,
    uint32_t pointer, double x, double y, double time, std::optional<peach_node> target) {
  const SurfaceScope scope(core, surface);
  if (!scope || !std::isfinite(x) || !std::isfinite(y) || !std::isfinite(time) ||
      (phase != PEACH_HOVER_MOVE && phase != PEACH_HOVER_EXIT)) return PEACH_E_INVALID;
  if (slotOf(core, core->active->root) < 0) return PEACH_E_STATE;
  settleLayout(core);
  const int root = slotOf(core, core->active->container);
  const bool exit = phase == PEACH_HOVER_EXIT;
  const int hit = exit ? -1 : target ? surfaceSlot(core, *target) : inputHit(core, root, x, y);
  const size_t before = core->events.size();
  core->active->input->hover(root, exit, pointer, x, y, time, hit);
  core->active->hoverTarget = hit >= 0 ? handleOf(core, hit) : 0;
  for (size_t i = before; i < core->events.size(); ++i)
    if (core->events[i].type == PEACH_EVENT_GESTURE)
      core->events[i].data.gesture.hover_hit = core->active->hoverTarget;
#ifndef PEACH_NO_CSS_CASCADE
  if (core->active->cssStyle) {
    cssStylePointer(core, hit, false);
    cssStyleRefresh(core);
  }
#endif
  return PEACH_OK;
}
static void settleEventLayout(peach_core* core, const Surface& surface) {
  if (!surface.commitLayoutPending && !surface.leafLayoutPending) return;
  const SurfaceScope scope(core, surface.surface);
  settleLayout(core);
}

extern "C" size_t peach_core_drain_events(peach_core* core, peach_event* out, size_t cap) {
  if (!core || !out || !cap) return 0;
  for (const auto& [id, surface] : core->surfaces) settleEventLayout(core, *surface);
  if (core->eventHead == core->events.size()) return 0;
  const size_t count = std::min(core->events.size() - core->eventHead, cap);
  std::copy_n(core->events.begin() + static_cast<std::ptrdiff_t>(core->eventHead), count, out);
  for (size_t index = 0; index < count; ++index) {
    if (auto* surface = findSurface(core, out[index].surface)) --surface->pendingEvents;
    if (out[index].type == PEACH_EVENT_SCROLL)
      out[index].data.scroll.following_end = peach_list_scroll_following(core, out[index].node);
  }
  core->eventHead += count;
  if (core->eventHead == core->events.size()) { core->events.clear(); core->eventHead = 0; }
  return count;
}
extern "C" size_t peach_core_pending_events(peach_core* core) {
  return core ? core->events.size() - core->eventHead : 0;
}
extern "C" size_t peach_core_drain_surface_events(peach_core* core, peach_surface surface, peach_event* out,
    size_t cap) {
  return core ? peach_core_impl::drainSurfaceEvents(core, surface, out, cap) : 0;
}

size_t peach_core_impl::drainSurfaceEvents(peach_core* core, peach_surface id, peach_event* out,
    size_t cap) {
  auto* surface = findSurface(core, id);
  if (!surface || !out || !cap) return 0;
  settleEventLayout(core, *surface);
  if (!surface->pendingEvents) return 0;
  size_t drained = 0;
  const auto begin = core->events.begin() + core->eventHead;
  auto remaining = begin;
  for (auto event = begin; event != core->events.end(); ++event) {
    if (event->surface == id && drained < cap) out[drained++] = *event;
    else *remaining++ = *event;
  }
  core->events.erase(remaining, core->events.end());
  surface->pendingEvents -= drained;
  for (size_t index = 0; index < drained; ++index)
    if (out[index].type == PEACH_EVENT_SCROLL)
      out[index].data.scroll.following_end = peach_list_scroll_following(core, out[index].node);
  if (core->events.size() == core->eventHead) {
    core->events.clear();
    core->eventHead = 0;
  }
  return drained;
}

peach_status peach_core_impl::advance(peach_core* core, double time) {
  if (core->active->transaction || slotOf(core, core->active->root) < 0) return PEACH_E_STATE;
  core->active->time = time;
  const double motion = motionTime(core, time);
  settleLayout(core);
#ifndef PEACH_NO_CSS_CASCADE
  const auto owner = core->active->cssPressOwner;
  bool releaseHighlight = false;
  std::erase_if(core->active->cssPressPending, [&](const auto& press) {
    if (time < press.releaseAt) return false;
    releaseHighlight |= press.pointer == owner;
    return true;
  });
  if (releaseHighlight) peach_mount_input_highlight(core, core->active->surface, owner, false);
  if (cssStyleFrame(core, motion)) {
    applyLayout(core);
    relayout(core);
  }
#endif
  auto status = valuesFrame(core, motion);
  if (status == PEACH_OK) status = core->active->input->frame(time);
  if (status == PEACH_OK && time >= core->active->cssWheelDeadline) cssSettleWheels(core, time);
  if (status == PEACH_OK) status = valuesFrame(core, motion, true);
  if (status != PEACH_OK) return status;
  textSelectionFrame(core, time);
  refreshCssTextPaint(core);
  if (core->active->cssPositionProjectionDirty) refreshCssPositionProjection(core);
  refreshCssTransformOverflow(core);
  imagesFrame(core);
  listsFrame(core);
  intersectionsUpdate(core);
  return PEACH_OK;
}

extern "C" peach_status peach_core_frame(peach_core* core, peach_surface surface, double time) {
  const SurfaceScope scope(core, surface);
  if (!scope || !std::isfinite(time)) return PEACH_E_INVALID;
  if (!painterReady(core)) return PEACH_E_STATE;
  const auto status = advance(core, time);
  return status == PEACH_OK ? painterFrame(core, time) : status;
}

double* peach_scene::layoutMatrix(int slot, bool create) {
  return owner->table->layoutMatrix(slot, create);
}

uint32_t peach_scene::textSize(int slot) {
  return owner && live(owner, slot) ? uint32_t(owner->cold[slot].text.size()) : 0;
}

std::string_view peach_scene::text(int slot) {
  return owner && live(owner, slot) ? std::string_view(owner->cold[slot].text) : std::string_view{};
}

std::string_view peach_core_scene::collectedSceneText(int slot) {
  const auto* record = textRecord(owner, slot);
  return record ? std::string_view(record->utf8, record->len) : std::string_view{};
}

namespace {
struct ListLayoutEntry {
  peach_core_style::LayoutKey key;
  uint32_t unit;
  double value;
};

void placeListStyle(peach_core* core, int slot, std::initializer_list<ListLayoutEntry> entries) {
  namespace style = peach_core_style;
  auto& node = core->cold[slot];
  const auto& previous = node.layout();
  const auto matches = [&](const ListLayoutEntry& entry) {
    return previous.unit[entry.key] == entry.unit + 1 &&
        previous.value[entry.key] == static_cast<float>(entry.value);
  };
  if (std::all_of(entries.begin(), entries.end(), matches)) return;
  auto layout = previous;
  for (const auto& [key, unit, value] : entries) style::set(layout, key, unit, value);
  const bool positionChanged = layout.unit[style::k_position] != previous.unit[style::k_position] ||
      layout.value[style::k_position] != previous.value[style::k_position];
  node.layoutStyle = core->layoutStyles.replace(node.layoutStyle, layout);
  if (!node.layoutDirty) core->active->layoutDirty.push_back(slot);
  node.layoutDirty = true;
  if (positionChanged) paintStylePosition(core, slot);
}

struct CoreListHost final : peach::list::Host {
  peach_core* core;
  explicit CoreListHost(peach_core* core) : core(core) {}
  peach_core_scene::Table& table() override { return *core->table; }
  bool isScroll(int slot) override { return core->table->slot(slot).kind == PEACH_NODE_SCROLL; }
  bool horizontal(int scroll) override { return core->active->input->props(scroll).horizontal; }
  std::pair<double, double> insets(int scroll, bool horizontal) override {
    const auto& p = core->active->input->props(scroll);
    return horizontal ? std::pair{p.adjusted_inset_left, p.adjusted_inset_right}
                      : std::pair{p.adjusted_inset_top, p.adjusted_inset_bottom};
  }
  double scrollOffset(int scroll, bool horizontal) override {
    return core->table->doubles(scroll)[horizontal ? kScrollX : kScrollY];
  }
  peach::scroll::Range scrollRange(int scroll, bool horizontal, double extentDelta = 0) override {
    const auto& insets = core->active->scrollKeyboardInsets;
    const auto inset = insets.find(scroll);
    return core->active->input->scroll_range(scroll, horizontal,
      extentDelta + (!horizontal && inset != insets.end() ? inset->second : 0));
  }
  double nowMs() override { return core->active->time; }
  double scrollPixelScale(int) override {
    const auto& device = core->active->device;
    return core->active->hostScroll && device.personality == PEACH_PERSONALITY_IOS ? device.scale : 0;
  }
  uint32_t frameBudget() override {
    if (!core->active->hostScroll) return 32;
#if defined(__APPLE__)
    if (layersListPreparationPending(core)) return 0;
#endif
    // an Android fling can advance more than a row between display frames.
    return core->active->device.personality == PEACH_PERSONALITY_ANDROID ? 2 : 1;
  }
  uint32_t maxFrameBudget() override {
    return core->active->hostScroll && core->active->device.personality == PEACH_PERSONALITY_ANDROID
        ? 8 : frameBudget();
  }
  bool expandOverscan() const override {
    // on Android the extra rows keep their subtrees and nearby native views after the fling.
    return !core->active->hostScroll || core->active->device.personality != PEACH_PERSONALITY_ANDROID;
  }
  double travelLeadSeconds() const override {
    return core->active->hostScroll && core->active->device.personality == PEACH_PERSONALITY_ANDROID
        ? 0.035 : 1.0 / 60.0;
  }
  void placeRowHidden(int row) override {
    namespace style = peach_core_style;
    placeListStyle(core, row, {{style::k_display, style::kUnitNumber, PEACH_ENUM_display_none}});
  }
  void placeRow(int row, bool horizontal, double start) override {
    namespace style = peach_core_style;
    placeListStyle(core, row, {
      {style::k_display, style::kUnitNumber, PEACH_ENUM_display_flex},
      {style::k_position, style::kUnitNumber, PEACH_ENUM_position_absolute},
      {horizontal ? style::k_left : style::k_top, style::kUnitPoint, start},
      {horizontal ? style::k_top : style::k_left, style::kUnitPoint, 0},
      {horizontal ? style::k_bottom : style::k_right, style::kUnitPoint, 0},
    });
  }
  void placeExtent(int list, bool horizontal, double total) override {
    namespace style = peach_core_style;
    placeListStyle(core, list, {{horizontal ? style::k_width : style::k_height, style::kUnitPoint, total}});
  }
  void shiftScroll(int scroll, bool horizontal, double delta, double velocity) override {
    if (delta != 0) return peach_core_impl::shiftScroll(core, scroll, horizontal, delta, velocity);
    const auto* d = core->table->doubles(scroll);
    reportScrollMove(core, scroll, d[kScrollX], d[kScrollY], 0, 0, nowMs(), PEACH_SCROLL_LAYOUT, nullptr);
  }
  bool overflowAnchor(int scroll) override { return cssStyleScrollPresentation(core, scroll).overflowAnchor; }
  double followingEnd(int scroll, bool horizontal) override {
    core->active->layoutScrollAnchors.erase(scroll);
    return scrollRange(scroll, horizontal).max;
  }
  void emitRange(int list, const peach_list_range_event& range, double timeMs) override {
    peach_event value{PEACH_EVENT_LIST_RANGE, core->active->surface, core->table->handle(list), timeMs};
    std::memcpy(&value.data, &range, sizeof range);
    event(core, value);
  }
  void emitProjection(int row, uint32_t change, uint32_t run, bool settled) override {
    peach_event value{PEACH_EVENT_LIST_PROJECTION, core->active->surface, core->table->handle(row), nowMs()};
    value.data.list_projection = {change, run, settled};
    event(core, value);
  }
  void rowBindChanged(int row, bool bound, bool pinChanged) override {
    if (!bound && core->cold[row].listRow) {
      auto inSubtree = [&](int slot) {
        for (int at = slot; at >= 0 && live(core, at); at = ints(core, at)[kParent])
          if (at == row) return true;
        return false;
      };
      if (core->active->focus.slot >= 0 && inSubtree(core->active->focus.slot))
        focusClear(core);
      const auto& sel = core->active->selection;
      if ((sel.anchor.node && inSubtree(slotOf(core, sel.anchor.node))) ||
          (sel.focus.node && inSubtree(slotOf(core, sel.focus.node))))
        textSelectionSet(core, core->active->surface, {}, {});
      std::vector<int> stack{row};
      while (!stack.empty()) {
        const int slot = stack.back();
        stack.pop_back();
        if (core->table->slot(slot).kind == PEACH_NODE_IMAGE) {
          peach::resources::recycle(*core->resources, slot);
#if defined(__APPLE__)
          core->active->recycledImages.insert(slot);
#endif
        }
        for (int child = ints(core, slot)[kFirstChild]; child >= 0; child = ints(core, child)[kNextSibling])
          stack.push_back(child);
      }
      cssStyleResetSubtree(core, row);
    }
    // android draws a list on one surface, where a row moved to a whole pixel leaves a seam.
    if (bound && core->active->device.personality == PEACH_PERSONALITY_ANDROID)
      peach_layout::placeListRowExactly(row);
    if (std::exchange(core->cold[row].listRow, bound) != bound)
      cssProjectionSubtreeChanged(core, row);
    if (pinChanged) {
      core->active->intersectionsDirty = true;
      layersChanged(core, row);
    }
  }
  bool scrolling(int scroll) override { return core->active->input->scrolling(scroll); }
  bool reducedMotion() override { return core->css.reducedMotion; }
  double progress(int, uint64_t value) override {
    peach_value_data result{};
    if (peach_value_get(core, value, &result) != PEACH_OK || result.kind != PEACH_VALUE_NUMBER) return 0;
    return std::isfinite(result.number[0]) ? result.number[0] : 0;
  }
  void presentationChanged(int row) override {
    core->active->intersectionsDirty = true;
    layersChanged(core, row);
  }
  void requestLayout(int) override { scheduleCommitLayout(core); }
};
}  // namespace

Lists* peach_core_impl::listsCreate() { return peach::list::create(); }
void peach_core_impl::listsDestroy(Lists* lists) { peach::list::destroy(lists); }
void peach_core_impl::listApply(peach_core* core, int slot, const peach::ListRecord& record) {
  CoreListHost host(core);
  peach::list::apply(*core->active->lists, host, slot, record);
}
void peach_core_impl::listBind(peach_core* core, int slot, uint32_t index) {
  CoreListHost host(core);
  peach::list::bind(*core->active->lists, host, slot, index);
}
void peach_core_impl::listTransition(peach_core* core, int slot, uint32_t flags, const uint8_t* bytes, size_t length) {
  CoreListHost host(core);
  peach::list::transition(*core->active->lists, host, slot, flags, bytes, length);
}
void peach_core_impl::listRetire(peach_core* core, int slot) {
  if (!core->active->lists) return;
  CoreListHost host(core);
  peach::list::retire(*core->active->lists, host, slot);
}
bool peach_core_impl::listsPlace(peach_core* core) {
  CoreListHost host(core);
  return peach::list::place(*core->active->lists, host);
}
bool peach_core_impl::listsMeasured(peach_core* core) {
  CoreListHost host(core);
  return peach::list::measured(*core->active->lists, host);
}
bool peach_core_impl::listsScrolled(peach_core* core, int scroll, double vx, double vy,
                                  bool nativeViewport, peach_scroll_source source) {
  CoreListHost host(core);
  return peach::list::scrolled(*core->active->lists, host, scroll, vx, vy, nativeViewport, source);
}
void peach_core_impl::listsPresent(peach_core* core) {
  CoreListHost host(core);
  peach::list::present(*core->active->lists, host);
}
void peach_core_impl::listsScrollPhase(peach_core* core, int scroll, peach_scroll_phase phase,
                                       double vx, double vy) {
  CoreListHost host(core);
  peach::list::scrollPhase(*core->active->lists, host, scroll, phase, vx, vy);
}
peach::list::Presentation peach_core_impl::listPresentation(peach_core* core, int slot) {
  return peach::list::presentation(*core->active->lists, slot, core->active->time);
}
bool peach_core_impl::listsPending(peach_core* core) { return peach::list::pending(*core->active->lists); }
double peach_core_impl::listNextTrim(peach_core* core) {
  return kTypedHost ? peach::list::nextTrim(*core->active->lists) : NAN;
}
bool peach_core_impl::listPinned(peach_core* core, int slot) { return peach::list::pinned(*core->active->lists, slot); }
void peach_core_impl::listsFrame(peach_core* core) {
  CoreListHost host(core);
  peach::list::frame(*core->active->lists, host, core->active->time);
}

extern "C" int peach_list_scroll_needs_refill(peach_core* core, peach_node node) {
  const peach_core_impl::SurfaceScope scope(core, node);
  if (!core || !scope || core->active->transaction || !core->active->lists) return 0;
  const int scroll = slotOf(core, node);
  if (scroll < 0) return 0;
  CoreListHost host(core);
  return peach::list::scrollNeedsRefill(*core->active->lists, host, scroll) ? 1 : 0;
}
extern "C" int peach_list_scroll_following(peach_core* core, peach_node node) {
  const SurfaceScope scope(core, node);
  if (!scope || !core->active->lists) return false;
  const auto slot = surfaceSlot(core, node);
  CoreListHost host(core);
  return slot >= 0 && peach::list::followingEnd(*core->active->lists, host, slot);
}

extern "C" void peach_list_scroll_seek(peach_core* core, peach_node node, double velocity) {
  const peach_core_impl::SurfaceScope scope(core, node);
  if (!core || !scope || core->active->transaction || !core->active->lists) return;
  const int scroll = slotOf(core, node);
  if (scroll < 0 || !std::isfinite(velocity)) return;
  CoreListHost host(core);
  peach::list::seek(*core->active->lists, host, scroll, velocity);
}

extern "C" int peach_list_scroll_seek_frame(peach_core* core, peach_node node, double end,
                                            double* position) {
  const peach_core_impl::SurfaceScope scope(core, node);
  if (!core || !scope || !position || core->active->transaction || !core->active->lists) return 0;
  const int scroll = slotOf(core, node);
  if (scroll < 0 || !peach::hasActiveFrameClock() || !std::isfinite(end) ||
      !std::isfinite(*position)) return 0;
  CoreListHost host(core);
  return static_cast<int>(
      peach::list::seekFrame(*core->active->lists, host, scroll, peach::currentFrameTimeMs(),
          peach::animation::frameIntervalMs(), end, *position));
}

extern "C" void peach_list_scroll_seek_stop(peach_core* core, peach_node node) {
  const peach_core_impl::SurfaceScope scope(core, node);
  if (!core || !scope || !core->active->lists) return;
  const int scroll = slotOf(core, node);
  if (scroll >= 0) peach::list::seekStop(*core->active->lists, scroll);
}

extern "C" int peach_list_scroll_joins_end(peach_core* core, peach_node node, double rest,
                                           double travel) {
  const peach_core_impl::SurfaceScope scope(core, node);
  if (!core || !scope || core->active->transaction || !core->active->lists) return 0;
  const int scroll = slotOf(core, node);
  if (scroll < 0) return 0;
  CoreListHost host(core);
  return peach::list::scrollJoinsEnd(*core->active->lists, host, scroll, rest, travel) ? 1 : 0;
}

extern "C" int peach_list_plan_read(peach_core* core, peach_node node, uint32_t sequence, peach_list_plan* out) {
#ifdef PEACH_STANDALONE_WASM_LISTS
  return 0;
#else
  if (!core || !out) return 0;
  const peach_core_impl::SurfaceScope scope(core, node);
  if (!scope || core->active->transaction || !core->active->lists) return 0;
  CoreListHost host(core);
  return peach::list::rowPlan(*core->active->lists, host, slotOf(core, node), sequence, *out);
#endif
}

peach_status peach_core_impl::readListItem(peach_core* core, peach_node node,
                                           peach::list::ItemTarget& target, peach_list_item_record* out) {
  if (!core) return PEACH_E_INVALID;
  const SurfaceScope scope(core, node);
  const int slot = slotOf(core, node);
  if (!scope || slot < 0) return PEACH_E_STALE_HANDLE;
  if (core->active->transaction || !core->active->lists) return PEACH_E_STATE;
  CoreListHost host(core);
  return peach::list::readItem(*core->active->lists, host, slot, target, out);
}

extern "C" peach_status peach_list_item_read(peach_core* core, peach_node node, uint32_t index,
                                             peach_list_item_record* out) {
  peach::list::ItemTarget target{index};
  return out ? peach_core_impl::readListItem(core, node, target, out) : PEACH_E_INVALID;
}

extern "C" peach_status peach_list_row_read(peach_core* core, peach_node row, peach_list_row_record* out) {
  const SurfaceScope scope(core, row);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, row);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!core->active->lists) return PEACH_E_STATE;
  CoreListHost host(core);
  return peach::list::readRow(*core->active->lists, host, slot, out);
}

extern "C" peach_status peach_list_row_presentation(peach_core* core, peach_node row,
                                                    peach_list_presentation* out) {
  if (!core || !out) return PEACH_E_INVALID;
  const SurfaceScope scope(core, row);
  const int slot = slotOf(core, row);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->active->transaction || !core->active->lists) return PEACH_E_STATE;
  const auto motion = listPresentation(core, slot);
  *out = {motion.offset, motion.opacity, motion.clip, motion.horizontal, motion.clipping, motion.fade};
  return PEACH_OK;
}

namespace {
struct CoreResourceHost final : peach::resources::Host {
  peach_core* core;
  ReadImagePixels readPixels;
  explicit CoreResourceHost(peach_core* core) : core(core) {}
  peach_core_scene::Table& table() override { return *core->table; }
  bool slotLive(int slot) override { return live(core, slot); }
  bool slotOnActiveSurface(int slot) override { return surfaceOwns(core, slot); }
  peach_surface slotSurface(int slot) override { return core->table->slot(slot).surface; }
  peach_surface activeSurface() override { return core->active->surface; }
  peach_device deviceFor(peach_surface surface) override {
    const auto found = core->surfaces.find(surface);
    return found != core->surfaces.end() ? found->second->device : core->active->device;
  }
  double timeFor(peach_surface surface) override {
    const auto found = core->surfaces.find(surface);
    return found != core->surfaces.end() ? found->second->time : core->active->time;
  }
  bool hasObjectFit(int slot, uint32_t& fitOut) override {
    const auto& style = visualStyleRecord(core->visualStyles, core, slot);
    if (!style.hasObjectFit) return false;
    fitOut = style.objectFit;
    return true;
  }
  bool hasLoader() override { return core->services.load_resource != nullptr; }
  void loadResource(peach_resource id, std::string_view url) override {
    if (core->services.load_resource)
      core->services.load_resource(core->services.user, id, url.data(), url.size());
  }
  peach_status onDecoded(peach::resources::Resource& resource, const uint8_t* rgba,
                         size_t len) override {
    return painterDecoded(core, resource, rgba, len, std::move(readPixels));
  }
  peach_status onEncoded(peach::resources::Resource& resource, const uint8_t* bytes,
                         size_t len) override {
    return painterEncoded(core, resource, bytes, len);
  }
  void onDropped(peach_resource id) override { painterDropped(core, id); }
  void onSettled(peach_resource id) override { painterResourceSettled(core, id); }
  void onNodeSettled(int slot, peach_surface surface, const peach::resources::Resource&, bool,
                     bool) override {
    const SurfaceScope scope(core, surface);
    painterImage(core, slot);
    paintChanged(core, slot);
    layersChanged(core, slot);
    markLayoutPaint(core, slot);
  }
  void onNodeFadeChanged(int slot) override {
    painterImage(core, slot);
    paintChanged(core, slot);
  }
  void emitEvent(peach_surface surface, const peach_event& value) override {
    const SurfaceScope scope(core, surface);
    event(core, value);
  }
  void relayout(peach_surface surface) override {
    const SurfaceScope scope(core, surface);
    if (!core->active->transaction) scheduleIntrinsicLayout(core);
  }
  peach_status failNoMemory(const char* message) override {
    return fail(core, PEACH_E_NO_MEMORY, message);
  }
};

struct CoreRecognizerHost final : peach::recognizers::Host {
  peach_core* core;
  explicit CoreRecognizerHost(peach_core* core) : core(core) {}
  peach_core_scene::Table& table() override { return *core->table; }
  peach::input::PointerArena& input() override { return *core->active->input; }
  peach_surface surface() override { return core->active->surface; }
  bool valuesAcceptGesture(peach_value id) override {
    return peach_core_impl::valuesAcceptGesture(core, id);
  }
  void valuesGestureSet(peach_value id, double scalar) override {
    peach_core_impl::valuesGestureSet(core, id, scalar);
  }
  void emitEvent(const peach_event& value) override { event(core, value); }
};

peach_surface recognizerSurface(peach_core* core, peach_recognizer handle) {
  if (!core) return 0;
  if (peach::recognizers::findIndex(core->active->recognizers, handle) >= 0)
    return core->active->surface;
  for (const auto& [id, surface] : core->surfaces)
    if (peach::recognizers::findIndex(surface->recognizers, handle) >= 0) return id;
  return 0;
}
}  // namespace

Resources* peach_core_impl::resourcesCreate() { return peach::resources::create(); }
void peach_core_impl::resourcesDestroy(Resources* resources) { peach::resources::destroy(resources); }
Resource* peach_core_impl::resourceOf(peach_core* core, peach_resource id) {
  return peach::resources::find(*core->resources, id);
}
bool peach_core_impl::loadResource(peach_core* core, Resource& resource) {
  CoreResourceHost host(core);
  return peach::resources::startLoad(host, resource);
}
void peach_core_impl::showImage(peach_core* core, int slot, peach_resource image) {
  CoreResourceHost host(core);
  peach::resources::show(*core->resources, host, slot, image);
}
void peach_core_impl::imageRetire(peach_core* core, int slot) {
  CoreResourceHost host(core);
  peach::resources::retireNode(*core->resources, host, slot);
}
peach_resource peach_core_impl::imageShown(peach_core* core, int slot) {
  return peach::resources::shown(*core->resources, slot);
}
bool peach_core_impl::imageStyleValid(const peach_closure_style_entry& entry) {
  return peach::resources::styleValid(entry);
}
bool peach_core_impl::imageStyle(peach_core* core, int slot, const peach_closure_style_entry& entry) {
  return peach::resources::applyStyle(*core->resources, slot, entry);
}
bool peach_core_impl::imageDraw(peach_core* core, int slot, ImageDraw& out) {
  CoreResourceHost host(core);
  return peach::resources::draw(*core->resources, host, slot, out);
}
bool peach_core_impl::imagePixelated(peach_core* core, peach_node node) {
  const SurfaceScope scope(core, node);
  if (!scope) return false;
  return peach::resources::pixelated(*core->resources, slotOf(core, node));
}
void peach_core_impl::watchImageAppearance(peach_core* core, peach_node node, bool resize,
                                          peach::resources::ImageAppearance appearance) {
  const int slot = core->table->resolve(node);
  if (slot < 0) return;
  CoreResourceHost host(core);
  peach::resources::watchAppearance(*core->resources, host, slot, resize, std::move(appearance));
}

void peach_core_impl::imagesFrame(peach_core* core) {
  CoreResourceHost host(core);
  peach::resources::applyAppearance(*core->resources, host, core, core->active->surface);
  peach::resources::frame(*core->resources, host);
}
bool peach_core_impl::imagesAnimating(peach_core* core) {
  CoreResourceHost host(core);
  return peach::resources::animating(*core->resources, host);
}

peach_status peach_core_impl::resourceDecoded(peach_core* core, peach_resource id,
    uint32_t width, uint32_t height, ReadImagePixels read) {
  if (!core) return PEACH_E_STALE_HANDLE;
  CoreResourceHost host(core);
  host.readPixels = std::move(read);
  return peach::resources::decoded(*core->resources, host, id, width, height, nullptr, 0);
}
extern "C" peach_status peach_core_resource_decoded(peach_core* core, peach_resource id,
    uint32_t width, uint32_t height, const uint8_t* rgba, size_t len) {
  if (!core) return PEACH_E_STALE_HANDLE;
  CoreResourceHost host(core);
  return peach::resources::decoded(*core->resources, host, id, width, height, rgba, len);
}
extern "C" peach_status peach_resource_create(peach_core* core, const char* url, size_t len,
    peach_resource* out) {
  if (!core) return PEACH_E_INVALID;
  CoreResourceHost host(core);
  return peach::resources::createResource(*core->resources, host, url, len, out);
}
extern "C" void peach_resource_release(peach_core* core, peach_resource id) {
  if (!core) return;
  CoreResourceHost host(core);
  peach::resources::releaseResource(*core->resources, host, id);
}
extern "C" peach_status peach_txn_set_image(peach_txn* txn, peach_node node,
    peach_resource resource) {
  if (!txn) return PEACH_E_INVALID;
  const int slot = slotOf(txn->core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (txn->core->table->slot(slot).kind != PEACH_NODE_IMAGE ||
      (resource && !peach::resources::find(*txn->core->resources, resource)))
    return PEACH_E_INVALID;
  return txn->txn.payload(kPayloadImage, node, resource, nullptr, 0);
}
extern "C" peach_status peach_core_resource_ready(peach_core* core, peach_resource id,
    const uint8_t* bytes, size_t len) {
  if (!core) return PEACH_E_STALE_HANDLE;
  CoreResourceHost host(core);
  return peach::resources::ready(*core->resources, host, id, bytes, len);
}
extern "C" peach_status peach_core_resource_size(peach_core* core, peach_resource id,
    uint32_t width, uint32_t height, double scale) {
  if (!core) return PEACH_E_STALE_HANDLE;
  CoreResourceHost host(core);
  return peach::resources::sized(*core->resources, host, id, width, height, scale);
}
extern "C" peach_status peach_resource_read(peach_core* core, peach_resource id,
    peach_resource_info* out) {
  if (!core || !out) return PEACH_E_INVALID;
  return peach::resources::readResource(*core->resources, id, out);
}
extern "C" void peach_core_resource_canceller(peach_core* core, peach_resource_cancel_fn cancel,
    void* user) {
  if (core) peach::resources::setCanceller(*core->resources, cancel, user);
}
extern "C" peach_status peach_image_read(peach_core* core, peach_node handle,
    peach_image_draw* out) {
  const SurfaceScope scope(core, handle);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  settleLayout(core);
  ImageDraw draw;
  if (!imageDraw(core, slot, draw)) return PEACH_E_STATE;
  const auto& url = resourceOf(core, draw.image)->url;
  *out = {draw.image, url.data(), url.size(), draw.imageWidth, draw.imageHeight, draw.place,
          draw.repeat, {draw.tint[0], draw.tint[1], draw.tint[2], draw.tint[3]}, draw.imageScale};
  return PEACH_OK;
}

void peach_core_impl::recognizerApply(peach_core* core, int slot, uint32_t value) {
  CoreRecognizerHost host(core);
  peach::recognizers::apply(core->recognizers, core->active->recognizers,
                            core->active->transaction->recognizers, host, slot, value);
}
void peach_core_impl::recognizersRetire(peach_core* core, int slot) {
  peach::recognizers::retireNode(core->recognizers, core->active->recognizers, slot);
}
void peach_core_impl::recognizersReset(peach_core* core) {
  peach::recognizers::reset(core->recognizers, core->active->recognizers, core->active->responder);
}
void peach_core_impl::recognizersCommitted(peach_core* core, peach_txn* txn) {
  CoreRecognizerHost host(core);
  peach::recognizers::committed(core->recognizers, core->active->recognizers, txn->recognizers,
                                host);
}
void peach_core_impl::recognizersAbandoned(peach_txn* txn) {
  peach::recognizers::abandoned(txn->core->recognizers, txn->core->active->recognizers,
                                txn->recognizers);
}
void peach_core_impl::recognizerEvent(void* user, int slot,
    const peach::input::gesture::Event& gesture) {
  auto* core = static_cast<peach_core*>(user);
  CoreRecognizerHost host(core);
  peach::recognizers::onEvent(core->recognizers, core->active->recognizers, host, slot, gesture);
}
void peach_core_impl::recognizerPointers(void* user, int tag, peach_pointer_phase phase,
    const peach_pointer_point* points, size_t count, double time, bool content_touch) {
  auto* core = static_cast<peach_core*>(user);
  CoreRecognizerHost host(core);
  peach::recognizers::onPointers(core->recognizers, core->active->recognizers, host, tag, phase,
                                 points, count, time, content_touch);
}

extern "C" peach_status peach_value_bind_gesture(peach_core* core, peach_recognizer handle,
    const peach_gesture_values* values, uint32_t updates) {
  const SurfaceScope scope(core, recognizerSurface(core, handle));
  if (!core || !scope) return PEACH_E_STALE_HANDLE;
  CoreRecognizerHost host(core);
  return peach::recognizers::bindGestureValues(core->active->recognizers, host,
                                               core->active->transaction != nullptr, handle,
                                               values, updates);
}
extern "C" peach_status peach_core_observe_gesture_pointers(peach_core* core,
    peach_recognizer handle, uint32_t observe) {
  const SurfaceScope scope(core, recognizerSurface(core, handle));
  if (!core || !scope) return observe > 2 ? PEACH_E_INVALID : (observe ? PEACH_E_STALE_HANDLE : PEACH_OK);
  return peach::recognizers::observePointers(core->active->recognizers, handle, observe);
}
extern "C" peach_status peach_core_set_gesture_host(peach_core* core,
    const peach_gesture_host* host) {
  if (!core || core->active->transaction) return PEACH_E_STATE;
  core->recognizers.gestureHost = host ? *host : peach_gesture_host{};
  return PEACH_OK;
}
extern "C" size_t peach_core_recognizers(peach_core* core, peach_recognizer_info* out,
    size_t capacity) {
  if (!core) return 0;
  return peach::recognizers::readInfo(core->active->recognizers, *core->table, out, capacity);
}
extern "C" uint64_t peach_core_recognizer_revision(const peach_core* core) {
  return core ? core->recognizers.revision : 0;
}
extern "C" int peach_core_recognizers_simultaneous(peach_core* core, peach_recognizer a,
    peach_recognizer b) {
  const SurfaceScope scope(core, recognizerSurface(core, a));
  if (!core || !scope) return 0;
  return peach::recognizers::simultaneous(core->active->recognizers, *core->active->input, a, b);
}
extern "C" peach_status peach_core_cancel_recognizer_touches(peach_core* core,
    peach_recognizer recognizer) {
  const SurfaceScope scope(core, recognizerSurface(core, recognizer));
  if (!core || !scope) return PEACH_E_STALE_HANDLE;
  return peach::recognizers::cancelTouches(core->active->recognizers, *core->active->input,
                                           core->active->transaction != nullptr, recognizer);
}
extern "C" peach_status peach_core_negotiate_responder(peach_core* core, peach_node target,
    uint32_t phase, peach_responder_invoke invoke, void* user, peach_node* out) {
  if (!core) return PEACH_E_INVALID;
  if (surfaceSlot(core, target) < 0) return PEACH_E_STALE_HANDLE;
  return peach::recognizers::negotiateResponder(core->active->responder,
                                                core->active->transaction != nullptr, target,
      phase, [core](peach_node node) {
        const int slot = surfaceSlot(core, node);
        if (slot < 0) return PEACH_NODE_NONE;
        const int parent = ints(core, slot)[kParent];
        return live(core, parent) ? core->table->handle(parent) : PEACH_NODE_NONE;
      }, invoke, user, out);
}
extern "C" peach_node peach_core_current_responder(peach_core* core) {
  return core ? core->active->responder.current() : 0;
}
extern "C" void peach_core_clear_responder(peach_core* core) {
  if (core) core->active->responder.clear();
}
extern "C" peach_status peach_txn_add_recognizer(peach_txn* txn, peach_node node,
    const peach_recognizer_desc* desc, peach_recognizer* out) {
  const SurfaceScope scope(txn ? txn->core : nullptr, txn ? txn->surface : peach_surface{0});
  if (!txn || !out) return PEACH_E_INVALID;
  return peach::recognizers::stageAdd(txn->core->recognizers, txn->core->active->recognizers,
                                      txn->recognizers, txn->txn, kPayloadRecognizer,
                                      slotOf(txn->core, node), node, desc, out);
}
extern "C" peach_status peach_txn_set_recognizer(peach_txn* txn, peach_recognizer recognizer,
    const peach_recognizer_desc* desc) {
  const SurfaceScope scope(txn ? txn->core : nullptr, txn ? txn->surface : peach_surface{0});
  if (!txn) return PEACH_E_INVALID;
  return peach::recognizers::stageSet(txn->core->active->recognizers, txn->recognizers,
                                      *txn->core->table, txn->txn, kPayloadRecognizer,
                                      recognizer, desc);
}
extern "C" peach_status peach_txn_remove_recognizer(peach_txn* txn, peach_recognizer recognizer) {
  const SurfaceScope scope(txn ? txn->core : nullptr, txn ? txn->surface : peach_surface{0});
  if (!txn) return PEACH_E_INVALID;
  return peach::recognizers::stageRemove(txn->core->active->recognizers, txn->recognizers,
                                         *txn->core->table, txn->txn, kPayloadRecognizer,
                                         recognizer);
}
extern "C" peach_status peach_core_set_recognizer_state(peach_core* core,
    peach_recognizer recognizer, peach_gesture_state state, int32_t pointers) {
  const SurfaceScope scope(core, recognizerSurface(core, recognizer));
  if (!core || !scope) return PEACH_E_STALE_HANDLE;
  return peach::recognizers::setState(core->recognizers, core->active->recognizers, *core->active->input,
                                      core->active->transaction != nullptr, recognizer, state,
                                      pointers);
}

#ifndef PEACH_NO_CSS_CASCADE
namespace {
class ClosureCssHost final : public ClosureDomHost<CssHost> {
 public:
  explicit ClosureCssHost(peach_core* core) : ClosureDomHost(core, core->css, core->active->cssStyle) {}

  uint64_t topologyRevision() const override { return core_->topologyRevision; }
  uint32_t generation(int slot) const override { return core_->table->slot(slot).generation; }
  bool hiddenByParent(int slot) const override { return core_->cold[slot].hiddenByParent; }
  bool hasTextField(int slot) const override { return core_->domText.contains(slot); }
  bool hasSelection(int slot) const override { return !textSelectedRanges(core_, slot).empty(); }
  uint32_t domOwnListen(int slot) const override { return peach_core_impl::domOwnListen(core_->domListen, slot); }
  bool hearsMotion(int slot) const override { return domHearsMotion(core_, slot); }
  void controlStyleChanged(int slot) override {
    event(core_, peach_event{PEACH_EVENT_CONTROL_STYLE, core_->active->surface, handle(slot), hostNow()});
  }
  void motionEvent(int slot, peach_css_motion_kind kind, std::string_view name, double elapsed) override {
    peach_event motion{PEACH_EVENT_CSS_MOTION, core_->active->surface, handle(slot), hostNow()};
    motion.data.css_motion = cssMotionEvent(kind, name, elapsed);
    event(core_, motion);
  }
  void animationFinished(int slot, uint32_t id, double time) override {
    peach_event finished{PEACH_EVENT_CSS_ANIMATION_FINISHED, core_->active->surface, handle(slot), time};
    finished.data.animation_id = id;
    event(core_, finished);
  }

  void domElementState(int slot, const DomElementState& state) override {
    focusApply(core_, slot, state.focus.flags, state.focus.tab_index);
    interactionApply(core_, slot, state.interactionFlags,
        reinterpret_cast<const uint8_t*>(state.interactionId.data()), state.interactionId.size());
    domListenReact(core_->domListen, slot, state.listen.capture, state.listen.bubble);
    peach::recognizers::domGestures(core_->recognizers, core_->active->recognizers,
                                    *core_->active->input, slot, state.tap, state.hold);
    core_->active->input->set_owns_tap(slot, state.ownsTap);
    accessibilityApply(core_, slot, state.accessibility.data(), state.accessibility.size());
  }

  bool commitGenerated(std::span<CssGeneratedEdit> edits) override {
    using namespace peach_core_scene;
    using peach::css::GeneratedPseudo;
    constexpr RecordFlags flags[]{kGeneratedBefore, kGeneratedAfter, kGeneratedMarker, kGeneratedPlaceholder,
                                  RecordFlags{}, kGeneratedFirstLetter};
    Txn txn(*core_->table, core_->active->surface);
    for (auto& edit : edits) {
      if (edit.remove >= 0) {
        txn.release(handle(edit.remove));
        continue;
      }
      peach_node box = PEACH_NODE_NONE, text = PEACH_NODE_NONE;
      txn.createGenerated(PEACH_NODE_BOX, flags[size_t(edit.pseudo) - size_t(GeneratedPseudo::Before)], &box);
      txn.createGenerated(PEACH_NODE_TEXT, kGeneratedContent, &text);
      txn.insert(handle(edit.parent >= 0 ? edit.parent : edit.origin), box,
                 edit.before >= 0 ? handle(edit.before) : PEACH_NODE_NONE);
      txn.insert(box, text, PEACH_NODE_NONE);
      edit.box = slotOf(core_, box);
      edit.text = slotOf(core_, text);
    }
    if (txn.commit(container(), nullptr, nullptr) == PEACH_OK) return true;
    txn.abandon();
    return false;
  }
  bool setGeneratedText(int slot, std::string_view content) override {
    auto& child = core_->cold[slot];
    if (child.text == content) return false;
    child.text = content;
    if (content.empty()) core_->active->textNodes.erase(slot);
    else core_->active->textNodes.insert(slot);
    layoutChanged(slot);
    child.inlineDirty = true;
    markTextDirty(core_, slot);
    return true;
  }
  void setSingleLinePlaceholder(int slot) override { peach_layout::setSingleLinePlaceholder(slot); }
  void setFieldsetPart(int slot, bool legend) override { peach_layout::setFieldsetPart(slot, legend); }
  bool setCentersContent(int slot, bool centers) override { return peach_layout::setCentersContent(slot, centers); }
  bool setUnseenContent(int slot, bool unseen) override { return peach_layout::setUnseenContent(slot, unseen); }
  bool setOutsideMarker(int slot, bool outside) override { return peach_layout::setOutsideMarker(slot, outside); }
  void setControlIntrinsicSize(int slot, float width, float height) override {
    peach_layout::setIntrinsicSize(slot, width, height);
    markLayoutPaint(core_, slot);
  }
  bool setInlineStaticPosition(int slot, bool enabled) override {
    return peach_layout::setInlineStaticPosition(slot, enabled);
  }
  bool setStyleContainingBlock(int slot, bool enabled) override {
    return setCssStyleContainingBlock(core_, slot, enabled);
  }
  bool containedContentSize(int slot, double size[2]) const override {
    return peach_layout::containedContentSize(slot, size);
  }
  int fixedContainingBlock(int slot) const override { return peach_layout::fixedContainingBlock(slot); }
  bool formsFixedContainingBlock(int slot) const override { return peach_layout::formsFixedContainingBlock(slot); }
  void contentInsets(int slot, double content[4], double border[4]) const override {
    peach_layout::contentInsets(slot, content, border);
  }

  uint8_t scrollAxes(int slot) const override {
    if (const auto* scroll = cssScrollFor(core_, slot)) return scroll->programAxes;
    if (kind(slot) != PEACH_NODE_SCROLL) return 0;
    return core_->active->input->props(slot).horizontal ? 1 : 2;
  }
  double scrollExtent(int slot, bool horizontal) const override { return scrollContentExtent(core_, slot, horizontal); }
  void invalidateSnapAreas() override {
    for (auto& scroll : core_->active->cssScrolls) scroll.snapAreasValid = false;
  }

  void applyEntries(int slot, std::span<const peach_style_entry> entries, bool& layout, bool& transform,
             const std::shared_ptr<const peach::css::ComputedStyle>& initial) override {
    const auto* bytes = reinterpret_cast<const uint8_t*>(entries.data());
    auto* prepared = initial ? &preparedStyles_[initial] : nullptr;
    applyStyleRecords(core_, slot, {bytes, entries.size_bytes()}, layout, transform, false, painterEntries_, prepared);
    const auto& face = textStyleFace(core_->textStyles, core_, slot);
    const std::array<double, 4> key{double(face.fontFamily), face.fontWeight, double(face.fontStyle), core_->cold[slot].fontSize};
    if (std::ranges::all_of(key, [](double value) { return std::isfinite(value); }) &&
        std::ranges::find(preparedFaces_, key) == preparedFaces_.end()) {
      preparedFaces_.push_back(key);
      textPrepareFace(core_, slot);
    }
  }
  void layoutChanged(int slot) override {
    auto& cold = core_->cold[slot];
    if (!cold.layoutDirty) core_->active->layoutDirty.push_back(slot);
    cold.layoutDirty = true;
  }
  void layersChanged(int slot) override { peach_core_impl::layersChanged(core_, slot); }
  static CssInterfaceStyle interfaceStyle(std::optional<bool> dark, bool followsSystem) {
    using Style = CssInterfaceStyle;
    if (!dark) return Style::Inherit;
    if (followsSystem) return *dark ? Style::SystemDark : Style::SystemLight;
    return *dark ? Style::Dark : Style::Light;
  }
  void setPageColorScheme(std::optional<bool> dark, bool followsSystem) override {
    core_->active->pageStyle = interfaceStyle(dark, followsSystem);
  }
  void setNativeColorScheme(int slot, std::optional<bool> dark, bool followsSystem) override {
    using Style = CssInterfaceStyle;
    const auto style = interfaceStyle(dark, followsSystem);
    const auto previous = std::exchange(core_->cold[slot].cssInterfaceStyle, style);
    if (previous == style) return;
    if (previous >= Style::SystemLight && style >= Style::SystemLight) {
      if (core_->active->layerStream &&
          mountInterfaceStyle(core_, slot, layerParent(core_, slot)) != PEACH_MOUNT_INTERFACE_UNSPECIFIED)
        layersChanged(slot);
      return;
    }
    ++core_->active->mountAppearanceGeneration;
    layersAppearanceChanged(core_, slot);
  }
  void hitSlopChanged(int slot, const std::array<double, 4>&) override {
    invalidateHitBounds(core_, slot);
  }
  void textFieldMetricsChanged(int slot) override {
    peach_layout_mark_dirty(slot);
    markLayoutPaint(core_, slot);
  }
  void overflowClipChanged(int slot, const OverflowClipStyle& clip) override {
    peach_scene::setOverflowClipStyle(slot, clip);
    layoutChanged(slot);
    paintChanged(core_, slot);
    layersChanged(slot);
  }
  void positionProjectionChanged() override { core_->active->cssPositionProjectionDirty = true; }
  void setZeroStacking(int slot, bool active, uint8_t reason) override {
    using namespace peach_paint;
    if (!setZeroStackingItem(slot, active, static_cast<ZeroStacking>(reason))) return;
    paintStyleOrderChanged(core_, integers(slot)[kParent]);
    paintStyleOrderChanged(core_, cssPaintParent(slot));
    cssPositionStyleChanged(core_, slot);
    positionProjectionChanged();
  }
#if defined(__APPLE__) && TARGET_OS_IOS
  bool canPresentCssLayerMotion() const override {
    return !peach_paint::cssEffectsViewport(core_).needsBlendBackdrop;
  }
#endif
  bool presentMotion(int slot, peach_motion_property property, const peach_kernel* kernel,
                     const uint32_t* outputs, uint32_t count) override {
    const auto presenter = core_->propertyMotionPresenter;
    // a value motion owns the node's layer animations.
    if (!presenter || (kernel && core_->cold[slot].hasMotions())) return false;
    return presenter(core_->propertyMotionPresenterUser, handle(slot), property, kernel, outputs, count);
  }
  void setVector(int slot, std::span<const double> resolved) override {
    const auto& cur = core_->cold[slot].vector();
    const size_t bytes = resolved.size_bytes();
    if (cur.size() == bytes && (!bytes || std::memcmp(cur.data(), resolved.data(), bytes) == 0))
      return;
    auto& content = core_->cold[slot].ensureRare();
    content.vector.resize(bytes);
    if (bytes) std::memcpy(content.vector.data(), resolved.data(), bytes);
    ++content.vectorRevision;
    paintChanged(core_, slot);
    layersChanged(slot);
  }
  void setBackgroundCanvas(int slot, const std::optional<peach_style_store::BackgroundCanvas>& area) override {
    if (!peach_style_store::backgroundSetCanvas(slot, area)) return;
    paintChanged(core_, slot);
    layersChanged(slot);
  }

  bool setFonts(std::span<const CssFontSource> fonts) override { return painterCssFonts(core_, fonts); }
  std::optional<double> fontMetric(std::string_view family, double size, int weight,
                                   bool italic, CssFontMetric metric) override {
    return painterCssFontMetric(core_, family, size, weight, italic, metric);
  }
  double hostNow() const {
    const auto& services = core_->services;
    return services.now_ms ? services.now_ms(services.user) : core_->active->time;
  }
  double now() const override { return motionTime(core_, hostNow()); }
  void finishRestyle(bool layout, bool transform) override {
    for (const auto& entry : core_->active->selection.ranges) queueCssTextPaint(core_, entry.first, CssTextPaint::Face);
    if (auto* txn = core_->active->transaction) {
      txn->requiresLayout |= layout;
      txn->transformUpdate |= transform;
    } else if (core_->active->cssPositionProjectionDirty && !layout) {
      refreshCssPositionProjection(core_);
    }
  }
  void refresh() override { cssStyleRefresh(core_); }
  std::array<double, 4> keyboardOverlay() const override {
    return core_->active->keyboardOverlaysContent ? core_->keyboard : std::array<double, 4>{};
  }
  std::array<double, 4> titlebarArea() const override { return core_->active->titlebarArea; }

  ~ClosureCssHost() {
    for (const auto& [style, prepared] : preparedStyles_)
      if (prepared.layout) core_->layoutStyles.release(prepared.layout->style);
  }

 private:
  std::vector<peach_style_entry> painterEntries_;
  std::unordered_map<std::shared_ptr<const peach::css::ComputedStyle>, PreparedStyle> preparedStyles_;
  // the faces css has styled, each handed to the text host once
  std::vector<std::array<double, 4>> preparedFaces_;
};

void domOwnListenChanged(peach_core* core, int slot) {
  ClosureCssHost css(core);
  cssDomListenChanged(css, slot);
}

peach_status stageCssElement(peach_txn* txn, peach_node handle, std::span<const uint8_t> bytes) {
  CssClassDefinition definition;
  const auto valid = cssValidateElement(txn->cssElements, bytes, definition);
  if (valid != PEACH_OK) return valid;
  const auto status = txn->txn.payload(kPayloadCssElement, handle, 0, bytes.data(), bytes.size());
  if (status == PEACH_OK && definition.id) txn->cssElements.define(definition);
  return status;
}
}  // namespace
#endif

// refreshes every surface's styles for a change to an environment input all of them read
static void refreshSurfaces(peach_core* core) {
#ifndef PEACH_NO_CSS_CASCADE
  for (const auto& [id, surface] : core->surfaces) {
    if (!surface->cssStyle) continue;
    const SurfaceScope scope(core, id);
    cssStyleRefresh(core);
  }
#endif
}

void peach_core_impl::cssPlatformFonts(peach_core* core, peach_css_platform_font_fn resolve,
                                      uint32_t textSize, peach::css::ScaleFont scaleFont) {
  if (!core || (core->css.platformFont == resolve && core->css.textSize == textSize &&
                core->css.scaleFont == scaleFont)) return;
  core->css.platformFont = resolve;
  core->css.textSize = textSize;
  core->css.scaleFont = scaleFont;
  ++core->css.generation;
  refreshSurfaces(core);
}

extern "C" void peach_css_platform_fonts(peach_core* core, peach_css_platform_font_fn resolve, uint32_t textSize) {
  peach_core_impl::cssPlatformFonts(core, resolve, textSize, nullptr);
}

extern "C" void peach_css_set_dom_capabilities(peach_core* core, uint32_t capabilities) {
  if (core) core->css.domCapabilities = capabilities;
}

extern "C" void peach_css_set_reduced_motion(peach_core* core, uint32_t enabled) {
  if (!core || core->css.reducedMotion == (enabled != 0)) return;
  core->css.reducedMotion = enabled != 0;
  refreshSurfaces(core);
}

extern "C" void peach_css_keyboard_overlays_content(peach_core* core, peach_surface surface, uint32_t overlays) {
  const SurfaceScope scope(core, surface);
  if (!scope || core->active->keyboardOverlaysContent == (overlays != 0)) return;
  core->active->keyboardOverlaysContent = overlays != 0;
#ifndef PEACH_NO_CSS_CASCADE
  if (core->active->cssStyle) cssStyleRefresh(core);
#endif
}

extern "C" void peach_css_titlebar_area(peach_core* core, peach_surface surface, const peach_rect* area) {
  const SurfaceScope scope(core, surface);
  if (!scope || !area) return;
  const std::array<double, 4> next = area->width > 0 && area->height > 0
      ? std::array{area->x, area->y, area->width, area->height} : std::array<double, 4>{};
  if (core->active->titlebarArea == next) return;
  core->active->titlebarArea = next;
#ifndef PEACH_NO_CSS_CASCADE
  if (core->active->cssStyle) cssStyleRefresh(core);
#endif
}

extern "C" peach_status peach_css_media_match(peach_core* core, const uint8_t* query, size_t size,
                                              uint32_t* matches) {
  if (!core || !query || !matches) return PEACH_E_INVALID;
#ifdef PEACH_NO_CSS_CASCADE
  return PEACH_E_STATE;
#else
  const ClosureCssHost host(core);
  return cssMediaMatch(host, query, size, matches);
#endif
}

#ifndef PEACH_NO_CSS_CASCADE
extern "C" peach_status peach_txn_css_element(peach_txn* txn, peach_node handle,
                                               const uint8_t* bytes, size_t size) {
  if (!txn || !bytes || !size) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  return stageCssElement(txn, handle, {bytes, size});
}

peach_status peach_core_impl::cssStageCommitElement(peach_txn* txn, peach_node handle,
    std::span<const uint8_t> source, uint32_t offset, uint32_t length) {
  if (!length || offset > source.size() || length > source.size() - offset) return PEACH_E_INVALID;
  if (slotOf(txn->core, handle) < 0) return PEACH_E_STALE_HANDLE;
  txn->cssElements.bytes = source;
  return stageCssElement(txn, handle, source.subspan(offset, length));
}

extern "C" peach_status peach_txn_css_sheet(peach_txn* txn, peach_css_sheet_op op, uint32_t id,
    int32_t position, const uint8_t* bytes, size_t size) {
  if (!txn) return PEACH_E_INVALID;
  const SurfaceScope scope(txn->core, txn->surface);
  if (!scope) return PEACH_E_INVALID;
  ClosureCssHost host(txn->core);
  std::array<uint32_t, 4> header;
  const auto status = cssStageSheet(host, txn->cssElements, op, id, position, bytes, size, header);
  if (status != PEACH_OK) return status;
  return txn->txn.payload(kPayloadCssSheet, txn->core->active->container, 0, header.data(), sizeof header);
}

extern "C" void peach_css_platform_colors(peach_core* core, peach_css_platform_color_fn resolve, uint32_t traits) {
  if (resolve) core->css.platformColor = resolve;
  core->css.colorTraits = traits;
  ++core->css.generation;
}

extern "C" uint64_t peach_css_generation(peach_core* core) { return core->css.generation; }

extern "C" peach_status peach_css_focus(peach_core* core, peach_surface surface, peach_node handle, uint32_t visible) {
  const SurfaceScope scope(core, surface);
  if (!scope || visible > 1) return PEACH_E_INVALID;
  const int slot = surfaceSlot(core, handle);
  if (handle && slot < 0) return PEACH_E_STALE_HANDLE;
  cssStyleFocus(core, slot, visible != 0);
  return PEACH_OK;
}

extern "C" peach_status peach_css_state(peach_core* core, peach_surface surface, peach_node handle,
                                          uint32_t set, uint32_t clear) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_E_INVALID;
  const int slot = surfaceSlot(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  ClosureCssHost host(core);
  cssSetState(host, slot, set, clear);
  return PEACH_OK;
}

extern "C" peach_status peach_css_read_state(peach_core* core, peach_node handle, uint32_t* out) {
  const SurfaceScope scope(core, handle);
  if (!core || !out) return PEACH_E_INVALID;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  ClosureCssHost host(core);
  *out = cssReadState(host, slot);
  return PEACH_OK;
}

extern "C" peach_status peach_node_canvas_size(peach_core* core, peach_node handle, uint32_t* width, uint32_t* height) {
  const SurfaceScope scope(core, handle);
  if (!core || !width || !height) return PEACH_E_INVALID;
  const int slot = slotOf(core, handle);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  const auto size = cssStyleCanvasSize(core, slot);
  if (!size) return PEACH_E_INVALID;
  *width = (*size)[0];
  *height = (*size)[1];
  return PEACH_OK;
}

extern "C" size_t peach_css_query_selector(peach_core* core, peach_node handle,
    peach_selector_query query, const uint8_t* bytes, size_t size, peach_node* out, size_t capacity) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  ClosureCssHost host(core);
  return cssQuerySelector(host, slotOf(core, handle), query, bytes, size, out, capacity);
}

extern "C" uint32_t peach_css_animate(peach_core* core, peach_node handle,
    const uint8_t* bytes, size_t size, const char* easing, size_t easingSize,
    double duration, double delay, double iterations, uint32_t direction, uint32_t fill) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  ClosureCssHost host(core);
  return cssAnimate(host, slotOf(core, handle), bytes, size, easing, easingSize, duration, delay, iterations, direction, fill);
}

extern "C" uint32_t peach_css_animation(peach_core* core, peach_node handle, uint32_t id,
    peach_animation_command command, double value, double out[2]) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  ClosureCssHost host(core);
  return cssAnimation(host, slotOf(core, handle), id, command, value, out);
}

extern "C" size_t peach_node_css_animation_times(peach_core* core, peach_node handle,
    double* values, size_t capacity) {
  const SurfaceScope scope(core, handle);
  if (!core) return 0;
  ClosureCssHost host(core);
  return cssAnimationTimes(host, slotOf(core, handle), values, capacity);
}

extern "C" size_t peach_node_computed_style(peach_core* core, peach_node handle, uint8_t* bytes, size_t size) {
  const SurfaceScope scope(core, handle);
  if (!core) return 0;
  ClosureCssHost host(core);
  return cssComputedStyle(host, slotOf(core, handle), bytes, size);
}

extern "C" uint32_t peach_node_css_text_style(peach_core* core, peach_node handle,
    peach_css_text_style* output) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  ClosureCssHost host(core);
  return cssTextStyle(host, slotOf(core, handle), output);
}

#ifndef __EMSCRIPTEN__
extern "C" uint32_t peach_node_css_class_text_style(peach_core* core, peach_node handle,
    const char* tag, size_t tagSize, const char* classes, size_t classesSize,
    peach_css_class_text_style* output) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  ClosureCssHost host(core);
  return cssClassTextStyle(host, slotOf(core, handle),
                           tag ? std::string_view(tag, tagSize) : std::string_view{},
                           classes ? std::string_view(classes, classesSize) : std::string_view{},
                           output);
}
#endif

extern "C" uint32_t peach_node_css_color(peach_core* core, peach_node handle,
    const char* source, size_t size, double rgba[4]) {
  const SurfaceScope scope(core, handle);
  if (!scope) return 0;
  ClosureCssHost host(core);
  return cssColor(host, slotOf(core, handle), source, size, rgba);
}

extern "C" size_t peach_node_computed_value(peach_core* core, peach_node handle, const char* name, size_t nameSize,
                                             char* out, size_t capacity) {
  const SurfaceScope scope(core, handle);
  if (!core) return 0;
  ClosureCssHost host(core);
  return cssComputedValue(host, slotOf(core, handle), name, nameSize, out, capacity);
}

extern "C" uint32_t peach_node_system_button(peach_core* core, peach_node handle) {
  const SurfaceScope scope(core, handle);
  if (!core) return 0;
  ClosureCssHost host(core);
  return cssSystemButton(host, slotOf(core, handle));
}

namespace peach_core_impl {
void cssStyleDestroy(peach_core* core) {
  ClosureCssHost host(core);
  cssStyleDestroy(host);
}

void cssStyleRetire(peach_core* core, int slot) {
  ClosureCssHost host(core);
  cssStyleRetire(host, slot);
}

void cssStyleResetSubtree(peach_core* core, int slot) {
  ClosureCssHost host(core);
  cssStyleResetSubtree(host, slot);
}

bool takeImageReset(peach_core* core, peach_node node) {
  if (!core || !core->active || core->active->recycledImages.empty()) return false;
  const int slot = slotOf(core, node);
  return slot >= 0 && core->active->recycledImages.erase(slot) > 0;
}

void cssStyleExcludeRetiringBranch(peach_core* core, int slot) {
  ClosureCssHost host(core);
  cssStyleExcludeRetiringBranch(host, slot);
}

void cssStyleChildren(peach_core* core, int slot) {
  ClosureCssHost host(core);
  cssStyleChildren(host, slot);
}

void cssStyleOwner(peach_core* core, int slot, int owner, int after) {
  ClosureCssHost host(core);
  cssStyleOwner(host, slot, owner, after);
}

bool cssTextRequiresRestyle(peach_core* core, int slot, std::string_view next) {
  ClosureCssHost host(core);
  return cssTextRequiresRestyle(host, slot, next);
}

void cssStyleElement(peach_core* core, int slot, std::span<const uint8_t> bytes) {
  ClosureCssHost host(core);
  cssStyleElement(host, slot, bytes, core->active->transaction ? &core->active->transaction->cssElements : nullptr);
}

void cssStyleSheet(peach_core* core, std::span<const uint8_t> bytes) {
  ClosureCssHost host(core);
  cssStyleSheet(host, bytes, core->active->transaction ? &core->active->transaction->cssElements : nullptr);
}

bool cssStyleVector(peach_core* core, int slot, std::span<const uint8_t> bytes) {
  ClosureCssHost host(core);
  return cssStyleVector(host, slot, bytes);
}

bool cssStyleRestyle(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleRestyle(host);
}
bool cssStyleHasWork(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleHasWork(host);
}

bool cssStyleFontMetricsChanged(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleFontMetricsChanged(host);
}

bool cssStyleAnimating(const peach_core* core) {
  return core && core->active && cssStyleAnimating(core->active->cssStyle);
}

bool cssStyleFrame(peach_core* core, double time) {
  ClosureCssHost host(core);
  return cssStyleFrame(host, time);
}

const double* cssStyleHitSlop(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleHitSlop(host, slot);
}

void cssStyleScrollChanged(peach_core* core) {
  ClosureCssHost host(core);
  cssStyleScrollChanged(host);
}

bool cssStyleMeasureContainers(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleMeasureContainers(host);
}

bool cssStyleMeasureAnchors(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleMeasureAnchors(host);
}

bool cssStyleHasAnchors(const peach_core* core) {
  return cssStyleHasAnchors(core->active->cssStyle);
}

std::vector<std::pair<int, std::string_view>> cssStyleViewTransitionNames(const peach_core* core) {
  return cssStyleViewTransitionNames(core->active->cssStyle);
}

CssSelectionPaint cssStyleSelection(peach_core* core, int slot, bool withDefault) {
  ClosureCssHost host(core);
  return cssStyleSelection(host, slot, withDefault);
}

CssSelectionPaint cssStyleFieldSelection(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleFieldSelection(host, slot);
}

std::optional<peach::css::Color> cssStyleFieldPlaceholder(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleFieldPlaceholder(host, slot);
}

uint64_t cssStylePseudoRevision(const peach_core* core) { return cssStylePseudoRevision(core->active->cssStyle); }

bool cssStyleHasPlaceholderRules(const peach_core* core) {
  return cssStyleHasPlaceholderRules(core->active->cssStyle);
}

bool cssStyleWatchPlaceholder(peach_core* core, int slot) {
  return cssStyleWatchPlaceholder(core->active->cssStyle, slot);
}

std::optional<std::vector<int>> cssStyleTakeRestyledPlaceholders(peach_core* core) {
  return cssStyleTakeRestyledPlaceholders(core->active->cssStyle);
}

bool cssStyleAnchorLayout(peach_core* core, int slot, peach_core_style::Authored& layout) {
  ClosureCssHost host(core);
  return cssStyleAnchorLayout(host, slot, layout);
}

int cssStyleDocumentViewport(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleDocumentViewport(host);
}

CssScrollPresentation cssStyleScrollPresentation(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleScrollPresentation(host, slot);
}

std::optional<std::array<uint32_t, 2>> cssStyleCanvasSize(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleCanvasSize(host, slot);
}

void cssStylePositionBackground(peach_core* core) {
  ClosureCssHost host(core);
  cssStylePositionBackground(host);
}

void cssStylePointer(peach_core* core, int slot, bool active) {
  ClosureCssHost host(core);
  cssStylePointer(host, slot, active);
}

bool cssInert(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssInert(host, slot);
}

void cssStyleFocus(peach_core* core, int slot, bool visible) {
  ClosureCssHost host(core);
  cssStyleFocus(host, slot, visible);
}

int cssPointerTarget(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssPointerTarget(host, slot);
}

bool cssStyleDisabled(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleDisabled(host, slot);
}

uint64_t cssStyleDisabledRevision(peach_core* core) {
  ClosureCssHost host(core);
  return cssStyleDisabledRevision(host);
}

uint8_t cssStyleTouchAction(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleTouchAction(host, slot);
}

CssFieldMetrics cssStyleFieldMetrics(peach_core* core, int slot) {
  ClosureCssHost host(core);
  return cssStyleFieldMetrics(host, slot);
}

}  // namespace peach_core_impl
#endif

#include "transform_style.h"
#include "paint_style.h"
#include "visual_style.h"
#include "peach_core_closure_fields.h"
#include "../core/core.h"
#include "../input/host_scroll.h"
#include "../mount/stream.h"
#include "../../native/layout/layout.h"
#include "../../native/core/style/transform_matrix.h"
#include "../../native/paint/walk_order.h"
#include "../../native/scene_table.h"
#include "../../native/scene_bounds.h"
#include "../../native/scene_paint_matrix.h"
#include "../../native/transform_plane.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <utility>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

extern "C" void peach_scene_presentation_changed(int);
extern "C" void peach_scene_bounds_changed(int);

namespace {
using Matrix = TransformMatrix;
using peach_transform::identity;
using peach_transform::multiply;
using peach_transform::operationsMatrix;
struct Record {
  std::vector<peach_closure_style_entry> ops;
  std::array<double, 9> motion{};
  std::unique_ptr<std::vector<std::optional<double>>> channels;
  unsigned motionMask = 0;
  bool active = false;
  bool cssContainingBlock = false;
  bool perspectiveChanged = false;
  bool preserve3d = false;
  double originZ = 0;
  double originOffsetX = 0, originOffsetY = 0;
  uint32_t referenceBox = PEACH_ENUM_transformBox_view_box;
  double perspective = 0;
  std::array<double, 4> perspectiveOrigin{50, 0, 50, 0};
  double determinant = 1;
  Matrix resolved{};
  bool formsContainingBlock() const { return active || perspective || preserve3d; }
};
void translate(Matrix& matrix, double x, double y, double z = 0) {
  for (int col = 0; col < 16; col += 4) {
    matrix[col] += matrix[col + 3] * x;
    matrix[col + 1] += matrix[col + 3] * y;
    matrix[col + 2] += matrix[col + 3] * z;
  }
}
void projectPlane(const Matrix& matrix, double* plane) {
  const int source[] = {0, 4, 12, 1, 5, 13, 3, 7, 15};
  for (int entry = 0; entry < 9; ++entry) plane[entry] = matrix[source[entry]];
}
}
struct peach_core_impl::TransformStyles {
  std::vector<std::unique_ptr<Record>> slots;
};

namespace {
Record& record(peach_core* core, int slot) {
  auto& slots = core->transformStyles->slots;
  if (slot >= int(slots.size())) slots.resize(capacity(core));
  if (!slots[slot]) slots[slot] = std::make_unique<Record>();
  return *slots[slot];
}

Record* findRecord(peach_core* core, int slot) {
  const auto& slots = core->transformStyles->slots;
  return slot >= 0 && slot < static_cast<int>(slots.size()) ? slots[slot].get() : nullptr;
}

bool displayContents(peach_core* core, int slot) {
  const auto& layout = core->cold[slot].layout();
  return layout.unit[peach_core_style::k_display] &&
    layout.value[peach_core_style::k_display] == PEACH_ENUM_display_contents;
}

int boxParent(peach_core* core, int slot, double& offsetX, double& offsetY) {
  const auto* d = core->table->doubles(slot);
  offsetX = d[kX]; offsetY = d[kY];
  int parent = core->table->integers(slot)[kParent];
  while (parent >= 0 && displayContents(core, parent)) {
    const auto* p = core->table->doubles(parent);
    offsetX += p[kX]; offsetY += p[kY];
    parent = core->table->integers(parent)[kParent];
  }
  return parent;
}

bool applyPerspective(peach_core* core, int parent, double offsetX, double offsetY, Matrix& matrix) {
  const auto* camera = findRecord(core, parent);
  if (!camera || !camera->perspective || !peach_layout::acceptsTransform(parent)) return false;
  const auto* p = core->table->doubles(parent);
  const auto& origin = camera->perspectiveOrigin;
  const double x = p[kWidth] * origin[0] / 100 + origin[1] - offsetX + p[kScrollX];
  const double y = p[kHeight] * origin[2] / 100 + origin[3] - offsetY + p[kScrollY];
  // premultiply by perspective around the parent's origin in child coordinates
  for (int col = 0; col < 16; col += 4) {
    const double depth = matrix[col + 2] / camera->perspective;
    matrix[col] -= depth * x;
    matrix[col + 1] -= depth * y;
    matrix[col + 3] -= depth;
  }
  return true;
}

peach_rect referenceBox(int slot, const double* d, const Record& style) {
  if (style.referenceBox != PEACH_ENUM_transformBox_content_box &&
      style.referenceBox != PEACH_ENUM_transformBox_fill_box)
    return {0, 0, d[kWidth], d[kHeight]};
  double inset[4]{};
  peach_layout::transformContentInsets(slot, inset);
  return {inset[3], inset[0], std::max(0.0, d[kWidth] - inset[3] - inset[1]),
          std::max(0.0, d[kHeight] - inset[0] - inset[2])};
}
// the transform-origin in the node's own coordinates
std::array<double, 2> transformOrigin(int slot, const double* d, const Record& style) {
  const auto box = referenceBox(slot, d, style);
  return {box.x + resolveOrigin(d[kOriginModeX], d[kOriginX], style.originOffsetX, box.width),
          box.y + resolveOrigin(d[kOriginModeY], d[kOriginY], style.originOffsetY, box.height)};
}

bool syncContainingBlock(peach_core* core, int slot, const Record& style, bool transformable) {
  if (!peach_layout::setFixedContainingBlock(slot, style.cssContainingBlock ||
      (transformable && style.formsContainingBlock()))) return false;
  if (core->active->transaction) core->active->transaction->requiresLayout = true;
  paintStyleOrderChanged(core, core->table->integers(slot)[kParent]);
  return true;
}

void resolve(peach_core* core, int slot, Record& style) {
  auto* d = core->table->doubles(slot);
  auto* i = core->table->integers(slot);
  const bool transformable = peach_layout::acceptsTransform(slot);
  const bool applies = style.active && transformable;
  const bool hadTransform = core->cold[slot].hasTransform;
  core->cold[slot].hasTransform = applies;
  syncContainingBlock(core, slot, style, transformable);
  if (!applies) {
    if (hadTransform) {
      i[kFlags] &= ~(kTransform | kLayoutTransform | kTransformStyle);
      d[kTranslateX] = d[kTranslateY] = 0;
      layersChanged(core, slot);
      peach_scene_presentation_changed(slot);
    }
    transformStyleAnchor(core, slot);
    return;
  }
  const auto box = referenceBox(slot, d, style);
  auto matrix = operationsMatrix(std::span<const peach_closure_style_entry>(style.ops), box.width, box.height,
      style.motion.data(), style.motionMask,
      style.channels ? std::span(*style.channels) : std::span<std::optional<double>>{});
  const auto [ox, oy] = transformOrigin(slot, d, style);
  translate(matrix, ox, oy, style.originZ);
  for (int row = 0; row < 4; ++row)
    matrix[12 + row] = matrix[row] * -ox + matrix[4 + row] * -oy +
        matrix[8 + row] * -style.originZ + matrix[12 + row];
  double offsetX, offsetY;
  const int parent = boxParent(core, slot, offsetX, offsetY);
  applyPerspective(core, parent, offsetX, offsetY, matrix);
  style.resolved = matrix;
  style.determinant = determinant4(matrix.data());
  projectPlane(matrix, d + kMatrix);
  paintMatrix(slot, d[kX], d[kY], layoutMatrix(slot, true));
  d[kTranslateX] = matrix[12]; d[kTranslateY] = matrix[13];
  i[kFlags] &= ~kTransformStyle;
  i[kFlags] |= kTransform | kLayoutTransform;
  i[kOpCount] = 0;
  if (hadTransform) layersTransformChanged(core, slot);
  else layersChanged(core, slot);
  peach_scene_presentation_changed(slot);
}

void refreshPresentation(peach_core* core, int slot, bool placementOnly = false) {
  if (placementOnly) {
    painterTransformChanged(core, slot);
  } else {
    painterStyleLayout(core, slot);
    paintChanged(core, slot, PaintChange::Transform);
  }
  peach_scene_bounds_changed(slot);
  const double bounds = ++core->boundsGen;
  for (int current = slot; current >= 0; current = core->table->integers(current)[kParent]) {
    auto* d = core->table->doubles(current);
    d[kBoundsGen] = bounds;
    d[kBoundedVersion] = -1;
  }
}

void refreshPerspectiveChildren(peach_core* core, int slot) {
  for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
      child = core->table->integers(child)[kNextSibling]) {
    if (displayContents(core, child)) refreshPerspectiveChildren(core, child);
    else if (auto* style = findRecord(core, child); style && style->active) {
      resolve(core, child, *style);
      refreshPresentation(core, child);
    }
#if defined(__APPLE__)
    else if (core->active->device.personality == PEACH_PERSONALITY_IOS && transformStylePreservesDepth(core, child))
      layersChanged(core, child);
#endif
  }
}
}
// walk.cpp only enters paintMatrix -> canvasNoteMatrix when kTransform is set, so a canvas
// anchor without a transform of its own carries an identity matrix
void peach_core_impl::transformStyleAnchor(peach_core* core, int slot) {
  if (core->cold[slot].hasTransform) return;
  auto& flags = core->table->integers(slot)[kFlags];
  if (peach_paint::nodeFacts(slot).noteScale != peach_paint::CanvasNoteScale::anchor) {
    flags &= ~kTransform;
    return;
  }
  static constexpr double kIdentity[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::copy_n(kIdentity, 9, core->table->doubles(slot) + kMatrix);
  flags |= kTransform;
}
TransformStyles* peach_core_impl::transformStylesCreate() { return new TransformStyles; }
void peach_core_impl::transformStylesDestroy(TransformStyles* styles) { delete styles; }
bool peach_core_impl::transformStyleOwns(const peach_closure_style_entry& entry) {
  return entry.field == PEACH_FIELD_transform || entry.field == PEACH_FIELD_transformOrigin ||
    entry.field == PEACH_FIELD_transformBox || entry.field == PEACH_FIELD_transformStyle ||
    entry.field == PEACH_FIELD_perspective ||
    entry.field == PEACH_FIELD_perspectiveOrigin;
}
bool peach_core_impl::transformStyleValid(const peach_closure_style_entry& entry) {
  if (entry.unit == peach_core_style::kUnitUnset) return true;
  for (double value : entry.value) if (!std::isfinite(value)) return false;
  if (entry.field == PEACH_FIELD_perspective)
    return entry.unit == peach_core_style::kUnitPoint && entry.value[0] >= 0;
  if (entry.field == PEACH_FIELD_perspectiveOrigin) return entry.unit == peach_core_style::kUnitNumber;
  if (entry.field == PEACH_FIELD_transformBox) return entry.unit == peach_core_style::kUnitNumber &&
    entry.value[0] >= 0 && entry.value[0] < PEACH_ENUM_transformBox_COUNT && std::floor(entry.value[0]) == entry.value[0];
  if (entry.field == PEACH_FIELD_transformStyle) return entry.unit == peach_core_style::kUnitNumber &&
    (entry.value[0] == PEACH_ENUM_transformStyle_flat || entry.value[0] == PEACH_ENUM_transformStyle_preserve_3d);
  if (entry.field == PEACH_FIELD_transformOrigin) return entry.unit <= 3;
  return entry.unit <= 3 || ((entry.unit >= PEACH_TRANSFORM_MATRIX_0 && entry.unit <= PEACH_TRANSFORM_MATRIX_3) || (entry.unit >= PEACH_TRANSFORM_TRANSLATE_X && entry.unit <= PEACH_TRANSFORM_TRANSLATE_Y_PERCENT));
}
void peach_core_impl::transformStyle(peach_core* core, int slot, const peach_closure_style_entry& entry, bool replace) {
  auto& style = record(core, slot);
  const bool unset = entry.unit == peach_core_style::kUnitUnset;
  if (entry.field == PEACH_FIELD_perspective) {
    const auto distance = unset ? 0 : std::max(1.0, entry.value[0]);
    style.perspectiveChanged |= std::exchange(style.perspective, distance) != distance;
  } else if (entry.field == PEACH_FIELD_perspectiveOrigin) {
    const std::array<double, 4> origin = unset ? std::array<double, 4>{50, 0, 50, 0}
      : std::array<double, 4>{entry.value[0], entry.value[1], entry.value[2], entry.value[3]};
    style.perspectiveChanged |= std::exchange(style.perspectiveOrigin, origin) != origin;
  } else if (entry.field == PEACH_FIELD_transformBox) {
    style.referenceBox = unset ? PEACH_ENUM_transformBox_view_box : static_cast<uint32_t>(entry.value[0]);
  } else if (entry.field == PEACH_FIELD_transformStyle) {
    const bool preserve = !unset && entry.value[0] == PEACH_ENUM_transformStyle_preserve_3d;
    const bool changed = std::exchange(style.preserve3d, preserve) != preserve;
    if (core->active->transaction) core->active->transaction->transformStyleChanged |= changed;
  } else if (entry.field == PEACH_FIELD_transformOrigin) {
    if (entry.unit == 3) {
      style.originZ = entry.value[0];
      style.originOffsetX = entry.value[1];
      style.originOffsetY = entry.value[2];
      return;
    }
    auto* d = core->table->doubles(slot);
    d[kOriginModeX] = unset ? 2 : entry.value[2] != 0 ? entry.value[2] : entry.unit == 2 ? 2 : 1;
    d[kOriginModeY] = unset ? 2 : entry.value[3] != 0 ? entry.value[3] : entry.unit == 2 ? 2 : 1;
    d[kOriginX] = unset ? 50 : entry.value[0]; d[kOriginY] = unset ? 50 : entry.value[1];
    style.originZ = style.originOffsetX = style.originOffsetY = 0;
  } else {
    if (replace) {
      style.ops.clear(); style.motionMask = 0;
    }
    if (unset) style.ops.clear();
    else style.ops.push_back(entry);
  }
}
void peach_core_impl::transformStyleReplace(peach_core* core, int slot,
    std::span<const peach_style_entry> entries) {
  auto& style = record(core, slot);
  style.ops.clear();
  style.motionMask = 0;
  for (const auto& entry : entries) {
    if (entry.unit == peach_core_style::kUnitUnset) {
      style.ops.clear();
    } else {
      style.ops.push_back({entry.field, entry.unit, {entry.value[0], entry.value[1], entry.value[2], entry.value[3]}});
    }
  }
}
bool peach_core_impl::transformStyleRetainsImagePaint(peach_core* core, int slot) {
  const auto* style = findRecord(core, slot);
  if (!style || !core->cold[slot].hasTransform || style->perspective || style->preserve3d ||
      style->referenceBox == PEACH_ENUM_transformBox_content_box ||
      style->referenceBox == PEACH_ENUM_transformBox_fill_box) return false;
  const auto* camera = findRecord(core, core->table->integers(slot)[kParent]);
  return !camera || !camera->perspective;
}

void peach_core_impl::transformStyleCommit(peach_core* core, int slot, bool placementOnly,
                                            bool deferPaint) {
  auto& style = record(core, slot);
  style.active = !style.ops.empty() || style.motionMask;
  resolve(core, slot, style);
  core->active->intersectionsDirty = true;
  const bool projection = std::exchange(style.perspectiveChanged, false);
  if (deferPaint && core->active->transaction && core->active->transaction->requiresLayout) return;
  refreshPresentation(core, slot, placementOnly);
  if (projection) refreshPerspectiveChildren(core, slot);
  markCssTransformOverflow(core, slot, projection);
}
void peach_core_impl::transformStylePrepareLayout(peach_core* core, int slot, bool reparented) {
  if (const auto* style = findRecord(core, slot);
      style && (style->cssContainingBlock || style->formsContainingBlock()))
    syncContainingBlock(core, slot, *style, peach_layout::acceptsTransform(slot));
  const auto children = peach_layout::inlineTransformChildren(slot);
  auto& previous = core->cold[slot].inlineTransformChildren;
  if (std::exchange(previous, children) == children &&
      !(reparented && children == peach_layout::InlineTransformChildren::Contents)) return;
  for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
       child = core->table->integers(child)[kNextSibling])
    transformStylePrepareLayout(core, child, true);
}
bool peach_core_impl::setCssStyleContainingBlock(peach_core* core, int slot, bool enabled) {
  auto* style = findRecord(core, slot);
  if (enabled == (style && style->cssContainingBlock)) return false;
  if (!style) style = &record(core, slot);
  style->cssContainingBlock = enabled;
  return syncContainingBlock(core, slot, *style, peach_layout::acceptsTransform(slot));
}
void peach_core_impl::transformStyleScroll(peach_core* core, int slot) {
  if (const auto* style = findRecord(core, slot); style && style->perspective)
    refreshPerspectiveChildren(core, slot);
}
void peach_core_impl::transformStyleLayout(peach_core* core, int slot) {
  if (auto* style = findRecord(core, slot); style && style->active)
    resolve(core, slot, *style);
  painterStyleLayout(core, slot);
}
void peach_core_impl::transformStyleMotion(peach_core* core, int slot, peach_motion_property property,
                                            std::optional<double> value) {
  const unsigned bit = 1u << (property - 1);
  if (!value) {
    if (auto* style = findRecord(core, slot); style && (style->motionMask & bit)) {
      style->motionMask &= ~bit;
      transformStyleCommit(core, slot);
    }
    return;
  }
  auto& style = record(core, slot);
  style.motion[property - 1] = *value;
  style.motionMask |= bit;
  style.active = true;
  core->active->intersectionsDirty = true;
  markCssTransformOverflow(core, slot);
  transformStyleLayout(core, slot);
}
bool peach_core_impl::transformStyleChannel(peach_core* core, int slot, size_t index,
                                            std::optional<double> value) {
  auto* style = findRecord(core, slot);
  if (!style) return false;
  if (!style->channels || index >= style->channels->size()) {
    if (!value) return false;
    if (!style->channels) style->channels = std::make_unique<std::vector<std::optional<double>>>();
    style->channels->resize(index + 1);
  }
  auto& channel = (*style->channels)[index];
  if (channel == value) return false;
  channel = value;
  return true;
}
void peach_core_impl::transformStyleChannelsChanged(peach_core* core, int slot) {
  if (core->active->transaction) core->active->transaction->transformUpdate = true;
  auto* style = findRecord(core, slot);
  if (!style || !style->active) return;
  resolve(core, slot, *style);
  core->active->intersectionsDirty = true;
  refreshPresentation(core, slot);
  markCssTransformOverflow(core, slot);
}
const double* peach_core_impl::transformStyleMatrix(peach_core* core, int slot) {
  return record(core, slot).resolved.data();
}
bool peach_core_impl::transformStyleOrigin(peach_core* core, int slot, double* origin) {
  const auto* style = findRecord(core, slot);
  if (!style) return false;
  const auto [x, y] = transformOrigin(slot, core->table->doubles(slot), *style);
  origin[0] = x;
  origin[1] = y;
  return true;
}
bool peach_core_impl::transformStyleSingular(peach_core* core, int slot) {
  return core->cold[slot].hasTransform && peach_layout::usesCssLayout(slot) &&
    record(core, slot).determinant == 0;
}
bool peach_core_impl::transformStylePreservesDepth(peach_core* core, int slot) {
  const auto* style = findRecord(core, slot);
  return style && style->preserve3d && peach_layout::usesCssLayout(slot) &&
    peach_layout::acceptsTransform(slot) &&
    core->table->doubles(slot)[kOpacity] == 1 && !isScrollContainer(core, slot) &&
    !peach_paint::cssPaintEffects(slot);
}
bool peach_core_impl::transformStyleDepthMatrix(peach_core* core, int slot, double* result) {
  if (core->cold[slot].hasTransform) {
    std::copy_n(findRecord(core, slot)->resolved.data(), 16, result);
    return true;
  }
  double offsetX, offsetY;
  const int parent = boxParent(core, slot, offsetX, offsetY);
  auto matrix = identity();
  if (!applyPerspective(core, parent, offsetX, offsetY, matrix)) return false;
  std::copy(matrix.begin(), matrix.end(), result);
  return true;
}
bool peach_core_impl::transformStyleDepthHit(peach_core* core, int slot, const TransformMatrix* parent,
    double offsetX, double offsetY, TransformMatrix& matrix, double& x, double& y, double& depth) {
  const auto* i = core->table->integers(slot);
  const auto* d = core->table->doubles(slot);
  const bool presented = i[kFlags] & kPresentedBox;
  if ((i[kFlags] & kDisplayContents) || !transformStyleDepthMatrix(core, slot, matrix.data()))
    matrix = identity();
  translate(matrix, d[presented ? kPresentedX : kX] + offsetX,
                    d[presented ? kPresentedY : kY] + offsetY);
  if (parent) matrix = multiply(*parent, matrix);
  double plane[9];
  projectPlane(matrix, plane);
  if (!unprojectPaintPoint(plane, x, y)) return false;
  depth = (matrix[2] * x + matrix[6] * y + matrix[14]) /
          (plane[6] * x + plane[7] * y + plane[8]);
  return true;
}
bool peach_core_impl::transformStyleLocalPoint(void* user, int slot, double& x, double& y) {
  auto* core = static_cast<peach_core*>(user);
  TransformMatrix context, matrix;
  double surfaceX = 0, surfaceY = 0;
  const auto locate = [&](auto&& self, int current, bool& preservesDepth) -> bool {
    const auto* i = core->table->integers(current);
    const auto* d = core->table->doubles(current);
    const auto projection = peach_paint::cssPaintProjection(current);
    const int parent = projection.host >= 0 ? projection.host : i[kParent];
    bool parentPreservesDepth = false;
    double offsetX = 0, offsetY = 0;
    if (parent >= 0) {
      if (!self(self, parent, parentPreservesDepth)) return false;
      const auto* p = core->table->doubles(parent);
      offsetX = -p[kScrollX];
      offsetY = -p[kScrollY];
      if (projection.host >= 0) {
        const auto placement = peach_paint::projectedPlacement(current, projection);
        offsetX += placement.x;
        offsetY += placement.y;
      }
      if (!inputPageOffset(core, current, offsetX, offsetY)) return false;
    }
    preservesDepth = transformStylePreservesDepth(core, current) ||
      (parentPreservesDepth && (i[kFlags] & kDisplayContents));
    if (!parentPreservesDepth) {
      x -= offsetX;
      y -= offsetY;
      if (!preservesDepth) return unprojectBoxPoint(d, i[kFlags], x, y);
      surfaceX = x;
      surfaceY = y;
      offsetX = offsetY = 0;
    }
    x = surfaceX;
    y = surfaceY;
    double depth;
    const bool onPlane = transformStyleDepthHit(core, current, parentPreservesDepth ? &context : nullptr,
      offsetX, offsetY, matrix, x, y, depth);
    if (preservesDepth) context = matrix;
    return onPlane || (preservesDepth && current != slot);
  };
  bool preservesDepth;
  return locate(locate, slot, preservesDepth);
}
bool peach_core_impl::transformStyleHidesBackface(peach_core* core, int slot) {
  if (visualStyleRecord(core->visualStyles, core, slot).backfaceVisibility !=
      PEACH_ENUM_backfaceVisibility_hidden) return false;
  const bool transformed = core->cold[slot].hasTransform;
  const auto* style = findRecord(core, slot);
  double offsetX, offsetY;
  int parent = boxParent(core, slot, offsetX, offsetY);
  if (!peach_layout::usesCssLayout(slot) || !transformStylePreservesDepth(core, parent) ||
      !peach_layout::acceptsTransform(slot))
    return transformed && transformPlaneFacesAway(core->table->doubles(slot) + kMatrix, style->determinant);

  auto matrix = transformed ? style->resolved : identity();
  do {
    const auto* p = core->table->doubles(parent);
    translate(matrix, offsetX - p[kScrollX], offsetY - p[kScrollY]);
    slot = parent;
    parent = boxParent(core, slot, offsetX, offsetY);
    if (core->cold[slot].hasTransform)
      matrix = multiply(findRecord(core, slot)->resolved, matrix);
    else applyPerspective(core, parent, offsetX, offsetY, matrix);
  } while (transformStylePreservesDepth(core, parent));
  double plane[9];
  projectPlane(matrix, plane);
  return transformPlaneFacesAway(plane, determinant4(matrix.data()));
}
void peach_core_impl::transformStyleAdopt(peach_core* core, int slot) {
  auto& slots = core->transformStyles->slots;
  if (slot < int(slots.size())) slots[slot].reset();
  auto* d = core->table->doubles(slot);
  d[kOriginModeX] = d[kOriginModeY] = 2; d[kOriginX] = d[kOriginY] = 50;
}
void peach_core_impl::transformStyleRetire(peach_core* core, int slot) {
  auto& slots = core->transformStyles->slots;
  if (slot < int(slots.size())) slots[slot].reset();
  core->cold[slot].hasTransform = false;
}

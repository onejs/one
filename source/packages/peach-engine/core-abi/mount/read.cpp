#include "../peach_core_mount.h"
#include "peach_core_closure_fields.h"
#include "../peach_core_layers.h"
#include "PeachMeasurement.h"
#include "stream.h"
#include "../core/core.h"
#include "../value/values.h"
#include "../../native/core/resources.h"
#include "../style/shadow_style.h"
#include "../style/text_style.h"
#include "../style/visual_style.h"
#include "../text/text_record.h"
#include "../../native/scene_table.h"
#include "../../native/core/style/border_style.h"
#include "../../native/core/style/gradient_style.h"
#include "../../native/layout/inline_layout.h"
#include "../../native/layout/layout.h"
#include "../../native/core/style/style_store.h"
#include "../../native/core/style/visual_style.h"
#if defined(__ANDROID__)
#include "../../native/paint/border_image.h"
#endif
#include "../../native/paint/damage.h"
#include "../../native/paint/walk_order.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

using namespace peach_core_impl;
using namespace peach_scene;

namespace {
peach_mount_node readNode(peach_core* core, int slot, int parent, bool hit) {
  const auto* i = core->table->integers(slot);
  const auto* d = core->table->doubles(slot);
  const auto& cold = core->cold[slot];
  peach_mount_node node{};
  node.node = core->table->handle(slot);
  node.parent = parent < 0 ? PEACH_NODE_NONE : core->table->handle(parent);
  node.kind = core->table->slot(slot).kind;
  const bool presented = i[kFlags] & kPresentedBox;
  node.frame = {d[presented ? kPresentedX : kX], d[presented ? kPresentedY : kY], d[kWidth], d[kHeight]};
  if (i[kFlags] & kTransformStyle) {
    node.frame.x += d[kTranslateX];
    node.frame.y += d[kTranslateY];
  }
  node.opacity = d[kOpacity];
  // css lengths and percentages resolve against the box, then fit as the painter fits them
  const auto css = peach_style_store::cssCornerRadii(slot, d[kWidth], d[kHeight],
                                                     peach_layout::usesCssLayout(slot));
  for (int corner = 0; corner < 4; ++corner)
    node.corner_radii[corner] = css ? std::min((*css)[corner].width, (*css)[corner].height)
                                    : d[kRadii + corner];
  const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  if (ownVisible && (i[kPaintBits] & kPaintFill))
    for (int channel = 0; channel < 4; ++channel)
      node.background[channel] = core->table->floats(slot)[kFill + channel];
  for (int channel = 0; channel < 4; ++channel) node.color[channel] = cold.color[channel];
  if (!ownVisible) node.color[3] = 0;
  node.font_size = cold.fontSize;
  if (node.kind == PEACH_NODE_TEXT) node.font_weight = textStyleFace(core->textStyles, core, slot).fontWeight;
  node.scroll_x = d[kScrollX];
  node.scroll_y = d[kScrollY];
  node.clips = (i[kPaintBits] & kPaintClip) != 0;
  if (hit) node.hit = hitStyle(core, slot).mount;
  node.interface_style = mountInterfaceStyle(core, slot, parent);
  node.text = cold.text.data();
  node.text_len = cold.text.size();
  return node;
}
struct MountWalk {
  peach_mount_visit visit;
  void* user;
  bool drawnScopes, hit;
  MountSame same;
  MountSkip skip;
};

void visitNode(peach_core* core, int slot, int parent, const MountWalk& walk, const peach_damage::Damage& around) {
  auto node = readNode(core, slot, parent, walk.hit);
  const auto* i = core->table->integers(slot);
  const auto* d = core->table->doubles(slot);
  if (i[kFlags] & kTransform) {
    node.transform = d + kMatrix;
    if (i[kFlags] & kTransformStyle) {
      node.frame.x -= d[kTranslateX];
      node.frame.y -= d[kTranslateY];
    }
  }
  if (node.kind == PEACH_NODE_SCROLL) {
    const auto shift = core->active->scrollShifts.find(slot);
    if (shift != core->active->scrollShifts.end()) node.scroll_shift = shift->second;
    const auto anchor = core->active->scrollAnchors.find(slot);
    node.scroll_anchor_threshold = anchor == core->active->scrollAnchors.end()
        ? -1 : anchor->second.autoscrollToTopThreshold;
  }
  const bool hasGradient = (i[kPaintBits] & kPaintGradient) && peach_style_store::gradientLayerCount(slot);
  const bool hasBorder = (i[kPaintBits] & kPaintBorder) != 0;
  const bool hasShadows = !shadowStyleBoxes(core->shadowStyles, core, slot).empty();
  bool blurred = peach_paint::cssFilterBlur(slot) > 0;
  const bool hasClipOrMask = peach_paint::nodeFacts(slot).cssClip || peach_paint::nodeFacts(slot).gradientMask;
#if defined(__ANDROID__)
  blurred = blurred || peach_paint::cssHasBackdropFilter(slot);
  const auto borderImagePos = peach_paint::cssBorderImagePosition(slot);
  const bool hasBorderImage =
      borderImagePos != peach_paint::cssBorderImages.end() && borderImagePos->slot == slot;
#else
  constexpr bool hasBorderImage = false;
#endif
  const bool hasBackgroundClip =
      peach_style_store::backgroundHasTextClip(slot) || peach_style_store::backgroundHasBorderAreaClip(slot);
  const auto* inlinePieces =
      (i[kPaintBits] & kPaintFill) && peach_layout::inlineBoxPainted(slot)
          ? peach_layout::inlineFragments(slot) : nullptr;
  const bool hasInlineFragments = inlinePieces && inlinePieces->size() >= 2;
  constexpr int clippedFill = kPaintFill | kPaintGradient;
  const auto fillInsets = (i[kPaintBits] & clippedFill) == clippedFill && !hasInlineFragments
      ? layersFillInsets(core, slot) : std::nullopt;
  const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  if (hasClipOrMask || blurred ||
      (ownVisible && (hasGradient || hasBorder || hasShadows || hasBorderImage || hasBackgroundClip ||
                      fillInsets || hasInlineFragments))) {
    if (hasInlineFragments) {
      // wrapped inline fragments depend on layout geometry, not just localPaintRevision
      uint64_t hash = 14695981039346656037ull;
      const auto mix = [&](uint64_t word) { hash = (hash ^ word) * 1099511628211ull; };
      mix(static_cast<uint64_t>(core->cold[slot].localPaintRevision));
      mix(static_cast<uint64_t>(core->active->device.dark));
      for (int corner = 0; corner < 4; ++corner) mix(std::bit_cast<uint64_t>(d[kRadii + corner] + 0.0));
      for (const auto& piece : *inlinePieces) {
        mix(std::bit_cast<uint64_t>(piece.x + 0.0));
        mix(std::bit_cast<uint64_t>(piece.y + 0.0));
        mix(std::bit_cast<uint64_t>(piece.width + 0.0));
        mix(std::bit_cast<uint64_t>(piece.height + 0.0));
      }
      node.background_revision = (hash & ~(uint64_t{1} << 63)) | (uint64_t{1} << 62);
    } else if ((hasBorder || fillInsets) && !hasGradient && !hasShadows && !blurred && !hasClipOrMask &&
        !hasBorderImage && !hasBackgroundClip) {
      // the color itself travels separately and can animate without rebuilding the drawable
      uint64_t hash = 14695981039346656037ull;
      const auto mix = [&](uint64_t word) { hash = (hash ^ word) * 1099511628211ull; };
      if (hasBorder) {
        for (int side = 0; side < 4; ++side) mix(std::bit_cast<uint64_t>(d[kBorderWidths + side] + 0.0));
        const auto* colors = core->table->floats(slot) + kBorderColors;
        for (int c = 0; c < 16; ++c) mix(std::bit_cast<uint32_t>(colors[c] + 0.0f));
        mix((i[kPaintBits] >> kPaintBorderStyleShift) & kPaintBorderStyleMask);
      }
      if (fillInsets) for (const double inset : *fillInsets) mix(std::bit_cast<uint64_t>(inset + 0.0));
      node.background_revision = hash | (uint64_t{1} << 63);
    } else {
      node.background_revision = 1 + 2 * static_cast<uint64_t>(core->cold[slot].localPaintRevision)
          + core->active->device.dark;
    }
  }
  walk.visit(walk.user, &node);
  const int first = i[kFirstChild];
  if (first < 0 || (walk.drawnScopes && layersDrawsContent(core, node.node))) return;
  const auto sight = walk.skip ? layersSight(core, slot, around) : around;
  const auto visitChild = [&](int child) {
    if (walk.skip && walk.skip(walk.user, child, sight)) return;
    if (!walk.same || !walk.same(walk.user, child, slot)) visitNode(core, child, slot, walk, sight);
  };
  const auto nextSibling = [core](int child) {
    return core->table->integers(child)[kNextSibling];
  };
  const auto zIndex = [core](int child) { return core->table->doubles(child)[kZIndex]; };
  for (int child = first; child >= 0; child = nextSibling(child)) {
    const int next = nextSibling(child);
    if (next < 0 || zIndex(child) <= zIndex(next)) continue;
    std::vector<int> siblings;
    for (int sibling = first; sibling >= 0; sibling = nextSibling(sibling))
      siblings.push_back(sibling);
    std::stable_sort(siblings.begin(), siblings.end(),
        [&](int a, int b) { return zIndex(a) < zIndex(b); });
    for (const int sibling : siblings) visitChild(sibling);
    return;
  }
  for (int child = first; child >= 0; child = nextSibling(child)) visitChild(child);
}
}

extern "C" peach_status peach_mount_frame(peach_core* core, peach_surface surface, double time) {
  const SurfaceScope scope(core, surface);
  if (!scope || !std::isfinite(time)) return PEACH_E_INVALID;
  return advance(core, time);
}

extern "C" peach_status peach_mount_next_frame(peach_core* core, peach_surface surface, double time, double* out) {
  const SurfaceScope scope(core, surface);
  if (!scope || !std::isfinite(time) || !out) return PEACH_E_INVALID;
  *out = core->active->input->next_frame(time);
  if (const double selection = textSelectionNextFrame(core); std::isfinite(selection))
    *out = std::fmin(*out, selection);
  if (std::isfinite(core->active->cssWheelDeadline)) *out = std::fmin(*out, core->active->cssWheelDeadline);
  for (const auto& press : core->active->cssPressPending)
    if (std::isfinite(press.releaseAt)) *out = std::fmin(*out, press.releaseAt);
  if (imagesAnimating(core) || textHasFades(core)) *out = time;
  if (valuesNextFrame(core)) *out = time;
#ifndef PEACH_NO_CSS_CASCADE
  if (cssStyleAnimating(core)) *out = time;
#endif
  if (listsPending(core) || core->active->commitLayoutPending || core->active->leafLayoutPending) *out = time;
#ifndef PEACH_STANDALONE_WASM_LISTS
  *out = std::fmin(*out, listNextTrim(core));
#endif
  if (painterViewTransitionActive(core)) *out = time;
  return PEACH_OK;
}

std::string peach_core_impl::unsettled(peach_core* core, peach_surface surface, bool images) {
  const SurfaceScope scope(core, surface);
  if (!scope) return "the first screen";
  const double time = core->active->time;
  std::string left;
  const auto add = [&](std::string_view name) {
    if (!left.empty()) left += ", ";
    left += name;
  };
  if (core->active->commitLayoutPending || core->active->leafLayoutPending || listsPending(core)) add("layout");
  if (std::isfinite(core->active->input->next_frame(time)) || std::isfinite(core->active->cssWheelDeadline))
    add("a touch or scroll");
#ifndef PEACH_NO_CSS_CASCADE
  if (const char* moving = cssStyleEnding(core->active->cssStyle, time)) add(moving);
#endif
  if (valuesEnding(core)) add("an animated value");
  if (painterViewTransitionActive(core)) add("a view transition");
  if (imagesAnimating(core) || textHasFades(core)) add("a fade");
  if (!images) return left;
  const auto& device = core->active->device;
  for (int slot = 0; slot < int(core->table->capacity()); ++slot) {
    if (!live(core, slot) || !surfaceOwns(core, slot)) continue;
    const auto* image = peach::resources::loading(*core->resources, slot);
    peach_rect box{};
    if (!image || peach_node_bounding_client_rect(core, core->table->handle(slot), &box) != PEACH_OK ||
        box.x >= device.width || box.y >= device.height || box.x + box.width <= 0 || box.y + box.height <= 0) continue;
    add("the image " + image->url.substr(0, 200));
  }
  return left;
}

peach_status peach_core_impl::readMount(peach_core* core, peach_surface surface,
    peach_mount_visit visit, void* user, bool drawnScopes, bool hit, MountSame same, MountSkip skip) {
  const SurfaceScope scope(core, surface);
  if (!scope || !visit) return PEACH_E_INVALID;
  if (core->active->transaction) return PEACH_E_STATE;
  settleLayout(core);
  if (core->active->root)
    visitNode(core, slotOf(core, core->active->root), -1, {visit, user, drawnScopes, hit, same, skip},
        peach_damage::kFullDamage);
  return PEACH_OK;
}

extern "C" peach_status peach_mount_read(peach_core* core, peach_surface surface,
                                         peach_mount_visit visit, void* user) {
  return readMount(core, surface, visit, user, false, true);
}

std::optional<peach_core_scene::ControlPlacement> peach::measureControl(
    peach_core* core, peach_surface surface, peach_node node, peach_node dialog) {
  const SurfaceScope scope(core, surface);
  if (!scope || !live(core, surfaceSlot(core, node))) return std::nullopt;
  settleLayout(core);
  return peach_core_scene::controlPlacement(node, core->active->root, dialog);
}

std::array<double, 4> peach::controlInsets(peach_core* core, peach_surface surface, peach_node node) {
  std::array<double, 4> insets{};
  const SurfaceScope scope(core, surface);
  if (!scope) return insets;
  settleLayout(core);
  const int slot = surfaceSlot(core, node);
  if (live(core, slot) && peach_layout::holdsNode(slot)) peach_layout::contentInsets(slot, insets.data(), nullptr);
  return insets;
}

std::vector<peach::ControlCover> peach::controlCovers(peach_core* core, peach_surface surface, peach_node node,
    peach_node dialog, const peach_rect& clip, std::span<const peach_node> elsewhere) {
  std::vector<ControlCover> covers;
  const SurfaceScope scope(core, surface);
  if (!scope) return covers;
  const auto root = core->active->root;
  const int top = slotOf(core, dialog ? dialog : root);
  double shared = 1;
  const auto collect = [&](const auto& self, int slot) -> void {
    const auto* i = core->table->integers(slot);
    const auto handle = core->table->handle(slot);
    if (i[kPaintKind] == kKindSkip || !(core->table->doubles(slot)[kOpacity] > 0) ||
        peach_style_store::visualDisplay(slot) == PEACH_ENUM_display_none ||
        std::find(elsewhere.begin(), elsewhere.end(), handle) != elsewhere.end()) return;
    // an image, a gradient and a blurred backdrop hide what is under them
    const bool solid = core->table->slot(slot).kind == PEACH_NODE_IMAGE || (i[kPaintBits] & kPaintGradient) ||
        peach_paint::cssHasBackdropFilter(slot);
    if (solid || (i[kPaintBits] & kPaintFill) || (i[kFlags] & kOverflowClip)) {
      const auto place = peach_core_scene::controlPlacement(handle, root).value_or(peach_core_scene::ControlPlacement{});
      const bool meets = place.clip.x < clip.x + clip.width && place.clip.x + place.clip.width > clip.x &&
          place.clip.y < clip.y + clip.height && place.clip.y + place.clip.height > clip.y;
      if (!meets && (i[kFlags] & kOverflowClip)) return;
      std::array<float, 4> color{0, 0, 0, solid ? 1.f : 0.f};
      if (!solid && (i[kPaintBits] & kPaintFill)) std::copy_n(core->table->floats(slot) + kFill, 4, color.begin());
      color[3] = std::min(1.f, float(color[3] * place.opacity / shared));
      if (meets && color[3] > 0) {
        ControlCover cover{place.clip, {}, color, !solid && color[3] < 1};
        if (place.clip.width == place.frame.width && place.clip.height == place.frame.height)
          std::copy_n(readNode(core, slot, -1, false).corner_radii, 4, cover.radii.begin());
        covers.push_back(cover);
      }
    }
    for (const int child : std::vector(peach_paint::paintOrder(slot))) self(self, child);
  };
  for (int at = slotOf(core, node); at >= 0 && at != top;) {
    if (std::find(elsewhere.begin(), elsewhere.end(), core->table->handle(at)) != elsewhere.end()) break;
    const int parent = layerParent(core, at);
    if (parent < 0) break;
    const auto siblings = peach_paint::paintOrder(parent);
    const auto self = std::find(siblings.begin(), siblings.end(), at);
    if (self != siblings.end() && self + 1 != siblings.end()) {
      // the control already fades with the ancestors it shares with what covers it
      shared = 1;
      for (int up = parent; up >= 0; up = core->table->integers(up)[kParent]) shared *= core->table->doubles(up)[kOpacity];
      for (auto next = self + 1; next != siblings.end(); ++next) collect(collect, *next);
    }
    at = parent;
  }
  return covers;
}

extern "C" peach_node peach_mount_scroll_at(peach_core* core, peach_surface surface, double x, double y,
    uint32_t horizontal, double* offset, double* viewport, double* extent) {
  return scrollAt(core, surface, PEACH_NODE_NONE, x, y, horizontal, offset, viewport, extent);
}

peach_node peach_core_impl::scrollAt(peach_core* core, peach_surface surface, peach_node subtree,
    double x, double y, uint32_t horizontal, double* offset, double* viewport, double* extent) {
  if (!core || !offset || !viewport || !extent) return PEACH_NODE_NONE;
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_NODE_NONE;
  const auto hit = peach_mount_hit_test_in_root(core, surface, subtree, x, y);
  const int root = subtree ? slotOf(core, subtree) : -1;
  for (int slot = slotOf(core, hit); slot >= 0; slot = slot == root ? -1 : core->table->integers(slot)[kParent]) {
    if (!(userScroll(core, slot, true).axes & (horizontal ? 1 : 2))) continue;
    const auto* geometry = core->table->doubles(slot);
    *viewport = geometry[horizontal ? kWidth : kHeight];
    *extent = scrollContentExtent(core, slot, horizontal);
    if (*extent <= *viewport) continue;
    *offset = geometry[horizontal ? kScrollX : kScrollY];
    return core->table->handle(slot);
  }
  return PEACH_NODE_NONE;
}

extern "C" uint32_t peach_mount_app_region_at(peach_core* core, peach_surface surface, double x, double y) {
  const SurfaceScope scope(core, surface);
  if (!scope) return PEACH_ENUM_appRegion_none;
  const auto hit = peach_mount_hit_test(core, surface, x, y);
  for (int slot = slotOf(core, hit); slot >= 0; slot = core->table->integers(slot)[kParent]) {
    const auto region = visualStyleRecord(core->visualStyles, core, slot).appRegion;
    if (region != PEACH_ENUM_appRegion_none) return region;
  }
  return PEACH_ENUM_appRegion_none;
}

extern "C" peach_node peach_mount_tracked_vertical_scroll(peach_core* core, peach_surface surface,
                                                            double* offset, double* range) {
  const SurfaceScope scope(core, surface);
  if (!scope || !offset || !range) return PEACH_NODE_NONE;
  const auto& input = *core->active->input;
  const int slot = input.tracked_scroll();
  if (slot < 0 || core->table->slot(slot).kind != PEACH_NODE_SCROLL || input.props(slot).horizontal)
    return PEACH_NODE_NONE;
  const auto bounds = input.scroll_range(slot, false);
  *range = bounds.max - bounds.min;
  *offset = std::clamp(core->table->doubles(slot)[kScrollY], bounds.min, bounds.max) - bounds.min;
  return core->table->handle(slot);
}

int peach_core_impl::layerParent(peach_core* core, int slot) {
  if (const int host = peach_paint::cssPaintParent(slot); host >= 0) return host;
  return textMountParent(core, slot);
}

extern "C" peach_status peach_layers_node(peach_core* core, uint32_t layer, peach_mount_node* out) {
  if (!core || !out || layer < 2 || layer % 2 || (layer - 2) / 2 >= uint32_t(capacity(core)) || !live(core, int((layer - 2) / 2))) return PEACH_E_STALE_HANDLE;
  const int slot = int((layer - 2) / 2);
  const SurfaceScope scope(core, core->table->slot(slot).surface);
  settleLayout(core);
  const int parent = layerParent(core, slot);
  const int mountParent = parent >= 0 && core->table->handle(parent) == core->active->container ? -1 : parent;
  *out = readNode(core, slot, mountParent, true);
  const auto p = peach_paint::projectedPlacement(slot);
  out->frame.x += p.x;
  out->frame.y += p.y;
  return PEACH_OK;
}

extern "C" peach_status peach_mount_measure_layout(peach_core* core, peach_node node,
                                                   peach_node ancestor, peach_rect* out) {
  if (!out) return PEACH_E_INVALID;
  if (node == ancestor) {
    const SurfaceScope scope(core, node);
    if (!scope) return PEACH_E_STALE_HANDLE;
    settleLayout(core);
    const int slot = slotOf(core, node);
    if (slot < 0 || !live(core, slot)) return PEACH_E_STALE_HANDLE;
    const auto* dimensions = core->table->doubles(slot);
    *out = {0, 0, dimensions[kWidth], dimensions[kHeight]};
    return PEACH_OK;
  }
  if (const SurfaceScope scope(core, node); scope) settleLayout(core);
  peach_mount_node item;
  if (peach_layers_node(core, peach_layers_id(node), &item) != PEACH_OK || item.node != node)
    return PEACH_E_STALE_HANDLE;
  peach_rect frame{0, 0, item.frame.width, item.frame.height};
  while (node != ancestor) {
    frame.x += item.frame.x;
    frame.y += item.frame.y;
    node = item.parent;
    if (!node || peach_layers_node(core, peach_layers_id(node), &item) != PEACH_OK || item.node != node)
      return PEACH_E_INVALID;
  }
  *out = frame;
  return PEACH_OK;
}

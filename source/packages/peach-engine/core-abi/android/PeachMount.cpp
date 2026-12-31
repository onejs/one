#include "../peach_core_accessibility.h"
#include "../peach_core_layers.h"
#include "../peach_core_list.h"
#include "../peach_core_mount.h"
#include "../peach_core_vector.h"
#include "../closure/android-text.h"
#include "../accessibility/accessibility.h"
#include "../core/core.h"
#include "../core/css.h"
#include "../mount/stream.h"
#include "../style/outline_style.h"
#include "../style/shadow_style.h"
#include "../style/visual_style.h"
#include "../text/text_record.h"
#include "../../native/composite/layer_types.h"
#include "../../native/core/resources.h"
#include "../../native/core/vector/picture.h"
#include "../paint/svg_images.h"
#include "../../native/core/style/gradient_style.h"
#include "../../native/core/style/visual_style.h"
#include "../../native/paint/border_image.h"
#include "../../native/paint/css_mask.h"
#include "../../native/paint/damage.h"
#include "../../native/paint/walk_order.h"
#include "../../native/scene_table.h"
#include "PeachBitmap.h"
#include "peach_core_closure_fields.h"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <jni.h>
#include <mutex>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <unordered_set>
#include <vector>

extern "C" {
int peach_scene_paint_extent(int slot, double x, double y, double w, double h, int skipPortalViews, int subtree);
double* peach_scene_paint_extent_out();
}

namespace {
constexpr jint kMountUnchanged = -1;
// only nodes whose published record changed reached java
constexpr jint kMountPartial = -2;
// how many elements out of sight one publish makes views for, so a scroll finds them ready and no
// frame is late for them
constexpr uint32_t kViewsAhead = 32;
using MountState = std::array<jlong, 9>;
using MountRecord = std::array<uint64_t, 57>;

// what java last received for each node, so an unchanged node costs no jni call
struct Published {
  struct Entry {
    MountRecord record{};
    uint32_t pass = 0;
    // what a pass reads again below the node: nothing it was not told of, its children, or everything
    enum Reads { Told, Children, All } reads = Told;
    // the parent it was read under, and its own children as the last pass and this one place them
    jlong parent = 0;
    std::vector<jlong> children, placed;
    // an elided layout-only box holds no android view; its children mount under host with dp offset
    bool elided = false;
    bool hidden = false;
    bool childOutside = false;
    jlong host = 0;
    double offsetX = 0, offsetY = 0, width = 0, height = 0;
    // the views it holds, or gives its host when elided, and where it stands among its parent's
    jint views = 0, index = 0;
    // an elided box's first place among its host's views, at the last pass (-1 for none) and at this one
    jint stood = 0, stands = 0;
    // next view in the old order, or -1 once the order changed
    jint next = 0;
    void read(Reads below, jint before = 0, jint now = 0) {
      reads = below;
      childOutside = false;
      stood = before;
      stands = now;
      views = 0;
      next = 0;
    }
  };
  // entry 0 holds the roots
  std::unordered_map<jlong, Entry> nodes;
  // puts a node next under its parent, and its views next in the host they stand in
  void add(jlong handle, Entry& entry, Entry& parent, const Entry& host, jint views) {
    entry.pass = pass;
    entry.index = host.views - parent.stands;
    parent.placed.push_back(handle);
    for (auto* holder = &parent;; holder = &nodes.at(holder->parent)) {
      holder->views += views;
      if (!holder->elided) return;
    }
  }
  std::vector<jlong> visited;
  std::unordered_set<jlong> pinned, pinnedAncestors, statefulAncestors, directParents;
  jlong core = 0;
  uint64_t pinnedAncestorsGen = ~uint64_t(0), userScrollKey = ~uint64_t(0);
  uint32_t pass = 0;
  // elements out of sight still wait for their views
  bool waiting = false;
};

struct MaskCacheKey {
  jlong handle;
  jlong node;
  bool operator==(const MaskCacheKey&) const = default;
};
struct MaskCacheKeyHash {
  size_t operator()(const MaskCacheKey& key) const noexcept {
    return std::hash<jlong>{}(key.handle) ^ (std::hash<jlong>{}(key.node) * 1099511628211ull);
  }
};
std::mutex maskRasterMutex;
std::unordered_map<MaskCacheKey, peach_paint::CssMaskRaster, MaskCacheKeyHash> maskRasterCache;

template <typename Value>
bool displays(peach_core* core, int slot, Value value) {
  const auto& layout = core->cold[slot].layout();
  const auto display = peach_core_style::k_display;
  return layout.unit[display] && layout.value[display] == value;
}

// it has no view, and its children go in the one around it
bool displaysContents(peach_core* core, int slot) {
  return displays(core, slot, PEACH_ENUM_display_contents);
}

struct Mount {
  JNIEnv* env;
  jobject view;
  jmethodID node, leave;
  peach_core* core;
  bool accessibility;
  bool drawnScopes;
  Published& published;
  bool partial;
  // java reads more than the record for these nodes, and places their children by call order
  const std::unordered_set<jlong>& forced;
  jfloatArray imageRects = nullptr;
  uint32_t ahead = 0;
  // the elements above those out of sight that still wait for their views
  std::vector<int> waiting;

  // the slot of the element whose view holds another's, given its parent's
  int viewParent(int parent) const {
    while (parent >= 0 && displaysContents(core, parent))
      parent = core->table->integers(parent)[peach_scene::kParent];
    return parent;
  }
  jlong key(int slot) const {
    if (slot < 0) return 0;
    const auto handle = core->table->handle(slot);
    return handle == core->active->container ? 0 : static_cast<jlong>(handle);
  }

  int placeParent(int slot, int parent, peach_rect& frame) const {
    const auto projection = peach_paint::cssPaintProjection(slot);
    if (projection.containing < 0 || parent < 0) return parent;
    int host = parent;
    for (int at = parent; at >= 0 && at != projection.containing && at != projection.host;) {
      const auto* i = core->table->integers(at);
      at = viewParent(i[peach_scene::kParent]);
      if (i[peach_scene::kFlags] & peach_scene::kOverflowClip) host = at;
    }
    if (host == parent) return parent;
    // a partial publish still has to visit the path to this view. keeping its
    // dom parent's subtree in place would drop the view from its actual host.
    for (int at = parent; at != host; at = viewParent(core->table->integers(at)[peach_scene::kParent]))
      published.nodes.at(key(at)).childOutside = true;
    const auto placement = peach_paint::projectedPlacement(slot, {host, projection.containing});
    frame.x += placement.x;
    frame.y += placement.y;
    return host;
  }

  // only skip a gap if java has already detached those rows. a live sibling can still
  // move later in the walk, shifting any view we skipped ahead of it.
  bool keeps(Published::Entry& holder, jint at, jint views) const {
    auto& next = holder.next;
    if (next < 0) return false;
    while (next < at && size_t(next) < holder.children.size()) {
      const auto handle = holder.children[next];
      const auto& child = published.nodes.at(handle);
      if (child.elided || child.index != next || (child.pass && peach_core_impl::slotOf(core, handle) >= 0)) break;
      ++next;
    }
    if (next != at) {
      next = -1;
      return false;
    }
    next += views;
    return true;
  }

  // java lets go of the view of an element left out before it places its siblings. one with no view of its
  // own has its children's in the one around it
  void leaveOut(int slot) {
    const auto handle = key(slot);
    const auto entry = published.nodes.find(handle);
    const bool known = entry != published.nodes.end();
    if (displaysContents(core, slot) || (known && entry->second.elided)) {
      for (int child = core->table->integers(slot)[peach_scene::kFirstChild]; child >= 0;
           child = core->table->integers(child)[peach_scene::kNextSibling])
        leaveOut(child);
      return;
    }
    if (known && !env->ExceptionCheck()) {
      entry->second.pass = 0;
      env->CallVoidMethod(view, leave, handle);
    }
  }
};
constexpr size_t kParentField = 0;

int changesOf(const Mount& mount, int slot) {
  const auto& changes = mount.core->active->mountChanges;
  return size_t(slot) < changes.size() ? changes[slot] : 0;
}

// a layout-only box that needs a view all the same
bool needsView(const Mount& mount, int slot, jlong handle, jlong parentKey) {
  const auto& cold = mount.core->cold[slot];
  const auto& published = mount.published;
  return cold.listRow || cold.hasTransform || cold.hasMotions() || published.pinned.contains(handle) ||
      published.pinnedAncestors.contains(handle) || published.directParents.contains(parentKey);
}

// no change was reported in the subtree, and java holds its views in this place
bool same(void* user, int slot, int parent) {
  auto& mount = *static_cast<Mount*>(user);
  if (!mount.partial || mount.drawnScopes || changesOf(mount, slot)) return false;
  const auto handle = mount.key(slot);
  const auto parentKey = mount.key(mount.viewParent(parent));
  auto& published = mount.published;
  const auto found = published.nodes.find(handle), parentFound = published.nodes.find(parentKey);
  if (found == published.nodes.end() || parentFound == published.nodes.end()) return false;
  auto& entry = found->second;
  auto& above = parentFound->second;
  if (entry.childOutside || entry.parent != parentKey || above.pass != published.pass || above.reads != Published::Entry::Told ||
      (entry.elided && (mount.accessibility || needsView(mount, slot, handle, parentKey)))) return false;
  auto& holder = above.elided ? published.nodes.at(above.host) : above;
  const jint views = entry.elided ? entry.views : 1;
  if (views && !mount.keeps(holder, above.stood + entry.index, views)) return false;
  published.add(handle, entry, above, holder, views);
  return true;
}

bool skip(void* user, int slot, const peach_damage::Damage& sight) {
  auto& mount = *static_cast<Mount*>(user);
  const int parent = mount.core->table->integers(slot)[peach_scene::kParent];
  // a text's spans are read with it, and nothing tells how far they are
  if (parent >= 0 && mount.core->table->slot(parent).kind == PEACH_NODE_TEXT) return false;
  const jlong handle = mount.key(slot);
  if (parent >= 0 && (displays(mount.core, slot, PEACH_ENUM_display_none) || mount.core->cold[slot].hiddenByParent) &&
      !mount.published.pinned.contains(handle) && !mount.published.statefulAncestors.contains(handle) &&
      !mount.forced.contains(handle) && !mount.published.directParents.contains(mount.key(mount.viewParent(parent)))) {
    mount.leaveOut(slot);
    return true;
  }
  if (!peach_core_impl::layersNodeFar(mount.core, slot)) {
    if (displaysContents(mount.core, slot) || mount.published.nodes.contains(handle) ||
        peach_core_impl::layersInSight(mount.core, slot, sight)) return false;
    if (mount.ahead < kViewsAhead) {
      ++mount.ahead;
      return false;
    }
    if (mount.waiting.empty() || mount.waiting.back() != parent) mount.waiting.push_back(parent);
  }
  mount.leaveOut(slot);
  return true;
}

template <typename Channel>
jint color(const Channel rgba[4]) {
  const auto channel = [](double value) {
    return static_cast<uint32_t>(std::lround(std::clamp(value, 0., 1.) * 255));
  };
  return static_cast<jint>(channel(rgba[3]) << 24 | channel(rgba[0]) << 16 |
                           channel(rgba[1]) << 8 | channel(rgba[2]));
}

void visit(void* user, const peach_mount_node* node) {
  auto& mount = *static_cast<Mount*>(user);
  auto* env = mount.env;
  if (env->ExceptionCheck()) return;
  const int slot = peach_core_impl::slotOf(mount.core, node->node);
  if (displaysContents(mount.core, slot)) return;
  auto frame = node->frame;
  const int domParent = node->parent ? peach_core_impl::slotOf(mount.core, node->parent) : -1;
  const int viewParent = mount.viewParent(domParent);
  const int parent = mount.placeParent(slot, viewParent, frame);
  const auto interfaceStyle = parent == viewParent ? node->interface_style :
      peach_core_impl::mountInterfaceStyle(mount.core, slot, parent);
  const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  bool hidden = mount.core->cold[slot].hiddenByParent ||
      displays(mount.core, slot, PEACH_ENUM_display_none) ||
      (!ownVisible && (node->kind == PEACH_NODE_IMAGE || node->kind == PEACH_NODE_VECTOR));
  const int cssAxis = node->kind == PEACH_NODE_SCROLL ? -1 : peach_core_impl::hostedCssScrollAxis(mount.core, slot);
  const auto kind = cssAxis >= 0 ? PEACH_NODE_SCROLL : node->kind;
  const bool horizontal = cssAxis >= 0 ? cssAxis == 0
      : node->kind == PEACH_NODE_SCROLL && mount.core->active->input->props(slot).horizontal;
  // bits PeachMount.java names CSS_SCROLL*
  jint cssScroll = cssAxis >= 0;
  if (cssScroll) {
    const auto presentation = peach_core_impl::cssStyleScrollPresentation(mount.core, slot);
    cssScroll |= (cssAxis == 2) << 1 | !presentation.showsIndicators << 2 |
        (~presentation.bounceAxes & 3) << 3 | (~presentation.chainAxes & 3) << 5;
  }
  const bool drawn = mount.drawnScopes && peach_core_impl::layersDrawsContent(mount.core, node->node);
  peach_core_impl::ImageDraw image;
  if (node->kind == PEACH_NODE_IMAGE) peach_core_impl::imageDraw(mount.core, slot, image);
  peach_accessibility_record semantic{};
  if (mount.accessibility) peach_accessibility_read(mount.core, node->node, &semantic);
  if (semantic.role || semantic.label.len || semantic.action_count)
    semantic.flags |= PEACH_ACCESSIBILITY_ELEMENT;
  // an element written as text runs alone is one node, and its runs none
  if (mount.accessibility && peach_core_impl::accessibilityTextRuns(mount.core, slot))
    semantic.flags |= PEACH_ACCESSIBILITY_ELEMENT;
  else if (const int element = mount.core->table->integers(slot)[peach_scene::kParent];
      mount.accessibility && node->kind == PEACH_NODE_TEXT && element >= 0 &&
      peach_core_impl::accessibilityTextRuns(mount.core, element))
    semantic.flags |= PEACH_ACCESSIBILITY_EXCLUDED;
  const double x = frame.x + peach_core_impl::hostedCssScrollOrigin(mount.core, parent);
  const double scrollX = node->scroll_x + peach_core_impl::hostedCssScrollOrigin(mount.core, slot);
  const auto weight = node->font_weight > 0 ? static_cast<jint>(node->font_weight) : 400;
  const jlong inlineRevision = node->kind == PEACH_NODE_TEXT
      ? peach_core_impl::painterAndroidTextRevision(mount.core, node->node) : 0;
  const auto& outline = peach_core_impl::outlineStyleRecord(mount.core->outlineStyles, mount.core, slot);
  const auto outlineColor = ownVisible && outline.width > 0 ? color(outline.color) : 0;
  // a scroller's own children may be left out, and its views cannot tell how far it scrolls then
  const bool extends = drawn || kind == PEACH_NODE_SCROLL;
  const double contentWidth = extends ? peach_core_impl::scrollContentExtent(mount.core, slot, true) : 0.;
  const double contentHeight = extends ? peach_core_impl::scrollContentExtent(mount.core, slot, false) : 0.;
  const auto handle = static_cast<jlong>(node->node);
  const auto rawParentKey = mount.key(parent);
  auto& published = mount.published;
  auto& nodes = published.nodes;
  auto& entry = nodes[handle];
  // a parent always visits before its children: an elided parent passes its host and dp offset down
  auto& above = nodes.at(rawParentKey);
  if (above.elided && above.hidden) hidden = true;
  const jlong parentKey = above.elided ? above.host : rawParentKey;
  const double effX = above.elided ? x + above.offsetX : x;
  const double effY = above.elided ? frame.y + above.offsetY : frame.y;
  const bool hasRadii = std::any_of(node->corner_radii, node->corner_radii + 4,
      [](double radius) { return radius > 0; });
  const bool maskDrawnInTexture = drawn && peach_paint::nodeFacts(slot).gradientMask;
  const jint bgColor = maskDrawnInTexture ? 0 : color(node->background);
  const uint64_t backgroundRevision = maskDrawnInTexture ? 0 : node->background_revision;
  // once a box owns a real view, keep it real so press/animation settles never reparent children or
  // force a full-tree republish; never elide ancestors of stateful views (inputs, scrolls, webviews, etc.)
  const bool alreadyReal = entry.pass != 0 && !entry.elided;
  const bool elides = !alreadyReal && !mount.accessibility && kind == PEACH_NODE_BOX &&
      rawParentKey != 0 && !drawn && !node->clips &&
      node->opacity == 1.0 && bgColor == 0 && backgroundRevision == 0 &&
      !node->transform && !hasRadii && !(outline.width > 0 && outlineColor != 0) &&
      interfaceStyle == 0 && scrollX == 0 && node->scroll_y == 0 &&
      !needsView(mount, slot, handle, rawParentKey);
  auto& holder = above.elided ? nodes.at(parentKey) : above;
  using Entry = Published::Entry;
  const int changes = changesOf(mount, slot);
  // the place of its first view among the holder's at the last pass, -1 for one that stood elsewhere
  const jint stood = entry.pass != 0 && entry.parent == rawParentKey && above.stood >= 0
      ? above.stood + entry.index : -1;
  entry.parent = rawParentKey;
  if (elides) {
    const bool moved = stood < 0 || entry.host != parentKey || entry.hidden != hidden ||
        entry.offsetX != effX || entry.offsetY != effY;
    entry.elided = true;
    entry.hidden = hidden;
    entry.host = parentKey;
    entry.offsetX = effX;
    entry.offsetY = effY;
    entry.width = frame.width;
    entry.height = frame.height;
    entry.read(above.reads == Entry::All || (changes & peach_core_impl::kMountSubtree) ? Entry::All
        : moved || mount.forced.contains(parentKey) ? Entry::Children : Entry::Told, stood, holder.views);
    published.add(handle, entry, above, holder, 0);
    published.visited.push_back(handle);
    return;
  }
  uint64_t textRevision = 0, textPaintRevision = 0, vectorRevision = 0;
  if (node->kind == PEACH_NODE_TEXT && !inlineRevision) {
    const peach_text_record* text;
    if (peach_text_record_read(mount.core, node->node, &text) == PEACH_OK) {
      textRevision = text->revision;
      textPaintRevision = text->paint_revision;
    }
  } else if (node->kind == PEACH_NODE_VECTOR) {
    const uint8_t* bytes;
    size_t length;
    peach_vector_read(mount.core, node->node, &bytes, &length, &vectorRevision);
  }
  MountRecord record;
  size_t field = 0;
  const auto put = [&](auto value) {
    if constexpr (std::is_floating_point_v<decltype(value)>)
      record[field++] = std::bit_cast<uint64_t>(static_cast<double>(value));
    else
      record[field++] = static_cast<uint64_t>(value);
  };
  put(parentKey); put(kind); put(horizontal); put(cssScroll); put(semantic.flags);
  put(interfaceStyle); put(effX); put(effY); put(frame.width); put(frame.height);
  put(node->opacity);
  // what a faded box and its children paint, in its own space
  std::array<jfloat, 4> ink{};
  const bool inked = node->opacity > 0 && node->opacity < 1 &&
      peach_scene_paint_extent(slot, 0, 0, frame.width, frame.height, 0, 3);
  if (inked) std::copy_n(peach_scene_paint_extent_out(), 4, ink.begin());
  for (auto pair : std::bit_cast<std::array<uint64_t, 2>>(ink)) put(pair);
  put(bgColor); put(color(node->color)); put(node->font_size);
  put(weight);
  const bool clipChanged = entry.record[field] != node->clips;
  put(node->clips); put(image.image); put(image.pixelated); put(image.repeat);
  std::array<jfloat, 8> rects{};
  if (image.image) {
    const auto& place = image.place;
    const auto& clip = image.clip;
    // insets from the snapped view edges, so an image without padding fills every pixel
    rects = {float(place.x), float(place.y), float(place.width), float(place.height),
        float(clip.x), float(clip.y), float(frame.width - clip.x - clip.width),
        float(frame.height - clip.y - clip.height)};
  }
  for (auto pair : std::bit_cast<std::array<uint64_t, 4>>(rects)) put(pair);
  put(node->transform != nullptr);
  for (int i = 0; i < 9; ++i) put(node->transform ? node->transform[i] : 0.);
  put(backgroundRevision); put(node->scroll_shift); put(node->scroll_anchor_threshold);
  put(scrollX); put(node->scroll_y); put(inlineRevision);
  for (int i = 0; i < 4; ++i) put(node->corner_radii[i]);
  put(outline.width); put(outline.offset); put(outlineColor); put(outline.style);
  put(drawn); put(hidden); put(contentWidth); put(contentHeight); put(textRevision); put(textPaintRevision); put(vectorRevision);
  const auto revision = mount.accessibility ? mount.core->cold[slot].accessibilityRevision() : 0;
  const bool accessibilityChanged = mount.accessibility && entry.pass && entry.record[field] != revision;
  put(revision);
  const bool wasElided = entry.elided;
  entry.elided = false;
  const bool changed = entry.pass == 0 || wasElided || entry.record != record;
  const bool inPlace = stood >= 0 && !wasElided && entry.record[kParentField] == record[kParentField] &&
      mount.keeps(holder, stood, 1);
  if (changed) entry.record = record;
  entry.read(wasElided || clipChanged || above.reads == Entry::All || (changes & peach_core_impl::kMountSubtree)
      ? Entry::All : changed || mount.forced.contains(handle) ? Entry::Children : Entry::Told);
  const jint index = holder.views;
  published.add(handle, entry, above, holder, 1);
  published.visited.push_back(handle);
  if (mount.partial && !changed && inPlace && !drawn && !mount.forced.contains(handle) &&
      !(parentKey && mount.forced.contains(parentKey)))
    return;
  if (image.image) {
    if (!mount.imageRects) mount.imageRects = env->NewFloatArray(rects.size());
    if (!mount.imageRects) return;
    env->SetFloatArrayRegion(mount.imageRects, 0, rects.size(), rects.data());
  }
  jfloatArray radii = nullptr;
  if (hasRadii) {
    radii = env->NewFloatArray(4);
    if (!radii) return;
    jfloat values[4];
    std::copy_n(node->corner_radii, 4, values);
    env->SetFloatArrayRegion(radii, 0, 4, values);
  }
  jfloatArray inkArray = nullptr;
  if (inked) {
    inkArray = env->NewFloatArray(4);
    if (!inkArray) {
      if (radii) env->DeleteLocalRef(radii);
      return;
    }
    env->SetFloatArrayRegion(inkArray, 0, 4, ink.data());
  }
  jfloatArray transform = nullptr;
  if (node->transform) {
    transform = env->NewFloatArray(9);
    if (!transform) {
      if (radii) env->DeleteLocalRef(radii);
      if (inkArray) env->DeleteLocalRef(inkArray);
      return;
    }
    jfloat values[9];
    std::copy_n(node->transform, 9, values);
    env->SetFloatArrayRegion(transform, 0, 9, values);
  }
  env->CallVoidMethod(mount.view, mount.node, handle, parentKey, static_cast<jint>(kind),
      static_cast<jboolean>(horizontal), cssScroll,
      static_cast<jint>(semantic.flags), static_cast<jboolean>(accessibilityChanged),
      static_cast<jint>(interfaceStyle),
      effX, effY, frame.width, frame.height, node->opacity, inkArray,
      bgColor, color(node->color), node->font_size, weight,
      static_cast<jboolean>(node->clips != 0), static_cast<jint>(image.image),
      static_cast<jboolean>(image.pixelated), static_cast<jboolean>(image.repeat),
      image.image ? mount.imageRects : nullptr, transform,
      static_cast<jlong>(backgroundRevision), node->scroll_shift, node->scroll_anchor_threshold,
      scrollX, node->scroll_y, inlineRevision, radii, static_cast<jfloat>(outline.width),
      static_cast<jfloat>(outline.offset), outlineColor, static_cast<jint>(outline.style),
      static_cast<jboolean>(drawn), static_cast<jboolean>(hidden), contentWidth, contentHeight, index,
      static_cast<jboolean>(mount.partial));
  if (transform) env->DeleteLocalRef(transform);
  if (inkArray) env->DeleteLocalRef(inkArray);
  if (radii) env->DeleteLocalRef(radii);
}
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachMount_createPublished(JNIEnv*, jclass) {
  return reinterpret_cast<jlong>(new Published());
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachMount_releasePublished(
    JNIEnv*, jclass, jlong published) {
  auto* entry = reinterpret_cast<Published*>(published);
  if (entry && entry->core) {
    std::lock_guard<std::mutex> lock(maskRasterMutex);
    std::erase_if(maskRasterCache, [core = entry->core](const auto& item) { return item.first.handle == core; });
  }
  delete entry;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachMount_scrollNeedsRefill(
    JNIEnv*, jclass, jlong core, jlong handle) {
  return peach_list_scroll_needs_refill(reinterpret_cast<peach_core*>(core), static_cast<peach_node>(handle));
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachMount_elidedBox(
    JNIEnv* env, jclass, jlong publishedHandle, jlong handle, jdoubleArray rect) {
  auto& published = *reinterpret_cast<Published*>(publishedHandle);
  const auto found = published.nodes.find(handle);
  if (found == published.nodes.end() || !found->second.elided) return -1;
  if (rect) {
    const jdouble values[4]{found->second.offsetX, found->second.offsetY,
        found->second.width, found->second.height};
    env->SetDoubleArrayRegion(rect, 0, 4, values);
  }
  return found->second.host;
}

// canDiff says java still holds every view it was last sent. forced lists nodes java must see
// whenever it publishes; propertiesChanged says some of them changed since the last publish.
extern "C" JNIEXPORT jint JNICALL Java_dev_peach_core_PeachMount_publish(
    JNIEnv* env, jobject view, jlong core, jint surface, jboolean accessibility,
    jlongArray publishedState, jboolean canDiff, jboolean propertiesChanged, jlongArray forcedHandles,
    jlongArray pinnedHandles, jlongArray directParentHandles,
    jboolean drawnScopes,
    jlong publishedHandle) {
  auto* instance = reinterpret_cast<peach_core*>(core);
  auto& published = *reinterpret_cast<Published*>(publishedHandle);
  published.core = core;
  const auto loadSet = [&](jlongArray array, std::unordered_set<jlong>& target) -> bool {
    if (!array) return true;
    target.clear();
    const auto count = env->GetArrayLength(array);
    std::vector<jlong> handles(count);
    if (count) env->GetLongArrayRegion(array, 0, count, handles.data());
    if (env->ExceptionCheck()) return false;
    target.insert(handles.begin(), handles.end());
    return true;
  };
  if (!loadSet(pinnedHandles, published.pinned) || !loadSet(directParentHandles, published.directParents))
    return PEACH_E_HOST;
  const auto surfaceId = static_cast<peach_surface>(surface);
  const peach_core_impl::SurfaceScope scope(instance, surfaceId);
  if (!scope) return PEACH_E_INVALID;
  if (instance->active->transaction) return PEACH_E_STATE;
  const bool pendingLayout = instance->active->commitLayoutPending || instance->active->leafLayoutPending;
  const auto& active = *instance->active;
  const bool selectingText = active.selection.anchor.node || active.selection.focus.node
      || !active.selection.ranges.empty() || !active.cssTextPaint.empty();
  const MountState state{std::bit_cast<jlong>(instance->paintGen - active.nativeScrollGeneration),
      std::bit_cast<jlong>(instance->boundsGen - active.nativeScrollGeneration),
      static_cast<jlong>(active.transactionGeneration),
      static_cast<jlong>(peach_core_impl::layersFarRevision(instance)),
      static_cast<jlong>(active.root), static_cast<jlong>(active.container),
      static_cast<jlong>(active.device.dark), static_cast<jlong>(selectingText),
      static_cast<jlong>(active.mountAppearanceGeneration)};
  std::unordered_set<jlong> forced;
  if (forcedHandles) {
    const auto count = env->GetArrayLength(forcedHandles);
    std::vector<jlong> handles(count);
    if (count) env->GetLongArrayRegion(forcedHandles, 0, count, handles.data());
    if (env->ExceptionCheck()) return PEACH_E_HOST;
    forced.insert(handles.begin(), handles.end());
  }
  bool partial = false;
  if (canDiff && !selectingText) {
    MountState previous;
    env->GetLongArrayRegion(publishedState, 0, previous.size(), previous.data());
    if (env->ExceptionCheck()) return PEACH_E_HOST;
    if (state == previous && !propertiesChanged && !pendingLayout && !published.waiting) return kMountUnchanged;
    // the root and the device's scheme reach every view, so they publish the whole tree. a css scheme
    // is in each node's record, and java replaces the views under one that changed
    partial = std::equal(state.begin() + 4, state.end() - 1, previous.begin() + 4);
  }
  static jmethodID node = nullptr;
  static jmethodID removed = nullptr;
  static jmethodID leave = nullptr;
  if (!node) {
    const auto type = env->GetObjectClass(view);
    node = env->GetMethodID(type, "node", "(JJIZIIZIDDDDF[FIIFIZIZZ[F[FJDDDDJ[FFFIIZZDDIZ)V");
    removed = env->GetMethodID(type, "removed", "([J)V");
    leave = env->GetMethodID(type, "leave", "(J)V");
    env->DeleteLocalRef(type);
  }
  if (!node || !removed || !leave) return PEACH_E_HOST;
  if (++published.pass == 0) {
    published.nodes.clear();
    published.pass = 1;
  }
  uint64_t userScrollKey = 0;
  for (const auto& css : active.cssScrolls)
    if (css.userAxes && peach_core_impl::live(instance, css.slot))
      userScrollKey = userScrollKey * 1315423911ull + static_cast<uint64_t>(css.slot + 1);
  if (pinnedHandles || published.pinnedAncestorsGen != active.transactionGeneration ||
      published.userScrollKey != userScrollKey) {
    published.pinnedAncestors.clear();
    published.statefulAncestors.clear();
    const auto pinAncestors = [&](int slot, bool stateful) {
      for (int at = instance->table->integers(slot)[peach_scene::kParent]; at >= 0;
           at = instance->table->integers(at)[peach_scene::kParent]) {
        if (!peach_core_impl::live(instance, at)) break;
        const auto h = static_cast<jlong>(instance->table->handle(at));
        const bool addedPinned = published.pinnedAncestors.insert(h).second;
        const bool addedStateful = stateful && published.statefulAncestors.insert(h).second;
        if (!addedPinned && !addedStateful) break;
      }
    };
    for (const jlong handle : published.pinned)
      if (const int slot = peach_core_impl::slotOf(instance, handle); slot >= 0) pinAncestors(slot, true);
    for (const auto& css : active.cssScrolls)
      if (css.userAxes && peach_core_impl::live(instance, css.slot)) pinAncestors(css.slot, false);
    for (const int slot : active.nativeScrollNodes)
      if (peach_core_impl::live(instance, slot)) pinAncestors(slot, false);
    published.pinnedAncestorsGen = active.transactionGeneration;
    published.userScrollKey = userScrollKey;
  }
  Mount mount{env, view, node, leave, instance, accessibility != JNI_FALSE, drawnScopes != JNI_FALSE,
      published, partial, forced};
  auto& nodes = published.nodes;
  auto& root = nodes[0];
  root.pass = published.pass;
  root.read(Published::Entry::Told);
  published.visited.assign(1, 0);
  for (const jlong handle : forced)
    if (const int slot = peach_core_impl::slotOf(instance, handle); slot >= 0)
      peach_core_impl::mountChanged(instance, slot, peach_core_impl::kMountSelf);
  const auto result =
      peach_core_impl::readMount(instance, surfaceId, visit, &mount, mount.drawnScopes, false, same, skip);
  if (result != PEACH_OK || env->ExceptionCheck()) {
    nodes.clear();
    return result == PEACH_OK ? PEACH_E_HOST : result;
  }
  for (const int slot : active.mountChangedSlots) instance->active->mountChanges[slot] = 0;
  instance->active->mountChangedSlots.clear();
  published.waiting = !mount.waiting.empty();
  for (const int slot : mount.waiting) peach_core_impl::mountChanged(instance, slot, peach_core_impl::kMountSelf);
  std::vector<jlong> gone;
  // a node its parent no longer places is gone with what is still under it
  const auto drop = [&](auto&& self, jlong handle, jlong parent) -> void {
    const auto found = nodes.find(handle);
    if (found == nodes.end() || found->second.pass == published.pass ||
        found->second.parent != parent) return;
    const auto children = std::move(found->second.children);
    if (!found->second.elided) gone.push_back(handle);
    nodes.erase(found);
    for (const jlong child : children) self(self, child, handle);
  };
  for (const jlong handle : published.visited) {
    auto& entry = nodes[handle];
    entry.children.swap(entry.placed);
    if (entry.children != entry.placed)
      for (const jlong child : entry.placed) drop(drop, child, handle);
    entry.placed.clear();
  }
  if (!partial) gone.clear();
  if (!gone.empty()) {
    const auto handles = env->NewLongArray(gone.size());
    if (!handles) return PEACH_E_NO_MEMORY;
    env->SetLongArrayRegion(handles, 0, gone.size(), gone.data());
    env->CallVoidMethod(view, removed, handles);
    env->DeleteLocalRef(handles);
    if (env->ExceptionCheck()) return PEACH_E_HOST;
  }
  if (published.waiting && instance->services.request_frame)
    instance->services.request_frame(instance->services.user, surfaceId);
  env->SetLongArrayRegion(publishedState, 0, state.size(), state.data());
  return partial ? kMountPartial : PEACH_OK;
}

static jobject skImageToBitmap(JNIEnv* env, const sk_sp<SkImage>& image) {
  if (!image || image->width() <= 0 || image->height() <= 0) return nullptr;
  const int width = image->width(), height = image->height();
  static std::mutex jniMutex;
  static jclass bitmapClass = nullptr;
  static jmethodID createMethod = nullptr;
  static jobject argbConfig = nullptr;
  {
    std::lock_guard<std::mutex> lock(jniMutex);
    if (!argbConfig) {
      jclass localBitmap = env->FindClass("android/graphics/Bitmap");
      jclass localConfig = env->FindClass("android/graphics/Bitmap$Config");
      if (!localBitmap || !localConfig) {
        if (localBitmap) env->DeleteLocalRef(localBitmap);
        if (localConfig) env->DeleteLocalRef(localConfig);
        return nullptr;
      }
      jfieldID argbField = env->GetStaticFieldID(localConfig, "ARGB_8888", "Landroid/graphics/Bitmap$Config;");
      jmethodID method = env->GetStaticMethodID(localBitmap, "createBitmap",
          "(IILandroid/graphics/Bitmap$Config;)Landroid/graphics/Bitmap;");
      jobject localArgb = argbField ? env->GetStaticObjectField(localConfig, argbField) : nullptr;
      if (method && localArgb) {
        bitmapClass = static_cast<jclass>(env->NewGlobalRef(localBitmap));
        createMethod = method;
        argbConfig = env->NewGlobalRef(localArgb);
      }
      if (localArgb) env->DeleteLocalRef(localArgb);
      env->DeleteLocalRef(localConfig);
      env->DeleteLocalRef(localBitmap);
      if (!bitmapClass || !createMethod || !argbConfig) return nullptr;
    }
  }
  jobject bitmap = env->CallStaticObjectMethod(bitmapClass, createMethod, width, height, argbConfig);
  if (!bitmap || env->ExceptionCheck()) return nullptr;
  const bool copied = peach::android::withBitmapPixels(env, bitmap, [&](const SkPixmap& pixels) {
    return image->readPixels(nullptr, pixels, 0, 0);
  });
  if (!copied) {
    env->DeleteLocalRef(bitmap);
    return nullptr;
  }
  return bitmap;
}

extern "C" JNIEXPORT jdoubleArray JNICALL Java_dev_peach_core_PeachBackground_read(
    JNIEnv* env, jclass, jlong handle, jlong node) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  const peach_core_impl::SurfaceScope scope(core, static_cast<peach_node>(node));
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot < 0 || !scope) return nullptr;
  std::vector<double> words;
  const bool ownVisible = peach_style_store::visualVisibility(slot) == PEACH_ENUM_visibility_visible;
  const int paintBits = ownVisible ? core->table->integers(slot)[peach_scene::kPaintBits] : 0;
  if (paintBits & peach_scene::kPaintGradient) {
    peach_core_impl::painterBackgroundTextPaint(core, slot, words);
    if (peach_style_store::backgroundHasBorderAreaClip(slot))
      words.insert(words.end(), {double(peach_composite::kPaintBorderAreaMaskItem), 0});
  }
  if (paintBits & peach_scene::kPaintFill) {
    const auto clip = peach_style_store::backgroundClip(slot);
    const bool lines = !peach_style_store::backgroundHasTextClip(slot) &&
        !peach_style_store::backgroundClipsText(clip) &&
        peach_core_impl::painterInlineFillClip(core, slot, words);
    const int fillFlags =
        (peach_style_store::backgroundClipsText(clip) || lines ? peach_composite::kPaintGlyphClipped : 0) |
        (peach_style_store::backgroundClipsBorderArea(clip) ? peach_composite::kPaintBorderAreaClipped : 0);
    const auto insets = !lines && (paintBits & peach_scene::kPaintGradient)
        ? peach_core_impl::layersFillInsets(core, slot) : std::nullopt;
    if (fillFlags || insets)
      words.insert(words.end(), {double(peach_composite::kPaintFillItem | fillFlags), insets ? 4. : 0.});
    if (insets) words.insert(words.end(), insets->begin(), insets->end());
  }
  if (ownVisible) {
    peach_core_impl::painterGradientPaint(core, slot, words);
    const auto* d = core->table->doubles(slot);
    const bool hasBorderImage =
        (paintBits & peach_scene::kPaintBorder) && peach_core_impl::painterBorderImagePaint(core, slot, words);
    if (!hasBorderImage && (paintBits & peach_scene::kPaintBorder) &&
        std::any_of(d + peach_scene::kBorderWidths, d + peach_scene::kBorderWidths + 4, [](double width) { return width > 0; }) &&
        !peach_core_impl::painterInlineBorder(core, slot, words)) {
      const auto* colors = core->table->floats(slot) + peach_scene::kBorderColors;
      words.insert(words.end(), {double(peach_composite::kPaintBorderItem), 21});
      words.insert(words.end(), d + peach_scene::kBorderWidths, d + peach_scene::kBorderWidths + 4);
      words.insert(words.end(), colors, colors + 16);
      words.push_back((paintBits >> peach_scene::kPaintBorderStyleShift) & peach_scene::kPaintBorderStyleMask);
    }
    const auto& boxes = peach_core_impl::shadowStyleBoxes(core->shadowStyles, core, slot);
    for (auto box = boxes.rbegin(); box != boxes.rend(); ++box) {
      const auto* color = core->active->device.dark ? box->dark : box->light;
      words.insert(words.end(), {double(peach_composite::kPaintBoxShadowItem), 9, box->offsetX, box->offsetY,
          box->blur / 2, box->spread, color[0], color[1], color[2], color[3], double(box->inset)});
    }
  }
  const double blur = peach_paint::cssFilterBlur(slot);
  if (blur > 0) words.insert(words.end(), {100.0, 1.0, blur});
  if (ownVisible) peach_paint::appendCssBackdropFilters(slot, 101, words);
  peach_core_impl::painterLayerMasks(core, slot, words);
  if (words.empty()) return nullptr;
  const auto result = env->NewDoubleArray(words.size());
  if (result) env->SetDoubleArrayRegion(result, 0, words.size(), words.data());
  return result;
}

extern "C" JNIEXPORT jobject JNICALL Java_dev_peach_core_PeachBackground_raster(
    JNIEnv* env, jclass, jlong handle, jlong node, jint kind, jfloat density, jintArray outBounds, jobject previous) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  const peach_core_impl::SurfaceScope scope(core, static_cast<peach_node>(node));
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot < 0 || !scope) return nullptr;
  if (kind == 0) {
    const auto image = peach_paint::cssBorderImagePosition(slot);
    if (image == peach_paint::cssBorderImages.end() || image->slot != slot) return nullptr;
    return skImageToBitmap(env, image->image);
  }
  if (kind == 1) {
    std::lock_guard<std::mutex> lock(maskRasterMutex);
    if (maskRasterCache.size() > 32) maskRasterCache.clear();
    auto& raster = maskRasterCache[{handle, node}];
    if (!previous) raster = {};
    const bool changed = peach_paint::rasterCssMask(slot, density, raster);
    if (outBounds && env->GetArrayLength(outBounds) >= 4) {
      jint rect[4] = {raster.pixels.left(), raster.pixels.top(), raster.pixels.width(), raster.pixels.height()};
      env->SetIntArrayRegion(outBounds, 0, 4, rect);
    }
    if (!changed && previous) return previous;
    jobject bitmap = skImageToBitmap(env, raster.image);
    raster.image.reset();
    return bitmap;
  }
  if (kind == 2 || kind == 3) {
    return skImageToBitmap(env, peach_paint::rasterCssBorderArea(slot, density, kind == 3));
  }
  return nullptr;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachVector_revision(JNIEnv*, jclass, jlong handle, jlong node) {
  const uint8_t* bytes = nullptr;
  size_t length = 0;
  uint64_t revision = 0;
  const auto status = peach_vector_read(reinterpret_cast<peach_core*>(handle), node, &bytes, &length, &revision);
  return status == PEACH_OK ? static_cast<jlong>(revision) : -1;
}

extern "C" JNIEXPORT jbyteArray JNICALL Java_dev_peach_core_PeachVector_record(
    JNIEnv* env, jclass, jlong handle, jlong node) {
  const uint8_t* bytes = nullptr;
  size_t length = 0;
  uint64_t revision = 0;
  peach_vector_read(reinterpret_cast<peach_core*>(handle), node, &bytes, &length, &revision);
  const auto record = env->NewByteArray(static_cast<jsize>(length));
  if (record && length)
    env->SetByteArrayRegion(record, 0, static_cast<jsize>(length), reinterpret_cast<const jbyte*>(bytes));
  return record;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachVector_raster(
    JNIEnv* env, jclass, jlong handle, jlong node, jlong previous, jobject bitmap, jfloat density) {
  const uint8_t* bytes = nullptr;
  size_t length = 0;
  uint64_t revision = 0;
  if (peach_vector_read(reinterpret_cast<peach_core*>(handle), node, &bytes, &length, &revision) != PEACH_OK
      || revision == static_cast<uint64_t>(previous)) return previous;

  const bool rendered = peach::android::drawBitmap(env, bitmap, [&](SkCanvas* canvas, SkISize size) {
    canvas->scale(density, density);
    if (length) {
      std::vector<double> words(length / sizeof(double));
      std::memcpy(words.data(), bytes, length);
      peachDrawVector(canvas, words.data(), words.size(), size.width() / density, size.height() / density);
    }
  });
  return rendered ? static_cast<jlong>(revision) : previous;
}

// an svg parsed off the main thread, until imageReady gives it to its resource
extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachVector_decodeSvg(
    JNIEnv* env, jclass, jbyteArray encoded, jstring url) {
  const auto bytes = env->GetByteArrayElements(encoded, nullptr);
  if (!bytes) return 0;
  const char* source = env->GetStringUTFChars(url, nullptr);
  auto svg = source ? peach_core_impl::decodeSvg(reinterpret_cast<const uint8_t*>(bytes),
      env->GetArrayLength(encoded), source) : nullptr;
  if (source) env->ReleaseStringUTFChars(url, source);
  env->ReleaseByteArrayElements(encoded, bytes, JNI_ABORT);
  return svg ? reinterpret_cast<jlong>(new std::shared_ptr(std::move(svg))) : 0;
}

extern "C" JNIEXPORT void JNICALL Java_dev_peach_core_PeachVector_releaseSvg(JNIEnv*, jclass, jlong handle) {
  delete reinterpret_cast<std::shared_ptr<peach_paint::SvgImage>*>(handle);
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachVector_retainSvg(JNIEnv*, jclass, jlong handle) {
  if (!handle) return 0;
  return reinterpret_cast<jlong>(
      new std::shared_ptr<peach_paint::SvgImage>(*reinterpret_cast<std::shared_ptr<peach_paint::SvgImage>*>(handle)));
}

extern "C" JNIEXPORT jintArray JNICALL Java_dev_peach_core_PeachVector_svgSize(JNIEnv* env, jclass, jlong handle) {
  const auto size = (*reinterpret_cast<std::shared_ptr<peach_paint::SvgImage>*>(handle))->size();
  const jint values[2]{static_cast<jint>(size.width()), static_cast<jint>(size.height())};
  const auto result = env->NewIntArray(2);
  if (result) env->SetIntArrayRegion(result, 0, 2, values);
  return result;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachVector_resourceSvg(JNIEnv*, jclass, jlong core, jint image) {
  const auto* resource = peach_core_impl::resourceOf(
      reinterpret_cast<peach_core*>(core), static_cast<peach_resource>(image));
  return resource && resource->svg ? reinterpret_cast<jlong>(new std::shared_ptr(resource->svg)) : 0;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachVector_rasterSvg(
    JNIEnv* env, jclass, jlong handle, jobject bitmap, jfloat width, jfloat height) {
  auto& svg = **reinterpret_cast<std::shared_ptr<peach_paint::SvgImage>*>(handle);
  const auto viewport = width > 0 && height > 0 ? SkSize::Make(width, height) : svg.size();
  const auto picture = svg.picture(viewport);
  if (!picture) return -1;
  const bool drawn = peach::android::drawBitmap(env, bitmap, [&](SkCanvas* canvas, SkISize size) {
    // android rounds the two pixel dimensions independently at fractional densities.
    canvas->scale(size.width() / viewport.width(), size.height() / viewport.height());
    canvas->drawPicture(picture);
  });
  return drawn ? static_cast<jlong>(picture->approximateBytesUsed()) : -1;
}

namespace {
// a css scroller's axis (1 y, 0 x), or -1 when the node scrolls neither way
int scrollAxis(peach_core* core, int slot) {
  const auto* css = slot >= 0 ? peach_core_impl::cssScrollFor(core, slot) : nullptr;
  return !css ? -1 : (css->userAxes & 2) ? 1 : (css->userAxes & 1) ? 0 : -1;
}

// PeachAccessibility's scroll room: 1 forward, 2 backward, 4 a scroller at all
jint scrollRoom(peach_core* core, peach_node node) {
  const peach_core_impl::SurfaceScope scope(core, node);
  const int slot = peach_core_impl::slotOf(core, node);
  const int axis = scope ? scrollAxis(core, slot) : -1;
  if (axis < 0) return 0;
  const auto* d = core->table->doubles(slot);
  const double offset = d[axis ? peach_scene::kScrollY : peach_scene::kScrollX];
  const double end = peach_core_impl::scrollContentExtent(core, slot, axis == 0) - d[2 + axis];
  return 4 | (offset < end - 0.5 ? 1 : 0) | (offset > 0.5 ? 2 : 0);
}
}

extern "C" JNIEXPORT jobject JNICALL Java_dev_peach_core_PeachAccessibility_read(
    JNIEnv* env, jclass, jlong handle, jlong node) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  peach_accessibility_record record{};
  if (peach_accessibility_read(core, node, &record) != PEACH_OK) return nullptr;
  const auto type = env->FindClass("dev/peach/core/PeachAccessibility$Description");
  const auto init = env->GetMethodID(type, "<init>", "(II[[B[F[J[IIZ)V");
  const auto byteArray = env->FindClass("[B");
  const auto fields = env->NewObjectArray(5 + 2 * record.action_count, byteArray, nullptr);
  env->DeleteLocalRef(byteArray);
  if (!fields) {
    env->DeleteLocalRef(type);
    return nullptr;
  }
  const auto put = [&](int index, peach_accessibility_string value) {
    if (!value.len || env->ExceptionCheck()) return;
    const auto bytes = env->NewByteArray(static_cast<jsize>(value.len));
    if (!bytes) return;
    env->SetByteArrayRegion(bytes, 0, static_cast<jsize>(value.len),
        reinterpret_cast<const jbyte*>(value.utf8));
    env->SetObjectArrayElement(fields, index, bytes);
    env->DeleteLocalRef(bytes);
  };
  std::string label;
  const int slot = peach_core_impl::slotOf(core, node);
  if (slot >= 0 && peach_core_impl::accessibilityTextRuns(core, slot)) {
    label.resize(peach_accessibility_text(core, node, nullptr, 0));
    peach_accessibility_text(core, node, label.data(), label.size());
    record.label = {label.data(), label.size()};
  } else if (record.relation_count[PEACH_ACCESSIBILITY_LABELLED_BY] ||
      record.html_label == PEACH_ACCESSIBILITY_HTML_LABELABLE ||
      record.html_label == PEACH_ACCESSIBILITY_HTML_FIELDSET ||
      (!record.label.len && (record.flags & PEACH_ACCESSIBILITY_ELEMENT))) {
    label.resize(peach_accessibility_label(core, node, nullptr, 0));
    peach_accessibility_label(core, node, label.data(), label.size());
    record.label = {label.data(), label.size()};
  }
  std::string hint;
  if (record.relation_count[PEACH_ACCESSIBILITY_DESCRIBED_BY]) {
    hint.resize(peach_accessibility_description(core, node, nullptr, 0));
    peach_accessibility_description(core, node, hint.data(), hint.size());
    record.hint = {hint.data(), hint.size()};
  }
  put(0, record.label);
  put(1, record.hint);
  put(2, record.value);
  put(3, record.identifier);
  put(4, record.semantic_role);
  for (uint32_t i = 0; i < record.action_count; i++) {
    peach_accessibility_action action{};
    if (peach_accessibility_action_read(core, node, i, &action) != PEACH_OK) continue;
    put(5 + 2 * i, action.name);
    put(6 + 2 * i, action.label);
  }
  const auto range = record.has_range ? env->NewFloatArray(3) : nullptr;
  if (range) {
    const jfloat values[] = {static_cast<jfloat>(record.range[0]), static_cast<jfloat>(record.range[1]),
        static_cast<jfloat>(record.range[2])};
    env->SetFloatArrayRegion(range, 0, 3, values);
  }
  const auto labelCount = peach_accessibility_relation(core, node, PEACH_ACCESSIBILITY_LABELLED_BY, nullptr, 0);
  const auto labels = labelCount ? env->NewLongArray(labelCount) : nullptr;
  if (labels) {
    std::vector<peach_node> handles(labelCount);
    peach_accessibility_relation(core, node, PEACH_ACCESSIBILITY_LABELLED_BY, handles.data(), handles.size());
    const std::vector<jlong> labelsAsLongs(handles.begin(), handles.end());
    env->SetLongArrayRegion(labels, 0, labelsAsLongs.size(), labelsAsLongs.data());
  }
  const auto grid = env->NewIntArray(9);
  if (grid) {
    const jint values[] = {record.row_count, record.column_count, static_cast<jint>(record.row_index),
        static_cast<jint>(record.column_index), static_cast<jint>(record.pressed),
        static_cast<jint>(record.level), static_cast<jint>(record.position_in_set), record.set_size,
        static_cast<jint>(record.required_state)};
    env->SetIntArrayRegion(grid, 0, 9, values);
  }
  const peach_core_impl::SurfaceScope scope(core, static_cast<peach_node>(node));
  const jboolean focused = scope && core->active->focus.handle == static_cast<peach_node>(node);
  const auto result = env->ExceptionCheck() || !grid ? nullptr :
      env->NewObject(type, init, static_cast<jint>(record.flags), static_cast<jint>(record.role), fields, range,
          labels, grid, scrollRoom(core, node), focused);
  if (grid) env->DeleteLocalRef(grid);
  if (range) env->DeleteLocalRef(range);
  if (labels) env->DeleteLocalRef(labels);
  env->DeleteLocalRef(fields);
  env->DeleteLocalRef(type);
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachAccessibility_perform(
    JNIEnv*, jclass, jlong handle, jlong node, jint action) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  // PeachAccessibility's page forward (-6) and backward (-7), as the page keys scroll
  if (action == -6 || action == -7) {
    const peach_core_impl::SurfaceScope scope(core, static_cast<peach_node>(node));
    const int slot = peach_core_impl::slotOf(core, node);
    const int axis = scope ? scrollAxis(core, slot) : -1;
    return axis >= 0 && peach_core_impl::keyScroll(core, slot, axis, peach_core_impl::ScrollStep::page,
        action == -6 ? 1 : -1);
  }
  return peach_accessibility_perform(core, node, action) == PEACH_OK;
}

extern "C" JNIEXPORT jlong JNICALL Java_dev_peach_core_PeachDrawnAccessibility_focus(
    JNIEnv*, jclass, jlong core, jint surface) {
  return static_cast<jlong>(peach_focus_current(reinterpret_cast<peach_core*>(core),
      static_cast<peach_surface>(surface), nullptr));
}

extern "C" JNIEXPORT jlongArray JNICALL Java_dev_peach_core_PeachDrawnAccessibility_read(
    JNIEnv* env, jclass, jlong handle, jint surface, jlong root, jlongArray published) {
  std::array<jlong, 3> previous;
  env->GetLongArrayRegion(published, 0, previous.size(), previous.data());
  if (env->ExceptionCheck()) return nullptr;
  peach_layer_accessibility_revision revision{
      static_cast<uint64_t>(previous[0]), static_cast<uint64_t>(previous[1]),
      std::bit_cast<double>(previous[2])};
  std::vector<jlong> rows;
  const auto status = peach_layers_accessibility(reinterpret_cast<peach_core*>(handle),
      static_cast<peach_surface>(surface), static_cast<peach_node>(root), &revision,
      [](void* user, const peach_layer_accessibility_node* node) {
        auto& rows = *static_cast<std::vector<jlong>*>(user);
        const auto& rect = node->bounds;
        rows.insert(rows.end(), {static_cast<jlong>(node->node), static_cast<jlong>(node->parent),
            std::bit_cast<jlong>(rect.x), std::bit_cast<jlong>(rect.y),
            std::bit_cast<jlong>(rect.x + rect.width), std::bit_cast<jlong>(rect.y + rect.height),
            node->named ? 2 : node->kind == PEACH_NODE_TEXT ? 1 : 0});
      }, &rows);
  if (status != PEACH_OK) return env->NewLongArray(0);
  const std::array<jlong, 3> next{static_cast<jlong>(revision.projection),
      static_cast<jlong>(revision.transaction), std::bit_cast<jlong>(revision.bounds)};
  if (next == previous) return nullptr;
  const auto result = env->NewLongArray(rows.size());
  if (!result) return nullptr;
  if (!rows.empty()) env->SetLongArrayRegion(result, 0, rows.size(), rows.data());
  if (!env->ExceptionCheck()) env->SetLongArrayRegion(published, 0, next.size(), next.data());
  return result;
}

extern "C" JNIEXPORT jbyteArray JNICALL Java_dev_peach_core_PeachDrawnAccessibility_readText(
    JNIEnv* env, jclass, jlong handle, jlong node) {
  auto* core = reinterpret_cast<peach_core*>(handle);
  const auto length = peach_accessibility_text(core, node, nullptr, 0);
  if (!length) return nullptr;
  std::string text(length, '\0');
  peach_accessibility_text(core, node, text.data(), text.size());
  const auto result = env->NewByteArray(length);
  if (result)
    env->SetByteArrayRegion(result, 0, length, reinterpret_cast<const jbyte*>(text.data()));
  return result;
}

extern "C" JNIEXPORT jobjectArray JNICALL Java_dev_peach_core_PeachWorldAccessibility_read(
    JNIEnv* env, jclass, jlong core, jlong node) {
  const auto entities = peach::hit::worldElements(reinterpret_cast<peach_core*>(core), node);
  const auto type = env->FindClass("dev/peach/core/PeachWorldAccessibility$Entity");
  if (!type) return nullptr;
  const auto constructor = env->GetMethodID(type, "<init>", "(J[BDDDD)V");
  const auto result = env->NewObjectArray(static_cast<jsize>(entities.size()), type, nullptr);
  for (jsize i = 0; result && constructor && i < entities.size() && !env->ExceptionCheck(); ++i) {
    const auto& element = entities[i];
    const jsize length = static_cast<jsize>(element.label.size());
    const auto label = env->NewByteArray(length);
    if (!label) break;
    env->SetByteArrayRegion(label, 0, length, reinterpret_cast<const jbyte*>(element.label.data()));
    const auto& box = element.bounds;
    const auto value = env->NewObject(type, constructor, static_cast<jlong>(element.hit.entity), label,
        box.x, box.y, box.width, box.height);
    if (value) env->SetObjectArrayElement(result, i, value);
    env->DeleteLocalRef(value);
    env->DeleteLocalRef(label);
  }
  env->DeleteLocalRef(type);
  return result;
}

extern "C" JNIEXPORT jboolean JNICALL Java_dev_peach_core_PeachWorldAccessibility_activate(
    JNIEnv*, jclass, jlong core, jlong node, jlong entity) {
  return peach::hit::activateWorldEntity(reinterpret_cast<peach_core*>(core), node, uint32_t(entity));
}

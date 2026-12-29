// the light web's presenter: the frame becomes a display list of fills, text,
// images and clips the browser composes (peach_core_light.h)
#include "peach_core_light.h"
#include "../../native/core/resources.h"
#include "../paint/polyline.h"
#include "../text/text_record.h"
#include "../../native/paint/walk_order.h"
#include "../../native/scene_table.h"

#include <cstring>
#include <algorithm>

using namespace peach_core_impl;
using namespace peach_scene;

bool peach_core_impl::painterGradientValid(const peach_style_entry& entry, size_t) { return entry.unit == PEACH_STYLE_UNSET; }
void peach_core_impl::painterGradient(peach_core*, int, const peach_style_entry&, size_t) {}
void peach_core_impl::painterGradientPaint(peach_core*, int, std::vector<double>&) {}
void peach_core_impl::painterBackgroundTextPaint(peach_core*, int, std::vector<double>&) {}
bool peach_core_impl::painterInlineFillClip(peach_core*, int, std::vector<double>&) { return false; }
bool peach_core_impl::painterInlineBorder(peach_core*, int, std::vector<double>&) { return false; }
bool peach_core_impl::painterBorderImagePaint(peach_core*, int, std::vector<double>&) { return false; }
void peach_core_impl::painterBackgroundScroll(int, const std::array<double, 2>&) {}
bool peach_core_impl::painterFilterFill(peach_core*, int, std::vector<double>&) { return false; }

struct peach_core_impl::Painter {
  std::map<peach_surface, std::vector<peach_light_item>> displays;
  std::vector<peach_resource> dropped;
};

// the paint walk's retained-state notices; this presenter rebuilds its list
// every frame and retains nothing
namespace peach_paint {
void retainedGeometryChanged(int) {}
}
extern "C" void peach_scene_bounds_changed(int) {}
extern "C" void peach_scene_child_order_changed(int) {}
extern "C" void peach_scene_drop_leaf(int) {}
extern "C" void peach_scene_presentation_changed(int) {}

namespace {
void present(peach_core* core, int slot, double originX, double originY) {
  const auto* integers = core->table->integers(slot);
  const auto* d = core->table->doubles(slot);
  const bool moved = integers[kFlags] & kTransformStyle;
  const bool presented = integers[kFlags] & kPresentedBox;
  const double x = originX + d[presented ? kPresentedX : kX] + (moved ? d[kTranslateX] : 0);
  const double y = originY + d[presented ? kPresentedY : kY] + (moved ? d[kTranslateY] : 0);
  const peach_node node = core->table->handle(slot);
  auto& items = core->painter->displays[core->active->surface];
  const auto item = [&](uint32_t op) {
    peach_light_item value{};
    value.op = op;
    value.node = node;
    value.x = x;
    value.y = y;
    value.width = d[kWidth];
    value.height = d[kHeight];
    return value;
  };
  if (integers[kPaintBits] & (kPaintFill | kPaintGradient)) {
    auto fill = item(PEACH_LIGHT_FILL);
    for (int channel = 0; channel < 4; ++channel) fill.color[channel] = core->table->floats(slot)[kFill + channel];
    items.push_back(fill);
  }
  const bool clips = integers[kPaintBits] & kPaintClip;
  if (clips) items.push_back(item(PEACH_LIGHT_CLIP));
  if (core->table->slot(slot).kind == PEACH_NODE_TEXT) {
    const auto& cold = core->cold[slot];
    auto text = item(PEACH_LIGHT_TEXT);
    for (int channel = 0; channel < 4; ++channel) text.color[channel] = cold.color[channel];
    text.font_size = cold.fontSize;
    items.push_back(text);
  }
  if (core->table->slot(slot).kind == PEACH_NODE_VECTOR && !core->cold[slot].vector().empty()) items.push_back(item(PEACH_LIGHT_VECTOR));
  if (polylineRead(core, slot).count) items.push_back(item(PEACH_LIGHT_POLYLINE));
  ImageDraw draw;
  if (imageDraw(core, slot, draw)) {
    auto clip = item(PEACH_LIGHT_CLIP);
    clip.x += draw.clip.x;
    clip.y += draw.clip.y;
    clip.width = draw.clip.width;
    clip.height = draw.clip.height;
    items.push_back(clip);
    const bool tinted = draw.tint[3] >= 0;
    auto image = item(tinted ? PEACH_LIGHT_TINT : PEACH_LIGHT_IMAGE);
    image.resource = draw.image;
    for (int channel = 0; channel < 4; ++channel) image.color[channel] = tinted ? draw.tint[channel] : 1;
    image.color[3] *= draw.alpha;
    image.x += draw.place.x;
    image.y += draw.place.y;
    image.width = draw.repeat ? draw.clip.width : draw.place.width;
    image.height = draw.repeat ? draw.clip.height : draw.place.height;
    if (draw.repeat) {
      image.repeat_x = image.width / draw.place.width;
      image.repeat_y = image.height / draw.place.height;
    }
    items.push_back(image);
    items.push_back(item(PEACH_LIGHT_UNCLIP));
  }
  std::vector<int32_t> scratch;
  for (int child : painterChildOrder(core, slot, scratch)) {
    const auto p = peach_paint::projectedPlacement(child);
    const double childX = x - d[kScrollX], childY = y - d[kScrollY];
    if (p.clips) {
      peach_light_item clip{};
      clip.op = PEACH_LIGHT_CLIP;
      clip.x = childX + p.left;
      clip.y = childY + p.top;
      clip.width = std::max(0.0, p.right - p.left);
      clip.height = std::max(0.0, p.bottom - p.top);
      items.push_back(clip);
    }
    present(core, child, childX + p.x, childY + p.y);
    if (p.clips) items.push_back(item(PEACH_LIGHT_UNCLIP));
  }
  if (clips) items.push_back(item(PEACH_LIGHT_UNCLIP));
}
}  // namespace

bool peach_paint::cssPaintEffects(int32_t) { return false; }
bool peach_paint::cssHasForegroundFilter(int32_t) { return false; }

namespace peach_core_impl {
std::span<const int32_t> painterChildOrder(peach_core* core, int slot, std::vector<int32_t>& children) {
  children.clear();
  for (int child = core->table->integers(slot)[kFirstChild]; child >= 0;
       child = core->table->integers(child)[kNextSibling])
    if (peach_paint::cssPaintParent(child) < 0) children.push_back(child);
  if (core->table->integers(slot)[kFlags] & kHoistHost)
    for (size_t child = 0; child < peach_paint::cssPaintParents.size(); ++child)
      if (peach_paint::cssPaintParents[child].host == slot) children.push_back(static_cast<int>(child));
  const bool flex = peach_layout::isCssFlexContainer(slot);
  std::stable_sort(children.begin(), children.end(), [&](int a, int b) {
    return peach_paint::childPaintOrderLess(
        a, core->table->doubles(a), b, core->table->doubles(b), flex);
  });
  return children;
}
void painterStackingParent(int, int, int) {}
void painterCssBlendContexts(peach_core*) {}
Painter* painterCreate(peach_core*) { return new Painter; }
void painterDestroy(Painter* painter) { delete painter; }
void painterPurgeTextCaches(peach_core*) {}
uint32_t painterExtension(const char* name) { return !std::strcmp(name, "light-v1") ? 1 : 0; }
void painterUseDevice(const peach_device&) {}
peach_status painterDevice(peach_core*, const peach_device&) { return PEACH_OK; }
void painterSurfaceDestroyed(peach_core* core) { core->painter->displays.erase(core->active->surface); }
void painterRetire(peach_core*, int) {}
void painterStyle(peach_core*, int, const peach_style_entry&, size_t, PainterStyleQueue*) {}
bool painterStyleQueues(uint32_t) { return true; }
bool painterClipContains(int, const double*, double, double) { return true; }
void painterStyleLayout(peach_core*, int) {}
void painterTransformChanged(peach_core*, int) {}
void painterPrepareText(peach_core*, int) {}
void painterFontFamily(peach_core*, uint32_t) {}
void painterText(peach_core*, int, const peach_rect&, bool) {}
bool painterTextHit(peach_core*, int, double, double, size_t*) { return false; }
size_t painterTextRects(peach_core*, int, size_t, size_t, peach_rect*, size_t) { return 0; }
// the browser lays out and draws this tier's text and it reports no text-v1, so
// the core keeps no attributed records here
struct TextModel {};
TextModel* textModelCreate() { return nullptr; }
void textModelDestroy(TextModel*) {}
bool atomValid(peach_core*, uint32_t) { return false; }
uint32_t textAtom(peach_core*, std::string_view) { return 0; }
std::string_view atomString(peach_core*, uint32_t) { return {}; }
bool textSpan(peach_core*, int) { return false; }
void textLayoutBegin(peach_core* core) {
  for (const int slot : core->active->textDirty) core->cold[slot].textDirty = false;
  core->active->textDirty.clear();
}
void textPrepare(peach_core*, int) {}
void textAttachmentLayoutChanged(peach_core*, int) {}
bool textHasAttachments(peach_core*) { return false; }
void textPlaceAttachments(peach_core*, std::vector<peach_layout::NativeFrame>&, size_t) {}
int textMountParent(peach_core* core, int slot) { return core->table->integers(slot)[kParent]; }
const peach_text_record* textRecord(peach_core*, int) { return nullptr; }
bool painterInlineCaret(peach_core*, int, double, double, size_t*) { return false; }
void textInsetsSettle(peach_core*, int) {}
void textFailuresReport(peach_core*) {}
const peach_font_descriptor* fontDescriptor(peach_core*, peach_font) { return nullptr; }
void textRecordRetire(peach_core*, int) {}
void textParagraphApply(peach_core*, int, const uint8_t*, size_t) {}
const peach_text_shaper* textShaper(peach_core*) { return nullptr; }
peach_status textMeasure(peach_core*, int, double, int, double, int, double*) { return PEACH_E_STATE; }
void painterBox(peach_core*, int) {}
void painterLayoutTextClips(peach_core*) {}
// registers a new image's fade before the first frame draws it
void painterImage(peach_core* core, int slot) {
  ImageDraw draw;
  imageDraw(core, slot, draw);
}
peach_status painterDecoded(peach_core*, const Resource&, const uint8_t*, size_t, ReadImagePixels) {
  return PEACH_OK;
}
void painterResourceSettled(peach_core*, peach_resource) {}
bool painterCssFonts(peach_core*, std::span<const CssFontSource>) { return false; }
bool painterViewTransitionActive(const peach_core*) { return false; }
bool painterCompositesScroll(peach_core*) { return false; }
void painterFixedBackgroundsMoved(peach_core*, int) {}
peach_status painterEncoded(peach_core*, Resource&, const uint8_t*, size_t) { return PEACH_E_STATE; }
void painterDropped(peach_core* core, peach_resource id) { core->painter->dropped.push_back(id); }
bool painterReady(peach_core*) { return true; }
peach_status painterFrame(peach_core* core, double) {
  auto& painter = *core->painter;
  auto& items = painter.displays[core->active->surface];
  items.clear();
  for (const auto id : painter.dropped) {
    peach_light_item drop{};
    drop.op = PEACH_LIGHT_DROP;
    drop.resource = id;
    items.push_back(drop);
  }
  painter.dropped.clear();
  present(core, slotOf(core, core->active->container), 0, 0);
  return PEACH_OK;
}
}  // namespace peach_core_impl

extern "C" peach_status peach_light_display(peach_core* core, peach_surface surface,
    const peach_light_item** items, size_t* count) {
  const SurfaceScope scope(core, surface);
  if (!scope || !items || !count) return PEACH_E_INVALID;
  const auto& display = core->painter->displays[surface];
  *items = display.data();
  *count = display.size();
  return PEACH_OK;
}
extern "C" peach_status peach_light_text(peach_core* core, peach_node node, const char** utf8, size_t* len) {
  if (!core || !utf8 || !len) return PEACH_E_INVALID;
  const int slot = slotOf(core, node);
  if (slot < 0) return PEACH_E_STALE_HANDLE;
  if (!live(core, slot) || core->table->slot(slot).kind != PEACH_NODE_TEXT) return PEACH_E_INVALID;
  *utf8 = core->cold[slot].text.data();
  *len = core->cold[slot].text.size();
  return PEACH_OK;
}

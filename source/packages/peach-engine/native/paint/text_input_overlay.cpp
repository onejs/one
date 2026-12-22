#include <emscripten/emscripten.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <vector>
#include <array>
#include "../animation/motion.h"
#include "../core/handle_table.h"
#include "../core/one_surface.h"
#include "../core/scene_slots.h"
#include <optional>
#include "glass_resolve.h"
#include "text_overlay.h"
#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkImage.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"
#include "include/core/SkSurface.h"
#include "text_edit_menu.h"
#include "../core/input/text_input_runtime.h"
#include "../core/uikit_commit.h"
#include "../pointer_lane.h"
#include "../text/font_extras.h"
#include "../text/paragraph_build.h"
#include "../text/paragraph_style.h"
#include "../text/text_ellipsis.h"
#include "../text-data/icu-data.h"

extern "C" void peach_scene_mark_paint_dirty(int slot, int, int);
extern "C" void peach_damage_add(int id, int bucket, double left, double top, double right, double bottom);

namespace {
struct SurfaceLoupe {
  double x = 0, y = 0;
  std::array<double, peach_motion::kLoupeStateSize> motion{};
  bool started = false;
};
peach::HandleTable<SurfaceLoupe> loupes;

SkRect rectangle(double x, double y, double width, double height) {
  return SkRect::MakeLTRB(x, y, x + width, y + height);
}
}

namespace peach_text_input {
EditMenuHostHooks& editMenuHostHooks() {
  static EditMenuHostHooks hooks;
  return hooks;
}
}  // namespace peach_text_input

#if !defined(PEACH_STANDALONE_PAINT) || (defined(__APPLE__) && defined(PEACH_STANDALONE_CORE))
namespace {
struct Rect { double x, y, width, height; };
struct Command { double kind, item, text, style, align; Rect box; };
std::vector<Rect> hitRects;
std::vector<Command> commands;
Rect bar;
bool hasBar = false;
double radius = 0;
std::vector<peach_text_input::EditMenuItem> items;
double menuDpr = 1;
// menu id, anchor rect, opens below, expanded, the bar rect it expanded from
double overlay[11] = {};
uint32_t menuId = 0;
peach_node guestEditor = PEACH_NODE_NONE;
uint32_t menuFacts = 0;
int adoptedMenuSlot = -1;
int lastDrawnMenuRoot = -1;
SkRect lastDrawnMenuBar = SkRect::MakeEmpty();

struct MenuFace { std::u16string_view label; std::string_view symbol; };
const MenuFace& menuFace(peach_text_input::EditMenuAction action) {
  // in EditMenuAction order
  static constexpr MenuFace faces[]{
      {u"Cut", "scissors"}, {u"Copy", "doc.on.doc"}, {u"Paste", "doc.on.clipboard"},
      {u"AutoFill", "rectangle.and.pencil.and.ellipsis"}, {u"Look Up", "info.circle"},
      {u"Translate", "translate"}, {u"Next Page", "chevron.forward"},
      {u"Search Web", "magnifyingglass"}, {u"Share…", "square.and.arrow.up"},
      {u"Select", ""}, {u"Select All", ""}};
  return faces[size_t(action)];
}

peach_text::RunTypography menuStyle(int index, bool dark) {
  auto& registry = peach_text::fontRegistry();
  const auto platform = peach_text::textPlatform();
  const double size = index == 1 ? 12 : index == 0 ? 15 : 17;
  const double weight = index == 1 ? 500 : 400;
  const auto family = registry.defaultFamily(platform.android);
  peach_text::RunTypography run;
  run.base.color = dark ? peach_paragraph_program::Color{1, 1, 1, 1}
                        : peach_paragraph_program::Color{0, 0, 0, index == 0 ? 0.94f : 1};
  run.base.fontSize = size;
  run.base.families = peach_text::resolveFontFamilies(family, platform.android);
  const auto variations = registry.variations(family, size, weight, false, weight, {}, {}, platform.android);
  if (variations) for (const auto& axis : *variations)
    run.base.variations.push_back({axis.axis, static_cast<float>(axis.value)});
  run.base.letterSpacing = registry.letterSpacing({}, size, family, 400, {}, platform.android);
  run.systemTracking = run.base.letterSpacing;
  run.systemFont = registry.system(run.base.families.empty() ? "" : run.base.families[0], platform.android);
  run.hasVariations = variations.has_value();
  return run;
}
peach_text::RunPersonality menuPersonality() {
  const auto platform = peach_text::textPlatform();
  return {platform.android, !platform.android, !platform.android, platform.scale};
}
void drawMenuSymbol(SkCanvas* canvas, std::string_view name, const Command& command, bool dark) {
  const auto draw = peach_text_input::editMenuHostHooks().drawSymbol;
  if (!draw) return;
  // the bar's page button is semibold; the full menu's icons are regular
  const bool bar_button = command.style == 0;
  draw(canvas, name, bar_button ? 15 : 17, bar_button, dark ? 0xffffffff : 0x000000ff,
       command.box.x + command.box.width / 2, command.box.y + command.box.height / 2);
}
void drawMenuText(SkCanvas* canvas, const Command& command, bool dark) {
  const auto& item = items[size_t(command.item)];
  const auto& face = menuFace(item.action);
  if (command.text == 2) {
    if (item.submenu) drawMenuSymbol(canvas, "chevron.right", command, dark);
    return;
  }
  if (command.text == 1) return drawMenuSymbol(canvas, face.symbol, command, dark);
  const auto run = menuStyle(command.style, dark);
  const auto personality = menuPersonality();
  peach_paragraph_program::ParagraphStyle style;
  style.textStyle = run.base;
  style.textAlign = command.align == 1 ? 2 : command.align == 2 ? 1 : 0;
  style.disableSubpixel = true;
  style.disableHinting = style.deferOverlongWords = !personality.android;
  style.advanceRoundingScale = personality.android ? personality.scale : 0;
  peach_paragraph_program::Writer writer(style);
  peach_text::addTextWithFallbackRuns(
      writer, peach_text::buildTextRuns(std::u16string(face.label), run, personality));
  const auto& bytes = writer.finish();
  auto paragraph = peach_text::buildProgram(peach_text::fontCollection(), bytes.data(), bytes.size());
  if (!paragraph) return;
  paragraph->layout(command.box.width);
  std::vector<skia::textlayout::LineMetrics> lines;
  paragraph->getLineMetrics(lines);
  const double baseline = lines.empty() ? 0 : lines[0].fBaseline;
  const double height = std::ceil(paragraph->getHeight() * menuDpr) / menuDpr;
  const double top = command.box.y + (command.box.height - height) / 2;
  const double x = command.align == 1 ? command.box.x : command.box.x - run.base.letterSpacing / 2;
  paragraph->paint(canvas, x, top + std::floor(baseline * menuDpr + 0.5) / menuDpr - baseline);
}
bool inside(const Rect& r, double x, double y, double slop = 0) {
  return x >= r.x - slop && x <= r.x + r.width + slop &&
         y >= r.y - slop && y <= r.y + r.height + slop;
}
void text(int item, int kind, int style, int align, Rect box) {
  commands.push_back({3, static_cast<double>(item), static_cast<double>(kind),
                      static_cast<double>(style), static_cast<double>(align), box});
}
void shape(int kind, Rect box) { commands.push_back({static_cast<double>(kind), 0, 0, 0, 0, box}); }
bool clearMenu() {
  const bool wasVisible = overlay[0] != 0;
  overlay[0] = 0;
  guestEditor = PEACH_NODE_NONE;
  menuFacts = 0;
  adoptedMenuSlot = -1;
  hasBar = false;
  hitRects.clear();
  items.clear();
  return wasVisible;
}
}

namespace {
void layoutMenu(bool panel, int below, const Rect& anchor, double width, double height,
                double safeTop) {
  commands.clear();
  hitRects.clear();
  const int count = items.size();
  const auto [x, y, w, h] = anchor;
  if (!panel) {
    double barWidth = 8;
    bool paged = false;
    for (int i = 0; i < count; ++i) {
      const auto& item = items[i];
      paged |= item.symbol;
      const double itemWidth = item.symbol ? 36 :
          std::ceil(peach_text::measureTextWidth(std::u16string(menuFace(item.action).label), {menuStyle(0, false), 0, {}, menuPersonality()})) + 32;
      hitRects.push_back({0, 0, itemWidth, 0});
      barWidth += itemWidth;
    }
    if (paged) barWidth -= 2;
    const double above = y - 15 - 44;
    const bool opensBelow = below < 0 ? above < safeTop + 16 : below != 0;
    bar = {std::max(16.0, std::min(width - 16 - barWidth, x + w / 2 - barWidth / 2)),
           std::min(opensBelow ? y + h + 15 : above, height - 16 - 44), barWidth, 44};
    radius = 22;
    double cursor = bar.x + 4;
    for (int i = 0; i < count; ++i) {
      const bool image = items[i].symbol;
      const double itemWidth = hitRects[i].width;
      const double left = image ? cursor - 2 : cursor;
      hitRects[i] = {left, bar.y + (image ? 4 : 0), itemWidth, image ? 36.0 : 44.0};
      if (i > 0 && !image) shape(1, {cursor, bar.y + 13, 1, 18});
      if (image) shape(2, {left, bar.y + 4, 36, 36});
      text(i, image ? 1 : 0, 0, image ? 1 : 0,
           {image ? left : left + 16, bar.y, image ? itemWidth : itemWidth - 32, 44});
      cursor += itemWidth;
    }
  } else {
    struct Section { int first, end; bool shelf; double height; };
    std::vector<Section> sections;
    for (int at = 0; at < count;) {
      const int first = at++;
      while (at < count && items[at].section == items[first].section) ++at;
      const bool shelf = items[first].shelf;
      sections.push_back({first, at, shelf, shelf ? 77.33 : 20.0 + (at - first) * 42});
    }
    double panelHeight = 0;
    for (const auto& section : sections) panelHeight += section.height;
    panelHeight += static_cast<double>(sections.size()) - 1;
    bar = {std::max(16.0, std::min(width - 16 - 250, x + w - 250)),
           std::min(y, height - 16 - panelHeight), 250, panelHeight};
    radius = 28;
    double cursor = bar.y;
    for (size_t s = 0; s < sections.size(); ++s) {
      const auto& section = sections[s];
      if (s) { shape(1, {bar.x + 24, cursor, 202, 1}); ++cursor; }
      for (int i = section.first; i < section.end; ++i) {
        const int index = i - section.first;
        if (section.shelf) {
          const double cellWidth = 250.0 / (section.end - section.first);
          const double left = bar.x + index * cellWidth;
          text(i, 1, 2, 1, {left, cursor + 28.5 - 17 * 1.2 / 2, cellWidth, 17 * 1.2});
          text(i, 0, 1, 1, {left, cursor + 52.2 - 12 * 1.4 / 2, cellWidth, 12 * 1.4});
          hitRects.push_back({left, cursor, cellWidth, 77.33});
        } else {
          const double rowY = cursor + 10 + index * 42;
          text(i, 1, 3, 1, {bar.x + 24 + 16 - 32, rowY, 64, 42});
          text(i, 2, 3, 2, {bar.x + 250 - 24 - 42, rowY, 42, 42});
          const double labelX = bar.x + 24 + 39.67;
          text(i, 0, 3, 0, {labelX, rowY, bar.x + 250 - 24 - labelX, 42});
          hitRects.push_back({bar.x, rowY, 250, 42});
        }
      }
      cursor += section.height;
    }
  }
  hasBar = true;
}

void drawMenu(const double* input) {
  if (!overlay[0] || !input) return;
  auto* canvas = peach::lanePointer<SkCanvas>(input[0]);
  auto* surface = peach::lanePointer<SkSurface>(input[1]);
  if (!canvas || !surface) return;
  peach_text::setFontCollection(sk_ref_sp(peach::lanePointer<skia::textlayout::FontCollection>(input[2])));
  menuDpr = std::isfinite(input[3]) && input[3] > 0 ? input[3] : 1.0;
  const bool dark = input[5] != 0, panel = overlay[6] != 0;
  const double* anchor = overlay + (panel ? 7 : 1);
  layoutMenu(panel, overlay[5], {anchor[0], anchor[1], anchor[2], anchor[3]},
             surface->width() / menuDpr, surface->height() / menuDpr, input[4] > 0 ? input[4] : 20);
  peach_glass_resolve::drawToolbarOverlay(canvas, surface, input[6], menuDpr, input[7],
      bar.x, bar.y, bar.width, bar.height, radius, input[8] != 0, input[9] != 0, input[10] != 0,
      input[11], peach::lanePointer<SkImage>(input[12]), input[13]);
  SkPaint paint;
  paint.setAntiAlias(true);
  const float tint = dark ? 1 : 0;
  for (const auto& command : commands) {
    const auto& box = command.box;
    if (command.kind == 1) {
      // UIKit's separator, at the strength the glass gives it
      if (panel) paint.setColor4f({tint, tint, tint, 0.082f});
      else paint.setColor4f(dark ? SkColor4f{84 / 255.f, 84 / 255.f, 88 / 255.f, 0.485f}
                                 : SkColor4f{60 / 255.f, 60 / 255.f, 67 / 255.f, 0.119f});
      canvas->drawRect(rectangle(box.x, box.y, box.width, box.height), paint);
    } else if (command.kind == 2) {
      // quaternarySystemFill
      paint.setColor4f(dark ? SkColor4f{118 / 255.f, 118 / 255.f, 128 / 255.f, 0.18f}
                            : SkColor4f{116 / 255.f, 116 / 255.f, 128 / 255.f, 0.08f});
      canvas->drawCircle(box.x + box.width / 2, box.y + box.height / 2, box.width / 2, paint);
    }
  }
  for (const auto& command : commands)
    if (command.kind == 3) drawMenuText(canvas, command, dark);
}
}

namespace peach_text_input {
namespace {
void populateMenuItems(uint32_t facts) {
  items = editMenuItems(facts);
  menuFacts = facts;
  std::u16string text;
  for (const auto& item : items) text += menuFace(item.action).label;
  if (!text.empty()) peach_text::requestTextResources(text);
}

void layoutShownMenu() {
  if (!peach_text::fontCollection()) return;
  const auto& device = peach_core_scene::sceneDevice();
  const bool panel = overlay[6] != 0;
  const double* anchor = overlay + (panel ? 7 : 1);
  layoutMenu(panel, int(overlay[5]), {anchor[0], anchor[1], anchor[2], anchor[3]}, device.width,
             device.height, device.safe_top > 0 ? device.safe_top : 20);
}

// UIKit opens the bar on the roomier side of the selection
int menuOpensBelow(peach_node editor, const peach_rect& anchor) {
  const auto& device = peach_core_scene::sceneDevice();
  if (device.personality != PEACH_PERSONALITY_IOS) return -1;
  const double bottom = device.height - device.safe_bottom;
  const auto keyboard = editMenuHostHooks().keyboardBottom;
  return (keyboard ? keyboard(editor, bottom) : bottom) - (anchor.y + anchor.height) >
         anchor.y - device.safe_top;
}

void markEditMenuDirty(peach_node node) {
  if (!node) return;
  auto& table = peach_core_scene::sceneSlots();
  const int slot = table.resolve(node);
  if (slot < 0) return;
  table.markWire(node, ++table.clocks[2], true, false);
  table.markFrame(node, table.clocks[7]);
}
}  // namespace

void showEditMenu(peach_node node, bool canPaste, bool expand) {
  bool ios = false, secure = false, fieldEditable = false, isFocused = false,
       selectionActive = false, coversAll = false;
  size_t valueLength = 0;
  auto inspect = editMenuHostHooks().inspectField;
  const bool hasField = inspect &&
      inspect(node, &ios, &secure, &fieldEditable, &isFocused, &selectionActive, &valueLength, &coversAll);
  const bool one = !hasField && peach::one::hasTextControlSelection(node);
  if (!one && (!hasField || !ios || secure || !isFocused)) return;
  if (one) ios = peach_core_scene::sceneDevice().personality == PEACH_PERSONALITY_IOS;
  const auto fact = [](bool holds, EditMenuFact value) { return holds ? uint32_t(value) : 0u; };
  const uint32_t facts = fact(ios, kMenuIOS) | fact(one || fieldEditable, kMenuEditable) |
      fact(canPaste, kMenuClipboard) | fact(expand, kMenuExpanded) |
      fact(one || selectionActive, kMenuSelected) | fact(!one && !coversAll, kMenuPartial) |
      fact(valueLength > 0, kMenuHasText);
  const peach_node previous = guestEditor;
  const auto anchor = editMenuAnchor(node);
  const Rect from = bar;
  if (expand && !hasBar) return;
  if (!anchor || editMenuItems(facts).empty()) {
    if (clearMenu()) markEditMenuDirty(previous);
    return;
  }
  clearMenu();
  populateMenuItems(facts);
  guestEditor = node;
  overlay[0] = ++menuId;
  const double fields[]{anchor->x, anchor->y, anchor->width, anchor->height,
                        double(menuOpensBelow(node, *anchor)), double(expand),
                        from.x, from.y, from.width, from.height};
  std::copy_n(fields, 10, overlay + 1);
  layoutShownMenu();
  if (previous && previous != node) markEditMenuDirty(previous);
  markEditMenuDirty(node);
}

void dismissEditMenu(peach_node editor) {
  if (!guestEditor) return;
  if (editor && editor != guestEditor) return;
  const peach_node prev = guestEditor;
  if (clearMenu()) markEditMenuDirty(prev);
}

peach_node editMenuEditor() {
  if (!guestEditor || !overlay[0]) return PEACH_NODE_NONE;
  if (adoptedMenuSlot >= 0) return guestEditor;
  bool ios = false, secure = false, fieldEditable = false, isFocused = false,
       selectionActive = false, coversAll = false;
  size_t valueLength = 0;
  auto inspect = editMenuHostHooks().inspectField;
  const bool hasField = inspect &&
      inspect(guestEditor, &ios, &secure, &fieldEditable, &isFocused, &selectionActive, &valueLength, &coversAll);
  if (!hasField && peach::one::hasTextControlSelection(guestEditor)) return guestEditor;
  return hasField && isFocused ? guestEditor : PEACH_NODE_NONE;
}

int hitEditMenu(double x, double y) {
  const auto editor = editMenuEditor();
  if (!editor) return -1;
  if (!hasBar) layoutShownMenu();
  if (!hasBar) return -1;
  for (size_t i = 0; i < hitRects.size(); ++i)
    if (inside(hitRects[i], x, y)) return int(items[i].action);
  return inside(bar, x, y, 6) ? -2 : -1;
}

bool peach_text_edit_menu_any() {
  return (guestEditor != PEACH_NODE_NONE && menuFacts != 0) || adoptedMenuSlot >= 0;
}

std::vector<double> peach_text_edit_menu_pack(int slot) {
  const auto editor = editMenuEditor();
  if (!editor || !menuFacts) return {};
  if (adoptedMenuSlot >= 0 ? adoptedMenuSlot != slot
                           : peach_core_scene::sceneSlots().resolve(editor) != slot)
    return {};
  std::vector<double> packed(overlay + 1, overlay + 11);
  packed.push_back(menuFacts);
  return packed;
}

void peach_text_edit_menu_adopt(int slot, const uint8_t* bytes, size_t length) {
  if (bytes && length == 11 * sizeof(double)) {
    std::array<double, 11> packed{};
    std::memcpy(packed.data(), bytes, sizeof packed);
    const uint32_t facts = std::isfinite(packed[10]) && packed[10] >= 0
        ? static_cast<uint32_t>(packed[10]) : 0u;
    if (!facts) {
      if (adoptedMenuSlot == slot) {
        clearMenu();
#ifndef PEACH_STANDALONE_PAINT
        peach_scene_mark_paint_dirty(slot, 0, 0);
#endif
      }
      return;
    }
    const auto node = peach_core_scene::sceneSlots().handle(slot);
    if (!node) return;
    clearMenu();
    populateMenuItems(facts);
    adoptedMenuSlot = slot;
    guestEditor = node;
    overlay[0] = ++menuId;
    std::copy_n(packed.data(), 10, overlay + 1);
#ifndef PEACH_STANDALONE_PAINT
    peach_scene_mark_paint_dirty(slot, 0, 0);
#endif
  } else {
    if (adoptedMenuSlot != slot) return;
    clearMenu();
#ifndef PEACH_STANDALONE_PAINT
    peach_scene_mark_paint_dirty(slot, 0, 0);
#endif
  }
}

void addEditMenuDamage(int root, int damageId, double width, double height) {
#ifndef PEACH_STANDALONE_PAINT
  SkRect bounds = SkRect::MakeEmpty();
  if (lastDrawnMenuRoot == root && !lastDrawnMenuBar.isEmpty()) bounds.join(lastDrawnMenuBar);
  const auto editor = editMenuEditor();
  if (editor && overlay[0]) {
    auto& scene = peach_core_scene::sceneSlots();
    auto ancestor = editor;
    for (int steps = 0; ancestor && scene.resolve(ancestor) != root && steps < 512; ++steps) {
      const auto* rec = scene.record(ancestor);
      if (!rec || rec->parent == ancestor) { ancestor = PEACH_NODE_NONE; break; }
      ancestor = rec->parent;
    }
    if (ancestor && scene.resolve(ancestor) == root) {
      if (hasBar) {
        bounds.join(SkRect::MakeXYWH(bar.x, bar.y, bar.width, bar.height).makeOutset(24, 24));
      } else {
        bounds.join(SkRect::MakeLTRB(0, std::max(0.0, overlay[2] - 88.0),
                                     width, std::min(height, overlay[2] + overlay[4] + 88.0)));
      }
    }
  }
  if (!bounds.isEmpty())
    peach_damage_add(damageId, 0, bounds.left(), bounds.top(), bounds.right(), bounds.bottom());
#endif
}

void drawEditMenu(SkCanvas* canvas, SkSurface* surface, int root, double dpr, double time,
                  double glassSurface, bool dark) {
  const auto editor = editMenuEditor();
  if (!editor || !peach_text::fontCollection()) {
    if (lastDrawnMenuRoot == root) {
      lastDrawnMenuRoot = -1;
      lastDrawnMenuBar = SkRect::MakeEmpty();
    }
    return;
  }
  auto& scene = peach_core_scene::sceneSlots();
  auto ancestor = editor;
  for (int steps = 0; ancestor && scene.resolve(ancestor) != root && steps < 512; ++steps) {
    const auto* rec = scene.record(ancestor);
    if (!rec || rec->parent == ancestor) { ancestor = PEACH_NODE_NONE; break; }
    ancestor = rec->parent;
  }
  if (!ancestor || scene.resolve(ancestor) != root) {
    if (lastDrawnMenuRoot == root) {
      lastDrawnMenuRoot = -1;
      lastDrawnMenuBar = SkRect::MakeEmpty();
    }
    return;
  }
  const auto& device = peach_core_scene::sceneDevice();
  if (adoptedMenuSlot < 0) {
    const auto anchor = editMenuAnchor(editor);
    if (!anchor) return;
    const double fields[]{anchor->x, anchor->y, anchor->width, anchor->height,
        double(menuOpensBelow(editor, *anchor))};
    std::copy_n(fields, 5, overlay + 1);
  }
  const double draw[]{peach::pointerLane(canvas), peach::pointerLane(surface),
      peach::pointerLane(peach_text::fontCollection().get()), dpr, device.safe_top,
      double(dark), glassSurface ? glassSurface : peach::pointerLane(surface), time, double(dark),
      0, 0, 0.5, 0, 1};
  drawMenu(draw);
  if (hasBar) {
    lastDrawnMenuRoot = root;
    lastDrawnMenuBar = SkRect::MakeXYWH(bar.x, bar.y, bar.width, bar.height).makeOutset(24, 24);
  }
}

}  // namespace peach_text_input
#endif

extern "C" {
EMSCRIPTEN_KEEPALIVE int peach_text_input_loupe_flags(int handle) {
  const auto* loupe = loupes.get(handle);
  return loupe ? 1 | (loupe->started ? 2 : 0) | (loupe->motion[15] ? 4 : 0) : 0;
}
void peach_text_input_loupe(SkCanvas* canvas, SkSurface* surface,
    double dpr, int handle, double now) {
  auto* loupe = loupes.get(handle);
  if (!loupe || !canvas || !surface || !std::isfinite(dpr) || dpr <= 0 ||
      !std::isfinite(loupe->x) || !std::isfinite(loupe->y) || !std::isfinite(now)) return;
  constexpr double halfWidth = 57.5, halfHeight = 42.5, zoom = 1.25;
  const double x = std::clamp(loupe->x, halfWidth + 8,
                              std::max(halfWidth + 8, surface->width() / dpr - 16 - halfWidth));
  peach_motion::stepLoupe(loupe->motion.data(), x, loupe->y, now);
  loupe->started = true;
  const double* state = loupe->motion.data();
  const double cx = state[2], cy = state[3], lx = state[4], ly = state[5] - 75;
  const int sx = std::max(0.0, std::floor((cx - halfWidth / zoom) * dpr));
  const int sy = std::max(0.0, std::floor((cy - halfHeight / zoom) * dpr));
  const int sw = std::min(static_cast<double>(surface->width()), std::ceil((cx + halfWidth / zoom) * dpr)) - sx;
  const int sh = std::min(static_cast<double>(surface->height()), std::ceil((cy + halfHeight / zoom) * dpr)) - sy;
  if (sw <= 0 || sh <= 0) return;
  auto snapshot = surface->makeImageSnapshot(SkIRect::MakeXYWH(sx, sy, sw, sh));
  if (!snapshot) return;
  const auto capsule = SkRRect::MakeRectXY(rectangle(lx - halfWidth, ly - halfHeight, 115, 85), halfHeight, halfHeight);
  SkPaint paint;
  canvas->save();
  canvas->clipRRect(capsule, SkClipOp::kIntersect, true);
  canvas->drawImageRect(snapshot, SkRect::MakeWH(snapshot->width(), snapshot->height()),
      rectangle(lx + (sx / dpr - cx) * zoom, ly + (sy / dpr - cy) * zoom,
                       sw / dpr * zoom, sh / dpr * zoom), SkSamplingOptions(), &paint,
      SkCanvas::kStrict_SrcRectConstraint);
  canvas->restore();
  paint.setColor4f({0.75f, 0.75f, 0.75f, 0.9f});
  paint.setStyle(SkPaint::kStroke_Style);
  paint.setStrokeWidth(1.5);
  paint.setAntiAlias(true);
  canvas->drawRRect(capsule, paint);
  paint.setColor4f({0, 0, 0, 0.25f});
  paint.setStrokeWidth(3);
  paint.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 4, true));
  canvas->drawRRect(capsule, paint);
}
}

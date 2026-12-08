#include <emscripten/emscripten.h>
#include <algorithm>
#include <cmath>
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
std::vector<double> input;
std::vector<Rect> hitRects;
std::vector<Command> commands;
Rect bar;
bool hasBar = false;
double radius = 0;
struct MenuItem {
  std::u16string action, label;
  std::optional<std::u16string> image;
  double section, shelf, opensSubmenu, symbol, submenu;
  bool hasImage() const { return image && !image->empty(); }
};
struct MenuText {
  std::shared_ptr<skia::textlayout::Paragraph> paragraph;
  std::vector<peach_text::SymbolPlaceholder> symbols;
  double x, y;
};
std::vector<MenuItem> items;
std::u16string menuText;
std::vector<MenuText> labels;
std::vector<double> menuRecords;
double menuDpr = 1;
double overlay[26] = {};
uint32_t menuId = 0;
peach_node guestEditor = PEACH_NODE_NONE;
std::vector<double> overlayRects;

peach_text::RunTypography menuStyle(int index, bool dark) {
  auto& registry = peach_text::fontRegistry();
  const auto platform = peach_text::textPlatform();
  const double size = index == 1 ? 12 : index == 0 ? 15 : 17;
  const double weight = index == 1 ? 500 : 400;
  const auto family = registry.defaultFamily(platform.android);
  peach_text::RunTypography run;
  run.base.color = dark ? peach_paragraph_program::Color{1, 1, 1, 1}
                        : peach_paragraph_program::Color{0, 0, 0, 1};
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
std::u16string codePoint(uint32_t point) {
  if (!point) return {};
  if (point <= 0xffff) return {static_cast<char16_t>(point)};
  point -= 0x10000;
  return {static_cast<char16_t>(0xd800 + (point >> 10)), static_cast<char16_t>(0xdc00 + (point & 1023))};
}
void drawMenuText(SkCanvas* canvas, const Command& command, bool dark, double* labelRect) {
  const auto& item = items[command.item];
  if (command.text == 2 && (!std::isfinite(item.submenu) || item.submenu == 0)) return;
  const auto point = [](double value) { return std::isfinite(value) ? static_cast<uint32_t>(value) : 0; };
  const auto text = command.text == 0 ? item.label : command.text == 2 ? codePoint(point(item.submenu))
      : item.hasImage() ? codePoint(point(item.symbol)) : item.label;
  const auto run = menuStyle(command.style, dark);
  const auto personality = menuPersonality();
  peach_paragraph_program::ParagraphStyle style;
  style.textStyle = run.base;
  style.textAlign = command.align == 1 ? 2 : command.align == 2 ? 1 : 0;
  style.disableSubpixel = true;
  style.disableHinting = style.deferOverlongWords = !personality.android;
  style.advanceRoundingScale = personality.android ? personality.scale : 0;
  peach_paragraph_program::Writer writer(style);
  const auto runs = peach_text::buildTextRuns(text, run, personality);
  peach_text::addTextWithFallbackRuns(writer, runs);
  const auto& bytes = writer.finish();
  auto paragraph = peach_text::buildProgram(peach_text::fontCollection(), bytes.data(), bytes.size());
  paragraph->layout(command.box.width);
  std::vector<skia::textlayout::LineMetrics> lines;
  paragraph->getLineMetrics(lines);
  const double baseline = lines.empty() ? 0 : lines[0].fBaseline;
  const double height = std::ceil(paragraph->getHeight() * menuDpr) / menuDpr;
  const double top = command.box.y + (command.box.height - height) / 2;
  const double x = command.align == 1 ? command.box.x : command.box.x - run.base.letterSpacing / 2;
  const double y = top + std::floor(baseline * menuDpr + 0.5) / menuDpr - baseline;
  paragraph->paint(canvas, x, y);
  if (command.text == 0) {
    labelRect[0] = 1;
    labelRect[1] = command.box.x; labelRect[2] = top;
    labelRect[3] = command.box.width; labelRect[4] = height;
  }
  if (!runs.symbols.empty()) labels.push_back({std::move(paragraph), runs.symbols, x, y});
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
const double* overlayLane() {
  overlay[22] = peach::pointerLane(overlayRects.data());
  overlay[24] = items.size();
  overlay[25] = peach::pointerLane(menuRecords.data());
  return overlay;
}

bool clearMenu() {
  const bool wasVisible = overlay[0] != 0;
  overlay[0] = 0;
  guestEditor = PEACH_NODE_NONE;
  overlay[11] = 0;
  overlay[21] = 0;
  overlayRects.clear();
  hasBar = false;
  hitRects.clear();
  items.clear();
  menuText.clear();
  menuRecords.clear();
  return wasVisible;
}

void publishMenuItems() {
  menuRecords.clear();
  menuRecords.reserve(items.size() * 11);
  for (const auto& item : items) {
    menuRecords.insert(menuRecords.end(), {item.section, item.shelf, item.opensSubmenu,
        item.symbol, item.submenu, peach::pointerLane(item.action.data()),
        static_cast<double>(item.action.size()), peach::pointerLane(item.label.data()),
        static_cast<double>(item.label.size()),
        item.image ? peach::pointerLane(item.image->data()) : 0,
        item.image ? static_cast<double>(item.image->size()) : -1});
  }
  ++overlay[20];
}

void setMenu(int count) {
  clearMenu();
  items.reserve(count);
  const auto* units = reinterpret_cast<const char16_t*>(input.data()) + (11 + count * 8) * 4;
  const auto read = [&](size_t length) {
    std::u16string value(units, length);
    units += length;
    return value;
  };
  for (int i = 0; i < count; ++i) {
    const double* row = input.data() + 11 + i * 8;
    auto action = read(row[5]), label = read(row[6]);
    std::optional<std::u16string> image;
    if (row[7] >= 0) image = read(row[7]);
    items.push_back({std::move(action), std::move(label), std::move(image),
                     row[0], row[1], row[2], row[3], row[4]});
  }
  for (const auto& item : items) menuText += item.label;
  for (const auto& item : items) {
    if (std::isfinite(item.symbol)) menuText += codePoint(item.symbol);
    if (std::isfinite(item.submenu)) menuText += codePoint(item.submenu);
  }
  peach_text::requestTextResources(menuText);
  overlay[0] = ++menuId;
  std::copy_n(input.data(), 10, overlay + 1);
  publishMenuItems();
}

bool publishRects(const double* rect, const double* rows, int count) {
  if (std::equal(rect, rect + 5, overlay + 11) && count * 9 == overlayRects.size() &&
      std::equal(rows, rows + count * 9, overlayRects.begin())) return false;
  std::copy_n(rect, 5, overlay + 11);
  overlayRects.assign(rows, rows + count * 9);
  overlay[21] = count;
  ++overlay[20];
  return true;
}
}

extern "C" {
EMSCRIPTEN_KEEPALIVE const double* peach_text_input_overlay_state(int operation, int allowed) {
  if (operation == 1) {
    const int count = input[10];
    if (count) {
      setMenu(count);
      overlay[23] = 1;
    } else {
      overlay[23] = clearMenu() ? 2 : 0;
    }
  } else if (operation == 2) {
    overlay[23] = clearMenu() ? 2 : 0;
  } else if (operation == 3) {
    if (!overlay[0]) return nullptr;
    const int count = input[5];
    const bool changed = publishRects(input.data(), input.data() + 6, count);
    if (changed) {
      hasBar = input[0] != 0;
      bar = {input[1], input[2], input[3], input[4]};
      hitRects.clear();
      for (int i = 0; i < count; ++i) {
        const auto* row = overlayRects.data() + i * 9;
        hitRects.push_back({row[0], row[1], row[2], row[3]});
      }
    }
  } else if (operation == 4) {
    std::copy_n(input.data(), 4, overlay + 16);
    if (peach_core_scene::sceneDevice().personality != PEACH_PERSONALITY_IOS) return nullptr;
  } else if (operation == 5 && (!allowed || !overlay[0])) {
    return nullptr;
  }
  return overlayLane();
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
      paged |= item.hasImage();
      const double itemWidth = item.hasImage() ? 36 :
          std::ceil(peach_text::measureTextWidth(item.label, {menuStyle(0, false), 0, {}, menuPersonality()})) + 32;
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
      const bool image = items[i].hasImage();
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
      const double section = items[first].section;
      while (at < count && (items[at].section == section ||
          (std::isnan(items[at].section) && std::isnan(section)))) ++at;
      const bool shelf = items[first].shelf > 0;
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

void drawMenuSymbols(SkCanvas* canvas, bool dark) {
  const float foreground = dark ? 1 : 0;
  for (const auto& label : labels) {
    const auto placeholders = label.paragraph->getRectsForPlaceholders();
    canvas->save();
    canvas->translate(label.x, label.y);
    for (size_t i = 0; i < label.symbols.size() && i < placeholders.size(); ++i) {
      const auto& symbol = label.symbols[i];
      const auto vector = peach_text::textSymbolVector(symbol.codePoint);
      if (!vector) continue;
      for (const auto& layer : vector->layers) {
        const auto rgba = layer.color.value_or(std::array{foreground, foreground, foreground, 1.f});
        peach_text_overlay::drawSymbol(canvas, placeholders[i].rect, symbol.fontSize,
            vector->y, vector->height, {rgba[0], rgba[1], rgba[2], rgba[3]}, layer.path);
      }
    }
    canvas->restore();
  }
  labels.clear();
}

int drawMenu(const double* input) {
  if (!overlay[0]) return 0;
  auto* canvas = peach::lanePointer<SkCanvas>(input[0]);
  auto* surface = peach::lanePointer<SkSurface>(input[1]);
  peach_text::setFontCollection(sk_ref_sp(peach::lanePointer<skia::textlayout::FontCollection>(input[2])));
  menuDpr = input[3];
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
  labels.clear();
  std::vector<double> rows(hitRects.size() * 9, 0);
  for (size_t i = 0; i < hitRects.size(); ++i) {
    const auto& rect = hitRects[i];
    const double values[] = {rect.x, rect.y, rect.width, rect.height};
    std::copy_n(values, 4, rows.data() + i * 9);
  }
  for (const auto& command : commands) {
    const auto& box = command.box;
    if (command.kind == 1) {
      paint.setColor4f({tint, tint, tint, panel ? 0.082f : dark ? 0.16f : 0.12f});
      canvas->drawRect(rectangle(box.x, box.y, box.width, box.height), paint);
    } else if (command.kind == 2) {
      paint.setColor4f({float(input[14]), float(input[15]), float(input[16]), float(input[17])});
      canvas->drawCircle(box.x + box.width / 2, box.y + box.height / 2, box.width / 2, paint);
    }
  }
  for (const auto& command : commands)
    if (command.kind == 3)
      drawMenuText(canvas, command, dark, rows.data() + static_cast<int>(command.item) * 9 + 4);
  drawMenuSymbols(canvas, dark);
  const double rect[] = {1, bar.x, bar.y, bar.width, bar.height};
  const bool changed = publishRects(rect, rows.data(), hitRects.size());
  overlayLane();
  return changed;
}
}

namespace peach_text_input {

void showEditMenu(peach_node node, bool canPaste) {
  bool ios = false, secure = false, fieldEditable = false, isFocused = false, selectionActive = false;
  auto inspect = editMenuHostHooks().inspectField;
  const bool hasField = inspect && inspect(node, &ios, &secure, &fieldEditable, &isFocused, &selectionActive);
  const bool one = !hasField && peach::one::hasTextControlSelection(node);
  if (!one && (!hasField || !ios || secure || !isFocused)) return;
  const bool editable = one || fieldEditable;
  clearMenu();
  static constexpr std::u16string_view titles[]{u"Cut", u"Copy", u"Paste"};
  if (editable) items.push_back({u"cut", std::u16string(titles[0]), {}, NAN, 0, 0, 0, 0});
  items.push_back({u"copy", std::u16string(titles[1]), {}, NAN, 0, 0, 0, 0});
  if (editable && canPaste)
    items.push_back({u"paste", std::u16string(titles[2]), {}, NAN, 0, 0, 0, 0});
  guestEditor = node;
  overlay[0] = ++menuId;
  std::fill_n(overlay + 1, 10, 0);
  publishMenuItems();
}

void dismissEditMenu(peach_node editor) {
  if (editor && editor == guestEditor) clearMenu();
}

peach_node editMenuEditor() {
  bool ios = false, secure = false, fieldEditable = false, isFocused = false, selectionActive = false;
  auto inspect = editMenuHostHooks().inspectField;
  const bool hasField = inspect && inspect(guestEditor, &ios, &secure, &fieldEditable, &isFocused, &selectionActive);
  if (!hasField && peach::one::hasTextControlSelection(guestEditor)) return guestEditor;
  return hasField && isFocused && selectionActive ? guestEditor : PEACH_NODE_NONE;
}

int hitEditMenu(double x, double y) {
  if (!editMenuEditor() || !hasBar) return -1;
  for (size_t i = 0; i < hitRects.size(); ++i) {
    if (!inside(hitRects[i], x, y)) continue;
    if (items[i].action == u"cut") return int(EditMenuAction::cut);
    if (items[i].action == u"copy") return int(EditMenuAction::copy);
    return int(EditMenuAction::paste);
  }
  return inside(bar, x, y, 6) ? -2 : -1;
}

void drawEditMenu(SkCanvas* canvas, SkSurface* surface, int root, double dpr, double time) {
  const auto editor = editMenuEditor();
  if (!editor || !peach_text::fontCollection()) return;
  auto& scene = peach_core_scene::sceneSlots();
  auto ancestor = editor;
  while (ancestor && scene.resolve(ancestor) != root) ancestor = scene.record(ancestor)->parent;
  if (!ancestor) return;
  const auto anchor = editMenuAnchor(editor);
  if (!anchor) return;
  const auto& device = peach_core_scene::sceneDevice();
  const double fallbackBottom = device.height - device.safe_bottom;
  auto kbBottom = editMenuHostHooks().keyboardBottom;
  const double bottom = kbBottom ? kbBottom(editor, fallbackBottom) : fallbackBottom;
  const double fields[]{anchor->x, anchor->y, anchor->width, anchor->height,
      double(bottom - (anchor->y + anchor->height) > anchor->y - device.safe_top)};
  std::copy_n(fields, 5, overlay + 1);
  const double draw[]{peach::pointerLane(canvas), peach::pointerLane(surface),
      peach::pointerLane(peach_text::fontCollection().get()), dpr, device.safe_top,
      double(device.dark), peach::pointerLane(surface), time, double(device.dark),
      0, 0, 0, 0, 1, 0, 0, 0, 0};
  drawMenu(draw);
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
  if (!loupe) return;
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

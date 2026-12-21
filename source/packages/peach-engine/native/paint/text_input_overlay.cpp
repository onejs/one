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
uint32_t activeActionMask = 0;
int adoptedMenuSlot = -1;
int lastDrawnMenuRoot = -1;
SkRect lastDrawnMenuBar = SkRect::MakeEmpty();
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
  if (!point || point > 0x10ffff) return {};
  if (point <= 0xffff) return {static_cast<char16_t>(point)};
  point -= 0x10000;
  return {static_cast<char16_t>(0xd800 + (point >> 10)), static_cast<char16_t>(0xdc00 + (point & 1023))};
}
void drawMenuText(SkCanvas* canvas, const Command& command, bool dark, double* labelRect) {
  if (!canvas || !std::isfinite(command.item) || command.item < 0) return;
  const size_t itemIndex = static_cast<size_t>(command.item);
  if (itemIndex >= items.size()) return;
  const auto& item = items[itemIndex];
  if (command.text == 2 && (!std::isfinite(item.submenu) || item.submenu == 0)) return;
  const auto point = [](double value) -> uint32_t {
    return std::isfinite(value) && value >= 0 && value <= 0x10ffff ? static_cast<uint32_t>(value) : 0;
  };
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
  if (!paragraph) return;
  paragraph->layout(command.box.width);
  std::vector<skia::textlayout::LineMetrics> lines;
  paragraph->getLineMetrics(lines);
  const double baseline = lines.empty() ? 0 : lines[0].fBaseline;
  const double dpr = std::isfinite(menuDpr) && menuDpr > 0 ? menuDpr : 1.0;
  const double height = std::ceil(paragraph->getHeight() * dpr) / dpr;
  const double top = command.box.y + (command.box.height - height) / 2;
  const double x = command.align == 1 ? command.box.x : command.box.x - run.base.letterSpacing / 2;
  const double y = top + std::floor(baseline * dpr + 0.5) / dpr - baseline;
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
  activeActionMask = 0;
  adoptedMenuSlot = -1;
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
  if (count < 0 || input.size() < 11 + static_cast<size_t>(count) * 8) return;
  items.reserve(count);
  const auto* units = reinterpret_cast<const char16_t*>(input.data()) + (11 + static_cast<size_t>(count) * 8) * 4;
  const auto* unitsEnd = reinterpret_cast<const char16_t*>(input.data() + input.size());
  bool truncated = false;
  const auto read = [&](double rawLength) -> std::u16string {
    if (!std::isfinite(rawLength) || rawLength < 0) {
      truncated = true;
      return {};
    }
    const size_t length = static_cast<size_t>(rawLength);
    if (units > unitsEnd || length > static_cast<size_t>(unitsEnd - units)) {
      truncated = true;
      return {};
    }
    std::u16string value(units, length);
    units += length;
    return value;
  };
  for (int i = 0; i < count; ++i) {
    const double* row = input.data() + 11 + i * 8;
    auto action = read(row[5]), label = read(row[6]);
    std::optional<std::u16string> image;
    if (std::isfinite(row[7]) && row[7] >= 0) image = read(row[7]);
    if (truncated) {
      clearMenu();
      return;
    }
    items.push_back({std::move(action), std::move(label), std::move(image),
                     row[0], row[1], row[2], row[3], row[4]});
  }
  for (const auto& item : items) menuText += item.label;
  for (const auto& item : items) {
    if (std::isfinite(item.symbol) && item.symbol >= 0 && item.symbol <= 0x10ffff)
      menuText += codePoint(static_cast<uint32_t>(item.symbol));
    if (std::isfinite(item.submenu) && item.submenu >= 0 && item.submenu <= 0x10ffff)
      menuText += codePoint(static_cast<uint32_t>(item.submenu));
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
    const int count = input.size() > 10 && std::isfinite(input[10]) && input[10] > 0
        ? static_cast<int>(input[10]) : 0;
    if (count) {
      setMenu(count);
      overlay[23] = 1;
    } else {
      overlay[23] = clearMenu() ? 2 : 0;
    }
  } else if (operation == 2) {
    overlay[23] = clearMenu() ? 2 : 0;
  } else if (operation == 3) {
    if (!overlay[0] || input.size() < 6 || !std::isfinite(input[5]) || input[5] < 0) return nullptr;
    const int count = static_cast<int>(input[5]);
    if (input.size() < 6 + static_cast<size_t>(count) * 9) return nullptr;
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
    if (input.size() < 4) return nullptr;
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
  if (!overlay[0] || !input) return 0;
  auto* canvas = peach::lanePointer<SkCanvas>(input[0]);
  auto* surface = peach::lanePointer<SkSurface>(input[1]);
  if (!canvas || !surface) return 0;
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
  for (const auto& command : commands) {
    if (command.kind == 3 && std::isfinite(command.item) && command.item >= 0) {
      const size_t itemIndex = static_cast<size_t>(command.item);
      if (itemIndex < hitRects.size())
        drawMenuText(canvas, command, dark, rows.data() + itemIndex * 9 + 4);
    }
  }
  drawMenuSymbols(canvas, dark);
  const double rect[] = {1, bar.x, bar.y, bar.width, bar.height};
  const bool changed = publishRects(rect, rows.data(), hitRects.size());
  overlayLane();
  return changed;
}
}

namespace peach_text_input {
namespace {
constexpr uint32_t kMenuCut = 1u << 0;
constexpr uint32_t kMenuCopy = 1u << 1;
constexpr uint32_t kMenuPaste = 1u << 2;
constexpr uint32_t kMenuSelectWord = 1u << 3;
constexpr uint32_t kMenuSelectAll = 1u << 4;

void populateMenuItems(uint32_t mask) {
  items.clear();
  menuText.clear();
  if (mask & kMenuCut) items.push_back({u"cut", u"Cut", {}, NAN, 0, 0, 0, 0});
  if (mask & kMenuCopy) items.push_back({u"copy", u"Copy", {}, NAN, 0, 0, 0, 0});
  if (mask & kMenuSelectWord) items.push_back({u"selectWord", u"Select", {}, NAN, 0, 0, 0, 0});
  if (mask & kMenuSelectAll) items.push_back({u"selectAll", u"Select All", {}, NAN, 0, 0, 0, 0});
  if (mask & kMenuPaste) items.push_back({u"paste", u"Paste", {}, NAN, 0, 0, 0, 0});
  for (const auto& item : items) menuText += item.label;
  if (!menuText.empty()) peach_text::requestTextResources(menuText);
  activeActionMask = mask;
  publishMenuItems();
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

void showEditMenu(peach_node node, bool canPaste) {
  bool ios = false, secure = false, fieldEditable = false, isFocused = false,
       selectionActive = false, coversAll = false;
  size_t valueLength = 0;
  auto inspect = editMenuHostHooks().inspectField;
  const bool hasField = inspect &&
      inspect(node, &ios, &secure, &fieldEditable, &isFocused, &selectionActive, &valueLength, &coversAll);
  const bool one = !hasField && peach::one::hasTextControlSelection(node);
  if (!one && (!hasField || !ios || secure || !isFocused)) return;
  const bool editable = one || fieldEditable;
  uint32_t mask = 0;
  if (one || selectionActive) {
    if (editable) mask |= kMenuCut;
    mask |= kMenuCopy;
    if (editable && canPaste) mask |= kMenuPaste;
    if (!one && valueLength > 0 && !coversAll) mask |= kMenuSelectAll;
  } else {
    if (valueLength > 0) mask |= kMenuSelectWord | kMenuSelectAll;
    if (editable && canPaste) mask |= kMenuPaste;
  }
  const peach_node previous = guestEditor;
  if (!mask) {
    if (clearMenu()) markEditMenuDirty(previous);
    return;
  }
  const auto anchor = editMenuAnchor(node);
  if (!anchor) return;
  clearMenu();
  populateMenuItems(mask);
  guestEditor = node;
  overlay[0] = ++menuId;
  std::fill_n(overlay + 1, 10, 0);
  const auto& device = peach_core_scene::sceneDevice();
  const double safeTop = device.safe_top > 0 ? device.safe_top : 20;
  const double below = double(anchor->y - 15 - 44 < safeTop + 16);
  const double fields[]{anchor->x, anchor->y, anchor->width, anchor->height, below};
  std::copy_n(fields, 5, overlay + 1);
  if (peach_text::fontCollection()) {
    layoutMenu(false, int(below), {anchor->x, anchor->y, anchor->width, anchor->height},
               device.width, device.height, device.safe_top > 0 ? device.safe_top : 20);
  }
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
  if (!hasBar && !items.empty() && peach_text::fontCollection()) {
    const auto& device = peach_core_scene::sceneDevice();
    layoutMenu(false, int(overlay[5]), {overlay[1], overlay[2], overlay[3], overlay[4]},
               device.width, device.height, device.safe_top > 0 ? device.safe_top : 20);
  }
  if (!hasBar) return -1;
  const size_t hitCount = std::min(hitRects.size(), items.size());
  for (size_t i = 0; i < hitCount; ++i) {
    if (!inside(hitRects[i], x, y)) continue;
    if (items[i].action == u"cut") return int(EditMenuAction::cut);
    if (items[i].action == u"copy") return int(EditMenuAction::copy);
    if (items[i].action == u"selectWord") return int(EditMenuAction::selectWord);
    if (items[i].action == u"selectAll") return int(EditMenuAction::selectAll);
    return int(EditMenuAction::paste);
  }
  return inside(bar, x, y, 6) ? -2 : -1;
}

bool peach_text_edit_menu_any() {
  return (guestEditor != PEACH_NODE_NONE && activeActionMask != 0) || adoptedMenuSlot >= 0;
}

std::vector<double> peach_text_edit_menu_pack(int slot) {
  const auto editor = editMenuEditor();
  if (!editor || !activeActionMask) return {};
  if (adoptedMenuSlot >= 0 ? adoptedMenuSlot != slot
                           : peach_core_scene::sceneSlots().resolve(editor) != slot)
    return {};
  return {overlay[1], overlay[2], overlay[3], overlay[4], overlay[5], double(activeActionMask)};
}

void peach_text_edit_menu_adopt(int slot, const uint8_t* bytes, size_t length) {
  if (bytes && length == 6 * sizeof(double)) {
    std::array<double, 6> packed{};
    std::memcpy(packed.data(), bytes, sizeof packed);
    const uint32_t mask = std::isfinite(packed[5]) && packed[5] >= 0
        ? static_cast<uint32_t>(packed[5]) : 0u;
    if (!mask) {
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
    populateMenuItems(mask);
    adoptedMenuSlot = slot;
    guestEditor = node;
    overlay[0] = ++menuId;
    std::fill_n(overlay + 1, 10, 0);
    std::copy_n(packed.data(), 5, overlay + 1);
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
    const double safeTop = device.safe_top > 0 ? device.safe_top : 20;
    const double fields[]{anchor->x, anchor->y, anchor->width, anchor->height,
        double(anchor->y - 15 - 44 < safeTop + 16)};
    std::copy_n(fields, 5, overlay + 1);
  }
  const double draw[]{peach::pointerLane(canvas), peach::pointerLane(surface),
      peach::pointerLane(peach_text::fontCollection().get()), dpr, device.safe_top,
      double(dark), glassSurface ? glassSurface : peach::pointerLane(surface), time, double(dark),
      0, 0, 0.5, 0, 1, 0, 0, 0, 0};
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

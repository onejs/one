#include "text_input_visual.h"
#include "text_input_paint.h"
#include "paint_facts.h"
#include "../scene_table.h"
#include "../text/metric_policy.h"
#include "../text/selection_geometry.h"
#include "../core/style/color_parse.h"
#include "../core/style/layout_style.h"
#include "../core/scene_slots.h"
#include "../core/one_surface.h"
#include "../core/scene_client.h"
#include "../core/uikit_commit.h"
#ifndef PEACH_STANDALONE_PAINT
#include "../core/input/text_input_runtime.h"
#endif
#include "../core/node_record_columns.h"
#include "../core/style/text_style.h"
#include "../core/style/style_store.h"
#include "../core/style/visual_style.h"
#include "../paint/boundary_policy.h"
#include "../text/font_extras.h"
#include "../text/paragraph_build.h"
#include "../text/typography.h"
#include "../text/attributed_paragraph.h"
#include "../pointer_lane.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

#include "include/core/SkBlurTypes.h"
#include "include/core/SkCanvas.h"
#include "include/core/SkMaskFilter.h"
#include "include/core/SkPaint.h"
#include "include/core/SkRRect.h"

namespace peach_text_input {

void CaretBlink::setOpacity(double opacity) {
  if (opacity_ == opacity) return;
  opacity_ = opacity;
  ++ticks_;
}

void CaretBlink::restart(double now, bool pinned, bool resetTicks) {
  if (resetTicks) {
    opacity_ = 1;
    ticks_ = 0;
  }
  setOpacity(1);
  epoch_ = pinned ? -1 : now;
}

double CaretBlink::phase(double now) const {
  return epoch_ < 0 ? -1 : std::fmod(now - epoch_, 1000);
}

double CaretBlink::step(double now) {
  const double time = phase(now);
  if (time < 0) return -1;
  const double step = time < 537.5 ? -1 : time < 650 ? std::floor((time - 537.5) / 37.5)
                            : time < 887.5 ? 3 : std::floor((time - 737.5) / 37.5);
  setOpacity(std::abs(step - 3) * 0.25);
  const double next = step < 3 ? 575 + step * 37.5
                              : step == 3 ? 887.5 : 925 + (step - 4) * 37.5;
  return next - time;
}

CaretScroll scrollCaret(double x, double top, double height, double textX, double textY,
                        double textHeight, double width, double frameHeight, double left,
                        double right, double insetTop, double bottom, double scrollX,
                        double scrollY) {
  const double caretLeft = textX + x - 1 - scrollX;
  const double caretTop = textY + top - scrollY;
  CaretScroll next{scrollX, scrollY};
  if (caretLeft + 2 > width - right)
    next.x = scrollX + (caretLeft + 2 - (width - right));
  else if (caretLeft < left)
    next.x = std::max(0.0, scrollX - (left - caretLeft));
  const double maxY = std::max(0.0, textY + textHeight + bottom - frameHeight);
  if (caretTop + height > frameHeight - bottom)
    next.y = std::min(maxY, scrollY + (caretTop + height - (frameHeight - bottom)));
  else if (caretTop < insetTop)
    next.y = std::max(0.0, scrollY - (insetTop - caretTop));
  return next;
}

}  // namespace peach_text_input

extern "C" void peach_text_style_read(int, int);
extern "C" uintptr_t peach_text_family_ptr(int);

namespace {
peach_text_input::CaretBlink blink;
constexpr char iosCaretTint[] = "#426bf2";
std::unordered_map<int, peach_text_input::CaretPaint> caretPaint;
std::unordered_map<int, double> clearFonts;
uint64_t cursorNode = 0, paintedNode = 0, scrollNode = 0;
int cursorPosition = 0;
bool cursorHasRenderer = false;
double paintedRect[4] = {}, scrollX = 0, scrollY = 0;
std::vector<double> geometry;
double caretRect[4];
extern "C" uint64_t peach_scene_node_handle(int);
extern "C" void peach_scene_mark_paint_dirty(int, int, int);
extern "C" int peach_scene_node_valid(uint64_t);
extern "C" uintptr_t peach_scene_slots_lanes(int);
extern "C" const double* peach_paint_selection_record(uint64_t);
extern "C" const double* peach_selection_query(uint64_t, int, int, int, double, double);
int integer(int slot, int field) {
  const auto* data = reinterpret_cast<const int32_t*>(peach_scene_slots_lanes(1));
  return data[slot * peach_scene::kI32Stride + field];
}
double number(int slot, int field) {
  const auto* data = reinterpret_cast<const double*>(peach_scene_slots_lanes(2));
  return data[slot * peach_scene::kF64Stride + field];
}

// a color prop: a css string, a processed argb integer or a dynamic pair
void propColor(const peach_paint::PaintValue& value, bool dark, float rgba[4]) {
  std::fill_n(rgba, 4, 0);
  if (value.kind == peach_paint::kObject) {
    const auto& scalar = value.get("val");
    const auto& variable = value.get("variable");
    if (scalar.defined() && scalar.kind != peach_paint::kNull) { propColor(scalar, dark, rgba); return; }
    if (variable.kind == peach_paint::kString) { propColor(variable, dark, rgba); return; }
    const auto& dynamic = value.get("dynamic");
    propColor((dynamic.defined() ? dynamic : value).get(dark ? "dark" : "light"), dark, rgba);
  } else if (value.kind == peach_paint::kNumber) {
    const auto argb = static_cast<uint32_t>(static_cast<int64_t>(value.number));
    rgba[0] = ((argb >> 16) & 255) / 255.0f;
    rgba[1] = ((argb >> 8) & 255) / 255.0f;
    rgba[2] = (argb & 255) / 255.0f;
    rgba[3] = (argb >> 24) / 255.0f;
  } else if (value.kind == peach_paint::kString) {
    peach_style_store::parseCssColor(value.text, rgba);
  }
}

SkPaint fill(double r, double g, double b, double a) {
  SkPaint paint;
  paint.setColor4f({static_cast<float>(r), static_cast<float>(g), static_cast<float>(b),
                    static_cast<float>(a)});
  paint.setAntiAlias(true);
  return paint;
}
}  // namespace

namespace peach_text_input {
const double* visualBufferData() { return geometry.data(); }
}

extern "C" {
EMSCRIPTEN_KEEPALIVE double* peach_text_input_visual_buffer(int size) {
  geometry.resize(size);
  return geometry.data();
}
static void paintHighlight(SkCanvas* canvas, double x, double y,
                                                     double r, double g, double b, double a,
                                                     double outset, int count, const double* rects) {
  const SkPaint paint = fill(r, g, b, a);
  for (int i = 0; i < count; ++i) {
    const double* rect = rects + i * 4;
    const double left = x + rect[0], top = y + rect[1] - outset;
    canvas->drawRect(SkRect::MakeLTRB(left, top, left + rect[2],
                                     top + (rect[3] + outset * 2)), paint);
  }
}

static void paintHandles(SkCanvas* canvas, double x, double y,
                                                   double r, double g, double b, double a,
                                                   int iosInput, int tinted, double radius, const double* p,
                                                   bool field) {
  SkPaint knob = fill(r, g, b, a);
  SkPaint stem = knob;
  stem.setStyle(SkPaint::kStroke_Style);
  stem.setStrokeWidth(2);
  stem.setStrokeCap(iosInput ? SkPaint::kRound_Cap : SkPaint::kButt_Cap);
  SkPaint shadow = fill(0, 0, 0, 0.3);
  if (iosInput) shadow.setMaskFilter(SkMaskFilter::MakeBlur(kNormal_SkBlurStyle, 8, true));
  auto drawKnob = [&](double cx, double cy) {
    if (iosInput) canvas->drawCircle(cx, cy + 2, radius, shadow);
    canvas->drawCircle(cx, cy, radius, knob);
  };
  if (p[0]) {
    const double hx = x + (p[5] && iosInput ? p[6] : p[1]);
    const double inset = field ? 1 : iosInput ? 1.0 / 3 : 0;
    if (tinted) {
      knob.setAlphaf(1);
      stem.setAlphaf(1);
    }
    canvas->drawLine(hx, y + p[2] + inset, hx, y + p[2] + p[4] - inset, stem);
    if (p[5]) drawKnob(x + p[6], y + p[7]);
  }
  if (p[8]) {
    const double hx = x + (p[13] ? p[14] : p[9] + p[11]);
    const double inset = iosInput ? 1 : 0;
    if (p[16]) {
      canvas->save();
      canvas->clipRect(SkRect::MakeLTRB(x, y, x + p[17], y + p[18]), SkClipOp::kIntersect, false);
    }
    knob.setColor4f({static_cast<float>(r), static_cast<float>(g), static_cast<float>(b),
                     tinted ? 1.0f : static_cast<float>(a)});
    stem.setColor4f(knob.getColor4f());
    canvas->drawLine(hx, y + p[10] + inset, hx, y + p[10] + p[12] - inset, stem);
    if (p[13]) drawKnob(x + p[14], y + p[15]);
    if (p[16]) canvas->restore();
  }
}

static double* paintCaret(SkCanvas* canvas, double textX,
                                                         double textY, double x, double top,
                                                         double height, double r, double g,
                                                         double b, double opacity, double dpr) {
  SkPaint paint = fill(r, g, b, opacity);
  const double left = textX + x - 1;
  const double y = textY + top;
  const double right = left + 2;
  const double bottom = y + height;
  const SkMatrix matrix = canvas->getTotalMatrix();
  double minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
  for (int i = 0; i < 4; ++i) {
    const double px = i & 1 ? right : left;
    const double py = i & 2 ? bottom : y;
    const double mappedX = (matrix[0] * px + matrix[1] * py + matrix[2]) / dpr;
    const double mappedY = (matrix[3] * px + matrix[4] * py + matrix[5]) / dpr;
    minX = std::min(minX, mappedX);
    minY = std::min(minY, mappedY);
    maxX = std::max(maxX, mappedX);
    maxY = std::max(maxY, mappedY);
  }
  caretRect[0] = minX;
  caretRect[1] = minY;
  caretRect[2] = maxX - minX;
  caretRect[3] = maxY - minY;
  canvas->drawRRect(SkRRect::MakeRectXY(SkRect::MakeLTRB(left, y, right, bottom), 1, 1), paint);
  return caretRect;
}
}

namespace peach_text_input {
bool isFocused(int slot) { return slot >= 0 && cursorNode == peach_scene_node_handle(slot); }
bool holdsCaret(int slot) {
  if (!cursorNode && caretPaint.empty()) return false;
  const int owner = textFieldOwner(slot);
  return isFocused(owner) || caretPaint.contains(slot) ||
      (owner != slot && owner >= 0 && caretPaint.contains(owner));
}
double importedClearFont(int text) {
  if (clearFonts.empty()) return 0;
  const auto found = clearFonts.find(text);
  return found == clearFonts.end() ? 0 : found->second;
}
uint64_t editingPaintKey(int slot) {
  uint64_t key = 0;
  const auto mix = [&key](double value) {
    uint64_t bits;
    std::memcpy(&bits, &value, sizeof bits);
    key = ((key ? key : 14695981039346656037ULL) ^ bits) * 1099511628211ULL;
  };
  const auto& facts = peach_paint::nodeFacts(slot);
  if (facts.flags & peach_paint::kNodeSelection) {
    mix(facts.selectionStart);
    mix(facts.selectionEnd);
    mix((facts.flags & peach_paint::kNodeSelectionHidden) != 0);
  }
  if (const auto caret = caretPaint.find(slot); caret != caretPaint.end())
    for (const double value : caret->second) mix(value);
  if (const double font = importedClearFont(slot)) mix(font);
  return key;
}
bool isField(int slot) {
  return slot >= 0 && (peach_paint::nodeFacts(slot).flags & peach_paint::kNodeTextInput);
}
// a field's own text. a background view or an icon can come before it
static int textChild(int field) {
  int child = integer(field, peach_scene::kFirstChild);
  while (child >= 0 && peach_paint::nodeFacts(child).kind != peach_paint::paintField("text"))
    child = integer(child, peach_scene::kNextSibling);
  return child;
}
int textFieldOwner(int paragraph) {
  if (isField(paragraph)) return paragraph;
  if (peach_paint::nodeFacts(paragraph).kind != peach_paint::paintField("text")) return -1;
  const int parent = integer(paragraph, peach_scene::kParent);
  return isField(parent) ? parent : -1;
}
bool ownsString(int slot) {
  const auto& facts = peach_paint::nodeFacts(slot);
  return (facts.flags & peach_paint::kNodeTextContent) &&
         facts.kind != peach_paint::paintField("text") &&
         (integer(slot, peach_scene::kFirstChild) < 0 ||
          (facts.flags & peach_paint::kNodePlaceholder));
}
void prepareSelection(int slot, const double* paragraph, double* out) {
  using namespace peach_paint;
  using namespace peach_text;
  using namespace peach_style_store;
  const auto& device = peach_core_scene::sceneDevice();
  const bool ios = device.personality != PEACH_PERSONALITY_ANDROID;
  const bool dark = device.dark != 0;
  const double scale = device.scale;
  const int fieldOwner = textFieldOwner(slot);
  const int parent = fieldOwner == slot ? -1 : fieldOwner;
  const bool input = fieldOwner >= 0;
  const auto& props = nodeProps(fieldOwner);
  const auto& selection = props.get("selectionColor");
#ifdef PEACH_STANDALONE_PAINT
  const bool guestLine = false;
  const float* guestTint = nullptr;
#else
  const auto editor = input ? peach_scene_node_handle(fieldOwner) : PEACH_NODE_NONE;
  const bool guest = input && peach_uikit::ownsEditor(editor);
  const auto* guestTint = guest ? visualTintColor(fieldOwner, dark) : nullptr;
  // a React Native text view carries no multiline prop, only its control record does
  const bool guestLine = input && peach_uikit::ownsLineEditor(editor);
#endif
  const bool tinted = guestTint || (selection.kind != kNull && selection.kind != kUndefined);
  peach_text_style_read(slot, dark);
  const double* t = outputBuffer();
  const std::string family = t[kTOutHasFontFamily]
      ? std::string(reinterpret_cast<const char*>(peach_text_family_ptr(slot)), t[kTOutFontFamilyLen]) : "";
  const bool swift = policyTrue(policyStyle(slot, "_swiftUIText")) ||
      (!input && policyTrue(policyStyle(slot, "selectable")));
  // a UIKit text field draws its text in a child
  const bool field = (fieldOwner == slot && !props.get("multiline").truthy()) ||
      (guestLine && !layoutStyleFlag(fieldOwner, peach_style_store::field("_textKitLeadingAbove"))) ||
      policyTrue(policyStyle(slot, "_fieldLine"));
  const bool readonly = ios && swift;
  const auto& registry = fontRegistry();
  const double fontSize = t[kTOutFontSize];
  const bool androidMetrics = input && !ios && registry.system(family, true);
  AndroidLineMetrics metrics{};
  if (androidMetrics) {
    const bool compose = policyTrue(policyStyle(slot, "_composeText"));
    const auto& size = policyStyle(slot, "_androidTextSize");
    const double rounded = androidFontSize(fontSize, 1, compose || size.text == "sp"
        ? AndroidTextSize::kFractional : size.text == "dimension" ? AndroidTextSize::kDimension
                                                               : AndroidTextSize::kTextAttributes, scale);
    metrics = androidSystemMetrics(rounded * scale, 1 / scale,
        t[kTOutHasLineHeight] ? t[kTOutLineHeight] : NAN,
        !t[kTOutHasIncludeFontPadding] || t[kTOutIncludeFontPadding]);
  }
  double natural = NAN;
  if (ios) {
    if (t[kTOutHasLineHeight]) natural = t[kTOutLineHeight];
    else {
      const double size = t[kTOutHasFontSize] && fontSize > 0 ? fontSize : 16;
      if (registry.system(family, false)) natural = iosSystemLineHeight(size);
      else if (const auto face = registry.metrics(family,
          t[kTOutHasFontWeight] ? std::optional<double>(t[kTOutFontWeight]) : std::nullopt,
          t[kTOutHasFontStyle] ? std::optional<bool>(t[kTOutFontStyle] != 0) : std::nullopt, false))
        natural = iosNaturalLineHeight(face->ascender, face->descender, face->unitsPerEm, size);
    }
  }
  double pad[4] = {}, inset[4] = {};
  if (parent >= 0) {
    peach_text::settledContentInsets(parent, pad);
    const auto border = borderBox(parent, dark);
    for (int i = 0; i < 4; ++i) pad[i] -= border.widths[i];
  }
  peach_text::settledContentInsets(slot, inset);
  const auto* values = peach_core_scene::sceneRecordValues(slot);
  const double clip = values[peach_core_scene::kSelectionTrailingHandleClipped];
  const bool clipped = field && (std::isnan(clip)
      ? policyTrue(nodeProps(slot).get("__peachSelectionTrailingHandleClipped")) : clip != 0);
  std::fill_n(out, kSelectionRecordSize, 0);
  out[0] = paragraph[0]; out[1] = paragraph[1];
  out[2] = androidMetrics; out[3] = metrics.height;
  out[4] = metrics.paddingTop; out[5] = metrics.paddingBottom;
  out[6] = natural; out[7] = scale;
  out[8] = pad[3]; out[9] = pad[1];
  out[10] = paragraph[2] != 0 ? paragraph[2] : number(slot, peach_scene::kWidth);
  out[11] = ios; out[12] = swift; out[13] = tinted;
  out[14] = policyTrue(props.get("caretHidden")); out[15] = clipped;
  out[16] = inset[3]; out[17] = inset[1];
  out[18] = !out[0] ? 0 : out[1]
      ? peach::lanePointer<AttributedParagraph>(out[0])->height()
      : peach::lanePointer<skia::textlayout::Paragraph>(out[0])->getHeight();
  float highlight[4], handle[4], cursor[4];
  const char* activation = dark ? "#80cbc4" : "#008577";
  if (ios) {
    peach_style_store::parseCssColor("#146fe1", handle);
    peach_style_store::parseCssColor(iosCaretTint, cursor);
    peach_style_store::parseCssColor(dark ? "rgba(0,84,166,0.35)" : "rgba(0,84,166,0.2)", highlight);
    if (tinted) {
      if (guestTint) std::copy_n(guestTint, 4, cursor);
      else propColor(selection, dark, cursor);
      if (!readonly) {
        std::copy_n(cursor, 4, handle);
        std::copy_n(cursor, 3, highlight);
      }
    }
  } else {
    peach_style_store::parseCssColor(activation, highlight);
    highlight[3] = 0.4f;
    if (tinted) propColor(selection, dark, highlight);
    const auto control = [&](const char* name, float* rgba) {
      peach_style_store::parseCssColor(activation, rgba);
      const auto& value = props.get(name);
      if (value.kind == kNull) return;
      if (value.defined()) propColor(value, dark, rgba);
      else if (tinted) propColor(selection, dark, rgba);
    };
    control("selectionHandleColor", handle);
    control("cursorColor", cursor);
  }
  std::copy_n(highlight, 4, out + 19);
  std::copy_n(handle, 4, out + 23);
  std::copy_n(cursor, 4, out + 27);
  out[31] = pad[0]; out[32] = pad[2];
  if (ios && input) {
    if (field) setSelectionSpan(out, kTextFieldSpan);
    else if (props.get("multiline").truthy() || policyStyle(slot, "_textViewBlock").truthy() ||
             layoutStyleFlag(fieldOwner, peach_style_store::field("_textKitLeadingAbove")))
      setSelectionSpan(out, kTextViewSpan);
  }
}

// the react native host's rn_edit_text_material.xml wraps the density-qualified
// assets in 4dp horizontal and 7dp bottom insets. its enabled branch resolves to
// the activated 2dp band in both the idle and focused api 37 probes; disabled
// explicit-null inputs restore appcompat's raw black default asset, whose upper
// 1dp band the api 37 light probe measures. native clearColorFilter restores a
// stateful theme drawable: an explicit null takes the appcompat activity's
// colorControlActivated, and no prop at all draws nothing.
void paintUnderline(SkCanvas* canvas, int slot, double x, double y, double w, double h,
                    double opacity) {
  const auto& device = peach_core_scene::sceneDevice();
  if (device.personality != PEACH_PERSONALITY_ANDROID || !isField(slot)) return;
  const bool dark = device.dark != 0;
  const auto& props = peach_paint::nodeProps(slot);
  const auto& color = props.get("underlineColorAndroid");
  if (color.kind == peach_paint::kUndefined) return;
  const auto& editable = props.get("editable");
  const bool disabled = editable.kind == peach_paint::kBoolean && editable.number == 0;
  float rgba[4] = {0, 0, 0, 0};
  if (color.kind != peach_paint::kNull) propColor(color, dark, rgba);
  else if (disabled) rgba[3] = 1;
  else peach_style_store::parseCssColor(dark ? "#80cbc4" : "#008577", rgba);
  if (rgba[3] <= 0.001) return;
  const double left = x + 4, right = x + w - 4, bottom = y + h - 7;
  const double lineBottom = disabled ? bottom - 1 : bottom;
  if (right <= left || lineBottom <= y) return;
  SkPaint paint;
  paint.setColor4f({rgba[0], rgba[1], rgba[2], static_cast<float>(rgba[3] * std::min(opacity, 1.0))});
  paint.setAntiAlias(false);
  canvas->drawRect(SkRect::MakeLTRB(left, bottom - 2, right, lineBottom), paint);
}
#ifndef PEACH_STANDALONE_PAINT
// where centred or trailing text starts in a box wider than it
static double alignedStart(int slot, bool dark) {
  peach_text::SelectionStyle style;
  peach_text_style_read(slot, dark);
  style.textStyle(peach_style_store::outputBuffer());
  if (style.rtl || !peach_text::physicalTextAlignment(style.align, false)) return 0;
  auto inputs = peach_text::paragraphInputs(slot, peach_core_scene::sceneDevice().scale);
  const double width = std::max(0.0, inputs.width - inputs.pad.left - inputs.pad.right);
  const auto* built = peach_text::ensureParagraph(slot, width, inputs);
  if (!built) return 0;
  const double line = built->attributed ? built->attributed->longestLine() : built->paragraph->getLongestLine();
  return line > 0 && line < width
      ? inputs.pad.left + peach_text::singleLineClipOffset(style.align, false, width, line) : 0;
}
#endif
static std::optional<CaretPaint> engineCaret(int slot, uint64_t node, int owner, const double* record) {
  if (!isFocused(owner) || !peach_scene_node_valid(cursorNode) || (record && record[14]))
    return std::nullopt;
#ifndef PEACH_STANDALONE_PAINT
  // the field positions the empty caret. its placeholder paragraph can have different glyph bearings.
  if (cursorPosition == 0 && (owner != slot || !record)) {
    if (auto empty = fieldIsEmpty(cursorNode); empty && *empty != (owner == slot))
      return std::nullopt;
  }
#endif
  const auto paint = [](double x, double top, double height, const auto* tint) {
    return CaretPaint{x, top, height, tint[0], tint[1], tint[2], tint[3], blink.opacity()};
  };
  if (record) {
    const double* caret = peach_selection_query(node, 6, cursorPosition, 0, 0, 0);
    if (!caret[0]) return std::nullopt;
    return paint(caret[1], caret[2], caret[3], record + 27);
  }
#ifndef PEACH_STANDALONE_PAINT
  if (isField(owner) && owner == slot && cursorPosition == 0) {
    float tint[4];
    peach_style_store::parseCssColor(iosCaretTint, tint);
    const auto& device = peach_core_scene::sceneDevice();
    const bool dark = device.dark != 0;
    const auto& props = peach_paint::nodeProps(owner);
    const auto& selection = props.get("selectionColor");
    if (const auto* guestTint = peach_uikit::ownsEditor(node)
            ? peach_style_store::visualTintColor(owner, dark) : nullptr) {
      std::copy_n(guestTint, 4, tint);
    } else if (selection.kind != peach_paint::kNull && selection.kind != peach_paint::kUndefined) {
      propColor(selection, dark, tint);
    }
    int placeholder = textChild(slot);
    if (placeholder < 0) placeholder = peach_core_scene::sceneSlots().placeholderChild(slot);
    const bool nativeTextView = device.personality == PEACH_PERSONALITY_IOS &&
        peach_style_store::layoutStyleFlag(slot, peach_style_store::field("_textKitLeadingAbove"));
    if (placeholder >= 0 && !nativeTextView) {
      double height = number(placeholder, peach_scene::kHeight);
      if (height > 0) {
        if (device.personality == PEACH_PERSONALITY_IOS) {
          // a placeholder that wraps or fills reserved lines still gets a caret one line tall
          peach_text_style_read(placeholder, dark);
          const double* style = peach_style_store::outputBuffer();
          const double size = style[peach_style_store::kTOutHasFontSize] &&
              style[peach_style_store::kTOutFontSize] > 0 ? style[peach_style_store::kTOutFontSize] : 17.0;
          const double line = style[peach_style_store::kTOutHasLineHeight] &&
              style[peach_style_store::kTOutLineHeight] > 0
              ? style[peach_style_store::kTOutLineHeight] : peach_text::iosSystemLineHeight(size);
          if (height > 1.5 * line) height = line;
        }
        return paint(number(placeholder, peach_scene::kX) + std::max(1.0, alignedStart(placeholder, dark)),
                     number(placeholder, peach_scene::kY), height, tint);
      }
    }
    double inset[4] = {};
    peach_text::settledContentInsets(slot, inset);
    peach_text_style_read(slot, dark);
    const double* t = peach_style_store::outputBuffer();
    const double fontSize = t[peach_style_store::kTOutHasFontSize] &&
        t[peach_style_store::kTOutFontSize] > 0 ? t[peach_style_store::kTOutFontSize] : 17.0;
    double height = t[peach_style_store::kTOutHasLineHeight] && t[peach_style_store::kTOutLineHeight] > 0
        ? t[peach_style_store::kTOutLineHeight] : peach_text::iosSystemLineHeight(fontSize);
    if (nativeTextView) {
      const double top = std::round(inset[0] * device.scale) / device.scale - 1;
      return paint(inset[3] + 1, top, peach_text::textViewCaretHeight(height, device.scale), tint);
    }
    const double boxH = number(slot, peach_scene::kHeight) - inset[0] - inset[2];
    if (boxH > 0) height = std::min(height, boxH);
    if (height > 0) {
      double top = inset[0];
      if (t[peach_style_store::kTOutHasTextAlignVertical] &&
          t[peach_style_store::kTOutTextAlignVertical] == 3 && boxH > height) {
        double centered = (boxH - height) / 2;
        if (device.personality == PEACH_PERSONALITY_IOS && device.scale > 0)
          centered = std::round(centered * device.scale) / device.scale;
        top += centered;
      }
      return paint(inset[3] + 1, top, height, tint);
    }
  }
#endif
  return std::nullopt;
}

static std::optional<CaretPaint> localCaret(int slot, uint64_t node, int owner, const double* record) {
  auto caret = engineCaret(slot, node, owner, record);
#ifndef PEACH_STANDALONE_PAINT
  if (const auto authored = caret ? authoredCaret(cursorNode) : std::nullopt) {
    const auto& [dx, dy, height] = *authored;
    if (height <= 0) return std::nullopt;
    (*caret)[0] += dx;
    (*caret)[1] += dy;
    (*caret)[2] = height;
  }
#endif
  return caret;
}

void paintTextInput(PaintStage stage, int slot, SkCanvas* canvas, double x, double y,
                    double dpr, uint32_t flags) {
  const uint64_t node = peach_scene_node_handle(slot);
  const double* record = peach_paint_selection_record(node);
  const int owner = isField(slot) ? slot : integer(slot, peach_scene::kParent);
  const auto& facts = peach_paint::nodeFacts(slot);
  const bool input = isField(owner);
  if (stage == PaintStage::caret) {
    // over an empty child the field's own placeholder places the caret
    if (owner != slot && input && ownsString(owner)) return;
    if (peach_core_scene::sceneReplayed(slot)) {
      if (caretPaint.empty()) return;
      const auto caret = caretPaint.find(slot);
      if (caret == caretPaint.end() || (flags & omitCaret)) return;
      const auto& [cx, top, height, red, green, blue, alpha, phase] = caret->second;
      // a replayed geometry still blinks on the cursor that focuses its field here
      const bool owned = cursorHasRenderer && isFocused(owner);
      const double opacity = alpha * (owned ? blink.opacity() : phase);
      if (opacity == 0) return;
      const double* rect = paintCaret(canvas, x, y, cx, top, height, red, green, blue, opacity, dpr);
      if (owned) {
        paintedNode = cursorNode;
        std::copy_n(rect, 4, paintedRect);
      }
      return;
    }
    caretPaint.erase(slot);
    if ((flags & omitCaret) || blink.opacity() == 0) return;
    const auto caret = localCaret(slot, node, owner, record);
    if (!caret) return;
    const auto& [cx, top, height, red, green, blue, alpha, phase] = *caret;
    if (record && input && owner != slot) {
      const int parent = owner;
      const double sx = number(parent, peach_scene::kScrollX), sy = number(parent, peach_scene::kScrollY);
      const auto button = clearButton ? clearButton(parent) : ClearButton{};
      const double right = button.paint ? number(parent, peach_scene::kWidth) - button.left : record[9];
      const auto scroll = scrollCaret(cx, top, height,
          number(slot, peach_scene::kX), number(slot, peach_scene::kY), number(slot, peach_scene::kHeight),
          number(parent, peach_scene::kWidth), number(parent, peach_scene::kHeight),
          record[8], right, record[31], record[32], sx, sy);
      if (scroll.x != sx || scroll.y != sy) {
        scrollNode = cursorNode;
        scrollX = scroll.x; scrollY = scroll.y;
      }
    }
    caretPaint[slot] = *caret;
    const double* rect = paintCaret(canvas, x, y, cx, top, height, red, green, blue, alpha * phase, dpr);
    paintedNode = cursorNode;
    std::copy_n(rect, 4, paintedRect);
    return;
  }
  if (!record) return;
  const bool iosInput = input && record[11], readonly = record[11] && record[12];
  if (!(facts.flags & peach_paint::kNodeSelection) || !std::isfinite(facts.selectionStart) ||
      !std::isfinite(facts.selectionEnd) || facts.selectionStart == facts.selectionEnd) return;
  const int start = std::min(facts.selectionStart, facts.selectionEnd);
  const int end = std::max(facts.selectionStart, facts.selectionEnd);
  if (stage == PaintStage::highlight || stage == PaintStage::readonlyHighlight) {
    if (readonly != (stage == PaintStage::readonlyHighlight)) return;
    const double* rects = peach_selection_query(node, 0, start, end, 1, 0);
    paintHighlight(canvas, x, y, record[19], record[20], record[21], record[22],
                   (readonly || iosInput) && record[33] == 0 ? 1 : 0, rects[0], rects + 1);
    return;
  }
  if ((facts.flags & peach_paint::kNodeSelectionHidden) ||
      ((flags & inputHandlesOnly) && !iosInput) || ((flags & textHandlesOnly) && iosInput)) return;
  double p[19] = {};
  const double* first = peach_selection_query(node, 1, start, 0, 0, 0);
  p[0] = first[0] > 0;
  if (p[0]) std::copy_n(first + 1, 4, p + 1);
  const double* last = peach_selection_query(node, 2, end, 0, 0, 0);
  p[8] = last[0] > 0;
  if (p[8]) std::copy_n(last + 1 + (static_cast<int>(last[0]) - 1) * 4, 4, p + 9);
  const double* handles = peach_selection_query(node, 4, start, end, 0, 0);
  std::copy_n(handles, 3, p + 5);
  std::copy_n(handles + 3, 3, p + 13);
  p[16] = iosInput && record[15];
  p[17] = number(slot, peach_scene::kWidth) - record[16] - record[17];
  p[18] = record[18];
  if (record[33] > 0) {
    p[18] = record[33];
    const auto snap = [scale = record[7]](double& v) { v = std::floor(v * scale + 0.5) / scale; };
    p[9] += p[11];
    p[11] = 0;
    for (int at : {6, 9, 14}) snap(p[at]);
  }
  paintHandles(canvas, x, y, record[23], record[24], record[25], record[26],
               iosInput || readonly, iosInput && record[13], handles[6], p, record[33] > 0);
}
}

namespace {
using enum peach_text_input::CursorEffect;
enum CursorEvent { kNoEvent, kSetEvent, kMoveEvent, kCaptureEvent, kClearEvent };

struct CursorReceipt {
  double effects, event, generation, delay, id, position;
  double rect[4];
  double opacity, ticks, phase, capture, hasRect;
};

int cursorId = 0;
unsigned cursorGeneration = 0;
bool cursorCapture = false, cursorHasRect = false;
bool bridgedRect = false;
double lastRect[4] = {}, cursorBounds[4] = {};

void dirtyCursor(uint64_t node) {
  auto& table = peach_core_scene::sceneSlots();
  const int slot = table.resolve(node);
  if (slot < 0) return;
#ifndef PEACH_STANDALONE_PAINT
  if (!peach_core_scene::sceneReplayed(slot)) {
    table.markWire(node, ++table.clocks[2], true, false);
    table.markFrame(node, table.clocks[7]);
    if (const int child = peach_text_input::fieldTextChild(node); child >= 0 && child != slot) {
      const auto childNode = table.handle(child);
      table.markWire(childNode, ++table.clocks[2], true, false);
      table.markFrame(childNode, table.clocks[7]);
      peach_scene_mark_paint_dirty(child, 0, 0);
    }
  }
#endif
  peach_scene_mark_paint_dirty(slot, 0, 0);
}

void scheduleCursor(double now, int& effects, CursorReceipt& out) {
  if (!cursorNode || !cursorHasRenderer) return;
  const auto ticks = blink.ticks();
  const double delay = blink.step(now);
  if (ticks != blink.ticks()) {
    effects |= renderCursor | damageCursor;
    dirtyCursor(cursorNode);
  }
  if (delay >= 0) {
    effects |= scheduleCursorTimer;
    out.delay = delay;
    out.generation = cursorGeneration;
  }
}

void restartCursor(double now, bool pinned, bool reset, int& effects, CursorReceipt& out) {
  effects |= cancelCursorTimer;
  ++cursorGeneration;
  blink.restart(now, pinned, reset);
  scheduleCursor(now, effects, out);
}
}

bool peach_text_input::hasCaretScroll() {
  return scrollNode && peach_scene_node_valid(scrollNode);
}

void peach_text_input::finishCaretPaint(double* receipt) {
  receipt[0] = 0;
  const auto scroll = std::exchange(scrollNode, 0);
  if (std::exchange(paintedNode, 0) == cursorNode &&
      cursorNode && peach_scene_node_valid(cursorNode)) {
    std::copy_n(paintedRect, 4, cursorBounds);
    cursorHasRect = true;
    if (!bridgedRect || !std::equal(cursorBounds, cursorBounds + 4, lastRect)) {
      std::copy_n(cursorBounds, 4, lastRect);
      std::copy_n(cursorBounds, 4, receipt + 2);
      bridgedRect = true;
      receipt[0] = 1;
    }
  }
  if (scroll && peach_scene_client::moveInputCaretScroll(scroll, scrollX, scrollY)) {
    receipt[1] = peach_core_scene::sceneSlots().resolve(scroll);
    receipt[0] += 2;
  }
}

#ifndef PEACH_STANDALONE_PAINT
static std::vector<double> caretLanes(int slot);
extern "C" const double* peach_visible_frame_query(int kind, double geometry, int flags, int slot,
                                                   double x, double y, double width, double height);

namespace {
// the caret rect text layout places for the focused field, in screen points, as UIKit's
// caretRectForPosition answers whether or not a frame painted it
bool layoutCaretRect(double* rect) {
  const int owner = peach_core_scene::sceneSlots().resolve(cursorNode);
  if (owner < 0) return false;
  int slot = owner;
  auto caret = caretLanes(owner);
  if (caret.empty()) {
    slot = peach_text_input::textChild(owner);
    if (slot < 0) return false;
    caret = caretLanes(slot);
  }
  if (caret.size() < 3) return false;
  double inset[4] = {};
  if (slot != owner || peach_text_input::ownsString(slot))
    peach_text::settledContentInsets(slot, inset);
  const double* frame = peach_visible_frame_query(0, 0, 0, slot, 0, 0, 0, 0);
  const double width = number(slot, peach_scene::kWidth);
  const double scale = width > 0 && frame[2] > 0 ? frame[2] / width : 1;
  rect[0] = frame[0] + (inset[3] + caret[0] - 1) * scale;
  rect[1] = frame[1] + (inset[0] + caret[1]) * scale;
  rect[2] = 2 * scale;
  rect[3] = caret[2] * scale;
  return true;
}
}  // namespace
#endif

const double* peach_text_input::cursorCommand(uint64_t node, const double* request) {
  static CursorReceipt out;
  out = {};
  int effects = 0;
  bool laidOut = false;
  const auto command = static_cast<CursorOperation>(int(request[0]));
  const double now = request[1], value = request[3];
  const bool pinned = request[2] || cursorCapture;
  const auto move = [&](int position) {
    if (!cursorNode || cursorPosition == position) return;
    cursorPosition = position;
    dirtyCursor(cursorNode);
    restartCursor(now, pinned, false, effects, out);
    if (cursorHasRenderer) effects |= renderCursor;
    out.event = kMoveEvent;
  };
  switch (command) {
    case CursorOperation::set:
      if (!peach_scene_node_valid(node)) return nullptr;
      cursorHasRenderer = request[5] != 0;
      if (cursorNode == node && cursorId == int(value)) {
        move(request[4]);
        break;
      }
      dirtyCursor(cursorNode);
      dirtyCursor(node);
      paintedNode = scrollNode = 0;
      cursorNode = node;
      cursorId = value;
      cursorPosition = request[4];
      bridgedRect = cursorHasRect = false;
      restartCursor(now, pinned, true, effects, out);
      out.event = kSetEvent;
      break;
    case CursorOperation::move:
      move(value);
      break;
    case CursorOperation::capture:
      cursorCapture = value != 0;
      if (cursorNode) {
        const double opacity = blink.opacity();
        restartCursor(now, request[2] || cursorCapture, false, effects, out);
        if (cursorHasRenderer && opacity != blink.opacity()) effects |= renderCursor | damageCursor;
      }
      if (peach_text_input::cursorCaptureHook && peach_text_input::cursorCaptureHook(cursorCapture))
        effects |= renderCursor | damageCursor;
      out.event = kCaptureEvent;
      break;
    case CursorOperation::clear:
      dirtyCursor(cursorNode);
      effects |= cancelCursorTimer;
      ++cursorGeneration;
      cursorNode = paintedNode = scrollNode = 0;
      cursorId = 0;
      cursorHasRenderer = bridgedRect = cursorHasRect = false;
      out.event = kClearEvent;
      break;
    case CursorOperation::tick:
      if (cursorNode && value == cursorGeneration) scheduleCursor(now, effects, out);
      break;
    case CursorOperation::rect:
      if (cursorNode) {
        cursorHasRect = value != 0;
        if (cursorHasRect) std::copy_n(request + 5, 4, cursorBounds);
      }
      break;
    case CursorOperation::debug:
      if (!cursorNode) return nullptr;
      out.phase = blink.phase(now);
#ifndef PEACH_STANDALONE_PAINT
      laidOut = !cursorHasRect && layoutCaretRect(out.rect);
#endif
      break;
  }
  out.effects = effects;
  out.id = cursorId;
  out.position = cursorPosition;
  if (cursorHasRect) {
    if (effects & damageCursor) {
      out.rect[0] = cursorBounds[0] - 1;
      out.rect[1] = cursorBounds[1] - 1;
      out.rect[2] = cursorBounds[0] + cursorBounds[2] + 1;
      out.rect[3] = cursorBounds[1] + cursorBounds[3] + 1;
    } else if (command == CursorOperation::debug) std::copy_n(cursorBounds, 4, out.rect);
  }
  out.opacity = blink.opacity();
  out.ticks = blink.ticks();
  out.capture = cursorCapture;
  out.hasRect = cursorHasRect || laidOut;
  return &out.effects;
}

bool peach_text_caret_any() {
  return cursorNode != 0 || !caretPaint.empty() || !clearFonts.empty() || peach_text_input::fieldsShowClear;
}

static std::vector<double> caretLanes(int slot) {
  if (!cursorNode && caretPaint.empty()) return {};
#ifndef PEACH_STANDALONE_PAINT
  if (!peach_core_scene::sceneReplayed(slot)) {
    const int owner = peach_text_input::textFieldOwner(slot);
    if (owner >= 0) {
      if (!peach_text_input::isFocused(owner)) return {};
      const auto node = peach_scene_node_handle(slot);
      const bool textChild = owner != slot;
      const bool needsParagraph = textChild || peach_text_input::ownsString(slot);
      if (needsParagraph) {
        if (!peach_text_input::prepareSelectionParagraph(node)) return {};
        const auto* record = peach_paint_selection_record(node);
        if (const auto caret = peach_text_input::localCaret(slot, node, owner, record))
          return {caret->begin(), caret->end()};
        return {};
      }
      if (const auto caret = peach_text_input::localCaret(slot, node, owner, nullptr))
        return {caret->begin(), caret->end()};
      return {};
    }
  }
#endif
  if (caretPaint.empty()) return {};
  const auto caret = caretPaint.find(slot);
  if (caret == caretPaint.end()) return {};
  return {caret->second.begin(), caret->second.end()};
}

// the caret, then the clear button's font when the field shows one. a caret of no height is none.
std::vector<double> peach_text_caret_pack(int slot) {
  using namespace peach_text_input;
  auto lanes = caretLanes(slot);
  double font = importedClearFont(slot);
#ifndef PEACH_STANDALONE_PAINT
  if (fieldsShowClear && fieldClearFont && !peach_core_scene::sceneReplayed(slot)) {
    const int owner = textFieldOwner(slot);
    font = owner >= 0 && owner != slot ? fieldClearFont(owner) : 0;
  }
#endif
  if (font > 0) {
    lanes.resize(std::tuple_size_v<CaretPaint>);
    lanes.push_back(font);
  }
  return lanes;
}

void peach_text_caret_adopt(int slot, const uint8_t* bytes, size_t length) {
  using peach_text_input::CaretPaint;
  CaretPaint caret{};
  double font = 0;
  if (length) std::memcpy(caret.data(), bytes, sizeof caret);
  if (length > sizeof caret) std::memcpy(&font, bytes + sizeof caret, sizeof font);
  bool changed = length != 0;
  if (length && (font == 0 || caret[2] > 0)) caretPaint[slot] = caret;
  else if (!caretPaint.empty() && caretPaint.erase(slot)) changed = true;
  if (font > 0) clearFonts[slot] = font;
  else if (!clearFonts.empty() && clearFonts.erase(slot)) changed = true;
  if (!changed) return;
  peach_scene_mark_paint_dirty(slot, 0, 0);
}

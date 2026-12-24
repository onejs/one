#include "slot_records.h"
#include "shadow_style.h"
#include "style_sample_fields.h"
#include "style_entries.h"
#include "color_parse.h"
#include "style_store.h"
#include "../scene_slots.h"
#include "../../paint/paint_facts.h"

#include <emscripten/emscripten.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);

namespace peach_style_store {

namespace {

struct ShadowSlotRecord {
  std::vector<BoxShadowItem> boxShadows;
  double boxShadowOpacity = 1.0;

  bool hasShadowOpacity = false;
  double shadowOpacity = 0.0;
  bool shadowOpacityPotentiallyVisible = false;

  bool hasShadowRadius = false;
  double shadowRadius = 3.0;

  bool hasShadowOffset = false;
  bool hasShadowOffsetWidth = false;
  double shadowOffsetWidth = 0.0;
  bool hasShadowOffsetHeight = false;
  double shadowOffsetHeight = 0.0;

  bool hasShadowColor = false;
  bool shadowColorIsDynamicObj = false;
  float shadowColorLight[4]{0.0f, 0.0f, 0.0f, 1.0f};
  float shadowColorDark[4]{0.0f, 0.0f, 0.0f, 1.0f};

  bool hasElevation = false;
  double elevation = 0.0;

  bool hasAnimatedShadow = false;
};

SlotRecords<ShadowSlotRecord> g_records;
ShadowSlotRecord g_scratch;

ShadowSlotRecord& recordForWrite(int slot) {
  if (slot < 0) return g_scratch;
  if (static_cast<size_t>(slot) >= g_records.size()) {
    ensureCapacity(static_cast<size_t>(slot) + 1);
  }
  markStyleRecordSlot(slot, kStyleFamilyShadow);
  return g_records.write(static_cast<size_t>(slot));
}

const ShadowSlotRecord& recordForRead(int slot) {
  static const ShadowSlotRecord kEmpty{};
  if (slot < 0) return g_scratch;
  if (static_cast<size_t>(slot) >= g_records.size()) return kEmpty;
  return g_records.read(static_cast<size_t>(slot));
}

std::string_view trimSv(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

// Match JS `/^([+-]?\d*\.?\d+)(px)?$/` exactly: unitless is valid only when zero.
bool parseShadowLengthPx(std::string_view tok, double& out) {
  if (tok.empty()) return false;
  bool hasPx = false;
  if (tok.size() >= 2 && tok[tok.size() - 2] == 'p' && tok[tok.size() - 1] == 'x') {
    hasPx = true;
    tok = tok.substr(0, tok.size() - 2);
  }
  if (tok.empty()) return false;
  size_t i = 0;
  if (tok[i] == '+' || tok[i] == '-') ++i;
  if (i >= tok.size()) return false;
  size_t digitsBeforeDot = 0;
  while (i < tok.size() && tok[i] >= '0' && tok[i] <= '9') {
    ++digitsBeforeDot;
    ++i;
  }
  size_t digitsAfterDot = 0;
  if (i < tok.size()) {
    if (tok[i] != '.') return false;
    ++i;
    while (i < tok.size() && tok[i] >= '0' && tok[i] <= '9') {
      ++digitsAfterDot;
      ++i;
    }
    if (digitsAfterDot == 0) return false;
  }
  if (digitsBeforeDot == 0 && digitsAfterDot == 0) return false;
  if (i != tok.size()) return false;

  char buf[64];
  if (tok.size() >= sizeof(buf)) return false;
  for (size_t k = 0; k < tok.size(); ++k) buf[k] = tok[k];
  buf[tok.size()] = '\0';
  char* end = nullptr;
  double val = std::strtod(buf, &end);
  if (end != buf + tok.size() || !std::isfinite(val)) return false;
  if (!hasPx && val != 0.0) return false;
  out = (val == 0.0) ? 0.0 : val;
  return true;
}

std::vector<std::string_view> splitTopLevelCommas(std::string_view s) {
  std::vector<std::string_view> out;
  int depth = 0;
  size_t start = 0;
  for (size_t i = 0; i < s.size(); ++i) {
    char c = s[i];
    if (c == '(') ++depth;
    else if (c == ')' && depth > 0) --depth;
    else if (c == ',' && depth == 0) {
      out.push_back(s.substr(start, i - start));
      start = i + 1;
    }
  }
  out.push_back(s.substr(start));
  return out;
}

std::vector<std::string_view> splitWhitespaceTopLevel(std::string_view s) {
  std::vector<std::string_view> out;
  int depth = 0;
  size_t i = 0;
  while (i < s.size()) {
    while (i < s.size() && depth == 0 && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
    if (i >= s.size()) break;
    size_t start = i;
    while (i < s.size()) {
      char c = s[i];
      if (c == '(') ++depth;
      else if (c == ')' && depth > 0) --depth;
      else if (depth == 0 && std::isspace(static_cast<unsigned char>(c))) break;
      ++i;
    }
    out.push_back(s.substr(start, i - start));
  }
  return out;
}

bool parseBoxShadowStringValue(std::string_view raw, std::vector<BoxShadowItem>& out) {
  std::string normalized(raw);
  for (char& c : normalized) {
    if (c == '\n') c = ' ';
  }
  out.clear();
  for (auto rawSegment : splitTopLevelCommas(normalized)) {
    std::string_view seg = trimSv(rawSegment);
    if (seg.empty()) continue;

    std::string_view lengthTokens[4];
    size_t lengthCount = 0;
    bool hasColor = false;
    float colorRgba[4]{0.0f, 0.0f, 0.0f, 1.0f};
    bool hasInset = false;
    bool ended = false;

    for (auto arg : splitWhitespaceTopLevel(seg)) {
      if (arg == "inset") {
        if (hasInset) return false;
        hasInset = true;
        ended = lengthCount > 0;
      } else {
        float parsedColor[4]{0.0f, 0.0f, 0.0f, 1.0f};
        if (parseCssColor(arg, parsedColor)) {
          if (hasColor) return false;
          hasColor = true;
          for (int c = 0; c < 4; ++c) {
            colorRgba[c] = std::round(parsedColor[c] * 255.0f) / 255.0f;
          }
          ended = lengthCount > 0;
        } else {
          if ((ended && lengthCount > 0) || lengthCount >= 4) return false;
          lengthTokens[lengthCount++] = arg;
        }
      }
    }

    if (lengthCount < 2) return false;
    double parsed[4]{0.0, 0.0, 0.0, 0.0};
    for (size_t i = 0; i < lengthCount; ++i) {
      if (!parseShadowLengthPx(lengthTokens[i], parsed[i])) return false;
    }
    if (parsed[2] < 0.0) return false;

    BoxShadowItem item;
    item.offsetX = parsed[0];
    item.offsetY = parsed[1];
    item.blur = parsed[2];
    item.spread = parsed[3];
    for (int c = 0; c < 4; ++c) {
      item.light[c] = colorRgba[c];
      item.dark[c] = colorRgba[c];
    }
    item.inset = hasInset;
    item.colorExplicit = hasColor ? 1 : 0;
    out.push_back(item);
  }
  return true;
}

bool readLength(const peach_style_entry& entry, double& out) {
  if (entry.unit == PEACH_STYLE_UNSET) { out = 0; return true; }
  if (entry.unit == PEACH_STYLE_NUMBER) { out = entry.value[0]; return true; }
  return parseShadowLengthPx(styleText(entry), out);
}

bool readBoxItem(const peach_style_entry* entry, size_t count, BoxShadowItem& item) {
  if (count < 2) return false;
  const peach_style_entry* end = entry + count;
  const peach_style_entry* child = entry + 1;
  double lengths[4];
  for (int i = 0; i < 4; ++i) {
    if (child >= end || !readLength(*child, lengths[i])) return false;
    const size_t span = styleSpan(child, static_cast<size_t>(end - child));
    if (!span) return false;
    child += span;
  }
  if (child >= end || lengths[2] < 0) return false;
  item.offsetX = lengths[0];
  item.offsetY = lengths[1];
  item.blur = lengths[2];
  item.spread = lengths[3];
  item.inset = entry->value[1] != 0;
  if (entry->value[3] == 1) {
    const size_t lightSpan = styleSpan(child, static_cast<size_t>(end - child));
    if (!lightSpan || child + lightSpan >= end) return false;
    item.colorExplicit = 2;
    readStyleColorSource(*child, item.light);
    readStyleColorSource(*(child + lightSpan), item.dark);
    return true;
  }
  if (child->unit == PEACH_STYLE_UNSET) return true;
  if (child->unit == PEACH_STYLE_TEXT) {
    float rgba[4];
    if (!parseCssColor(styleText(*child), rgba)) return false;
    item.colorExplicit = 1;
    for (int i = 0; i < 4; ++i)
      item.light[i] = item.dark[i] = std::round(rgba[i] * 255.0f) / 255.0f;
    return true;
  }
  item.colorExplicit = entry->value[2] == 1 ? 1 : 2;
  for (int i = 0; i < 4; ++i)
    item.light[i] = item.dark[i] = static_cast<float>(child->value[i]);
  if (++child < end)
    for (int i = 0; i < 4; ++i) item.dark[i] = static_cast<float>(child->value[i]);
  return true;
}

bool validBoxItem(const peach_style_entry* entry, size_t count) {
  if (count < 2 || entry->unit != PEACH_STYLE_LIST || entry->value[0] != 6 ||
      (entry->value[1] != 0 && entry->value[1] != 1) ||
      (entry->value[2] != 0 && entry->value[2] != 1) ||
      (entry->value[3] != 0 && entry->value[3] != 1)) return false;
  const peach_style_entry* end = entry + count;
  const peach_style_entry* child = entry + 1;
  for (int i = 0; i < 4; ++i) {
    if (child >= end || (child->unit != PEACH_STYLE_UNSET && child->unit != PEACH_STYLE_NUMBER &&
        child->unit != PEACH_STYLE_TEXT)) return false;
    const size_t span = styleSpan(child, static_cast<size_t>(end - child));
    if (!span) return false;
    child += span;
  }
  if (child >= end) return false;
  if (entry->value[3] == 1) {
    const size_t lightSpan = styleSpan(child, static_cast<size_t>(end - child));
    if (!lightSpan || child + lightSpan >= end) return false;
    const auto* dark = child + lightSpan;
    const size_t darkSpan = styleSpan(dark, static_cast<size_t>(end - dark));
    return entry->value[2] == 0 && darkSpan > 0 && dark + darkSpan == end &&
        isStyleColorSource(*child) && isStyleColorSource(*dark);
  }
  if (child->unit != PEACH_STYLE_UNSET && child->unit != PEACH_STYLE_TEXT &&
      child->unit != PEACH_STYLE_NUMBER) return false;
  const bool color = child->unit == PEACH_STYLE_NUMBER;
  if (entry->value[2] == 1 && !color) return false;
  const size_t lightSpan = styleSpan(child, static_cast<size_t>(end - child));
  if (!lightSpan) return false;
  child += lightSpan;
  return child + 1 == end && (color ? child->unit == PEACH_STYLE_DARK : child->unit == PEACH_STYLE_UNSET);
}
}  // namespace

namespace {

struct ShadowInputs {
  const peach_paint::PaintValue &legacyOpacity, &radius, &elevation, &shadowOffset,
      &shadowColor, &boxOpacity, &boxes;
};

bool stageShadowInputs(int slot, const ShadowInputs& input, unsigned sampleFlags, bool present) {
  using namespace peach_paint;
  const auto& [legacyOpacity, radius, elevation, shadowOffset, shadowColor, boxOpacity, boxes] = input;
  constexpr auto box = field("boxShadow"), opacity = field("_boxShadowOpacity");
  constexpr auto offset = field("shadowOffset"), color = field("shadowColor");
  constexpr unsigned family = 4, authoredPresence = 1u << 8;
  const PaintValue empty;
  const bool sampledItems = sampleFlags & kPackedShadowSample;
  const auto objectValue = [](const PaintValue& value) {
    return value.kind == kObject || value.kind == kArray;
  };
  bool supported = true;
  const auto scalar = [](uint32_t id, const PaintValue& value) -> peach_style_entry {
    if (value.kind == kNumber && std::isfinite(value.number)) return {id, PEACH_STYLE_NUMBER, {value.number}};
    return {id, PEACH_STYLE_UNSET, {}};
  };
  std::vector<peach_style_entry> entries;
  entries.reserve(7);
  entries.push_back(scalar(field("shadowOpacity"), legacyOpacity));
  entries.push_back(scalar(field("shadowRadius"), radius));
  entries.push_back(scalar(field("elevation"), elevation));
  if (shadowOffset.kind == kObject || (sampledItems && shadowOffset.kind == kArray)) {
    if (sampledItems && (shadowOffset.kind != kArray || shadowOffset.elements.size() != 2))
      return false;
    const auto& width = sampledItems ? shadowOffset.elements[0] : shadowOffset.get("width");
    const auto& height = sampledItems ? shadowOffset.elements[1] : shadowOffset.get("height");
    const auto length = [](const PaintValue& value) {
      return value.kind == kNumber && std::isfinite(value.number) ? value.number : 0.;
    };
    if (width.kind == kObject || width.kind == kArray || height.kind == kObject || height.kind == kArray)
      return false;
    entries.push_back({offset, PEACH_STYLE_NUMBER,
      {length(width), length(height), double(width.defined()), double(height.defined())}});
  } else entries.push_back({offset, PEACH_STYLE_UNSET, {}});
  appendPaintStyleColor(entries, color, shadowColor);
  bool sampled = sampleFlags & 1;
  if (boxes.kind == kString) appendStyleText(entries, box, boxes.text);
  else if (objectValue(boxes)) {
    const size_t header = entries.size();
    entries.push_back({box, PEACH_STYLE_LIST, {}});
    size_t items = 0;
    bool valid = true;
    const auto emitItem = [&](const PaintValue& item) {
      if (!valid || !item.truthy()) return;
      if (!objectValue(item)) { valid = false; return; }
      if (sampledItems && (item.kind != kArray || item.elements.size() != 6)) {
        supported = false;
        return;
      }
      const auto& color = sampledItems ? item.elements[5] : item.get("color");
      if (color.kind != kString && color.kind != kNumber && color.kind != kNull &&
          color.kind != kUndefined && !(sampleFlags && color.kind == kObject)) {
        supported = false;
        return;
      }
      const bool packed = color.kind == kNumber || color.kind == kObject;
      const auto& inset = sampledItems ? item.elements[0] : item.get("inset");
      entries.push_back({0, PEACH_STYLE_LIST, {6, double(inset.truthy()), 0, double(packed)}});
      size_t at = 1;
      for (const auto key : {"offsetX", "offsetY", "blurRadius", "spreadDistance"}) {
        const auto& length = sampledItems ? item.elements[at++] : item.get(key);
        if (objectValue(length)) { supported = false; return; }
        if (length.kind == kString) appendStyleText(entries, 0, length.text);
        else if (length.kind == kUndefined || (length.kind == kNumber && std::isfinite(length.number)))
          entries.push_back(scalar(0, length));
        else { valid = false; return; }
      }
      sampled |= packed;
      if (color.kind == kObject) {
        appendPaintStyleColor(entries, 0, color.get("light"));
        appendPaintStyleColor(entries, 0, color.get("dark"));
      } else {
        appendPaintStyleColor(entries, 0, color);
        appendPaintStyleColor(entries, 0, packed ? color : empty);
      }
      ++items;
    };
    if (boxes.kind == kArray) {
      for (const auto& item : boxes.elements) {
        if (item.kind == kArray && !sampledItems) for (const auto& child : item.elements) emitItem(child);
        else emitItem(item);
      }
    } else emitItem(boxes);
    if (!supported) return false;
    if (valid) entries[header].value[0] = double(items);
    else { entries.resize(header); entries.push_back({box, PEACH_STYLE_UNSET, {}}); }
  } else entries.push_back({box, PEACH_STYLE_UNSET, {}});
  auto meta = scalar(opacity, boxOpacity);
  meta.value[1] = sampled;
  meta.value[2] = !!(sampleFlags & 2);
  meta.value[3] = !!(sampleFlags & 4);
  entries.push_back(meta);
  return peach_core_scene::stageStyleFamily(slot, entries.data(), entries.size() * sizeof(peach_style_entry),
      family | (present ? authoredPresence : 0) | (sampled ? 1u << 9 : 0)) == PEACH_OK;
}

}  // namespace

bool stageShadowStyle(int slot, const peach_paint::PaintStyleFacts& style, unsigned sampleFlags) {
  using namespace peach_paint;
  if ((style.flags & kAnimatedStyle) || style.laneIdentity) return false;
  constexpr auto box = field("boxShadow"), derived = field("_boxShadow");
  constexpr auto opacity = field("_boxShadowOpacity"), offset = field("shadowOffset");
  constexpr auto color = field("shadowColor");
  constexpr unsigned family = 4, needsClear = 1;
  const PaintKey* rawBox = nullptr;
  const PaintKey* fallback = nullptr;
  const PaintKey* rawColor = nullptr;
  const PaintKey* rawOffset = nullptr;
  const PaintKey* rawBoxOpacity = nullptr;
  const PaintKey* rawOpacity = nullptr;
  const PaintKey* rawRadius = nullptr;
  const PaintKey* rawElevation = nullptr;
  for (const auto& key : style.keys) {
    switch (key.field) {
      case box: rawBox = &key; break;
      case derived: fallback = &key; break;
      case color: rawColor = &key; break;
      case offset: rawOffset = &key; break;
      case opacity: rawBoxOpacity = &key; break;
      case field("shadowOpacity"): rawOpacity = &key; break;
      case field("shadowRadius"): rawRadius = &key; break;
      case field("elevation"): rawElevation = &key; break;
    }
  }
  const PaintValue empty;
  bool present = sampleFlags & 16;
  bool supported = true;
  const auto read = [&](const PaintKey* key) -> const PaintValue& {
    if (!key) return empty;
    if (key->flags & (kKeyAccessor | kKeyLive)) {
      supported = false;
      return empty;
    }
    if (!sampleFlags && !(key->flags & kKeySnapshot)) supported = false;
    present |= key->value.defined();
    return key->value;
  };
  const auto& boxInput = read(rawBox);
  const auto& boxes = boxInput.defined() || !fallback || (fallback->flags & kKeyAccessor)
      ? boxInput : read(fallback);
  const auto& shadowColor = read(rawColor);
  const auto& shadowOffset = read(rawOffset);
  const auto& boxOpacity = read(rawBoxOpacity);
  const auto& legacyOpacity = read(rawOpacity);
  const auto& radius = read(rawRadius);
  const auto& elevation = read(rawElevation);
  const auto objectValue = [](const PaintValue& value) {
    return value.kind == kObject || value.kind == kArray;
  };
  if (!supported || boxInput.kind == kNull || objectValue(legacyOpacity) || objectValue(radius) ||
      objectValue(elevation) || objectValue(boxOpacity) ||
      (!sampleFlags && shadowColor.kind != kUndefined && shadowColor.kind != kNull &&
       shadowColor.kind != kString && shadowColor.kind != kNumber) ||
      shadowOffset.kind == kArray || shadowOffset.get("_value").defined() ||
      shadowOffset.get("__animated").defined() || boxes.get("_value").defined() ||
      boxes.get("__animated").defined()) return false;
  if (!present && !peach_style_family_cache(slot, family, needsClear)) return true;

  return stageShadowInputs(slot, {legacyOpacity, radius, elevation, shadowOffset, shadowColor,
      boxOpacity, boxes}, sampleFlags, present);
}

bool stagePackedShadowSample(int slot, const double* input, const char16_t* text, unsigned flags) {
  using peach_paint::readPaintValue;
  const auto opacity = readPaintValue(input, slot, text);
  const auto radius = readPaintValue(input, slot, text);
  const auto elevation = readPaintValue(input, slot, text);
  const auto offset = readPaintValue(input, slot, text);
  const auto color = readPaintValue(input, slot, text);
  const auto boxOpacity = readPaintValue(input, slot, text);
  const auto box = readPaintValue(input, slot, text);
  return stageShadowInputs(slot, {opacity, radius, elevation, offset, color, boxOpacity, box},
      flags, true);
}

bool shadowStyleOwns(uint32_t f) {
  return std::any_of(std::begin(shadowSampleFields), std::end(shadowSampleFields),
      [f](const auto& field) { return field.id == f && !(field.flags & SampleOwnData); });
}

bool shadowStyleValid(const peach_style_entry* entry, size_t count) {
  if (entry->field == field("_boxShadowOpacity")) {
    if (count != 1 || (entry->unit != PEACH_STYLE_UNSET && entry->unit != PEACH_STYLE_NUMBER))
      return false;
    for (int i = 1; i < 4; ++i)
      if (entry->value[i] != 0 && entry->value[i] != 1) return false;
    return true;
  }
  if (entry->unit == PEACH_STYLE_UNSET) return count == 1;
  if (entry->field == field("boxShadow")) {
    if (entry->unit == PEACH_STYLE_TEXT) return true;
    if (entry->unit != PEACH_STYLE_LIST) return false;
    const peach_style_entry* end = entry + count;
    for (const peach_style_entry* child = entry + 1; child < end;) {
      const size_t length = styleSpan(child, static_cast<size_t>(end - child));
      if (!length || !validBoxItem(child, length)) return false;
      child += length;
    }
    return true;
  }
  if (entry->field == field("shadowColor")) return isStyleColor(*entry);
  if (count != 1) return false;
  if (entry->unit != PEACH_STYLE_NUMBER) return false;
  if (entry->field == field("shadowOffset"))
    return (entry->value[2] == 0 || entry->value[2] == 1) &&
           (entry->value[3] == 0 || entry->value[3] == 1);
  return true;
}

void shadowStyleSet(int slot, const peach_style_entry* entry, size_t count) {
  ShadowSlotRecord& rec = recordForWrite(slot);
  const bool present = entry->unit != PEACH_STYLE_UNSET;
  const double value = present ? entry->value[0] : 0;
  switch (entry->field) {
    case field("boxShadow"):
      rec.boxShadows.clear();
      if (!present) return;
      if (entry->unit == PEACH_STYLE_TEXT) {
        if (!parseBoxShadowStringValue(styleText(*entry), rec.boxShadows)) rec.boxShadows.clear();
        return;
      }
      for (const peach_style_entry* child = entry + 1; child < entry + count;) {
        const size_t length = styleSpan(child, static_cast<size_t>(entry + count - child));
        BoxShadowItem item;
        if (!length || !readBoxItem(child, length, item)) { rec.boxShadows.clear(); return; }
        rec.boxShadows.push_back(item);
        child += length;
      }
      return;
    case field("shadowOpacity"):
      rec.hasShadowOpacity = present;
      rec.shadowOpacity = value;
      rec.shadowOpacityPotentiallyVisible = value > 0;
      return;
    case field("shadowRadius"):
      rec.hasShadowRadius = present;
      rec.shadowRadius = present ? value : 3;
      return;
    case field("shadowOffset"):
      rec.hasShadowOffset = present;
      rec.shadowOffsetWidth = value;
      rec.shadowOffsetHeight = present ? entry->value[1] : 0;
      rec.hasShadowOffsetWidth = present && entry->value[2] != 0;
      rec.hasShadowOffsetHeight = present && entry->value[3] != 0;
      return;
    case field("elevation"):
      rec.hasElevation = value > 0;
      rec.elevation = rec.hasElevation ? value : 0;
      return;
    case field("_boxShadowOpacity"):
      rec.boxShadowOpacity = present ? value : 1;
      rec.hasAnimatedShadow = entry->value[1] != 0;
      rec.shadowOpacityPotentiallyVisible = rec.shadowOpacity > 0 || entry->value[2] != 0;
      rec.shadowColorIsDynamicObj = entry->value[3] != 0;
      return;
    default: break;
  }
  rec.hasShadowColor = present;
  readStyleColor(*entry, rec.shadowColorLight, rec.shadowColorDark);
  if (!present) {
    rec.shadowColorLight[3] = 1;
    rec.shadowColorDark[3] = 1;
  }
}

void shadowDamageOutsets(int slot, DamageOutsets& outsets) {
  if (slot < -1) return;
  for (const auto& item : recordForRead(slot).boxShadows) {
    if (item.inset) continue;
    const double sigma = item.blur > 0 ? item.blur / 2 : 0;
    outsets.blur(item.offsetX, item.offsetY, std::max(0.0, item.spread) + sigma * 3);
  }
}

bool shadowAuthored(int slot) {
  const ShadowSlotRecord& rec = recordForRead(slot);
  return rec.hasShadowOpacity || rec.hasShadowRadius || !rec.boxShadows.empty();
}

bool shadowColorMayBeVisible(int slot) {
  const ShadowSlotRecord& rec = recordForRead(slot);
  return rec.hasShadowColor && (rec.shadowColorIsDynamicObj || rec.shadowColorLight[3] > 0);
}

ShadowReach shadowReach(int slot) {
  const ShadowSlotRecord& rec = recordForRead(slot);
  ShadowReach reach;
  reach.legacy = rec.hasShadowOpacity && rec.shadowOpacity > 0 &&
                 (!rec.hasShadowColor || rec.shadowColorIsDynamicObj ||
                  rec.shadowColorLight[3] > 0 || rec.shadowColorDark[3] > 0);
  reach.sigma = std::max(0.0, rec.shadowRadius);
  reach.offsetX = rec.hasShadowOffset ? rec.shadowOffsetWidth : 0.0;
  reach.offsetY = rec.hasShadowOffset ? rec.shadowOffsetHeight : -3.0;
  reach.boxShadow = !rec.boxShadows.empty();
  reach.elevation = rec.hasElevation ? rec.elevation : 0.0;
  return reach;
}

size_t boxShadowCount(int slot) { return recordForRead(slot).boxShadows.size(); }

BoxShadow boxShadow(int slot, size_t index, bool dark) {
  const BoxShadowItem& item = recordForRead(slot).boxShadows[index];
  BoxShadow shadow;
  shadow.offsetX = item.offsetX;
  shadow.offsetY = item.offsetY;
  shadow.blurRadius = item.blur;
  shadow.spread = item.spread;
  shadow.inset = item.inset;
  if (!item.colorExplicit) return shadow;
  const float* rgba = dark ? item.dark : item.light;
  for (int c = 0; c < 3; ++c)
    shadow.color[c] = static_cast<float>(std::round(static_cast<double>(rgba[c]) * 255) / 255);
  const double alpha = rgba[3];
  shadow.color[3] = static_cast<float>(item.colorExplicit == 1 ? std::round(alpha * 255) / 255
                                                               : std::round(alpha * 1e6) / 1e6);
  return shadow;
}

LegacyShadow legacyShadow(int slot, bool dark) {
  const ShadowSlotRecord& rec = recordForRead(slot);
  LegacyShadow shadow;
  shadow.hasOpacity = rec.hasShadowOpacity;
  shadow.opacity = rec.shadowOpacity;
  shadow.hasColor = rec.hasShadowColor;
  std::copy_n(dark ? rec.shadowColorDark : rec.shadowColorLight, 4, shadow.color);
  shadow.hasOffsetWidth = rec.hasShadowOffsetWidth;
  shadow.hasOffsetHeight = rec.hasShadowOffsetHeight;
  shadow.offsetX = rec.hasShadowOffset ? rec.shadowOffsetWidth : 0.0;
  shadow.offsetY = rec.hasShadowOffset ? rec.shadowOffsetHeight : -3.0;
  shadow.radius = std::max(0.0, rec.shadowRadius);
  return shadow;
}

bool paintsLegacyShadow(int slot, bool dark) {
  const auto& shadow = recordForRead(slot);
  const float* color = dark ? shadow.shadowColorDark : shadow.shadowColorLight;
  return shadow.hasShadowOpacity && shadow.shadowOpacity > 0 &&
      (!shadow.hasShadowColor || shadow.shadowColorIsDynamicObj || color[3] > 0);
}

bool surfaceCastsShadow(int slot, bool elevation) {
  const auto& shadow = recordForRead(slot);
  return shadow.hasShadowColor || (elevation && shadow.hasElevation) ||
      std::any_of(shadow.boxShadows.begin(), shadow.boxShadows.end(),
          [](const auto& item) { return !item.inset; });
}

void ensureShadowCapacity(size_t capacity) {
  if (g_records.size() < capacity) {
    g_records.resize(capacity);
  }
}

void retireShadowSlot(int slot) {
  if (slot >= 0 && static_cast<size_t>(slot) < g_records.size()) {
    g_records.reset(static_cast<size_t>(slot));
  }
}

}  // namespace peach_style_store

extern "C" {

EMSCRIPTEN_KEEPALIVE unsigned peach_shadow_read(int slot, int elevation) {
  const auto& shadow = peach_style_store::recordForRead(slot);
  const bool box = !shadow.boxShadows.empty();
  const bool ink = box || shadow.shadowOpacityPotentiallyVisible || shadow.hasElevation;
  const bool inspect = box || shadow.hasShadowRadius || (elevation && shadow.hasElevation);
  return unsigned(ink) | (unsigned(inspect) << 1);
}

static constexpr int kShadowItemWords = 10;

static void writeBoxShadow(const peach_style_store::BoxShadowItem& item, bool dark, double* out) {
  const float* rgba = dark ? item.dark : item.light;
  const double alpha = rgba[3];
  const double record[kShadowItemWords] = {
    item.offsetX, item.offsetY, item.blur, item.spread, double(item.inset),
    double(item.colorExplicit == 1 || item.colorExplicit == 2),
    std::floor(double(rgba[0]) * 255.0 + 0.5), std::floor(double(rgba[1]) * 255.0 + 0.5),
    std::floor(double(rgba[2]) * 255.0 + 0.5), item.colorExplicit == 1
        ? std::floor(alpha * 255.0 + 0.5) / 255.0 : std::round(alpha * 1e6) / 1e6,
  };
  std::copy_n(record, kShadowItemWords, out);
}

EMSCRIPTEN_KEEPALIVE uintptr_t peach_shadow_items(int slot, int dark) {
  using namespace peach_style_store;
  static std::vector<double> result;
  const auto& items = recordForRead(slot).boxShadows;
  result.resize(1 + items.size() * kShadowItemWords);
  result[0] = static_cast<double>(items.size());
  for (size_t i = 0; i < items.size(); ++i)
    writeBoxShadow(items[i], dark != 0, result.data() + 1 + i * kShadowItemWords);
  return reinterpret_cast<uintptr_t>(result.data());
}

}  // extern "C"

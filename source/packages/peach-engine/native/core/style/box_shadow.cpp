#include "shadow_style.h"
#include "style_entries.h"
#include "color_parse.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <string>

namespace peach_style_store {
namespace {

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

using ColorReader = bool (*)(std::string_view, float*);

bool readCssShadowColor(std::string_view source, float rgba[4]) {
  if (!parseCssColor(source, rgba)) return false;
  for (int c = 0; c < 4; ++c) rgba[c] = std::round(rgba[c] * 255.0f) / 255.0f;
  return true;
}

bool parseBoxShadowStringValue(std::string_view raw, std::vector<BoxShadowItem>& out,
                               ColorReader readColor) {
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
        if (readColor(arg, parsedColor)) {
          if (hasColor) return false;
          hasColor = true;
          for (int c = 0; c < 4; ++c) {
            colorRgba[c] = parsedColor[c];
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

bool readBoxItem(const peach_style_entry* entry, size_t count, BoxShadowItem& item, ColorReader readColor) {
  if (count == 7 && entry[1].unit == PEACH_STYLE_NUMBER && entry[2].unit == PEACH_STYLE_NUMBER &&
      entry[3].unit == PEACH_STYLE_NUMBER && entry[4].unit == PEACH_STYLE_NUMBER &&
      entry[5].unit == PEACH_STYLE_NUMBER) {
    item = numericBoxShadow(entry);
    return item.blur >= 0;
  }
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
  if (child->unit == PEACH_STYLE_UNSET) return true;
  item.colorExplicit = child->unit == PEACH_STYLE_TEXT ? 1 : 2;
  const auto read = [&](const peach_style_entry& source, float* channels) {
    if (source.unit == PEACH_STYLE_TEXT) return readColor(styleText(source), channels);
    std::copy_n(source.value, 4, channels);
    return std::all_of(channels, channels + 4, [](float value) { return value >= 0 && value <= 1; });
  };
  if (!read(*child, item.light)) return false;
  const size_t lightSpan = styleSpan(child, static_cast<size_t>(end - child));
  if (!lightSpan) return false;
  child += lightSpan;
  if (child >= end || child->unit == PEACH_STYLE_UNSET)
    std::copy_n(item.light, 4, item.dark);
  else if (!read(*child, item.dark)) return false;
  return true;
}

bool validBoxItem(const peach_style_entry* entry, size_t count, bool react = false) {
  if (count < 2 || entry->unit != PEACH_STYLE_LIST || entry->value[0] != 6 ||
      (entry->value[1] != 0 && entry->value[1] != 1)) return false;
  const peach_style_entry* end = entry + count;
  const peach_style_entry* child = entry + 1;
  for (int i = 0; i < 4; ++i) {
    if (child >= end || (child->unit != PEACH_STYLE_UNSET && child->unit != PEACH_STYLE_NUMBER &&
        child->unit != PEACH_STYLE_TEXT)) return false;
    const size_t span = styleSpan(child, static_cast<size_t>(end - child));
    if (!span) return false;
    child += span;
  }
  if (child >= end || (child->unit != PEACH_STYLE_UNSET && child->unit != PEACH_STYLE_TEXT &&
      child->unit != PEACH_STYLE_NUMBER)) return false;
  const auto light = child->unit;
  const size_t lightSpan = styleSpan(child, static_cast<size_t>(end - child));
  if (!lightSpan) return false;
  child += lightSpan;
  if (child >= end) return false;
  if (!react) return child + 1 == end &&
      (light == PEACH_STYLE_NUMBER ? child->unit == PEACH_STYLE_DARK : child->unit == PEACH_STYLE_UNSET);
  if (light == PEACH_STYLE_UNSET) return child->unit == PEACH_STYLE_UNSET;
  return child->unit == PEACH_STYLE_NUMBER || child->unit == PEACH_STYLE_DARK ||
         child->unit == PEACH_STYLE_TEXT || child->unit == PEACH_STYLE_UNSET;
}
}  // namespace

void appendNumericBoxShadow(std::vector<peach_style_entry>& out, uint32_t field,
                            double x, double y, double blur, double spread, bool inset,
                            const double* light, const double* dark) {
  out.push_back({field, PEACH_STYLE_LIST, {6, inset ? 1.0 : 0.0, 0, 0}});
  for (double length : {x, y, blur, spread})
    out.push_back({field, PEACH_STYLE_NUMBER, {length, 0, 0, 0}});
  out.push_back({field, PEACH_STYLE_NUMBER, {light[0], light[1], light[2], light[3]}});
  out.push_back({field, PEACH_STYLE_DARK, {dark[0], dark[1], dark[2], dark[3]}});
}

void readBoxShadows(const peach_style_entry* entry, size_t count, std::vector<BoxShadowItem>& out, bool react) {
  const auto readColor = react ? parseReactColor : readCssShadowColor;
  out.clear();
  if (entry->unit == PEACH_STYLE_TEXT) {
    if (!parseBoxShadowStringValue(styleText(*entry), out, readColor)) out.clear();
    return;
  }
  if (entry->unit != PEACH_STYLE_LIST) return;
  for (const auto* child = entry + 1; child < entry + count;) {
    const size_t length = styleSpan(child, static_cast<size_t>(entry + count - child));
    BoxShadowItem item;
    if (!length || !validBoxItem(child, length, react) || !readBoxItem(child, length, item, readColor)) {
      out.clear();
      return;
    }
    out.push_back(item);
    child += length;
  }
}

bool boxShadowRecordValid(const peach_style_entry* entry, size_t count) {
  if (entry->unit == PEACH_STYLE_TEXT) return true;
  if (entry->unit != PEACH_STYLE_LIST) return false;
  for (const auto* child = entry + 1; child < entry + count;) {
    const size_t length = styleSpan(child, static_cast<size_t>(entry + count - child));
    if (!length || !validBoxItem(child, length)) return false;
    child += length;
  }
  return true;
}

}  // namespace peach_style_store

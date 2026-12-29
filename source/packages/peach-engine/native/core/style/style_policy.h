#pragma once
#include "../../animation/value.h"
#include "color_parse.h"
#include <array>
#include <cctype>
#include <cstdlib>
#include <limits>
#include <string_view>

namespace peach_style_policy {
using namespace peach_animation;
constexpr double nan = std::numeric_limits<double>::quiet_NaN();
inline std::string trim(std::string text) {
  constexpr std::string_view spaces[] = {" ", "\t", "\n", "\r", "\v", "\f", "\xc2\xa0", "\xe1\x9a\x80", "\xe2\x80\x80", "\xe2\x80\x81", "\xe2\x80\x82", "\xe2\x80\x83", "\xe2\x80\x84", "\xe2\x80\x85", "\xe2\x80\x86", "\xe2\x80\x87", "\xe2\x80\x88", "\xe2\x80\x89", "\xe2\x80\x8a", "\xe2\x80\xa8", "\xe2\x80\xa9", "\xe2\x80\xaf", "\xe2\x81\x9f", "\xe3\x80\x80", "\xef\xbb\xbf"};
  bool changed;
  do {
    changed = false;
    for (auto space : spaces) {
      if (text.size() >= space.size() && text.compare(0, space.size(), space) == 0) { text.erase(0, space.size()); changed = true; }
      if (text.size() >= space.size() && text.compare(text.size() - space.size(), space.size(), space) == 0) { text.resize(text.size() - space.size()); changed = true; }
    }
  } while (changed);
  return text;
}
inline size_t spaceAt(const std::string& text, size_t at) {
  if (at >= text.size()) return 0;
  if (text[at] == ' ' || (text[at] >= '\t' && text[at] <= '\r')) return 1;
  constexpr std::string_view spaces[] = {"\xc2\xa0", "\xe1\x9a\x80", "\xe2\x80\x80", "\xe2\x80\x81", "\xe2\x80\x82", "\xe2\x80\x83", "\xe2\x80\x84", "\xe2\x80\x85", "\xe2\x80\x86", "\xe2\x80\x87", "\xe2\x80\x88", "\xe2\x80\x89", "\xe2\x80\x8a", "\xe2\x80\xa8", "\xe2\x80\xa9", "\xe2\x80\xaf", "\xe2\x81\x9f", "\xe3\x80\x80", "\xef\xbb\xbf"};
  for (auto space : spaces) if (text.compare(at, space.size(), space) == 0) return space.size();
  return 0;
}
inline bool ends(const std::string& text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}
inline double decimal(const std::string& text, bool whole = false) {
  if (text.empty()) return nan;
  size_t end = text[0] == '+' || text[0] == '-' ? 1 : 0;
  if (text.compare(end, 8, "Infinity") == 0)
    return !whole || end + 8 == text.size() ? (end && text[0] == '-' ? -INFINITY : INFINITY) : nan;
  size_t digits = 0;
  while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end]))) { ++end; ++digits; }
  if (end < text.size() && text[end] == '.') {
    ++end;
    while (end < text.size() && std::isdigit(static_cast<unsigned char>(text[end]))) { ++end; ++digits; }
  }
  if (!digits) return nan;
  if (end < text.size() && (text[end] == 'e' || text[end] == 'E')) {
    size_t exponent = end + 1;
    if (exponent < text.size() && (text[exponent] == '+' || text[exponent] == '-')) ++exponent;
    const size_t start = exponent;
    while (exponent < text.size() && std::isdigit(static_cast<unsigned char>(text[exponent]))) ++exponent;
    if (exponent != start) end = exponent;
  }
  if (whole && end != text.size()) return nan;
  return std::strtod(text.substr(0, end).c_str(), nullptr);
}
inline double numberText(const std::string& text) {
  if (text.empty()) return 0;
  if (text.size() > 2 && text[0] == '0') {
    const int base = text[1] == 'x' || text[1] == 'X' ? 16 : text[1] == 'b' || text[1] == 'B' ? 2 : text[1] == 'o' || text[1] == 'O' ? 8 : 0;
    if (base) {
      std::string bits;
      const unsigned width = base == 16 ? 4 : base == 8 ? 3 : 1;
      for (size_t i = 2; i < text.size(); ++i) {
        const char c = text[i];
        const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (digit < 0 || digit >= base) return nan;
        for (unsigned bit = width; bit > 0; --bit) bits.push_back(digit & (1u << (bit-1)) ? '1' : '0');
      }
      bits.insert(0,(4-bits.size()%4)%4,'0');
      std::string hex = "0x";
      for (size_t i = 0; i < bits.size(); i += 4) {
        unsigned digit = 0;
        for (unsigned bit = 0; bit < 4; ++bit) digit = digit*2+(bits[i+bit]-'0');
        hex.push_back("0123456789abcdef"[digit]);
      }
      return std::strtod(hex.c_str(),nullptr);
    }
  }
  return decimal(text, true);
}
inline double length(const Value& value) {
  if (number(value)) return value.number;
  if (!string(value)) return nan;
  auto text = trim(value.text);
  if (text.size() >= 2 && std::tolower(text[text.size()-2]) == 'p' && std::tolower(text.back()) == 'x') text.resize(text.size()-2);
  size_t at = !text.empty() && text[0] == '-' ? 1 : 0;
  const size_t start = at;
  while (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]))) ++at;
  if (at == start) return nan;
  if (at < text.size() && text[at] == '.') {
    const size_t start = ++at;
    while (at < text.size() && std::isdigit(static_cast<unsigned char>(text[at]))) ++at;
    if (at == start) return nan;
  }
  return at == text.size() ? decimal(text) : nan;
}
inline double lengthOr(const Value& value, double fallback = 0) {
  if (number(value)) return value.number;
  const double n = length(value);
  return std::isnan(n) ? fallback : n;
}
inline double amount(const Value& value, double fallback = 1) {
  if (number(value)) return value.number;
  if (!string(value)) return fallback;
  const auto text = trim(value.text);
  const auto result = decimal(text);
  return ends(text, "%") ? result / 100 : std::isnan(result) ? fallback : result;
}
inline double angle(const Value& value) {
  constexpr double pi = 3.14159265358979323846;
  if (number(value)) return value.number * pi / 180;
  if (!string(value)) return 0;
  const auto text = trim(value.text);
  const auto n = decimal(text);
  if (ends(text, "deg")) return n * pi / 180;
  if (ends(text, "rad")) return n;
  if (ends(text, "turn")) return n * 2 * pi;
  if (ends(text, "grad")) return n * pi / 200;
  return std::isnan(n) ? 0 : n * pi / 180;
}
inline double scalar(const Value& value, int mode) {
  if (number(value)) return std::isfinite(value.number) ? value.number : nan;
  if (!string(value)) return nan;
  auto text = trim(value.text);
  if (mode == 0 && text.empty()) return nan;
  const bool px = ends(text, "px");
  if (mode == 0 && px) text.resize(text.size()-2);
  const double result = mode == 1 && px ? decimal(text) : numberText(text);
  return std::isfinite(result) ? result : nan;
}
inline Value op(const char* type, double value) { return record({{"type", type}, {"value", value}}); }
inline Value dropShadow(std::string text) {
  std::string color;
  for (size_t at = 0; at < text.size(); ++at) {
    const char* names[] = {"rgba", "rgb", "hsla", "hsl", "hwb", "lab", "lch", "oklab", "oklch", "color"};
    bool found = false;
    for (auto name : names) {
      const size_t size = std::char_traits<char>::length(name);
      if (at + size > text.size()) continue;
      std::string token = text.substr(at, size);
      std::transform(token.begin(), token.end(), token.begin(), [](unsigned char c) { return std::tolower(c); });
      if (token != name) continue;
      size_t open = at + size;
      while (const auto width = spaceAt(text, open)) open += width;
      if (open == text.size() || text[open] != '(') continue;
      const auto close = text.find(')', open);
      if (close == std::string::npos) continue;
      color = text.substr(at, close - at + 1);
      text.erase(at, close - at + 1);
      found = true;
      break;
    }
    if (found) break;
  }
  std::vector<double> lengths;
  size_t at = 0;
  while (at < text.size()) {
    while (const auto width = spaceAt(text, at)) at += width;
    const size_t start = at;
    while (at < text.size() && !spaceAt(text, at)) ++at;
    if (at == start) break;
    auto token = text.substr(start, at - start);
    const double n = length(Value(token));
    if (!std::isnan(n)) lengths.push_back(n);
    else if (color.empty()) color = token;
  }
  if (lengths.size() < 2) return {};
  return record({{"type", "drop-shadow"}, {"offsetX", lengths[0]}, {"offsetY", lengths[1]}, {"blurRadius", lengths.size() > 2 ? lengths[2] : 0}, {"color", color.empty() ? "black" : color}});
}
inline Value filterCall(const std::string& name, const std::string& args) {
  if (name == "brightness" || name == "contrast" || name == "grayscale" || name == "invert" || name == "opacity" || name == "saturate" || name == "sepia") return op(name.c_str(), amount(Value(args)));
  if (name == "blur") return op("blur", lengthOr(Value(args)));
  if (name == "hue-rotate" || name == "huerotate") return op("hue-rotate", angle(Value(args)));
  if (name == "drop-shadow" || name == "dropshadow") return dropShadow(args);
  return {};
}
inline Value filterObject(const Value& value) {
  for (const char* type : {"brightness", "blur", "contrast", "grayscale", "hueRotate", "invert", "opacity", "saturate", "sepia"}) {
    const auto& v = value.get(type);
    if (!present(v)) continue;
    if (std::string_view(type) == "blur") return op(type, lengthOr(v));
    if (std::string_view(type) == "hueRotate") return op("hue-rotate", angle(v));
    return op(type, amount(v));
  }
  const auto& matrix = value.get("_colorMatrix");
  if (matrix.items.size() == 20 || (matrix.kind == PEACH_SERVICE_RESOURCE && matrix.number == 20)) return record({{"type", "color-matrix"}, {"matrix", matrix}});
  if (present(value.get("_colorMultiply"))) return record({{"type", "color-multiply"}, {"color", value.get("_colorMultiply")}});
  if (yes(value.get("_luminanceToAlpha")))
    return record({{"type", "color-matrix"},
        {"matrix", list({0.0, 0.0, 0.0, 0.0, 0.0,
            0.0, 0.0, 0.0, 0.0, 0.0,
            0.0, 0.0, 0.0, 0.0, 0.0,
            0.2126, 0.7152, 0.0722, 0.0, 0.0})}});
  if (present(value.get("_opaqueBlur"))) return record({{"type", "opaque-blur"}, {"value", value.get("_opaqueBlur")}});
  if (present(value.get("_metalShaderEffect"))) return record({{"type", "metal-shader-effect"}, {"effect", value.get("_metalShaderEffect")}});
  const auto& shadow = value.get("dropShadow");
  if (!present(shadow)) return {};
  if (string(shadow)) return dropShadow(shadow.text);
  auto fallbackLength = [&](const char* key) { return lengthOr(shadow.get(key)); };
  return record({{"type", "drop-shadow"}, {"offsetX", fallbackLength("offsetX")}, {"offsetY", fallbackLength("offsetY")}, {"blurRadius", fallbackLength("standardDeviation")}, {"color", fallback(shadow.get("color"), Value("black"))}});
}
inline Value filters(const Value& value) {
  auto result = Value::array();
  if (array(value) || object(value)) {
    const auto append = [&](const Value& v) { if (object(v)) { auto parsed = filterObject(v); if (parsed.defined()) result.items.push_back(std::move(parsed)); } };
    if (array(value)) for (const auto& v : value.items) append(v);
    else append(value);
    return result;
  }
  if (!string(value)) return result;
  const auto& text = value.text;
  size_t cursor = 0;
  while (cursor < text.size()) {
    auto isName = [](unsigned char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-'; };
    if (!isName(text[cursor])) { ++cursor; continue; }
    const size_t start = cursor;
    while (cursor < text.size() && isName(text[cursor])) ++cursor;
    auto name = text.substr(start, cursor-start);
    while (const auto width = spaceAt(text, cursor)) cursor += width;
    if (cursor == text.size() || text[cursor] != '(') continue;
    const size_t open = ++cursor;
    // drop-shadow can carry a color function with its own parentheses.
    size_t depth = 1;
    while (cursor < text.size()) {
      if (text[cursor] == '(') ++depth;
      if (text[cursor] == ')' && --depth == 0) break;
      ++cursor;
    }
    if (cursor == text.size()) break;
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return std::tolower(c); });
    auto parsed = filterCall(name, trim(text.substr(open, cursor-open)));
    if (parsed.defined()) result.items.push_back(std::move(parsed));
    ++cursor;
  }
  return result;
}
inline uint32_t unsignedColor(double color) {
  if (!std::isfinite(color) || color == 0) return 0;
  double wrapped = std::fmod(std::trunc(color), 4294967296.0);
  if (wrapped < 0) wrapped += 4294967296.0;
  return static_cast<uint32_t>(wrapped);
}
inline std::array<double, 4> rgbaChannels(double color) {
  const uint32_t value = unsignedColor(color);
  return {double((value >> 16) & 255) / 255, double((value >> 8) & 255) / 255,
          double(value & 255) / 255, double(value >> 24) / 255};
}
inline Value rgba(double color) {
  const auto [r, g, b, a] = rgbaChannels(color);
  return list({r, g, b, a});
}
inline bool project(const double* matrix, double x, double y, double width, double height, bool bounds, double* out) {
  double minX = INFINITY, minY = INFINITY, maxX = -INFINITY, maxY = -INFINITY;
  for (int corner = 0; corner < (bounds ? 4 : 1); ++corner) {
    const double px = x + (corner & 1 ? width : 0), py = y + (corner & 2 ? height : 0);
    const double divisor = matrix[6] * px + matrix[7] * py + matrix[8];
    if (divisor <= (bounds ? 1e-8 : 0) || !std::isfinite(divisor)) {
      out[0] = out[1] = nan;
      return !bounds;
    }
    const double tx = (matrix[0] * px + matrix[1] * py + matrix[2]) / divisor;
    const double ty = (matrix[3] * px + matrix[4] * py + matrix[5]) / divisor;
    if (!bounds) { out[0] = tx; out[1] = ty; return true; }
    if (!std::isfinite(tx) || !std::isfinite(ty)) return false;
    minX = std::min(minX, tx); minY = std::min(minY, ty); maxX = std::max(maxX, tx); maxY = std::max(maxY, ty);
  }
  out[0] = minX; out[1] = minY; out[2] = maxX-minX; out[3] = maxY-minY;
  return true;
}
}

namespace peach_style_policy {
inline bool visibleColor(const Value& value) {
  if (!present(value)) return false;
  if (object(value) || array(value) || value.kind == PEACH_SERVICE_RESOURCE) return true;
  if (number(value)) return std::isfinite(value.number) && value.number != 0 && (unsignedColor(value.number) >> 24) != 0;
  if (!string(value)) return true;
  auto text = trim(value.text);
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return std::tolower(c); });
  if (text.empty() || text == "transparent") return false;
  const auto hex = [](std::string_view s) { return std::all_of(s.begin(), s.end(), [](unsigned char c) { return std::isxdigit(c); }); };
  if (text[0] == '#' && text.back() == '0' && (text.size() == 2 || (text.size() == 5 && hex(std::string_view(text).substr(1, 3))))) return false;
  if (text.size() == 9 && text[0] == '#' && hex(std::string_view(text).substr(1)) && ends(text, "00")) return false;
  for (const char* name : {"rgba(", "hsla("}) {
    const auto start = text.rfind(name);
    if (start == std::string::npos || text.back() != ')') continue;
    const auto end = text.find(')', start);
    if (end != text.size()-1) continue;
    const auto separator = text.find_last_of(",/");
    if (separator == std::string::npos || separator < start) continue;
    const auto alpha = trim(text.substr(separator+1, end-separator-1));
    if (alpha == "0") return false;
    if (alpha.size() > 2 && alpha[0] == '0' && alpha[1] == '.' && std::all_of(alpha.begin()+2, alpha.end(), [](char c) { return c == '0'; })) return false;
  }
  return true;
}
template<class Get, class Read> bool ownInk(Get get, Read read) {
  if (visibleColor(get("backgroundColor")) || read(0)) return true;
  for (const char* key : {"_liquidGlass", "_liquidGlassEdge", "_liquidGlassMaterialTint", "_androidRipple", "_androidSwitch", "_filter", "_squircle", "backdropFilter", "_tenantBlur", "_backdropGroupCapture", "_plusVibrancy", "_backdropColorMatrix", "_legacyVibrancy", "_coreAnimationWarp"})
    if (get(key).truthy()) return true;
  return read(1) || read(2) || read(3);
}
template<class Get> bool layoutClipsOrBlends(Get get) {
  const auto opacity = get("opacity");
  if (opacity.defined() && !(number(opacity) && opacity.number == 1)) return true;
  const auto overflow = get("overflow");
  if (string(overflow) && (overflow.text == "hidden" || overflow.text == "scroll")) return true;
  const auto display = get("display");
  return string(display) && display.text == "none";
}
template<class Get, class Read> bool layoutOnly(Get get, Read read, bool fresh = false) {
  if (fresh && layoutClipsOrBlends(get)) return false;
  if (yes(get("_repaintBoundary")) || ownInk(get, read) || read(4) || read(5)) return false;
  return fresh || !layoutClipsOrBlends(get);
}
}

namespace peach_style_policy {
inline Value cssColor(const std::string& text) {
  float rgba[4];
  if (!peach_style_store::parseStyleColor(text, rgba)) return Value::null();
  return list({double(rgba[0]), double(rgba[1]), double(rgba[2]), double(rgba[3])});
}
// a processed color as css channels: the three bytes, then the alpha fraction unless it is
// opaque. the browser writes the css text, so its number text needs no formatter here
inline Value processedColor(double color) {
  const auto value = unsignedColor(color);
  const double alpha = double(value >> 24) / 255;
  auto channels = list({double((value >> 16) & 255), double((value >> 8) & 255), double(value & 255)});
  if (alpha < .999) channels.items.push_back(alpha);
  return channels;
}
inline double colorAlpha(const Value& value) {
  if (!present(value)) return 0;
  if (number(value)) return unsignedColor(value.number) >> 24;
  if (!string(value)) return 255;
  const auto parsed = cssColor(value.text);
  return parsed.kind == PEACH_SERVICE_NULL ? 255 : std::floor(at(parsed, 3).number * 255 + .5);
}
}

namespace peach_style_policy {
inline Value normalizePixelText(const std::string& text) {
  if (!ends(text, "px") || trim(text) != text) return Value(text);
  const auto parsed = length(Value(text));
  return std::isnan(parsed) ? Value(text) : Value(parsed);
}
inline Value imageResizeMode(const Value& input) {
  if (present(at(input,0))) return at(input,0);
  const auto& prop = at(input,1);
  const bool audit = at(input,4).truthy();
  if (string(prop) && (audit || prop.text == "cover" || prop.text == "contain" || prop.text == "stretch" || prop.text == "center" || prop.text == "repeat" || prop.text == "none")) return prop;
  if (present(at(input,2))) return at(input,2);
  return audit && !at(input,3).truthy() ? Value::null() : Value("cover");
}
inline Value aspectRatio(const Value& value, bool development) {
  if (number(value)) return value;
  if (!string(value)) return development && value.truthy() ? Value::null() : Value();
  std::vector<std::string> parts;
  size_t start = 0;
  for (;;) {
    const auto end = value.text.find('/',start);
    parts.push_back(trim(value.text.substr(start,end-start)));
    if (end == std::string::npos) break;
    start = end+1;
  }
  if (std::find(parts.begin(),parts.end(),"auto") != parts.end()) return {};
  bool invalid = false;
  for (const auto& part : parts) invalid = invalid || std::isnan(numberText(part));
  if (development && (invalid || parts.size() > 2)) return Value::null();
  if (invalid) return {};
  return Value(parts.size() == 2 ? numberText(parts[0])/numberText(parts[1]) : numberText(parts[0]));
}
}

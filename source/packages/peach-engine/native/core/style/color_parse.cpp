#include "color_parse.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "style_store.h"

namespace peach_style_store {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct NamedColor {
  const char* name;
  uint32_t rgba;
};

constexpr NamedColor kNamedColors[] = {
    {"aliceblue", 0xf0f8ffffu},
    {"antiquewhite", 0xfaebd7ffu},
    {"aqua", 0x00ffffffu},
    {"aquamarine", 0x7fffd4ffu},
    {"azure", 0xf0ffffffu},
    {"beige", 0xf5f5dcffu},
    {"bisque", 0xffe4c4ffu},
    {"black", 0x000000ffu},
    {"blanchedalmond", 0xffebcdffu},
    {"blue", 0x0000ffffu},
    {"blueviolet", 0x8a2be2ffu},
    {"brown", 0xa52a2affu},
    {"burlywood", 0xdeb887ffu},
    {"cadetblue", 0x5f9ea0ffu},
    {"chartreuse", 0x7fff00ffu},
    {"chocolate", 0xd2691effu},
    {"coral", 0xff7f50ffu},
    {"cornflowerblue", 0x6495edffu},
    {"cornsilk", 0xfff8dcffu},
    {"crimson", 0xdc143cffu},
    {"cyan", 0x00ffffffu},
    {"darkblue", 0x00008bffu},
    {"darkcyan", 0x008b8bffu},
    {"darkgoldenrod", 0xb8860bffu},
    {"darkgray", 0xa9a9a9ffu},
    {"darkgreen", 0x006400ffu},
    {"darkgrey", 0xa9a9a9ffu},
    {"darkkhaki", 0xbdb76bffu},
    {"darkmagenta", 0x8b008bffu},
    {"darkolivegreen", 0x556b2fffu},
    {"darkorange", 0xff8c00ffu},
    {"darkorchid", 0x9932ccffu},
    {"darkred", 0x8b0000ffu},
    {"darksalmon", 0xe9967affu},
    {"darkseagreen", 0x8fbc8fffu},
    {"darkslateblue", 0x483d8bffu},
    {"darkslategray", 0x2f4f4fffu},
    {"darkslategrey", 0x2f4f4fffu},
    {"darkturquoise", 0x00ced1ffu},
    {"darkviolet", 0x9400d3ffu},
    {"deeppink", 0xff1493ffu},
    {"deepskyblue", 0x00bfffffu},
    {"dimgray", 0x696969ffu},
    {"dimgrey", 0x696969ffu},
    {"dodgerblue", 0x1e90ffffu},
    {"firebrick", 0xb22222ffu},
    {"floralwhite", 0xfffaf0ffu},
    {"forestgreen", 0x228b22ffu},
    {"fuchsia", 0xff00ffffu},
    {"gainsboro", 0xdcdcdcffu},
    {"ghostwhite", 0xf8f8ffffu},
    {"gold", 0xffd700ffu},
    {"goldenrod", 0xdaa520ffu},
    {"gray", 0x808080ffu},
    {"green", 0x008000ffu},
    {"greenyellow", 0xadff2fffu},
    {"grey", 0x808080ffu},
    {"honeydew", 0xf0fff0ffu},
    {"hotpink", 0xff69b4ffu},
    {"indianred", 0xcd5c5cffu},
    {"indigo", 0x4b0082ffu},
    {"ivory", 0xfffff0ffu},
    {"khaki", 0xf0e68cffu},
    {"lavender", 0xe6e6faffu},
    {"lavenderblush", 0xfff0f5ffu},
    {"lawngreen", 0x7cfc00ffu},
    {"lemonchiffon", 0xfffacdffu},
    {"lightblue", 0xadd8e6ffu},
    {"lightcoral", 0xf08080ffu},
    {"lightcyan", 0xe0ffffffu},
    {"lightgoldenrodyellow", 0xfafad2ffu},
    {"lightgray", 0xd3d3d3ffu},
    {"lightgreen", 0x90ee90ffu},
    {"lightgrey", 0xd3d3d3ffu},
    {"lightpink", 0xffb6c1ffu},
    {"lightsalmon", 0xffa07affu},
    {"lightseagreen", 0x20b2aaffu},
    {"lightskyblue", 0x87cefaffu},
    {"lightslategray", 0x778899ffu},
    {"lightslategrey", 0x778899ffu},
    {"lightsteelblue", 0xb0c4deffu},
    {"lightyellow", 0xffffe0ffu},
    {"lime", 0x00ff00ffu},
    {"limegreen", 0x32cd32ffu},
    {"linen", 0xfaf0e6ffu},
    {"magenta", 0xff00ffffu},
    {"maroon", 0x800000ffu},
    {"mediumaquamarine", 0x66cdaaffu},
    {"mediumblue", 0x0000cdffu},
    {"mediumorchid", 0xba55d3ffu},
    {"mediumpurple", 0x9370dbffu},
    {"mediumseagreen", 0x3cb371ffu},
    {"mediumslateblue", 0x7b68eeffu},
    {"mediumspringgreen", 0x00fa9affu},
    {"mediumturquoise", 0x48d1ccffu},
    {"mediumvioletred", 0xc71585ffu},
    {"midnightblue", 0x191970ffu},
    {"mintcream", 0xf5fffaffu},
    {"mistyrose", 0xffe4e1ffu},
    {"moccasin", 0xffe4b5ffu},
    {"navajowhite", 0xffdeadffu},
    {"navy", 0x000080ffu},
    {"oldlace", 0xfdf5e6ffu},
    {"olive", 0x808000ffu},
    {"olivedrab", 0x6b8e23ffu},
    {"orange", 0xffa500ffu},
    {"orangered", 0xff4500ffu},
    {"orchid", 0xda70d6ffu},
    {"palegoldenrod", 0xeee8aaffu},
    {"palegreen", 0x98fb98ffu},
    {"paleturquoise", 0xafeeeeffu},
    {"palevioletred", 0xdb7093ffu},
    {"papayawhip", 0xffefd5ffu},
    {"peachpuff", 0xffdab9ffu},
    {"peru", 0xcd853fffu},
    {"pink", 0xffc0cbffu},
    {"plum", 0xdda0ddffu},
    {"powderblue", 0xb0e0e6ffu},
    {"purple", 0x800080ffu},
    {"rebeccapurple", 0x663399ffu},
    {"red", 0xff0000ffu},
    {"rosybrown", 0xbc8f8fffu},
    {"royalblue", 0x4169e1ffu},
    {"saddlebrown", 0x8b4513ffu},
    {"salmon", 0xfa8072ffu},
    {"sandybrown", 0xf4a460ffu},
    {"seagreen", 0x2e8b57ffu},
    {"seashell", 0xfff5eeffu},
    {"sienna", 0xa0522dffu},
    {"silver", 0xc0c0c0ffu},
    {"skyblue", 0x87ceebffu},
    {"slateblue", 0x6a5acdffu},
    {"slategray", 0x708090ffu},
    {"slategrey", 0x708090ffu},
    {"snow", 0xfffafaffu},
    {"springgreen", 0x00ff7fffu},
    {"steelblue", 0x4682b4ffu},
    {"tan", 0xd2b48cffu},
    {"teal", 0x008080ffu},
    {"thistle", 0xd8bfd8ffu},
    {"tomato", 0xff6347ffu},
    {"transparent", 0x00000000u},
    {"turquoise", 0x40e0d0ffu},
    {"violet", 0xee82eeffu},
    {"wheat", 0xf5deb3ffu},
    {"white", 0xffffffffu},
    {"whitesmoke", 0xf5f5f5ffu},
    {"yellow", 0xffff00ffu},
    {"yellowgreen", 0x9acd32ffu},
};

std::string_view trimSv(std::string_view s) {
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
  while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
  return s;
}

bool eqIgnoreCase(std::string_view a, std::string_view b) {
  if (a.size() != b.size()) return false;
  for (size_t i = 0; i < a.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(a[i])) !=
        std::tolower(static_cast<unsigned char>(b[i]))) {
      return false;
    }
  }
  return true;
}

int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

float clamp01(double v) {
  if (!std::isfinite(v)) return 0.0f;
  if (v <= 0.0) return 0.0f;
  if (v >= 1.0) return 1.0f;
  return static_cast<float>(v);
}

bool parseDoubleStrict(std::string_view s, double& out) {
  s = trimSv(s);
  if (s.empty()) return false;
  char buf[64];
  if (s.size() >= sizeof(buf)) return false;
  for (size_t i = 0; i < s.size(); ++i) buf[i] = s[i];
  buf[s.size()] = '\0';
  char* end = nullptr;
  double v = std::strtod(buf, &end);
  if (end != buf + s.size() || !std::isfinite(v)) return false;
  out = v;
  return true;
}

// a missing component (none) reads as zero, in a percentage slot too
bool parseNumberOrPercent(std::string_view s, double percentScale, double& out, bool& isPct) {
  s = trimSv(s);
  if (s.empty()) return false;
  if (eqIgnoreCase(s, "none")) {
    isPct = true;
    out = 0;
    return true;
  }
  if (s.back() == '%') {
    double v = 0;
    if (!parseDoubleStrict(s.substr(0, s.size() - 1), v)) return false;
    isPct = true;
    out = (v / 100.0) * percentScale;
    return true;
  }
  double v = 0;
  if (!parseDoubleStrict(s, v)) return false;
  isPct = false;
  out = v;
  return true;
}

bool parseAlpha(std::string_view s, double& out) {
  bool isPct = false;
  double v = 0;
  if (!parseNumberOrPercent(s, 1.0, v, isPct)) return false;
  out = clamp01(v);
  return true;
}

bool parseHueDegrees(std::string_view s, double& outDeg) {
  s = trimSv(s);
  if (s.empty()) return false;
  if (eqIgnoreCase(s, "none")) {
    outDeg = 0;
    return true;
  }
  double mult = 1.0;
  if (s.size() > 3 && eqIgnoreCase(s.substr(s.size() - 3), "deg")) {
    s = s.substr(0, s.size() - 3);
  } else if (s.size() > 3 && eqIgnoreCase(s.substr(s.size() - 3), "rad")) {
    s = s.substr(0, s.size() - 3);
    mult = 180.0 / kPi;
  } else if (s.size() > 4 && eqIgnoreCase(s.substr(s.size() - 4), "turn")) {
    s = s.substr(0, s.size() - 4);
    mult = 360.0;
  } else if (s.size() > 4 && eqIgnoreCase(s.substr(s.size() - 4), "grad")) {
    s = s.substr(0, s.size() - 4);
    mult = 0.9;
  }
  double v = 0;
  if (!parseDoubleStrict(s, v)) return false;
  outDeg = v * mult;
  return true;
}

bool parseChannelTokens(
    std::string_view body,
    std::array<std::string_view, 3>& outChannels,
    std::string_view& outAlpha,
    bool& hasAlpha) {
  body = trimSv(body);
  hasAlpha = false;
  outAlpha = {};
  size_t count = 0;
  if (body.find(',') != std::string_view::npos) {
    size_t start = 0;
    while (start <= body.size()) {
      size_t comma = body.find(',', start);
      if (comma == std::string_view::npos) comma = body.size();
      std::string_view part = trimSv(body.substr(start, comma - start));
      // the legacy comma syntax has no missing components
      if (part.empty() || eqIgnoreCase(part, "none")) return false;
      if (count == outChannels.size()) {
        if (comma != body.size()) return false;
        hasAlpha = true;
        outAlpha = part;
        return true;
      }
      outChannels[count++] = part;
      start = comma + 1;
    }
    return count == outChannels.size();
  }

  size_t slash = body.find('/');
  if (slash != std::string_view::npos) {
    if (body.find('/', slash + 1) != std::string_view::npos) return false;
    hasAlpha = true;
    outAlpha = trimSv(body.substr(slash + 1));
    if (outAlpha.empty()) return false;
    body = trimSv(body.substr(0, slash));
  }
  size_t i = 0;
  while (i < body.size()) {
    while (i < body.size() && std::isspace(static_cast<unsigned char>(body[i]))) ++i;
    if (i >= body.size()) break;
    size_t start = i;
    while (i < body.size() && !std::isspace(static_cast<unsigned char>(body[i]))) ++i;
    if (count == outChannels.size()) return false;
    outChannels[count++] = body.substr(start, i - start);
  }
  return count == outChannels.size();
}

double hueToRgb(double p, double q, double t) {
  if (t < 0.0) t += 1.0;
  if (t > 1.0) t -= 1.0;
  if (t < 1.0 / 6.0) return p + (q - p) * 6.0 * t;
  if (t < 0.5) return q;
  if (t < 2.0 / 3.0) return p + (q - p) * (2.0 / 3.0 - t) * 6.0;
  return p;
}

double srgbFromLinear(double channel, bool clampGamut) {
  if (clampGamut && channel <= 0.0) return 0.0f;
  if (clampGamut && channel >= 1.0) return 1.0f;
  const double magnitude = std::abs(channel);
  const double encoded = magnitude <= 0.0031308
      ? 12.92 * magnitude
      : 1.055 * std::pow(magnitude, 1.0 / 2.4) - 0.055;
  return std::copysign(encoded, channel);
}

void labD50ToSrgb(double l, double a, double b, float outRgb[3], bool clampGamut) {
  constexpr double kKappa = 24389.0 / 27.0;
  constexpr double kEps = 216.0 / 24389.0;
  double fy = (l + 16.0) / 116.0;
  double fx = a / 500.0 + fy;
  double fz = fy - b / 200.0;
  auto invf = [&](double f, double& xyz) {
    double f3 = f * f * f;
    xyz = f3 > kEps ? f3 : (116.0 * f - 16.0) / kKappa;
  };
  double x = 0, y = 0, z = 0;
  invf(fx, x);
  y = l > kKappa * kEps ? fy * fy * fy : l / kKappa;
  invf(fz, z);
  x *= 0.3457 / 0.3585;
  z *= (1.0 - 0.3457 - 0.3585) / 0.3585;
  // Bradford D50 -> D65 -> linear sRGB combined matrix
  double lr = +3.1338561 * x - 1.6168667 * y - 0.4906146 * z;
  double lg = -0.9787684 * x + 1.9161415 * y + 0.0334540 * z;
  double lb = +0.0719453 * x - 0.2289914 * y + 1.4052427 * z;
  outRgb[0] = srgbFromLinear(lr, clampGamut);
  outRgb[1] = srgbFromLinear(lg, clampGamut);
  outRgb[2] = srgbFromLinear(lb, clampGamut);
}

}  // namespace

double linearFromSrgb(double channel) {
  const double magnitude = std::abs(channel);
  const double linear = magnitude <= 0.04045
      ? magnitude / 12.92
      : std::pow((magnitude + 0.055) / 1.055, 2.4);
  return std::copysign(linear, channel);
}

void hslToRgb(double hDeg, double s01, double l01, float outRgb[3]) {
  double h = std::fmod(hDeg, 360.0);
  if (h < 0.0) h += 360.0;
  h /= 360.0;
  if (s01 <= 0.0) {
    float v = clamp01(l01);
    outRgb[0] = v;
    outRgb[1] = v;
    outRgb[2] = v;
    return;
  }
  double q = l01 < 0.5 ? l01 * (1.0 + s01) : l01 + s01 - l01 * s01;
  double p = 2.0 * l01 - q;
  outRgb[0] = clamp01(hueToRgb(p, q, h + 1.0 / 3.0));
  outRgb[1] = clamp01(hueToRgb(p, q, h));
  outRgb[2] = clamp01(hueToRgb(p, q, h - 1.0 / 3.0));
}

std::array<double, 3> srgbToOklab(const float rgba[3]) {
  return linearToOklab(linearFromSrgb(rgba[0]), linearFromSrgb(rgba[1]), linearFromSrgb(rgba[2]));
}

std::array<double, 3> linearToOklab(double lr, double lg, double lb) {
  double l = std::cbrt(0.4122214708 * lr + 0.5363325363 * lg + 0.0514459929 * lb);
  double m = std::cbrt(0.2119034982 * lr + 0.6806995451 * lg + 0.1073969566 * lb);
  double s = std::cbrt(0.0883024619 * lr + 0.2817188376 * lg + 0.6299787005 * lb);
  const double lightness = 0.2104542553 * l + 0.793617785 * m - 0.0040720468 * s;
  const double a = 1.9779984951 * l - 2.428592205 * m + 0.4505937099 * s;
  const double b = 0.0259040371 * l + 0.7827717662 * m - 0.808675766 * s;
  return {lightness, a, b};
}

std::array<double, 3> oklabToSrgb(double l, double a, double b, bool clampGamut) {
  double l_ = l + 0.3963377774 * a + 0.2158037573 * b;
  double m_ = l - 0.1055613458 * a - 0.0638541728 * b;
  double s_ = l - 0.0894841775 * a - 1.2914855480 * b;
  double lc = l_ * l_ * l_;
  double mc = m_ * m_ * m_;
  double sc = s_ * s_ * s_;
  double lr = +4.0767416621 * lc - 3.3077115913 * mc + 0.2309699292 * sc;
  double lg = -1.2684380046 * lc + 2.6097574011 * mc - 0.3413193965 * sc;
  double lb = -0.0041960863 * lc - 0.7034186147 * mc + 1.7076147010 * sc;
  return {srgbFromLinear(lr, clampGamut), srgbFromLinear(lg, clampGamut),
          srgbFromLinear(lb, clampGamut)};
}

void oklabToSrgb(double l, double a, double b, float outRgb[3], bool clampGamut) {
  const auto rgb = oklabToSrgb(l, a, b, clampGamut);
  std::copy(rgb.begin(), rgb.end(), outRgb);
}

bool parseCssColor(std::string_view token, float outRgba[4], bool clampGamut) {
  std::string_view s = trimSv(token);
  if (s.empty()) return false;

  if (s.front() == '#') {
    std::string_view hex = s.substr(1);
    if (hex.size() == 3 || hex.size() == 4) {
      int r = hexVal(hex[0]);
      int g = hexVal(hex[1]);
      int b = hexVal(hex[2]);
      int a = hex.size() == 4 ? hexVal(hex[3]) : 15;
      if (r < 0 || g < 0 || b < 0 || a < 0) return false;
      outRgba[0] = static_cast<float>(r * 17) / 255.0f;
      outRgba[1] = static_cast<float>(g * 17) / 255.0f;
      outRgba[2] = static_cast<float>(b * 17) / 255.0f;
      outRgba[3] = static_cast<float>(a * 17) / 255.0f;
      return true;
    }
    if (hex.size() == 6 || hex.size() == 8) {
      auto byteAt = [&](size_t i) -> int {
        int hi = hexVal(hex[i]);
        int lo = hexVal(hex[i + 1]);
        return (hi < 0 || lo < 0) ? -1 : ((hi << 4) | lo);
      };
      int r = byteAt(0);
      int g = byteAt(2);
      int b = byteAt(4);
      int a = hex.size() == 8 ? byteAt(6) : 255;
      if (r < 0 || g < 0 || b < 0 || a < 0) return false;
      outRgba[0] = static_cast<float>(r) / 255.0f;
      outRgba[1] = static_cast<float>(g) / 255.0f;
      outRgba[2] = static_cast<float>(b) / 255.0f;
      outRgba[3] = static_cast<float>(a) / 255.0f;
      return true;
    }
    return false;
  }

  size_t paren = s.find('(');
  if (paren == std::string_view::npos) {
    char lower[32];
    if (s.size() >= sizeof(lower)) return false;
    for (size_t i = 0; i < s.size(); ++i) {
      unsigned char c = static_cast<unsigned char>(s[i]);
      if (c < 'A' || (c > 'Z' && c < 'a') || c > 'z') return false;
      lower[i] = static_cast<char>(std::tolower(c));
    }
    lower[s.size()] = '\0';
    std::string_view needle(lower, s.size());
    constexpr size_t count = sizeof(kNamedColors) / sizeof(kNamedColors[0]);
    const NamedColor* end = kNamedColors + count;
    const NamedColor* it = std::lower_bound(
        kNamedColors,
        end,
        needle,
        [](const NamedColor& entry, std::string_view key) {
          return std::string_view(entry.name) < key;
        });
    if (it == end || std::string_view(it->name) != needle) return false;
    uint32_t c = it->rgba;
    outRgba[0] = static_cast<float>((c >> 24) & 0xffu) / 255.0f;
    outRgba[1] = static_cast<float>((c >> 16) & 0xffu) / 255.0f;
    outRgba[2] = static_cast<float>((c >> 8) & 0xffu) / 255.0f;
    outRgba[3] = static_cast<float>(c & 0xffu) / 255.0f;
    return true;
  }

  if (s.back() != ')') return false;
  std::string_view fn = trimSv(s.substr(0, paren));
  std::string_view body = s.substr(paren + 1, s.size() - paren - 2);

  if (eqIgnoreCase(fn, "rgb") || eqIgnoreCase(fn, "rgba")) {
    std::array<std::string_view, 3> ch;
    std::string_view alphaStr;
    bool hasAlpha = false;
    if (!parseChannelTokens(body, ch, alphaStr, hasAlpha)) return false;
    for (int i = 0; i < 3; ++i) {
      bool isPct = false;
      double v = 0;
      if (!parseNumberOrPercent(ch[i], 255.0, v, isPct)) return false;
      outRgba[i] = clamp01(v / 255.0);
    }
    double a = 1.0;
    if (hasAlpha && !parseAlpha(alphaStr, a)) return false;
    outRgba[3] = static_cast<float>(a);
    return true;
  }

  if (eqIgnoreCase(fn, "hsl") || eqIgnoreCase(fn, "hsla")) {
    std::array<std::string_view, 3> ch;
    std::string_view alphaStr;
    bool hasAlpha = false;
    if (!parseChannelTokens(body, ch, alphaStr, hasAlpha)) return false;
    double hDeg = 0;
    bool pctS = false, pctL = false;
    double sat = 0, lit = 0;
    if (!parseHueDegrees(ch[0], hDeg)) return false;
    if (!parseNumberOrPercent(ch[1], 100.0, sat, pctS) || !pctS) return false;
    if (!parseNumberOrPercent(ch[2], 100.0, lit, pctL) || !pctL) return false;
    hslToRgb(hDeg, std::clamp(sat / 100.0, 0.0, 1.0), std::clamp(lit / 100.0, 0.0, 1.0), outRgba);
    double a = 1.0;
    if (hasAlpha && !parseAlpha(alphaStr, a)) return false;
    outRgba[3] = static_cast<float>(a);
    return true;
  }

  if (eqIgnoreCase(fn, "hwb")) {
    std::array<std::string_view, 3> ch;
    std::string_view alphaStr;
    bool hasAlpha = false;
    if (!parseChannelTokens(body, ch, alphaStr, hasAlpha)) return false;
    if (body.find(',') != std::string_view::npos) return false;
    double hDeg = 0, w = 0, b = 0;
    bool pctW = false, pctB = false;
    if (!parseHueDegrees(ch[0], hDeg)) return false;
    if (!parseNumberOrPercent(ch[1], 100.0, w, pctW)) return false;
    if (!parseNumberOrPercent(ch[2], 100.0, b, pctB)) return false;
    w /= 100;
    b /= 100;
    if (w + b >= 1.0) {
      float gray = clamp01(w / (w + b));
      outRgba[0] = gray;
      outRgba[1] = gray;
      outRgba[2] = gray;
    } else {
      float pure[3]{};
      hslToRgb(hDeg, 1.0, 0.5, pure);
      double scale = 1.0 - w - b;
      outRgba[0] = clamp01(pure[0] * scale + w);
      outRgba[1] = clamp01(pure[1] * scale + w);
      outRgba[2] = clamp01(pure[2] * scale + w);
    }
    double a = 1.0;
    if (hasAlpha && !parseAlpha(alphaStr, a)) return false;
    outRgba[3] = static_cast<float>(a);
    return true;
  }

  if (eqIgnoreCase(fn, "oklab") || eqIgnoreCase(fn, "oklch")) {
    std::array<std::string_view, 3> ch;
    std::string_view alphaStr;
    bool hasAlpha = false;
    if (!parseChannelTokens(body, ch, alphaStr, hasAlpha)) return false;
    if (body.find(',') != std::string_view::npos) return false;
    bool pctL = false, pctA = false, pctB = false;
    double l = 0, v1 = 0, v2 = 0;
    if (!parseNumberOrPercent(ch[0], 1.0, l, pctL)) return false;
    if (eqIgnoreCase(fn, "oklab")) {
      if (!parseNumberOrPercent(ch[1], 0.4, v1, pctA)) return false;
      if (!parseNumberOrPercent(ch[2], 0.4, v2, pctB)) return false;
      oklabToSrgb(l, v1, v2, outRgba, clampGamut);
    } else {
      double hDeg = 0;
      if (!parseNumberOrPercent(ch[1], 0.4, v1, pctA)) return false;
      if (!parseHueDegrees(ch[2], hDeg)) return false;
      double rad = hDeg * kPi / 180.0;
      oklabToSrgb(l, v1 * std::cos(rad), v1 * std::sin(rad), outRgba, clampGamut);
    }
    double a = 1.0;
    if (hasAlpha && !parseAlpha(alphaStr, a)) return false;
    outRgba[3] = static_cast<float>(a);
    return true;
  }

  if (eqIgnoreCase(fn, "lab") || eqIgnoreCase(fn, "lch")) {
    std::array<std::string_view, 3> ch;
    std::string_view alphaStr;
    bool hasAlpha = false;
    if (!parseChannelTokens(body, ch, alphaStr, hasAlpha)) return false;
    if (body.find(',') != std::string_view::npos) return false;
    bool pctL = false, pctA = false, pctB = false;
    double l = 0, v1 = 0, v2 = 0;
    if (!parseNumberOrPercent(ch[0], 100.0, l, pctL)) return false;
    if (eqIgnoreCase(fn, "lab")) {
      if (!parseNumberOrPercent(ch[1], 125.0, v1, pctA)) return false;
      if (!parseNumberOrPercent(ch[2], 125.0, v2, pctB)) return false;
      labD50ToSrgb(l, v1, v2, outRgba, clampGamut);
    } else {
      double hDeg = 0;
      if (!parseNumberOrPercent(ch[1], 150.0, v1, pctA)) return false;
      if (!parseHueDegrees(ch[2], hDeg)) return false;
      double rad = hDeg * kPi / 180.0;
      labD50ToSrgb(l, v1 * std::cos(rad), v1 * std::sin(rad), outRgba, clampGamut);
    }
    double a = 1.0;
    if (hasAlpha && !parseAlpha(alphaStr, a)) return false;
    outRgba[3] = static_cast<float>(a);
    return true;
  }

  if (eqIgnoreCase(fn, "color")) {
    std::string_view trimmed = trimSv(body);
    std::string_view alphaStr;
    bool hasAlpha = false;
    size_t slash = trimmed.find('/');
    if (slash != std::string_view::npos) {
      if (trimmed.find('/', slash + 1) != std::string_view::npos) return false;
      hasAlpha = true;
      alphaStr = trimSv(trimmed.substr(slash + 1));
      if (alphaStr.empty()) return false;
      trimmed = trimSv(trimmed.substr(0, slash));
    }
    std::vector<std::string_view> parts;
    size_t i = 0;
    while (i < trimmed.size()) {
      while (i < trimmed.size() && std::isspace(static_cast<unsigned char>(trimmed[i]))) ++i;
      if (i >= trimmed.size()) break;
      size_t start = i;
      while (i < trimmed.size() && !std::isspace(static_cast<unsigned char>(trimmed[i]))) ++i;
      parts.push_back(trimmed.substr(start, i - start));
    }
    if (parts.size() != 4) return false;
    std::string_view cs = parts[0];
    double c[3]{};
    for (int k = 0; k < 3; ++k) {
      bool isPct = false;
      if (!parseNumberOrPercent(parts[k + 1], 1.0, c[k], isPct)) return false;
    }
    if (eqIgnoreCase(cs, "srgb")) {
      outRgba[0] = clampGamut ? clamp01(c[0]) : static_cast<float>(c[0]);
      outRgba[1] = clampGamut ? clamp01(c[1]) : static_cast<float>(c[1]);
      outRgba[2] = clampGamut ? clamp01(c[2]) : static_cast<float>(c[2]);
    } else if (eqIgnoreCase(cs, "srgb-linear")) {
      outRgba[0] = srgbFromLinear(c[0], clampGamut);
      outRgba[1] = srgbFromLinear(c[1], clampGamut);
      outRgba[2] = srgbFromLinear(c[2], clampGamut);
    } else if (eqIgnoreCase(cs, "display-p3")) {
      double lr = linearFromSrgb(c[0]);
      double lg = linearFromSrgb(c[1]);
      double lb = linearFromSrgb(c[2]);
      double sr = +1.2249401763 * lr - 0.2249401763 * lg;
      double sg = -0.0420569547 * lr + 1.0420569547 * lg;
      double sb = -0.0196375546 * lr - 0.0786360456 * lg + 1.0982736002 * lb;
      outRgba[0] = srgbFromLinear(sr, clampGamut);
      outRgba[1] = srgbFromLinear(sg, clampGamut);
      outRgba[2] = srgbFromLinear(sb, clampGamut);
    } else {
      return false;
    }
    double a = 1.0;
    if (hasAlpha && !parseAlpha(alphaStr, a)) return false;
    outRgba[3] = static_cast<float>(a);
    return true;
  }

  return false;
}

std::optional<uint32_t> packCssColor(std::string_view token) {
  float rgba[4];
  if (!parseCssColor(token, rgba)) return std::nullopt;
  uint32_t packed = 0;
  for (float channel : rgba)
    packed = (packed << 8) | static_cast<uint32_t>(std::lround(channel * 255.0f));
  return packed;
}

namespace {
int layerColorSpace(std::string_view text, size_t at) {
  const unsigned char c = text[at];
  if (c == 32 || (c >= 9 && c <= 13)) return 1;
  if (at+1 < text.size() && c == 0xc2 && uint8_t(text[at+1]) == 0xa0) return 2;
  if (at+2 >= text.size()) return 0;
  const uint8_t b = text[at+1], d = text[at+2];
  return (c == 0xe1 && b == 0x9a && d == 0x80) || (c == 0xe2 && b == 0x80 && ((d >= 0x80 && d <= 0x8a) || d == 0xa8 || d == 0xa9 || d == 0xaf)) ||
      (c == 0xe2 && b == 0x81 && d == 0x9f) || (c == 0xe3 && b == 0x80 && d == 0x80) || (c == 0xef && b == 0xbb && d == 0xbf) ? 3 : 0;
}
size_t layerColorSkip(std::string_view text, size_t at) {
  while (at < text.size()) { const int n = layerColorSpace(text,at); if (!n) break; at += n; }
  return at;
}
bool layerColorArguments(std::string_view text, size_t at, int count, int percent, int separators, int index, std::array<double,4>& out) {
  at = layerColorSkip(text,at);
  const size_t start = at;
  if (at < text.size() && (text[at] == '-' || text[at] == '+')) ++at;
  bool dot = false;
  std::vector<size_t> ends;
  for (; at < text.size(); ++at) {
    if (text[at] >= '0' && text[at] <= '9') ends.push_back(at+1);
    else if (text[at] == '.' && !dot) dot = true;
    else break;
  }
  for (auto it = ends.rbegin(); it != ends.rend(); ++it) {
    size_t end = *it;
    if (percent & (1<<index)) { if (end >= text.size() || text[end] != '%') continue; ++end; }
    end = layerColorSkip(text,end);
    const double value = std::strtod(std::string(text.substr(start,*it-start)).c_str(),nullptr);
    if (index+1 == count) {
      if (end < text.size() && text[end] == ')') { out[index] = value; return true; }
      continue;
    }
    if (separators == 1 || (separators == 2 && index+2 == count)) {
      const char delimiter = separators == 1 ? ',' : '/';
      if (end >= text.size() || text[end] != delimiter) continue;
      ++end;
    } else if (separators != 3 && end < text.size() && text[end] == ',') ++end;
    if (layerColorArguments(text,end,count,percent,separators,index+1,out)) { out[index] = value; return true; }
  }
  return false;
}
struct LayerColorForm { int count, percent, separators; };
bool layerColorFunction(std::string_view text, const char* name, std::initializer_list<LayerColorForm> forms, std::array<double,4>& out) {
  const std::string token = std::string(name)+'(';
  for (size_t at = text.find(token); at != std::string::npos; at = text.find(token,at+1))
    for (const auto& form : forms) if (layerColorArguments(text,at+token.size(),form.count,form.percent,form.separators,0,out)) {
      if (form.count==3) out[3]=1;
      return true;
    }
  return false;
}
double layerHue(double p, double q, double t) {
  if (t < 0) t += 1;
  if (t > 1) t -= 1;
  if (t < 1./6) return p+(q-p)*6*t;
  if (t < .5) return q;
  if (t < 2./3) return p+(q-p)*(2./3-t)*6;
  return p;
}

uint32_t colorByte(double value) {
  return std::isnan(value) ? 0u : static_cast<uint32_t>(std::clamp(std::floor(value+.5),0.,255.));
}
uint32_t packedReactColor(const std::array<double,3>& rgb,double alpha) {
  return (colorByte(rgb[0]*255)<<24) | (colorByte(rgb[1]*255)<<16) | (colorByte(rgb[2]*255)<<8) | colorByte(alpha*255);
}
}

double normalizeReactColor(double packed) {
  return packed>=0 && packed<=UINT32_MAX && std::trunc(packed)==packed ? packed : NAN;
}

double normalizeReactColor(std::string_view token) {
  if (token.empty()) return NAN;
  if (token.front()=='#') {
    const size_t n=token.size()-1;
    if (n==3 || n==4 || n==6 || n==8) {
      unsigned rgba=0;
      bool valid=true;
      for (const char digit:token.substr(1)) {
        const int hex=hexVal(digit);
        if (hex<0) { valid=false; break; }
        rgba=n<=4 ? (rgba<<8) | unsigned(17*hex) : (rgba<<4) | unsigned(hex);
      }
      if (valid) return n==3 || n==6 ? (rgba<<8) | 255u : rgba;
    }
  } else {
    if (token=="burntsienna") return 0xea7e5dffu;
    const auto found=std::lower_bound(std::begin(kNamedColors),std::end(kNamedColors),token,
        [](const NamedColor& color,std::string_view name) {return std::string_view(color.name)<name;});
    if (found!=std::end(kNamedColors) && found->name==token) return found->rgba;
  }
  std::array<double,4> values{};
  for (const auto* name:{"rgba","rgb"}) {
    if (layerColorFunction(token,name,{{3,0,0},{4,0,1},{4,0,2}},values)) {
      return (colorByte(std::trunc(values[0]))<<24) | (colorByte(std::trunc(values[1]))<<16) |
          (colorByte(std::trunc(values[2]))<<8) | colorByte(values[3]*255);
    }
  }
  const bool hsl=layerColorFunction(token,"hsl",{{3,6,0}},values) ||
      layerColorFunction(token,"hsla",{{4,6,1},{4,6,2}},values);
  if (!hsl && !layerColorFunction(token,"hwb",{{3,6,3},{4,6,2}},values)) return NAN;
  const double hue=std::fmod(std::fmod(values[0],360)+360,360)/360;
  const double a=std::clamp(values[1]/100,0.,1.), b=std::clamp(values[2]/100,0.,1.);
  if (hsl) {
    const double q=b<.5 ? b*(1+a) : b+a-b*a, p=2*b-q;
    return packedReactColor({layerHue(p,q,hue+1./3),layerHue(p,q,hue),layerHue(p,q,hue-1./3)},values[3]);
  }
  if (a+b>=1) {
    const auto gray=colorByte(a*255/(a+b));
    return gray*0x01010100u | colorByte(values[3]*255);
  }
  return packedReactColor({layerHue(0,1,hue+1./3)*(1-a-b)+a,layerHue(0,1,hue)*(1-a-b)+a,
      layerHue(0,1,hue-1./3)*(1-a-b)+a},values[3]);
}
bool parseReactColor(std::string_view token,float outRgba[4]) {
  const double packed=normalizeReactColor(token);
  if (std::isnan(packed)) return false;
  const auto rgba=static_cast<uint32_t>(packed);
  for (int i=0;i<4;++i) outRgba[i]=float((rgba>>(24-8*i)) & 255)/255;
  return true;
}

bool parseStyleColor(std::string_view token, float outRgba[4]) {
  if (token.empty() || token.size() > kStyleTextCapacity) return false;
  if (std::isspace(static_cast<unsigned char>(token.front())) ||
      std::isspace(static_cast<unsigned char>(token.back())))
    return false;
  struct CachedColor {
    char text[64]{};
    float rgba[4]{};
    size_t length = 0;
    bool valid = false;
  };
  static thread_local std::array<CachedColor, 128> cache;
  if (token.size() > sizeof(CachedColor::text)) return parseCssColor(token, outRgba);
  auto& entry = cache[std::hash<std::string_view>{}(token) % cache.size()];
  if (token == std::string_view(entry.text, entry.length)) {
    if (entry.valid) std::copy_n(entry.rgba, 4, outRgba);
    return entry.valid;
  }
  entry.length = token.size();
  std::memcpy(entry.text, token.data(), token.size());
  entry.valid = parseCssColor(token, outRgba);
  if (entry.valid) std::copy_n(outRgba, 4, entry.rgba);
  return entry.valid;
}

}  // namespace peach_style_store

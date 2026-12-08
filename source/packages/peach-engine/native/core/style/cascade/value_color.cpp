#include "value_color.h"

#include "value_tokens.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

// conversions and matrices follow the sample code of css color 4, section 18
namespace peach::css {
namespace {

using Matrix = std::array<ColorChannels, 3>;
constexpr double nan = std::numeric_limits<double>::quiet_NaN();

ColorChannels multiply(const Matrix& m, const ColorChannels& v) {
  return {m[0][0] * v[0] + m[0][1] * v[1] + m[0][2] * v[2],
          m[1][0] * v[0] + m[1][1] * v[1] + m[1][2] * v[2],
          m[2][0] * v[0] + m[2][1] * v[1] + m[2][2] * v[2]};
}

template <typename F>
ColorChannels each(const ColorChannels& v, F f) {
  return {f(v[0]), f(v[1]), f(v[2])};
}

double signedPow(double value, double exponent) {
  return std::copysign(std::pow(std::fabs(value), exponent), value);
}

double srgbToLinear(double c) {
  return std::fabs(c) <= 0.04045 ? c / 12.92 : std::copysign(std::pow((std::fabs(c) + 0.055) / 1.055, 2.4), c);
}

double linearToSrgb(double c) {
  return std::fabs(c) > 0.0031308 ? std::copysign(1.055 * std::pow(std::fabs(c), 1 / 2.4) - 0.055, c) : 12.92 * c;
}

constexpr double rec2020Alpha = 1.09929682680944, rec2020Beta = 0.018053968510807;

double rec2020ToLinear(double c) {
  return std::fabs(c) < rec2020Beta * 4.5
      ? c / 4.5
      : std::copysign(std::pow((std::fabs(c) + rec2020Alpha - 1) / rec2020Alpha, 1 / 0.45), c);
}

double linearToRec2020(double c) {
  return std::fabs(c) > rec2020Beta ? std::copysign(rec2020Alpha * std::pow(std::fabs(c), 0.45) - (rec2020Alpha - 1), c)
                                    : 4.5 * c;
}

double prophotoToLinear(double c) {
  return std::fabs(c) <= 16.0 / 512 ? c / 16 : signedPow(c, 1.8);
}

double linearToProphoto(double c) {
  return std::fabs(c) >= 1.0 / 512 ? signedPow(c, 1 / 1.8) : 16 * c;
}

constexpr Matrix srgbToXyz{{{0.41239079926595934, 0.357584339383878, 0.1804807884018343},
                            {0.21263900587151027, 0.715168678767756, 0.07219231536073371},
                            {0.01933081871559182, 0.11919477979462598, 0.9505321522496607}}};
constexpr Matrix xyzToSrgb{{{3.2409699419045226, -1.537383177570094, -0.4986107602930034},
                            {-0.9692436362808796, 1.8759675015077202, 0.04155505740717559},
                            {0.05563007969699366, -0.20397695888897652, 1.0569715142428786}}};
constexpr Matrix p3ToXyz{{{0.4865709486482162, 0.26566769316909306, 0.1982172852343625},
                          {0.2289745640697488, 0.6917385218365064, 0.079286914093745},
                          {0.0, 0.04511338185890264, 1.043944368900976}}};
constexpr Matrix xyzToP3{{{2.493496911941425, -0.9313836179191239, -0.40271078445071684},
                          {-0.8294889695615747, 1.7626640603183463, 0.023624685841943577},
                          {0.03584583024378447, -0.07617238926804182, 0.9568845240076872}}};
constexpr Matrix a98ToXyz{{{0.5766690429101305, 0.1855582379065463, 0.1882286462349947},
                           {0.29734497525053605, 0.6273635662554661, 0.07529145849399788},
                           {0.02703136138641234, 0.07068885253582723, 0.9913375368376388}}};
constexpr Matrix xyzToA98{{{2.0415879038107465, -0.5650069742788596, -0.34473135077832956},
                           {-0.9692436362808795, 1.8759675015077202, 0.04155505740717557},
                           {0.013444280632031142, -0.11836239223101838, 1.0151749943912054}}};
constexpr Matrix rec2020ToXyz{{{0.6369580483012914, 0.14461690358620832, 0.1688809751641721},
                               {0.2627002120112671, 0.6779980715188708, 0.05930171646986196},
                               {0.0, 0.028072693049087428, 1.060985057710791}}};
constexpr Matrix xyzToRec2020{{{1.716651187971268, -0.355670783776392, -0.253366281373660},
                               {-0.666684351832489, 1.616481236634939, 0.0157685458139111},
                               {0.017639857445311, -0.042770613257809, 0.942103121235474}}};
// prophoto is relative to d50
constexpr Matrix prophotoToXyz50{{{0.7977666449006423, 0.13518129740053308, 0.0313477341283922},
                                  {0.2880748288194013, 0.711835234241873, 0.00008993693872564},
                                  {0.0, 0.0, 0.8251046025104602}}};
constexpr Matrix xyz50ToProphoto{{{1.3457868816471583, -0.25557208737979464, -0.05110186497554526},
                                  {-0.5446307051249019, 1.5082477428451468, 0.02052744743642139},
                                  {0.0, 0.0, 1.2119675456389452}}};
// bradford chromatic adaptation
constexpr Matrix d65ToD50{{{1.0479297925449969, 0.022946870601609652, -0.05019226628920524},
                           {0.02962780877005599, 0.9904344267538799, -0.017073799063418826},
                           {-0.009243040646204504, 0.015055191490298152, 0.7518742814281371}}};
constexpr Matrix d50ToD65{{{0.955473421488075, -0.02309845494876471, 0.06325924320057072},
                           {-0.0283697093338637, 1.0099953980813041, 0.021041441191917323},
                           {0.012314014864481998, -0.020507649298898964, 1.330365926242124}}};
constexpr Matrix xyzToLms{{{0.8190224379967030, 0.3619062600528904, -0.1288737815209879},
                           {0.0329836539323885, 0.9292868615863434, 0.0361446663506424},
                           {0.0481771893596242, 0.2642395317527308, 0.6335478284694309}}};
constexpr Matrix lmsToOklab{{{0.2104542683093140, 0.7936177747023054, -0.0040720430116193},
                             {1.9779985324311684, -2.4285922420485799, 0.4505937096174110},
                             {0.0259040424655478, 0.7827717124575296, -0.8086757549230774}}};
constexpr Matrix oklabToLms{{{1.0, 0.3963377773761749, 0.2158037573099136},
                             {1.0, -0.1055613458156586, -0.0638541728258133},
                             {1.0, -0.0894841775298119, -1.2914855480194092}}};
constexpr Matrix lmsToXyz{{{1.2268798758459243, -0.5578149944602171, 0.2813910456659647},
                           {-0.0405757452148008, 1.1122868032803170, -0.0717110580655164},
                           {-0.0763729366746601, -0.4214933324022432, 1.5869240198367816}}};

constexpr ColorChannels d50White{0.3457 / 0.3585, 1.0, (1.0 - 0.3457 - 0.3585) / 0.3585};
constexpr double labKappa = 24389.0 / 27, labEpsilon = 216.0 / 24389;

ColorChannels xyz50ToLab(const ColorChannels& xyz) {
  const auto f = [](double v) { return v > labEpsilon ? std::cbrt(v) : (labKappa * v + 16) / 116; };
  const ColorChannels scaled{f(xyz[0] / d50White[0]), f(xyz[1] / d50White[1]), f(xyz[2] / d50White[2])};
  return {116 * scaled[1] - 16, 500 * (scaled[0] - scaled[1]), 200 * (scaled[1] - scaled[2])};
}

ColorChannels labToXyz50(const ColorChannels& lab) {
  const double fy = (lab[0] + 16) / 116, fx = lab[1] / 500 + fy, fz = fy - lab[2] / 200;
  const auto inverse = [](double f) { return f * f * f > labEpsilon ? f * f * f : (116 * f - 16) / labKappa; };
  return {inverse(fx) * d50White[0],
          (lab[0] > labKappa * labEpsilon ? fy * fy * fy : lab[0] / labKappa) * d50White[1],
          inverse(fz) * d50White[2]};
}

// rectangular to polar; a chroma this small has no meaningful hue
ColorChannels toPolar(const ColorChannels& rectangular, double achromatic) {
  const double chroma = std::hypot(rectangular[1], rectangular[2]);
  double hue = std::atan2(rectangular[2], rectangular[1]) * 180 / std::numbers::pi;
  if (hue < 0) hue += 360;
  return {rectangular[0], chroma, chroma < achromatic ? nan : hue};
}

ColorChannels fromPolar(const ColorChannels& polar) {
  if (std::isnan(polar[2])) return {polar[0], 0, 0};
  const double angle = polar[2] * std::numbers::pi / 180;
  return {polar[0], polar[1] * std::cos(angle), polar[1] * std::sin(angle)};
}

ColorChannels srgbToHsl(const ColorChannels& rgb) {
  const double high = std::max({rgb[0], rgb[1], rgb[2]}), low = std::min({rgb[0], rgb[1], rgb[2]});
  const double lightness = (high + low) / 2, delta = high - low;
  double hue = nan, saturation = 0;
  if (delta != 0) {
    saturation = lightness == 0 || lightness == 1 ? 0 : (high - lightness) / std::min(lightness, 1 - lightness);
    hue = high == rgb[0] ? (rgb[1] - rgb[2]) / delta + (rgb[1] < rgb[2] ? 6 : 0)
        : high == rgb[1] ? (rgb[2] - rgb[0]) / delta + 2
                         : (rgb[0] - rgb[1]) / delta + 4;
    hue *= 60;
  }
  if (saturation < 0) {
    hue += 180;
    saturation = -saturation;
  }
  if (hue >= 360) hue -= 360;
  return {saturation == 0 ? nan : hue, saturation * 100, lightness * 100};
}

ColorChannels hslToSrgb(const ColorChannels& hsl) {
  const double hue = std::isnan(hsl[0]) ? 0 : std::fmod(std::fmod(hsl[0], 360) + 360, 360);
  const double saturation = hsl[1] / 100, lightness = hsl[2] / 100;
  const double a = saturation * std::min(lightness, 1 - lightness);
  const auto f = [&](double n) {
    const double k = std::fmod(n + hue / 30, 12);
    return lightness - a * std::max(-1.0, std::min({k - 3, 9 - k, 1.0}));
  };
  return {f(0), f(8), f(4)};
}

ColorChannels srgbToHwb(const ColorChannels& rgb) {
  const double white = std::min({rgb[0], rgb[1], rgb[2]}), black = 1 - std::max({rgb[0], rgb[1], rgb[2]});
  return {white + black >= 1 ? nan : srgbToHsl(rgb)[0], white * 100, black * 100};
}

ColorChannels hwbToSrgb(const ColorChannels& hwb) {
  const double white = hwb[1] / 100, black = hwb[2] / 100;
  if (white + black >= 1) {
    const double gray = white / (white + black);
    return {gray, gray, gray};
  }
  return each(hslToSrgb({hwb[0], 100, 50}), [&](double c) { return c * (1 - white - black) + white; });
}

ColorChannels toXyz65(ColorSpace space, const ColorChannels& v) {
  using enum ColorSpace;
  switch (space) {
    case Srgb: return multiply(srgbToXyz, each(v, srgbToLinear));
    case SrgbLinear: return multiply(srgbToXyz, v);
    case DisplayP3: return multiply(p3ToXyz, each(v, srgbToLinear));
    case A98Rgb: return multiply(a98ToXyz, each(v, [](double c) { return signedPow(c, 563.0 / 256); }));
    case ProphotoRgb: return multiply(d50ToD65, multiply(prophotoToXyz50, each(v, prophotoToLinear)));
    case Rec2020: return multiply(rec2020ToXyz, each(v, rec2020ToLinear));
    case XyzD50: return multiply(d50ToD65, v);
    case XyzD65: return v;
    case Lab: return multiply(d50ToD65, labToXyz50(v));
    case Oklab: return multiply(lmsToXyz, each(multiply(oklabToLms, v), [](double c) { return c * c * c; }));
    case Lch: return toXyz65(Lab, fromPolar(v));
    case Oklch: return toXyz65(Oklab, fromPolar(v));
    case Hsl: return toXyz65(Srgb, hslToSrgb(v));
    case Hwb: return toXyz65(Srgb, hwbToSrgb(v));
  }
  return v;
}

ColorChannels fromXyz65(ColorSpace space, const ColorChannels& xyz) {
  using enum ColorSpace;
  switch (space) {
    case Srgb: return each(multiply(xyzToSrgb, xyz), linearToSrgb);
    case SrgbLinear: return multiply(xyzToSrgb, xyz);
    case DisplayP3: return each(multiply(xyzToP3, xyz), linearToSrgb);
    case A98Rgb: return each(multiply(xyzToA98, xyz), [](double c) { return signedPow(c, 256.0 / 563); });
    case ProphotoRgb: return each(multiply(xyz50ToProphoto, multiply(d65ToD50, xyz)), linearToProphoto);
    case Rec2020: return each(multiply(xyzToRec2020, xyz), linearToRec2020);
    case XyzD50: return multiply(d65ToD50, xyz);
    case XyzD65: return xyz;
    case Lab: return xyz50ToLab(multiply(d65ToD50, xyz));
    case Oklab: return multiply(lmsToOklab, each(multiply(xyzToLms, xyz), [](double c) { return std::cbrt(c); }));
    case Lch: return toPolar(fromXyz65(Lab, xyz), 0.0015);
    case Oklch: return toPolar(fromXyz65(Oklab, xyz), 0.000004);
    case Hsl: return srgbToHsl(fromXyz65(Srgb, xyz));
    case Hwb: return srgbToHwb(fromXyz65(Srgb, xyz));
  }
  return xyz;
}

}  // namespace

std::optional<ColorSpace> colorSpace(std::string_view name) {
  using enum ColorSpace;
  constexpr std::pair<std::string_view, ColorSpace> names[] = {
    {"srgb", Srgb}, {"srgb-linear", SrgbLinear}, {"display-p3", DisplayP3}, {"a98-rgb", A98Rgb},
    {"prophoto-rgb", ProphotoRgb}, {"rec2020", Rec2020}, {"xyz", XyzD65}, {"xyz-d50", XyzD50},
    {"xyz-d65", XyzD65}, {"lab", Lab}, {"oklab", Oklab}, {"hsl", Hsl}, {"hwb", Hwb}, {"lch", Lch},
    {"oklch", Oklch},
  };
  for (const auto& [spelling, space] : names)
    if (cssEqual(name, spelling)) return space;
  return {};
}

std::optional<size_t> hueChannel(ColorSpace space) {
  using enum ColorSpace;
  if (space == Hsl || space == Hwb) return 0;
  if (space == Lch || space == Oklch) return 2;
  return {};
}

ColorChannels fromSrgb(ColorSpace space, const ColorChannels& srgb) {
  using enum ColorSpace;
  if (space == Srgb) return srgb;
  if (space == Hsl) return srgbToHsl(srgb);
  if (space == Hwb) return srgbToHwb(srgb);
  return fromXyz65(space, toXyz65(Srgb, srgb));
}

ColorChannels toSrgb(ColorSpace space, const ColorChannels& channels) {
  using enum ColorSpace;
  if (space == Srgb) return channels;
  if (space == Hsl) return hslToSrgb(channels);
  if (space == Hwb) return hwbToSrgb(channels);
  return fromXyz65(Srgb, toXyz65(space, channels));
}

}  // namespace peach::css

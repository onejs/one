#include "glass_resolve.h"
#include "glass_config_schema.h"
#include "animated_glass.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cmath>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "../composite/glass_input.h"
#include "../core/js_math.h"

namespace peach_glass_resolve {

namespace {

constexpr char kGlassConfigSchema[] =
#define PEACH_GLASS_FIELD_TEXT(id, text, width) text ";"
    PEACH_GLASS_CONFIG_FIELDS(PEACH_GLASS_FIELD_TEXT)
#undef PEACH_GLASS_FIELD_TEXT
    ;

std::vector<std::string> schemaStrings(std::string_view text, char separator) {
  const auto parts = schemaParts(text, separator);
  return {parts.begin(), parts.end()};
}

struct ConfigSchema {
  std::vector<ConfigField> fields;
  int width = 0;

  void field(std::string_view text) {
    const auto group = text.find('{');
    if (group != text.npos) {
      for (const auto part : schemaParts(text.substr(group + 1, text.size() - group - 2), ';'))
        field(std::string(text.substr(0, group)) + '.' + std::string(part));
      return;
    }
    const auto suffix = text.find_first_of("*=#/");
    ConfigField result;
    result.path = schemaStrings(text.substr(0, suffix), '.');
    if (suffix != text.npos && text[suffix] == '*') {
      const auto colon = text.find(':', suffix);
      const int max = std::stoi(std::string(text.substr(suffix + 1, colon - suffix - 1)));
      ConfigSchema items;
      for (const auto part : schemaParts(text.substr(colon + 1), ',')) items.field(part);
      result.kind = ConfigField::kList;
      result.max = max;
      result.items = std::move(items.fields);
      width += 1 + max * items.width;
    } else if (suffix != text.npos && text[suffix] == '=') {
      result.kind = ConfigField::kEnum;
      result.options = schemaStrings(text.substr(suffix + 1), '|');
      ++width;
    } else if (suffix != text.npos && text[suffix] == '#') {
      result.kind = ConfigField::kKey;
      ++width;
    } else {
      const int count = suffix == text.npos ? 1 : std::stoi(std::string(text.substr(suffix + 1)));
      result.width = count;
      width += count;
    }
    fields.push_back(std::move(result));
  }
};

}  // namespace

const std::vector<ConfigField>& configFields() {
  static const auto schema = [] {
    ConfigSchema result;
    for (const auto part : schemaParts(kGlassConfigSchema, ';')) result.field(part);
    assert(result.width == kRecordLength);
    return result.fields;
  }();
  return schema;
}

namespace {

using peach_js::max;
using peach_js::min;
using Rgba = std::array<double, 4>;

constexpr double kPi = 3.141592653589793;
constexpr int kMergeContours = 3;
constexpr int kContourWidth = 10;
constexpr int kMemberWidth = 7;
constexpr double kDefaultCapturePadding = 22;

enum Material { kSidebar = 6 };
enum Variant { kSoft = 0, kLens = 1, kEnds = 2 };

// liquid-glass-shaders.ts: the default tint and undertone of each type
constexpr Rgba kLightTint[2] = {{1, 1, 1, 0.24}, {1, 1, 1, 0.1}};
constexpr Rgba kLightDarkTint[2] = {{1, 1, 1, 0.08}, {1, 1, 1, 0.03}};
constexpr Rgba kDarkTint[2] = {{0.1, 0.1, 0.11, 0.42}, {0.1, 0.1, 0.11, 0.18}};
constexpr Rgba kDarkDarkTint[2] = {{0, 0, 0, 0.2}, {0, 0, 0, 0.08}};

class Record {
 public:
  explicit Record(const double* values) : values_(values) {}
  const double* at(Field field) const { return values_ + fieldOffset(field); }
  double operator()(Field field, int index = 0) const { return at(field)[index]; }
  bool has(Field field, int index = 0) const { return !std::isnan((*this)(field, index)); }
  double get(Field field, double fallback, int index = 0) const {
    return has(field, index) ? (*this)(field, index) : fallback;
  }
  bool truthy(Field field, int index = 0) const {
    const double value = (*this)(field, index);
    return !std::isnan(value) && value != 0;
  }
  int code(Field field) const {
    return has(field) ? static_cast<int>((*this)(field)) : -1;
  }
  Rgba rgba(Field field) const {
    const double* v = at(field);
    return {v[0], v[1], v[2], v[3]};
  }

 private:
  const double* values_;
};

// a shadow's fields in their run (PEACH_GLASS_SHADOW_FIELDS)
struct Shadow {
  const double* v;
  bool present() const { return !std::isnan(v[0]); }
  double opacity(bool dark) const { return dark ? v[1] : v[0]; }
  double sigma() const { return v[2]; }
  double offsetY() const { return std::isnan(v[3]) ? 0 : v[3]; }
  double spreadX() const { return std::isnan(v[4]) ? 0 : v[4]; }
  double spreadY() const { return std::isnan(v[5]) ? spreadX() : v[5]; }
  bool afterCapture() const { return !std::isnan(v[6]) && v[6] != 0; }
  double stroke() const { return std::isnan(v[7]) ? 0 : v[7]; }
  bool continuous() const { return !std::isnan(v[8]) && v[8] != 0; }
};

struct Member {
  const double* v;
  double x() const { return v[0]; }
  double y() const { return v[1]; }
  double width() const { return v[2]; }
  double height() const { return v[3]; }
  double radius() const { return v[4]; }
  bool earlier() const { return v[5] != 0; }
  bool folded() const { return v[6] > 0; }
  double role() const { return v[6]; }
};

double orZero(double value) { return std::isnan(value) ? 0 : value; }
double orValue(double value, double fallback) { return std::isnan(value) ? fallback : value; }
bool flag(double value) { return !std::isnan(value) && value != 0; }

class Writer {
 public:
  explicit Writer(Sink& sink) : sink_(sink) {}
  double* fresh() {
    double* input = sink_.input();
    std::fill(input, input + kInputLength, 0.0);
    return input;
  }
  void command(int kind, double x, double y, double w, double h,
               std::span<const double> values = {}) {
    double* input = fresh();
    std::copy(values.begin(), values.end(), input);
    sink_.op(kind, x, y, w, h);
  }
  void command(int kind, double x, double y, double w, double h,
               std::initializer_list<double> values) {
    command(kind, x, y, w, h, std::span<const double>(values.begin(), values.size()));
  }
  Sink& sink() { return sink_; }

 private:
  Sink& sink_;
};

// the arrow as both glass paths read it: its base in card coordinates, its
// outward direction, depth, two unused profile slots and pinned corner: 1 plus
// the centre's distance from the start corner, or minus 1 and its distance
// from the end corner
std::array<double, 8> arrowValues(const Record& r) {
  const int direction = r.code(Field::ArrowDirection);
  const int pinned = r.code(Field::ArrowPinned);
  const double centre = r(Field::ArrowCentre);
  return {
      r(Field::ArrowX),
      r(Field::ArrowY),
      direction == 2 ? -1.0 : direction == 3 ? 1.0 : 0.0,
      direction == 0 ? -1.0 : direction == 1 ? 1.0 : 0.0,
      r(Field::ArrowDepth),
      0,
      0,
      pinned == 0   ? 1 + max(0, centre)
      : pinned == 1 ? -1 - max(0, r(Field::ArrowEdge) - centre)
                    : 0,
  };
}

bool hasArrow(const Record& r) { return r.has(Field::ArrowX); }

// a box shadow of the material's rounded rect, each corner its own radius. the
// footprint is clipped out, as RCTBoxShadow.mm does, so a translucent surface
// never darkens the content it is refracting
void boxShadow(Writer& out, const Record& r, double x, double y, double w, double h,
               const std::array<double, 4>& corners, Shadow shadow, double opacity,
               bool tall = false, int animatedOpacity = 0) {
  std::array<double, 21> values = {
      corners[0], corners[1], corners[2], corners[3], opacity, shadow.sigma(),
      shadow.offsetY(), shadow.spreadX(), shadow.spreadY(), shadow.stroke(),
      tall ? 1.0 : 0.0};
  if (hasArrow(r)) {
    const auto arrow = arrowValues(r);
    std::copy(arrow.begin(), arrow.end(), values.begin() + 11);
  }
  values[19] = shadow.continuous() ? 1 : -1;
  values[20] = animatedOpacity;
  out.command(3, x, y, w, h, values);
}

int contourCount(const Record& r) {
  const double count = orZero(r(Field::Contour));
  if (!std::isfinite(count) || count <= 0) return 0;
  return std::min(static_cast<int>(count), kMergeContours);
}
Shadow contourAt(const Record& r, int index) {
  return {r.at(Field::Contour) + 1 + index * kContourWidth};
}

// the contour shadows a container member's shader draws, as opacity for this
// scheme, sigma and spread x and y each
std::array<double, kMergeContours * 4> mergeContour(const Record& r, bool dark) {
  std::array<double, kMergeContours * 4> out{};
  for (int i = 0; i < contourCount(r); ++i) {
    const Shadow shadow = contourAt(r, i);
    out[i * 4] = shadow.opacity(dark);
    out[i * 4 + 1] = shadow.sigma();
    out[i * 4 + 2] = shadow.spreadX();
    out[i * 4 + 3] = shadow.spreadY();
  }
  return out;
}

void contour(Writer& out, const Record& r, double x, double y, double w, double h,
             const std::array<double, 4>& corners, bool dark) {
  const Shadow shadow{r.at(Field::Shadow)};
  const double opacity = shadow.opacity(dark);
  if (shadow.present() && shadow.afterCapture() && flag(opacity) && opacity > 0)
    boxShadow(out, r, x, y, w, h, corners, shadow, opacity);
  for (int i = 0; i < contourCount(r); ++i) {
    const Shadow ring = contourAt(r, i);
    const double ringOpacity = ring.opacity(dark);
    const bool presented = flag(ring.v[9]) &&
        i < (peach_animated_glass::kCount - peach_animated_glass::kContour) / 2;
    if (ringOpacity > 0 || presented)
      boxShadow(out, r, x, y, w, h, corners, ring, ringOpacity, false,
                presented ? 1 + 2 * i + (dark ? 1 : 0) : 0);
  }
}

void bodyTintMatrix(const Rgba& tint, bool dark, double* matrix) {
  const double red = tint[0], green = tint[1], blue = tint[2];
  const double high = max(max(red, green), blue), low = min(min(red, green), blue);
  const double range = high - low, lightness = (high + low) / 2;
  if (range == 0) {
    const double burn = lightness + 0.8 * (1 - lightness), dodge = 1 - 0.2 * lightness;
    const double gain = 0.25 / (burn * dodge);
    const double bias = (1 - (1 - 0.75 * lightness) / burn) / dodge;
    for (int channel = 0; channel < 3; ++channel) {
      matrix[channel * 4 + channel] = gain;
      matrix[channel * 4 + 3] = bias;
    }
    return;
  }
  const double saturation = range / (1 - std::abs(2 * lightness - 1));
  const double hue = high == red ? std::fmod((green - blue) / range + 6, 6) :
      high == green ? (blue - red) / range + 2 : (red - green) / range + 4;
  const double derivedLightness = lightness * (dark ? 1.1 : 0.6);
  const double amplitude = saturation * (dark ? 0.95 : 1.2) * min(derivedLightness, 1 - derivedLightness);
  constexpr double phases[] = {0, 8, 4};
  for (int channel = 0; channel < 3; ++channel) {
    const double k = std::fmod(phases[channel] + hue * 2, 12);
    const double derived = min(1, max(0, derivedLightness - amplitude * max(-1, min(min(k - 3, 9 - k), 1))));
    const double gain = (dark ? derived - tint[channel] : tint[channel] - derived) / (dark ? 0.6 : 0.85);
    const double bias = (dark ? tint[channel] : derived) - 0.15 * gain;
    matrix[channel * 4] = gain * 0.2126;
    matrix[channel * 4 + 1] = gain * 0.7152;
    matrix[channel * 4 + 2] = gain * 0.0722;
    matrix[channel * 4 + 3] = bias;
  }
}

int material(const Record& r, const Environment& env, Writer& out, double cornerRadius,
             double radius) {
  const bool dark = env.dark;
  if (env.tenantImage) out.sink().tenant(env.surface, env.tenantImage, env.tenantScale);
  double* input = out.fresh();
  input[0] = r(Field::Material);
  input[1] = dark ? 1 : 0;
  input[2] = r.get(Field::InteractionIntensity, 1);
  input[3] = r.get(Field::Materialization, 1);
  input[121] = r.get(Field::MaterialReferenceSize, 0);
  input[4] = cornerRadius;
  input[14] = r.code(Field::KeyboardIdiom) == 1 ? 1 : 0;
  if (r.truthy(Field::MaterialStyleCorners) && r.has(Field::CornerRadii))
    std::copy_n(r.at(Field::CornerRadii), 4, input + 15);
  if (hasArrow(r)) {
    input[5] = 1;
    const auto arrow = arrowValues(r);
    std::copy(arrow.begin(), arrow.end(), input + 6);
  }
  input[21] = env.tenantImage;
  input[22] = env.tenantImage ? env.tenantScale : 1;
  if (r.has(Field::AdaptiveForeground) && env.adaptiveEffect) {
    input[peach_glass_input::kUIKitHasInk] = 1;
    const auto& fields = peach_glass_input::kUIKitInkFields;
    for (size_t i = 0; i < fields.size(); ++i)
      input[fields[i]] = r(Field::AdaptiveForeground, i);
  }
  input[40] = env.motionSlot;
  input[43] = radius;
  const int type = r.code(Field::Type) == 0 ? 0 : 1;
  const Rgba tint = dark && r.has(Field::TintColorDark) ? r.rgba(Field::TintColorDark)
                    : r.has(Field::TintColor)           ? r.rgba(Field::TintColor)
                    : dark                              ? kDarkTint[type]
                                                        : kLightTint[type];
  std::copy(tint.begin(), tint.end(), input + 44);
  input[48] = r.get(Field::BodyOpacity, 1);
  input[49] = r.get(Field::InteractionGlow, 0);
  input[peach_glass_input::kUIKitCoveredFlattening] = r.get(Field::CoveredFlattening, 0);
  input[peach_glass_input::kUIKitDisableShadow] = Shadow{r.at(Field::Shadow)}.opacity(dark) == 0;
  const bool darkTint = dark && r.has(Field::MaterialTintDarkOpacity);
  const Field matrix = darkTint ? Field::MaterialTintDark : Field::MaterialTint;
  const Field matrixOpacity = darkTint ? Field::MaterialTintDarkOpacity : Field::MaterialTintOpacity;
  if (r.has(Field::GlassBodyTint) && r(Field::GlassBodyTint, 3) > 0) {
    const auto body = r.rgba(Field::GlassBodyTint);
    bodyTintMatrix(body, dark && r.code(Field::Material) != 1, input + 23);
    input[52] = body[3];
  } else if (r.has(matrixOpacity)) {
    const double* values = r.at(matrix);
    for (int i = 0; i < 12 && !std::isnan(values[i]); ++i) input[23 + i] = values[i];
    input[52] = r(matrixOpacity);
  }
  if (r.has(Field::MergeSpacing)) {
    const int count = static_cast<int>(r(Field::MergeMembers));
    input[53] = count;
    input[54] = r(Field::MergeSpacing);
    input[55] = r(Field::MergeKey);
    input[56] = r(Field::MergeBoundsX);
    input[57] = r(Field::MergeBoundsY);
    input[58] = r(Field::MergeBoundsW);
    input[59] = r(Field::MergeBoundsH);
    for (int i = 0; i < count; ++i) {
      const Member member{r.at(Field::MergeMembers) + 1 + i * kMemberWidth};
      double* slot = input + 60 + i * 7;
      slot[0] = member.x();
      slot[1] = member.y();
      slot[2] = member.width();
      slot[3] = member.height();
      slot[4] = member.radius();
      slot[5] = member.earlier() ? 1 : 0;
      slot[6] = member.role();
    }
    if (r.has(Field::FieldRadius)) {
      input[116] = r(Field::FieldRadius);
      input[117] = 1;
      input[118] = r(Field::FieldFrom);
      input[119] = r(Field::FieldTo);
      input[120] = r(Field::FieldProgress);
    }
  }
  out.sink().op(9, env.x, env.y, env.w, env.h);
  return kResolvedMaterial;
}

// fills an absent run with its defaults, else reads it
struct Rim {
  bool present;
  double ambient, key, kick, tail, lobe, endShare, endReach[2], topReach[4], lobeBody,
      baseSlope, baseChannels, chromaLift;
};
Rim rim(const Record& r, Field field) {
  const double* v = r.at(field);
  Rim out{};
  out.present = !std::isnan(v[0]);
  if (!out.present) {
    out.endShare = 0.85;
    out.endReach[0] = 7;
    out.endReach[1] = 17;
    out.topReach[0] = 3;
    out.topReach[1] = 7;
    out.topReach[2] = 11;
    out.topReach[3] = 21;
    return out;
  }
  out.ambient = v[0];
  out.key = v[1];
  out.kick = v[2];
  out.tail = orZero(v[3]);
  out.lobe = orZero(v[4]);
  out.endShare = orValue(v[5], 0.85);
  out.endReach[0] = std::isnan(v[6]) ? 7 : v[6];
  out.endReach[1] = std::isnan(v[6]) ? 17 : v[7];
  const bool top = !std::isnan(v[8]);
  const double topDefault[4] = {3, 7, 11, 21};
  for (int i = 0; i < 4; ++i) out.topReach[i] = top ? v[8 + i] : topDefault[i];
  out.lobeBody = flag(v[12]) ? 1 : 0;
  out.baseSlope = orZero(v[13]);
  out.baseChannels = flag(v[14]) ? 1 : 0;
  out.chromaLift = orZero(v[15]);
  return out;
}

int refraction(const Record& r, const Environment& env, Writer& out,
               const std::array<double, 4>& corners, double radius) {
  const double x = env.x, y = env.y, w = env.w, h = env.h;
  const bool dark = env.dark;
  const int type = r.code(Field::Type) == 0 ? 0 : 1;
  const bool merged = r.has(Field::MergeSpacing);
  const int members = merged ? static_cast<int>(r(Field::MergeMembers)) : 0;
  auto member = [&](int i) { return Member{r.at(Field::MergeMembers) + 1 + i * kMemberWidth}; };

  // the material's ambient shadow, drawn before the backdrop capture so glass
  // near its own edge refracts it the way iOS does; a container member's
  // shadow stays off the other members' surfaces, which may already be drawn
  if (merged) {
    out.command(6, x, y, w, h);
    for (int i = 0; i < members; ++i) {
      const Member m = member(i);
      const double memberRadius = min(min(m.radius(), m.width() / 2), m.height() / 2);
      out.command(8, x + m.x(), y + m.y(), m.width(), m.height(), {memberRadius});
    }
  }
  const Shadow shadow{r.at(Field::Shadow)};
  const double shadowOpacity = shadow.opacity(dark);
  if (shadow.present() && flag(shadowOpacity) && shadowOpacity > 0 &&
      !(shadow.afterCapture() && !merged))
    boxShadow(out, r, x, y, w, h, corners, shadow, shadowOpacity);
  // tall surfaces (62-108pt minor axis) add a wider shadow and narrow share
  const Shadow tall{r.at(Field::TallShadow)};
  if (tall.present()) {
    const double tallOpacity = tall.opacity(dark) * 1;
    if (tallOpacity > 0) boxShadow(out, r, x, y, w, h, corners, tall, tallOpacity, true);
  }
  if (merged) out.command(2, x, y, w, h);

  auto tintFor = [&](bool darkScheme) -> Rgba {
    if (darkScheme && r.has(Field::TintColorDark)) return r.rgba(Field::TintColorDark);
    if (r.has(Field::TintColor)) return r.rgba(Field::TintColor);
    return darkScheme ? kDarkTint[type] : kLightTint[type];
  };
  auto darkTintFor = [&](bool darkScheme) -> Rgba {
    if (r.has(Field::DarkTintColor)) return r.rgba(Field::DarkTintColor);
    return darkScheme ? kDarkDarkTint[type] : kLightDarkTint[type];
  };
  const Rgba tint = tintFor(dark);
  const Rgba darkTint = darkTintFor(dark);
  const bool adapts = r.code(Field::ColorScheme) == 0;
  const Rgba tintDark = adapts ? tintFor(true) : tint;
  const Rgba darkTintDark = adapts ? darkTintFor(true) : darkTint;
  // a `.tint(c)` on the glass itself. the alpha slot is a present flag, not the
  // requested colour's alpha: the oracle's tinted surfaces are fully opaque
  const bool glassTint = r.has(Field::GlassTint);
  const Rgba surfaceTint =
      glassTint && r(Field::GlassTint, 3) >= 1 ? r.rgba(Field::GlassTint) : Rgba{0, 0, 0, 0};
  const Rgba bodyTint = r.has(Field::GlassBodyTint) ? r.rgba(Field::GlassBodyTint)
                        : glassTint && r(Field::GlassTint, 3) < 1 && r(Field::GlassTint, 3) > 0
                            ? r.rgba(Field::GlassTint)
                            : Rgba{0, 0, 0, 0};
  const double adaptiveContrast = type == 0 ? 1 : 0;
  const double lightAppearance = dark ? 0 : 1;
  // settings > appearance > liquid glass tint amount moves only regular glass;
  // a two-layer fit of the clearness photo oracles puts the narrow share at
  // 0.65, 0.3 and 0 and the contrast about the body's pivot at 1.3, 1 and 0.59
  const double tintAmount = type == 0 ? env.tintAmount : 0.5;
  const double clearer = max(0, 0.5 - tintAmount) * 2;
  const double tinted = max(0, tintAmount - 0.5) * 2;
  const double tintBody[3] = {0.3 + 0.35 * clearer - 0.3 * tinted,
                              1 + 0.3 * clearer - 0.41 * tinted, 1 - 0.57 * tinted};
  const bool accessible = r.has(Field::AccessFlatLight);
  const bool reduceTransparency = env.reduceTransparency && accessible;
  const bool accessBody = accessible && (reduceTransparency || env.increaseContrast);
  const Field accessLight =
      reduceTransparency ? Field::AccessFlatLight : Field::AccessContrastLight;
  const Field accessDark = reduceTransparency ? Field::AccessFlatDark : Field::AccessContrastDark;
  // the settings scale an opaque tint's shade as one share, whatever the glass
  // type: 1.24 of its default shade at the clearest end, 0.64 at the least
  // clear and 0.03 under reduce transparency; increase contrast keeps 0.56 of
  // the light shade and drops the dark lift to the flat tint
  const double shadeAmount = env.tintAmount;
  const double shadeGain =
      1 + 0.48 * max(0, 0.5 - shadeAmount) - 0.72 * max(0, shadeAmount - 0.5);
  const double lightShadeGain =
      env.reduceTransparency ? 0.03 : env.increaseContrast ? 0.56 : shadeGain;
  const double darkShadeGain = env.reduceTransparency || env.increaseContrast ? 0.03 : shadeGain;
  const bool tintShade = r.has(Field::TintShadeLight);
  const double* ring = r.at(dark ? Field::RingDark : Field::RingLight);
  const bool hasRing = !std::isnan(ring[4]);
  const double ringSlope =
      hasRing && tint[3] == 1 && !dark && lightShadeGain != 1 ? ring[4] * lightShadeGain
                                                              : ring[4];
  // the opaque body keeps the rim but not the inner lobe: under reduce
  // transparency native regular reads 254 flat from the rim's tail inward
  Rim rimLight = rim(r, dark ? Field::RimDark : Field::RimLight);
  if (rimLight.present && reduceTransparency) rimLight.lobe = 0;
  const Field curveField =
      dark && r.has(Field::BodyCurveDark, 4) ? Field::BodyCurveDark : Field::BodyCurve;
  const double* curve = r.at(curveField);
  const bool hasCurve = !std::isnan(curve[4]);

  const double thickness = r.get(Field::Thickness, 0.5);
  const double bodyOpacity = r.get(Field::BodyOpacity, 1);
  const double lightAngle = (r.get(Field::LightAngle, 135) * kPi) / 180;
  const double lightDir[2] = {std::cos(lightAngle), -std::sin(lightAngle)};
  const double lightIntensity = r.get(Field::LightIntensity, dark ? 0.28 : 0.7);
  const double ambientStrength = r.get(Field::AmbientStrength, dark ? 0.18 : 0.5);
  const int variant = std::max(0, r.code(Field::RefractVariant));
  const double effect =
      variant == kEnds ? env.endsEffect : variant == kLens ? env.lensEffect : env.softEffect;
  const double vibrancy = dark && r.has(Field::VibrancyDark) ? r(Field::VibrancyDark)
                          : r.has(Field::Vibrancy)           ? r(Field::Vibrancy)
                          : variant == kLens                 ? 1.18
                                                             : 1.25;
  if (!effect) return kMissingEffects;
  const double interaction = r.get(Field::InteractionIntensity, r.truthy(Field::Interactive) ? 1 : 0.8);
  const double refractionInset =
      r.has(Field::RefractionInset) ? r(Field::RefractionInset)
      : bodyTint[3] > 0 && type == 1 ? min(32, min(w, h) * 0.6)
      : variant == kLens             ? max(w, h)
                                     : min(w, h) * 0.22;
  const double magnification = r.get(Field::Magnification, 1);
  const double* bodyLift = r.at(Field::BodyLift);
  const bool lifted = r.has(Field::BodyLift);
  const double* outside = r.at(Field::LiftOutsideRect);
  const bool hasOutside = r.has(Field::LiftOutside);
  const double* optics = r.at(Field::LensOptics);
  const bool hasOptics = r.has(Field::LensOptics);
  const double* anisotropy = r.at(Field::RefractionAnisotropy);
  const double* softFold = r.at(Field::SoftFold);
  const double* foldLimit = r.at(Field::FoldLimit);
  const double* rimFold = r.at(Field::RimFold);
  const double* sampleOffset = r.at(Field::RefractionSampleOffset);
  const auto contourValues = mergeContour(r, dark);

  std::array<double, 512> u;
  auto* end = u.data();
  auto push = [&](std::initializer_list<double> values) {
    end = std::copy(values.begin(), values.end(), end);
  };
  push({w, h, radius, corners[0], corners[1], corners[2], corners[3]});
  push({tint[0], tint[1], tint[2], tint[3], darkTint[0], darkTint[1], darkTint[2], darkTint[3]});
  push({bodyOpacity, thickness, lightDir[0], lightDir[1], lightIntensity, ambientStrength,
        interaction, r.get(Field::ChromaticAberration, 0.5), refractionInset,
        r.get(Field::LensStrength, 1), r.get(Field::RefractionExponent, 2.5), magnification});
  push({merged ? r(Field::MergeCentreX) : w / 2, merged ? r(Field::MergeCentreY) : h / 2});
  // the screen position within the cropped snapshot, its size, the local to
  // pixel axes, pixels per point, the visible bounds, vibrancy and padding
  push({0, 0, 1, 1, 1, 0, 0, 1, 1, 0, 0, w, h, vibrancy, 0});
  push({adaptiveContrast, lightAppearance, r.get(Field::MeasuredTransfer, 0),
        r.get(Field::EdgeAmbient, 0.1)});
  push({tintDark[0], tintDark[1], tintDark[2], tintDark[3], darkTintDark[0], darkTintDark[1],
        darkTintDark[2], darkTintDark[3]});
  push({surfaceTint[0], surfaceTint[1], surfaceTint[2], surfaceTint[3], bodyTint[0],
        bodyTint[1], bodyTint[2], bodyTint[3]});
  push({0, 1, 1, lifted ? bodyLift[0] : 0, lifted ? bodyLift[1] : 0,
        r.code(Field::VibrancyLuma) == 1 ? 1.0 : 0.0});
  push({rimLight.ambient, rimLight.key, rimLight.kick, rimLight.present ? 1.0 : 0.0,
        r.get(Field::RimWidth, 0), rimLight.tail, rimLight.lobe, rimLight.baseSlope,
        rimLight.baseChannels, rimLight.chromaLift, rimLight.lobeBody, rimLight.endShare,
        rimLight.endReach[0], rimLight.endReach[1], rimLight.topReach[0], rimLight.topReach[1],
        rimLight.topReach[2], rimLight.topReach[3]});
  push({r.truthy(Field::ContinuousCorners) ? 1.0 : 0.0});
  const double highlightSpread = orZero(ring[9]);
  const double highlightAngle = orZero(ring[8]);
  push({orZero(ring[0]), orZero(ring[1]), orZero(ring[2]), orZero(ring[3]),
        hasRing ? ringSlope : 0, orZero(ring[5]), orZero(ring[6]), orZero(ring[7]),
        std::cos((highlightSpread * kPi) / 180), orZero(ring[10]), orZero(ring[11]),
        std::sin((highlightAngle * kPi) / 180), std::cos((highlightAngle * kPi) / 180)});
  push({r.get(Field::RefractionSampleOffset, 0, 0), r.has(Field::RefractionSampleOffset) ? sampleOffset[1] : 0});
  push({hasOptics ? optics[0] : 1, hasOptics ? optics[1] : 1, hasOptics ? optics[2] : 0.68,
        hasOptics ? optics[3] : 0, hasOptics ? optics[4] : 0, hasOptics ? optics[5] : 1,
        hasOptics ? optics[6] : 1});
  push({r.get(Field::DarkContextLean, 0), r.get(Field::DetailLift, 0), tintBody[0], tintBody[1],
        tintBody[2]});
  for (Field field : {accessLight, accessDark})
    for (int i = 0; i < 3; ++i) *end++ = accessBody ? r(field, i) : 0;
  push({accessBody ? 1.0 : 0.0});
  const double* outsideLift = r.at(Field::LiftOutside);
  const double* outsideChroma = r.at(Field::LiftOutsideChroma);
  const bool chroma = hasOutside && !std::isnan(outsideChroma[0]);
  push({hasOutside ? outsideLift[0] : 0, hasOutside ? outsideLift[1] : 0,
        (hasOutside ? outside[0] : 0) + (hasOutside ? outside[2] : 0) / 2,
        (hasOutside ? outside[1] : 0) + (hasOutside ? outside[3] : 0) / 2,
        (hasOutside ? outside[2] : 0) / 2, (hasOutside ? outside[3] : 0) / 2,
        hasOutside ? outside[4] : 0, hasOutside ? outside[5] : 1, hasOutside ? outside[6] : 1});
  const bool folded = r.has(Field::RimFold);
  push({folded ? rimFold[0] : 0, folded ? rimFold[1] : 0, folded ? rimFold[2] : 0});
  push({chroma ? outsideChroma[0] : 0, chroma ? outsideChroma[1] : 0});
  // the body curve's level, chroma, rim, rim shape, ramp and wrap
  auto c = [&](int i, double fallback) { return hasCurve ? orValue(curve[i], fallback) : fallback; };
  push({c(0, 0), c(1, 0), c(2, 0), c(3, 0), c(4, 0), hasCurve ? 1.0 : 0.0});
  push({c(5, 0), c(6, 0), c(7, 0), c(8, 1)});
  const bool centre = hasCurve && !std::isnan(curve[11]);
  const bool tail = hasCurve && !std::isnan(curve[14]);
  push({hasCurve && flag(curve[9]) ? 1.0 : 0.0, c(10, 0), centre ? curve[11] : 0,
        centre ? curve[12] : 1});
  push({hasCurve && flag(curve[13]) ? 1.0 : 0.0, tail ? curve[14] : 0, tail ? curve[15] : 1,
        hasCurve && flag(curve[16]) ? 1.0 : 0.0});
  const bool wrap = hasCurve && !std::isnan(curve[17]);
  push({wrap ? curve[17] : 0, wrap ? curve[18] : 1, wrap ? curve[19] : 0,
        wrap ? curve[20] : 1});
  const bool anisotropic = r.has(Field::RefractionAnisotropy);
  push({anisotropic ? anisotropy[0] : 1.6, anisotropic ? anisotropy[1] : 0.8,
        r.get(Field::RefractionZone, 16), r.get(Field::RefractionSharpShare, 0.01)});
  const bool soft = r.has(Field::SoftFold);
  const bool limited = r.has(Field::FoldLimit);
  push({soft ? softFold[0] : 0.6, soft ? softFold[1] : 0, limited ? foldLimit[0] : 1e4,
        limited ? foldLimit[1] : 1e4});
  const double* shadeLight = r.at(Field::TintShadeLight);
  const double* shadeDark = r.at(Field::TintShadeDark);
  push({tintShade ? shadeLight[0] * lightShadeGain : 0, tintShade ? shadeLight[1] : 0,
        tintShade ? shadeDark[0] * darkShadeGain : 0, tintShade ? shadeDark[1] : 0});
  push({static_cast<double>(members), merged ? r(Field::MergeSpacing) : 0});
  for (int i = 0; i < kMergeMembers; ++i) {
    if (i >= members) {
      push({0, 0, 0, 0});
      continue;
    }
    const Member m = member(i);
    push({m.x() + m.width() / 2, m.y() + m.height() / 2, m.width() / 2, m.height() / 2});
  }
  for (int i = 0; i < kMergeMembers; ++i) {
    if (i >= members) {
      push({0, 0, 0, 0});
      continue;
    }
    const Member m = member(i);
    push({min(min(m.radius(), m.width() / 2), m.height() / 2), m.earlier() ? 1.0 : 0.0,
          m.folded() ? 1.0 : 0.0, 0});
  }
  // a member's contour is drawn by the shader off the union, so the ring
  // follows the bridge
  if (merged) end = std::copy(contourValues.begin(), contourValues.end(), end);
  else end = std::fill_n(end, kMergeContours * 4, 0.0);
  // the soft shader joins a popover's arrow to its outline, as the uikit
  // material does: base from the body centre, outward direction, depth, tip
  // and join radii, pinned corner
  if (variant == kSoft) {
    if (hasArrow(r)) {
      auto arrow = arrowValues(r);
      arrow[0] -= w / 2;
      arrow[1] -= h / 2;
      end = std::copy(arrow.begin(), arrow.end(), end);
    } else {
      end = std::fill_n(end, 8, 0.0);
    }
  }

  if (env.tenantImage) out.sink().tenant(env.surface, env.tenantImage, env.tenantScale);
  double* input = out.fresh();
  input[0] = effect;
  input[1] = r.get(Field::CapturePadding, kDefaultCapturePadding);
  input[2] = r.get(Field::BlurSigma, 20);
  input[3] = r.get(Field::TallNarrowSigma, 0.5);
  input[4] = r.get(Field::CornerRadius, 16);
  for (int i = 0; i < 4; ++i)
    input[5 + i] = r.has(Field::CornerRadii) ? r(Field::CornerRadii, i) : input[4];
  input[9] = r.has(Field::RefractionInset) ? 0
             : bodyTint[3] > 0 && type == 1 ? 1
             : variant == kLens             ? 2
                                            : 3;
  input[10] = hasRing ? 1 : 0;
  double mergeOutset = merged ? r(Field::MergeSpacing) / 4 : 0;
  for (int i = 0; merged && i < kMergeContours; ++i) {
    const double opacity = contourValues[i * 4], sigma = contourValues[i * 4 + 1];
    const double spreadX = contourValues[i * 4 + 2], spreadY = contourValues[i * 4 + 3];
    if (opacity > 0) mergeOutset = max(mergeOutset, max(spreadX, spreadY) + sigma * 3);
  }
  input[11] = mergeOutset;
  double foldedReach = 0;
  for (int i = 0; i < members; ++i) {
    const Member m = member(i);
    if (!m.folded()) continue;
    foldedReach = max(foldedReach, max(max(-m.x(), -m.y()),
                                       max(m.x() + m.width() - w, m.y() + m.height() - h)));
  }
  input[12] = foldedReach;
  input[13] = r.truthy(Field::StaticBackdrop) ? 1 : 0;
  input[14] = merged ? r(Field::MergeKey) : env.backdropKey;
  if (r.has(Field::ProbeKey)) {
    input[15] = r(Field::ProbeKey);
    const double* probe = r.at(Field::Probe);
    std::copy_n(probe, 4, input + 16);
    input[20] = flag(probe[4]) ? 1 : 0;
  }
  input[21] = env.tenantImage;
  input[22] = env.tenantImage ? env.tenantScale : 1;
  if (r.has(Field::AdaptiveForeground) && env.adaptiveEffect) {
    input[23] = env.adaptiveEffect;
    std::copy_n(r.at(Field::AdaptiveForeground), 6, input + 24);
  }
  input[30] = lightAppearance;
  input[31] = static_cast<double>(end - u.data());
  input[33] = env.layered ? 1 : 0;
  input[34] = merged ? 1 : 0;
  if (merged) {
    input[35] = r(Field::MergeBoundsX);
    input[36] = r(Field::MergeBoundsY);
    input[37] = r(Field::MergeBoundsW);
    input[38] = r(Field::MergeBoundsH);
  }
  input[39] = magnification;
  input[41] = env.backdropNumbered ? 1 : 0;
  input[42] = env.backdropKeyed || merged ? 1 : 0;
  input[50] = r.get(Field::WideBlurSigma, 0);
  std::copy(u.data(), end, input + 64);
  out.sink().op(4, x, y, w, h);
  if (!merged) contour(out, r, x, y, w, h, corners, dark);
  return kResolvedRefraction;
}

}  // namespace

int resolve(const double* values, const Environment& env, Sink& sink) {
  const Record r(values);
  Writer out(sink);
  // a cornerRadius at or past half the smaller side renders as a full circle
  // on iOS; the shader's radius takes the largest corner
  const double cornerRadius = r.get(Field::CornerRadius, 16);
  std::array<double, 4> corners{cornerRadius, cornerRadius, cornerRadius, cornerRadius};
  if (r.has(Field::CornerRadii)) std::copy_n(r.at(Field::CornerRadii), 4, corners.begin());
  const double radius = max(max(corners[0], corners[1]), max(corners[2], corners[3]));
  if (r.code(Field::Material) == kSidebar && (env.dark || !env.drawsMaterial))
    return kSidebarAppearance;
  if (env.drawsMaterial) return material(r, env, out, cornerRadius, radius);
  return refraction(r, env, out, corners, radius);
}

namespace {

struct Box {
  double left = INFINITY, top = INFINITY, right = -INFINITY, bottom = -INFINITY;
  void add(const double* rect) {
    left = min(left, rect[0]);
    top = min(top, rect[1]);
    right = max(right, rect[0] + rect[2]);
    bottom = max(bottom, rect[1] + rect[3]);
  }
};

double gapBetween(const double* a, const double* b) {
  return max(max(a[0] - (b[0] + b[2]), b[0] - (a[0] + a[2])),
             max(a[1] - (b[1] + b[3]), b[1] - (a[1] + a[3])));
}

void writeMember(double* out, int at, const double* rect, double dx, double dy,
                 bool earlier, double role) {
  double* member = out + 6 + at * 7;
  member[0] = rect[0] - dx;
  member[1] = rect[1] - dy;
  member[2] = rect[2];
  member[3] = rect[3];
  member[4] = rect[4];
  member[5] = earlier ? 1 : 0;
  // positive folds into the outline only, zero shares the tint, negative paints its own tint.
  member[6] = role;
}

}  // namespace

// the members close enough to bridge with one, in its own points and the
// container's order. a member further than the spacing from its rect cannot
// reach it, but one within twice the spacing still bends a bridge it shares
// with a member between them, so it joins while there is room, nearest first:
// both members of that bridge must fold the same surfaces to agree on it.
int memberMerge(const std::vector<Surface>& members, int index, double spacing, double* out) {
  const int count = members.size();
  if (index < 0 || index >= count || !(spacing >= 0)) return kNoMerge;
  const auto rect = [&](int i) { return members[i].rect.data(); };
  const auto self = rect(index);
  const auto same = [&](int i) { return members[i].material == members[index].material; };
  const auto gap = [&](int i) { return same(i) ? gapBetween(rect(i), self) : INFINITY; };
  std::vector<bool> folds(count, false);
  int inReach = 0;
  for (int i = 0; i < count; ++i) {
    if (i != index && gap(i) < spacing) {
      folds[i] = true;
      ++inReach;
    }
  }
  if (inReach == 0) return kNoMerge;
  if (inReach > kMergeMembers) {
    out[0] = inReach;
    return kMergeCrowded;
  }
  std::vector<int> near;
  for (int i = 0; i < count; ++i) {
    if (!folds[i] && i != index && gap(i) < 2 * spacing) near.push_back(i);
  }
  std::stable_sort(near.begin(), near.end(), [&](int a, int b) { return gap(a) < gap(b); });
  for (int i = 0; i < static_cast<int>(near.size()) && i < kMergeMembers - inReach; ++i)
    folds[near[i]] = true;
  Box bounds;
  for (int i = 0; i < count; ++i)
    if (same(i)) bounds.add(rect(i));
  const double outset = spacing / 4;
  // every member joined to this one through a chain of bridges
  std::vector<int> surface{index};
  std::vector<bool> joined(count, false);
  joined[index] = true;
  for (size_t i = 0; i < surface.size(); ++i) {
    for (int member = 0; member < count; ++member) {
      if (!joined[member] && same(member) && gapBetween(rect(member), rect(surface[i])) < spacing) {
        joined[member] = true;
        surface.push_back(member);
      }
    }
  }
  Box joint;
  for (int member : surface) joint.add(rect(member));
  const double left = bounds.left - outset, top = bounds.top - outset;
  const double right = bounds.right + outset, bottom = bounds.bottom + outset;
  out[0] = left - self[0];
  out[1] = top - self[1];
  out[2] = right - left;
  out[3] = bottom - top;
  const double jointWidth = joint.right - joint.left, jointHeight = joint.bottom - joint.top;
  out[4] = joint.left + jointWidth / 2 - self[0];
  out[5] = joint.top + jointHeight / 2 - self[1];
  int written = 0;
  for (int i = 0; i < count; ++i) {
    if (!folds[i]) continue;
    const double role = members[i].tint == members[index].tint ? 0 : -1;
    writeMember(out, written++, rect(i), self[0], self[1], i < index, role);
  }
  return written;
}

int foldedMerge(const double* rect, const double* folded, int count, double outset,
                double* out) {
  Box box;
  box.add(rect);
  for (int i = 0; i < count; ++i) box.add(folded + i * 5);
  const double left = box.left - outset, top = box.top - outset;
  const double right = box.right + outset, bottom = box.bottom + outset;
  out[0] = left - rect[0];
  out[1] = top - rect[1];
  out[2] = right - left;
  out[3] = bottom - top;
  out[4] = (left + right) / 2 - rect[0];
  out[5] = (top + bottom) / 2 - rect[1];
  for (int i = 0; i < count; ++i) writeMember(out, i, folded + i * 5, rect[0], rect[1], false, 1);
  return count;
}

}  // namespace peach_glass_resolve

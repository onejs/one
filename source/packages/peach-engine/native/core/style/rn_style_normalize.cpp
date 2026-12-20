#include "rn_style_normalize.h"
#include "../../paint/glass_resolve.h"

#include "backdrop_style.h"
#include "border_style.h"
#include "color_parse.h"
#include "color_style_keys.h"
#include "effect_style.h"
#include "gradient_style.h"
#include "layout_style.h"
#include "mutation_flags.h"
#include "shadow_style.h"
#include "style_entries.h"
#include "style_policy.h"
#include "style_store.h"
#include "text_style.h"
#include "transform_style.h"
#include "visual_style.h"
#include "../css/css_platform_colors.h"
#include "../utf.h"
#include "../value_codec.h"
#include "../../animation/spring_pose.h"
#include "../../paint/paint_facts.h"
#include "../paint_style_record.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>

void peach_attach_slot_style_leases(int slot, peach_paint::PaintStyleFacts& facts);
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

extern "C" int peach_scene_style_commit(int slot, int mode);
extern "C" int peach_text_style_commit(int slot, const peach_style_entry* entries, uint32_t bytes, int sample);

namespace peach_style_store {
namespace {

using peach_paint::PaintKey;
using peach_paint::PaintStyleFacts;
using peach_paint::PaintValue;
using peach_paint::paintField;
using peach_commit::CommitValue;

uint64_t g_styleFactsRevision = 1;

uint32_t internPaintName(std::string_view name) {
  auto& strings = peach_paint::paintStrings;
  auto& names = peach_paint::paintNames;
  if (strings.empty()) strings.emplace_back();
  const std::string key(name);
  const auto [it, inserted] = names.emplace(key, uint32_t(strings.size()));
  if (inserted) strings.push_back(key);
  return it->second;
}

std::string rgbaToCssString(const std::array<double, 4>& rgba) {
  const int r = int(std::lround(std::clamp(rgba[0], 0.0, 1.0) * 255.0));
  const int g = int(std::lround(std::clamp(rgba[1], 0.0, 1.0) * 255.0));
  const int b = int(std::lround(std::clamp(rgba[2], 0.0, 1.0) * 255.0));
  const double a = std::clamp(rgba[3], 0.0, 1.0);
  char buf[96];
  if (a >= 0.999) {
    std::snprintf(buf, sizeof(buf), "rgb(%d,%d,%d)", r, g, b);
  } else {
    std::snprintf(buf, sizeof(buf), "rgba(%d,%d,%d,%.6g)", r, g, b, a);
  }
  return buf;
}

bool isDecimalKey(std::u16string_view key, int64_t& outIndex) {
  if (key.empty()) return false;
  uint64_t value = 0;
  for (const char16_t ch : key) {
    if (ch < u'0' || ch > u'9') return false;
    value = value * 10 + uint64_t(ch - u'0');
    if (value > 0x7fffffffULL) return false;
  }
  outIndex = int64_t(value);
  return true;
}

using peach_style_policy::authoredColorKeyHash;

bool skipPixelNormalization(uint32_t h) {
  return h == paintField("textShadowOffset") ||
         h == paintField("shadowOffset") ||
         h == paintField("experimental_backgroundSize") ||
         h == paintField("experimental_backgroundPosition") ||
         h == paintField("experimental_backgroundRepeat");
}

struct FlatField {
  std::string name;
  uint32_t hash = 0;
  CommitValue value;
};

void setFlatField(std::vector<FlatField>& out, std::string name, uint32_t hash, CommitValue value) {
  for (auto& existing : out) {
    if (existing.hash == hash && existing.name == name) {
      existing.value = std::move(value);
      return;
    }
  }
  out.push_back({std::move(name), hash, std::move(value)});
}

void flattenStyleValue(const CommitValue& source, std::vector<FlatField>& out, unsigned depth = 0) {
  if (depth > 32 || !source.truthy()) return;
  if (source.isArray()) {
    for (const auto& item : source.elements) {
      flattenStyleValue(item, out, depth + 1);
    }
    return;
  }
  if (!source.isObject()) return;

  bool hasNestedNumeric = false;
  for (const auto& f : source.fields) {
    int64_t idx = -1;
    if (isDecimalKey(f.key, idx) && (f.value.isObject() || f.value.isArray())) {
      hasNestedNumeric = true;
      break;
    }
  }

  if (!hasNestedNumeric) {
    for (const auto& f : source.fields) {
      const std::string name = peach::utf8(f.key);
      if (name == "__proto__") continue;
      setFlatField(out, name, f.fieldHash ? f.fieldHash : paintField(name.c_str()), f.value);
    }
    return;
  }

  // Non-numeric keys first, then numeric keys sorted ascending (matches normalize-style.ts / flatten)
  std::vector<std::pair<int64_t, const CommitValue*>> numericEntries;
  for (const auto& f : source.fields) {
    int64_t idx = -1;
    if (isDecimalKey(f.key, idx)) {
      numericEntries.emplace_back(idx, &f.value);
    } else {
      const std::string name = peach::utf8(f.key);
      if (name == "__proto__") continue;
      setFlatField(out, name, f.fieldHash ? f.fieldHash : paintField(name.c_str()), f.value);
    }
  }
  std::stable_sort(numericEntries.begin(), numericEntries.end(),
                   [](const auto& a, const auto& b) { return a.first < b.first; });
  for (const auto& [idx, val] : numericEntries) {
    flattenStyleValue(*val, out, depth + 1);
  }
}

CommitValue policyToCommitValue(const peach_style_policy::Value& v, unsigned depth = 0) {
  if (depth > 16) return {};
  switch (v.kind) {
    case PEACH_SERVICE_NULL: return CommitValue::makeNull();
    case PEACH_SERVICE_BOOLEAN: return CommitValue::makeBool(v.number != 0);
    case PEACH_SERVICE_NUMBER: return CommitValue::makeNumber(v.number);
    case PEACH_SERVICE_TEXT: return CommitValue::makeStringUtf8(v.text);
    case PEACH_SERVICE_ARRAY: {
      auto out = CommitValue::makeArray();
      out.elements.reserve(v.items.size());
      for (const auto& item : v.items) out.elements.push_back(policyToCommitValue(item, depth + 1));
      return out;
    }
    case PEACH_SERVICE_OBJECT: {
      auto out = CommitValue::makeObject();
      const size_t n = std::min(v.keys.size(), v.items.size());
      for (size_t i = 0; i < n; ++i) out.setField(v.keys[i], policyToCommitValue(v.items[i], depth + 1));
      return out;
    }
    default: return {};
  }
}

PaintValue policyToPaintValue(const peach_style_policy::Value& v, int slot, unsigned depth = 0) {
  using namespace peach_paint;
  PaintValue out;
  out.slot = slot;
  if (depth > 16) return out;
  switch (v.kind) {
    case PEACH_SERVICE_UNDEFINED: return out;
    case PEACH_SERVICE_NULL: out.kind = peach_paint::kNull; return out;
    case PEACH_SERVICE_BOOLEAN: out.kind = kBoolean; out.number = v.number ? 1.0 : 0.0; return out;
    case PEACH_SERVICE_NUMBER: out.kind = kNumber; out.number = v.number; return out;
    case PEACH_SERVICE_TEXT: out.kind = kString; out.text = v.text; return out;
    case PEACH_SERVICE_ARRAY: {
      out.kind = kArray;
      out.elements.reserve(v.items.size());
      for (const auto& item : v.items) out.elements.push_back(policyToPaintValue(item, slot, depth + 1));
      return out;
    }
    case PEACH_SERVICE_OBJECT: {
      out.kind = kObject;
      const size_t n = std::min(v.keys.size(), v.items.size());
      out.elements.reserve(n);
      for (size_t i = 0; i < n; ++i) {
        PaintValue keyName;
        keyName.kind = kString;
        keyName.text = v.keys[i];
        out.elements.push_back(std::move(keyName));
        out.members.emplace(paintField(v.keys[i].c_str()), policyToPaintValue(v.items[i], slot, depth + 1));
      }
      return out;
    }
    default: return out;
  }
}

PaintValue makeStringPaint(std::string text, int slot) {
  PaintValue v;
  v.kind = peach_paint::kString;
  v.slot = slot;
  v.text = std::move(text);
  return v;
}

PaintValue makeDynamicColorPaint(
    PaintValue light, PaintValue dark,
    PaintValue hcLight, PaintValue hcDark, int slot) {
  auto put = [](PaintValue& obj, const char* key, PaintValue val) {
    PaintValue name;
    name.kind = peach_paint::kString;
    name.text = key;
    obj.elements.push_back(std::move(name));
    obj.set(key, std::move(val));
  };
  PaintValue variants;
  variants.kind = peach_paint::kObject;
  variants.slot = slot;
  if (light.defined()) put(variants, "light", std::move(light));
  if (dark.defined()) put(variants, "dark", std::move(dark));
  if (hcLight.defined()) put(variants, "highContrastLight", std::move(hcLight));
  if (hcDark.defined()) put(variants, "highContrastDark", std::move(hcDark));

  PaintValue wrapper;
  wrapper.kind = peach_paint::kObject;
  wrapper.slot = slot;
  put(wrapper, "dynamic", std::move(variants));
  return wrapper;
}

bool isValidReactColorString(std::string_view token) {
  float rgba[4];
  return parseStyleColor(token, rgba) || parseCssColor(token, rgba);
}

PaintValue normalizeColorString(std::string_view raw, int slot) {
  const std::string trimmed = peach_style_policy::trim(std::string(raw));
  if (trimmed.empty()) return makeStringPaint(std::string(raw), slot);
  // Check iOS semantic color name directly if passed as string
  if (const auto light = peach::css::platform::resolveIOSSemanticColor(trimmed, false, false)) {
    const auto dark = peach::css::platform::resolveIOSSemanticColor(trimmed, true, false).value_or(*light);
    const auto hcLight = peach::css::platform::resolveIOSSemanticColor(trimmed, false, true).value_or(*light);
    const auto hcDark = peach::css::platform::resolveIOSSemanticColor(trimmed, true, true).value_or(dark);
    return makeDynamicColorPaint(
        makeStringPaint(rgbaToCssString(*light), slot),
        makeStringPaint(rgbaToCssString(dark), slot),
        makeStringPaint(rgbaToCssString(hcLight), slot),
        makeStringPaint(rgbaToCssString(hcDark), slot),
        slot);
  }
  return makeStringPaint(std::string(raw), slot);
}

PaintValue resolveScalarOrNested(
    const CommitValue& value,
    std::string_view keyName,
    uint32_t fieldHash,
    bool isColor,
    int slot,
    bool& outIsDynamicColor,
    bool& outIsAnimated,
    std::vector<uint32_t>& animatedHandles,
    std::vector<uint32_t>& animatedFields,
    unsigned depth = 0) {
  using namespace peach_paint;
  if (depth > 16) return {};

  if (value.isAnimated()) {
    outIsAnimated = true;
    if (value.id) animatedHandles.push_back(value.id);
    for (uint32_t dep : value.depIds) {
      if (dep) animatedHandles.push_back(dep);
    }
    animatedFields.push_back(fieldHash);
    PaintValue pv;
    pv.kind = kBoundScalar;
    pv.slot = slot;
    pv.index = int(value.id);
    const bool layout = peach_style_mutation::flags(fieldHash) & peach_style_mutation::kLayoutProp;
    pv.number = peach::shell::engineScalarStyleValue(value.id, layout).value_or(value.number);
    pv.projected = true;
    return pv;
  }

  if (value.nullish()) {
    PaintValue pv;
    pv.slot = slot;
    pv.kind = value.isNull() ? peach_paint::kNull : peach_paint::kUndefined;
    return pv;
  }

  if (fieldHash == paintField("aspectRatio")) {
    if (value.isNumber()) return PaintValue::numeric(value.number);
    if (value.isString()) {
      const auto parsed = peach_style_policy::aspectRatio(
          peach_style_policy::Value(value.utf8()), false);
      return policyToPaintValue(parsed, slot);
    }
    return {};
  }

  if (isColor) {
    PaintValue resolved = resolveRnColor(value, keyName, slot);
    if (resolved.kind == kObject && resolved.get("dynamic").kind == kObject) {
      outIsDynamicColor = true;
    }
    return resolved;
  }

  if (value.isBool()) return PaintValue::boolean(value.isTrue());
  if (value.isNumber()) return PaintValue::numeric(value.number);

  if (value.isString()) {
    const std::string s = value.utf8();
    if (!skipPixelNormalization(fieldHash) && s.size() >= 2 &&
        s[s.size() - 2] == 'p' && s[s.size() - 1] == 'x') {
      const auto parsed = peach_style_policy::normalizePixelText(s);
      if (parsed.kind == PEACH_SERVICE_NUMBER && !keyName.empty()) {
        return PaintValue::numeric(parsed.number);
      }
    }
    return makeStringPaint(s, slot);
  }

  if (value.isArray()) {
    PaintValue arr;
    arr.kind = kArray;
    arr.slot = slot;
    arr.elements.reserve(value.elements.size());
    const bool isTransform = (fieldHash == paintField("transform"));
    for (const auto& el : value.elements) {
      if (isTransform && el.isObject()) {
        PaintValue opObj;
        opObj.kind = kObject;
        opObj.slot = slot;
        for (const auto& f : el.fields) {
          const std::string innerName = peach::utf8(f.key);
          const uint32_t innerHash = f.fieldHash ? f.fieldHash : paintField(innerName.c_str());
          bool innerDyn = false;
          PaintValue innerVal = resolveScalarOrNested(
              f.value, innerName, innerHash, false, slot, innerDyn, outIsAnimated,
              animatedHandles, animatedFields, depth + 1);
          PaintValue keyStr;
          keyStr.kind = kString;
          keyStr.text = innerName;
          opObj.elements.push_back(std::move(keyStr));
          opObj.members.emplace(innerHash, std::move(innerVal));
        }
        arr.elements.push_back(std::move(opObj));
      } else {
        bool elDyn = false;
        arr.elements.push_back(resolveScalarOrNested(
            el, keyName, fieldHash, false, slot, elDyn, outIsAnimated,
            animatedHandles, animatedFields, depth + 1));
      }
    }
    return arr;
  }

  if (value.isObject()) {
    // Unwrap Tamagui / style-token objects ({val}, {variable})
    if (const auto* val = value.find(paintField("val")); val && !val->nullish()) {
      return resolveScalarOrNested(*val, keyName, fieldHash, isColor, slot,
                                   outIsDynamicColor, outIsAnimated,
                                   animatedHandles, animatedFields, depth + 1);
    }
    if (const auto* var = value.find(paintField("variable")); var && var->isString()) {
      const auto* val = value.find(paintField("val"));
      if (val && val->defined()) {
        return resolveScalarOrNested(*val, keyName, fieldHash, isColor, slot,
                                     outIsDynamicColor, outIsAnimated,
                                     animatedHandles, animatedFields, depth + 1);
      }
      return makeStringPaint(var->utf8(), slot);
    }
    if (fieldHash == paintField("boxShadow")) {
      PaintValue shadowObj;
      shadowObj.kind = kObject;
      shadowObj.slot = slot;
      for (const auto& f : value.fields) {
        const std::string innerName = peach::utf8(f.key);
        const uint32_t innerHash = f.fieldHash ? f.fieldHash : paintField(innerName.c_str());
        bool innerDyn = false;
        PaintValue innerVal = resolveScalarOrNested(
            f.value, innerName, innerHash, innerHash == paintField("color"), slot, innerDyn,
            outIsAnimated, animatedHandles, animatedFields, depth + 1);
        PaintValue keyStr;
        keyStr.kind = kString;
        keyStr.text = innerName;
        shadowObj.elements.push_back(std::move(keyStr));
        shadowObj.members.emplace(innerHash, std::move(innerVal));
      }
      return shadowObj;
    }
    return value.toPaintValue(slot, depth + 1);
  }

  return value.toPaintValue(slot, depth + 1);
}

bool computeTransformActive(const PaintValue& transform) {
  if (transform.kind == peach_paint::kString) {
    return transformTextActive(transform.text);
  }
  if (transform.kind != peach_paint::kArray) return false;
  for (const auto& op : transform.elements) {
    if (op.kind != peach_paint::kObject) continue;
    const auto& tr = op.get("translate");
    if (tr.defined() && (tr.kind != peach_paint::kArray || tr.elements.size() != 2)) {
      return false;
    }
  }
  return !transform.elements.empty();
}

bool paintValueVisibleColor(const PaintValue& v) {
  if (!v.defined() || v.isNull()) return false;
  if (v.kind == peach_paint::kObject || v.kind == peach_paint::kArray || v.kind == peach_paint::kBoundScalar)
    return true;
  if (v.kind == peach_paint::kNumber)
    return peach_style_policy::visibleColor(peach_style_policy::Value(v.number));
  if (v.kind == peach_paint::kString)
    return peach_style_policy::visibleColor(peach_style_policy::Value(v.text));
  return true;
}

bool computeLayoutOnly(const PaintStyleFacts& facts) {
  const auto getKey = [&](uint32_t h) -> const PaintValue* {
    const auto* k = facts.key(h);
    return k ? &k->value : nullptr;
  };
  const auto hasTruthy = [&](uint32_t h) -> bool {
    const auto* v = getKey(h);
    return v && v->truthy();
  };

  if (const auto* repaint = getKey(paintField("_repaintBoundary"));
      repaint && repaint->kind == peach_paint::kBoolean && repaint->number == 1.0) {
    return false;
  }

  // Layout clips or blends
  if (const auto* opacity = getKey(paintField("opacity"))) {
    if (opacity->defined() && !(opacity->kind == peach_paint::kNumber && opacity->number == 1.0)) {
      return false;
    }
  }
  if (const auto* overflow = getKey(paintField("overflow"))) {
    if (overflow->kind == peach_paint::kString &&
        (overflow->text == "hidden" || overflow->text == "scroll")) {
      return false;
    }
  }
  if (const auto* display = getKey(paintField("display"))) {
    if (display->kind == peach_paint::kString && display->text == "none") {
      return false;
    }
  }

  // Own ink checks
  if (const auto* bg = getKey(paintField("backgroundColor")); bg && paintValueVisibleColor(*bg)) {
    return false;
  }

  static constexpr uint32_t kInkKeys[] = {
      paintField("_gradient"),
      paintField("experimental_backgroundImage"),
      paintField("backgroundImage"),
      paintField("_gradientColors"),
      paintField("_liquidGlass"),
      paintField("_liquidGlassEdge"),
      paintField("_liquidGlassMaterialTint"),
      paintField("_androidRipple"),
      paintField("_androidSwitch"),
      paintField("_filter"),
      paintField("_squircle"),
      paintField("backdropFilter"),
      paintField("_tenantBlur"),
      paintField("_backdropGroupCapture"),
      paintField("_plusVibrancy"),
      paintField("_backdropColorMatrix"),
      paintField("_legacyVibrancy"),
      paintField("_coreAnimationWarp"),
  };
  for (const uint32_t k : kInkKeys) {
    if (hasTruthy(k)) return false;
  }

  // Shadows
  if (hasTruthy(paintField("boxShadow")) || hasTruthy(paintField("_boxShadow"))) return false;
  if (const auto* elev = getKey(paintField("elevation"));
      elev && ((elev->kind == peach_paint::kNumber && elev->number > 0) ||
               elev->kind == peach_paint::kBoundScalar)) {
    return false;
  }
  if (const auto* shOp = getKey(paintField("shadowOpacity"));
      shOp && ((shOp->kind == peach_paint::kNumber && shOp->number > 0) ||
               shOp->kind == peach_paint::kBoundScalar)) {
    return false;
  }

  // Borders
  static constexpr uint32_t kBorderWidthKeys[] = {
      paintField("borderWidth"),
      paintField("borderTopWidth"),
      paintField("borderRightWidth"),
      paintField("borderBottomWidth"),
      paintField("borderLeftWidth"),
      paintField("borderStartWidth"),
      paintField("borderEndWidth"),
  };
  for (const uint32_t bwKey : kBorderWidthKeys) {
    if (const auto* bw = getKey(bwKey)) {
      if (bw->kind == peach_paint::kBoundScalar || bw->kind == peach_paint::kObject) return false;
      if (bw->kind == peach_paint::kNumber && bw->number > 0) return false;
      if (bw->kind == peach_paint::kString) {
        const double v = peach_style_policy::scalar(peach_style_policy::Value(bw->text), 1);
        if (std::isfinite(v) && v > 0) return false;
      }
    }
  }

  // Outline / blend / isolation / transform
  if (const auto* ow = getKey(paintField("outlineWidth"))) {
    if (ow->kind == peach_paint::kBoundScalar || ow->kind == peach_paint::kObject) return false;
    if (ow->kind == peach_paint::kNumber && ow->number > 0) return false;
    if (ow->kind == peach_paint::kString &&
        peach_style_policy::scalar(peach_style_policy::Value(ow->text), 1) > 0) {
      return false;
    }
  }
  if (const auto* blend = getKey(paintField("mixBlendMode"))) {
    if (blend->kind == peach_paint::kObject || blend->kind == peach_paint::kBoundScalar) return false;
    if (blend->kind == peach_paint::kString &&
        visualStyleOrdinal(paintField("mixBlendMode"), blend->text) >= 0) {
      return false;
    }
  }
  if (const auto* iso = getKey(paintField("isolation"))) {
    if (iso->kind == peach_paint::kObject || iso->kind == peach_paint::kBoundScalar ||
        (iso->kind == peach_paint::kString && iso->text == "isolate")) {
      return false;
    }
  }
  if (const auto* tr = getKey(paintField("transform")); tr && computeTransformActive(*tr)) {
    return false;
  }

  return true;
}

}  // namespace

bool isRnColorProp(uint32_t fieldHash) {
  return authoredColorKeyHash(fieldHash);
}

static void processFabricColor(peach::services::Value& value) {
  using peach::services::Value;
  if (value.kind == PEACH_SERVICE_OBJECT && value.get("dynamic").kind == PEACH_SERVICE_OBJECT) {
    for (auto& variant : value.field("dynamic").items) processFabricColor(variant);
    return;
  }
  if (value.kind != PEACH_SERVICE_NUMBER && value.kind != PEACH_SERVICE_TEXT) return;
  const auto normalized = value.kind == PEACH_SERVICE_TEXT ? normalizeReactColor(value.text) : normalizeReactColor(value.number);
  if (!std::isfinite(normalized)) { value = Value::null(); return; }
  const auto rgba = static_cast<uint32_t>(normalized);
  value = Value((rgba << 24) | (rgba >> 8));
}

void appendFabricStyleProps(peach::services::Value& props, const CommitValue& style) {
  std::vector<FlatField> fields;
  flattenStyleValue(style, fields);
  for (auto& field : fields) {
    auto value = field.value.serviceValue();
    if (authoredColorKeyHash(field.hash)) processFabricColor(value);
    else if (field.hash == paintField("boxShadow") && value.kind == PEACH_SERVICE_ARRAY)
      for (auto& shadow : value.items)
        if (shadow.has("color")) processFabricColor(shadow.field("color"));
    props.set(std::move(field.name), std::move(value));
  }
}

std::string formatProcessedColorCss(double packedArgb) {
  const uint32_t value = peach_style_policy::unsignedColor(packedArgb);
  const int r = int((value >> 16) & 255);
  const int g = int((value >> 8) & 255);
  const int b = int(value & 255);
  const double a = double(value >> 24) / 255.0;
  char buf[96];
  if (a >= 0.999) {
    std::snprintf(buf, sizeof(buf), "rgb(%d,%d,%d)", r, g, b);
  } else {
    std::snprintf(buf, sizeof(buf), "rgba(%d,%d,%d,%.6g)", r, g, b, a);
  }
  return buf;
}

std::optional<std::array<double, 4>> resolveAndroidPlatformColor(std::string_view raw) {
  std::string_view name = raw;
  if (name.starts_with("@android:color/")) name.remove_prefix(15);
  else if (name.starts_with("?android:attr/")) name.remove_prefix(14);
  else if (name.starts_with("?attr/")) name.remove_prefix(6);

  struct Entry {
    std::string_view name;
    uint32_t argb;
  };
  static constexpr Entry kAndroidColors[] = {
      {"transparent", 0x00000000u},
      {"white", 0xffffffffu},
      {"black", 0xff000000u},
      {"darker_gray", 0xffaaaaaau},
      {"holo_blue_light", 0xff33b5e5u},
      {"holo_blue_dark", 0xff0099ccu},
      {"holo_blue_bright", 0xff00ddffu},
      {"holo_green_light", 0xff99cc00u},
      {"holo_green_dark", 0xff669900u},
      {"holo_orange_light", 0xffffbb33u},
      {"holo_orange_dark", 0xffff8800u},
      {"holo_purple", 0xffaa66ccu},
      {"holo_red_light", 0xffff4444u},
      {"holo_red_dark", 0xffcc0000u},
      {"system_accent1_500", 0xff1a73e8u},
      {"system_neutral1_0", 0xffffffffu},
      {"system_neutral1_900", 0xff1f1f1fu},
      {"colorPrimary", 0xff6750a4u},
      {"colorBackground", 0xffffffffu},
      {"textColorPrimary", 0xff1c1b1fu},
      {"textColorSecondary", 0xff49454fu},
  };
  for (const auto& entry : kAndroidColors) {
    if (entry.name == name) {
      return std::array<double, 4>{
          double((entry.argb >> 16) & 255) / 255.0,
          double((entry.argb >> 8) & 255) / 255.0,
          double(entry.argb & 255) / 255.0,
          double((entry.argb >> 24) & 255) / 255.0,
      };
    }
  }
  return std::nullopt;
}

PaintValue resolveRnColor(const CommitValue& value, std::string_view propName, int slot) {
  (void)propName;
  using namespace peach_paint;
  if (value.nullish()) {
    PaintValue pv;
    pv.slot = slot;
    pv.kind = value.isNull() ? peach_paint::kNull : peach_paint::kUndefined;
    return pv;
  }
  if (value.isNumber()) {
    return makeStringPaint(formatProcessedColorCss(value.number), slot);
  }
  if (value.isString()) {
    return normalizeColorString(value.utf8(), slot);
  }
  if (value.tag == peach_commit::kValSrgbColor) {
    return makeStringPaint(
        rgbaToCssString({value.srgb[0], value.srgb[1], value.srgb[2], value.srgb[3]}), slot);
  }
  if (value.tag == peach_commit::kValPlatformColor) {
    const bool android = value.id == 1;
    for (const auto& candidate : value.elements) {
      const std::string name = candidate.utf8();
      if (!android) {
        if (const auto light = peach::css::platform::resolveIOSSemanticColor(name, false, false)) {
          const auto dark = peach::css::platform::resolveIOSSemanticColor(name, true, false).value_or(*light);
          const auto hcLight = peach::css::platform::resolveIOSSemanticColor(name, false, true).value_or(*light);
          const auto hcDark = peach::css::platform::resolveIOSSemanticColor(name, true, true).value_or(dark);
          return makeDynamicColorPaint(
              makeStringPaint(rgbaToCssString(*light), slot),
              makeStringPaint(rgbaToCssString(dark), slot),
              makeStringPaint(rgbaToCssString(hcLight), slot),
              makeStringPaint(rgbaToCssString(hcDark), slot),
              slot);
        }
      } else {
        if (const auto rgba = resolveAndroidPlatformColor(name)) {
          return makeStringPaint(rgbaToCssString(*rgba), slot);
        }
      }
    }
    return {};
  }
  if (value.tag == peach_commit::kValDynamicColor && value.elements.size() >= 2) {
    PaintValue light = resolveRnColor(value.elements[0], propName, slot);
    PaintValue dark = resolveRnColor(value.elements[1], propName, slot);
    PaintValue hcLight = value.elements.size() > 2 ? resolveRnColor(value.elements[2], propName, slot) : PaintValue{};
    PaintValue hcDark = value.elements.size() > 3 ? resolveRnColor(value.elements[3], propName, slot) : PaintValue{};
    return makeDynamicColorPaint(std::move(light), std::move(dark), std::move(hcLight), std::move(hcDark), slot);
  }
  if (value.isObject()) {
    // { space: 'srgb', r, g, b, a }
    if (const auto* space = value.find(paintField("space")); space && space->isString() && space->utf8() == "srgb") {
      const auto channel = [&](const char* k, double fallback) {
        const auto* c = value.find(paintField(k));
        return c ? c->numericValue() : fallback;
      };
      return makeStringPaint(
          rgbaToCssString({channel("r", 0), channel("g", 0), channel("b", 0), channel("a", 1)}), slot);
    }
    // iOS PlatformColor: { semantic: string[] }
    if (const auto* semantic = value.find(paintField("semantic")); semantic && semantic->isArray()) {
      CommitValue pc;
      pc.tag = peach_commit::kValPlatformColor;
      pc.id = 0;
      pc.elements = semantic->elements;
      return resolveRnColor(pc, propName, slot);
    }
    // Android PlatformColor: { resource_paths: string[] }
    if (const auto* res = value.find(paintField("resource_paths")); res && res->isArray()) {
      CommitValue pc;
      pc.tag = peach_commit::kValPlatformColor;
      pc.id = 1;
      pc.elements = res->elements;
      return resolveRnColor(pc, propName, slot);
    }
    // DynamicColorIOS: { dynamic: { light, dark, highContrastLight?, highContrastDark? } }
    if (const auto* dyn = value.find(paintField("dynamic")); dyn && dyn->isObject()) {
      const auto sub = [&](const char* k) -> PaintValue {
        const auto* entry = dyn->find(paintField(k));
        return entry ? resolveRnColor(*entry, propName, slot) : PaintValue{};
      };
      return makeDynamicColorPaint(sub("light"), sub("dark"), sub("highContrastLight"), sub("highContrastDark"), slot);
    }
    // Token wrapper { val } / { variable }
    if (const auto* val = value.find(paintField("val")); val && !val->nullish()) {
      return resolveRnColor(*val, propName, slot);
    }
  }
  return value.toPaintValue(slot);
}

AuthoredRnStyle normalizeRnStyle(
    std::span<const peach_node_wire::StyleField> fields,
    const peach_node_wire::NodeInputRecords* records,
    int slot) {
  CommitValue obj = CommitValue::makeObject();
  if (records) {
    for (const auto& f : fields) {
      const auto* keyRec = records->get(f.key);
      if (!keyRec) continue;
      CommitValue val = peach_commit::valueFromWireRecord(*records, f.value);
      const uint32_t hash = peach_commit::fieldHashOf(keyRec->text);
      obj.setField(keyRec->text, hash, 0, std::move(val));
    }
  }
  return normalizeRnStyle(obj, slot);
}

AuthoredRnStyle normalizeRnStyle(const CommitValue& rawStyle, int slot,
                                 const CommitValue* overlay) {
  using namespace peach_paint;
  AuthoredRnStyle out;
  std::vector<FlatField> flat;
  flattenStyleValue(rawStyle, flat);
  if (overlay && !overlay->nullish()) flattenStyleValue(*overlay, flat);

  bool hasFilterInput = false;
  const CommitValue* rawFilter = nullptr;
  const CommitValue* rawCaFilter = nullptr;

  out.facts.keys.reserve(flat.size() + 2);
  out.keyNameIds.reserve(flat.size() + 2);

  for (const auto& item : flat) {
    const uint32_t h = item.hash;
    const auto& val = item.value;

    // Animated dependency metadata emitted by useAnimatedStyle / Animated.Style
    if (h == paintField("__animatedDeps")) {
      if (val.isArray()) {
        for (const auto& dep : val.elements) {
          if (dep.isAnimated()) {
            out.hasAnimatedValue = true;
            if (dep.id) out.animatedHandles.push_back(dep.id);
            for (uint32_t d : dep.depIds) if (d) out.animatedHandles.push_back(d);
          } else if (dep.isNumber() && std::isfinite(dep.number) && dep.number > 0) {
            out.hasAnimatedValue = true;
            out.animatedHandles.push_back(uint32_t(dep.number));
          }
        }
      }
      continue;
    }
    if (h == paintField("__animated")) {
      if (val.truthy()) out.hasAnimatedValue = true;
    }

    // Opacity: drop non-number/non-live opacity (mirrors normalize-style.ts:360-367)
    if (h == paintField("opacity")) {
      if (!val.isNumber() && !val.isAnimated()) continue;
      if (val.isNumber()) out.opacity = val.number;
      else out.opacity = val.number;
    }

    if (h == paintField("filter")) {
      hasFilterInput = true;
      rawFilter = &val;
    } else if (h == paintField("_coreAnimationFilters")) {
      hasFilterInput = true;
      rawCaFilter = &val;
    } else if (h == paintField("_boxShadow")) {
      // Dropped on fresh flat normalization (mirrors normalize-style.ts:478)
      continue;
    }

    const bool isColor = authoredColorKeyHash(h);
    bool isDynamicColor = false;
    bool isAnimated = false;
    PaintValue resolved = resolveScalarOrNested(
        val, item.name, h, isColor, slot, isDynamicColor, isAnimated,
        out.animatedHandles, out.animatedFields);

    if (h == paintField("zIndex")) {
      if (resolved.kind == kNumber && std::isfinite(resolved.number)) out.zIndex = resolved.number;
      else if (resolved.kind == kString) {
        const double z = peach_style_policy::decimal(peach_style_policy::trim(resolved.text));
        if (std::isfinite(z)) out.zIndex = z;
      }
    } else if (h == paintField("_boxShadowOpacity")) {
      if (resolved.kind == kNumber && std::isfinite(resolved.number)) out.boxShadowOpacity = resolved.number;
    } else if (h == paintField("display") && resolved.kind == kString && resolved.text == "none") {
      out.displayNone = true;
    } else if (h == paintField("transform") && computeTransformActive(resolved)) {
      out.hasTransform = true;
    }

    uint32_t keyFlags = kKeyPresent | kKeySnapshot | kKeyEnumerable | boundaryStyleFlags(h);
    if (resolved.kind == kUndefined || resolved.kind == peach_paint::kNull) keyFlags |= kKeyNullish;
    if (resolved.truthy()) keyFlags |= kKeyTruthy;
    if (resolved.kind == kNumber) keyFlags |= kKeyPlainNumber;
    if (resolved.kind == kObject || resolved.kind == kArray) keyFlags |= kKeyObject;
    if (isColor && (resolved.kind == kString || resolved.kind == kNumber || isDynamicColor)) {
      keyFlags |= kKeyPlainColor;
    }
    if (isAnimated) {
      out.hasAnimatedValue = true;
      keyFlags |= kKeyLive | kKeyDriven | kKeyAnimatedChannel;
      out.facts.flags |= kLiveStyle | kAnimatedStyle;
      if (h == paintField("transform") || h == paintField("transformOrigin")) {
        out.facts.flags |= kLiveGeometry;
      }
    }

    PaintKey pk;
    pk.field = h;
    pk.flags = keyFlags;
    pk.value = std::move(resolved);
    out.facts.keys.push_back(std::move(pk));
    out.keyNameIds.push_back(internPaintName(item.name));
  }

  // Derive _filter from filter + _coreAnimationFilters (mirrors normalize-style.ts:449-472)
  if (hasFilterInput) {
    PaintValue combined;
    combined.kind = kArray;
    combined.slot = slot;
    const auto unwrapAuthoredColor = [](const peach_style_policy::Value& v) -> peach_style_policy::Value {
      if (v.kind == PEACH_SERVICE_OBJECT) {
        const auto& dyn = v.get("dynamic");
        if (dyn.kind == PEACH_SERVICE_OBJECT) return dyn;
      }
      return v;
    };
    const auto decodeBase64AsCodepoints = [](const std::string& b64) -> std::string {
      auto val = [](unsigned char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
      };
      std::string out;
      out.reserve(b64.size());
      auto pushByte = [&](unsigned char b) {
        if (b < 0x80) out.push_back(static_cast<char>(b));
        else {
          out.push_back(static_cast<char>(0xC0 | (b >> 6)));
          out.push_back(static_cast<char>(0x80 | (b & 0x3F)));
        }
      };
      int buf = 0, bits = 0;
      for (unsigned char c : b64) {
        if (c == '=') break;
        const int v = val(c);
        if (v < 0) continue;
        buf = (buf << 6) | v;
        bits += 6;
        if (bits >= 8) {
          bits -= 8;
          pushByte(static_cast<unsigned char>((buf >> bits) & 0xFF));
        }
      }
      return out;
    };
    const auto prepareFilterOp = [&](peach_style_policy::Value op) -> peach_style_policy::Value {
      using peach_style_policy::Value;
      const auto& type = op.get("type").text;
      if (type == "drop-shadow" || type == "color-multiply") {
        op.set("color", unwrapAuthoredColor(op.get("color")));
        return op;
      }
      if (type != "metal-shader-effect") return op;
      auto effect = op.get("effect");
      if (effect.kind != PEACH_SERVICE_OBJECT) return op;
      const auto& lib = effect.get("library");
      if (lib.kind == PEACH_SERVICE_OBJECT && lib.get("fields").kind != PEACH_SERVICE_ARRAY) {
        auto fields = Value::array();
        const auto& libType = lib.get("type").text;
        if (libType == "compiled") {
          fields.items.push_back(lib.get("metallib"));
          const auto& url = lib.get("url");
          if (url.kind == PEACH_SERVICE_OBJECT) {
            fields.items.push_back(url.get("scope"));
            fields.items.push_back(url.get("path"));
            fields.items.push_back(url.get("instance"));
          }
        } else {
          const auto& sources = lib.get("sources");
          if (sources.kind == PEACH_SERVICE_OBJECT) {
            const size_t n = std::min(sources.keys.size(), sources.items.size());
            for (size_t i = 0; i < n; ++i) {
              fields.items.push_back(Value(sources.keys[i]));
              fields.items.push_back(sources.items[i].get("url"));
              fields.items.push_back(sources.items[i].get("sha256"));
            }
          }
        }
        auto nextLib = Value::object();
        nextLib.set("type", Value(libType));
        nextLib.set("fields", std::move(fields));
        effect.set("library", std::move(nextLib));
      }
      const auto& args = effect.get("arguments");
      if (args.kind == PEACH_SERVICE_ARRAY) {
        auto nextArgs = Value::array();
        nextArgs.items.reserve(args.items.size());
        for (const auto& arg : args.items) {
          const auto& kind = arg.get("kind").text;
          if (kind == "data" && arg.get("bytes").kind != PEACH_SERVICE_TEXT) {
            auto next = Value::object();
            next.set("kind", Value("data"));
            next.set("bytes", Value(decodeBase64AsCodepoints(arg.get("base64").text)));
            nextArgs.items.push_back(std::move(next));
          } else if (kind == "color" && arg.get("colors").kind != PEACH_SERVICE_ARRAY) {
            auto colors = Value::array();
            colors.items.push_back(unwrapAuthoredColor(arg.get("color")));
            auto next = Value::object();
            next.set("kind", Value("color"));
            next.set("colors", std::move(colors));
            nextArgs.items.push_back(std::move(next));
          } else if (kind == "colorArray") {
            auto colors = Value::array();
            for (const auto& c : arg.get("colors").items)
              colors.items.push_back(unwrapAuthoredColor(c));
            auto next = Value::object();
            next.set("kind", Value("colorArray"));
            next.set("colors", std::move(colors));
            nextArgs.items.push_back(std::move(next));
          } else {
            nextArgs.items.push_back(arg);
          }
        }
        effect.set("arguments", std::move(nextArgs));
      }
      op.set("effect", std::move(effect));
      return op;
    };
    const auto appendParsed = [&](const CommitValue* src) {
      if (!src || src->nullish()) return;
      const auto policyVal = src->serviceValue();
      const auto parsed = peach_style_policy::filters(policyVal);
      if (parsed.kind == PEACH_SERVICE_ARRAY) {
        for (const auto& op : parsed.items) {
          combined.elements.push_back(policyToPaintValue(prepareFilterOp(op), slot));
        }
      }
    };
    appendParsed(rawFilter);
    appendParsed(rawCaFilter);
    if (!combined.elements.empty()) {
      out.hasDerivedFilter = true;
      // Remove any stale _filter key before appending derived one
      for (size_t i = 0; i < out.facts.keys.size(); ++i) {
        if (out.facts.keys[i].field == paintField("_filter")) {
          out.facts.keys.erase(out.facts.keys.begin() + ptrdiff_t(i));
          out.keyNameIds.erase(out.keyNameIds.begin() + ptrdiff_t(i));
          break;
        }
      }
      PaintKey fk;
      fk.field = paintField("_filter");
      fk.flags = kKeyPresent | kKeySnapshot | kKeyTruthy | kKeyObject | kKeyPlainFilter;
      fk.value = std::move(combined);
      out.facts.keys.push_back(std::move(fk));
      out.keyNameIds.push_back(internPaintName("_filter"));
    }
  }

  // _liquidGlass / _liquidGlassEdge names a native preset; UIGlassEffect's own arguments ride beside the name
  for (auto& key : out.facts.keys) {
    const bool isGlass = key.field == paintField("_liquidGlass");
    const bool isEdge = key.field == paintField("_liquidGlassEdge");
    if ((!isGlass && !isEdge) || key.value.kind != kObject) continue;
    const auto& name = key.value.get(paintField("preset"));
    if (name.kind == kUndefined) continue;
    const auto styleValue = [&](const char* field) -> const PaintValue* {
      for (const auto& other : out.facts.keys)
        if (other.field == paintField(field)) return &other.value;
      return nullptr;
    };
    const auto& corner = key.value.get(paintField("cornerRadius"));
    const auto* border = styleValue("borderRadius");
    const double radius = corner.isNumber()                   ? corner.number
                          : border && border->isNumber() ? border->number
                                                         : 0;
    const auto* scheme = styleValue("userInterfaceStyle");
    const int mode = scheme && scheme->isString()
                         ? scheme->text == "dark" ? 2 : scheme->text == "light" ? 1 : 0
                         : 0;
    const auto& intensity = key.value.get(paintField("interactionIntensity"));
    const auto& tintValue = key.value.get(paintField("tintColor"));
    const auto& opacityScale = key.value.get(paintField("bodyOpacityScale"));
    const bool adaptiveInk = key.value.get(paintField("adaptiveForeground")).truthy();
    std::optional<std::array<double, 4>> tint;
    if (tintValue.kind == kArray && tintValue.elements.size() == 4 &&
        std::ranges::all_of(tintValue.elements, [](const PaintValue& c) { return c.isNumber(); }))
      tint = std::array{tintValue.elements[0].number, tintValue.elements[1].number,
                        tintValue.elements[2].number, tintValue.elements[3].number};
    auto expanded = name.isString() && (tintValue.kind == kUndefined || tint)
                        ? peach_glass_resolve::presetGlass(
                              name.text, radius, intensity.isNumber() ? intensity.number : 1, mode,
                              tint ? &*tint : nullptr, adaptiveInk,
                              opacityScale.isNumber() ? opacityScale.number : 1.0)
                        : std::nullopt;
    if (!expanded) {
      out.error = std::string(isEdge ? "_liquidGlassEdge: " : "_liquidGlass: ") +
                  (name.isString() ? "\"" + name.text + "\" is no native glass preset"
                                   : std::string("preset must name a native glass preset")) +
                  (tintValue.kind != kUndefined && !tint ? ", and tintColor must be [r, g, b, a]" : "");
      break;
    }
    for (const char* field : {"interactive", "interactionIntensity", "clipToStyleCorners",
                              "shapeArrow", "materialReferenceSize", "materialTint",
                              "contour", "contourRing", "sharedMaterialProbe"})
      if (const auto& value = key.value.get(paintField(field)); value.kind != kUndefined)
        expanded->members[paintField(field)] = value;
    key.value = std::move(*expanded);
  }

  out.layoutOnly = computeLayoutOnly(out.facts);
  {
    PaintKey lk;
    lk.field = paintField("_layoutOnly");
    lk.flags = kKeyPresent | kKeySnapshot | (out.layoutOnly ? kKeyTruthy : 0u);
    lk.value = PaintValue::boolean(out.layoutOnly);
    out.facts.keys.push_back(std::move(lk));
    out.keyNameIds.push_back(internPaintName("_layoutOnly"));
  }
  if (out.hasAnimatedValue) {
    PaintKey ak;
    ak.field = paintField("__hasAnimatedValue");
    ak.flags = kKeyPresent | kKeySnapshot | kKeyTruthy;
    ak.value = PaintValue::boolean(true);
    out.facts.keys.push_back(std::move(ak));
    out.keyNameIds.push_back(internPaintName("__hasAnimatedValue"));
  }

  out.facts.rebuildIndex(++g_styleFactsRevision);
  return out;
}

namespace {
peach_paint::PaintValue resolveBoundScalarsForStaging(
    const peach_paint::PaintValue& value, unsigned depth = 0) {
  using namespace peach_paint;
  if (depth > 16) return value;
  if (value.kind == kBoundScalar) {
    PaintValue out = PaintValue::numeric(value.number);
    out.slot = value.slot;
    return out;
  }
  if (value.kind == kArray) {
    PaintValue out = value;
    for (auto& el : out.elements) {
      el = resolveBoundScalarsForStaging(el, depth + 1);
    }
    return out;
  }
  if (value.kind == kObject) {
    PaintValue out = value;
    for (auto& [k, v] : out.members) {
      v = resolveBoundScalarsForStaging(v, depth + 1);
    }
    return out;
  }
  return value;
}

peach_paint::PaintStyleFacts resolvedFactsForStaging(
    const peach_paint::PaintStyleFacts& source) {
  using namespace peach_paint;
  PaintStyleFacts resolved = source;
  resolved.flags &= ~(kAnimatedStyle | kLiveStyle | kLiveGeometry);
  for (auto& pk : resolved.keys) {
    const bool wasBound = pk.value.kind == kBoundScalar;
    pk.flags &= ~(kKeyLive | kKeyDriven | kKeyAnimatedChannel);
    pk.value = resolveBoundScalarsForStaging(pk.value);
    if (wasBound) pk.flags |= kKeyPlainNumber;
  }
  resolved.rebuildIndex(source.revision);
  return resolved;
}
}  // namespace

int installRnStyle(int slot, const CommitValue& rawStyle, bool initial,
                   AuthoredRnStyle* outNormalized, const CommitValue* overlay, bool mirror) {
  AuthoredRnStyle normalized = normalizeRnStyle(rawStyle, slot, overlay);
  if (!normalized.error.empty()) {
    peach_commit::recordNodeError(PEACH_E_SCHEMA, std::move(normalized.error));
    return PEACH_E_SCHEMA;
  }
  if (mirror) {
    ::peach_attach_slot_style_leases(slot, normalized.facts);
    const auto owned = peach_paint_style_record::ownedFields(normalized.facts.leases, {});
    peach_paint_style_record::keepOwned(peach_paint::styleFacts(slot), normalized.facts.leases,
                                        owned, normalized.facts);
  }

  // Stage all 9 native style families directly into peach_style_store (zero JS!).
  // When animated handles are present, stage a resolved snapshot where kBoundScalar
  // carries its current numeric value so stage*Style never drops animated transforms/styles.
  const bool needsResolved =
      normalized.hasAnimatedValue || (normalized.facts.flags & peach_paint::kAnimatedStyle) != 0;
  peach_paint::PaintStyleFacts resolvedStaging;
  if (needsResolved) resolvedStaging = resolvedFactsForStaging(normalized.facts);
  const auto& stagingFacts = needsResolved ? resolvedStaging : normalized.facts;

  if (slot < 0)
    return stageTextStyle(slot, stagingFacts) ? PEACH_OK : PEACH_E_SCHEMA;
  ensureCapacity(size_t(slot) + 1);

  stageVisualStyle(slot, stagingFacts);
  stageBorderStyle(slot, stagingFacts);
  stageShadowStyle(slot, stagingFacts);
  stageTransformStyle(slot, stagingFacts);
  stageTextStyle(slot, stagingFacts);
  stageBackdropStyle(slot, stagingFacts, initial);
  stageEffectStyle(slot, stagingFacts, initial);
  stageGradientStyle(slot, stagingFacts, initial);
  stageLayoutStyle(slot, stagingFacts, normalized.keyNameIds);

  // Publish normalized PaintStyleFacts for paint walk & layout bridge
  ::peach_attach_slot_style_leases(slot, normalized.facts);
  peach_paint::commitStyleFacts(slot, normalized.facts);

  // Commit style lanes into scene table (compose + capture wire)
  const int applied = peach_scene_style_commit(slot, 1 | 2);

  if (outNormalized) *outNormalized = std::move(normalized);
  return applied;
}

void stageScratchTextStyle(const uint8_t* bytes) {
  peach_text_style_commit(-1, nullptr, 0, 0);
  const auto style = peach::value::decode(bytes);
  if (style.kind == PEACH_SERVICE_OBJECT)
    stageTextStyle(-1, normalizeRnStyle(policyToCommitValue(style), -1).facts);
}

const uint8_t* runStyleNormalizeQuery(int operation, const uint8_t* bytes) {
  using namespace peach_style_policy;
  const auto input = peach::value::decode(bytes);
  switch (operation) {
    case 0: return peach::value::result(filters(input));
    case 1: return peach::value::result(aspectRatio(input[0u], input[1u].truthy()));
    case 2: return peach::value::result(normalizePixelText(input.text));
    case 3: return peach::value::result(Value(visibleColor(input)));
    case 4: return peach::value::result(Value(scalar(input, 1)));
    case 5: return peach::value::result(Value(transformTextActive(input.text)));
    case 6: return peach::value::result(Value(double(visualStyleOrdinal(
        peach_paint::paintField("mixBlendMode"), input.text))));
    default: return peach::value::result({});
  }
}

}  // namespace peach_style_store

#include "slot_records.h"
#include "effect_style.h"
#include "style_entries.h"
#include "style_policy.h"
#include "style_store.h"
#include "../scene_slots.h"
#include "../../composite/metal_draw_record.h"
#include "../../paint/glass_author.h"
#include "../../paint/paint_facts.h"

#include <algorithm>
#include <cmath>
#include <cstring>

extern "C" int peach_style_family_cache(int slot, unsigned family, int operation);

namespace peach_style_store {
namespace {

constexpr size_t kGlassWidth = 3;
constexpr size_t kRectHead = 5;

SlotRecords<EffectRecord> records;
EffectRecord scratch;
const EffectRecord kEmpty;
bool authoredMetal = false;

using namespace peach_composite::metal_effect;

bool validMetalPrograms(const peach_style_entry* entry, size_t count) {
  if (!entry || !count || entry->unit != PEACH_STYLE_LIST || entry->value[0] > peach_filter_ops::kMaxOps) return false;
  for (size_t at = 1; at < count;) {
    const auto& stage = entry[at];
    if (stage.unit != PEACH_STYLE_LIST || stage.value[0] < 1 ||
        stage.value[1] < 0 || stage.value[1] >= peach_filter_ops::kMaxOps ||
        std::floor(stage.value[1]) != stage.value[1]) return false;
    const size_t stageSpan = styleSpan<false>(&stage, count - at);
    if (stageSpan < 2 || stageSpan > count - at) return false;
    const size_t end = at + stageSpan;
    const auto& function = entry[++at];
    if (function.unit != PEACH_STYLE_TEXT || function.value[1] < 0 || function.value[1] > 3 ||
        std::floor(function.value[1]) != function.value[1] ||
        (function.value[2] != 0 && function.value[2] != 1) ||
        function.value[3] < 0 || function.value[3] >= stage.value[0]) return false;
    const double library = function.value[3];
    if (function.value[2] ? (library != 1 && library != 4) : std::fmod(library, 3) != 0)
      return false;
    const size_t fnSpan = styleSpan<false>(&function, end - at);
    if (!fnSpan || fnSpan > end - at) return false;
    at += fnSpan;
    for (size_t i = 0; i < library; ++i) {
      if (at >= end || entry[at].unit != PEACH_STYLE_TEXT) return false;
      const size_t span = styleSpan<false>(entry + at, end - at);
      if (!span || span > end - at) return false;
      at += span;
    }
    while (at < end) {
      const auto& argument = entry[at];
      const auto kind = argument.field;
      const double length = argument.value[0];
      if (kind == kRecordTexture || kind == kRecordBytes || kind == kRecordSymbol) {
        if (argument.unit != PEACH_STYLE_TEXT) return false;
      } else if (kind == kRecordBounds) {
        if (argument.unit != PEACH_STYLE_NUMBER) return false;
      } else {
        if (argument.unit != PEACH_STYLE_NUMBERS || kind > kRecordColorArray) return false;
        if ((kind <= kRecordFloat4 && length != kind + 1) || (kind == kRecordColor && length != 8) ||
            (kind == kRecordColorArray && std::fmod(length, 8) != 0)) return false;
      }
      const size_t span = styleSpan<false>(entry + at, end - at);
      if (!span || span > end - at) return false;
      at += span;
    }
  }
  return true;
}

void readMetalPrograms(EffectRecord& record, const peach_style_entry* entry, size_t count) {
  record.metalPrograms.clear();
  if (!entry || count < 2) return;
  for (size_t at = 1; at < count;) {
    const auto& stage = entry[at];
    const size_t stageSpan = styleSpan<false>(&stage, count - at);
    if (stageSpan < 2 || stageSpan > count - at) break;
    const size_t end = at + stageSpan;
    const auto& function = entry[++at];
    auto& program = record.metalPrograms[static_cast<int>(stage.value[1])];
    program.usage = static_cast<int>(function.value[1]);
    program.library.compiled = function.value[2] != 0;
    const size_t libraryFields = function.value[3] > 0 ? static_cast<size_t>(function.value[3]) : 0;
    auto text = [&] {
      if (at >= end) return std::string{};
      const auto& field = entry[at];
      const size_t span = styleSpan<false>(&field, end - at);
      at = (!span || span > end - at) ? end : at + span;
      return std::string(styleText(field));
    };
    program.function = text();
    if (program.library.compiled) {
      program.library.metallib = text();
      if (libraryFields == 4) program.library.url = MetalLibrary::Locator{text(), text(), text()};
    } else {
      for (size_t i = 0; i < libraryFields; i += 3) {
        auto path = text();
        program.library.sources.emplace(std::move(path), MetalLibrary::Source{text(), text()});
      }
    }
    while (at < end) {
      const auto& field = entry[at];
      const size_t span = styleSpan<false>(&field, end - at);
      if (!span || span > end - at) break;
      auto& argument = program.arguments.emplace_back(MetalArgument{field.field});
      const size_t length = field.value[0] > 0 ? static_cast<size_t>(field.value[0]) : 0;
      switch (field.field) {
        case kRecordTexture:
        case kRecordSymbol:
          argument.kind = kRecordTexture;
          argument.image = MetalImage{std::string(styleText(field)), field.field == kRecordSymbol};
          break;
        case kRecordBytes: {
          const auto bytes = styleText(field);
          argument.kind = kRecordBuffer;
          argument.bytes.assign(bytes.begin(), bytes.end());
          break;
        }
        case kRecordBuffer: {
          const auto* numbers = styleNumbers(field);
          argument.bytes.resize(length * sizeof(float));
          argument.values.push_back(length);
          for (size_t i = 0; i < length; ++i) {
            const float value = numbers[i];
            std::memcpy(argument.bytes.data() + i * sizeof(float), &value, sizeof(float));
          }
          break;
        }
        case kRecordBounds: break;
        default:
          argument.values.assign(styleNumbers(field), styleNumbers(field) + length);
      }
      at += span;
    }
  }
}

EffectRecord& recordFor(int slot) {
  if (slot < 0) return scratch;
  ensureEffectCapacity(static_cast<size_t>(slot) + 1);
  markStyleRecordSlot(slot, kStyleFamilyEffect);
  return records.write(slot);
}

}  // namespace

static double numeric(const peach_paint::PaintValue& raw) {
  using namespace peach_paint;
  const auto& sample = raw.get(kGlassHostLeaf);
  const auto& value = sample.defined() ? sample : raw;
  return value.kind == kString ? peach_style_policy::numberText(peach_style_policy::trim(value.text))
                              : value.numericValue();
}

uint32_t appendFilterStyle(std::vector<peach_style_entry>& entries, const peach_paint::PaintValue& filter) {
  using namespace peach_paint;
  using namespace peach_filter_ops;
  using namespace peach_composite::metal_effect;
  constexpr uint32_t filterField = field("_filter"), programsField = field("_peachMetalPrograms");
  const auto list = [&](uint32_t id, size_t length, double index = 0) {
    entries.push_back({id, PEACH_STYLE_LIST, {double(length), index}});
  };
  const auto color = [](const PaintValue& value, const char* scheme, double* out) {
    const auto& source = value.kind == kObject ? value.get(scheme) : value;
    if (source.kind == kNumber) {
      const uint32_t argb = peach_style_policy::unsignedColor(source.number);
      out[0] = double((argb >> 16) & 255) / 255;
      out[1] = double((argb >> 8) & 255) / 255;
      out[2] = double(argb & 255) / 255;
      out[3] = double(argb >> 24) / 255;
    } else if (source.kind == kString) {
      float rgba[4];
      if (parseStyleColor(source.text, rgba)) std::copy_n(rgba, 4, out);
    }
  };
  const auto& ops = filter.elements;
  if (ops.empty()) {
    entries.push_back({filterField, PEACH_STYLE_UNSET, {}});
    entries.push_back({programsField, PEACH_STYLE_UNSET, {}});
  } else {
    if (ops.size() > kMaxOps) return PEACH_E_SCHEMA;
    constexpr std::array<std::string_view, kMetal + 1> types{"blur", "color-matrix", "",
        "brightness", "contrast", "opacity", "invert", "grayscale", "saturate", "sepia",
        "hue-rotate", "color-multiply", "drop-shadow", "opaque-blur", "metal-shader-effect"};
    constexpr std::array<std::string_view, 4> usages{"color", "distortion", "layer", "shape"};
    constexpr std::array<std::string_view, 3> coverages{"content", "circle-stroke", "rectangle-stroke"};
    std::vector<double> words(ops.size() * kStyleStride);
    std::vector<size_t> programs;
    for (size_t index = 0; index < ops.size(); ++index) {
      const auto& op = ops[index];
      const int code = styleOrdinal(op.get("type").text, types);
      if (code < 0 || code == kLuma) return PEACH_E_SCHEMA;
      auto* row = words.data() + index * kStyleStride;
      row[0] = code;
      if (code == kMatrix) {
        const auto& matrix = op.get("matrix").elements;
        if (matrix.size() != 20) return PEACH_E_SCHEMA;
        for (size_t at = 0; at < matrix.size(); ++at) row[at + 1] = numeric(matrix[at]);
      } else if (code == kMultiply || code == kDropShadow) {
        const bool shadow = code == kDropShadow;
        if (shadow) {
          row[1] = numeric(op.get("offsetX"));
          row[2] = numeric(op.get("offsetY"));
          row[3] = numeric(op.get("blurRadius"));
        }
        color(op.get("color"), "light", row + (shadow ? 4 : 1));
        color(op.get("color"), "dark", row + kStride);
      } else if (code == kMetal) {
        const auto& effect = op.get("effect");
        const auto usage = styleOrdinal(effect.get("usage").text, usages);
        if (usage < 0) return PEACH_E_SCHEMA;
        row[1] = numeric(effect.get("enabled"));
        row[2] = usage;
        if (usage == 3) {
          const auto& coverage = effect.get("coverage");
          const int kind = styleOrdinal(coverage.get("type").text, coverages);
          if (kind < 0) return PEACH_E_SCHEMA;
          const bool inset = coverage.get("inset").truthy();
          row[3] = numeric(effect.get("boundsOutset")[0]);
          row[4] = numeric(effect.get("boundsOutset")[1]);
          row[7] = kind == 0 ? 0 : kind == 2 && !inset ? 2 : 1;
          row[8] = kind;
          if (kind != 0) {
            row[9] = numeric(coverage.get("lineWidth"));
            row[10] = inset;
          }
        }
        row[5] = numeric(effect.get("maxSampleOffset")[0]);
        row[6] = numeric(effect.get("maxSampleOffset")[1]);
        programs.push_back(index);
      } else {
        row[1] = numeric(op.get("value"));
      }
    }
    appendStyleNumbers(entries, filterField, words);
    if (programs.empty()) entries.push_back({programsField, PEACH_STYLE_UNSET, {}});
    else {
      list(programsField, programs.size());
      for (const auto index : programs) {
        const auto& effect = ops[index].get("effect");
        const auto& library = effect.get("library");
        const auto& arguments = effect.get("arguments").elements;
        const auto& libraryFields = library.get("fields").elements;
        list(0, 1 + libraryFields.size() + arguments.size(), double(index));
        appendStyleText(entries, 0, effect.get("function").text, words[index * kStyleStride + 2],
                        library.get("type").text == "compiled", double(libraryFields.size()));
        for (const auto& item : libraryFields) appendStyleText(entries, 0, item.text);
        for (const auto& argument : arguments) {
          const auto& kind = argument.get("kind").text;
          if (kind == "image") {
            const auto& uri = argument.get("uri");
            const bool symbol = !uri.defined();
            appendStyleText(entries, symbol ? kRecordSymbol : kRecordTexture,
                            symbol ? argument.get("systemName").text : uri.text);
          } else if (kind == "data") {
            const auto bytes = peach::utf16(argument.get("bytes").text);
            appendStyleText(entries, kRecordBytes, std::string(bytes.begin(), bytes.end()));
          } else if (kind == "boundingRect") entries.push_back({kRecordBounds, PEACH_STYLE_NUMBER, {0}});
          else if (kind == "color" || kind == "colorArray") {
            const auto& colors = argument.get("colors").elements;
            std::vector<double> channels(colors.size() * 8);
            for (size_t at = 0; at < colors.size(); ++at) {
              color(colors[at], "light", channels.data() + 8 * at);
              color(colors[at], "dark", channels.data() + 8 * at + 4);
            }
            appendStyleNumbers(entries, kind == "color" ? kRecordColor : kRecordColorArray, channels);
          } else {
            constexpr std::array<std::string_view, 5> scalars{"float", "float2", "float3", "float4", "floatArray"};
            const auto type = styleOrdinal(kind, scalars);
            if (type < 0) return PEACH_E_SCHEMA;
            std::vector<double> values;
            for (const auto& item : argument.get("values").elements) values.push_back(numeric(item));
            appendStyleNumbers(entries, type, values);
          }
        }
      }
    }
  }
  return PEACH_OK;
}

uint32_t stageEffectStyle(int slot, const peach_paint::PaintStyleFacts& style, bool initial) {
  using namespace peach_paint;
  constexpr unsigned family = 32, needsClear = 1, authoredPresence = 1u << 8;
  constexpr uint32_t filterField = field("_filter");
  constexpr uint32_t glassField = field("_liquidGlass"), rectField = field("_liquidGlassRect");
  constexpr uint32_t containerField = field("_glassContainer");
  constexpr std::array booleanFields{field("_numericText"), field("_liquidGlassEdge"),
      field("_tenantBlur"), field("_androidRipple"), field("_androidSwitch")};
  constexpr std::array objectFields{filterField, glassField, rectField, containerField};

  const auto present = [&](uint32_t id) {
    const auto* key = style.key(id);
    return key && (key->flags & kKeyTruthy);
  };
  const bool authored = std::ranges::any_of(objectFields, present) ||
      std::ranges::any_of(booleanFields, present);
  if (!authored && (initial || !peach_style_family_cache(slot, family, needsClear))) return PEACH_OK;
  const auto value = [&](uint32_t id) -> const PaintValue& {
    static const PaintValue empty;
    const auto* key = style.key(id);
    return key ? key->value : empty;
  };

  std::vector<peach_style_entry> entries;
  const auto unset = [&](uint32_t id) { entries.push_back({id, PEACH_STYLE_UNSET, {}}); };
  const auto number = [&](uint32_t id, double x) {
    entries.push_back({id, PEACH_STYLE_NUMBER, {x}});
  };
  if (const auto status = appendFilterStyle(entries, value(filterField))) return status;
  if (present(glassField)) {
    const auto& glass = value(glassField);
    const auto& padding = glass.get("capturePadding");
    const auto& material = glass.get("material");
    const auto& rawIntensity = glass.get("interactionIntensity");
    const auto& sample = rawIntensity.get(kGlassHostLeaf);
    const auto& intensityValue = sample.defined() ? sample : rawIntensity;
    const double intensity = intensityValue.isNumber() || intensityValue.kind == kBoundScalar
        ? intensityValue.numericValue() : NAN;
    const std::array values{!padding.defined() || padding.isNull() ? 22 : numeric(padding),
        double(peach_glass_author::materialCode(paintField(material.text.c_str()))),
        std::isfinite(intensity) ? intensity : 1};
    appendStyleNumbers(entries, glassField, values);
  } else unset(glassField);
  if (present(rectField)) {
    const auto& rect = value(rectField);
    const auto& merge = rect.get("merge");
    const auto& spacing = merge.get("spacing");
    std::vector<double> values;
    const auto addRect = [&](const PaintValue& box) {
      for (const auto axis : {"x", "y", "width", "height"}) values.push_back(numeric(box.get(axis)));
    };
    addRect(rect);
    values.push_back(!spacing.defined() || spacing.isNull() ? 0 : numeric(spacing));
    for (const auto& member : merge.get("members").elements) addRect(member);
    appendStyleNumbers(entries, rectField, values);
  } else unset(rectField);
  if (present(containerField)) {
    const auto& spacing = value(containerField).get("spacing");
    number(containerField, !spacing.defined() || spacing.isNull() ? 0 : numeric(spacing));
  } else unset(containerField);
  for (const auto id : booleanFields) {
    if (authored) number(id, present(id));
    else unset(id);
  }
  return peach_core_scene::stageStyleFamily(slot, entries.data(),
      entries.size() * sizeof(peach_style_entry), family | (authored ? authoredPresence : 0));
}

bool hasAuthoredMetalEffects() { return authoredMetal; }

bool effectStyleOwns(uint32_t f) {
  return f == field("_filter") || f == field("_liquidGlass") || f == field("_liquidGlassRect") ||
         f == field("_glassContainer") || f == field("_numericText") ||
         f == field("_liquidGlassEdge") || f == field("_tenantBlur") ||
         f == field("_androidRipple") || f == field("_androidSwitch") ||
         f == field("_peachMetalPrograms") || f == field("clipPath");
}

bool effectStyleValid(const peach_style_entry* entry, size_t count) {
  if (!entry || !count) return false;
  if (entry->unit == PEACH_STYLE_UNSET) return count == 1;
  const double length = entry->value[0];
  switch (entry->field) {
    case field("_peachMetalPrograms"): return validMetalPrograms(entry, count);
    case field("clipPath"): {
      if (entry->unit == PEACH_STYLE_TEXT) return true;
      if (entry->unit != PEACH_STYLE_NUMBERS || length != 8) return false;
      const double* v = styleNumbers(*entry);
      return v[2] > 0 && v[3] > 0 && v[4] >= 0 && v[5] >= 0 && v[6] >= 0 && v[7] >= 0 &&
             std::all_of(v, v + 8, [](double d) { return std::isfinite(d); });
    }
    case field("_filter"): {
      using namespace peach_filter_ops;
      if (entry->unit != PEACH_STYLE_NUMBERS || !std::isfinite(length) || length < 0 ||
          length > kMaxOps * kStyleStride || std::fmod(length, kStyleStride) != 0)
        return false;
      const double* numbers = styleNumbers(*entry);
      for (size_t at = 0; at < static_cast<size_t>(length); at += kStyleStride) {
        const double code = numbers[at];
        if (!(code >= static_cast<int>(kBlur) && code < static_cast<int>(kCodeCount) &&
              std::floor(code) == code))
          return false;
      }
      return true;
    }
    case field("_liquidGlass"):
      return entry->unit == PEACH_STYLE_NUMBERS && length == kGlassWidth;
    case field("_liquidGlassRect"):
      return entry->unit == PEACH_STYLE_NUMBERS && std::isfinite(length) && length >= kRectHead &&
             std::fmod(length - kRectHead, 4.0) == 0;
    default: return entry->unit == PEACH_STYLE_NUMBER && count == 1;
  }
}

void effectStyleSet(int slot, const peach_style_entry* entry, size_t count) {
  if (!entry || !count) return;
  EffectRecord& r = recordFor(slot);
  const bool unset = entry->unit == PEACH_STYLE_UNSET;
  const size_t length =
      unset || !std::isfinite(entry->value[0]) || entry->value[0] <= 0
          ? 0 : static_cast<size_t>(entry->value[0]);
  const double* numbers = unset ? nullptr : styleNumbers(*entry);
  switch (entry->field) {
    case field("_peachMetalPrograms"):
      readMetalPrograms(r, entry, count);
      return;
    case field("_filter"): {
      using namespace peach_filter_ops;
      const size_t opCount = std::min<size_t>(length / kStyleStride, kMaxOps);
      r.filterOps.resize(opCount);
      DamageOutsets reach;
      for (size_t index = 0; index < r.filterOps.size(); ++index) {
        const double* op = numbers + index * kStyleStride;
        std::copy_n(op, kStyleStride, r.filterOps[index].data());
        const int code = static_cast<int>(op[0]);
        if (slot >= 0 && code == kMetal) authoredMetal = true;
        if (code == kBlur && op[1] > 0) {
          reach.expand(op[1] * 3, op[1] * 3, op[1] * 3, op[1] * 3);
        } else if (code == kDropShadow && op[kDropShadowInset] == 0) {
          reach.blur(op[1], op[2], (op[3] > 0 ? op[3] / 2 : 0) * 3);
        }
      }
      r.filter[0] = reach.left;
      r.filter[1] = reach.top;
      r.filter[2] = reach.right;
      r.filter[3] = reach.bottom;
      return;
    }
    case field("_liquidGlass"):
      r.glass = !unset;
      r.glassPadding = unset ? 0 : numbers[0];
      r.glassMaterial = unset || !std::isfinite(numbers[1]) ? -1 : static_cast<int>(numbers[1]);
      r.glassIntensity = unset ? 1 : numbers[2];
      return;
    case field("_liquidGlassRect"):
      r.glassRect = !unset;
      r.members.clear();
      if (unset || length < kRectHead) return;
      for (int i = 0; i < 4; i++) r.rect[i] = numbers[i];
      r.mergeSpacing = numbers[4];
      r.members.assign(numbers + kRectHead, numbers + length);
      return;
    case field("_glassContainer"):
      r.container = !unset;
      r.containerSpacing = unset ? 0 : entry->value[0];
      r.containerUiKit = !unset && entry->value[1] != 0;
      return;
    case field("_numericText"): r.numericText = !unset && entry->value[0] != 0; return;
    case field("_liquidGlassEdge"): r.glassEdge = !unset && entry->value[0] != 0; return;
    case field("_tenantBlur"): r.tenantBlur = !unset && entry->value[0] != 0; return;
    case field("_androidRipple"): r.androidRipple = !unset && entry->value[0] != 0; return;
    case field("_androidSwitch"): r.androidSwitch = !unset && entry->value[0] != 0; return;
    case field("clipPath"): {
      const bool was = r.clips();
      if (entry->unit == PEACH_STYLE_NUMBERS && length == 8)
        std::copy_n(numbers, 8, r.clipPath.emplace<ClipDifference>().begin());
      else if (entry->unit == PEACH_STYLE_TEXT)
        r.clipPath.emplace<std::string>(styleText(*entry));
      else
        r.clipPath = std::monostate{};
      if (slot >= 0 && (was || r.clips())) {
        peach_paint::ensurePaintCapacity(static_cast<size_t>(slot) + 1);
        peach_paint::paintNodeFacts[slot].cssClip = r.clips();
      }
      return;
    }
  }
}

const EffectRecord& effectRecord(int slot) {
  if (slot < 0) return scratch;
  return slot >= 0 && static_cast<size_t>(slot) < records.size() ? records.read(slot) : kEmpty;
}

void ensureEffectCapacity(size_t capacity) {
  if (records.size() < capacity) records.resize(capacity);
}

void retireEffectSlot(int slot) {
  if (slot >= 0 && static_cast<size_t>(slot) < records.size()) {
    if (records.read(slot).clips() && static_cast<size_t>(slot) < peach_paint::paintNodeFacts.size())
      peach_paint::paintNodeFacts[slot].cssClip = false;
    records.reset(slot);
  }
}

}  // namespace peach_style_store

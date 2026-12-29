#ifndef PEACH_CORE_STYLE_EFFECT_STYLE_H_
#define PEACH_CORE_STYLE_EFFECT_STYLE_H_

#include "filter_recipe.h"

#include <stddef.h>
#include <stdint.h>

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

struct peach_style_entry;
namespace peach_paint { struct PaintStyleFacts; struct PaintValue; }
namespace peach_paint::css_clip { struct Shape; }

namespace peach_style_store {
bool hasAuthoredMetalEffects();

uint32_t appendFilterStyle(std::vector<peach_style_entry>& entries, const peach_paint::PaintValue& filter);
uint32_t stageEffectStyle(int slot, const peach_paint::PaintStyleFacts& style, bool initial = false);
bool effectStyleOwns(uint32_t field);
bool effectStyleValid(const peach_style_entry* entry, size_t count);
void effectStyleSet(int slot, const peach_style_entry* entry, size_t count);
void ensureEffectCapacity(size_t capacity);
void retireEffectSlot(int slot);

struct MetalLibrary {
  using Source = std::array<std::string, 2>;
  using Locator = std::array<std::string, 3>;
  bool compiled = false;
  std::string metallib;
  std::map<std::string, Source> sources;
  std::optional<Locator> url;
};

struct MetalImage {
  std::string name;
  bool symbol;
};

struct MetalArgument {
  unsigned kind;
  std::vector<double> values;
  std::vector<uint8_t> bytes;
  std::optional<MetalImage> image;
};

struct MetalProgram {
  MetalLibrary library;
  std::string function;
  int usage = 0;
  std::vector<MetalArgument> arguments;
};

using ClipDifference = std::array<double, 8>;

struct EffectRecord {
  bool glassEdge = false, tenantBlur = false, androidRipple = false, androidSwitch = false;
  std::vector<peach_filter_ops::Recipe> filterOps;
  std::map<int, MetalProgram> metalPrograms;
  // left, top, right, bottom: the filter's blurs and drop shadows
  double filter[4] = {};
  // a liquid glass material: its capture padding, glass-material.ts code (-1
  // for none) and interaction intensity
  bool glass = false;
  double glassPadding = 0, glassIntensity = 1;
  int glassMaterial = -1;
  // a _liquidGlassRect, its merge spacing and its members' x, y, width, height
  bool glassRect = false;
  double rect[4] = {};
  double mergeSpacing = 0;
  std::vector<double> members;
  // a _glassContainer and the spacing its members bridge
  bool container = false;
  double containerSpacing = 0;
  // a UIGlassContainerEffect draws all its glass under all its content
  bool containerUiKit = false;
  bool numericText = false;
  // paint resolves a text clip once. a continuous-corner exclusion keeps its inline box.
  mutable std::variant<std::monostate, ClipDifference, std::string,
                       std::shared_ptr<peach_paint::css_clip::Shape>> clipPath;
  bool clips() const { return !std::holds_alternative<std::monostate>(clipPath); }
  const ClipDifference* clipDifference() const { return std::get_if<ClipDifference>(&clipPath); }
};
const EffectRecord& effectRecord(int slot);

}  // namespace peach_style_store

#endif

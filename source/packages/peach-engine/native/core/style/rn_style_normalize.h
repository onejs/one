#ifndef PEACH_CORE_STYLE_RN_STYLE_NORMALIZE_H_
#define PEACH_CORE_STYLE_RN_STYLE_NORMALIZE_H_

#include "../node_input_records.h"
#include "../react_commit.h"
#include "../../paint/paint_facts.h"
#include "../peach_core.h"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace peach_style_store {

void appendFabricStyleProps(peach::services::Value& props, const peach_commit::CommitValue& style);

struct AuthoredRnStyle {
  peach_paint::PaintStyleFacts facts;
  std::vector<uint32_t> keyNameIds;  // parallel to facts.keys, indices into peach_paint::paintStrings
  std::vector<peach_style_entry> entries;
  bool layoutOnly = true;
  bool hasAnimatedValue = false;
  bool hasDerivedFilter = false;
  // a style the native core refuses, naming its key; installRnStyle stages nothing for it
  std::string error;
  bool displayNone = false;
  bool hasTransform = false;
  double opacity = 1.0;
  double zIndex = 0.0;
  double boxShadowOpacity = 1.0;
  std::vector<uint32_t> animatedHandles;
  std::vector<uint32_t> animatedFields;
};

// Exact port-map entry point: flatten + last-wins RN style normalization
AuthoredRnStyle normalizeRnStyle(
    std::span<const peach_node_wire::StyleField> fields,
    const peach_node_wire::NodeInputRecords* records = nullptr,
    int slot = -1);

// Value-complete commit-record overload used directly by core/react_commit.cpp
AuthoredRnStyle normalizeRnStyle(
    const peach_commit::CommitValue& rawStyle,
    int slot = -1,
    const peach_commit::CommitValue* overlay = nullptr);

// Normalizes rawStyle, commits PaintStyleFacts, stages all 9 style families
// (visual, border, shadow, transform, text, backdrop, effect, gradient, layout)
// into peach_style_store, and commits scene style lanes. Zero JS callbacks.
// `mirror` installs a publisher's style: the fields this realm's own live
// leases hold keep their local value.
int installRnStyle(int slot, const peach_commit::CommitValue& rawStyle,
                   bool initial = false, AuthoredRnStyle* outNormalized = nullptr,
                   const peach_commit::CommitValue* overlay = nullptr, bool mirror = false);

// Native RN color resolution (processed ARGB integers, CSS colors, srgb objects,
// iOS PlatformColor via css_platform_colors.h, Android PlatformColor, DynamicColorIOS).
peach_paint::PaintValue resolveRnColor(const peach_commit::CommitValue& value,
                                       std::string_view propName, int slot = -1);
bool isRnColorProp(uint32_t fieldHash);
std::string formatProcessedColorCss(double packedArgb);
std::optional<std::array<double, 4>> resolveAndroidPlatformColor(std::string_view name);

// a detached text measure's style (a value_codec object), replacing slot -1's
// text record whole
void stageScratchTextStyle(const uint8_t* bytes);

// Folded peach_style_normalize_query implementation (formerly scene_client.cpp:1174)
const uint8_t* runStyleNormalizeQuery(int operation, const uint8_t* bytes);

}  // namespace peach_style_store

#endif  // PEACH_CORE_STYLE_RN_STYLE_NORMALIZE_H_

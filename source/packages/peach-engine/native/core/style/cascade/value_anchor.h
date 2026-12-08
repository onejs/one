#pragma once

#include "value_properties.h"

#include <array>

namespace peach::css {

inline constexpr std::array<std::string_view, 4> kAnchorInsets{"top", "right", "bottom", "left"};
inline constexpr std::array<std::string_view, 6> kAnchorSizes{
    "width", "height", "min-width", "min-height", "max-width", "max-height"};
enum AnchorFlip : uint8_t { FlipBlock = 1, FlipInline = 2 };
enum AnchorArea : uint8_t { AreaStart = 1, AreaCenter = 2, AreaEnd = 4, AreaAll = 7 };

struct AnchorReference {
  std::string name;
  double fraction, multiplier = 1;
  LengthPair offset;
  std::optional<LengthPair> fallback;
  bool operator==(const AnchorReference&) const = default;
};

struct AnchorSizeReference {
  std::string name;
  uint8_t axis;
  std::optional<LengthPair> fallback;
  bool operator==(const AnchorSizeReference&) const = default;
};

struct AnchorSizeExpression {
  MathValue math;
  std::vector<AnchorSizeReference> references;
  bool operator==(const AnchorSizeExpression&) const = default;
};

struct AnchorStyle {
  std::vector<std::string> names;
  std::string target;
  std::array<std::optional<AnchorReference>, 4> insets;
  std::array<std::optional<AnchorSizeExpression>, kAnchorSizes.size()> sizes;
  std::optional<std::array<uint8_t, 2>> area;
  std::vector<uint8_t> flips;

  bool operator==(const AnchorStyle&) const = default;
  bool placesInsets() const;
  bool sizesBox() const;
  bool positioned() const { return placesInsets() || sizesBox(); }
};

bool isAnchorReference(ValueView);
bool hasAnchorSize(ValueView);
std::optional<AnchorSizeExpression> parseAnchorSize(ValueView, uint8_t axis, const LengthContext&,
                                                    uint32_t& dependencies);
std::optional<AnchorReference> parseAnchorReference(ValueView, size_t edge, bool rtl,
                                                     const LengthContext&, uint32_t& dependencies);
bool applyAnchorProperty(AnchorStyle&, const AnchorStyle* parent, std::string_view,
                        ValueView, bool rtl);

}  // namespace peach::css

#ifndef PEACH_CORE_ABI_CSS_VALUE_MATH_H_
#define PEACH_CORE_ABI_CSS_VALUE_MATH_H_

#include "value_tokens.h"

#include <functional>
#include <variant>

namespace peach::css {

enum ValueDependency : uint32_t {
  ViewportWidth = 1u << 0,
  ViewportHeight = 1u << 1,
  RootFont = 1u << 2,
  ColorScheme = 1u << 3,
  ContainerWidth = 1u << 4,
  ContainerHeight = 1u << 5,
  Environment = 1u << 6,
  AttributeValue = 1u << 7,
  PlatformPalette = 1u << 8,
  FontMetrics = 1u << 9,
  PlatformText = 1u << 10,
  // an env() value, which follows the safe area and keyboard insets
  EnvironmentValue = 1u << 11,
};

enum class ContainerAxis : uint8_t { Width, Height, Inline, Block };

struct LengthContext {
  double fontSize = 16;
  double rootFontSize = 16;
  double rootLineHeight = 19.2;
  std::optional<double> lineHeight;
  // what the font gives a line whose height is normal
  std::function<double()> normalLineHeight;
  std::optional<double> zeroAdvance;
  std::optional<double> xHeight;
  double resolution = 1;
  std::optional<double> viewportWidth;
  std::optional<double> viewportHeight;
  std::optional<double> containerWidth;
  std::optional<double> containerHeight;
  std::function<std::optional<double>(ContainerAxis)> containerSize;
  std::function<std::optional<double>(size_t)> anchorSize;
};

enum class QuantityKind : uint8_t { Number, Point, Percent, Angle };

struct Quantity {
  double value;
  QuantityKind kind;
};

enum class MathUnit : uint8_t {
  Number, Percent, Px, Em, Rem, Ch, Ex, Lh,
  Vw, Vh, Vmin, Vmax, Cqw, Cqh, Cqi, Cqb, Cqmin, Cqmax, Deg, Grad, Rad, Turn, In, Cm, Mm, Q, Pt, Pc, Rlh, AnchorSize,
};

// everything after Divide is not linear in its percentages
enum class MathOp : uint8_t {
  Literal, Add, Subtract, Multiply, Divide, Minimum, Maximum, Clamp, Sign,
  RoundNearest, RoundUp, RoundDown, RoundToZero, Mod, Rem, Abs, Hypot, Atan2, Pow, Log,
  Sin, Cos, Tan, Asin, Acos, Atan, Sqrt, Exp,
};

struct MathInstruction {
  MathOp op;
  MathUnit unit = MathUnit::Number;
  double value = 0;
  bool operator==(const MathInstruction&) const = default;
};

struct MathValue {
  std::variant<MathInstruction, std::vector<MathInstruction>> program;

  bool operator==(const MathValue&) const = default;
  bool functional() const { return std::holds_alternative<std::vector<MathInstruction>>(program); }
  std::span<MathInstruction> instructions() {
    if (auto* literal = std::get_if<MathInstruction>(&program)) return {literal, 1};
    return std::get<std::vector<MathInstruction>>(program);
  }
  std::span<const MathInstruction> instructions() const {
    if (const auto* literal = std::get_if<MathInstruction>(&program)) return {literal, 1};
    return std::get<std::vector<MathInstruction>>(program);
  }
};

std::optional<MathValue> parseMath(ValueView value);
bool normalizeLengthMath(MathValue& value, const LengthContext& context, uint32_t& dependencies);
std::optional<Quantity> evaluateMath(const MathValue& value, const LengthContext& context,
                                     uint32_t& dependencies, std::optional<double> percentBasis = {});

}  // namespace peach::css

#endif

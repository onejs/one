#include "value_math.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <utility>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;

std::optional<MathUnit> mathUnit(std::string_view name) {
  using enum MathUnit;
  constexpr std::pair<std::string_view, MathUnit> units[] = {
    {"px", Px}, {"em", Em}, {"rem", Rem}, {"ch", Ch}, {"ex", Ex}, {"lh", Lh}, {"rlh", Rlh},
    {"vw", Vw}, {"vi", Vw}, {"vh", Vh}, {"vb", Vh}, {"vmin", Vmin}, {"vmax", Vmax},
    {"cqw", Cqw}, {"cqi", Cqi}, {"cqh", Cqh}, {"cqb", Cqb}, {"cqmin", Cqmin}, {"cqmax", Cqmax},
    {"deg", Deg}, {"grad", Grad}, {"rad", Rad}, {"turn", Turn},
    {"in", In}, {"cm", Cm}, {"mm", Mm}, {"q", Q}, {"pt", Pt}, {"pc", Pc},
  };
  if (name.size() > 2 && (cssEqual(name.substr(0, 2), "dv") ||
                          cssEqual(name.substr(0, 2), "lv") ||
                          cssEqual(name.substr(0, 2), "sv")))
    name.remove_prefix(1);
  for (const auto& [spelling, unit] : units)
    if (cssEqual(name, spelling)) return unit;
  return {};
}

std::optional<MathInstruction> literalInstruction(const ValueToken& token) {
  if (token.kind == Kind::Number) return MathInstruction{MathOp::Literal, MathUnit::Number, token.number};
  if (token.kind == Kind::Percentage) return MathInstruction{MathOp::Literal, MathUnit::Percent, token.number};
  if (token.kind == Kind::Dimension) {
    if (token.text.empty()) return MathInstruction{MathOp::Literal, MathUnit::AnchorSize, token.number};
    if (const auto unit = mathUnit(token.text)) return MathInstruction{MathOp::Literal, *unit, token.number};
  }
  return {};
}

class MathParser {
 public:
  MathParser(ValueView tokens, std::vector<MathInstruction>& output)
      : tokens_(tokens), output_(output) {}

  bool done() {
    skipSpace();
    return position_ == tokens_.size();
  }

  bool expression(unsigned depth) {
    if (!product(depth)) return false;
    for (;;) {
      const bool before = skipSpace();
      if (position_ == tokens_.size()) return true;
      const auto& token = tokens_[position_];
      if (token.kind != Kind::Delim || (token.text != "+" && token.text != "-")) return true;
      ++position_;
      if (!before || !skipSpace() || !product(depth)) return false;
      output_.push_back({token.text == "+" ? MathOp::Add : MathOp::Subtract});
    }
  }

 private:
  bool skipSpace() {
    const size_t start = position_;
    while (position_ < tokens_.size() && tokens_[position_].kind == Kind::Whitespace)
      ++position_;
    return position_ != start;
  }

  bool consume(Kind kind) {
    skipSpace();
    if (position_ == tokens_.size() || tokens_[position_].kind != kind) return false;
    ++position_;
    return true;
  }

  bool product(unsigned depth) {
    if (!primary(depth)) return false;
    for (;;) {
      const size_t end = position_;
      skipSpace();
      if (position_ == tokens_.size()) return true;
      const auto& token = tokens_[position_];
      if (token.kind != Kind::Delim || (token.text != "*" && token.text != "/")) {
        position_ = end;
        return true;
      }
      ++position_;
      if (!primary(depth)) return false;
      output_.push_back({token.text == "*" ? MathOp::Multiply : MathOp::Divide});
    }
  }

  bool primary(unsigned depth) {
    if (depth > 64 || done()) return false;
    const auto& token = tokens_[position_++];
    switch (token.kind) {
      case Kind::Number:
      case Kind::Percentage:
      case Kind::Dimension:
        if (const auto instruction = literalInstruction(token)) {
          output_.push_back(*instruction);
          return true;
        }
        return false;
      case Kind::Ident:
        if (depth) {
          constexpr double infinity = std::numeric_limits<double>::infinity();
          constexpr std::pair<std::string_view, double> constants[] = {
            {"pi", std::numbers::pi}, {"e", std::numbers::e},
            {"infinity", infinity}, {"-infinity", -infinity},
            {"nan", std::numeric_limits<double>::quiet_NaN()},
          };
          for (const auto& [name, value] : constants)
            if (cssEqual(name, token.text)) {
              output_.push_back({MathOp::Literal, MathUnit::Number, value});
              return true;
            }
        }
        return false;
      case Kind::OpenParen:
        return depth && expression(depth + 1) && consume(Kind::CloseParen);
      case Kind::Function:
        return function(token.text, depth + 1);
      default:
        return false;
    }
  }

  bool arguments(unsigned depth, size_t count) {
    for (size_t i = 0; i < count; ++i)
      if ((i && !consume(Kind::Comma)) || !expression(depth)) return false;
    return consume(Kind::CloseParen);
  }

  bool function(std::string_view name, unsigned depth) {
    using enum MathOp;
    if (cssEqual(name, "calc")) return expression(depth) && consume(Kind::CloseParen);
    constexpr std::pair<std::string_view, MathOp> unary[] = {
      {"sign", Sign}, {"abs", Abs}, {"sin", Sin}, {"cos", Cos}, {"tan", Tan}, {"asin", Asin},
      {"acos", Acos}, {"atan", Atan}, {"sqrt", Sqrt}, {"exp", Exp},
    };
    constexpr std::pair<std::string_view, MathOp> binary[] = {
      {"mod", Mod}, {"rem", Rem}, {"atan2", Atan2}, {"pow", Pow},
    };
    for (const auto& [spelling, op] : unary)
      if (cssEqual(name, spelling)) return emit(arguments(depth, 1), op);
    for (const auto& [spelling, op] : binary)
      if (cssEqual(name, spelling)) return emit(arguments(depth, 2), op);
    if (cssEqual(name, "clamp")) return emit(arguments(depth, 3), Clamp);
    if (cssEqual(name, "log")) {
      if (!expression(depth)) return false;
      if (!consume(Kind::Comma)) output_.push_back({Literal, MathUnit::Number, std::numbers::e});
      else if (!expression(depth)) return false;
      return emit(consume(Kind::CloseParen), Log);
    }
    if (cssEqual(name, "round")) {
      MathOp op = RoundNearest;
      skipSpace();
      if (position_ < tokens_.size() && tokens_[position_].kind == Kind::Ident) {
        constexpr std::pair<std::string_view, MathOp> strategies[] = {
          {"nearest", RoundNearest}, {"up", RoundUp}, {"down", RoundDown}, {"to-zero", RoundToZero},
        };
        for (const auto& [spelling, strategy] : strategies)
          if (cssEqual(tokens_[position_].text, spelling)) {
            op = strategy;
            ++position_;
            if (!consume(Kind::Comma)) return false;
            break;
          }
      }
      if (!expression(depth)) return false;
      // a bare number rounds to an integer; any other type needs its step
      if (!consume(Kind::Comma)) output_.push_back({Literal, MathUnit::Number, 1});
      else if (!expression(depth)) return false;
      return emit(consume(Kind::CloseParen), op);
    }
    const bool minimum = cssEqual(name, "min");
    const bool hypot = cssEqual(name, "hypot");
    if (!minimum && !hypot && !cssEqual(name, "max")) return false;
    if (!expression(depth)) return false;
    if (hypot) output_.push_back({Abs});
    while (consume(Kind::Comma)) {
      if (!expression(depth)) return false;
      output_.push_back({minimum ? Minimum : hypot ? Hypot : Maximum});
    }
    return consume(Kind::CloseParen);
  }

  bool emit(bool parsed, MathOp op) {
    if (parsed) output_.push_back({op});
    return parsed;
  }

  ValueView tokens_;
  std::vector<MathInstruction>& output_;
  size_t position_ = 0;
};

std::optional<Quantity> literal(const MathInstruction& instruction, const LengthContext& context,
                                uint32_t& dependencies, std::optional<double> percentBasis) {
  const double n = instruction.value;
  const auto point = [n](double scale) -> Quantity { return {n * scale, QuantityKind::Point}; };
  const auto angle = [n](double scale) -> Quantity { return {n * scale, QuantityKind::Angle}; };
  const auto viewport = [&](bool width) {
    dependencies |= width ? ViewportWidth : ViewportHeight;
    return width ? context.viewportWidth : context.viewportHeight;
  };
  const auto container = [&](ContainerAxis axis) {
    const bool width = axis == ContainerAxis::Width || axis == ContainerAxis::Inline;
    dependencies |= width ? ContainerWidth : ContainerHeight;
    const auto size = context.containerSize ? context.containerSize(axis) :
      width ? context.containerWidth : context.containerHeight;
    return size ? size : viewport(width);
  };

  using enum MathUnit;
  switch (instruction.unit) {
    case Number: return Quantity{n, QuantityKind::Number};
    case Percent:
      if (percentBasis) return point(*percentBasis / 100);
      return Quantity{n, QuantityKind::Percent};
    case Px: return point(1);
    case Em: return point(context.fontSize);
    case Rem:
      dependencies |= RootFont;
      return point(context.rootFontSize);
    case Ch:
      dependencies |= FontMetrics;
      return point(context.zeroAdvance.value_or(context.fontSize * 0.5));
    case Ex:
      dependencies |= FontMetrics;
      return point(context.xHeight.value_or(context.fontSize * 0.5));
    case AnchorSize:
      if (context.anchorSize)
        if (auto size = context.anchorSize(static_cast<size_t>(n))) return Quantity{*size, QuantityKind::Point};
      return {};
    case Rlh:
      dependencies |= RootFont;
      return point(context.rootLineHeight);
    case Lh:
      if (context.lineHeight) return point(*context.lineHeight);
      if (!context.normalLineHeight) return {};
      dependencies |= FontMetrics;
      return point(context.normalLineHeight());
    case Vw: case Vh:
      if (auto size = viewport(instruction.unit == Vw)) return point(*size / 100);
      return {};
    case Cqw: case Cqh: case Cqi: case Cqb: {
      const auto axis = instruction.unit == Cqw ? ContainerAxis::Width :
        instruction.unit == Cqh ? ContainerAxis::Height :
        instruction.unit == Cqi ? ContainerAxis::Inline : ContainerAxis::Block;
      if (auto size = container(axis)) return point(*size / 100);
      return {};
    }
    case Vmin: case Vmax: case Cqmin: case Cqmax: {
      const bool query = instruction.unit == Cqmin || instruction.unit == Cqmax;
      const auto w = query ? container(ContainerAxis::Inline) : viewport(true);
      const auto h = query ? container(ContainerAxis::Block) : viewport(false);
      if (!w || !h) return {};
      const bool min = instruction.unit == Vmin || instruction.unit == Cqmin;
      return point((min ? std::min(*w, *h) : std::max(*w, *h)) / 100);
    }
    case Deg: return angle(1);
    case Grad: return angle(0.9);
    case Rad: return angle(180 / std::numbers::pi);
    case Turn: return angle(360);
    case In: return point(96);
    case Cm: return point(96 / 2.54);
    case Mm: return point(96 / 25.4);
    case Q: return point(96 / 101.6);
    case Pt: return point(96 / 72.0);
    case Pc: return point(16);
  }
  return {};
}

}  // namespace

std::optional<MathValue> parseMath(ValueView value) {
  value = trimValue(value);
  if (value.empty()) return {};
  if (value.front().kind != Kind::Function) {
    if (value.size() == 1)
      if (const auto literal = literalInstruction(value.front())) return MathValue{*literal};
    return {};
  }
  std::vector<MathInstruction> instructions;
  MathParser parser(value, instructions);
  if (!parser.expression(0) || !parser.done()) return {};
  return MathValue{std::move(instructions)};
}

bool normalizeLengthMath(MathValue& value, const LengthContext& context, uint32_t& dependencies) {
  bool deferred = false;
  for (auto& instruction : value.instructions()) {
    if (instruction.op != MathOp::Literal) continue;
    if (instruction.unit == MathUnit::Percent || instruction.unit == MathUnit::AnchorSize) {
      deferred = true;
      continue;
    }
    const auto result = literal(instruction, context, dependencies, {});
    if (!result || !std::isfinite(result->value)) return false;
    instruction.value = result->value;
    instruction.unit = result->kind == QuantityKind::Point ? MathUnit::Px :
        result->kind == QuantityKind::Angle ? MathUnit::Deg : MathUnit::Number;
  }
  if (!deferred) return false;
  const auto result = evaluateMath(value, context, dependencies, 100);
  return result && result->kind == QuantityKind::Point;
}

std::optional<Quantity> evaluateMath(const MathValue& value, const LengthContext& context,
                                     uint32_t& dependencies, std::optional<double> percentBasis) {
  const auto instructions = value.instructions();
  if (instructions.size() == 1)
    return literal(instructions.front(), context, dependencies, percentBasis);
  std::array<Quantity, 16> inlineStack;
  std::vector<Quantity> overflow;
  if (instructions.size() > inlineStack.size()) overflow.resize(instructions.size());
  Quantity* stack = overflow.empty() ? inlineStack.data() : overflow.data();
  size_t size = 0;
  for (const auto& instruction : instructions) {
    if (instruction.op == MathOp::Literal) {
      auto resolved = literal(instruction, context, dependencies, percentBasis);
      if (!resolved) return {};
      stack[size++] = *resolved;
      continue;
    }
    const auto right = stack[--size];
    constexpr double nan = std::numeric_limits<double>::quiet_NaN();
    constexpr double infinity = std::numeric_limits<double>::infinity();
    if (instruction.op == MathOp::Sign || instruction.op == MathOp::Abs ||
        instruction.op >= MathOp::Sin) {
      constexpr double radians = std::numbers::pi / 180;
      const double x = right.kind == QuantityKind::Angle ? right.value * radians : right.value;
      Quantity result{nan, QuantityKind::Number};
      switch (instruction.op) {
        case MathOp::Sign: result.value = std::isnan(x) || x == 0 ? x : x > 0 ? 1 : -1; break;
        case MathOp::Abs: result = {std::fabs(right.value), right.kind}; break;
        case MathOp::Sin: result.value = std::sin(x); break;
        case MathOp::Cos: result.value = std::cos(x); break;
        case MathOp::Tan: result.value = std::tan(x); break;
        default: {
          if (right.kind != QuantityKind::Number) return {};
          switch (instruction.op) {
            case MathOp::Asin: result = {std::asin(x) / radians, QuantityKind::Angle}; break;
            case MathOp::Acos: result = {std::acos(x) / radians, QuantityKind::Angle}; break;
            case MathOp::Atan: result = {std::atan(x) / radians, QuantityKind::Angle}; break;
            case MathOp::Sqrt: result.value = std::sqrt(x); break;
            default: result.value = std::exp(x); break;
          }
        }
      }
      if (instruction.op >= MathOp::Sin && instruction.op <= MathOp::Tan &&
          right.kind != QuantityKind::Number && right.kind != QuantityKind::Angle) return {};
      stack[size++] = result;
      continue;
    }
    auto& left = stack[size - 1];
    if (instruction.op == MathOp::Multiply) {
      if (left.kind != QuantityKind::Number && right.kind != QuantityKind::Number) return {};
      left = {left.value * right.value, right.kind == QuantityKind::Number ? left.kind : right.kind};
      continue;
    }
    if (instruction.op == MathOp::Divide) {
      if (right.kind != QuantityKind::Number) {
        if (left.kind != right.kind) return {};
        left.kind = QuantityKind::Number;
      }
      left.value /= right.value;
      continue;
    }
    if (left.kind != right.kind) return {};
    const double a = left.value, b = right.value;
    switch (instruction.op) {
      case MathOp::Add: left.value = a + b; break;
      case MathOp::Subtract: left.value = a - b; break;
      case MathOp::Minimum: left.value = std::isnan(a) || std::isnan(b) ? nan : std::min(a, b); break;
      case MathOp::Maximum: left.value = std::isnan(a) || std::isnan(b) ? nan : std::max(a, b); break;
      case MathOp::Clamp: {
        const auto middle = stack[--size];
        auto& low = stack[size - 1];
        if (low.kind != middle.kind) return {};
        low.value = std::isnan(low.value) || std::isnan(middle.value) || std::isnan(b) ? nan :
          std::max(low.value, std::min(middle.value, b));
        break;
      }
      case MathOp::RoundNearest:
      case MathOp::RoundUp:
      case MathOp::RoundDown:
      case MathOp::RoundToZero: {
        const bool up = instruction.op == MathOp::RoundUp, down = instruction.op == MathOp::RoundDown;
        if (b == 0 || (std::isinf(a) && std::isinf(b))) left.value = nan;
        else if (std::isinf(a) || std::isnan(a) || std::isnan(b)) left.value = std::isnan(b) ? nan : a;
        else if (std::isinf(b))
          left.value = up && a > 0 ? infinity : down && a < 0 ? -infinity : std::copysign(0.0, a);
        else {
          const double steps = a / b;
          // halfway between two steps rounds toward positive infinity
          const double whole = up ? std::ceil(steps) : down ? std::floor(steps) :
            instruction.op == MathOp::RoundToZero ? std::trunc(steps) : std::floor(steps + 0.5);
          left.value = whole == 0 ? std::copysign(0.0, a) : whole * b;
        }
        break;
      }
      case MathOp::Mod:
      case MathOp::Rem:
        if (b == 0 || std::isinf(a)) left.value = nan;
        else if (std::isinf(b))
          left.value = instruction.op == MathOp::Mod && a != 0 && (a < 0) != (b < 0) ? nan : a;
        else
          left.value = instruction.op == MathOp::Rem ? std::fmod(a, b) : a - b * std::floor(a / b);
        break;
      case MathOp::Hypot: left.value = std::hypot(a, b); break;
      case MathOp::Atan2: left = {std::atan2(a, b) * 180 / std::numbers::pi, QuantityKind::Angle}; break;
      case MathOp::Pow:
      case MathOp::Log:
        if (left.kind != QuantityKind::Number) return {};
        left.value = instruction.op == MathOp::Pow ? std::pow(a, b) : std::log(a) / std::log(b);
        break;
      default: return {};
    }
  }
  if (size != 1) return {};
  // a top-level NaN censors to zero
  if (std::isnan(stack[0].value)) stack[0].value = 0;
  if (stack[0].kind == QuantityKind::Point || stack[0].kind == QuantityKind::Percent)
    stack[0].value = std::clamp(stack[0].value, -33554431.0, 33554431.0);
  return stack[0];
}

}  // namespace peach::css

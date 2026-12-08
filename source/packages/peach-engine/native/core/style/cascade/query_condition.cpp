#include "query_condition.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace peach::css {
namespace {

using Feature = QueryFeature;
using Result = QueryResult;

QueryInputs sizeInputs(uint8_t axes, bool container) {
  if (!container) {
    return ((axes & QueryWidth) ? QueryInput::width : 0) |
      ((axes & QueryHeight) ? QueryInput::height : 0);
  }
  const auto physical = (axes & (QueryInline | QueryBlock))
    ? QueryWidth | QueryHeight : axes;
  return ((physical & QueryWidth) ? QueryInput::containerWidth : 0) |
    ((physical & QueryHeight) ? QueryInput::containerHeight : 0) |
    ((axes & (QueryInline | QueryBlock)) ? QueryInput::containerWritingMode : 0);
}

uint8_t featureAxes(Feature feature) {
  switch (feature) {
    case Feature::Width: return QueryWidth;
    case Feature::Height: return QueryHeight;
    case Feature::InlineSize: return QueryInline;
    case Feature::BlockSize: return QueryBlock;
    case Feature::AspectRatio:
    case Feature::Orientation: return QueryWidth | QueryHeight;
    default: return 0;
  }
}

QueryInputs featureInputs(Feature feature) {
  switch (feature) {
    case Feature::Resolution: return QueryInput::resolution;
    case Feature::ColorScheme: return QueryInput::scheme;
    case Feature::ReducedMotion: return QueryInput::motion;
    case Feature::Hover: return QueryInput::hover;
    case Feature::Pointer: return QueryInput::pointer;
    case Feature::AnyHover: return QueryInput::anyHover;
    case Feature::AnyPointer: return QueryInput::anyPointer;
    case Feature::Contrast: return QueryInput::contrast;
    default: return 0;
  }
}

Result truth(bool value) { return value ? Result::True : Result::False; }

Result compare(double actual, QueryComparison comparison, double expected) {
  switch (comparison) {
    case QueryComparison::Boolean: return truth(actual != 0);
    case QueryComparison::Equal: return truth(actual == expected);
    case QueryComparison::Less: return truth(actual < expected);
    case QueryComparison::LessEqual: return truth(actual <= expected);
    case QueryComparison::Greater: return truth(actual > expected);
    case QueryComparison::GreaterEqual: return truth(actual >= expected);
  }
  return Result::Unknown;
}

Result readFeature(const QueryInstruction& instruction, QueryDomain domain,
                   const QueryEnvironment& environment, const QueryContainer* container,
                   QueryStyle style) {
  const auto [feature, comparison, unit, atom, value] = instruction;
  switch (feature) {
    case Feature::Unknown: return Result::Unknown;
    case Feature::False: return Result::False;
    case Feature::True: return Result::True;
    case Feature::Style: {
      if (comparison == QueryComparison::Boolean)
        return style.propertySet ? truth(style.propertySet(style.data, atom)) : Result::Unknown;
      if (!style.property || !style.atomText) return Result::Unknown;
      const auto actual = style.property(style.data, atom);
      if (!actual) return Result::False;
      const auto start = actual->find_first_not_of(" \t\n\r\f");
      const auto end = actual->find_last_not_of(" \t\n\r\f");
      const auto trimmed = start == actual->npos ? std::string_view{} : actual->substr(start, end - start + 1);
      return truth(trimmed == style.atomText(style.data, static_cast<uint32_t>(value)));
    }
    case Feature::Resolution: return compare(environment.resolution, comparison, value);
    case Feature::ColorScheme:
      return comparison == QueryComparison::Boolean ? Result::True : truth(environment.dark == value);
    case Feature::ReducedMotion: return compare(environment.reducedMotion, comparison, value);
    case Feature::Hover: return compare(environment.hover, comparison, value);
    case Feature::Pointer: return compare(static_cast<uint8_t>(environment.pointer), comparison, value);
    case Feature::AnyHover: return compare(environment.anyHover, comparison, value);
    case Feature::AnyPointer:
      if (comparison == QueryComparison::Boolean) return truth(environment.anyPointer != 0);
      if (value == 0) return truth(environment.anyPointer == 0);
      return truth(environment.anyPointer & (1u << static_cast<uint8_t>(value)));
    case Feature::Contrast: return compare(static_cast<uint8_t>(environment.contrast), comparison, value);
    default: break;
  }

  const bool local = domain == QueryDomain::Container;
  const auto size = local ? (container ? container->content : std::nullopt) : environment.viewport;
  if (!size) return Result::Unknown;
  const bool vertical = local && container->vertical;
  const auto [width, height] = *size;
  const auto limit = unit == QueryUnit::Number ? value : value *
    (local ? (unit == QueryUnit::Em ? container->font : environment.rootFont) : 16);
  switch (feature) {
    case Feature::Width: return compare(width, comparison, limit);
    case Feature::Height: return compare(height, comparison, limit);
    case Feature::InlineSize: return compare(vertical ? height : width, comparison, limit);
    case Feature::BlockSize: return compare(vertical ? width : height, comparison, limit);
    case Feature::AspectRatio:
      if (comparison == QueryComparison::Boolean) return truth(width != 0 && height != 0);
      return compare(width, comparison, height * limit);
    case Feature::Orientation:
      return comparison == QueryComparison::Boolean ? Result::True : truth((width <= height) == value);
    default: return Result::Unknown;
  }
}

}

std::optional<QueryProgram> makeQueryProgram(QueryDomain domain, std::vector<QueryInstruction> code) {
  QueryProgram program{.code = std::move(code), .domain = domain};
  size_t depth = 0;
  for (const auto& instruction : program.code) {
    const auto [feature, comparison, unit, atom, value] = instruction;
    if (feature > Feature::Style || comparison > QueryComparison::GreaterEqual ||
        unit > QueryUnit::Rem || !std::isfinite(value)) return std::nullopt;
    switch (feature) {
      case Feature::Not:
        if (depth == 0) return std::nullopt;
        continue;
      case Feature::And:
      case Feature::Or:
        if (depth < 2) return std::nullopt;
        --depth;
        continue;
      default:
        break;
    }
    const bool local = domain == QueryDomain::Container;
    const auto axes = featureAxes(feature);
    const auto inputs = featureInputs(feature);
    if ((local && inputs) || (!local && (axes & (QueryInline | QueryBlock))) ||
        (feature == Feature::Style && domain == QueryDomain::Media)) return std::nullopt;
    if ((feature == Feature::AnyPointer && (value < 0 || value > 2)) ||
        (feature == Feature::Style && (atom == 0 || value < 0 || value > UINT32_MAX ||
         std::trunc(value) != value))) return std::nullopt;
    program.stackSize = std::max(program.stackSize, ++depth);
    program.axes |= local ? axes : 0;
    program.inputs |= sizeInputs(axes, local) | inputs;
    if (local && unit == QueryUnit::Em) program.inputs |= QueryInput::containerFont;
    if (local && unit == QueryUnit::Rem) program.inputs |= QueryInput::rootFont;
  }
  if (depth != 1) return std::nullopt;
  return program;
}

QueryResult evaluateQuery(const QueryProgram& program, const QueryEnvironment& environment,
                          const QueryContainer* container, QueryStyle style) {
  std::array<Result, 16> local{};
  std::vector<Result> overflow;
  auto* stack = local.data();
  if (program.stackSize > local.size()) {
    overflow.resize(program.stackSize);
    stack = overflow.data();
  }
  size_t top = 0;
  for (const auto& instruction : program.code) {
    switch (instruction.feature) {
      case Feature::Not: {
        auto& operand = stack[top - 1];
        if (operand != Result::Unknown) operand = truth(operand == Result::False);
        break;
      }
      case Feature::And:
      case Feature::Or: {
        const auto right = stack[--top];
        auto& left = stack[top - 1];
        const auto decisive = truth(instruction.feature == Feature::Or);
        if (left == decisive || right == decisive) left = decisive;
        else if (right == Result::Unknown) left = Result::Unknown;
        break;
      }
      default:
        stack[top++] = readFeature(instruction, program.domain, environment, container, style);
        break;
    }
  }
  return stack[0];
}

QueryResult evaluateMediaFeature(const QueryInstruction& instruction, const QueryEnvironment& environment,
                                 QueryInputs& reads) {
  reads |= sizeInputs(featureAxes(instruction.feature), false) | featureInputs(instruction.feature);
  return readFeature(instruction, QueryDomain::Media, environment, nullptr, {});
}

QueryInputs changedQueryInputs(const QueryEnvironment& a, const QueryEnvironment& b) {
  return ((a.viewport.has_value() != b.viewport.has_value()) ? QueryInput::width | QueryInput::height :
    (a.viewport ? ((a.viewport->width != b.viewport->width) ? QueryInput::width : 0) |
                 ((a.viewport->height != b.viewport->height) ? QueryInput::height : 0) : 0)) |
    (a.rootFont != b.rootFont || a.rootLineHeight != b.rootLineHeight ||
     a.rootFontUsesPlatform != b.rootFontUsesPlatform ? QueryInput::rootFont : 0) |
    (a.resolution != b.resolution ? QueryInput::resolution : 0) |
    (a.dark != b.dark ? QueryInput::scheme : 0) |
    (a.reducedMotion != b.reducedMotion ? QueryInput::motion : 0) |
    (a.hover != b.hover ? QueryInput::hover : 0) |
    (a.pointer != b.pointer ? QueryInput::pointer : 0) |
    (a.anyHover != b.anyHover ? QueryInput::anyHover : 0) |
    (a.anyPointer != b.anyPointer ? QueryInput::anyPointer : 0) |
    (a.contrast != b.contrast ? QueryInput::contrast : 0) |
    (a.colorTraits != b.colorTraits ? QueryInput::platformPalette : 0) |
    (a.safeArea != b.safeArea || a.keyboard != b.keyboard || a.titlebar != b.titlebar ? QueryInput::environment : 0) |
    (a.textSize != b.textSize || a.platformFont != b.platformFont || a.scaleFont != b.scaleFont
      ? QueryInput::platformText : 0);
}

QueryInputs changedQueryInputs(const QueryContainer& a, const QueryContainer& b) {
  return ((a.content.has_value() != b.content.has_value()) ? QueryInput::containerWidth | QueryInput::containerHeight :
    (a.content ? ((a.content->width != b.content->width) ? QueryInput::containerWidth : 0) |
                ((a.content->height != b.content->height) ? QueryInput::containerHeight : 0) : 0)) |
    (a.font != b.font ? QueryInput::containerFont : 0) |
    (a.vertical != b.vertical ? QueryInput::containerWritingMode : 0);
}

uint8_t physicalQueryAxes(uint8_t axes, bool vertical) {
  return (axes & (QueryWidth | QueryHeight)) |
    ((axes & QueryInline) ? (vertical ? QueryHeight : QueryWidth) : 0) |
    ((axes & QueryBlock) ? (vertical ? QueryWidth : QueryHeight) : 0);
}

}

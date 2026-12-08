#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace peach::css {

using QueryInputs = uint32_t;

namespace QueryInput {
inline constexpr QueryInputs width = 1u << 0;
inline constexpr QueryInputs height = 1u << 1;
inline constexpr QueryInputs resolution = 1u << 2;
inline constexpr QueryInputs scheme = 1u << 3;
inline constexpr QueryInputs motion = 1u << 4;
inline constexpr QueryInputs hover = 1u << 5;
inline constexpr QueryInputs pointer = 1u << 6;
inline constexpr QueryInputs anyHover = 1u << 7;
inline constexpr QueryInputs anyPointer = 1u << 8;
inline constexpr QueryInputs contrast = 1u << 9;
inline constexpr QueryInputs rootFont = 1u << 10;
inline constexpr QueryInputs containerWidth = 1u << 11;
inline constexpr QueryInputs containerHeight = 1u << 12;
inline constexpr QueryInputs containerFont = 1u << 13;
inline constexpr QueryInputs containerWritingMode = 1u << 14;
inline constexpr QueryInputs platformPalette = 1u << 15;
inline constexpr QueryInputs environment = 1u << 16;
inline constexpr QueryInputs platformText = 1u << 17;
inline constexpr QueryInputs global = ((rootFont << 1) - 1) | platformPalette | environment | platformText;
inline constexpr size_t globalSlots = 18;
}

enum class QueryFeature : uint8_t {
  Unknown, False, True, Not, And, Or,
  Width, Height, InlineSize, BlockSize, AspectRatio, Orientation, Resolution,
  ColorScheme, ReducedMotion, Hover, Pointer, AnyHover, AnyPointer, Contrast, Style,
};
enum class QueryComparison : uint8_t { Boolean, Equal, Less, LessEqual, Greater, GreaterEqual };
enum class QueryUnit : uint8_t { Number, Em, Rem };
enum class QueryDomain : uint8_t { Media, Container };
enum class QueryResult : uint8_t { Unknown, False, True };

enum QueryAxis : uint8_t {
  QueryWidth = 1u << 0,
  QueryHeight = 1u << 1,
  QueryInline = 1u << 2,
  QueryBlock = 1u << 3,
};

struct QueryInstruction {
  QueryFeature feature;
  QueryComparison comparison;
  QueryUnit unit;
  uint32_t atom;
  double value;
};

struct QueryProgram {
  std::vector<QueryInstruction> code;
  QueryInputs inputs = 0;
  uint8_t axes = 0;
  QueryDomain domain;
  size_t stackSize = 0;
};

struct QuerySize {
  double width;
  double height;
  bool operator==(const QuerySize&) const = default;
};

enum class QueryPointer : uint8_t { None, Coarse, Fine };
enum class QueryContrast : uint8_t { None, More, Less, Custom };

using ScaleFont = double (*)(double size, uint32_t textSize);

struct QueryEnvironment {
  std::optional<QuerySize> viewport;
  double resolution = 1;
  double rootFont = 16;
  double rootLineHeight = 19.2;
  bool dark = false;
  bool reducedMotion = false;
  bool hover = false;
  bool anyHover = false;
  QueryPointer pointer = QueryPointer::None;
  uint8_t anyPointer = 0;
  QueryContrast contrast = QueryContrast::None;
  uint32_t colorTraits = 0;
  std::array<double, 4> safeArea{};
  // keyboard env() values are top, right, bottom, left, width and height.
  std::array<double, 6> keyboard{};
  // the window controls overlay's titlebar area as x, y, width and height
  std::array<double, 4> titlebar{};
  // the platform text size the -apple-system-* font keywords follow, and their resolver: it
  // writes a keyword's size and weight and returns zero for a keyword it does not know
  uint32_t textSize = 0;
  uint32_t (*platformFont)(const char*, size_t, uint32_t textSize, double sizeWeight[2]) = nullptr;
  ScaleFont scaleFont = nullptr;
  bool rootFontUsesPlatform = false;
};

struct QueryContainer {
  std::optional<QuerySize> content;
  double font = 16;
  bool vertical = false;
};

// the returned view is valid for the evaluation; absence differs from an empty value
struct QueryStyle {
  const void* data = nullptr;
  std::optional<std::string_view> (*property)(const void*, uint32_t) = nullptr;
  std::string_view (*atomText)(const void*, uint32_t) = nullptr;
  bool (*propertySet)(const void*, uint32_t) = nullptr;
};

std::optional<QueryProgram> makeQueryProgram(QueryDomain, std::vector<QueryInstruction>);
QueryResult evaluateQuery(const QueryProgram&, const QueryEnvironment&,
                          const QueryContainer* = nullptr, QueryStyle = {});
QueryResult evaluateMediaFeature(const QueryInstruction&, const QueryEnvironment&, QueryInputs&);
QueryInputs changedQueryInputs(const QueryEnvironment&, const QueryEnvironment&);
QueryInputs changedQueryInputs(const QueryContainer&, const QueryContainer&);
uint8_t physicalQueryAxes(uint8_t axes, bool vertical);

}

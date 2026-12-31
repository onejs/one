#pragma once

#include "block_layout.h"

#include <array>
#include <functional>
#include <memory>
#include <string>
#include <string_view>

namespace peach_layout_style { struct Authored; }

namespace peach_grid {

constexpr uint8_t kDisplayGrid = 7, kDisplayInlineGrid = 8;

enum Axis : uint8_t { kColumn, kRow };

inline double sizeFromAspectRatio(const peach_block::Style& box, Axis axis, double crossSize,
                                  double crossEdges, double edges) {
  const double size = crossSize - (box.contentBox ? crossEdges : 0);
  return (axis == kColumn ? size * box.aspectRatio : size / box.aspectRatio) + (box.contentBox ? edges : 0);
}

enum class BreadthKind : uint8_t {
  Point, Percent, Auto, MinContent, MaxContent, Fraction, FitContent, FitContentPercent,
};
enum class Alignment : uint8_t {
  Auto, Normal, Start, End, Center, Stretch, Between, Around, Evenly, Left, Right,
  SelfStart, SelfEnd, FirstBaseline, LastBaseline,
};

constexpr uint8_t kSafeAlignment = 0x80;
constexpr uint8_t kUnsafeAlignment = 0x40;

struct Breadth {
  BreadthKind kind = BreadthKind::Auto;
  double value = 0;
  double offset = 0;
  // min(), max() and clamp() over a percentage
  std::shared_ptr<const std::function<double(double)>> calculation;

  double resolve(double available) const {
    if (calculation) return (*calculation)(available);
    return kind == BreadthKind::Point ? value : value * available + offset;
  }
};

struct Track {
  Breadth min, max;
};

struct NamedLine {
  int index;
  std::string name;
  int oppositeAreaEdge = -1;
};

struct TrackList {
  std::vector<Track> tracks;
  std::vector<NamedLine> names;
  std::vector<NamedLine> repeatNames;
  int repeatStart = 0;
  int repeatTracks = 0;
  int subgridLines = 0;
  bool autoFit = false;
  bool subgrid = false;
};

struct Line {
  std::string name;
  int number = 0;
  bool span = false;
};

struct Placement {
  Line start, end;
};

struct Area {
  std::string name;
  std::array<int, 2> start, end;
};

struct Areas {
  std::vector<Area> names;
  std::array<int, 2> tracks{};
};

struct Style {
  std::array<TrackList, 2> explicitTracks;
  std::array<std::vector<Track>, 2> implicitTracks;
  Areas areas;
  std::array<peach_block::Length, 2> gap;
  std::array<Alignment, 2> content{};
  std::array<Alignment, 2> items{};
  Axis flow = kRow;
  bool dense = false;
};

struct ItemStyle {
  std::array<Placement, 2> placement;
  std::array<Alignment, 2> align{};
  int order = 0;
};

struct StyleRecords {
  const Style* container = nullptr;
  const ItemStyle* item = nullptr;
};

enum class Field : uint8_t {
  TemplateColumns, TemplateRows, TemplateAreas, AutoColumns, AutoRows, AutoFlow,
  ColumnStart, ColumnEnd, RowStart, RowEnd, JustifyItems, JustifySelf, Order, None,
};

Field styleField(uint32_t field);
bool validStyle(Field field, uint32_t unit, double value);
bool writeStyle(int32_t slot, Field field, uint32_t unit, double number, std::string_view text);
bool updateCommonStyle(int32_t slot, const peach_layout_style::Authored& authored);
void retireStyle(int32_t slot);
StyleRecords styles(int32_t slot);

enum class SizeKind : uint8_t { Exact, FitContent, MinContent, MaxContent };
struct AxisSize {
  SizeKind kind;
  double value = 0;
};
using Request = std::array<AxisSize, 2>;

struct RepeatSize {
  double value = NAN;
  bool minimum = false;
};

struct RowLimits {
  double min = 0;
  double max = INFINITY;
};

struct BaselineOffset {
  int32_t slot;
  double shift;
};

struct InheritedTracks {
  struct Axis {
    int span = 0;
    double gap = 0;
    std::vector<NamedLine> names;
    std::vector<std::array<double, 2>> bounds;
    const std::vector<BaselineOffset>* baselineOffsets = nullptr;
  };
  std::array<Axis, 2> axes;
};

class Tree {
 public:
  virtual ~Tree() = default;
  virtual int32_t childCount(int32_t slot) = 0;
  virtual int32_t child(int32_t slot, int32_t index) = 0;
  virtual const peach_block::Style& box(int32_t slot) = 0;
  virtual const Style* container(int32_t slot) = 0;
  virtual const ItemStyle& item(int32_t slot) = 0;
  virtual bool rightToLeft(int32_t slot) = 0;
  virtual void clearFrame(int32_t slot) = 0;
  virtual bool anonymousText(int32_t container, const std::vector<int32_t>& runs) = 0;
  // exact sizes are border-box constraints; the containing block resolves percentages
  virtual peach_block::Size measure(int32_t slot, Request request, peach_block::Size containing,
                                   const InheritedTracks* inherited = nullptr, bool widthOnly = false) = 0;
  virtual bool sameIntrinsicWidths(int32_t slot) = 0;
  // the border box width that min-content or max-content gives a box, whatever its own width and limits
  virtual double contentWidth(int32_t slot, peach_block::Size containing, peach_block::Unit keyword) = 0;
  virtual double firstBaseline(int32_t slot, Request request, peach_block::Size containing,
                              const InheritedTracks* inherited) = 0;
  virtual void place(int32_t slot, Request request, peach_block::Size containing, double x, double y,
                     const InheritedTracks* inherited = nullptr) = 0;
};

peach_block::Size layout(Tree& tree, int32_t root, const Style& style, Request request,
                         const double inset[4], bool placing, const InheritedTracks* inherited = nullptr,
                         const std::array<RepeatSize, 2>& repeatSizes = {}, double* firstBaseline = nullptr,
                         RowLimits rowLimits = {}, bool widthOnly = false);

}  // namespace peach_grid

#ifndef PEACH_PAINT_SVG_HIT_H_
#define PEACH_PAINT_SVG_HIT_H_

#include <string>

// what the hit walk asks of react-native-svg geometry (svg_paint.cpp)
namespace peach_svg {

// whether an svg shape holds a point of the hit walk, given its svg view's origin
bool hitContains(int slot, double x, double y, double originX, double originY);

// whether a contentShape path's fill, under svg's parser and nonzero winding
// rule, holds a point in its box
bool shapeContains(int slot, const std::string& path, double x, double y);

}  // namespace peach_svg

#endif

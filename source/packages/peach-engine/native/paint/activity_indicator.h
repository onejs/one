#ifndef PEACH_CONTROLLERS_ACTIVITY_INDICATOR_H_
#define PEACH_CONTROLLERS_ACTIVITY_INDICATOR_H_

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

class SkCanvas;
namespace peach_paint { struct PaintValue; }

namespace peach_activity_indicator {

void setPaint(int slot, const peach_paint::PaintValue& style);
void retirePaint(int slot);
bool hasAnyPaint();
bool hasPaint(int slot);
bool activePaintIn(int root);
bool hasAnimatedIn(int root);
bool isAnimated(int slot);
void collectAnimatedUnder(int root, std::vector<int>& out);
void advancePaint(double now, const std::function<void(int)>& repaint);
void drawPaint(int slot, SkCanvas* canvas, double x, double y, double width, double height,
               double now, bool dark);

}  // namespace peach_activity_indicator

namespace peach_clock_hand {

void setHand(int slot, uint8_t kind);
void retireHand(int slot);
bool hasHand(int slot);
bool activeIn(int root);
void collectUnder(int root, std::vector<std::pair<int, uint8_t>>& out);
double angleDegrees(uint8_t kind);

}  // namespace peach_clock_hand

#endif

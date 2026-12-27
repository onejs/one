#ifndef PEACH_CONTROLLERS_TEXT_INPUT_VISUAL_H_
#define PEACH_CONTROLLERS_TEXT_INPUT_VISUAL_H_

#include <array>

namespace peach_text_input {

// the scene carries x, top, height, rgba and blink separately so a local cursor can take over blinking.
using CaretPaint = std::array<double, 8>;

class CaretBlink {
 public:
  void restart(double now, bool pinned, bool resetTicks);
  double step(double now);
  double phase(double now) const;
  double opacity() const { return opacity_; }
  unsigned ticks() const { return ticks_; }

 private:
  void setOpacity(double opacity);
  double epoch_ = -1;
  double opacity_ = 1;
  unsigned ticks_ = 0;
};

struct CaretScroll {
  double x, y;
};

CaretScroll scrollCaret(double x, double top, double height, double textX, double textY,
                        double textHeight, double width, double frameHeight, double left,
                        double right, double insetTop, double bottom, double scrollX,
                        double scrollY);

}  // namespace peach_text_input

#endif

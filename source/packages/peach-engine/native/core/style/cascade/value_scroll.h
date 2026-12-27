#ifndef PEACH_CORE_STYLE_CASCADE_VALUE_SCROLL_H_
#define PEACH_CORE_STYLE_CASCADE_VALUE_SCROLL_H_

#include "value_properties.h"
#include "../../input/scroll_motion.h"

namespace peach::css {

struct ScrollPresentation {
  enum class Overscroll : uint8_t { Auto, Contain, None };
  enum class ScrollbarWidth : uint8_t { Auto, Thin, None };
  std::array<Overscroll, 2> overscroll{};
  ScrollbarWidth scrollbarWidth = ScrollbarWidth::Auto;
  bool overflowAnchor = true;
  input::ScrollTuning tuning;

  bool operator==(const ScrollPresentation&) const = default;
};

bool applyScrollPresentation(ScrollPresentation&, const ScrollPresentation* parent,
                             std::string_view name, ValueView value);

struct ScrollSnap {
  uint8_t axes = 0;
  bool mandatory = false;
  std::array<uint8_t, 2> align{};
  bool stop = false;
  std::array<double, 4> padding{}, paddingFraction{}, margin{};

  bool operator==(const ScrollSnap&) const = default;
  std::array<double, 17> offsets() const;
};

// a touch-action value as input::touch_action bits, nothing when invalid
std::optional<uint8_t> touchAction(ValueView value);

bool applyScrollSnap(std::optional<ScrollSnap>&, const ScrollSnap* parent, std::string_view name,
                     ValueView value, const LengthContext&, uint32_t&, bool rtl, bool inlineNumber);

}  // namespace peach::css

#endif

#pragma once

#include "value_effects.h"

namespace peach::css {

struct AnimationTimeline {
  enum Source : uint8_t { Time, Disabled, Nearest, Root, Self, View } source = Time;
  enum Axis : uint8_t { Block, Inline, X, Y } axis = Block;
  // points and fraction of the scroll extent, or of the scrollport for view() insets
  std::array<std::optional<std::array<double, 2>>, 2> offsets;

  bool operator==(const AnimationTimeline&) const = default;
};

struct StyleAnimation {
  std::string name;
  StyleTiming timing;
  double iterations = 1;
  int direction = 0, fill = 0;
  bool paused = false;
  AnimationTimeline timeline;

  bool operator==(const StyleAnimation&) const = default;
};

bool animationProperty(std::string_view);

class AnimationList {
public:
  bool apply(std::string_view property, ValueView, const LengthContext&, uint32_t& reads);
  void inherit(std::string_view property, const AnimationList* parent);
  std::vector<StyleAnimation> assemble() const;
  std::optional<std::string> computed(std::string_view property) const;

private:
  enum Field { Name, Duration, Delay, Curve, Iterations, Direction, Fill, PlayState, Timeline, Count };
  static bool read(StyleAnimation&, Field, ValueView);
  std::array<std::vector<StyleAnimation>, Count> longhands_;
  std::vector<StyleAnimation> shorthand_;
  std::array<std::vector<std::optional<LengthPair>>, 2> ranges_;
};

std::optional<std::string> computedAnimationProperty(const AnimationList*, std::string_view property);

}  // namespace peach::css

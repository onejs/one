#include "value_animation.h"

#include <algorithm>
#include <bitset>
#include <cmath>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;
constexpr std::string_view properties[] = {
    "animation-name", "animation-duration", "animation-delay", "animation-timing-function",
    "animation-iteration-count", "animation-direction", "animation-fill-mode", "animation-play-state",
    "animation-timeline",
};
constexpr std::string_view directions[]{"normal", "reverse", "alternate", "alternate-reverse"};
constexpr std::string_view fills[]{"none", "backwards", "forwards", "both"};

std::string_view identifier(ValueView value) {
  if (value.size() != 1 || value.data()->kind != Kind::Ident) return {};
  const auto& text = value.data()->text;
  return {text.data(), text.size()};
}

int keywordIndex(std::span<const std::string_view> keywords, std::string_view word) {
  const auto found = std::ranges::find_if(keywords, [word](auto keyword) { return cssEqual(keyword, word); });
  return found == keywords.end() ? -1 : int(found - keywords.begin());
}

std::optional<AnimationTimeline> parseTimeline(ValueView value, const LengthContext& lengths,
                                               uint32_t& reads) {
  AnimationTimeline result;
  const auto word = identifier(value);
  if (cssEqual(word, "auto")) return result;
  if (cssEqual(word, "none")) {
    result.source = AnimationTimeline::Disabled;
    return result;
  }
  if (value.size() < 2 || value.front().kind != Kind::Function || value.back().kind != Kind::CloseParen)
    return {};
  const bool view = cssEqual(value.front().text, "view");
  if (!view && !cssEqual(value.front().text, "scroll")) return {};
  result.source = view ? AnimationTimeline::View : AnimationTimeline::Nearest;
  const auto args = valueTerms(value.subspan(1, value.size() - 2));
  constexpr std::string_view axes[]{"block", "inline", "x", "y"};
  constexpr std::string_view sources[]{"nearest", "root", "self"};
  bool hasAxis = false, hasSource = false, endedInsets = false;
  size_t insets = 0;
  for (const auto& arg : args) {
    const auto term = identifier(arg);
    if (const int axis = keywordIndex(axes, term); !hasAxis && axis >= 0) {
      result.axis = static_cast<AnimationTimeline::Axis>(axis);
      hasAxis = true;
      endedInsets = insets != 0;
    } else if (const int source = keywordIndex(sources, term); !view && !hasSource && source >= 0) {
      result.source = static_cast<AnimationTimeline::Source>(AnimationTimeline::Nearest + source);
      hasSource = true;
    } else if (view && !endedInsets && insets < result.insets.size()) {
      if (!cssEqual(term, "auto")) {
        const auto length = lengthPair(arg, lengths, reads);
        if (!length) return {};
        result.insets[insets] = std::array{length->points, length->percent / 100};
      }
      ++insets;
    } else return {};
  }
  if (insets == 1) result.insets[1] = result.insets[0];
  return result;
}

}  // namespace

bool animationProperty(std::string_view name) {
  return name == "animation" || std::ranges::find(properties, name) != std::end(properties);
}

bool AnimationList::read(StyleAnimation& animation, Field field, ValueView value) {
  const auto word = identifier(value);
  switch (field) {
    case Name:
      if (cssEqual(word, "none")) return true;
      if (cssEqual(word, "initial") || cssEqual(word, "inherit") || cssEqual(word, "unset") ||
          cssEqual(word, "revert") || cssEqual(word, "revert-layer")) return false;
      if (word.empty() && (value.size() != 1 || value.front().kind != Kind::String)) return false;
      animation.name = value.front().text;
      return true;
    case Duration:
    case Delay: {
      if (field == Duration && cssEqual(word, "auto")) return true;
      const auto elapsed = parseStyleTime(value);
      if (!elapsed || !std::isfinite(*elapsed) || (field == Duration && *elapsed < 0)) return false;
      (field == Duration ? animation.timing.duration : animation.timing.delay) = *elapsed;
      return true;
    }
    case Curve:
      if (const auto curve = parseStyleTimingCurve(value)) {
        animation.timing.curve = *curve;
        return true;
      }
      return false;
    case Iterations:
      if (cssEqual(word, "infinite")) animation.iterations = -1;
      else if (value.size() == 1 && value.front().kind == Kind::Number &&
               std::isfinite(value.front().number) && value.front().number >= 0)
        animation.iterations = value.front().number;
      else return false;
      return true;
    case Direction:
      animation.direction = keywordIndex(directions, word);
      return animation.direction >= 0;
    case Fill:
      animation.fill = keywordIndex(fills, word);
      return animation.fill >= 0;
    case PlayState:
      animation.paused = cssEqual(word, "paused");
      return animation.paused || cssEqual(word, "running");
    case Timeline:
    case Count:
      break;
  }
  return false;
}

bool AnimationList::apply(std::string_view property, ValueView value, const LengthContext& lengths,
                          uint32_t& reads) {
  const bool shorthand = property == "animation";
  const int index = shorthand ? -1 : keywordIndex(properties, property);
  if (!shorthand && index < 0) return false;
  value = trimValue(value);
  const auto initial = identifier(value);
  const bool reset = cssEqual(initial, "initial") || cssEqual(initial, "unset");
  std::vector<StyleAnimation> items;
  for (;;) {
    const auto end = valueSeparator(value, Kind::Comma);
    const auto item = trimValue(value.first(end));
    if (item.empty()) return false;
    StyleAnimation animation;
    if (!reset && shorthand) {
      std::bitset<Count> written;
      constexpr Field order[]{Duration, Delay, Curve, Iterations, Direction, Fill, PlayState, Name};
      for (const auto term : valueTerms(item)) {
        bool matched = false;
        for (const auto field : order) {
          if (written[field]) continue;
          auto next = animation;
          if (!read(next, field, term)) continue;
          animation = std::move(next);
          written[field] = matched = true;
          break;
        }
        if (!matched) return false;
      }
      if (written[Delay] && !written[Duration]) return false;
    } else if (!reset && index == Timeline) {
      const auto timeline = parseTimeline(item, lengths, reads);
      if (!timeline) return false;
      animation.timeline = *timeline;
    } else if (!reset && !read(animation, static_cast<Field>(index), item)) return false;
    items.push_back(std::move(animation));
    if (end == value.size()) break;
    value = value.subspan(end + 1);
  }
  if (shorthand) {
    shorthand_ = std::move(items);
    for (auto& list : longhands_) list.clear();
  } else longhands_[index] = std::move(items);
  return true;
}

void AnimationList::inherit(std::string_view property, const AnimationList* parent) {
  if (property == "animation") {
    *this = parent ? *parent : AnimationList{};
    return;
  }
  const int index = keywordIndex(properties, property);
  if (index < 0) return;
  if (parent) {
    const auto& authored = parent->longhands_[index];
    longhands_[index] = authored.empty() ? parent->shorthand_ : authored;
  } else longhands_[index].clear();
  if (longhands_[index].empty()) longhands_[index].emplace_back();
}

std::vector<StyleAnimation> AnimationList::assemble() const {
  const StyleAnimation defaults;
  const auto& names = longhands_[Name].empty() ? shorthand_ : longhands_[Name];
  std::vector<StyleAnimation> animations;
  animations.reserve(names.size());
  for (size_t at = 0; at < names.size(); ++at) {
    if (names[at].name.empty()) continue;
    const auto read = [&](Field field) -> const StyleAnimation& {
      const auto& list = longhands_[field].empty() ? shorthand_ : longhands_[field];
      return list.empty() ? defaults : list[at % list.size()];
    };
    animations.push_back({
      names[at].name, {read(Duration).timing.duration, read(Delay).timing.delay, read(Curve).timing.curve},
      read(Iterations).iterations, read(Direction).direction, read(Fill).fill, read(PlayState).paused,
      read(Timeline).timeline,
    });
  }
  return animations;
}

}  // namespace peach::css

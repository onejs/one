#include "css_animation.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "css_host.h"
#include "../../animation/kernel.h"
#include "../../animation/motion.h"
#include "../style/style_entries.h"
#include "../../scene_table.h"
#include "../../paint/walk_order.h"
#include "css_filter_motion.h"
#include "css_transition.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <optional>
#include <bitset>
#include <type_traits>
#include <utility>

namespace peach_core_impl {
namespace {
using namespace peach::css;

struct Channel {
  std::string_view name;
  uint32_t field;
  StyleGroup group;
  bool color = false;
  uint8_t components = 1;
};

constexpr Channel channels[]{
  {"opacity", PEACH_FIELD_opacity, StyleGroup::Paint},
  {"background-color", PEACH_FIELD_backgroundColor, StyleGroup::Paint, true},
  {"border-color", PEACH_FIELD_borderColor, StyleGroup::Paint, true},
  {"color", PEACH_FIELD_color, StyleGroup::Inherited, true},
  {"width", PEACH_FIELD_width, StyleGroup::Box}, {"height", PEACH_FIELD_height, StyleGroup::Box},
  {"left", PEACH_FIELD_left, StyleGroup::Box}, {"top", PEACH_FIELD_top, StyleGroup::Box},
  {"right", PEACH_FIELD_right, StyleGroup::Box}, {"bottom", PEACH_FIELD_bottom, StyleGroup::Box},
  {"padding-top", PEACH_FIELD_paddingTop, StyleGroup::Box},
  {"padding-right", PEACH_FIELD_paddingRight, StyleGroup::Box},
  {"padding-bottom", PEACH_FIELD_paddingBottom, StyleGroup::Box},
  {"padding-left", PEACH_FIELD_paddingLeft, StyleGroup::Box},
  {"margin-top", PEACH_FIELD_marginTop, StyleGroup::Box},
  {"margin-right", PEACH_FIELD_marginRight, StyleGroup::Box},
  {"margin-bottom", PEACH_FIELD_marginBottom, StyleGroup::Box},
  {"margin-left", PEACH_FIELD_marginLeft, StyleGroup::Box},
  {"border-top-left-radius", PEACH_FIELD_borderTopLeftRadius, StyleGroup::Paint, false, 4},
  {"border-top-right-radius", PEACH_FIELD_borderTopRightRadius, StyleGroup::Paint, false, 4},
  {"border-bottom-right-radius", PEACH_FIELD_borderBottomRightRadius, StyleGroup::Paint, false, 4},
  {"border-bottom-left-radius", PEACH_FIELD_borderBottomLeftRadius, StyleGroup::Paint, false, 4},
  {"stroke-dashoffset", PEACH_FIELD_strokeDashoffset, StyleGroup::Rare, false, 2},
};

constexpr std::array<std::string_view, 2> backgroundAxes{"background-position-x", "background-position-y"};
constexpr size_t positionChannels = backgroundAxes.size() * 2;

template <class T>
struct Stop {
  double offset;
  T value;
  TimingCurve easing;
};

template <class T, class Read>
std::vector<double> packStops(const auto& run, const std::vector<Stop<T>>& stops, double outside, Read read) {
  const auto& animation = run.animation;
  const auto& timing = animation.timing;
  std::vector<double> encoded{
    run.start + timing.delay, timing.duration, animation.iterations, double(animation.direction),
    double(animation.fill), outside, run.pause ? *run.pause - run.start - timing.delay : 0,
    double(stops.size()), run.pause ? 1.0 : 0.0,
  };
  const size_t fixed = peach_motion::kCssKeyframeHeader + stops.size() * peach_motion::kCssKeyframeStride;
  encoded.reserve(fixed);
  std::vector<double> linear;
  for (size_t i = 0; i < stops.size(); ++i) {
    const auto& stop = stops[i];
    encoded.push_back(stop.offset);
    encoded.push_back(read(stop.value, i));
    if (!stop.easing.linear.empty()) {
      encoded.insert(encoded.end(), {peach_motion::kCssLinearStops, double(fixed + linear.size()),
                                    double(stop.easing.linear.size()), 0});
      linear.insert(linear.end(), stop.easing.linear.begin(), stop.easing.linear.end());
    } else if (stop.easing.stepped) {
      encoded.push_back(-1);
      encoded.insert(encoded.end(), stop.easing.values.begin(), stop.easing.values.begin() + 3);
    } else encoded.insert(encoded.end(), stop.easing.values.begin(), stop.easing.values.end());
  }
  encoded.insert(encoded.end(), linear.begin(), linear.end());
  return encoded;
}

std::vector<double> linearStopPositions(std::vector<double> encoded) {
  const size_t fixed = peach_motion::kCssKeyframeHeader + size_t(encoded[7]) * peach_motion::kCssKeyframeStride;
  encoded.resize(fixed);
  for (size_t i = peach_motion::kCssKeyframeHeader; i < fixed; i += peach_motion::kCssKeyframeStride) {
    encoded[i + 2] = encoded[i + 3] = 0;
    encoded[i + 4] = encoded[i + 5] = 1;
  }
  return encoded;
}

std::string clipValue(const ComputedStyle& style) {
  if (const auto* entry = style.entry(StyleGroup::Rare, PEACH_FIELD_clipPath))
    if (entry->unit == PEACH_STYLE_TEXT) return std::string(peach_style_store::styleText(*entry));
  return {};
}

Records clipRecords(std::string_view value) {
  if (value.empty()) return {{PEACH_FIELD_clipPath, PEACH_STYLE_UNSET, {}}};
  return textRecord(PEACH_FIELD_clipPath, value);
}

bool clipReference(std::string_view value) {
  if (value.starts_with("l ")) {
    const auto nl = value.find('\n');
    if (nl == std::string_view::npos) return false;
    value.remove_prefix(nl + 1);
  }
  return value.starts_with('#');
}

bool setsChannel(std::string_view property, const Channel& channel, bool rtl) {
  if (const auto* shorthand = shorthandFor(property)) {
    for (size_t i = 0; i < shorthand->count; ++i)
      if (physicalProperty(shorthand->parts[i], rtl) == channel.name) return true;
  }
  return physicalProperty(property, rtl) == channel.name ||
      (property == "border-radius" && channel.components == 4) ||
      (channel.field == PEACH_FIELD_backgroundColor && property == "background") ||
      (channel.field == PEACH_FIELD_borderColor && property == "border");
}

std::optional<QuantityKind> registeredNumericType(const VariableRegistration* registration) {
  if (!registration || !registration->singleType) return {};
  switch (*registration->singleType) {
    case RegistrationType::Length: return QuantityKind::Point;
    case RegistrationType::Percentage: return QuantityKind::Percent;
    case RegistrationType::Number: return QuantityKind::Number;
    case RegistrationType::Angle: return QuantityKind::Angle;
    default: return {};
  }
}

// the registered types that move smoothly between two values
bool interpolates(const VariableRegistration* registration) {
  return registeredNumericType(registration) ||
      (registration && registration->singleType == RegistrationType::Color);
}

std::optional<double> registeredNumericValue(const SharedValue& value, QuantityKind unit,
                                              const LengthContext& lengths) {
  if (!value) return {};
  const auto math = parseMath(*value);
  if (!math) return {};
  uint32_t dependencies = 0;
  const auto resolved = evaluateMath(*math, lengths, dependencies);
  if (!resolved || resolved->kind != unit || !std::isfinite(resolved->value)) return {};
  return resolved->value;
}

SharedValue mixedValue(const SharedValue& from, const SharedValue& to, double progress, bool color) {
  const auto part = [&](const SharedValue& value, double share) {
    const auto text = serializeValue(trimValue(*value));
    return color ? text + " " + cssNumber(share * 100) + "%" : "(" + text + ") * " + cssNumber(share);
  };
  if (color) progress = std::clamp(progress, 0.0, 1.0);
  auto mixed = tokenizeValue(color
      ? "color-mix(in srgb, " + part(from, 1 - progress) + ", " + part(to, progress) + ")"
      : "calc(" + part(from, 1 - progress) + " + " + part(to, progress) + ")");
  return mixed ? std::make_shared<const ValueTokens>(std::move(*mixed)) : to;
}

std::optional<TimelineProgress> timelineProgress(CssHost& host, int slot, const AnimationTimeline& timeline) {
  using namespace peach_scene;
  const bool view = timeline.source == AnimationTimeline::View;
  const bool horizontal = timeline.axis == AnimationTimeline::Inline || timeline.axis == AnimationTimeline::X;
  const int axis = !horizontal;
  const auto hasAxis = [&](int source) {
    if (source < 0) return false;
    return (host.scrollAxes(source) & (1 << axis)) != 0;
  };
  const auto parent = [&](int node) { return host.parent(node); };
  int source = -1;
  if (timeline.source == AnimationTimeline::Root) source = host.container();
  else if (timeline.source == AnimationTimeline::Self) source = slot;
  else {
    size_t steps = 0;
    for (source = parent(slot); source >= 0 && steps < 65536; source = parent(source), ++steps) {
      if (view ? host.isScrollContainer(source) : hasAxis(source)) break;
    }
    if (steps >= 65536) source = -1;
  }
  if (!hasAxis(source)) return {};
  const auto* viewport = host.doubles(source);
  const double overflow = host.scrollExtent(source, horizontal) - viewport[kWidth + axis];
  if (!std::isfinite(overflow) || overflow <= 0) return {};
  const double rawOffset = viewport[kScrollX + axis];
  const double offset = std::isfinite(rawOffset) ? std::clamp(rawOffset, 0.0, overflow) : 0.0;
  const auto resolve = [&](int side, double extent, double fallback) {
    const auto& value = timeline.offsets[side];
    return value ? (*value)[0] + extent * (*value)[1] : fallback;
  };
  if (!view) {
    const double start = resolve(0, overflow, 0), end = resolve(1, overflow, overflow);
    // a reversed range has zero duration at its start. only the end of the scroll timeline is inclusive.
    const double progress = end > start ? (offset - start) / (end - start) : (offset < start ? -1. : 1.);
    return TimelineProgress{progress, offset == overflow && offset == std::max(start, end)};
  }
  if (host.integers(slot)[kFlags] & kDisplayContents) return {};

  double origin = 0;
  int at = slot;
  size_t walk = 0;
  for (; at >= 0 && at != source && walk < 65536; at = parent(at), ++walk) {
    origin += host.doubles(at)[kX + axis];
    const int p = parent(at);
    if (p >= 0 && p != source) origin -= host.doubles(p)[kScrollX + axis];
  }
  if (at != source) return {};
  const int leading = horizontal ? 3 : 0, trailing = horizontal ? 1 : 2;
  const auto* border = viewport + kBorderWidths;
  const double port = viewport[kWidth + axis] - border[leading] - border[trailing];
  const auto padding = host.state.snapStyles.find(source);
  const auto inset = [&](int logical, int edge) {
    const double automatic = padding == host.state.snapStyles.end()
        ? 0.0 : padding->second.padding[edge] + port * padding->second.fraction[edge];
    return resolve(logical, port, automatic);
  };
  const double start = origin - (border[leading] + port - inset(1, trailing));
  const double end = origin + host.doubles(slot)[kWidth + axis] - (border[leading] + inset(0, leading));
  if (!std::isfinite(start) || !std::isfinite(end) || end <= start) return {};
  return TimelineProgress{(offset - start) / (end - start), offset == end};
}

}  // namespace

double CssAnimations::Program::end() const {
  const double duration = animation.iterations < 0 ? std::numeric_limits<double>::infinity()
    : animation.timing.duration * animation.iterations;
  return std::max(0.0, animation.timing.delay + duration);
}

double CssAnimations::Program::current(double time) const {
  if (paused) return local;
  const double current = local + (time - start) * rate;
  return rate < 0 ? std::max(0.0, current) : rate > 0 ? std::min(end(), current) : current;
}

void CssAnimations::Program::go(double from, double time) {
  local = from;
  start = time;
  clock = CssMotionClock(time);
}

bool CssAnimations::Program::finished(double time) const {
  return !paused && ((rate > 0 && current(time) >= end()) || (rate < 0 && current(time) <= 0));
}

bool CssAnimations::ending(double time) const {
  return std::ranges::any_of(active_, [&](int slot) {
    const auto found = slots_.find(slot);
    return found != slots_.end() && std::ranges::any_of(found->second.runs, [&](const Run& run) {
      if (run.program)
        return !run.program->paused && std::isfinite(run.program->end()) && !run.program->finished(time);
      const auto& [delay, duration] = std::pair(run.animation.timing.delay, run.animation.timing.duration);
      return !run.pause && !run.progress && run.animation.iterations >= 0 &&
        time < run.start + delay + duration * run.animation.iterations;
    });
  });
}

bool CssAnimations::Program::takeFinish(bool finished) {
  const bool wasAnnounced = std::exchange(announced, finished);
  return finished && !wasAnnounced;
}

uint32_t CssAnimations::start(CssHost& host, Slot slot, std::unique_ptr<SheetChunk> frames,
                              StyleAnimation animation, double time) {
  const auto id = ++sequence_;
  frames->identity = (uint64_t{1} << 62) | id;
  const auto [entry, _] = programs_[slot].emplace(
      id, Program{.frames = std::move(frames), .animation = std::move(animation), .start = time, .id = id});
  if (entry->second.takeFinish(entry->second.finished(time))) host.animationFinished(slot, id, time);
  programChanges_.insert(slot);
  return id;
}

uint32_t CssAnimations::command(CssHost& host, Slot slot, uint32_t id, peach_animation_command command,
    double value, double time, double* out, ValueResolver& resolver) {
  const auto node = programs_.find(slot);
  if (node == programs_.end()) return 0;
  const auto found = node->second.find(id);
  if (found == node->second.end()) return 0;
  auto& program = found->second;
  const double current = program.current(time);
  if (command != PEACH_ANIMATION_READ) programChanges_.insert(slot);
  switch (command) {
    case PEACH_ANIMATION_CANCEL:
      resolver.retireBlocks(*program.frames);
      node->second.erase(found);
      if (node->second.empty()) programs_.erase(node);
      return 0;
    case PEACH_ANIMATION_PAUSE:
      program.local = current;
      program.paused = true;
      break;
    case PEACH_ANIMATION_PLAY:
      program.go(program.finished(time) ? (program.rate < 0 ? program.end() : 0) : current, time);
      program.paused = false;
      break;
    case PEACH_ANIMATION_SEEK:
      if (std::isfinite(value)) program.go(value, time);
      break;
    case PEACH_ANIMATION_RATE:
      if (std::isfinite(value)) {
        program.go(current, time);
        program.rate = value;
      }
      break;
    case PEACH_ANIMATION_FINISH:
      program.go(program.rate < 0 ? 0 : program.end(), time);
      program.paused = false;
      break;
    case PEACH_ANIMATION_READ:
      break;
  }
  if (out) {
    out[0] = program.current(time);
    out[1] = program.rate;
  }
  const bool finished = program.finished(time);
  if (command != PEACH_ANIMATION_READ && program.takeFinish(finished))
    host.animationFinished(slot, id, time);
  return program.paused ? 2 : finished ? 3 : 1;
}

bool CssAnimations::transition(Node node, double time, const ComputedStyle* before, const ComputedStyle& after,
                               bool hidden, const StyleQueries& queries, ValueResolver& resolver,
                               const StyleInputs& inputs) {
  auto programs = programs_.find(node.slot);
  if (!after.transitions && programs == programs_.end()) return false;
  const auto running = [&](std::string_view name) -> Program* {
    if (programs != programs_.end())
      for (auto& [id, program] : programs->second)
        if (program.transition && program.transition->name == name) return &program;
    return nullptr;
  };
  const FindVariableRegistration find = [&](std::string_view name) { return queries.registration(name); };
  const auto value = [&](const ComputedStyle& style, std::string_view name) {
    return style.variables ? style.variables->get(name, find) : queries.registration(name)->initial;
  };
  const auto same = [](const SharedValue& a, const SharedValue& b) {
    return a == b || (a && b && serializeValue(trimValue(*a)) == serializeValue(trimValue(*b)));
  };
  bool touched = false;
  const auto& names = after.dependencies.variables;
  if (programs != programs_.end())
    touched = std::erase_if(programs->second, [&](const auto& entry) {
      const auto& program = entry.second;
      return program.transition && (hidden || program.finished(time) ||
          std::ranges::find(names, program.transition->name) == names.end());
    }) > 0;
  if (!hidden && before) for (const auto& listed : names) {
    const std::string name(listed);
    const auto* registration = queries.registration(name);
    if (!interpolates(registration)) continue;
    auto* previous = running(name);
    const auto from = value(*before, name), to = value(after, name);
    if (!from || !to || same(previous ? previous->transition->to : from, to)) {
      touched |= previous != nullptr;
      continue;
    }
    auto timing = after.transitions ? after.transitions->find(name) : std::nullopt;
    PropertyTransition next{name, from, to, from};
    if (previous) {
      const auto& turned = *previous->transition;
      const auto& old = previous->animation.timing;
      const double progress = cssTransitionProgress(old, previous->start + old.delay, time);
      const AuthoredValue current{.name = name, .tokens = *mixedValue(turned.from, turned.to, progress,
          !registeredNumericType(registration))};
      if (const auto at = queries.computeWithVariables(node, resolver, {&current, 1}, inputs)) next.from = value(*at, name);
      if (timing && same(turned.reverseStart, to)) {
        next.reverseStart = turned.to;
        next.factor = cssReversingFactor(progress, turned.factor);
        timing->duration *= next.factor;
        if (timing->delay < 0) timing->delay *= next.factor;
      }
      const auto id = previous->id;
      programs->second.erase(id);
      touched = true;
    }
    if (!timing || timing->delay + timing->duration <= 0 || same(next.from, to)) continue;
    const auto id = ++sequence_;
    StyleAnimation animation;
    animation.timing = *timing;
    animation.fill = 1;  // backwards, through the delay
    programs = programs_.try_emplace(node.slot).first;
    programs->second.emplace(id, Program{.transition = std::move(next), .animation = std::move(animation),
                                         .start = time, .id = id});
    touched = true;
  }
  if (programs != programs_.end() && programs->second.empty()) programs_.erase(programs);
  return touched;
}

void CssAnimations::motions(int slot, const StyleQueries& queries, std::vector<CssMotion>& out) const {
  if (const auto programs = programs_.find(slot); programs != programs_.end())
    for (const auto& [id, program] : programs->second)
      if (const auto& timing = program.animation.timing; program.transition)
        out.push_back({program.transition->name, program.start, timing.delay, timing.duration, 1, {}, true,
                       program.clock.set()});
  const auto node = slots_.find(slot);
  if (node == slots_.end()) return;
  for (const auto& run : node->second.runs) {
    const auto& [name, timing, iterations, direction, fill, paused, timeline] = run.animation;
    if (run.program || timeline.source != AnimationTimeline::Time || !queries.animationFrames(name).chunk) continue;
    out.push_back({name, run.start, timing.delay, timing.duration,
                   iterations < 0 ? std::numeric_limits<double>::infinity() : iterations, run.pause});
  }
}

void CssAnimations::retire(int slot, ValueResolver& resolver) {
  if (!active_.empty()) active_.erase(slot);
  if (!presented_.empty()) presented_.erase(slot);
  if (!scroll_.empty()) scroll_.erase(slot);
  if (!slots_.empty()) slots_.erase(slot);
  if (!programChanges_.empty()) programChanges_.erase(slot);
  if (programs_.empty()) return;
  const auto programs = programs_.find(slot);
  if (programs == programs_.end()) return;
  for (const auto& [id, program] : programs->second)
    if (program.frames) resolver.retireBlocks(*program.frames);
  programs_.erase(programs);
}

Records CssAnimations::update(CssHost& host, Node node, double time, const std::shared_ptr<const ComputedStyle>& style,
                              ValueResolver& resolver, const StyleQueries& queries, const StyleInputs& inputs,
                              bool& transformChanged, bool vectorShape) {
  const int slot = node.slot;
  auto old = slots_.find(slot);
  programChanges_.erase(slot);
  const auto programs = programs_.find(slot);
  if (!style->animations && old == slots_.end() && programs == programs_.end()) return {};
  NodeAnimations next;
  std::array<std::string, kCssFilters.size()> filterFrames;
  std::array<size_t, kCssFilters.size()> filterFrameCount{};
  next.revision = queries.animationRevision();
  next.clipBase = clipValue(*style);
  const auto* display = style->entry(StyleGroup::Box, PEACH_FIELD_display);
  if (style->animations && (!display || display->value[0] != PEACH_ENUM_display_none)) {
    next.runs.resize(style->animations->size());
    auto previous = old == slots_.end() ? std::vector<Run>{} : std::move(old->second.runs);
    for (size_t index = style->animations->size(); index-- > 0;) {
      const auto& animation = (*style->animations)[index];
      auto match = std::find_if(previous.rbegin(), previous.rend(), [&](const Run& run) {
        return !run.program && run.animation.name == animation.name;
      });
      auto& run = next.runs[index];
      run = {animation, match == previous.rend() ? time : match->start, std::nullopt,
             match == previous.rend() ? CssMotionClock(time) : match->clock};
      if (animation.paused) run.pause = match != previous.rend() && match->pause ? *match->pause : time;
      else if (match != previous.rend() && match->pause) {
        run.start += time - *match->pause;
        run.clock = CssMotionClock(time);
      }
      if (run.pause && match != previous.rend() && animation.timeline == match->animation.timeline)
        run.progress = match->progress;
      if (match != previous.rend()) previous.erase(std::next(match).base());
    }
  }
  if (programs != programs_.end())
    for (auto& [id, program] : programs->second)
      next.runs.push_back({program.animation, 0, {}, {}, {}, &program});
  for (size_t runIndex = 0; runIndex < next.runs.size(); ++runIndex) {
    const auto& run = next.runs[runIndex];
    if (run.animation.timeline.source == AnimationTimeline::Disabled) continue;
    const auto* changing = run.program && run.program->transition ? &*run.program->transition : nullptr;
    const auto frames = changing ? AnimationFrames{}
      : run.program ? AnimationFrames{run.program->frames.get(), run.program->frames->frames}
      : queries.animationFrames(run.animation.name);
    if (!frames.chunk && !changing) continue;
    const auto& atoms = queries.atoms();
    std::array<std::vector<Stop<peach_style_entry>>, std::size(channels)> stops;
    std::vector<Stop<std::vector<ShadowValue>>> shadows;
    std::array<std::vector<Stop<TransformRecords>>, kTransformProperties.size()> transforms;
    std::vector<std::shared_ptr<const ComputedStyle>> frameStyles;
    std::array<std::vector<Stop<std::string>>, kCssFilters.size()> filterStops;
    std::map<std::string, std::vector<Stop<double>>, std::less<>> variableStops;
    std::map<std::string, std::vector<Stop<SharedValue>>, std::less<>> colorStops;
    // the element's own style at each frame that moves a custom property it reads
    std::vector<Stop<std::shared_ptr<const ComputedStyle>>> dependents;
    const auto& image = style->animatedBackground ? style->animatedBackground : style->animatedMask;
    std::array<std::vector<Stop<BackgroundPositionAxis>>, positionChannels> positionStops;
    const bool hasMask = style->paint && !style->paint->mask[ComputedPaint::MaskImage].empty() &&
        style->paint->fragmentMask().empty();
    std::vector<Stop<ClipPathFrame>> clips;
    const auto defaultEasing = run.program ? TimingCurve{{0, 0, 1, 1}} : run.animation.timing.curve;
    const auto addVariable = [&](const std::string& name, const SharedValue& value, double offset, const TimingCurve& easing) {
      const auto add = [&](auto& list, const auto& stop) {
        if (list.empty() || list.back().offset != offset) list.push_back({offset, stop, easing});
      };
      if (!image || !value) return;
      const auto unit = registeredNumericType(queries.registration(name));
      if (!unit) add(colorStops[name], value);
      else if (const auto numeric = registeredNumericValue(value, *unit, image->lengths)) add(variableStops[name], *numeric);
    };
    if (changing) for (const double offset : {0.0, 1.0}) {
      const auto& value = offset ? changing->to : changing->from;
      const AuthoredValue custom{.name = changing->name, .tokens = *value};
      if (auto dependent = queries.computeWithVariables(node, resolver, {&custom, 1}, inputs))
        dependents.push_back({offset, std::move(dependent), defaultEasing});
      addVariable(changing->name, value, offset, defaultEasing);
    }
    std::vector<MatchedBlock> blocks;
    for (size_t first = 0; first < frames.frames.size();) {
      const double offset = frames.frames[first].offset;
      blocks.clear();
      std::array<bool, std::size(channels)> authored{};
      std::array<bool, kTransformProperties.size()> transformed{};
      std::array<bool, kCssFilters.size()> filtered{};
      std::vector<AuthoredValue> custom;
      std::array<bool, backgroundAxes.size()> positioned{};
      bool clipped = false, maskPositioned = false, shadowed = false;
      auto easing = defaultEasing;
      do {
        const auto& block = blocks.emplace_back(MatchedBlock{frames.chunk, frames.frames[first++].block});
        for (const auto& declaration : block.declarations()) {
          const auto name = propertyName(atoms.text(declaration.name));
          if (vectorShape && name != "stroke-dashoffset" && name != "opacity" && name != "color" &&
              name != "animation-timing-function" && std::ranges::find(kTransformProperties, name) == kTransformProperties.end()) continue;
          if (name.starts_with("--") && interpolates(queries.registration(name)) &&
              std::ranges::find(style->dependencies.variables, name) != style->dependencies.variables.end())
            if (auto value = valueFromRuleTokens(declaration.tokens.in(frames.chunk->tokens), atoms))
              custom.push_back({.name = std::string(name), .tokens = std::move(*value)});
          for (size_t channel = 0; channel < std::size(channels); ++channel)
            authored[channel] |= setsChannel(name, channels[channel], style->text().rtl);
          shadowed |= name == "box-shadow";
          for (size_t group = 0; group < kTransformProperties.size(); ++group)
            transformed[group] |= name == kTransformProperties[group];
          for (size_t group = 0; group < kCssFilters.size(); ++group)
            filtered[group] |= name == kCssFilters[group].second;
          for (size_t axis = 0; axis < backgroundAxes.size(); ++axis)
            positioned[axis] |= name == backgroundAxes[axis] || name == "background-position" || name == "background";
          maskPositioned |= hasMask && (name == "mask-position" || name == "mask");
          clipped |= name == "clip-path";
          if (name == "animation-timing-function") {
            if (const auto value = valueFromRuleTokens(declaration.tokens.in(frames.chunk->tokens), atoms))
              easing = parseStyleTimingCurve(trimValue(*value)).value_or(easing);
          }
        }
      } while (first < frames.frames.size() && frames.frames[first].offset == offset);
      const auto& frameStyle = frameStyles.emplace_back(
          queries.computeAnimationFrame(node, resolver, blocks, style, inputs));
      if (!custom.empty())
        if (auto dependent = queries.computeWithVariables(node, resolver, custom, inputs))
          dependents.push_back({offset, std::move(dependent), easing});
      for (const auto& variable : custom) {
        const auto* registration = queries.registration(variable.name);
        addVariable(variable.name, (registration->inherits ? frameStyle->variables->inheritedValue(variable.name)
            : frameStyle->variables->localValue(variable.name)).value_or(registration->initial), offset, easing);
      }
      if (clipped) clips.push_back({offset, ClipPathFrame(clipValue(*frameStyle)), easing});
      if (shadowed && frameStyle->shadows) shadows.push_back({offset, cssShadowValues(*frameStyle), easing});
      for (size_t axis = 0; axis < backgroundAxes.size(); ++axis) {
        if (positioned[axis]) positionStops[axis].push_back({offset,
            backgroundPositionAxis(frameStyle->paint.get(), style->paint.get(), axis), easing});
        if (maskPositioned) positionStops[backgroundAxes.size() + axis].push_back({offset,
            maskPositionAxis(frameStyle->paint.get(), *style->paint, axis), easing});
      }
      for (size_t group = 0; group < kTransformProperties.size(); ++group)
        if (transformed[group]) transforms[group].push_back({offset, transformEntries(frameStyle->transforms[group]), easing});
      for (size_t group = 0; group < kCssFilters.size(); ++group)
        if (filtered[group]) filterStops[group].push_back({offset,
            std::string(cssFilterValue(*frameStyle, kCssFilters[group].first)), easing});
      for (size_t channel = 0; channel < std::size(channels); ++channel) {
        if (!authored[channel]) continue;
        const auto& property = channels[channel];
        if (property.field == PEACH_FIELD_strokeDashoffset) {
          if (!frameStyle->svgPaint || !frameStyle->svgPaint->dashOffset) continue;
        } else if (!frameStyle->entry(property.group, property.field) &&
                   !(property.components == 4 && frameStyle->entry(property.group, PEACH_FIELD_borderRadius))) continue;
        const auto entry = cssAnimatedValue(*frameStyle, property.field);
        if (entry.unit <= PEACH_STYLE_UNSET) stops[channel].push_back({offset, entry, easing});
      }
    }
    if (!dependents.empty()) {
      // what the frames set themselves wins over what a custom property would make of it
      const auto resting = queries.computeWithVariables(node, resolver, {}, inputs);
      const auto follow = [&](auto& list, const auto& read, const auto& same) {
        if (!list.empty()) return;
        const auto rest = read(*resting);
        if (std::ranges::all_of(dependents, [&](const auto& stop) { return same(read(*stop.value), rest); })) return;
        for (const auto& stop : dependents) list.push_back({stop.offset, read(*stop.value), stop.easing});
      };
      const auto equal = [](const auto& a, const auto& b) { return a == b; };
      const auto equalEntry = [](const peach_style_entry& a, const peach_style_entry& b) {
        return a.unit == b.unit && std::ranges::equal(a.value, b.value);
      };
      for (size_t channel = 0; channel < std::size(channels); ++channel) {
        const auto field = channels[channel].field;
        if (field == PEACH_FIELD_strokeDashoffset) continue;
        follow(stops[channel], [&](const auto& frame) { return cssAnimatedValue(frame, field); }, equalEntry);
        if (std::ranges::any_of(stops[channel], [](const auto& stop) { return stop.value.unit > PEACH_STYLE_UNSET; }))
          stops[channel].clear();
      }
      follow(shadows, [](const auto& frame) { return cssShadowValues(frame); }, equal);
      follow(clips, [](const auto& frame) { return ClipPathFrame(clipValue(frame)); },
             [](const auto& a, const auto& b) { return a.text == b.text; });
      for (size_t group = 0; group < kTransformProperties.size(); ++group)
        follow(transforms[group], [&](const auto& frame) { return transformEntries(frame.transforms[group]); },
               [&](const auto& a, const auto& b) { return std::ranges::equal(a, b, [&](const auto& x, const auto& y) {
                 return x.field == y.field && equalEntry(x, y); }); });
      for (size_t group = 0; group < kCssFilters.size(); ++group)
        follow(filterStops[group],
               [&](const auto& frame) { return std::string(cssFilterValue(frame, kCssFilters[group].first)); }, equal);
    }
    const auto trackVariable = [&](const std::string& name, auto& list, const auto& base) -> VariableTrack& {
      using Value = std::decay_t<decltype(base)>;
      if (list.front().offset != 0) list.insert(list.begin(), Stop<Value>{0, base, defaultEasing});
      if (list.back().offset != 1) list.push_back({1, base, defaultEasing});
      if (!next.variableImages)
        next.variableImages = std::make_unique<VariableImages>(VariableImages{
            {}, {style->animatedBackground,
                 cssModelRecords(*style, StyleGroup::Paint, PEACH_FIELD_experimental_backgroundImage), {}},
            {style->animatedMask, cssModelRecords(*style, StyleGroup::Rare, PEACH_FIELD_maskImage), {}},
            style->paint, &queries, node});
      auto& track = next.variableImages->tracks.emplace_back();
      track.run = runIndex;
      track.name = name;
      track.coverage = packStops(run, list, 0, [](const auto&, size_t) { return 1; });
      return track;
    };
    for (auto& [name, list] : variableStops) {
      const auto unit = registeredNumericType(queries.registration(name));
      const auto base = registeredNumericValue(queries.customValue(node, name), *unit, image->lengths);
      if (!base) continue;
      auto& track = trackVariable(name, list, *base);
      track.unit = *unit;
      track.values = packStops(run, list, *base, [](double value, size_t) { return value; });
    }
    for (auto& [name, list] : colorStops) {
      const SharedValue base = queries.customValue(node, name);
      if (!base) continue;
      auto& track = trackVariable(name, list, base);
      track.values = packStops(run, list, 0, [](const auto&, size_t index) { return index; });
      for (const auto& stop : list) track.colors.push_back(stop.value);
    }
    for (size_t channel = 0; channel < std::size(channels); ++channel) {
      auto& list = stops[channel];
      if (list.empty()) continue;
      const auto& property = channels[channel];
      const auto base = cssAnimatedValue(*style, property.field);
      if (base.unit > PEACH_STYLE_UNSET) continue;
      if (list.front().offset != 0) list.insert(list.begin(), Stop<peach_style_entry>{0, base, defaultEasing});
      if (list.back().offset != 1) list.push_back({1, base, defaultEasing});
      const auto unit = list.front().value.unit;
      auto& track = next.tracks.emplace_back();
      track.base = base;
      track.premultiplied = property.color;
      track.coverage = packStops(run, list, 0, [](const auto&, size_t) { return 1; });
      track.run = runIndex;
      track.unit = unit;
      if (unit > PEACH_STYLE_PERCENT || std::ranges::any_of(list, [unit](const auto& stop) { return stop.value.unit != unit; })) {
        auto& intervals = *(track.intervals = std::make_unique<Intervals<peach_style_entry>>());
        intervals.eased = packStops(run, list, 0, [](const auto&, size_t index) { return index; });
        intervals.position = linearStopPositions(intervals.eased);
        for (const auto& stop : list) intervals.frames.push_back(stop.value);
        continue;
      }
      const auto read = [&](const auto& entry, size_t component) {
        return entry.value[component] * (property.color && component < 3 ? entry.value[3] : 1);
      };
      const size_t components = property.color ? 4 : property.components;
      for (size_t component = 0; component < components; ++component)
        track.channels[component] = packStops(run, list, read(base, component),
            [&](const auto& entry, size_t) { return read(entry, component); });
    }
    if (!shadows.empty()) {
      if (next.shadowTracks.empty()) next.shadowBase = cssShadowValues(*style);
      if (shadows.front().offset != 0) shadows.insert(shadows.begin(), {0, next.shadowBase, defaultEasing});
      if (shadows.back().offset != 1) shadows.push_back({1, next.shadowBase, defaultEasing});
      auto& track = next.shadowTracks.emplace_back();
      track.run = runIndex;
      track.coverage = packStops(run, shadows, 0, [](const auto&, size_t) { return 1; });
      auto& intervals = track.intervals;
      intervals.eased = packStops(run, shadows, 0, [](const auto&, size_t index) { return index; });
      intervals.position = linearStopPositions(intervals.eased);
      for (auto& stop : shadows) intervals.frames.push_back(std::move(stop.value));
    }
    for (size_t group = 0; group < kTransformProperties.size(); ++group) {
      auto& stops = transforms[group];
      if (stops.empty()) continue;
      const auto base = transformEntries(style->transforms[group]);
      if (stops.front().offset != 0) stops.insert(stops.begin(), Stop<TransformRecords>{0, base, defaultEasing});
      if (stops.back().offset != 1) stops.push_back({1, base, defaultEasing});
      std::vector<TransformRecords> lists;
      lists.reserve(stops.size());
      for (const auto& stop : stops) lists.push_back(stop.value);
      const auto matched = matchTransformChannels(lists);
      auto& track = next.transformTracks.emplace_back();
      track.run = runIndex;
      track.group = group;
      if (matched) {
        track.entries = matched->front();
        for (size_t entry = 0; entry < track.entries.size(); ++entry)
          track.components.push_back(packStops(run, stops, 0, [&](auto, size_t offset) {
            return (*matched)[offset][entry].value[0];
          }));
      } else {
        for (size_t i = 1; i < lists.size(); ++i)
          track.segments.push_back(interpolateTransforms(lists[i - 1], lists[i]));
        track.eased = packStops(run, stops, 0, [](const auto&, size_t i) { return i; });
        track.position = linearStopPositions(track.eased);
      }
      track.coverage = packStops(run, stops, 0, [](auto, size_t) { return 1; });
    }
    if (!clips.empty() && !clipReference(next.clipBase)) {
      if (clips.front().offset != 0) clips.insert(clips.begin(), {0, ClipPathFrame(next.clipBase), defaultEasing});
      if (clips.back().offset != 1) clips.push_back({1, ClipPathFrame(next.clipBase), defaultEasing});
      if (std::ranges::none_of(clips, [](const auto& stop) { return clipReference(stop.value.text); })) {
        auto& track = next.clipTracks.emplace_back();
        track.run = runIndex;
        track.eased = packStops(run, clips, 0, [](const auto&, size_t i) { return i; });
        track.position = linearStopPositions(track.eased);
        track.coverage = packStops(run, clips, 0, [](const auto&, size_t) { return 1; });
        for (auto& stop : clips) track.frames.push_back(std::move(stop.value));
      }
    }
    for (size_t channel = 0; channel < positionStops.size(); ++channel) {
      auto& stops = positionStops[channel];
      if (stops.empty()) continue;
      const bool mask = channel >= backgroundAxes.size();
      const size_t axis = channel % backgroundAxes.size();
      if (mask && !next.mask) {
        next.mask = std::make_unique<MaskPosition>();
        next.mask->paint = style->paint;
        for (size_t i = 0; i < backgroundAxes.size(); ++i)
          next.mask->base[i] = maskPositionAxis(style->paint.get(), *style->paint, i);
      } else if (!mask && !next.hasBackgroundPosition) {
        next.hasBackgroundPosition = true;
        for (size_t i = 0; i < backgroundAxes.size(); ++i)
          next.backgroundBase[i] = backgroundPositionAxis(style->paint.get(), style->paint.get(), i);
      }
      const auto& base = (mask ? next.mask->base : next.backgroundBase)[axis];
      if (stops.front().offset != 0) stops.insert(stops.begin(), {0, base, defaultEasing});
      if (stops.back().offset != 1) stops.push_back({1, base, defaultEasing});
      auto& track = next.positionTracks.emplace_back();
      track.run = runIndex;
      track.axis = axis;
      track.mask = mask;
      track.eased = packStops(run, stops, 0, [](const auto&, size_t i) { return i; });
      track.position = linearStopPositions(track.eased);
      track.coverage = packStops(run, stops, 0, [](const auto&, size_t) { return 1; });
      for (auto& stop : stops) track.frames.push_back(std::move(stop.value));
    }
    for (size_t group = 0; group < kCssFilters.size(); ++group) {
      auto& stops = filterStops[group];
      if (stops.empty()) continue;
      auto& source = filterFrames[group];
      const std::string base(cssFilterValue(*style, kCssFilters[group].first));
      if (stops.front().offset != 0) stops.insert(stops.begin(), Stop<std::string>{0, base, defaultEasing});
      if (stops.back().offset != 1) stops.push_back({1, base, defaultEasing});
      if (source.empty()) {
        source = "@!" + base;
        filterFrameCount[group] = 1;
      }
      const size_t start = filterFrameCount[group];
      for (size_t i = 0; i < stops.size(); ++i) {
        source += '\n';
        if (i + 1 == stops.size()) source += '!';
        source += stops[i].value;
      }
      filterFrameCount[group] += stops.size();
      auto& track = next.filterTracks.emplace_back();
      track.run = runIndex;
      track.group = group;
      track.eased = packStops(run, stops, 0, [start](const auto&, size_t i) { return start + i; });
      track.position = linearStopPositions(track.eased);
      track.coverage = packStops(run, stops, 0, [](const auto&, size_t) { return 1; });
      next.filters |= 1u << group;
    }
  }
  // a shape is drawn by its svg and has no layer of its own to play on
  if (!vectorShape) {
    present(host, slot, next, old == slots_.end() ? nullptr : &old->second, *style);
    if (!std::ranges::all_of(next.runs, &Run::settled)) next.unsettled = style;
  }
  transformChanged = !next.transformTracks.empty() ||
      (old != slots_.end() && !old->second.transformTracks.empty());
  std::vector<Finish> finishes;
  const bool running = sample(next, time, slot, host.doubles(slot), finishes, false);
  for (const auto& finish : finishes) host.animationFinished(finish.slot, finish.id, time);
  if (!vectorShape && next.opacityEffect != (old != slots_.end() && old->second.opacityEffect))
    host.setZeroStacking(slot, next.opacityEffect, static_cast<uint8_t>(peach_paint::ZeroStacking::AnimatedOpacity));
  Records records;
  for (size_t group = 0; group < kCssFilters.size(); ++group) {
    const auto field = kCssFilters[group].first;
    const auto bit = 1u << group;
    if (!(next.filters & bit) && (old == slots_.end() || !(old->second.filters & bit))) continue;
    if (next.filters & bit) {
      auto plan = textRecord(field, filterFrames[group]);
      records.insert(records.end(), plan.begin(), plan.end());
    } else {
      const auto base = cssFilterValue(*style, field);
      if (base.empty()) records.push_back({field, PEACH_STYLE_UNSET, {}});
      else {
        auto plan = textRecord(field, base);
        records.insert(records.end(), plan.begin(), plan.end());
      }
    }
  }
  records.insert(records.end(), next.sampled.begin(), next.sampled.end());
  if (!next.shadowRecords.empty() || (old != slots_.end() && !old->second.shadowRecords.empty())) {
    const auto shadows = next.shadowRecords.empty() ? shadowRecords(cssShadowValues(*style), {}) : next.shadowRecords;
    records.insert(records.end(), shadows.begin(), shadows.end());
  }
  if (next.dashOffset || (old != slots_.end() && old->second.dashOffset))
    host.setAnimatedDashOffset(slot, next.dashOffset);
  if (next.variableImages || (old != slots_.end() && old->second.variableImages)) {
    const auto* now = next.variableImages.get();
    const auto* before = old != slots_.end() ? old->second.variableImages.get() : nullptr;
    if ((now && now->background.source) || (before && before->background.source)) {
      const auto background = now && now->background.source ? now->background.sampled :
          cssModelRecords(*style, StyleGroup::Paint, PEACH_FIELD_experimental_backgroundImage);
      records.insert(records.end(), background.begin(), background.end());
    }
    if (!next.mask && ((now && now->mask.source) || (before && before->mask.source))) {
      const auto mask = now && now->mask.source ? now->mask.sampled :
          cssModelRecords(*style, StyleGroup::Rare, PEACH_FIELD_maskImage);
      records.insert(records.end(), mask.begin(), mask.end());
    }
  }
  if (!clipReference(next.clipBase) &&
      (!next.clipTracks.empty() || (old != slots_.end() && !old->second.clipTracks.empty()))) {
    auto clip = clipRecords(next.clipTracks.empty() ? next.clipBase : next.clip);
    records.insert(records.end(), clip.begin(), clip.end());
  }
  if (!next.backgroundRecords.empty() || (old != slots_.end() && !old->second.backgroundRecords.empty())) {
    const auto background = next.backgroundRecords.empty() ?
        cssModelRecords(*style, StyleGroup::Paint, PEACH_FIELD_experimental_backgroundPosition) : next.backgroundRecords;
    records.insert(records.end(), background.begin(), background.end());
  }
  if (next.mask || (old != slots_.end() && old->second.mask)) {
    const auto mask = next.mask ? next.mask->records : cssModelRecords(*style, StyleGroup::Rare, PEACH_FIELD_maskImage);
    records.insert(records.end(), mask.begin(), mask.end());
  }
  if (old != slots_.end()) for (const auto& oldSample : old->second.sampled) {
    if (std::ranges::any_of(records, [&](const auto& entry) { return entry.field == oldSample.field; })) continue;
    for (const auto& property : channels) {
      if (property.field != oldSample.field) continue;
      const auto* base = style->entry(property.group, property.field);
      if (base && base->unit == PEACH_STYLE_NUMBERS) {
        const auto model = cssModelRecords(*style, property.group, property.field);
        records.insert(records.end(), model.begin(), model.end());
      } else records.push_back(cssAnimatedValue(*style, property.field));
    }
  }
  if (running) active_.insert(slot);
  else active_.erase(slot);
  if (next.presented.empty()) presented_.erase(slot);
  else presented_.insert(slot);
  if (std::ranges::any_of(next.runs, [](const auto& run) {
    return run.animation.timeline.source > AnimationTimeline::Disabled;
  })) scroll_.insert(slot);
  else scroll_.erase(slot);
  if (next.runs.empty()) slots_.erase(slot);
  else slots_.insert_or_assign(slot, std::move(next));
  return records;
}

void CssAnimations::times(int slot, double time, const StyleQueries& queries,
                          std::vector<double>& result) const {
  const auto at = slots_.find(slot);
  if (at == slots_.end()) return;
  const auto& runs = at->second.runs;
  for (size_t index = 0; index < runs.size(); ++index) {
    const auto& run = runs[index];
    if (run.program || run.animation.timeline.source != AnimationTimeline::Time ||
        !queries.animationFrames(run.animation.name).chunk) continue;
    const auto& animation = run.animation;
    const auto& timing = animation.timing;
    const double duration = animation.iterations < 0 ? std::numeric_limits<double>::infinity()
        : timing.duration * animation.iterations;
    const double endTime = std::max(0.0, timing.delay + duration);
    const double remaining = run.start + endTime - run.pause.value_or(time);
    if (remaining <= 0) continue;
    result.insert(result.end(), {-1.0 - index, endTime, run.pause ? -1 : remaining});
  }
}

void CssAnimations::collectChanged(std::optional<uint64_t> revision, std::vector<int>& slots) {
  slots.assign(programChanges_.begin(), programChanges_.end());
  if (revision) for (const auto& [slot, animation] : slots_)
    if (animation.revision != *revision && !programChanges_.contains(slot)) slots.push_back(slot);
}

bool CssAnimations::moves(int slot, uint32_t field) const {
  const auto at = slots_.find(slot);
  return at != slots_.end() && std::ranges::any_of(at->second.tracks, [&](const auto& track) { return track.base.field == field; });
}

std::span<const peach_style_entry> CssAnimations::sampled(int slot) const {
  const auto at = slots_.find(slot);
  if (at == slots_.end()) return {};
  return at->second.sampled;
}

std::span<const peach_style_entry> CssAnimations::sampledPaint(int slot, uint32_t field) const {
  const auto at = slots_.find(slot);
  if (at == slots_.end()) return {};
  const auto& animation = at->second;
  if (field == PEACH_FIELD_boxShadow) return animation.shadowRecords;
  if (field == PEACH_FIELD_experimental_backgroundPosition) return animation.backgroundRecords;
  if (field == PEACH_FIELD_experimental_backgroundImage && animation.variableImages)
    return animation.variableImages->background.sampled;
  if (field == PEACH_FIELD_maskImage && animation.mask) return animation.mask->records;
  if (field == PEACH_FIELD_maskImage && animation.variableImages) return animation.variableImages->mask.sampled;
  return {};
}

std::optional<std::string_view> CssAnimations::sampledClip(int slot) const {
  const auto at = slots_.find(slot);
  if (at == slots_.end() || at->second.clipTracks.empty()) return {};
  return at->second.clip;
}

std::optional<TransformRecords> CssAnimations::transforms(int slot, size_t group) const {
  const auto at = slots_.find(slot);
  if (at != slots_.end() && at->second.transforms[group]) return *at->second.transforms[group];
  return {};
}

uint8_t CssAnimations::filters(int slot) const {
  const auto at = slots_.find(slot);
  return at == slots_.end() ? 0 : at->second.filters;
}

double CssAnimations::sampleChannel(const Run& run, double time, std::vector<double>& values, bool& settled) {
  if (run.program) {
    const auto& easing = run.program->animation.timing.curve;
    const double result = peach_motion::sampleWebKeyframes(values.data(), run.program->current(time),
                                                           easing.values.data(), easing.stepped, easing.linear);
    settled = run.program->paused || !run.program->rate || run.program->finished(time);
    return result;
  }
  if (run.animation.timeline.source == AnimationTimeline::Time) {
    values[0] = run.start + run.animation.timing.delay;
    return peach_motion::sampleLeaf(peach_motion::kCssKeyframes, values.data(), time, &settled);
  }
  settled = true;
  if (!run.progress) return values[5];
  const double iterations = run.animation.iterations;
  const auto& timing = run.animation.timing;
  const double interval = timing.duration * std::max(0.0, iterations);
  const double total = interval + timing.delay;
  values[0] = interval > 0 && total > 0 ? timing.delay / total : 0;
  values[1] = iterations > 0 ? (1 - values[0]) / iterations : 0;
  values[2] = std::max(0.0, iterations);
  values[4] = run.animation.fill | (run.progress->atEnd ? 2 : 0);
  values[8] = 0;
  bool ignored = false;
  return peach_motion::sampleLeaf(peach_motion::kCssKeyframes, values.data(), run.progress->value, &ignored);
}

bool CssAnimations::sampleTransforms(NodeAnimations& node, double time, double width, double height) {
  bool running = false;
  std::bitset<kTransformProperties.size()> written;
  for (auto& track : node.transformTracks) {
    bool settled = false;
    const auto& run = node.runs[track.run];
    const auto visible = sampleChannel(run, time, track.coverage, settled);
    running |= !settled;
    if (!visible) continue;
    auto& record = node.transforms[track.group];
    if (!record) record.emplace();
    if (track.segments.empty()) {
      *record = track.entries;
      for (size_t i = 0; i < track.components.size(); ++i)
        (*record)[i].value[0] = sampleChannel(run, time, track.components[i], settled);
    } else {
      const auto position = sampleChannel(run, time, track.position, settled);
      const size_t maxSegment = track.segments.size() - 1;
      const size_t segment = !std::isfinite(position) || position <= 0.0 ? 0
          : position >= double(maxSegment) ? maxSegment : static_cast<size_t>(position);
      const auto eased = sampleChannel(run, time, track.eased, settled);
      track.segments[segment].sample(*record, eased - segment, width, height);
    }
    written.set(track.group);
  }
  for (size_t group = 0; group < kTransformProperties.size(); ++group)
    if (!written[group]) node.transforms[group].reset();
  return running;
}

void CssAnimations::samplePresented(int slot, double time) {
  const auto at = slots_.find(slot);
  if (at == slots_.end()) return;
  auto& node = at->second;
  if (node.presentsTransform()) sampleTransforms(node, time);
  if (!node.presentsOpacity()) return;
  for (auto& track : node.tracks) {
    if (track.base.field != PEACH_FIELD_opacity) continue;
    bool settled = false;
    auto entry = track.base;
    if (sampleChannel(node.runs[track.run], time, track.coverage, settled)) {
      entry.unit = track.unit;
      entry.value[0] = sampleChannel(node.runs[track.run], time, track.channels[0], settled);
    }
    const auto found = std::ranges::find(node.sampled, PEACH_FIELD_opacity, &peach_style_entry::field);
    if (found == node.sampled.end()) node.sampled.push_back(entry);
    else *found = entry;
  }
}

void CssAnimations::present(CssHost& host, int slot, NodeAnimations& next, const NodeAnimations* old,
                            const ComputedStyle& style) {
  using Channels = std::vector<std::pair<peach_motion_property, const std::vector<double>*>>;
  // a frame that shows nothing of a run yet leaves its values with the start they were packed with
  const auto startsWith = [](const Run& run, std::vector<double>& values) {
    values[0] = run.start + run.animation.timing.delay;
    return &std::as_const(values);
  };
  // a run plays on the layer when only time drives it, from the frame that settles its start; the earliest end of a
  // presented run returns the node to frame sampling.
  double until = std::numeric_limits<double>::infinity();
  const auto timed = [&](const Run& run) {
    if (run.program || run.pause || !run.settled() || run.animation.timeline.source != AnimationTimeline::Time)
      return false;
    const auto& timing = run.animation.timing;
    if (run.animation.iterations >= 0)
      until = std::min(until, run.start + timing.delay + timing.duration * run.animation.iterations);
    return true;
  };
  // a percentage plays in points of the box, summed with the length on its axis
  const auto* box = host.doubles(slot);
  const std::array size{box[peach_scene::kWidth], box[peach_scene::kHeight]};
  std::array<std::vector<double>, 2> translations;
  next.presentedBox.reset();
  bool relative = false;
  const auto transforms = [&](Channels& channels) {
    if (next.transformTracks.empty()) return false;
    std::array<TransformTrack*, kTransformProperties.size()> byGroup{};
    for (auto& track : next.transformTracks) {
      if (byGroup[track.group] || !track.segments.empty() || !timed(next.runs[track.run])) return false;
      byGroup[track.group] = &track;
    }
    LayerTransform layer;
    for (size_t group = 0; group < kTransformProperties.size(); ++group) {
      auto* track = byGroup[group];
      if (!track) {
        if (!transformEntries(style.transforms[group]).empty()) return false;
        continue;
      }
      const size_t first = channels.size();
      for (size_t i = 0; i < track->entries.size(); ++i) {
        const auto unit = track->entries[i].unit;
        const auto property = layer.append(unit);
        if (!property) return false;
        const auto* values = startsWith(next.runs[track->run], track->components[i]);
        const auto extent = percentExtent(unit, size[0], size[1]);
        relative |= extent.has_value();
        const auto channel = std::ranges::find(channels, *property, &Channels::value_type::first);
        // only components of one track share the stops a sum needs
        if (channel - channels.begin() < ptrdiff_t(first)) return false;
        if (!extent && channel == channels.end()) {
          channels.push_back({*property, values});
          continue;
        }
        auto& sum = translations[*property == PEACH_MOTION_TRANSLATE_Y];
        const double prior = channel == channels.end() ? 0 : 1;
        if (channel == channels.end()) {
          sum = *values;
          channels.push_back({*property, &sum});
        } else if (channel->second != &sum) {
          sum = *channel->second;
          channel->second = &sum;
        }
        for (size_t stop = 0; stop < size_t(sum[7]); ++stop) {
          const size_t at = peach_motion::kCssKeyframeHeader + stop * peach_motion::kCssKeyframeStride + 1;
          sum[at] = prior * sum[at] + (*values)[at] * extent.value_or(1);
        }
      }
    }
    if (relative) next.presentedBox = size;
    return true;
  };
  const auto opacity = [&](Channels& channels) {
    const auto first = std::ranges::find(next.tracks, PEACH_FIELD_opacity, [](const Track& track) { return track.base.field; });
    if (first == next.tracks.end() || std::any_of(first + 1, next.tracks.end(),
          [](const Track& track) { return track.base.field == PEACH_FIELD_opacity; }) ||
        !timed(next.runs[first->run])) return false;
    channels.push_back({PEACH_MOTION_OPACITY, startsWith(next.runs[first->run], first->channels[0])});
    return true;
  };
  Channels channels;
  // a transition overrides the animation in the cascade and may start after this update.
  if (!style.transitions && host.canPresentCssLayerMotion()) {
    const auto before = until;
    if (Channels group; transforms(group)) channels = std::move(group);
    else until = before;
    const auto withTransforms = until;
    if (Channels group; opacity(group)) channels.insert(channels.end(), group.begin(), group.end());
    else until = withTransforms;
  }
  std::vector<peach_motion_property> presented;
  for (const auto& [property, values] : channels) {
    const peach_kernel_instruction leaf{peach_kernel_ir::kLeaf, peach_motion::kCssKeyframes, 0,
                                        peach_kernel_ir::kTime, 0};
    const peach_kernel kernel{&leaf, 1, values->data(), values->size()};
    const uint32_t output = 0;
    if (!host.presentMotion(slot, property, &kernel, &output, 1)) {
      for (const auto accepted : presented) host.presentMotion(slot, accepted, nullptr, nullptr, 0);
      presented.clear();
      break;
    }
    presented.push_back(property);
  }
  if (old) for (const auto property : old->presented)
    if (std::ranges::find(presented, property) == presented.end())
      host.presentMotion(slot, property, nullptr, nullptr, 0);
  next.presented = std::move(presented);
  next.presentedUntil = until;
}

bool CssAnimations::sample(NodeAnimations& node, double time, Slot slot, const double* box,
                           std::vector<Finish>& finishes, bool frame) {
  if (frame) for (auto& run : node.runs) {
    if (run.pause) continue;
    if (auto* program = run.program; !program) run.start += run.clock.late(time);
    else if (!program->paused) program->start += program->clock.late(time);
  }
  node.sampled.clear();
  node.opacityEffect = false;
  const auto sampleChannel = [&](size_t index, std::vector<double>& values, bool& settled) {
    return CssAnimations::sampleChannel(node.runs[index], time, values, settled);
  };
  bool running = false;
  for (const auto& run : node.runs) {
    auto* program = run.program;
    if (!program || program->paused || !program->rate) continue;
    const bool finished = program->finished(time);
    if (finished && program->takeFinish(true) && !program->transition) finishes.push_back({slot, program->id});
    running |= !finished;
  }
  node.dashOffset.reset();
  for (auto& track : node.tracks) {
    if (track.base.field == PEACH_FIELD_opacity && node.presentsOpacity()) {
      // a presented opacity plays on the layer; keep the un-animated base opacity as the
      // model so removed/backwards fill reveals the CSS base value at animation end.
      node.opacityEffect = true;
      node.sampled.push_back(track.base);
      continue;
    }
    bool settled = false;
    const auto visible = sampleChannel(track.run, track.coverage, settled);
    running |= !settled;
    auto found = std::ranges::find(node.sampled, track.base.field, &peach_style_entry::field);
    if (!visible && found != node.sampled.end()) continue;
    auto entry = track.base;
    if (visible) {
      node.opacityEffect |= track.base.field == PEACH_FIELD_opacity;
      if (auto& intervals = track.intervals) {
        const double position = sampleChannel(track.run, intervals->position, settled);
        const auto segment = static_cast<size_t>(std::clamp(position, 0.0, double(intervals->frames.size() - 2)));
        const double fraction = sampleChannel(track.run, intervals->eased, settled) - segment;
        const auto& from = intervals->frames[segment];
        const auto& to = intervals->frames[segment + 1];
        const bool mixedLength = (from.unit == PEACH_STYLE_POINT && to.unit == PEACH_STYLE_PERCENT) ||
            (from.unit == PEACH_STYLE_PERCENT && to.unit == PEACH_STYLE_POINT);
        if ((from.unit == to.unit && from.unit <= PEACH_STYLE_PERCENT) ||
            (mixedLength && (from.value[0] == 0 || to.value[0] == 0))) {
          entry.unit = from.value[0] == 0 ? to.unit : from.unit;
          for (size_t component = 0; component < 4; ++component)
            entry.value[component] = std::lerp(from.value[component], to.value[component], fraction);
        } else entry = fraction < .5 ? from : to;
      } else {
        entry.unit = track.unit;
        for (size_t at = 0; at < track.channels.size(); ++at) {
          if (track.channels[at].empty()) break;
          entry.value[at] = sampleChannel(track.run, track.channels[at], settled);
        }
      }
      if (track.premultiplied) {
        const double alpha = entry.value[3];
        for (size_t component = 0; component < 3; ++component)
          entry.value[component] = alpha > 0 ? std::clamp(entry.value[component] / alpha, 0.0, 1.0) : 0;
        entry.value[3] = std::clamp(alpha, 0.0, 1.0);
      }
    }
    if (entry.field == PEACH_FIELD_strokeDashoffset) {
      if (visible) node.dashOffset = LengthPair{entry.value[0], entry.value[1], entry.value[1] != 0};
      continue;
    }
    if (found == node.sampled.end()) node.sampled.push_back(entry);
    else *found = entry;
  }
  if (!node.shadowTracks.empty()) {
    auto layers = node.shadowBase;
    for (auto& track : node.shadowTracks) {
      bool settled = false;
      const auto visible = sampleChannel(track.run, track.coverage, settled);
      running |= !settled;
      if (!visible) continue;
      auto& intervals = track.intervals;
      const auto position = sampleChannel(track.run, intervals.position, settled);
      const auto segment = static_cast<size_t>(std::clamp(position, 0.0, double(intervals.frames.size() - 2)));
      const auto progress = sampleChannel(track.run, intervals.eased, settled) - segment;
      layers = interpolateCssShadows(intervals.frames[segment], intervals.frames[segment + 1], progress);
    }
    node.shadowRecords = shadowRecords(layers, {});
  }
  double positions[kCssFilters.size()]{}, eased[kCssFilters.size()]{};
  for (auto& track : node.filterTracks) {
    bool settled = false;
    const auto visible = sampleChannel(track.run, track.coverage, settled);
    running |= !settled;
    if (!visible) continue;
    positions[track.group] = sampleChannel(track.run, track.position, settled);
    eased[track.group] = sampleChannel(track.run, track.eased, settled);
  }
  for (size_t group = 0; group < kCssFilters.size(); ++group)
    if (node.filters & (1u << group))
      node.sampled.push_back({kCssFilters[group].first, PEACH_STYLE_NUMBER, {positions[group], eased[group], 1, 0}});
  if (!node.clipTracks.empty()) {
    std::string clip = node.clipBase;
    for (auto& track : node.clipTracks) {
      bool settled = false;
      const auto visible = sampleChannel(track.run, track.coverage, settled);
      running |= !settled;
      if (!visible) continue;
      const auto position = sampleChannel(track.run, track.position, settled);
      const auto segment = static_cast<size_t>(std::clamp(position, 0.0, double(track.frames.size() - 2)));
      const auto progress = sampleChannel(track.run, track.eased, settled);
      clip = interpolateClipPath(track.frames[segment], track.frames[segment + 1], progress - segment);
    }
    node.clipChanged = clip != node.clip;
    node.clip = std::move(clip);
  }
  if (!node.positionTracks.empty()) {
    auto background = node.backgroundBase;
    auto mask = node.mask ? node.mask->base : decltype(background){};
    for (auto& track : node.positionTracks) {
      bool settled = false;
      const auto visible = sampleChannel(track.run, track.coverage, settled);
      running |= !settled;
      if (!visible) continue;
      const auto position = sampleChannel(track.run, track.position, settled);
      const auto segment = static_cast<size_t>(std::clamp(position, 0.0, double(track.frames.size() - 2)));
      const auto progress = sampleChannel(track.run, track.eased, settled) - segment;
      const auto& from = track.frames[segment];
      const auto& to = track.frames[segment + 1];
      auto& axis = (track.mask ? mask : background)[track.axis];
      for (size_t i = 0; i < axis.size(); ++i)
        axis[i] = {std::lerp(from[i].points, to[i].points, progress),
                   std::lerp(from[i].percent, to[i].percent, progress),
                   std::lerp(from[i].negativePercent, to[i].negativePercent, progress)};
    }
    node.backgroundChanged = node.hasBackgroundPosition &&
        (node.backgroundRecords.empty() || background != node.background);
    if (node.backgroundChanged) {
      node.backgroundRecords = backgroundPositionRecords(background);
      node.background = std::move(background);
    }
    if (node.mask) {
      auto& model = *node.mask;
      model.changed = model.records.empty() || mask != model.current;
      if (model.changed) {
        model.records = maskPositionRecords(*model.paint, mask);
        model.current = std::move(mask);
      }
    }
  }
  // a presented transform plays on the layer: frames neither sample it nor wait on it.
  if (!node.presentsTransform() || !frame) {
    const bool transformsRunning = sampleTransforms(node, time, box[peach_scene::kWidth], box[peach_scene::kHeight]);
    if (!node.presentsTransform()) running |= transformsRunning;
  }
  if (auto* images = node.variableImages.get()) {
    Variables::Values overrides;
    for (auto& track : images->tracks) {
      bool settled = false;
      const auto visible = sampleChannel(track.run, track.coverage, settled);
      running |= !settled;
      if (!visible) continue;
      const auto value = sampleChannel(track.run, track.values, settled);
      if (!track.colors.empty()) {
        const auto at = static_cast<size_t>(std::clamp(value, 0.0, double(track.colors.size() - 2)));
        overrides.insert_or_assign(track.name, mixedValue(track.colors[at], track.colors[at + 1], value - at, true));
        continue;
      }
      auto kind = ValueTokenKind::Number;
      std::string suffix;
      switch (track.unit) {
        case QuantityKind::Point: kind = ValueTokenKind::Dimension; suffix = "px"; break;
        case QuantityKind::Angle: kind = ValueTokenKind::Dimension; suffix = "deg"; break;
        case QuantityKind::Percent: kind = ValueTokenKind::Percentage; break;
        case QuantityKind::Number: break;
      }
      const auto spelling = cssNumber(value) + (kind == ValueTokenKind::Percentage ? "%" : suffix);
      overrides.insert_or_assign(track.name,
          std::make_shared<ValueTokens>(ValueTokens{{kind, std::move(suffix), value, spelling}}));
    }
    const LookupVariable lookup = [&](std::string_view name) {
      if (const auto at = overrides.find(name); at != overrides.end()) return at->second;
      return images->queries->customValue(images->node, name);
    };
    const FindVariableRegistration registration = [&](std::string_view name) {
      return images->queries->registration(name);
    };
    const auto resolve = [&](VariableImage& image, const auto& records) {
      image.sampled = image.model;
      if (!image.source || overrides.empty()) return;
      const auto& source = *image.source;
      ValueDependencies dependencies;
      ComputedPaint paint;
      if (auto value = substituteValue(source.source, lookup, {}, source.environment, registration, dependencies))
        if (auto sampled = records(paint, source, *value, dependencies.bits)) image.sampled = std::move(*sampled);
    };
    resolve(images->background, [](auto& paint, const auto& source, const auto& value, auto& reads) -> std::optional<Records> {
      auto image = applyBackgroundImage(paint, source.shorthand, value, source.lengths, reads, source.color, source.dark);
      return image ? std::optional(std::move(image->records)) : std::nullopt;
    });
    resolve(images->mask, [&](auto& paint, const auto& source, const auto& value, auto& reads) -> std::optional<Records> {
      if (!applyMask(paint, source.shorthand ? "mask" : "mask-image", value, nullptr, source.lengths, reads,
                     source.color, source.dark, true)) return {};
      // later longhands set the rest, so only the image is taken from the value
      auto masked = *images->paint;
      masked.mask[ComputedPaint::MaskImage] = std::move(paint.mask[ComputedPaint::MaskImage]);
      return node.mask ? maskPositionRecords(masked, node.mask->current) : maskRecords(masked);
    });
    if (node.mask && images->mask.source) {
      node.mask->records = images->mask.sampled;
      node.mask->changed = true;
    }
  }
  return running;
}

bool CssAnimations::advance(CssHost& host, double time, std::vector<int>& transformSlots) {
  bool layout = false, transform = false;
  std::vector<Finish> finishes;
  const auto update = [&](int slot) {
    auto& run = slots_.at(slot);
    const bool opacityEffect = run.opacityEffect;
    const auto dashOffset = run.dashOffset;
    const bool running = sample(run, time, slot, host.doubles(slot), finishes, true);
    if (run.opacityEffect != opacityEffect && !host.drawnBySvg(slot))
      host.setZeroStacking(slot, run.opacityEffect, static_cast<uint8_t>(peach_paint::ZeroStacking::AnimatedOpacity));
    if (!run.transformTracks.empty() && !run.presentsTransform()) transformSlots.push_back(slot);
    if (!run.sampled.empty()) {
      host.apply(slot, run.sampled, layout, transform);
    }
    if (!run.shadowRecords.empty()) host.apply(slot, run.shadowRecords, layout, transform);
    if (run.dashOffset != dashOffset) host.setAnimatedDashOffset(slot, run.dashOffset);
    if (run.clipChanged) {
      const auto clip = clipRecords(run.clip);
      host.apply(slot, clip, layout, transform);
    }
    if (run.backgroundChanged) {
      host.apply(slot, run.backgroundRecords, layout, transform);
    }
    if (run.mask && run.mask->changed) {
      host.apply(slot, run.mask->records, layout, transform);
    }
    if (run.variableImages) {
      if (run.variableImages->background.source)
        host.apply(slot, run.variableImages->background.sampled, layout, transform);
      if (run.variableImages->mask.source && !run.mask)
        host.apply(slot, run.variableImages->mask.sampled, layout, transform);
    }
    if (run.unsettled && std::ranges::all_of(run.runs, &Run::settled)) {
      present(host, slot, run, &run, *std::exchange(run.unsettled, nullptr));
      if (!run.presented.empty()) {
        presented_.insert(slot);
        if (run.presentsOpacity()) {
          for (const auto& track : run.tracks) {
            if (track.base.field != PEACH_FIELD_opacity) continue;
            const auto found = std::ranges::find(run.sampled, PEACH_FIELD_opacity, &peach_style_entry::field);
            if (found != run.sampled.end()) *found = track.base;
            else run.sampled.push_back(track.base);
            const peach_style_entry base[] = {track.base};
            host.apply(slot, base, layout, transform);
            break;
          }
        }
      }
    }
    return running;
  };
  // a viewport capture needs the current core state, including animations already playing on layers.
  const bool canPresent = presented_.empty() || host.canPresentCssLayerMotion();
  std::erase_if(presented_, [&](int slot) {
    auto& node = slots_.at(slot);
    const auto* box = host.doubles(slot);
    const bool resized = node.presentedBox &&
        *node.presentedBox != std::array{box[peach_scene::kWidth], box[peach_scene::kHeight]};
    if (canPresent && !resized && time + 34 < node.presentedUntil) return false;
    for (const auto property : node.presented) host.presentMotion(slot, property, nullptr, nullptr, 0);
    node.presented.clear();
    active_.insert(slot);
    return true;
  });
  const bool hasScroll = !scroll_.empty();
  std::erase_if(active_, [&](int slot) { return (!hasScroll || !scroll_.contains(slot)) && !update(slot); });
  for (int slot : scroll_) {
    bool changed = false;
    for (auto& run : slots_.at(slot).runs) {
      if (run.animation.timeline.source <= AnimationTimeline::Disabled || (run.pause && run.progress)) continue;
      const auto progress = timelineProgress(host, slot, run.animation.timeline);
      changed |= progress != run.progress;
      run.progress = progress;
    }
    if (!(changed || active_.contains(slot))) continue;
    if (update(slot)) active_.insert(slot);
    else active_.erase(slot);
  }
  // the handles preserve registration order for effects finishing in the same tick.
  static_assert(std::is_trivially_copyable_v<Finish>);
  if (finishes.size() > 1) {
    std::qsort(finishes.data(), finishes.size(), sizeof(Finish), [](const void* a, const void* b) {
      const uint32_t l = static_cast<const Finish*>(a)->id;
      const uint32_t r = static_cast<const Finish*>(b)->id;
      return l < r ? -1 : (l > r ? 1 : 0);
    });
  }
  for (const auto& finish : finishes) host.animationFinished(finish.slot, finish.id, time);
  if (!active_.empty())
    host.requestFrame();
  return layout;
}

}  // namespace peach_core_impl
#endif

#include "css_transition.h"

#ifndef PEACH_NO_CSS_CASCADE

#include "css_host.h"
#include "../../animation/kernel.h"
#include "../../animation/motion.h"
#include "css_filter_motion.h"
#include "../style/peach_core_closure_fields.h"

#include <algorithm>
#include <bit>
#include <cmath>

namespace peach_core_impl {
namespace {

using namespace peach::css;

constexpr std::pair<uint32_t, std::string_view> fields[] = {
  {PEACH_FIELD_strokeDashoffset, "stroke-dashoffset"},
  {PEACH_FIELD_opacity, "opacity"}, {PEACH_FIELD_backgroundColor, "background-color"},
  {PEACH_FIELD_color, "color"},
  {PEACH_FIELD_borderColor, "border-color"}, {PEACH_FIELD_borderTopColor, "border-top-color"},
  {PEACH_FIELD_borderRightColor, "border-right-color"}, {PEACH_FIELD_borderBottomColor, "border-bottom-color"},
  {PEACH_FIELD_borderLeftColor, "border-left-color"},
  {PEACH_FIELD_borderWidth, "border-width"}, {PEACH_FIELD_borderTopWidth, "border-top-width"},
  {PEACH_FIELD_borderRightWidth, "border-right-width"}, {PEACH_FIELD_borderBottomWidth, "border-bottom-width"},
  {PEACH_FIELD_borderLeftWidth, "border-left-width"},
  {PEACH_FIELD_borderTopLeftRadius, "border-top-left-radius"},
  {PEACH_FIELD_borderTopRightRadius, "border-top-right-radius"},
  {PEACH_FIELD_borderBottomRightRadius, "border-bottom-right-radius"},
  {PEACH_FIELD_borderBottomLeftRadius, "border-bottom-left-radius"},
  {PEACH_FIELD_outlineColor, "outline-color"}, {PEACH_FIELD_outlineWidth, "outline-width"},
  {PEACH_FIELD_outlineStyle, "outline-style"}, {PEACH_FIELD_outlineOffset, "outline-offset"},
  {PEACH_FIELD_minWidth, "min-width"}, {PEACH_FIELD_maxWidth, "max-width"},
  {PEACH_FIELD_minHeight, "min-height"}, {PEACH_FIELD_maxHeight, "max-height"},
  {PEACH_FIELD_rowGap, "row-gap"}, {PEACH_FIELD_columnGap, "column-gap"},
  {PEACH_FIELD_width, "width"},
  {PEACH_FIELD_height, "height"}, {PEACH_FIELD_left, "left"}, {PEACH_FIELD_top, "top"},
  {PEACH_FIELD_right, "right"}, {PEACH_FIELD_bottom, "bottom"},
  {PEACH_FIELD_paddingTop, "padding-top"}, {PEACH_FIELD_paddingRight, "padding-right"},
  {PEACH_FIELD_paddingBottom, "padding-bottom"}, {PEACH_FIELD_paddingLeft, "padding-left"},
  {PEACH_FIELD_marginTop, "margin-top"}, {PEACH_FIELD_marginRight, "margin-right"},
  {PEACH_FIELD_marginBottom, "margin-bottom"}, {PEACH_FIELD_marginLeft, "margin-left"},
  {PEACH_FIELD_display, "display"}, {PEACH_FIELD_contentVisibility, "content-visibility"},
};

bool borderSideColor(uint32_t field) {
  return field == PEACH_FIELD_borderTopColor || field == PEACH_FIELD_borderRightColor ||
      field == PEACH_FIELD_borderBottomColor || field == PEACH_FIELD_borderLeftColor;
}

bool borderSideWidth(uint32_t field) {
  return field == PEACH_FIELD_borderTopWidth || field == PEACH_FIELD_borderRightWidth ||
      field == PEACH_FIELD_borderBottomWidth || field == PEACH_FIELD_borderLeftWidth;
}

bool radius(uint32_t field) {
  return field == PEACH_FIELD_borderTopLeftRadius || field == PEACH_FIELD_borderTopRightRadius ||
      field == PEACH_FIELD_borderBottomRightRadius || field == PEACH_FIELD_borderBottomLeftRadius;
}

bool isColor(uint32_t field) {
  return field == PEACH_FIELD_backgroundColor || field == PEACH_FIELD_borderColor ||
      field == PEACH_FIELD_color || field == PEACH_FIELD_outlineColor || borderSideColor(field);
}

Color mixColors(const double* first, const double* last, double progress) {
  const auto alpha = std::lerp(first[3], last[3], progress);
  if (!std::isfinite(alpha) || alpha <= 0) return Color{0, 0, 0, 0};
  Color color{0, 0, 0, std::clamp(alpha, 0.0, 1.0)};
  for (size_t i = 0; i < 3; ++i) {
    const double channel = std::lerp(first[i] * first[3], last[i] * last[3], progress) / alpha;
    color[i] = std::isfinite(channel) ? std::clamp(channel, 0.0, 1.0) : 0.0;
  }
  return color;
}

bool zeroInitial(uint32_t field) {
  return field == PEACH_FIELD_paddingTop || field == PEACH_FIELD_paddingRight ||
      field == PEACH_FIELD_paddingBottom || field == PEACH_FIELD_paddingLeft ||
      field == PEACH_FIELD_marginTop || field == PEACH_FIELD_marginRight ||
      field == PEACH_FIELD_marginBottom || field == PEACH_FIELD_marginLeft;
}

const peach_style_entry* authored(const ComputedStyle& style, uint32_t field) {
  for (const auto group : {StyleGroup::Box, StyleGroup::Paint, StyleGroup::Inherited})
    if (const auto* entry = style.entry(group, field)) return entry;
  return nullptr;
}

peach_style_entry modelValue(const ComputedStyle& style, uint32_t field) {
  if (const auto* value = authored(style, field)) return *value;
  return {field, PEACH_STYLE_UNSET, {}};
}

Color currentColor(const ComputedStyle& style) {
  const auto* color = authored(style, PEACH_FIELD_color);
  if (color && color->unit == PEACH_STYLE_NUMBER)
    return {color->value[0], color->value[1], color->value[2], color->value[3]};
  return {0, 0, 0, 1};
}

}  // namespace

Records cssModelRecords(const ComputedStyle& style, StyleGroup group, uint32_t field) {
  if (const auto* entry = style.entry(group, field)) {
    const auto& entries = style.group(group).entries;
    return {entry, entry + peach_style_store::styleSpan(entry, entries.data() + entries.size() - entry)};
  }
  return {{field, PEACH_STYLE_UNSET, {}}};
}

namespace {
// a settled value keeps its payload words, so a calc() length reaches layout whole
Records settledModel(const ComputedStyle& style, uint32_t field) {
  for (const auto group : {StyleGroup::Box, StyleGroup::Paint, StyleGroup::Inherited})
    if (style.entry(group, field)) return cssModelRecords(style, group, field);
  return {{field, PEACH_STYLE_UNSET, {}}};
}
}  // namespace

peach_style_entry cssAnimatedValue(const ComputedStyle& style, uint32_t field) {
  if (field == PEACH_FIELD_strokeDashoffset) {
    const auto offset = style.svgPaint ? style.svgPaint->dashOffset.value_or(LengthPair{}) : LengthPair{};
    return {field, PEACH_STYLE_POINT, {offset.points, offset.percent, 0, 0}};
  }
  auto value = modelValue(style, field);
  if (value.unit == PEACH_STYLE_UNSET) {
    const auto fallback = borderSideColor(field) ? PEACH_FIELD_borderColor :
        borderSideWidth(field) ? PEACH_FIELD_borderWidth : radius(field) ? PEACH_FIELD_borderRadius : 0;
    if (fallback) {
      value = modelValue(style, fallback);
      value.field = field;
    }
  }
  if (radius(field) && value.unit != PEACH_STYLE_POINT)
    return {field, PEACH_STYLE_POINT, {value.value[0], 0, value.value[0], 0}};
  if (value.unit != PEACH_STYLE_UNSET) return value;
  if (field == PEACH_FIELD_opacity) return {field, PEACH_STYLE_NUMBER, {1, 0, 0, 0}};
  if (field == PEACH_FIELD_contentVisibility)
    return {field, PEACH_STYLE_NUMBER, {PEACH_ENUM_contentVisibility_visible, 0, 0, 0}};
  if (field == PEACH_FIELD_backgroundColor || field == PEACH_FIELD_borderWidth ||
      field == PEACH_FIELD_outlineWidth || field == PEACH_FIELD_outlineOffset || borderSideWidth(field))
    return {field, PEACH_STYLE_NUMBER, {}};
  if (zeroInitial(field)) return {field, PEACH_STYLE_POINT, {}};
  if (isColor(field)) {
    const auto color = currentColor(style);
    return {field, PEACH_STYLE_NUMBER, {color[0], color[1], color[2], color[3]}};
  }
  return value;
}

namespace {
bool sameValue(const peach_style_entry& a, const peach_style_entry& b) {
  return a.unit == b.unit && std::equal(std::begin(a.value), std::end(a.value), b.value);
}

bool displayNone(const peach_style_entry& value) {
  return value.unit == PEACH_STYLE_NUMBER && value.value[0] == PEACH_ENUM_display_none;
}

bool discreteVisibility(uint32_t field) {
  return field == PEACH_FIELD_display || field == PEACH_FIELD_contentVisibility;
}

bool hidesBoxOrContents(const peach_style_entry& value) {
  return value.field == PEACH_FIELD_display ? displayNone(value) :
      value.value[0] == PEACH_ENUM_contentVisibility_hidden;
}

bool interpolates(const peach_style_entry& a, const peach_style_entry& b) {
  return a.unit == b.unit && !discreteVisibility(a.field) && a.field != PEACH_FIELD_outlineStyle &&
      (a.unit == PEACH_STYLE_NUMBER || a.unit == PEACH_STYLE_POINT || a.unit == PEACH_STYLE_PERCENT);
}

}  // namespace

double cssTransitionProgress(const StyleTiming& timing, double anchor, double time) {
  if (timing.duration == 0) return time < anchor ? 0 : 1;
  if (!timing.curve.linear.empty()) {
    if (time < anchor) return 0;
    if (time >= anchor + timing.duration) return 1;
    return peach_motion::sampleLinearEasing(timing.curve.linear, (time - anchor) / timing.duration);
  }
  const double params[peach_motion::kLeafParams]{
    anchor, 0, 1, timing.duration,
    timing.curve.values[0], timing.curve.values[1], timing.curve.values[2], timing.curve.values[3], 0,
  };
  bool settled = false;
  const auto kind = timing.curve.stepped ? peach_motion::kStepped : peach_motion::kTimed;
  return peach_motion::sampleLeaf(kind, params, time, &settled);
}

double cssReversingFactor(double progress, double factor) {
  const double raw = std::abs(progress * factor + (1 - factor));
  return std::isfinite(raw) ? std::clamp(raw, 0.0, 1.0) : 1.0;
}

double CssTransitions::Window::progress(double time) const {
  return cssTransitionProgress(timing, anchor, time);
}

void CssTransitions::Window::shorten(double time, const Window& previous) {
  factor = cssReversingFactor(previous.progress(time), previous.factor);
  timing.duration *= factor;
  if (timing.delay < 0) timing.delay *= factor;
  anchor = time + timing.delay;
}

peach_style_entry CssTransitions::Tween::sample(double time) const {
  const auto pos = window.progress(time);
  if (!window.active(time)) return settled.empty() ? target : settled.front();
  if (discreteVisibility(from.field)) {
    if (hidesBoxOrContents(from) && !hidesBoxOrContents(target)) return time >= window.anchor ? target : from;
    if (hidesBoxOrContents(target) && !hidesBoxOrContents(from)) return from;
  }
  if (discrete) return pos < .5 ? from : target;
  peach_style_entry entry = from;
  if (isColor(entry.field)) {
    const auto color = mixColors(from.value, target.value, pos);
    std::ranges::copy(color, entry.value);
  } else {
    const unsigned components = radius(entry.field) ? 4 : entry.field == PEACH_FIELD_strokeDashoffset ? 2 : 1;
    for (size_t i = 0; i < components; ++i) entry.value[i] = std::lerp(from.value[i], target.value[i], pos);
    if (entry.field == PEACH_FIELD_opacity) entry.value[0] = std::clamp(entry.value[0], 0.0, 1.0);
  }
  return entry;
}

Records CssTransitions::update(CssHost& host, int slot, double time, const ComputedStyle* before, const ComputedStyle& after,
                               bool& transformChanged, const ComputedStyle* starting,
                               bool ancestorHidden, bool ancestorWasHidden, bool vectorShape, uint8_t animated,
                               uint8_t& filtered, Records& filterRecords) {
  const auto previous = slots_.find(slot);
  const Tween* runningDisplay = nullptr;
  if (previous != slots_.end() && (starting || (before && displayNone(cssAnimatedValue(*before, PEACH_FIELD_display))))) {
    const auto running = std::ranges::find_if(previous->second, [](const Tween& tween) {
      return tween.target.field == PEACH_FIELD_display;
    });
    if (running != previous->second.end()) runningDisplay = &*running;
  }
  const bool visiblyExiting = runningDisplay && !ancestorWasHidden && !displayNone(runningDisplay->sample(time));
  const bool useStarting = starting && !visiblyExiting;
  if (useStarting) before = starting;
  if (!before || (!after.transitions && previous == slots_.end() && !transforms_.contains(slot) &&
                  !filters_.contains(slot) && !shadows_.contains(slot))) return {};
  const auto previousDisplay = cssAnimatedValue(*before, PEACH_FIELD_display);
  const auto nextDisplay = cssAnimatedValue(after, PEACH_FIELD_display);
  const auto displayTiming = after.transitions ? after.transitions->find("display") : std::nullopt;
  const bool keepDisplay = displayTiming && displayTiming->allowDiscrete &&
      displayTiming->delay + displayTiming->duration > 0;
  const bool wasHidden = !useStarting && (ancestorWasHidden ||
      (displayNone(previousDisplay) && !visiblyExiting));
  const bool hidden = ancestorHidden || wasHidden || (displayNone(nextDisplay) && !keepDisplay);
  std::vector<Tween> next;
  Records records;
  transformChanged = updateTransforms(host, slot, time, before, after, hidden, vectorShape);
  if (!vectorShape) {
    filtered = updateFilters(slot, time, *before, after, hidden, useStarting, animated, filterRecords);
    updateShadows(slot, time, *before, after, hidden, records);
  }
  for (const auto& [field, name] : fields) {
    if (vectorShape ? field != PEACH_FIELD_strokeDashoffset && field != PEACH_FIELD_opacity && field != PEACH_FIELD_color
                    : field == PEACH_FIELD_strokeDashoffset) continue;
    auto target = cssAnimatedValue(after, field);
    const Tween* running = nullptr;
    if (previous != slots_.end()) {
      const auto it = std::ranges::find_if(previous->second,
          [field](const Tween& tween) { return tween.target.field == field; });
      if (it != previous->second.end()) running = &*it;
    }
    const auto prior = cssAnimatedValue(*before, field);
    if (!running && sameValue(prior, target)) continue;
    const auto timing = after.transitions ? after.transitions->find(name, after.text().rtl) : std::nullopt;
    const bool active = running && running->window.active(time);
    const auto from = active ? running->sample(time) : prior;
    const bool discrete = !interpolates(from, target);
    auto settled = settledModel(after, field);
    if (!timing || hidden || (discrete && !timing->allowDiscrete)) {
      if (running) records.insert(records.end(), settled.begin(), settled.end());
      continue;
    }
    if (active && sameValue(running->target, target)) {
      auto& tween = next.emplace_back(*running);
      tween.settled = settled;
      records.push_back(tween.sample(time));
      continue;
    }
    if (sameValue(prior, target) || sameValue(from, target) || timing->delay + timing->duration <= 0) {
      if (running) records.insert(records.end(), settled.begin(), settled.end());
      continue;
    }
    Window window(*timing, time);
    auto reverseStart = prior;
    if (active && sameValue(running->reverseStart, target)) {
      window.shorten(time, running->window);
      reverseStart = running->target;
    }
    if (!window.active(time)) {
      if (running) records.insert(records.end(), settled.begin(), settled.end());
      continue;
    }
    auto& tween = next.emplace_back(Tween{from, target, reverseStart, std::move(settled), window, discrete});
    records.push_back(tween.sample(time));
  }
  if (next.empty()) slots_.erase(slot);
  else slots_.insert_or_assign(slot, std::move(next));
  return records;
}

bool CssTransitions::updateTransforms(CssHost& host, int slot, double time, const ComputedStyle* before,
                                     const ComputedStyle& after, bool hidden, bool vectorShape) {
  auto old = transforms_.find(slot);
  if (!before || (!after.transitions && old == transforms_.end())) return false;
  TransformTweens next;
  const auto* box = host.doubles(slot);
  const double width = box[peach_scene::kWidth], height = box[peach_scene::kHeight];
  bool active = false;
  for (size_t group = 0; group < kTransformProperties.size(); ++group) {
    auto timing = after.transitions ? after.transitions->find(kTransformProperties[group]) : std::nullopt;
    if (!timing || hidden) continue;
    const auto& prior = before->transforms[group];
    const auto& target = after.transforms[group];
    auto* running = old != transforms_.end() && old->second[group] &&
        old->second[group]->window.active(time) ? &*old->second[group] : nullptr;
    if (running && sameTransforms(running->target, target)) {
      running->sample(time, width, height);
      next[group] = std::move(*running);
      active = true;
      continue;
    }
    if (sameTransforms(prior, target) || timing->duration + timing->delay <= 0) continue;
    auto from = transformEntries(prior);
    if (running) {
      running->sample(time, width, height);
      from = running->sampled;
    }
    auto interpolation = interpolateTransforms(from, transformEntries(target));
    if (!timing->allowDiscrete && !interpolation.interpolates(width, height)) continue;
    Window window(*timing, time);
    auto reverseStart = prior;
    if (running && sameTransforms(running->reverseStart, target)) {
      window.shorten(time, running->window);
      reverseStart = running->target;
    }
    if (!window.active(time)) continue;
    auto& tween = next[group].emplace(TransformTween{
      std::move(interpolation), target,
      std::move(reverseStart), window, {},
    });
    tween.sample(time, width, height);
    active = true;
  }
  if (!active && old == transforms_.end()) return false;
  // the layer must own the whole transform. keep compositions with static
  // components or other animations on the frame sampler.
  size_t groups = 0;
  for (size_t i = 0; i < next.size(); ++i)
    if (next[i] || !transformEntries(after.transforms[i]).empty()) ++groups;
  const bool eligible = groups == 1 && !after.animations && !vectorShape;
  for (size_t i = 0; i < next.size(); ++i) {
    if (next[i]) {
      if (eligible && next[i]->presented) continue;
      next[i]->pending = eligible;
      next[i]->presented = 0;
    }
    if (old != transforms_.end() && old->second[i]) old->second[i]->stop(host, slot);
  }
  if (active) transforms_.insert_or_assign(slot, std::move(next));
  else if (old != transforms_.end()) transforms_.erase(old);
  return true;
}

void CssTransitions::TransformTween::sample(double time, double width, double height) {
  interpolation.sample(sampled, window.progress(time), width, height);
}

void CssTransitions::TransformTween::stop(CssHost& host, int slot) {
  pending = false;
  while (presented) {
    const auto property = static_cast<peach_motion_property>(std::countr_zero(presented));
    host.presentMotion(slot, property, nullptr, nullptr, 0);
    presented &= presented - 1;
  }
}

void CssTransitions::TransformTween::present(CssHost& host, int slot, double width, double height) {
  pending = false;
  presentedBox.reset();
  const auto& timing = window.timing;
  if (interpolation.direct != interpolation.from.size() || interpolation.direct != interpolation.to.size() ||
      timing.duration <= 0 || timing.curve.stepped || !timing.curve.linear.empty() ||
      !host.canPresentCssLayerMotion()) return;
  LayerTransform layer;
  struct Motion { peach_motion_property property; double from, to; };
  std::vector<Motion> motions;
  for (size_t i = 0; i < interpolation.direct; ++i) {
    const auto unit = interpolation.from[i].unit;
    const auto property = layer.append(unit);
    if (!property) return;
    const auto extent = percentExtent(unit, width, height);
    if (extent) presentedBox = {width, height};
    auto motion = std::ranges::find(motions, *property, &Motion::property);
    if (motion == motions.end()) motion = motions.insert(motion, {*property, 0, 0});
    motion->from += interpolation.from[i].value[0] * extent.value_or(1);
    motion->to += interpolation.to[i].value[0] * extent.value_or(1);
  }
  for (const auto& motion : motions) {
    const auto& curve = timing.curve.values;
    const double values[peach_motion::kLeafParams]{
      window.anchor, motion.from, motion.to, timing.duration,
      curve[0], curve[1], curve[2], curve[3], 0,
    };
    const peach_kernel_instruction leaf{peach_kernel_ir::kLeaf, peach_motion::kTimed, 0, peach_kernel_ir::kTime, 0};
    const peach_kernel kernel{&leaf, 1, values, std::size(values)};
    const uint32_t output = 0;
    if (!host.presentMotion(slot, motion.property, &kernel, &output, 1)) {
      stop(host, slot);
      return;
    }
    presented |= 1u << motion.property;
  }
}

void CssTransitions::stopPresentation(CssHost& host, int slot) {
  if (const auto it = transforms_.find(slot); it != transforms_.end())
    for (auto& group : it->second) if (group) group->stop(host, slot);
}

std::optional<TransformRecords> CssTransitions::transforms(int slot, size_t group) const {
  const auto at = transforms_.find(slot);
  if (at != transforms_.end() && at->second[group]) return at->second[group]->sampled;
  return {};
}

namespace {
void appendFilter(Records& records, uint32_t field, std::string_view value) {
  if (value.empty()) records.push_back({field, PEACH_STYLE_UNSET, {}});
  else {
    const auto encoded = textRecord(field, value);
    records.insert(records.end(), encoded.begin(), encoded.end());
  }
}
}  // namespace

void CssTransitions::FilterTween::append(uint32_t field, double time, Records& records) const {
  const bool active = window.active(time);
  const auto progress = window.progress(time);
  if (discrete) appendFilter(records, field, active && progress < .5 ? from : target);
  else records.push_back({field, PEACH_STYLE_NUMBER, {progress, active ? 0.0 : 1.0, 0, 0}});
}

uint8_t CssTransitions::updateFilters(int slot, double time, const ComputedStyle& before,
                                      const ComputedStyle& after, bool hidden, bool starting,
                                      uint8_t animated, Records& records) {
  auto old = filters_.find(slot);
  if (!after.transitions && old == filters_.end()) return 0;
  FilterTweens next;
  uint8_t presenting = 0;
  for (size_t index = 0; index < kCssFilters.size(); ++index) {
    const auto [field, name] = kCssFilters[index];
    const auto target = cssFilterValue(after, field);
    const auto prior = cssFilterValue(before, field);
    auto* running = old != filters_.end() && old->second[index] &&
        old->second[index]->window.active(time) ? &*old->second[index] : nullptr;
    const auto timing = after.transitions ? after.transitions->find(name, after.text().rtl) : std::nullopt;
    if (hidden || !timing || (animated & (1u << index))) {
      if (running && !(animated & (1u << index))) appendFilter(records, field, target);
      continue;
    }
    if (running && running->target == target) {
      presenting |= 1u << index;
      next[index] = std::move(*running);
      continue;
    }
    const bool discrete = prior.find("url(") != std::string_view::npos ||
        target.find("url(") != std::string_view::npos;
    if (prior == target || (discrete && !timing->allowDiscrete) || timing->duration + timing->delay <= 0) {
      if (running) appendFilter(records, field, target);
      continue;
    }
    Window window(*timing, time);
    std::string reverseStart(prior);
    if (running && running->reverseStart == target) {
      window.shorten(time, running->window);
      reverseStart = running->target;
    }
    if (!window.active(time)) {
      if (running) appendFilter(records, field, target);
      continue;
    }
    const auto from = running && running->discrete && running->window.progress(time) < .5
        ? std::string_view(running->from) : prior;
    auto& tween = next[index].emplace(FilterTween{std::string(from), std::string(target),
        std::move(reverseStart), window, discrete});
    if (!discrete) {
      if (starting) appendFilter(records, field, prior);
      appendFilter(records, field, "~" + std::string(target));
    }
    tween.append(field, time, records);
    presenting |= 1u << index;
  }
  if (presenting) filters_.insert_or_assign(slot, std::move(next));
  else if (old != filters_.end()) filters_.erase(old);
  return presenting;
}

std::vector<ShadowValue> cssShadowValues(const ComputedStyle& style) {
  if (!style.shadows) return {};
  auto layers = *style.shadows;
  const auto color = currentColor(style);
  for (auto& layer : layers) if (!layer.color) layer.color = color;
  return layers;
}

namespace {
bool compatibleShadows(std::span<const ShadowValue> a, std::span<const ShadowValue> b) {
  for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
    if (a[i].inset != b[i].inset) return false;
  return true;
}

void appendShadows(Records& records, std::span<const ShadowValue> layers) {
  const auto encoded = shadowRecords(layers, {});
  records.insert(records.end(), encoded.begin(), encoded.end());
}
}  // namespace

std::vector<ShadowValue> interpolateCssShadows(std::span<const ShadowValue> from,
    std::span<const ShadowValue> target, double progress) {
  if (progress == 0 || progress == 1 || !compatibleShadows(from, target)) {
    const auto selected = progress < .5 ? from : target;
    return {selected.begin(), selected.end()};
  }
  std::vector<ShadowValue> layers;
  layers.reserve(std::max(from.size(), target.size()));
  for (size_t i = 0; i < std::max(from.size(), target.size()); ++i) {
    const ShadowValue& a = i < from.size() ? from[i] : ShadowValue{};
    const ShadowValue& b = i < target.size() ? target[i] : ShadowValue{};
    const auto first = a.color.value_or(Color{}), last = b.color.value_or(Color{});
    auto& layer = layers.emplace_back();
    layer.inset = i < from.size() ? a.inset : b.inset;
    layer.x = std::lerp(a.x, b.x, progress);
    layer.y = std::lerp(a.y, b.y, progress);
    layer.blur = std::max(0.0, std::lerp(a.blur, b.blur, progress));
    layer.spread = std::lerp(a.spread, b.spread, progress);
    layer.color = mixColors(first.data(), last.data(), progress);
  }
  return layers;
}

std::vector<ShadowValue> CssTransitions::ShadowTween::sample(double time) const {
  return window.active(time) ? interpolateCssShadows(from, target, window.progress(time)) : target;
}

void CssTransitions::updateShadows(int slot, double time, const ComputedStyle& before,
                                  const ComputedStyle& after, bool hidden, Records& records) {
  const auto old = shadows_.find(slot);
  if (old == shadows_.end() && !before.shadows && !after.shadows) return;
  const auto timing = !hidden && after.transitions ? after.transitions->find("box-shadow") : std::nullopt;
  const auto* running = old != shadows_.end() && old->second.window.active(time) ? &old->second : nullptr;
  auto target = cssShadowValues(after);
  if (running && timing && running->target == target) {
    appendShadows(records, running->sample(time));
    return;
  }
  auto prior = cssShadowValues(before);
  if (timing && timing->duration + timing->delay > 0 && prior != target) {
    auto from = running ? running->sample(time) : prior;
    const bool discrete = !compatibleShadows(from, target);
    Window window(*timing, time);
    if (running && running->reverseStart == target) {
      window.shorten(time, running->window);
      prior = running->target;
    }
    if (from != target && window.active(time) && (!discrete || timing->allowDiscrete)) {
      const auto& tween = shadows_.insert_or_assign(slot, ShadowTween{
          std::move(from), std::move(target), std::move(prior), window}).first->second;
      appendShadows(records, tween.sample(time));
      return;
    }
  }
  if (old != shadows_.end()) {
    appendShadows(records, target);
    shadows_.erase(old);
  }
}

bool CssTransitions::moves(int slot, uint32_t field) const {
  const auto at = slots_.find(slot);
  return at != slots_.end() && std::ranges::any_of(at->second, [&](const auto& tween) { return tween.target.field == field; });
}

void CssTransitions::overlaySampled(int slot, double time, Records& entries) const {
  const auto at = slots_.find(slot);
  if (at == slots_.end()) return;
  for (const auto& tween : at->second) {
    const auto sample = tween.sample(time);
    const auto found = std::ranges::find(entries, sample.field, &peach_style_entry::field);
    if (found == entries.end()) entries.push_back(sample);
    else *found = sample;
  }
}

void CssTransitions::motions(int slot, std::vector<CssMotion>& out) const {
  const auto add = [&](std::string_view name, const Window& window) {
    const auto& [duration, delay, curve, discrete] = window.timing;
    out.push_back({name, window.anchor - delay, delay, duration, 1, {}, true, window.clock.set()});
  };
  if (const auto found = slots_.find(slot); found != slots_.end())
    for (const auto& tween : found->second) {
      const auto field = tween.target.field;
      // each side has a tween of its own, and only longhands name an event
      if (field == PEACH_FIELD_borderColor || field == PEACH_FIELD_borderWidth) continue;
      add(std::ranges::find(fields, field, &std::pair<uint32_t, std::string_view>::first)->second, tween.window);
    }
  if (const auto found = transforms_.find(slot); found != transforms_.end())
    for (size_t group = 0; group < kTransformProperties.size(); ++group)
      if (const auto& tween = found->second[group]) add(kTransformProperties[group], tween->window);
  if (const auto found = filters_.find(slot); found != filters_.end())
    for (size_t index = 0; index < kCssFilters.size(); ++index)
      if (const auto& tween = found->second[index]) add(kCssFilters[index].second, tween->window);
  if (const auto found = shadows_.find(slot); found != shadows_.end()) add("box-shadow", found->second.window);
}

void CssTransitions::times(int slot, double time, std::vector<double>& result) const {
  const auto append = [&](double property, const Window& window) {
    if (!window.active(time)) return;
    result.insert(result.end(), {property, std::max(0.0, window.timing.delay + window.timing.duration),
                                 window.anchor + window.timing.duration - time});
  };
  if (const auto at = slots_.find(slot); at != slots_.end())
    for (const auto& tween : at->second) append(tween.target.field, tween.window);
  if (const auto at = transforms_.find(slot); at != transforms_.end())
    for (size_t group = 0; group < at->second.size(); ++group)
      if (const auto& tween = at->second[group]) append(group, tween->window);
  if (const auto at = filters_.find(slot); at != filters_.end())
    for (size_t index = 0; index < at->second.size(); ++index)
      if (const auto& tween = at->second[index]) append(kCssFilters[index].first, tween->window);
  if (const auto at = shadows_.find(slot); at != shadows_.end()) append(PEACH_FIELD_boxShadow, at->second.window);
}

bool CssTransitions::cancel(CssHost& host, int slot, bool& layout, bool& transform) {
  Records records;
  if (const auto it = slots_.find(slot); it != slots_.end()) {
    for (const auto& tween : it->second)
      records.insert(records.end(), tween.settled.begin(), tween.settled.end());
    slots_.erase(it);
    if (!records.empty()) host.apply(slot, records, layout, transform);
  }
  stopPresentation(host, slot);
  const bool hadTransform = !transforms_.empty() && transforms_.erase(slot) > 0;
  if (const auto it = filters_.find(slot); it != filters_.end()) {
    records.clear();
    for (size_t index = 0; index < it->second.size(); ++index) {
      const auto& group = it->second[index];
      if (!group) continue;
      if (group->discrete) appendFilter(records, kCssFilters[index].first, group->target);
      else records.push_back({kCssFilters[index].first, PEACH_STYLE_NUMBER, {1.0, 1.0, 0, 0}});
    }
    filters_.erase(it);
    if (!records.empty()) host.apply(slot, records, layout, transform);
  }
  if (const auto it = shadows_.find(slot); it != shadows_.end()) {
    records.clear();
    appendShadows(records, it->second.target);
    shadows_.erase(it);
    host.apply(slot, records, layout, transform);
  }
  return hadTransform;
}

bool CssTransitions::advance(CssHost& host, double time, std::vector<int>& transformSlots) {
  bool layout = false, transform = false;
  Records records;
  for (auto it = slots_.begin(); it != slots_.end();) {
    auto& [slot, tweens] = *it;
    records.clear();
    std::erase_if(tweens, [&](auto& tween) {
      if (tween.window.runs(time)) {
        records.push_back(tween.sample(time));
        return false;
      }
      records.insert(records.end(), tween.settled.begin(), tween.settled.end());
      return true;
    });
    if (!records.empty()) {
      host.apply(slot, records, layout, transform);
    }
    if (tweens.empty()) it = slots_.erase(it);
    else ++it;
  }
  for (auto it = transforms_.begin(); it != transforms_.end();) {
    auto& [slot, groups] = *it;
    transformSlots.push_back(slot);
    bool active = false;
    for (auto& group : groups) {
      if (!group) continue;
      if (group->window.runs(time)) {
        const auto* box = host.doubles(slot);
        const double width = box[peach_scene::kWidth], height = box[peach_scene::kHeight];
        if (group->presented && !host.canPresentCssLayerMotion()) group->stop(host, slot);
        if (group->presented && group->presentedBox && *group->presentedBox != std::array{width, height}) {
          group->stop(host, slot);
          group->pending = true;
        }
        if (group->pending && group->window.clock.settled()) group->present(host, slot, width, height);
        // layout, hit testing and script reads need the current position even while the layer animates.
        group->sample(time, width, height);
        active = true;
      } else {
        group->stop(host, slot);
        group.reset();
      }
    }
    if (active) ++it;
    else it = transforms_.erase(it);
  }
  for (auto it = filters_.begin(); it != filters_.end();) {
    auto& [slot, groups] = *it;
    records.clear();
    bool active = false;
    for (size_t index = 0; index < groups.size(); ++index) {
      auto& group = groups[index];
      if (!group) continue;
      const bool running = group->window.runs(time);
      group->append(kCssFilters[index].first, time, records);
      if (running) active = true;
      else group.reset();
    }
    host.apply(slot, records, layout, transform);
    if (active) ++it;
    else it = filters_.erase(it);
  }
  for (auto it = shadows_.begin(); it != shadows_.end();) {
    auto& [slot, tween] = *it;
    const bool running = tween.window.runs(time);
    records.clear();
    appendShadows(records, tween.sample(time));
    host.apply(slot, records, layout, transform);
    if (running) ++it;
    else it = shadows_.erase(it);
  }
  if (active())
    host.requestFrame();
  return layout;
}
}  // namespace peach_core_impl
#endif

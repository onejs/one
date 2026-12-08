#include "value_background.h"

#include "../peach_core_closure_fields.h"

#include <algorithm>
#include <cmath>

namespace peach::css {
namespace {

using Kind = ValueTokenKind;
using Paint = ComputedPaint;
using Layers = Paint::Layers;

constexpr std::array<std::string_view, Paint::BackgroundCount> backgroundProperties{
  "background-size", "background-position", "background-repeat", "background-origin",
  "background-clip", "background-attachment", "background-position-x", "background-position-y",
};
constexpr std::array<std::string_view, Paint::BackgroundCount> backgroundInitial{
  "auto", "0% 0%", "repeat", "padding-box", "border-box", "scroll", "0%", "0%",
};
constexpr std::array<uint32_t, Paint::PositionX> backgroundFields{
  PEACH_FIELD_experimental_backgroundSize, PEACH_FIELD_experimental_backgroundPosition,
  PEACH_FIELD_experimental_backgroundRepeat, PEACH_FIELD_backgroundOrigin, PEACH_FIELD_backgroundClip,
  PEACH_FIELD_backgroundAttachment,
};
constexpr std::array<std::string_view, Paint::MaskCount> maskProperties{
  "mask-image", "mask-size", "mask-position", "mask-repeat", "mask-origin", "mask-clip",
  "mask-mode", "mask-composite",
};
constexpr std::array<std::string_view, Paint::MaskCount> maskInitial{
  "none", "auto", "0% 0%", "repeat", "border-box", "border-box", "match-source", "add",
};

char lower(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + ('a' - 'A')) : c; }

std::string lowercase(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), lower);
  return text;
}

bool word(ValueView value, std::string_view word) {
  return value.size() == 1 && value.front().kind == Kind::Ident && cssEqual(value.front().text, word);
}

std::string join(const Layers& values, std::string_view delimiter) {
  std::string result;
  for (size_t i = 0; i < values.size(); ++i) {
    if (i) result += delimiter;
    result += values[i];
  }
  return result;
}

std::vector<ValueView> parts(ValueView value, Kind separator) {
  std::vector<ValueView> result;
  for (;;) {
    const auto end = valueSeparator(value, separator);
    result.push_back(trimValue(value.first(end)));
    if (end == value.size()) return result;
    value = value.subspan(end + 1);
  }
}

std::vector<ValueView> components(ValueView value) {
  std::vector<ValueView> result;
  while (!(value = trimValue(value)).empty()) {
    size_t count = 1;
    const auto kind = value.front().kind;
    if (kind == Kind::Function || kind == Kind::OpenParen || kind == Kind::OpenSquare || kind == Kind::OpenBrace) {
      const auto closer = kind == Kind::OpenSquare ? Kind::CloseSquare :
                          kind == Kind::OpenBrace ? Kind::CloseBrace : Kind::CloseParen;
      const auto end = valueSeparator(value.subspan(1), closer);
      if (end == value.size() - 1 || value[end + 1].kind != closer) return {};
      count = end + 2;
    }
    result.push_back(value.first(count));
    value = value.subspan(count);
  }
  return result;
}

bool geometry(std::string_view value) {
  return value == "border-box" || value == "padding-box" || value == "content-box";
}

bool repeat(std::string_view value) {
  return value == "repeat" || value == "no-repeat" || value == "repeat-x" ||
         value == "repeat-y" || value == "round" || value == "space";
}

std::string lengthText(const LengthPair& value, bool nonNegative) {
  if (!value.relative) return cssNumber(nonNegative ? std::max(0.0, value.points) : value.points) + "px";
  if (value.points == 0)
    return cssNumber(nonNegative ? std::max(0.0, value.percent) : value.percent) + "%";
  return "calc(" + cssNumber(value.percent) + "% " + (value.points < 0 ? "- " : "+ ") +
         cssNumber(std::abs(value.points)) + "px)";
}

bool hasPositionComparison(std::span<const ValueView> terms) {
  for (const auto term : terms)
    for (const auto& token : term)
      if (token.kind == Kind::Function &&
          (cssEqual(token.text, "min") || cssEqual(token.text, "max") ||
           cssEqual(token.text, "clamp") || cssEqual(token.text, "sign")))
        return true;
  return false;
}

std::string positionText(const LengthPair& positive, const LengthPair& negative) {
  if (positive.percent == negative.percent) return lengthText(positive, false);
  const std::string_view comparison = positive.percent < negative.percent ? "min" : "max";
  auto basis = std::string(comparison) + '(' + cssNumber(positive.percent) + "%," + cssNumber(negative.percent) + "%)";
  if (positive.points == 0 || positive.points != negative.points) return basis;
  return "calc(" + basis + (positive.points < 0 ? " - " : " + ") + cssNumber(std::abs(positive.points)) + "px)";
}

std::optional<std::string> layoutLayer(size_t property, std::span<const ValueView> terms,
                                       const LengthContext& lengths, uint32_t& reads,
                                       bool mask = false) {
  if (terms.empty()) return {};
  if (property == Paint::Position) {
    const auto value = positionValue(terms, lengths, reads, !mask);
    if (!value) return {};
    // the painter knows the tile size, so keep both outcomes of percentage comparisons.
    const auto negative = !mask && hasPositionComparison(terms)
        ? positionValue(terms, lengths, reads, true, PercentageBasis::Negative) : value;
    if (!negative) return {};
    return positionText((*value)[0], (*negative)[0]) + ' ' + positionText((*value)[1], (*negative)[1]);
  }
  if (property == Paint::PositionX || property == Paint::PositionY) {
    const bool x = property == Paint::PositionX;
    const auto resolve = [&](PercentageBasis basis) -> std::optional<LengthPair> {
      if (terms.size() == 1) return positionAxis(terms[0], lengths, reads, x, basis);
      if (terms.size() != 2) return {};
      const bool end = word(terms[0], x ? "right" : "bottom");
      if (!end && !word(terms[0], x ? "left" : "top")) return {};
      const auto value = lengthPair(terms[1], lengths, reads, basis);
      if (!value) return {};
      return end ? LengthPair{-value->points, 100 - value->percent, true} : *value;
    };
    const auto value = resolve(PercentageBasis::Positive);
    if (!value) return {};
    const auto negative = hasPositionComparison(terms) ? resolve(PercentageBasis::Negative) : value;
    if (!negative) return {};
    return positionText(*value, *negative);
  }
  if (terms.size() > 2) return {};
  const auto first = lowercase(serializeValue(terms[0]));
  if (property == Paint::Size) {
    if (first == "cover" || first == "contain") return terms.size() == 1 ? std::optional(first) : std::nullopt;
    Layers sizes;
    for (const auto term : terms) {
      if (word(term, "auto")) sizes.emplace_back("auto");
      else {
        if (term.size() == 1 && term.front().number < 0) return {};
        const auto size = lengthPair(term, lengths, reads);
        if (!size) return {};
        sizes.push_back(lengthText(*size, true));
      }
    }
    return join(sizes, " ");
  }
  if (property == Paint::Repeat && repeat(first)) {
    if (terms.size() == 1) return first;
    const auto second = lowercase(serializeValue(terms[1]));
    if (first != "repeat-x" && first != "repeat-y" && second != "repeat-x" && second != "repeat-y" && repeat(second))
      return first + ' ' + second;
  }
  if (property == Paint::Clip && terms.size() == 2 &&
      ((word(terms[0], "border-area") && word(terms[1], "text")) ||
       (word(terms[0], "text") && word(terms[1], "border-area")))) return "border-area text";
  if (terms.size() != 1) return {};
  if (property == Paint::Attachment && (first == "local" || first == "scroll" || first == "fixed")) return first;
  if (property == Paint::Origin && geometry(first)) return first;
  if (property == Paint::Clip && (geometry(first) || first == "text" || first == "border-area")) return first;
  return {};
}

std::string colorHex(const Color& color) {
  constexpr std::string_view hex = "0123456789abcdef";
  std::string result = "#";
  for (double c : color) {
    auto byte = static_cast<unsigned>(std::round(std::clamp(c, 0.0, 1.0) * 255));
    result.push_back(hex[byte >> 4]);
    result.push_back(hex[byte & 15]);
  }
  return result;
}

std::optional<std::string> gradient(ValueView value, const LengthContext& lengths, uint32_t& reads,
                                    const Color& current, bool dark) {
  if (value.size() < 3 || value.front().kind != Kind::Function || value.back().kind != Kind::CloseParen) return {};
  std::string name = value.front().text;
  const auto lowerName = lowercase(name);
  if (lowerName != "linear-gradient" && lowerName != "radial-gradient" && lowerName != "conic-gradient" &&
      lowerName != "repeating-linear-gradient" && lowerName != "repeating-radial-gradient" &&
      lowerName != "repeating-conic-gradient") return {};
  const auto terms = components(value.subspan(1, value.size() - 2));
  if (terms.empty()) return {};
  const bool conic = lowerName.ends_with("conic-gradient");
  Layers output;
  bool modernColor = false, descriptorColor = false, interpolation = false;
  size_t comma = terms.size();
  for (auto term : terms) {
    const auto kind = term.front().kind;
    auto text = serializeValue(term);
    if (kind == Kind::Comma && comma == terms.size()) comma = output.size();
    if (comma == terms.size()) {
      if (word(term, "in")) interpolation = true;
      else {
        uint32_t ignored = 0;
        descriptorColor |= resolveColor(term, current, dark, ignored).has_value();
      }
    }
    if (kind == Kind::Function) {
      const auto function = lowercase(term.front().text);
      modernColor |= function == "color" || function == "color-mix" || function == "lab" ||
                     function == "lch" || function == "oklab" || function == "oklch";
      if (function == "color-mix" || function == "light-dark") {
        auto color = resolveColor(term, current, dark, reads);
        if (!color) return {};
        text = colorHex(*color);
      } else if (conic && (descriptorColor || comma != terms.size())) {
        if (auto math = parseMath(term)) {
          for (auto& instruction : math->instructions()) {
            if (instruction.unit != MathUnit::Percent) continue;
            instruction.unit = MathUnit::Deg;
            instruction.value *= 3.6;
          }
          const auto angle = evaluateMath(*math, lengths, reads);
          if (!angle || angle->kind != QuantityKind::Angle || !std::isfinite(angle->value)) return {};
          text = cssNumber(angle->value) + "deg";
        }
      } else if (auto length = lengthPair(term, lengths, reads)) {
        text = lengthText(*length, false);
      } else if (auto angle = angleValue(term, lengths, reads)) {
        text = cssNumber(*angle) + "rad";
      }
    } else if (word(term, "currentcolor")) {
      text = colorHex(current);
    } else if (kind == Kind::Ident && term.size() == 1 && term.front().text.size() > 14 &&
               cssEqual(term.front().text.substr(0, 14), "-apple-system-")) {
      if (auto color = resolveColor(term, current, dark, reads)) text = colorHex(*color);
    } else if (kind == Kind::Dimension && !cssEqual(term.front().text, "px")) {
      if (auto length = pointValue(term, lengths, reads)) {
        if (conic && (descriptorColor || comma != terms.size())) return {};
        text = cssNumber(*length) + "px";
      }
    }
    output.push_back(std::move(text));
  }
  if (comma == terms.size() || !comma || comma + 1 == output.size()) return {};
  if (modernColor && !interpolation) {
    if (descriptorColor) output.insert(output.begin(), {"in oklab", ","});
    else output.insert(output.begin() + comma, "in oklab");
  }
  return name + '(' + join(output, " ") + ')';
}

std::array<std::string, 2> positionAxes(std::string_view value) {
  int depth = 0;
  for (size_t i = 0; i < value.size(); ++i) {
    const char ch = value[i];
    if (ch == '(') ++depth;
    if (ch == ')') --depth;
    if (ch == ' ' && depth == 0) return {std::string(value.substr(0, i)), std::string(value.substr(i + 1))};
  }
  return {std::string(value), "0%"};
}

std::optional<std::string> imageValue(ValueView value, const LengthContext& lengths, uint32_t& reads,
                                      const Color& current, bool dark) {
  if (word(value, "none")) return "none";
  if ((value.size() == 1 && value.front().kind == Kind::Url) ||
      (value.size() >= 3 && value.front().kind == Kind::Function && cssEqual(value.front().text, "url"))) {
    const auto args = value.size() == 1 ? value : trimValue(value.subspan(1, value.size() - 2));
    if (args.size() != 1 || (args.front().kind != Kind::Url && args.front().kind != Kind::String)) return {};
    if (args.front().text.empty()) return "none";
    std::string url = "@";
    for (char c : args.front().text) {
      if (c == '\r') url += "%0D";
      else if (c == '\n') url += "%0A";
      else if (c == '\t') url += "%09";
      else url += c;
    }
    return url;
  }
  return gradient(value, lengths, reads, current, dark);
}

}  // namespace

BackgroundPositionAxis backgroundPositionAxis(const ComputedPaint* frame, const ComputedPaint* base, size_t axis) {
  BackgroundPositionAxis positions;
  if (frame) {
    const auto& explicitAxis = frame->background[Paint::PositionX + axis];
    for (const auto& entry : explicitAxis)
      positions.push_back(peach_style_store::parseBackgroundPositionComponent(entry).value_or(
          peach_style_store::BackgroundPositionComponent{}));
    if (positions.empty()) for (const auto& entry : frame->background[Paint::Position])
      positions.push_back(peach_style_store::parseBackgroundPositionComponent(positionAxes(entry)[axis]).value_or(
          peach_style_store::BackgroundPositionComponent{}));
  }
  if (positions.empty()) positions.emplace_back();
  BackgroundPositionAxis layers;
  if (base && base->visibleLayers) {
    for (size_t index : *base->visibleLayers) layers.push_back(positions[index % positions.size()]);
  } else {
    const size_t count = base ? base->backgroundLayers : 1;
    for (size_t index = 0; index < count; ++index) layers.push_back(positions[index % positions.size()]);
  }
  return layers;
}

static Layers positionLayers(const std::array<BackgroundPositionAxis, 2>& axes) {
  const auto render = [](const auto& p) {
    return positionText({p.points, p.percent, p.percent != 0},
                        {p.points, p.negativePercent, p.negativePercent != 0});
  };
  Layers positions;
  for (size_t index = 0; index < axes[0].size(); ++index)
    positions.push_back(render(axes[0][index]) + ' ' + render(axes[1][index]));
  return positions;
}

Records backgroundPositionRecords(const std::array<BackgroundPositionAxis, 2>& axes) {
  const auto positions = positionLayers(axes);
  if (positions.empty()) return {{PEACH_FIELD_experimental_backgroundPosition, PEACH_STYLE_UNSET, {}}};
  return textRecord(PEACH_FIELD_experimental_backgroundPosition, join(positions, ", "));
}

BackgroundPositionAxis maskPositionAxis(const ComputedPaint* frame, const ComputedPaint& base, size_t axis) {
  BackgroundPositionAxis positions;
  if (frame) for (const auto& layer : frame->mask[Paint::MaskPosition]) {
    positions.push_back(peach_style_store::parseBackgroundPositionComponent(positionAxes(layer)[axis]).value_or(
        peach_style_store::BackgroundPositionComponent{}));
  }
  if (positions.empty()) positions.emplace_back();
  BackgroundPositionAxis layers;
  for (size_t i = 0; i < base.mask[Paint::MaskImage].size(); ++i)
    layers.push_back(positions[i % positions.size()]);
  return layers;
}

Records maskPositionRecords(const ComputedPaint& paint, const std::array<BackgroundPositionAxis, 2>& axes) {
  return maskRecords(paint, positionLayers(axes)).value_or(Records{{PEACH_FIELD_maskImage, PEACH_STYLE_UNSET, {}}});
}

bool applyBackgroundLonghand(ComputedPaint& paint, std::string_view name, ValueView value,
                             const ComputedPaint* parent, const LengthContext& lengths, uint32_t& reads) {
  if (name == "background-blend-mode") {
    Layers blends;
    if (word(value, "inherit")) {
      if (parent) blends = parent->backgroundBlends;
    } else if (!word(value, "initial") && !word(value, "unset")) {
      for (const auto layer : parts(value, Kind::Comma)) {
        auto keyword = lowercase(serializeValue(layer));
        if (!peach_style_store::backgroundBlendMode(keyword)) return true;
        blends.push_back(std::move(keyword));
      }
    }
    paint.backgroundBlends = std::move(blends);
    return true;
  }
  const auto match = std::find(backgroundProperties.begin(), backgroundProperties.end(), name);
  if (match == backgroundProperties.end()) return false;
  const size_t property = match - backgroundProperties.begin();
  const bool axis = property == Paint::PositionX || property == Paint::PositionY;
  if (word(value, "inherit")) {
    if (axis && parent && parent->background[property].empty() && !parent->background[Paint::Position].empty()) {
      auto& entries = paint.background[property];
      entries.clear();
      for (const auto& layer : parent->background[Paint::Position])
        entries.push_back(positionAxes(layer)[property == Paint::PositionY]);
    } else paint.background[property] = parent ? parent->background[property] : Layers{};
    if (axis && paint.background[property].empty()) paint.background[property] = {"0%"};
    if (property == Paint::Position)
      for (auto i : {Paint::PositionX, Paint::PositionY})
        paint.background[i] = parent ? parent->background[i] : Layers{};
    return true;
  }
  const bool reset = word(value, "initial") || word(value, "unset");
  Layers result;
  if (!reset) {
    for (auto layer : parts(value, Kind::Comma)) {
      auto serialized = layoutLayer(property, components(layer), lengths, reads);
      if (!serialized) return false;
      result.push_back(std::move(*serialized));
    }
  } else if (axis) result = {"0%"};
  if (property == Paint::Position) {
    paint.background[Paint::PositionX].clear();
    paint.background[Paint::PositionY].clear();
  }
  paint.background[property] = std::move(result);
  return true;
}

std::optional<BackgroundImage> applyBackgroundImage(
    ComputedPaint& paint, bool shorthand, ValueView value, const LengthContext& lengths,
    uint32_t& reads, const Color& current, bool dark) {
  const auto field = PEACH_FIELD_experimental_backgroundImage;
  const bool reset = word(value, "initial") || word(value, "unset");
  const auto layers = reset ? std::vector<ValueView>{} : parts(value, Kind::Comma);
  BackgroundImage result{{{field, PEACH_STYLE_LIST, {}}}, shorthand ? std::optional<Color>(Color{}) : std::nullopt, {}};
  struct Layer { std::string image; std::array<std::string, Paint::PositionX> layout; };
  std::vector<Layer> parsed;
  for (size_t i = 0; i < layers.size(); ++i) {
    auto& layer = parsed.emplace_back();
    const auto terms = components(layers[i]);
    if (terms.empty()) return {};
    std::array<std::vector<ValueView>, Paint::PositionX> settings;
    bool size = false, seenImage = false, hasColor = false;
    for (const auto part : terms) {
      const auto text = lowercase(serializeValue(part));
      if (auto image = imageValue(part, lengths, reads, current, dark)) {
        if (seenImage || (!shorthand && terms.size() != 1)) return {};
        seenImage = true;
        if (*image != "none") layer.image = std::move(*image);
      } else if (!shorthand) return {};
      else if (geometry(text)) {
        auto& origin = settings[Paint::Origin];
        auto& clip = settings[Paint::Clip];
        (origin.empty() ? origin : clip).push_back(part);
      } else if (text == "text" || text == "border-area") settings[Paint::Clip].push_back(part);
      else if (repeat(text)) settings[Paint::Repeat].push_back(part);
      else if (text == "scroll" || text == "local" || text == "fixed") settings[Paint::Attachment].push_back(part);
      else if (text == "/") {
        if (size || settings[Paint::Position].empty()) return {};
        size = true;
      } else if (auto color = resolveColor(part, current, dark, reads)) {
        if (hasColor || i + 1 != layers.size()) return {};
        result.color = color;
        result.colorSource = part;
        hasColor = true;
      } else settings[size ? Paint::Size : Paint::Position].push_back(part);
    }
    if (size && settings[Paint::Size].empty()) return {};
    if (settings[Paint::Clip].empty()) settings[Paint::Clip] = settings[Paint::Origin];
    for (size_t property = 0; property < settings.size(); ++property) {
      if (settings[property].empty()) continue;
      auto value = layoutLayer(property, settings[property], lengths, reads);
      if (!value) return {};
      layer.layout[property] = std::move(*value);
    }
  }
  std::vector<size_t> visible;
  for (size_t i = 0; i < parsed.size(); ++i) {
    if (parsed[i].image.empty()) continue;
    visible.push_back(i);
    auto record = textRecord(field, parsed[i].image);
    result.records.insert(result.records.end(), record.begin(), record.end());
  }
  result.records.front().value[0] = visible.size();
  paint.visibleLayers = std::move(visible);
  paint.backgroundLayers = std::max(size_t(1), layers.size());
  if (shorthand) {
    paint.background = {};
    for (size_t p = 0; p < backgroundFields.size(); ++p) {
      if (std::none_of(parsed.begin(), parsed.end(), [p](const Layer& layer) { return !layer.layout[p].empty(); })) continue;
      for (const auto& layer : parsed)
        paint.background[p].push_back(layer.layout[p].empty() ? std::string(backgroundInitial[p]) : layer.layout[p]);
    }
  }
  return result;
}

std::vector<Records> backgroundRecords(const ComputedPaint& paint) {
  std::vector<Records> result;
  for (size_t i = 0; i < backgroundFields.size(); ++i) {
    const auto& layers = paint.background[i];
    if (i == Paint::Position && (!paint.background[Paint::PositionX].empty() || !paint.background[Paint::PositionY].empty())) {
      const auto& x = paint.background[Paint::PositionX];
      const auto& y = paint.background[Paint::PositionY];
      Layers positions;
      const size_t count = paint.visibleLayers ? paint.visibleLayers->size() : std::max({layers.size(), x.size(), y.size()});
      for (size_t n = 0; n < count; ++n) {
        const size_t index = paint.visibleLayers ? (*paint.visibleLayers)[n] : n;
        const auto axes = positionAxes(layers.empty() ? backgroundInitial[Paint::Position] : layers[index % layers.size()]);
        positions.push_back((x.empty() ? axes[0] : x[index % x.size()]) + ' ' +
                            (y.empty() ? axes[1] : y[index % y.size()]));
      }
      if (!positions.empty()) result.push_back(textRecord(backgroundFields[i], join(positions, ", ")));
      continue;
    }
    if (layers.empty()) continue;
    Layers visible;
    if (paint.visibleLayers) {
      for (const auto index : *paint.visibleLayers) visible.push_back(layers[index % layers.size()]);
    } else if (i != Paint::Clip && i != Paint::Attachment) visible = layers;
    if (i == Paint::Clip || i == Paint::Attachment)
      visible.push_back(layers[(paint.backgroundLayers - 1) % layers.size()]);
    if (!visible.empty()) result.push_back(textRecord(backgroundFields[i], join(visible, ", ")));
  }
  const auto& blends = paint.backgroundBlends;
  if (!blends.empty()) {
    Layers visible;
    if (paint.visibleLayers) {
      for (const auto index : *paint.visibleLayers) visible.push_back(blends[index % blends.size()]);
    } else visible = blends;
    if (!visible.empty()) result.push_back(textRecord(PEACH_FIELD_backgroundBlendMode, join(visible, ", ")));
  }
  return result;
}

bool applyBorderImage(ComputedPaint& paint, std::string_view name, ValueView value,
                      const ComputedPaint* parent, const LengthContext& lengths, uint32_t& reads,
                      const Color& current, bool dark) {
  using ImageWidth = peach_style_store::border::ImageWidth;
  using ImageRepeat = peach_style_store::border::ImageRepeat;
  enum Property { Source, Slice, Width, Outset, Repeat, Count };
  constexpr std::array<std::string_view, Count> names{
    "border-image-source", "border-image-slice", "border-image-width", "border-image-outset", "border-image-repeat",
  };
  const bool shorthand = name == "border-image";
  const auto found = std::find(names.begin(), names.end(), name);
  if (!shorthand && found == names.end()) return false;
  const auto property = static_cast<Property>(found - names.begin());
  const BorderImageValues initial;
  auto next = shorthand ? initial : paint.borderImage.value_or(initial);
  if (word(value, "inherit") || word(value, "initial") || word(value, "unset")) {
    const auto& source = word(value, "inherit") && parent && parent->borderImage ? *parent->borderImage : initial;
    if (shorthand) next = source;
    else if (property == Source) next.source = source.source;
    else if (property == Slice) {
      next.slices = source.slices;
      next.fill = source.fill;
    } else if (property == Width) next.widths = source.widths;
    else if (property == Outset) next.outsets = source.outsets;
    else next.repeat = source.repeat;
    paint.borderImage = std::move(next);
    return true;
  }
  const auto terms = components(value);
  if (terms.empty()) return false;
  std::array<std::vector<ValueView>, Count> settings;
  auto side = Slice;
  for (const auto term : terms) {
    if (!shorthand) {
      settings[property].push_back(term);
      continue;
    }
    if (term.size() == 1 && term.front().kind == Kind::Delim && term.front().text == "/") {
      if (settings[Slice].empty() || side == Outset) return false;
      side = side == Slice ? Width : Outset;
    } else if (word(term, "stretch") || word(term, "repeat") || word(term, "round") || word(term, "space")) {
      settings[Repeat].push_back(term);
    } else if (term.front().kind == Kind::Url || term.front().kind == Kind::Function || word(term, "none")) {
      if (auto image = imageValue(term, lengths, reads, current, dark)) settings[Source].push_back(term);
      else settings[side].push_back(term);
    } else settings[side].push_back(term);
  }
  if (side != Slice && settings[side].empty()) return false;
  for (size_t index = 0; index < settings.size(); ++index) {
    const auto& terms = settings[index];
    if (terms.empty()) continue;
    if (index == Source) {
      if (terms.size() != 1) return false;
      const auto image = imageValue(terms[0], lengths, reads, current, dark);
      if (!image) return false;
      next.source = *image;
    } else if (index == Slice) {
      std::array<double, 4> slices;
      size_t count = 0;
      next.fill = false;
      for (const auto term : terms) {
        if (word(term, "fill") && !next.fill) {
          next.fill = true;
          continue;
        }
        const auto& token = term.front();
        if (term.size() != 1 || count == slices.size() || token.number < 0 ||
            (token.kind != Kind::Number && token.kind != Kind::Percentage)) return false;
        slices[count++] = token.kind == Kind::Percentage ? -token.number / 100 : token.number;
      }
      if (!count) return false;
      if (count < 2) slices[1] = slices[0];
      if (count < 3) slices[2] = slices[0];
      if (count < 4) slices[3] = slices[1];
      next.slices = slices;
    } else if (index == Repeat) {
      if (terms.size() > 2) return false;
      constexpr std::string_view modes[] = {"stretch", "repeat", "round", "space"};
      for (size_t i = 0; i < terms.size(); ++i) {
        const auto mode = std::find_if(std::begin(modes), std::end(modes),
                                       [&](auto mode) { return word(terms[i], mode); });
        if (mode == std::end(modes)) return false;
        next.repeat[i] = static_cast<ImageRepeat>(mode - std::begin(modes));
      }
      if (terms.size() == 1) next.repeat[1] = next.repeat[0];
    } else if (index == Width) {
      if (terms.size() > 4) return false;
      for (size_t i = 0; i < terms.size(); ++i) {
        const auto term = terms[i];
        const auto& token = term.front();
        if (term.size() == 1 && token.number < 0) return false;
        if (term.size() == 1 && token.kind == Kind::Number)
          next.widths[i] = {ImageWidth::Unit::Border, token.number};
        else if (word(term, "auto")) next.widths[i] = {ImageWidth::Unit::Auto};
        else if (const auto length = lengthPair(term, lengths, reads))
          next.widths[i] = {ImageWidth::Unit::Length, length->points, length->percent / 100};
        else return false;
      }
      if (terms.size() < 2) next.widths[1] = next.widths[0];
      if (terms.size() < 3) next.widths[2] = next.widths[0];
      if (terms.size() < 4) next.widths[3] = next.widths[1];
    } else {
      if (terms.size() > 4) return false;
      for (size_t i = 0; i < terms.size(); ++i) {
        const auto term = terms[i];
        if (term.size() == 1 && term.front().kind == Kind::Number) {
          if (term.front().number < 0) return false;
          next.outsets[i] = {term.front().number};
        } else {
          const auto length = pointValue(term, lengths, reads);
          if (!length || (term.size() == 1 && *length < 0)) return false;
          next.outsets[i] = {std::max(0.0, *length), true};
        }
      }
      if (terms.size() < 2) next.outsets[1] = next.outsets[0];
      if (terms.size() < 3) next.outsets[2] = next.outsets[0];
      if (terms.size() < 4) next.outsets[3] = next.outsets[1];
    }
  }
  paint.borderImage = std::move(next);
  return true;
}

std::optional<Records> borderImageRecords(const BorderImageValues& image) {
  if (image.source.empty() || image.source == "none") return {};
  const bool url = image.source.front() == '@';
  if (url && image.source.size() == 1) return {};
  using Unit = peach_style_store::border::ImageWidth::Unit;
  const bool hasOutsets = std::any_of(image.outsets.begin(), image.outsets.end(),
      [](const auto& outset) { return outset.value != 0; });
  const bool hasWidths = hasOutsets || std::any_of(image.widths.begin(), image.widths.end(),
      [](const auto& width) { return width.unit != Unit::Border || width.value != 1; });
  constexpr auto field = PEACH_FIELD_borderImage;
  Records records{{field, PEACH_STYLE_LIST, {hasOutsets ? 10.0 : hasWidths ? 6.0 : 2.0,
                                            double(image.fill), double(image.repeat[0]), double(image.repeat[1])}},
                  {field, PEACH_STYLE_NUMBER, {image.slices[0], image.slices[1], image.slices[2], image.slices[3]}}};
  if (hasWidths)
    for (const auto& width : image.widths) {
      const uint32_t unit = width.unit == Unit::Auto ? PEACH_STYLE_AUTO
          : width.unit == Unit::Length ? PEACH_STYLE_POINT : PEACH_STYLE_NUMBER;
      records.push_back({field, unit, {width.value, width.fraction}});
    }
  if (hasOutsets)
    for (const auto& outset : image.outsets) {
      const uint32_t unit = outset.length ? PEACH_STYLE_POINT : PEACH_STYLE_NUMBER;
      records.push_back({field, unit, {outset.value}});
    }
  auto source = textRecord(field, std::string_view(image.source).substr(url ? 1 : 0));
  source.front().value[1] = !url;
  records.insert(records.end(), source.begin(), source.end());
  return records;
}

bool applyMask(ComputedPaint& paint, std::string_view name, ValueView value, const ComputedPaint* parent,
               const LengthContext& lengths, uint32_t& reads, const Color& current, bool dark, bool substituted) {
  const auto match = std::find(maskProperties.begin(), maskProperties.end(), name);
  const bool shorthand = name == "mask";
  if (!shorthand && match == maskProperties.end()) return false;
  const size_t property = match - maskProperties.begin();
  const size_t low = shorthand ? 0 : property, high = shorthand ? maskProperties.size() : property + 1;
  const bool inherit = word(value, "inherit");
  const auto reset = [&]() {
    for (size_t i = low; i < high; ++i)
      paint.mask[i] = inherit && parent && !parent->mask[i].empty() ? parent->mask[i] : Layers{std::string(maskInitial[i])};
  };
  if (inherit || word(value, "initial") || word(value, "unset")) {
    reset();
    return true;
  }
  std::array<Layers, Paint::MaskCount> output;
  const auto parseLonghand = [&](size_t index, ValueView layer) -> std::optional<std::string> {
    if (index == Paint::MaskImage) return imageValue(layer, lengths, reads, current, dark);
    if (index == Paint::MaskSize || index == Paint::MaskPosition || index == Paint::MaskRepeat)
      return layoutLayer(index - 1, components(layer), lengths, reads, true);
    auto text = lowercase(serializeValue(layer));
    if (index == Paint::MaskMode && (text == "alpha" || text == "luminance" || text == "match-source")) return text;
    if (index == Paint::MaskComposite && (text == "add" || text == "subtract" || text == "intersect" || text == "exclude")) return text;
    if ((index == Paint::MaskOrigin || index == Paint::MaskClip) && (geometry(text) ||
        text == "fill-box" || text == "stroke-box" || text == "view-box" ||
        (index == Paint::MaskClip && text == "no-clip"))) return text;
    return {};
  };
  for (auto layer : parts(value, Kind::Comma)) {
    if (!shorthand) {
      auto text = parseLonghand(property, layer);
      if (!text) {
        if (substituted) reset();
        return false;
      }
      output[property].push_back(std::move(*text));
      continue;
    }
    const auto terms = components(layer);
    const auto parseLayer = [&]() -> std::optional<std::array<std::string, Paint::MaskCount>> {
      if (terms.empty()) return {};
      std::array<std::string, Paint::MaskCount> data;
      size_t pending = Paint::MaskCount, first = 0;
      const auto finish = [&](size_t end) {
        if (pending == Paint::MaskCount) return true;
        const auto* begin = terms[first].data();
        const auto* last = terms[end - 1].data() + terms[end - 1].size();
        auto parsed = parseLonghand(pending, ValueView(begin, last));
        if (!parsed || !data[pending].empty()) return false;
        data[pending] = std::move(*parsed);
        pending = Paint::MaskCount;
        return true;
      };
      bool slash = false;
      for (size_t i = 0; i < terms.size(); ++i) {
        const auto term = terms[i];
        if (term.size() == 1 && term.front().kind == Kind::Delim && term.front().text == "/") {
          if (slash || pending != Paint::MaskPosition || !finish(i)) return {};
          slash = true;
          continue;
        }
        const bool needsSize = slash && data[Paint::MaskSize].empty() && pending != Paint::MaskSize;
        const auto coordinate = slash ? Paint::MaskSize : Paint::MaskPosition;
        size_t property = Paint::MaskCount;
        std::optional<std::string> parsed;
        for (size_t candidate : {Paint::MaskImage, Paint::MaskRepeat, Paint::MaskMode,
                                 Paint::MaskComposite, Paint::MaskClip, coordinate}) {
          parsed = parseLonghand(candidate, term);
          if (parsed) {
            property = candidate;
            break;
          }
        }
        if (!parsed || (needsSize && property != Paint::MaskSize)) return {};
        if (pending != property && !finish(i)) return {};
        if (property == Paint::MaskPosition || property == Paint::MaskSize || property == Paint::MaskRepeat) {
          if (pending == Paint::MaskCount) {
            pending = property;
            first = i;
          }
          continue;
        }
        if (property == Paint::MaskClip && *parsed != "no-clip" && data[Paint::MaskOrigin].empty())
          property = Paint::MaskOrigin;
        if (!data[property].empty()) return {};
        data[property] = std::move(*parsed);
      }
      if (!finish(terms.size()) || (slash && data[Paint::MaskSize].empty())) return {};
      if (data[Paint::MaskClip].empty()) data[Paint::MaskClip] = data[Paint::MaskOrigin];
      return data;
    };
    auto data = parseLayer();
    if (!data) {
      if (substituted) reset();
      return false;
    }
    for (size_t i = low; i < high; ++i)
      output[i].push_back((*data)[i].empty() ? std::string(maskInitial[i]) : std::move((*data)[i]));
  }
  for (size_t i = low; i < high; ++i) paint.mask[i] = std::move(output[i]);
  return true;
}

std::optional<bool> maskAlpha(ValueView value) {
  if (word(value, "alpha")) return true;
  if (word(value, "luminance") || word(value, "initial") || word(value, "unset")) return false;
  return {};
}

std::optional<Records> maskRecords(const ComputedPaint& paint, std::span<const std::string> positions) {
  const auto& images = paint.mask[Paint::MaskImage];
  if (images.empty()) return {};
  if (images.size() == 1 && images.front() == "none")
    return Records{{PEACH_FIELD_maskImage, PEACH_STYLE_UNSET, {}}};
  const auto geometryCode = [](std::string_view box) {
    if (box == "no-clip") return '3';
    if (box == "content-box" || box == "fill-box") return '2';
    if (box == "padding-box") return '1';
    return '0';
  };
  std::string text;
  for (size_t i = 0; i < images.size(); ++i) {
    const auto setting = [&](size_t p) -> std::string_view {
      if (p == Paint::MaskPosition && !positions.empty()) return positions[i];
      const auto& layers = paint.mask[p];
      return layers.empty() ? maskInitial[p] : std::string_view(layers[i % layers.size()]);
    };
    if (i) text += '\n';
    text += images[i];
    for (auto property : {Paint::MaskSize, Paint::MaskPosition, Paint::MaskRepeat}) {
      text += '\t';
      text += setting(property);
    }
    text += '\t';
    text += geometryCode(setting(Paint::MaskOrigin));
    text += geometryCode(setting(Paint::MaskClip));
    const auto mode = setting(Paint::MaskMode);
    text += mode == "luminance" ? '1' : mode == "alpha" ? '2' : '0';
    const auto composite = setting(Paint::MaskComposite);
    text += composite == "subtract" ? '1' : composite == "intersect" ? '2' : composite == "exclude" ? '3' : '0';
  }
  return textRecord(PEACH_FIELD_maskImage, text);
}

}  // namespace peach::css

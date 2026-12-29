#pragma once

#include "../peach_core_css.h"

#include <charconv>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace peach::desktop {

struct FieldColor {
  double r = 0, g = 0, b = 0, a = 1;
  bool operator==(const FieldColor&) const = default;

  static FieldColor fromArgb(uint32_t argb) {
    return {double((argb >> 16) & 255) / 255.0, double((argb >> 8) & 255) / 255.0,
            double(argb & 255) / 255.0, double(argb >> 24) / 255.0};
  }
};

struct FieldStyle {
  std::string family;
  int weight = 0;
  bool italic = false;
  double letterSpacing = 0;
  std::string align;
  std::optional<double> size;
  std::optional<FieldColor> color;
  std::optional<std::string> colorText;
  std::optional<FieldColor> placeholder;
  std::optional<FieldColor> caret;
  std::optional<FieldColor> selection;

  bool operator==(const FieldStyle&) const = default;
};

inline std::string computedCssValue(peach_core* core, peach_node node, std::string_view name) {
  const auto size = peach_node_computed_value(core, node, name.data(), name.size(), nullptr, 0);
  std::string result(size, '\0');
  if (size) peach_node_computed_value(core, node, name.data(), name.size(), result.data(), size);
  return result;
}

inline int parseCssFontWeight(std::string_view text) {
  if (text == "bold") return 700;
  if (text == "normal") return 400;
  int weight = 0;
  const auto* end = text.data() + text.size();
  const auto parsed = std::from_chars(text.data(), end, weight);
  if (parsed.ptr != end || parsed.ec != std::errc{} || weight < 1 || weight > 1000) return 0;
  return weight;
}

inline FieldStyle resolveFieldStyle(peach_core* core, peach_node node, const FieldStyle& authored) {
  FieldStyle style = authored;
  if (core && !style.color && style.colorText) {
    double rgba[4]{};
    if (peach_node_css_color(core, node, style.colorText->data(), style.colorText->size(), rgba))
      style.color = FieldColor{rgba[0], rgba[1], rgba[2], rgba[3]};
  }
  peach_css_text_style resolved{};
  if (core && peach_node_css_text_style(core, node, &resolved)) {
    style.family.assign(resolved.font_family ? resolved.font_family : "", resolved.font_family_size);
    style.weight = static_cast<int>(std::round(resolved.font_weight));
    style.italic = resolved.italic;
    style.letterSpacing = resolved.letter_spacing;
    style.align = computedCssValue(core, node, "text-align");
    style.size = resolved.font_size;
    style.color = FieldColor{resolved.color[0], resolved.color[1], resolved.color[2], resolved.color[3]};
    if (resolved.has_placeholder)
      style.placeholder = FieldColor{resolved.placeholder[0], resolved.placeholder[1],
          resolved.placeholder[2], resolved.placeholder[3]};
    if (resolved.has_caret)
      style.caret = FieldColor{resolved.caret[0], resolved.caret[1], resolved.caret[2], resolved.caret[3]};
  }
  return style;
}

}  // namespace peach::desktop

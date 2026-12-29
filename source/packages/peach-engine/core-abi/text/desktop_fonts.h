#pragma once

#include "../../native/core/style/cascade/value_tokens.h"
#include <string_view>

namespace peach::desktop {

template<class Name = std::string_view>
struct FontFamilies {
  Name system, sans, serif, monospace;
  Name uiSerif = serif, uiMonospace = monospace, uiRounded = system;

  std::string_view resolve(const css::FontFamilyName& family) const {
    const auto& name = family.name;
    if (!family.identifier) return name;
    if (css::cssEqual(name, "serif")) return serif;
    if (css::cssEqual(name, "sans-serif")) return sans;
    if (css::cssEqual(name, "monospace")) return monospace;
    if (css::cssEqual(name, "ui-serif")) return uiSerif;
    if (css::cssEqual(name, "ui-monospace")) return uiMonospace;
    if (css::cssEqual(name, "ui-rounded")) return uiRounded;
    if (css::cssEqual(name, "system-ui") || css::cssEqual(name, "-apple-system") ||
        css::cssEqual(name, "ui-sans-serif"))
      return system;
    return name;
  }
};

inline constexpr FontFamilies<> windowsFonts{"Segoe UI", "Arial", "Times New Roman", "Consolas"};
inline constexpr FontFamilies<> macFonts{".AppleSystemUIFont", "Arial", "Times New Roman", "Menlo",
    ".AppleSystemUIFontSerif", ".AppleSystemUIFontMonospaced", ".AppleSystemUIFontRounded"};

inline FontFamilies<> linuxFonts(std::string_view system) {
  return {system, "sans-serif", "serif", "monospace"};
}

}  // namespace peach::desktop

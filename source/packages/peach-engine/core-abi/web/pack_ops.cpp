#include "../../native/core/style/color_parse.h"
#include <string_view>

// the browser's CSS color parsing is the engine's own, not a JS copy

// the packed rgba of one CSS color, or -1 when it does not parse
extern "C" double peach_web_pack_css_color(const char* text, size_t size) {
  const auto color = peach_style_store::packCssColor(std::string_view(text, size));
  return color ? double(*color) : -1;
}

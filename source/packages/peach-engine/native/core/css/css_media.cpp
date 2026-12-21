#include "css_media.h"

#include "css_host.h"
#include <algorithm>
#include <cmath>

#ifndef PEACH_NO_CSS_CASCADE
#include "../style/cascade/query_wire.h"

using namespace peach::css;

QueryEnvironment peach_core_impl::cssQueryEnvironment(const CssHost& host) {
  const auto& device = host.device();
  QueryEnvironment environment;
  environment.viewport = QuerySize{device.width, device.height};
  environment.resolution = device.scale;
  environment.dark = device.dark != 0;
  environment.reducedMotion = host.state.reducedMotion;
  environment.colorTraits = host.state.colorTraits;
  environment.safeArea = {device.safe_top, device.safe_right, device.safe_bottom, device.safe_left};
  environment.titlebar = host.titlebarArea();
  const auto [x, y, width, height] = host.keyboardOverlay();
  if (std::isfinite(x) && std::isfinite(y) && std::isfinite(width) && std::isfinite(height) &&
      width >= 0 && height > 0) {
    environment.keyboard = {y, std::max(0., device.width - x - width),
        std::max(0., device.height - y - height), x, width, height};
  }
  environment.textSize = host.state.textSize;
  environment.platformFont = host.state.platformFont;
  environment.scaleFont = host.state.scaleFont;
  if (environment.colorTraits & PEACH_CSS_COLOR_HIGH_CONTRAST) environment.contrast = QueryContrast::More;
  const bool desktop = host.device().personality == PEACH_PERSONALITY_NONE;
  environment.pointer = desktop ? QueryPointer::Fine : QueryPointer::Coarse;
  environment.anyPointer = 1u << static_cast<uint8_t>(environment.pointer);
  environment.hover = environment.anyHover = desktop;
  return environment;
}

peach_status peach_core_impl::cssMediaMatch(const CssHost& host, const uint8_t* query, size_t size,
                                           uint32_t* matches) {
  if (!query || !matches) return PEACH_E_INVALID;
  const uint32_t atoms[] = {0};
  const auto queries = decodeCSSQueries({query, size}, atoms);
  if (!queries || queries->size() != 1 || queries->front().program.domain != QueryDomain::Media)
    return PEACH_E_INVALID;
  *matches = evaluateQuery(queries->front().program, peach_core_impl::cssQueryEnvironment(host)) ==
             QueryResult::True;
  return PEACH_OK;
}
#endif

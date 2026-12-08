#pragma once
#include <jsi/jsi.h>
#include "../../native/text/sf_pro_metrics.h"

namespace peach {
inline facebook::jsi::Value measureFont(facebook::jsi::Runtime& rt,
                                        const facebook::jsi::Value* args, size_t count) {
  namespace jsi = facebook::jsi;
  if (count != 5) throw jsi::JSError(rt, "font measurement requires five arguments");
  const auto code = args[0].asNumber();
  using peach_text::sf::Metric;
  if (!std::isfinite(code) || std::trunc(code) != code || code < 0 || code > int(Metric::Weight))
    throw jsi::JSError(rt, "unknown font measurement");
  const auto op = static_cast<Metric>(static_cast<int>(code));
  std::string name;
  if (!args[3].isNull()) name = args[3].asString(rt).utf8(rt);
  peach_text::FontCurve curve;
  if (!args[4].isNull()) {
    const auto points = args[4].asObject(rt).asArray(rt);
    const auto length = points.size(rt);
    if (!length || length % 2) throw jsi::JSError(rt, "invalid font metric curve");
    curve.reserve(length / 2);
    for (size_t i = 0; i < length; i += 2)
      curve.push_back({points.getValueAtIndex(rt, i).asNumber(), points.getValueAtIndex(rt, i + 1).asNumber()});
  } else if (op == Metric::TrackingUnits || op == Metric::CurveTracking)
    throw jsi::JSError(rt, "missing font metric curve");
  return peach_text::sf::metric(op, args[1].asNumber(), args[2].asNumber(),
      args[3].isNull() ? nullptr : &name, curve.empty() ? nullptr : &curve);
}
}  // namespace peach

#pragma once
#include "../../native/text/font_policy.h"
#include <JavaScriptCore/JavaScript.h>
#include <cmath>
#include <string>
#include <string_view>

inline double peachJscFontWeight(JSContextRef context, JSValueRef input, JSValueRef* exception) {
  if (JSValueIsNumber(context, input)) return JSValueToNumber(context, input, exception);
  if (!JSValueIsString(context, input)) return 400;
  auto name = JSValueToStringCopy(context, input, exception);
  if (!name) return 400;
  const bool bold = JSStringIsEqualToUTF8CString(name, "bold");
  JSStringRelease(name);
  const double weight = bold ? 700 : JSValueToNumber(context, input, exception);
  return std::isfinite(weight) ? weight : 400;
}

inline JSValueRef peachJscFontTypography(JSContextRef context, std::string_view op,
    size_t count, const JSValueRef args[], JSValueRef* exception) {
  static const peach_text::FontTypography fonts;
  const bool tracking = op == "fontTracking";
  const auto value = [&](size_t index) {
    return index < count ? args[index] : JSValueMakeUndefined(context);
  };
  const auto familyValue = JSValueToStringCopy(context, value(tracking ? 3 : 2), exception);
  if (!familyValue) return JSValueMakeUndefined(context);
  std::string family(JSStringGetMaximumUTF8CStringSize(familyValue), '\0');
  const auto length = JSStringGetUTF8CString(familyValue, family.data(), family.size());
  family.resize(length ? length - 1 : 0);
  JSStringRelease(familyValue);
  if (op == "fontOpticalSizeAxis")
    return JSValueMakeNumber(context, fonts.opticalSizeAxis(JSValueToNumber(context, value(1), exception), family));

  const double weight = peachJscFontWeight(context, value(tracking ? 2 : 1), exception);
  return JSValueMakeNumber(context, tracking
      ? fonts.tracking(JSValueToNumber(context, value(1), exception), weight, family, false)
      : fonts.weightAxis(weight, family));
}

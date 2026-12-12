#pragma once

// one of One's SwiftUI controls (container kind swiftUI) as a container record
// (container_record.h): the header every control shares, written by
// packages/one-runtime/src/ios/swift-ui-record.ts in this order. the control's swiftStyle and
// props follow it, read by the generated PeachSwiftUIControls.h

#include "container_record.h"

#include <optional>
#include <string>
#include <vector>

namespace peach_container {

struct SwiftUIOption {
  std::string key, label;
  bool disabled = false;
  bool operator==(const SwiftUIOption&) const = default;
};

struct SwiftUIHeader {
  std::string control;
  bool intrinsicHeight = false, boundedHeight = false;
  // a presentation's laid-out React content
  std::optional<double> contentWidth, contentHeight;
  std::optional<std::string> label, hint, value, identifier;
  bool accessibilityElementsHidden = false;
  // a DOM form control, which may change control as its type changes
  bool domControl = false, domReplaced = false;
  std::optional<std::vector<SwiftUIOption>> domOptions;
};

// reads the header, leaving the reader at the control's swiftStyle
inline std::optional<SwiftUIHeader> readSwiftUIHeader(Reader& in) {
  if (in.kind() != kSwiftUI) return std::nullopt;
  const auto text = [&]() -> std::optional<std::string> {
    const auto value = in.string();
    return value ? std::optional(std::string(*value)) : std::nullopt;
  };
  SwiftUIHeader out;
  out.control = std::string(in.stringOr(""));
  out.intrinsicHeight = in.flag();
  out.boundedHeight = in.flag();
  out.contentWidth = in.optionalNumber();
  out.contentHeight = in.optionalNumber();
  out.label = text();
  out.hint = text();
  out.value = text();
  out.identifier = text();
  out.accessibilityElementsHidden = in.flag();
  out.domControl = in.flag();
  out.domReplaced = in.flag();
  if (const auto count = in.optionalNumber()) {
    if (!(*count >= 0 && *count <= 1e7)) return std::nullopt;
    auto& options = out.domOptions.emplace();
    for (uint32_t index = 0; index < uint32_t(*count) && in.ok(); ++index)
      options.push_back({std::string(in.stringOr("")), std::string(in.stringOr("")), in.flag()});
  }
  if (!in.ok() || out.control.empty()) return std::nullopt;
  return out;
}

// the last field of OneNativeLabel is systemImage (control-generator/leafCatalog.ts)
inline std::optional<std::string_view> swiftUIControl(std::span<const uint8_t> bytes,
                                                     std::string_view* labelImage = nullptr) {
  auto in = Reader::open(bytes);
  if (!in || in->kind() != kSwiftUI) return std::nullopt;
  const auto control = in->string();
  if (labelImage && control == "OneNativeLabel") *labelImage = in->lastString();
  return control;
}

}  // namespace peach_container

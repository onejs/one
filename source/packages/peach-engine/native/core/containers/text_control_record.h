#pragma once

// a DOM text field or textarea (packages/one-runtime/src/web/dom-input.ts DOMTextInputSpec) as a
// container record (container_record.h), written by packages/one-runtime/src/core/ios/dom-controls.ts
// in this order

#include "container_record.h"

#include <optional>
#include <string>

namespace peach_container {

struct TextControl {
  std::string kind, type, id, label;  // kind: text, password or textarea
  std::optional<std::string> hint;
  bool disabled = false;
  Color tint;
  std::string value, placeholder;
  bool cssPlaceholder = false;
  bool focused = false;
  double focusRevision = 0;
  double selectionStart = 0, selectionEnd = 0, selectionRevision = 0;
  double fontSize = 0;
  std::optional<double> lineHeight;
  Color textColor;
  bool cssTextStyle = false;
  std::string inputMode, enterKeyHint, autoComplete;
  std::optional<double> keyboardDismissOffset;
  std::optional<std::string> autoCapitalize;
  std::optional<bool> autoCorrect, spellCheck;
  bool readOnly = false;
  bool operator==(const TextControl&) const = default;
};

inline std::optional<TextControl> readTextControl(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kTextControl) return std::nullopt;
  auto& in = *opened;
  const auto text = [&] { return std::string(in.stringOr("")); };
  TextControl out;
  out.kind = text();
  out.type = text();
  out.id = text();
  out.label = text();
  if (const auto value = in.string()) out.hint = std::string(*value);
  out.disabled = in.flag();
  out.tint = in.color();
  out.value = text();
  out.placeholder = text();
  out.cssPlaceholder = in.flag();
  out.focused = in.flag();
  out.focusRevision = in.number();
  out.selectionStart = in.number();
  out.selectionEnd = in.number();
  out.selectionRevision = in.number();
  out.fontSize = in.number();
  out.lineHeight = in.optionalNumber();
  out.textColor = in.color();
  out.cssTextStyle = in.flag();
  out.inputMode = text();
  out.enterKeyHint = text();
  out.autoComplete = text();
  out.keyboardDismissOffset = in.optionalNumber();
  if (const auto value = in.string()) out.autoCapitalize = std::string(*value);
  out.autoCorrect = in.optionalFlag();
  out.spellCheck = in.optionalFlag();
  out.readOnly = in.flag();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container

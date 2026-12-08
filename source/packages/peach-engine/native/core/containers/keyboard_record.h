#pragma once

// the keyboard attachments as container records (container_record.h): One's
// keyboard controller views (core-abi/ios/native-keyboard-views.tsx; one
// record serves every keyboard kind, each reading its fields) and an input
// accessory (core-abi/ios/native-input-accessory.tsx), written in this order

#include "container_record.h"

#include <optional>
#include <string>

namespace peach_container {

struct KeyboardView {
  double tag = 0, synchronization = 0;
  std::optional<bool> enabled;
  std::optional<std::string> textInputNativeID;
  double offset = 0;
  bool transparent = false, visible = false, applyWorkaroundForContentInsetHitTestBug = false;
  bool operator==(const KeyboardView&) const = default;
};

struct InputAccessory {
  std::optional<std::string> nativeID;
  Color backgroundColor;
  bool operator==(const InputAccessory&) const = default;
};

inline std::optional<KeyboardView> readKeyboardView(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kKeyboardView) return std::nullopt;
  auto& in = *opened;
  KeyboardView out;
  out.tag = in.number();
  out.synchronization = in.number();
  out.enabled = in.optionalFlag();
  if (const auto value = in.string()) out.textInputNativeID = std::string(*value);
  out.offset = in.number();
  out.transparent = in.flag();
  out.visible = in.flag();
  out.applyWorkaroundForContentInsetHitTestBug = in.flag();
  if (!in.ok()) return std::nullopt;
  return out;
}

inline std::optional<InputAccessory> readInputAccessory(std::span<const uint8_t> bytes) {
  auto opened = Reader::open(bytes);
  if (!opened || opened->kind() != kInputAccessory) return std::nullopt;
  auto& in = *opened;
  InputAccessory out;
  if (const auto value = in.string()) out.nativeID = std::string(*value);
  out.backgroundColor = in.color();
  if (!in.ok()) return std::nullopt;
  return out;
}

}  // namespace peach_container

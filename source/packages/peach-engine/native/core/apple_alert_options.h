#pragma once

#include "json_value.h"
#include "utf8.h"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace peach::apple_alert {

enum class Input { none, plainText, secureText, loginPassword };

struct Action {
  std::string key;
  std::string label;
  bool cancel;
  bool destructive;
  bool preferred;
};

struct Options {
  std::optional<std::string> title;
  std::optional<std::string> message;
  std::string initialValue;
  uint32_t keyboardType = 0;
  std::string appearance;
  Input input = Input::none;
  bool defaultActions = false;
  std::vector<Action> actions;
};

inline bool validRequestId(double value) {
  return value > 0 && value <= 9007199254740991.0 && std::floor(value) == value;
}

inline std::optional<Options> decode(const services::Value& record) {
  if (record.kind != PEACH_SERVICE_OBJECT) return std::nullopt;
  const auto stringOrNull = [](const services::Value& value) {
    return !value.defined() || value.kind == PEACH_SERVICE_NULL ||
        (value.kind == PEACH_SERVICE_TEXT && peach_utf8::validUtf8(value.text.data(), value.text.size()));
  };
  for (const auto* field : {"title", "message", "defaultValue", "keyboardType", "userInterfaceStyle",
                            "type", "cancelButtonKey", "destructiveButtonKey", "preferredButtonKey"})
    if (!stringOrNull(record[field])) return std::nullopt;

  Options options;
  if (record["title"].kind == PEACH_SERVICE_TEXT) options.title = record["title"].text;
  if (record["message"].kind == PEACH_SERVICE_TEXT) options.message = record["message"].text;
  if (!options.title && !options.message) return std::nullopt;
  options.initialValue = record["defaultValue"].text;
  const auto& keyboard = record["keyboardType"].text;
  if (!keyboard.empty() && keyboard != "default") {
    constexpr std::string_view types[] = {"default", "ascii-capable", "numbers-and-punctuation",
        "url", "number-pad", "phone-pad", "name-phone-pad", "email-address", "decimal-pad",
        "twitter", "web-search", "ascii-capable-number-pad"};
    if (keyboard == "numeric") options.keyboardType = 8;
    else {
      const auto found = std::ranges::find(types, keyboard);
      if (found == std::end(types)) return std::nullopt;
      options.keyboardType = uint32_t(found - std::begin(types));
    }
  }
  options.appearance = record["userInterfaceStyle"].text;

  const auto& type = record["type"];
  if (type.text == "plain-text") options.input = Input::plainText;
  else if (type.text == "secure-text") options.input = Input::secureText;
  else if (type.text == "login-password") options.input = Input::loginPassword;
  else if (type.kind == PEACH_SERVICE_TEXT && type.text != "default") return std::nullopt;

  const auto& buttons = record["buttons"];
  if (buttons.defined() && buttons.kind != PEACH_SERVICE_NULL && buttons.kind != PEACH_SERVICE_ARRAY)
    return std::nullopt;
  options.defaultActions = buttons.items.empty();
  if (options.defaultActions) {
    options.actions.push_back({"0", "OK", options.input == Input::none, false, false});
    if (options.input != Input::none) options.actions.push_back({"1", "Cancel", true, false, false});
    return options;
  }
  for (const auto& entry : buttons.items) {
    if (entry.kind != PEACH_SERVICE_OBJECT || entry.keys.size() != 1 ||
        entry.items.front().kind != PEACH_SERVICE_TEXT || !stringOrNull(entry.items.front()))
      return std::nullopt;
    const auto& key = entry.keys.front();
    if (!peach_utf8::validUtf8(key.data(), key.size())) return std::nullopt;
    const auto matches = [&](const char* field) {
      return record[field].kind == PEACH_SERVICE_TEXT && record[field].text == key;
    };
    const bool cancel = matches("cancelButtonKey");
    options.actions.push_back({key, entry.items.front().text, cancel,
        !cancel && matches("destructiveButtonKey"), matches("preferredButtonKey")});
  }
  return options;
}

inline std::optional<Options> decode(std::string_view authored) {
  if (!peach_utf8::validUtf8(authored.data(), authored.size())) return std::nullopt;
  return decode(json::Reader(authored).read());
}

}  // namespace peach::apple_alert

#include "preferences.h"

namespace peach::services {
namespace {
bool is(const Value& value, peach_service_value_kind kind) { return value.kind == kind; }
bool optional(const Value& value, peach_service_value_kind kind) { return !value.defined() || is(value, kind); }
bool preference(const Value& value) { return is(value, PEACH_SERVICE_TEXT) || is(value, PEACH_SERVICE_NUMBER) || is(value, PEACH_SERVICE_BOOLEAN); }
bool contains(const Value& values, const Value& value) {
  return std::any_of(values.items.begin(), values.items.end(), [&](const auto& candidate) { return candidate.same(value); });
}
bool finite(const Value& value) { return is(value, PEACH_SERVICE_NUMBER) && std::isfinite(value.number); }
bool valid(const Value& value, uint32_t depth) {
  if (depth > 8 || !is(value, PEACH_SERVICE_OBJECT)) return false;
  const auto& type = value.get("type").text;
  if (type == "group") return optional(value.get("title"), PEACH_SERVICE_TEXT) && optional(value.get("footer"), PEACH_SERVICE_TEXT);
  if (type == "child-pane") return is(value.get("title"), PEACH_SERVICE_TEXT) && optional(value.get("file"), PEACH_SERVICE_TEXT) && validSettings(value.get("specifiers"), depth + 1);
  if (!is(value.get("key"), PEACH_SERVICE_TEXT) || (type != "slider" && !is(value.get("title"), PEACH_SERVICE_TEXT))) return false;
  const auto& initial = value.get("defaultValue");
  const auto& current = value.get("currentValue");
  if (type == "toggle") return is(initial, PEACH_SERVICE_BOOLEAN) && is(current, PEACH_SERVICE_BOOLEAN);
  if (type == "text") {
    const auto& keyboard = value.get("keyboardType");
    const auto& capital = value.get("autocapitalization");
    const std::vector<std::string> keyboards{"alphabet", "numbers-and-punctuation", "number-pad", "url", "email-address", "name-phone-pad", "ascii-capable"};
    const std::vector<std::string> capitals{"none", "sentences", "words", "all-characters"};
    return is(initial, PEACH_SERVICE_TEXT) && is(current, PEACH_SERVICE_TEXT) &&
        optional(value.get("placeholder"), PEACH_SERVICE_TEXT) && optional(value.get("secure"), PEACH_SERVICE_BOOLEAN) && optional(value.get("autocorrection"), PEACH_SERVICE_BOOLEAN) &&
        (!keyboard.defined() || (is(keyboard, PEACH_SERVICE_TEXT) && std::find(keyboards.begin(), keyboards.end(), keyboard.text) != keyboards.end())) &&
        (!capital.defined() || (is(capital, PEACH_SERVICE_TEXT) && std::find(capitals.begin(), capitals.end(), capital.text) != capitals.end()));
  }
  if (type == "multi-value") {
    const auto& values = value.get("values");
    const auto& titles = value.get("titles");
    return preference(initial) && preference(current) && is(values, PEACH_SERVICE_ARRAY) && is(titles, PEACH_SERVICE_ARRAY) && values.items.size() == titles.items.size() &&
        std::all_of(values.items.begin(), values.items.end(), [&](const auto& item) { return preference(item) && item.kind == initial.kind; }) &&
        std::all_of(titles.items.begin(), titles.items.end(), [&](const auto& item) { return is(item, PEACH_SERVICE_TEXT); }) && contains(values, initial) && contains(values, current);
  }
  if (type == "title-value") return preference(initial) && preference(current) && initial.kind == current.kind;
  if (type != "slider") return false;
  const auto& minimum = value.get("minimumValue");
  const auto& maximum = value.get("maximumValue");
  return optional(value.get("title"), PEACH_SERVICE_TEXT) && finite(initial) && finite(current) && finite(minimum) && finite(maximum) &&
      minimum.number <= maximum.number && initial.number >= minimum.number && initial.number <= maximum.number && current.number >= minimum.number && current.number <= maximum.number &&
      optional(value.get("minimumValueImage"), PEACH_SERVICE_TEXT) && optional(value.get("maximumValueImage"), PEACH_SERVICE_TEXT);
}
}

bool validSettings(const Value& specifiers, uint32_t depth) {
  return is(specifiers, PEACH_SERVICE_ARRAY) && std::all_of(specifiers.items.begin(), specifiers.items.end(), [&](const auto& item) { return valid(item, depth); });
}

namespace {
Value cloneSettingsAt(const Value& specifiers, const Value& values, uint32_t depth) {
  auto result = Value::array();
  if (depth > 8) return result;
  for (const auto& specifier : specifiers.items) {
    auto copy = specifier;
    const auto& type = specifier.get("type").text;
    if (type == "child-pane") copy.set("specifiers", cloneSettingsAt(specifier.get("specifiers"), values, depth + 1));
    else if (type != "group") {
      const auto& candidate = values.get(specifier.get("key").text);
      bool use = false;
      if (type == "toggle") use = is(candidate, PEACH_SERVICE_BOOLEAN);
      else if (type == "text") use = is(candidate, PEACH_SERVICE_TEXT);
      else if (type == "multi-value") use = candidate.defined() && contains(specifier.get("values"), candidate);
      else if (type == "title-value") use = candidate.defined() && candidate.kind == specifier.get("defaultValue").kind;
      else if (type == "slider") use = finite(candidate) && candidate.number >= specifier.get("minimumValue").number && candidate.number <= specifier.get("maximumValue").number;
      if (use) copy.set("currentValue", candidate);
    }
    result.items.push_back(std::move(copy));
  }
  return result;
}

Value collectSettingsAt(const Value& specifiers, bool defaults, Value values, uint32_t depth) {
  if (depth > 8) return values;
  for (const auto& specifier : specifiers.items) {
    const auto& type = specifier.get("type").text;
    if (type == "child-pane") values = collectSettingsAt(specifier.get("specifiers"), defaults, std::move(values), depth + 1);
    else if (type != "group") values.set(specifier.get("key").text, specifier.get(defaults ? "defaultValue" : "currentValue"));
  }
  return values;
}

const Value* findSettingAt(const Value& specifiers, const std::string& key, uint32_t depth) {
  if (depth > 8) return nullptr;
  for (const auto& specifier : specifiers.items) {
    const auto& type = specifier.get("type").text;
    if (type == "child-pane") { if (auto nested = findSettingAt(specifier.get("specifiers"), key, depth + 1)) return nested; }
    else if (type != "group" && specifier.get("key").text == key) return &specifier;
  }
  return nullptr;
}

Reply updateSettingAt(const Value& specifiers, const std::string& key, const Value& value, uint32_t depth) {
  auto result = Value::array();
  if (depth > 8) return {record({{"specifiers", std::move(result)}, {"updated", false}}), {}};
  bool updated = false;
  for (const auto& specifier : specifiers.items) {
    auto copy = specifier;
    const auto& type = specifier.get("type").text;
    if (type == "child-pane") {
      auto child = updateSettingAt(specifier.get("specifiers"), key, value, depth + 1);
      if (child.error) return child;
      updated = updated || child.value.get("updated").truthy();
      copy.set("specifiers", child.value.get("specifiers"));
    } else if (type != "group" && specifier.get("key").text == key) {
      bool accepted = false;
      if (type == "toggle") accepted = is(value, PEACH_SERVICE_BOOLEAN);
      else if (type == "text") accepted = is(value, PEACH_SERVICE_TEXT);
      else if (type == "multi-value") accepted = contains(specifier.get("values"), value);
      else if (type == "title-value") accepted = value.kind == specifier.get("defaultValue").kind;
      else if (type == "slider") accepted = finite(value) && value.number >= specifier.get("minimumValue").number && value.number <= specifier.get("maximumValue").number;
      if (!accepted) return {{}, "[sootsim] invalid declared setting value for " + key};
      updated = true;
      copy.set("currentValue", value);
    }
    result.items.push_back(std::move(copy));
  }
  return {record({{"specifiers", std::move(result)}, {"updated", updated}}), {}};
}
}  // namespace

Value cloneSettings(const Value& specifiers, const Value& values) {
  return cloneSettingsAt(specifiers, values, 0);
}

Value collectSettings(const Value& specifiers, bool defaults, Value values) {
  return collectSettingsAt(specifiers, defaults, std::move(values), 0);
}

const Value* findSetting(const Value& specifiers, const std::string& key) {
  return findSettingAt(specifiers, key, 0);
}

Reply updateSetting(const Value& specifiers, const std::string& key, const Value& value) {
  return updateSettingAt(specifiers, key, value, 0);
}

Value storedSettings(const Value& specifiers, const ReadPreference& read, const Convert& convert) {
  auto values = Value::object();
  for (const auto& key : collectSettings(specifiers).keys) {
    const auto specifier = findSetting(specifiers, key);
    if (!specifier) continue;
    const auto value = read("rn-default-preference:standard:" + key);
    if (value.kind != PEACH_SERVICE_TEXT) continue;
    const auto parsed = parseSetting(*specifier, value, convert);
    if (parsed.defined()) values.set(key, parsed);
  }
  return cloneSettings(specifiers, values);
}
Value parseSetting(const Value& specifier, const Value& text, const Convert& convert) {
  const auto& type = specifier.get("type").text;
  auto boolean = [&]() -> Value {
    if (text.text == "true" || text.text == "1") return Value(true);
    if (text.text == "false" || text.text == "0") return Value(false);
    return {};
  };
  if (type == "toggle") return boolean();
  if (type == "text") return text;
  if (type == "multi-value") {
    for (const auto& candidate : specifier.get("values").items) if (convert(false, candidate).text == text.text) return candidate;
    return {};
  }
  if (type == "title-value") {
    const auto& initial = specifier.get("defaultValue");
    if (is(initial, PEACH_SERVICE_BOOLEAN)) return boolean();
    if (is(initial, PEACH_SERVICE_NUMBER)) { auto value = convert(true, text); return finite(value) ? value : Value(); }
    return text;
  }
  if (type == "slider") {
    auto value = convert(true, text);
    if (finite(value) && value.number >= specifier.get("minimumValue").number && value.number <= specifier.get("maximumValue").number) return value;
  }
  return {};
}
}

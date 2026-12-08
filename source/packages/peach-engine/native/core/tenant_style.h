#ifndef PEACH_CORE_TENANT_STYLE_H_
#define PEACH_CORE_TENANT_STYLE_H_
#include "txn.h"
#include "paint_style_record.h"
#include "value_codec.h"
#include "../animation/value.h"

// the style row the publishing realm last sent for an imported node. writes
// this realm makes onto the node replace its own style facts, never this row,
// so a reader asking what the tenant holds for a key reads it here
namespace peach_tenant_style {
using peach_paint::PaintStyleFacts;
using peach_paint::PaintValue;

inline void keep(peach_core_scene::NodeRecord& record, const uint8_t* bytes, size_t length) {
  if (!record.tenantStyle) record.tenantStyle = std::make_unique<std::vector<uint8_t>>();
  record.tenantStyle->assign(bytes, bytes + length);
}

inline void keep(int slot, const PaintStyleFacts& facts) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0 || size_t(slot) >= table->capacity()) return;
  auto* record = table->record(table->handle(slot));
  if (!record) return;
  if (!record->tenantStyle) record->tenantStyle = std::make_unique<std::vector<uint8_t>>();
  *record->tenantStyle = peach_paint_style_record::pack(facts);
}

inline void ensureKept(int slot) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0 || size_t(slot) >= table->capacity()) return;
  auto* record = table->record(table->handle(slot));
  if (!record || !record->origin || record->tenantStyle) return;
  const auto* facts = peach_paint::findStyleFacts(slot);
  static const PaintStyleFacts empty;
  record->tenantStyle = std::make_unique<std::vector<uint8_t>>(
      peach_paint_style_record::pack(facts ? *facts : empty));
}

inline bool read(int slot, PaintStyleFacts& facts) {
  auto* table = peach_core_txn::sceneNodeTable();
  if (!table || slot < 0 || size_t(slot) >= table->capacity()) return false;
  const auto* record = table->record(table->handle(slot));
  if (!record) return false;
  if (record->tenantStyle) {
    const auto& bytes = *record->tenantStyle;
    return peach_paint_style_record::decode(bytes.data(), bytes.size(), facts, slot);
  }
  if (!record->origin) return false;
  const auto* current = peach_paint::findStyleFacts(slot);
  if (!current) return false;
  facts = *current;
  return true;
}

inline const PaintValue* find(const PaintStyleFacts& facts, uint32_t field) {
  for (const auto& key : facts.keys)
    if (key.field == field)
      return (key.flags & peach_paint::kKeyPresent) && key.value.defined() ? &key.value : nullptr;
  return nullptr;
}

inline bool number(const PaintValue* value, double& out) {
  if (!value) return false;
  if (value->kind == peach_paint::kNumber) out = value->number;
  else if (value->kind == peach_paint::kBoundScalar && value->text.empty()) out = value->number;
  else return false;
  return true;
}

inline double number(const PaintStyleFacts& facts, uint32_t field) {
  double out;
  return number(find(facts, field), out) ? out : NAN;
}

inline peach::value::Value value(const PaintValue& input) {
  using peach::value::Value;
  switch (input.kind) {
    case peach_paint::kNull: return Value::null();
    case peach_paint::kNumber: return input.number;
    case peach_paint::kBoolean: return input.number != 0;
    case peach_paint::kString: return input.text;
    case peach_paint::kBoundScalar:
      return input.text.empty() ? Value(input.floatValue()) :
          Value(peach_animation::numericText(input.floatValue()) + input.text);
    case peach_paint::kArray: {
      auto result = Value::array();
      result.items.reserve(input.elements.size());
      for (const auto& element : input.elements) result.items.push_back(value(element));
      return result;
    }
    case peach_paint::kObject: {
      auto result = Value::object();
      for (const auto& [field, member] : input.members)
        if (const auto* name = peach_paint_style_record::nameOf(field))
          result.set(*name, value(member));
      return result;
    }
    default: return {};
  }
}

inline peach::value::Value style(int slot) {
  if (slot < 0) return peach::value::Value::null();
  auto result = peach::value::Value::object();
  PaintStyleFacts facts;
  if (!read(slot, facts)) return result;
  const bool boxShadow = find(facts, peach_paint::paintField("boxShadow"));
  for (const auto& key : facts.keys) {
    if (!(key.flags & peach_paint::kKeyPresent) || !(key.flags & peach_paint::kKeyEnumerable) ||
        (!key.value.defined() && !(key.flags & peach_paint::kKeyNullish))) continue;
    const auto* name = peach_paint_style_record::nameOf(key.field);
    if (name && !name->starts_with("__") && (!boxShadow || *name != "_boxShadow"))
      result.set(*name, value(key.value));
  }
  return result;
}
}
#endif

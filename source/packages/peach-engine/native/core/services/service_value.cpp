#include "service_value.h"

extern "C" peach_service_value* peach_service_value_create(peach_service_value_kind kind) { return new peach_service_value(kind); }
extern "C" peach_service_value* peach_service_value_clone(const peach_service_value* value) { return value ? new peach_service_value(*value) : nullptr; }
extern "C" void peach_service_value_destroy(peach_service_value* value) { delete value; }
extern "C" peach_service_value_kind peach_service_value_type(const peach_service_value* value) { return value ? value->kind : PEACH_SERVICE_UNDEFINED; }
extern "C" double peach_service_value_number(const peach_service_value* value) { return value ? value->number : 0; }
extern "C" peach_service_text peach_service_value_text(const peach_service_value* value) { return value ? peach_service_text{value->text.data(), value->text.size()} : peach_service_text{nullptr, 0}; }
extern "C" size_t peach_service_value_size(const peach_service_value* value) { return value ? value->items.size() : 0; }
extern "C" const peach_service_value* peach_service_value_at(const peach_service_value* value, size_t index) { return value && index < value->items.size() ? &value->items[index] : nullptr; }
extern "C" peach_service_text peach_service_value_key(const peach_service_value* value, size_t index) { return value && index < value->keys.size() ? peach_service_text{value->keys[index].data(), value->keys[index].size()} : peach_service_text{nullptr, 0}; }
extern "C" const peach_service_value* peach_service_value_get(const peach_service_value* value, const char* key, size_t len) { return value && key ? &value->get(std::string(key, len)) : nullptr; }
extern "C" void peach_service_value_set_number(peach_service_value* value, double number) { if (value) value->number = number; }
extern "C" void peach_service_value_set_text(peach_service_value* value, const char* text, size_t len) { if (value && (text || !len)) value->text.assign(text ? text : "", len); }
extern "C" void peach_service_value_set(peach_service_value* value, const char* key, size_t len, const peach_service_value* child) { if (value && key && child) value->set(std::string(key, len), *child); }
extern "C" void peach_service_value_append(peach_service_value* value, const peach_service_value* child) { if (value && child) value->items.push_back(*child); }
extern "C" void peach_service_value_set_resource(peach_service_value* value, const char* type, size_t len, void* user, void (*release)(void*)) {
  if (!value) return;
  value->kind = PEACH_SERVICE_RESOURCE;
  value->text.assign(type ? type : "", type ? len : 0);
  value->resource = std::shared_ptr<peach_service_resource>(new peach_service_resource{user, release});
}
extern "C" void* peach_service_value_resource(const peach_service_value* value) { return value && value->resource ? value->resource->user : nullptr; }
extern "C" void peach_service_run(void (*callback)(void*), void* context) { if (callback) callback(context); }

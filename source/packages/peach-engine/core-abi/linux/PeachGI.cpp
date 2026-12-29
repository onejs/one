#include "PeachGI.h"

#include <girepository/girepository.h>
#include <girepository/girffi.h>
#include <glib-object.h>

#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// GObject Introspection for JavaScript. Each GType becomes a JavaScript class
// whose prototype carries its methods and properties, built from the typelibs
// the first time it is reached, so every introspected GNOME API is usable
// without generated native code.
namespace peach::gi {
namespace {
GIRepository* repository;
std::unordered_map<std::string, napi_ref> classes;
GQuark wrapperQuark;

struct Wrapped {
  void* pointer;
  GIBaseInfo* info;  // the struct or union info of a boxed value; null for objects
  GType gtype;
  bool isObject;
  bool owned;
  napi_ref self;  // weak, for objects: the one JavaScript wrapper of the GObject
};

// set while a native value is wrapped, so the class constructor adopts it
Wrapped* adopting;

struct Entry {
  GIFunctionInfo* info;  // null for the GObject connect and disconnect methods
  bool connect;          // given a signal name, this method connects a handler
  bool disconnect;
};

struct Accessor {
  GParamSpec* spec;
  GIFieldInfo* field;
};

using Cleanup = std::vector<std::function<void()>>;

struct Failure {
  std::string message;
};

std::string utf8(napi_env env, napi_value value) {
  napi_value string = value;
  napi_valuetype type;
  napi_typeof(env, value, &type);
  if (type != napi_string) napi_coerce_to_string(env, value, &string);
  size_t length = 0;
  napi_get_value_string_utf8(env, string, nullptr, 0, &length);
  std::string result(length, '\0');
  napi_get_value_string_utf8(env, string, result.data(), length + 1, &length);
  return result;
}

napi_value text(napi_env env, const char* value) {
  napi_value result;
  if (!value) napi_get_null(env, &result);
  else napi_create_string_utf8(env, value, NAPI_AUTO_LENGTH, &result);
  return result;
}

napi_value undefined(napi_env env) {
  napi_value result;
  napi_get_undefined(env, &result);
  return result;
}

napi_value null(napi_env env) {
  napi_value result;
  napi_get_null(env, &result);
  return result;
}

napi_value number(napi_env env, double value) {
  napi_value result;
  napi_create_double(env, value, &result);
  return result;
}

napi_value boolean(napi_env env, bool value) {
  napi_value result;
  napi_get_boolean(env, value, &result);
  return result;
}

bool truthy(napi_env env, napi_value value) {
  napi_value coerced;
  bool result = false;
  napi_coerce_to_bool(env, value, &coerced);
  napi_get_value_bool(env, coerced, &result);
  return result;
}

double real(napi_env env, napi_value value) {
  napi_value coerced;
  double result = 0;
  napi_coerce_to_number(env, value, &coerced);
  napi_get_value_double(env, coerced, &result);
  return result;
}

bool missing(napi_env env, napi_value value) {
  napi_valuetype type;
  napi_typeof(env, value, &type);
  return type == napi_undefined || type == napi_null;
}

void throwGError(napi_env env, GError* failure) {
  napi_value error;
  napi_create_error(env, nullptr, text(env, failure->message), &error);
  napi_set_named_property(env, error, "domain", text(env, g_quark_to_string(failure->domain)));
  napi_set_named_property(env, error, "code", number(env, failure->code));
  g_error_free(failure);
  napi_throw(env, error);
}

// a JavaScript handler called from GTK has no caller to throw to
void report(napi_env env) {
  napi_value exception;
  if (napi_get_and_clear_last_exception(env, &exception) != napi_ok) return;
  napi_valuetype type;
  napi_typeof(env, exception, &type);
  bool hasStack = false;
  if (type == napi_object) napi_has_named_property(env, exception, "stack", &hasStack);
  napi_value stack = exception;
  if (hasStack) napi_get_named_property(env, exception, "stack", &stack);
  std::fprintf(stderr, "%s\n", utf8(env, stack).c_str());
}

Wrapped* unwrap(napi_env env, napi_value value) {
  napi_valuetype type;
  napi_typeof(env, value, &type);
  void* data = nullptr;
  if (type != napi_object || napi_unwrap(env, value, &data) != napi_ok) return nullptr;
  return static_cast<Wrapped*>(data);
}

std::vector<napi_value> arguments(napi_env env, napi_callback_info info, napi_value* self, void** data) {
  size_t count = 0;
  napi_get_cb_info(env, info, &count, nullptr, self, data);
  std::vector<napi_value> values(count);
  if (count) napi_get_cb_info(env, info, &count, values.data(), nullptr, nullptr);
  return values;
}

napi_value invoke(napi_env env, GIFunctionInfo* info, Wrapped* instance, size_t count, napi_value* values);
napi_value connect(napi_env env, Wrapped* self, size_t count, napi_value* values);
napi_value toJS(napi_env env, GITypeInfo* type, GIArgument* argument, GITransfer transfer, gssize length);
bool fromJS(napi_env env, napi_value value, GITypeInfo* type, GITransfer transfer, bool nullable, GIArgument* out,
            Cleanup& cleanup, Failure& failure, gsize* length = nullptr, GIScopeType scope = GI_SCOPE_TYPE_CALL,
            void** closure = nullptr);
napi_value fromGValue(napi_env env, const GValue* value, bool takeObject = false);
GClosure* jsClosure(napi_env env, napi_value function, bool takeInvocation = false);
bool toGValue(napi_env env, napi_value value, GValue* out, Failure& failure);

// ---- classes

void releaseWrapped(Wrapped* wrapped) {
  if (wrapped->owned) {
    if (wrapped->isObject) g_object_unref(wrapped->pointer);
    else if (wrapped->gtype == G_TYPE_VARIANT) g_variant_unref(static_cast<GVariant*>(wrapped->pointer));
    else if (G_TYPE_IS_BOXED(wrapped->gtype) && wrapped->gtype != G_TYPE_BOXED) g_boxed_free(wrapped->gtype, wrapped->pointer);
    else g_free(wrapped->pointer);
  }
  if (wrapped->info) gi_base_info_unref(wrapped->info);
  delete wrapped;
}

napi_value construct(napi_env env, napi_callback_info info) {
  napi_value self;
  void* data;
  arguments(env, info, &self, &data);
  auto* wrapped = adopting;
  adopting = nullptr;
  if (!wrapped) {
    napi_throw_error(env, nullptr, "create GNOME objects with their constructor functions, such as Button.new()");
    return nullptr;
  }
  napi_wrap(env, self, wrapped, [](napi_env env, void* data, void*) {
    auto* wrapped = static_cast<Wrapped*>(data);
    if (wrapped->isObject) {
      g_object_set_qdata(G_OBJECT(wrapped->pointer), wrapperQuark, nullptr);
      napi_delete_reference(env, wrapped->self);
    }
    // releasing can run GObject code, which waits for the main loop rather than the collector
    g_idle_add_once([](gpointer data) { releaseWrapped(static_cast<Wrapped*>(data)); }, wrapped);
  }, nullptr, wrapped->isObject ? &wrapped->self : nullptr);
  return self;
}

napi_value callEntry(napi_env env, napi_callback_info callback) {
  napi_value self;
  void* data;
  auto values = arguments(env, callback, &self, &data);
  const auto entry = static_cast<Entry*>(data);
  Wrapped* instance = unwrap(env, self);
  if (entry->disconnect) {
    if (instance && !values.empty()) g_signal_handler_disconnect(instance->pointer, gulong(real(env, values[0])));
    return undefined(env);
  }
  if (entry->connect && instance) {
    napi_valuetype first = napi_undefined;
    if (!values.empty()) napi_typeof(env, values[0], &first);
    if (!entry->info || first == napi_string) return connect(env, instance, values.size(), values.data());
  }
  if (!(gi_function_info_get_flags(entry->info) & GI_FUNCTION_IS_METHOD))
    return invoke(env, entry->info, nullptr, values.size(), values.data());
  if (instance) return invoke(env, entry->info, instance, values.size(), values.data());
  // a method read from its class takes the instance first
  instance = values.empty() ? nullptr : unwrap(env, values[0]);
  if (!instance) {
    napi_throw_type_error(env, nullptr, "this method needs an instance");
    return nullptr;
  }
  return invoke(env, entry->info, instance, values.size() - 1, values.data() + 1);
}

napi_value getAccessor(napi_env env, napi_callback_info callback) {
  napi_value self;
  void* data;
  arguments(env, callback, &self, &data);
  const auto accessor = static_cast<Accessor*>(data);
  const auto wrapped = unwrap(env, self);
  if (!wrapped) return undefined(env);
  if (accessor->spec) {
    GValue value = G_VALUE_INIT;
    g_value_init(&value, accessor->spec->value_type);
    g_object_get_property(G_OBJECT(wrapped->pointer), accessor->spec->name, &value);
    const auto result = fromGValue(env, &value);
    g_value_unset(&value);
    return result;
  }
  GIArgument value{};
  if (!gi_field_info_get_field(accessor->field, wrapped->pointer, &value)) return undefined(env);
  const auto type = gi_field_info_get_type_info(accessor->field);
  const auto result = toJS(env, type, &value, GI_TRANSFER_NOTHING, -1);
  gi_base_info_unref(type);
  return result;
}

napi_value setAccessor(napi_env env, napi_callback_info callback) {
  napi_value self;
  void* data;
  auto values = arguments(env, callback, &self, &data);
  const auto accessor = static_cast<Accessor*>(data);
  const auto wrapped = unwrap(env, self);
  if (!wrapped || values.empty()) return undefined(env);
  Failure failure;
  if (accessor->spec) {
    GValue value = G_VALUE_INIT;
    g_value_init(&value, accessor->spec->value_type);
    if (toGValue(env, values[0], &value, failure)) g_object_set_property(G_OBJECT(wrapped->pointer), accessor->spec->name, &value);
    g_value_unset(&value);
  } else {
    const auto type = gi_field_info_get_type_info(accessor->field);
    GIArgument value{};
    Cleanup cleanup;
    if (fromJS(env, values[0], type, GI_TRANSFER_NOTHING, true, &value, cleanup, failure))
      gi_field_info_set_field(accessor->field, wrapped->pointer, &value);
    for (auto& run : cleanup) run();
    gi_base_info_unref(type);
  }
  if (!failure.message.empty()) napi_throw_type_error(env, nullptr, failure.message.c_str());
  return undefined(env);
}

napi_value hasInstance(napi_env env, napi_callback_info callback) {
  napi_value self;
  void* data;
  auto values = arguments(env, callback, &self, &data);
  const auto gtype = GType(reinterpret_cast<uintptr_t>(data));
  const auto wrapped = values.empty() ? nullptr : unwrap(env, values[0]);
  return boolean(env, wrapped && wrapped->isObject && g_type_is_a(G_OBJECT_TYPE(wrapped->pointer), gtype));
}

void setPrototypeOf(napi_env env, napi_value object, napi_value prototype) {
  napi_value global, objectConstructor, set;
  napi_get_global(env, &global);
  napi_get_named_property(env, global, "Object", &objectConstructor);
  napi_get_named_property(env, objectConstructor, "setPrototypeOf", &set);
  napi_value args[] = {object, prototype};
  napi_call_function(env, objectConstructor, set, 2, args, nullptr);
}

struct Members {
  std::vector<napi_property_descriptor> properties;
  std::vector<std::string> instanceNames, staticNames;

  bool claim(const std::string& name, bool statics) {
    auto& names = statics ? staticNames : instanceNames;
    for (const auto& existing : names)
      if (existing == name) return false;
    names.push_back(name);
    return true;
  }

  void method(GIFunctionInfo* info) {
    const std::string name = gi_base_info_get_name(GI_BASE_INFO(info));
    const bool statics = !(gi_function_info_get_flags(info) & GI_FUNCTION_IS_METHOD);
    if (!claim(name, statics)) {
      gi_base_info_unref(info);
      return;
    }
    napi_property_descriptor descriptor{};
    descriptor.utf8name = g_intern_string(name.c_str());
    descriptor.method = callEntry;
    descriptor.attributes = napi_property_attributes(napi_writable | napi_configurable | (statics ? napi_static : 0));
    descriptor.data = new Entry{info, name == "connect", false};
    properties.push_back(descriptor);
  }

  void methods(GIBaseInfo* info) {
    if (GI_IS_OBJECT_INFO(info))
      for (guint i = 0; i < gi_object_info_get_n_methods(GI_OBJECT_INFO(info)); i++) method(gi_object_info_get_method(GI_OBJECT_INFO(info), i));
    else if (GI_IS_INTERFACE_INFO(info))
      for (guint i = 0; i < gi_interface_info_get_n_methods(GI_INTERFACE_INFO(info)); i++) method(gi_interface_info_get_method(GI_INTERFACE_INFO(info), i));
    else if (GI_IS_STRUCT_INFO(info))
      for (guint i = 0; i < gi_struct_info_get_n_methods(GI_STRUCT_INFO(info)); i++) method(gi_struct_info_get_method(GI_STRUCT_INFO(info), i));
    else if (GI_IS_UNION_INFO(info))
      for (guint i = 0; i < gi_union_info_get_n_methods(GI_UNION_INFO(info)); i++) method(gi_union_info_get_method(GI_UNION_INFO(info), i));
  }

  void accessor(const std::string& name, Accessor* data, bool writable) {
    if (!claim(name, false)) {
      delete data;
      return;
    }
    napi_property_descriptor descriptor{};
    descriptor.utf8name = g_intern_string(name.c_str());
    descriptor.getter = getAccessor;
    if (writable) descriptor.setter = setAccessor;
    descriptor.attributes = napi_configurable;
    descriptor.data = data;
    properties.push_back(descriptor);
  }
};

// the JavaScript class for a registered type, or for a plain struct given its info
napi_value classFor(napi_env env, GType gtype, GIBaseInfo* given = nullptr) {
  const std::string key = gtype ? g_type_name(gtype)
                                : std::string(gi_base_info_get_namespace(given)) + "." + gi_base_info_get_name(given);
  if (const auto found = classes.find(key); found != classes.end()) {
    napi_value cls;
    napi_get_reference_value(env, found->second, &cls);
    return cls;
  }
  GIBaseInfo* info = given ? gi_base_info_ref(given) : gi_repository_find_by_gtype(repository, gtype);
  Members members;
  if (info) members.methods(info);
  const bool isObject = gtype && G_TYPE_IS_OBJECT(gtype);
  if (isObject) {
    // an object class also carries the methods of the interfaces it adds over its parent
    guint count = 0, parentCount = 0;
    GType* interfaces = g_type_interfaces(gtype, &count);
    GType* inherited = g_type_parent(gtype) ? g_type_interfaces(g_type_parent(gtype), &parentCount) : nullptr;
    for (guint i = 0; i < count; i++) {
      bool fromParent = false;
      for (guint j = 0; j < parentCount; j++) fromParent = fromParent || inherited[j] == interfaces[i];
      if (fromParent) continue;
      if (const auto interface = gi_repository_find_by_gtype(repository, interfaces[i])) {
        members.methods(interface);
        gi_base_info_unref(interface);
      }
    }
    g_free(interfaces);
    g_free(inherited);
    guint specCount = 0;
    GParamSpec** specs = g_object_class_list_properties(static_cast<GObjectClass*>(g_type_class_ref(gtype)), &specCount);
    for (guint i = 0; i < specCount; i++) {
      const auto spec = specs[i];
      if (spec->owner_type != gtype || !(spec->flags & G_PARAM_READABLE)) continue;
      std::string name = spec->name;
      for (auto& c : name)
        if (c == '-') c = '_';
      members.accessor(name, new Accessor{spec, nullptr}, (spec->flags & G_PARAM_WRITABLE) && !(spec->flags & G_PARAM_CONSTRUCT_ONLY));
    }
    g_free(specs);
    if (gtype == G_TYPE_OBJECT)
      for (const char* name : {"connect", "disconnect"}) {
        if (!members.claim(name, false)) continue;
        napi_property_descriptor descriptor{};
        descriptor.utf8name = name;
        descriptor.method = callEntry;
        descriptor.attributes = napi_property_attributes(napi_writable | napi_configurable);
        descriptor.data = new Entry{nullptr, name[0] == 'c', name[0] == 'd'};
        members.properties.push_back(descriptor);
      }
  } else if (info && GI_IS_STRUCT_INFO(info)) {
    for (guint i = 0; i < gi_struct_info_get_n_fields(GI_STRUCT_INFO(info)); i++) {
      const auto field = gi_struct_info_get_field(GI_STRUCT_INFO(info), i);
      const auto flags = gi_field_info_get_flags(field);
      if (flags & GI_FIELD_IS_READABLE)
        members.accessor(gi_base_info_get_name(GI_BASE_INFO(field)), new Accessor{nullptr, field}, flags & GI_FIELD_IS_WRITABLE);
      else gi_base_info_unref(field);
    }
  }
  if (gtype && G_TYPE_IS_INTERFACE(gtype)) {
    napi_value global, symbol, hasInstanceSymbol;
    napi_get_global(env, &global);
    napi_get_named_property(env, global, "Symbol", &symbol);
    napi_get_named_property(env, symbol, "hasInstance", &hasInstanceSymbol);
    napi_property_descriptor descriptor{};
    descriptor.name = hasInstanceSymbol;
    descriptor.method = hasInstance;
    descriptor.attributes = napi_static;
    descriptor.data = reinterpret_cast<void*>(uintptr_t(gtype));
    members.properties.push_back(descriptor);
  }
  const std::string name = info ? gi_base_info_get_name(info) : g_type_name(gtype);
  napi_value cls;
  napi_define_class(env, name.c_str(), name.size(), construct, nullptr, members.properties.size(), members.properties.data(), &cls);
  if (isObject && g_type_parent(gtype)) {
    const auto parent = classFor(env, g_type_parent(gtype));
    napi_value prototype, parentPrototype;
    napi_get_named_property(env, cls, "prototype", &prototype);
    napi_get_named_property(env, parent, "prototype", &parentPrototype);
    setPrototypeOf(env, prototype, parentPrototype);
    setPrototypeOf(env, cls, parent);
  }
  napi_ref ref;
  napi_create_reference(env, cls, 1, &ref);
  classes.emplace(key, ref);
  if (info) gi_base_info_unref(info);
  return cls;
}

napi_value instance(napi_env env, napi_value cls, Wrapped* wrapped) {
  adopting = wrapped;
  napi_value result;
  napi_new_instance(env, cls, 0, nullptr, &result);
  return result;
}

napi_value wrapObject(napi_env env, GObject* object, bool transferred) {
  if (const auto ref = static_cast<napi_ref>(g_object_get_qdata(object, wrapperQuark))) {
    napi_value existing = nullptr;
    napi_get_reference_value(env, ref, &existing);
    if (existing) {
      if (transferred) g_object_unref(object);
      return existing;
    }
  }
  if (!transferred || g_object_is_floating(object)) g_object_ref_sink(object);
  auto* wrapped = new Wrapped{object, nullptr, G_OBJECT_TYPE(object), true, true, nullptr};
  const auto result = instance(env, classFor(env, wrapped->gtype), wrapped);
  g_object_set_qdata(object, wrapperQuark, wrapped->self);
  return result;
}

napi_value wrapBoxed(napi_env env, void* pointer, GIBaseInfo* info, bool transferred) {
  const auto gtype = info && GI_IS_REGISTERED_TYPE_INFO(info) ? gi_registered_type_info_get_g_type(GI_REGISTERED_TYPE_INFO(info)) : G_TYPE_NONE;
  bool owned = transferred;
  if (gtype == G_TYPE_VARIANT) {
    if (!transferred) g_variant_ref_sink(static_cast<GVariant*>(pointer));
    owned = true;
  } else if (!transferred && G_TYPE_IS_BOXED(gtype) && gtype != G_TYPE_BOXED) {
    pointer = g_boxed_copy(gtype, pointer);
    owned = true;
  }
  auto* wrapped = new Wrapped{pointer, info ? gi_base_info_ref(info) : nullptr, gtype, false, owned, nullptr};
  return instance(env, classFor(env, gtype == G_TYPE_NONE ? 0 : gtype, info), wrapped);
}

// ---- values

double numberOf(const GIArgument* argument, GITypeTag tag) {
  switch (tag) {
    case GI_TYPE_TAG_INT8: return argument->v_int8;
    case GI_TYPE_TAG_UINT8: return argument->v_uint8;
    case GI_TYPE_TAG_INT16: return argument->v_int16;
    case GI_TYPE_TAG_UINT16: return argument->v_uint16;
    case GI_TYPE_TAG_INT32: return argument->v_int32;
    case GI_TYPE_TAG_UINT32: return argument->v_uint32;
    case GI_TYPE_TAG_INT64: return double(argument->v_int64);
    case GI_TYPE_TAG_UINT64: return double(argument->v_uint64);
    case GI_TYPE_TAG_FLOAT: return argument->v_float;
    case GI_TYPE_TAG_DOUBLE: return argument->v_double;
    case GI_TYPE_TAG_GTYPE: return double(argument->v_size);
    default: return 0;
  }
}

void setNumber(GIArgument* argument, GITypeTag tag, double value) {
  switch (tag) {
    case GI_TYPE_TAG_INT8: argument->v_int8 = gint8(value); break;
    case GI_TYPE_TAG_UINT8: argument->v_uint8 = guint8(value); break;
    case GI_TYPE_TAG_INT16: argument->v_int16 = gint16(value); break;
    case GI_TYPE_TAG_UINT16: argument->v_uint16 = guint16(value); break;
    case GI_TYPE_TAG_INT32: argument->v_int32 = gint32(value); break;
    case GI_TYPE_TAG_UINT32: argument->v_uint32 = guint32(value); break;
    case GI_TYPE_TAG_INT64: argument->v_int64 = gint64(value); break;
    case GI_TYPE_TAG_UINT64: argument->v_uint64 = guint64(value); break;
    case GI_TYPE_TAG_FLOAT: argument->v_float = float(value); break;
    case GI_TYPE_TAG_DOUBLE: argument->v_double = value; break;
    case GI_TYPE_TAG_GTYPE: argument->v_size = gsize(value); break;
    default: break;
  }
}

bool isNumeric(GITypeTag tag) {
  return (tag >= GI_TYPE_TAG_INT8 && tag <= GI_TYPE_TAG_DOUBLE) || tag == GI_TYPE_TAG_GTYPE;
}

// the size of an inline struct or union, or zero for any other type
gsize inlineSize(GITypeInfo* type) {
  if (gi_type_info_get_tag(type) != GI_TYPE_TAG_INTERFACE || gi_type_info_is_pointer(type)) return 0;
  const auto info = gi_type_info_get_interface(type);
  gsize size = 0;
  if (GI_IS_STRUCT_INFO(info)) size = gi_struct_info_get_size(GI_STRUCT_INFO(info));
  else if (GI_IS_UNION_INFO(info)) size = gi_union_info_get_size(GI_UNION_INFO(info));
  gi_base_info_unref(info);
  return size;
}

gsize elementSize(GITypeInfo* item) {
  if (gi_type_info_is_pointer(item)) return sizeof(void*);
  switch (gi_type_info_get_tag(item)) {
    case GI_TYPE_TAG_BOOLEAN: return sizeof(gboolean);
    case GI_TYPE_TAG_INT8: case GI_TYPE_TAG_UINT8: return 1;
    case GI_TYPE_TAG_INT16: case GI_TYPE_TAG_UINT16: return 2;
    case GI_TYPE_TAG_INT32: case GI_TYPE_TAG_UINT32: case GI_TYPE_TAG_UNICHAR: case GI_TYPE_TAG_FLOAT: return 4;
    case GI_TYPE_TAG_INT64: case GI_TYPE_TAG_UINT64: case GI_TYPE_TAG_DOUBLE: case GI_TYPE_TAG_GTYPE: return 8;
    case GI_TYPE_TAG_INTERFACE: {
      if (const auto size = inlineSize(item)) return size;
      const auto info = gi_type_info_get_interface(item);
      const gsize size = GI_IS_ENUM_INFO(info) ? 4 : sizeof(void*);
      gi_base_info_unref(info);
      return size;
    }
    default: return sizeof(void*);
  }
}

napi_value arrayToJS(napi_env env, GITypeInfo* type, void* data, gssize length, GITransfer transfer) {
  const auto item = gi_type_info_get_param_type(type, 0);
  const auto arrayType = gi_type_info_get_array_type(type);
  const char* base = static_cast<const char*>(data);
  const auto size = elementSize(item);
  const bool inline_ = inlineSize(item) > 0;
  gsize count = 0;
  if (arrayType == GI_ARRAY_TYPE_C) {
    gsize fixed = 0;
    if (length >= 0) count = gsize(length);
    else if (gi_type_info_get_array_fixed_size(type, &fixed)) count = fixed;
    else if (gi_type_info_is_zero_terminated(type) && base)
      for (;; count++) {
        bool zero = true;
        for (gsize i = 0; i < size && zero; i++) zero = base[count * size + i] == 0;
        if (zero) break;
      }
  } else if (arrayType == GI_ARRAY_TYPE_PTR_ARRAY && data) {
    base = reinterpret_cast<const char*>(static_cast<GPtrArray*>(data)->pdata);
    count = static_cast<GPtrArray*>(data)->len;
  } else if (data) {
    base = static_cast<GArray*>(data)->data;
    count = static_cast<GArray*>(data)->len;
  }
  napi_value result;
  if (gi_type_info_get_tag(item) == GI_TYPE_TAG_UINT8 && !gi_type_info_is_pointer(item)) {
    void* bytes;
    napi_value buffer;
    napi_create_arraybuffer(env, count, &bytes, &buffer);
    if (count) std::memcpy(bytes, base, count);
    napi_create_typedarray(env, napi_uint8_array, count, buffer, 0, &result);
  } else {
    napi_create_array_with_length(env, count, &result);
    const auto itemTransfer = transfer == GI_TRANSFER_EVERYTHING ? GI_TRANSFER_EVERYTHING : GI_TRANSFER_NOTHING;
    for (gsize i = 0; i < count; i++) {
      GIArgument value{};
      if (inline_) value.v_pointer = const_cast<char*>(base + i * size);
      else std::memcpy(&value, base + i * size, size);
      napi_set_element(env, result, uint32_t(i), toJS(env, item, &value, inline_ ? GI_TRANSFER_NOTHING : itemTransfer, -1));
    }
  }
  if (transfer != GI_TRANSFER_NOTHING && data) {
    if (arrayType == GI_ARRAY_TYPE_C) g_free(data);
    else if (arrayType == GI_ARRAY_TYPE_PTR_ARRAY) g_ptr_array_unref(static_cast<GPtrArray*>(data));
    else if (arrayType == GI_ARRAY_TYPE_BYTE_ARRAY) g_byte_array_unref(static_cast<GByteArray*>(data));
    else g_array_unref(static_cast<GArray*>(data));
  }
  gi_base_info_unref(item);
  return result;
}

napi_value toJS(napi_env env, GITypeInfo* type, GIArgument* argument, GITransfer transfer, gssize length) {
  const auto tag = gi_type_info_get_tag(type);
  switch (tag) {
    case GI_TYPE_TAG_VOID:
      return undefined(env);
    case GI_TYPE_TAG_BOOLEAN:
      return boolean(env, argument->v_boolean);
    case GI_TYPE_TAG_UNICHAR: {
      char buffer[8] = {};
      g_unichar_to_utf8(argument->v_uint32, buffer);
      return text(env, buffer);
    }
    case GI_TYPE_TAG_UTF8:
    case GI_TYPE_TAG_FILENAME: {
      const auto value = text(env, static_cast<const char*>(argument->v_pointer));
      if (transfer != GI_TRANSFER_NOTHING) g_free(argument->v_pointer);
      return value;
    }
    case GI_TYPE_TAG_ARRAY:
      if (!argument->v_pointer && gi_type_info_get_array_type(type) != GI_ARRAY_TYPE_C) return null(env);
      return arrayToJS(env, type, argument->v_pointer, length, transfer);
    case GI_TYPE_TAG_GLIST:
    case GI_TYPE_TAG_GSLIST: {
      const auto item = gi_type_info_get_param_type(type, 0);
      napi_value result;
      napi_create_array(env, &result);
      uint32_t index = 0;
      const auto itemTransfer = transfer == GI_TRANSFER_EVERYTHING ? GI_TRANSFER_EVERYTHING : GI_TRANSFER_NOTHING;
      // a GList cell starts with the same data and next fields as a GSList cell
      for (auto node = static_cast<GSList*>(argument->v_pointer); node; node = node->next) {
        GIArgument value{};
        value.v_pointer = node->data;
        napi_set_element(env, result, index++, toJS(env, item, &value, itemTransfer, -1));
      }
      if (transfer != GI_TRANSFER_NOTHING) {
        if (tag == GI_TYPE_TAG_GLIST) g_list_free(static_cast<GList*>(argument->v_pointer));
        else g_slist_free(static_cast<GSList*>(argument->v_pointer));
      }
      gi_base_info_unref(item);
      return result;
    }
    case GI_TYPE_TAG_GHASH: {
      const auto table = static_cast<GHashTable*>(argument->v_pointer);
      if (!table) return null(env);
      napi_value object;
      napi_create_object(env, &object);
      const auto keyType = gi_type_info_get_param_type(type, 0);
      const auto valueType = gi_type_info_get_param_type(type, 1);
      GHashTableIter iter;
      gpointer key, value;
      g_hash_table_iter_init(&iter, table);
      while (g_hash_table_iter_next(&iter, &key, &value)) {
        GIArgument keyArgument{}, valueArgument{};
        keyArgument.v_pointer = key;
        valueArgument.v_pointer = value;
        napi_set_property(env, object, toJS(env, keyType, &keyArgument, GI_TRANSFER_NOTHING, -1),
                          toJS(env, valueType, &valueArgument, GI_TRANSFER_NOTHING, -1));
      }
      if (transfer != GI_TRANSFER_NOTHING) g_hash_table_unref(table);
      gi_base_info_unref(keyType);
      gi_base_info_unref(valueType);
      return object;
    }
    case GI_TYPE_TAG_ERROR: {
      const auto failure = static_cast<GError*>(argument->v_pointer);
      if (!failure) return null(env);
      napi_value error;
      napi_create_error(env, nullptr, text(env, failure->message), &error);
      if (transfer != GI_TRANSFER_NOTHING) g_error_free(failure);
      return error;
    }
    case GI_TYPE_TAG_INTERFACE: {
      const auto info = gi_type_info_get_interface(type);
      napi_value result = null(env);
      if (GI_IS_ENUM_INFO(info)) {
        result = number(env, numberOf(argument, gi_enum_info_get_storage_type(GI_ENUM_INFO(info))));
      } else if (!argument->v_pointer) {
        result = null(env);
      } else if ((GI_IS_OBJECT_INFO(info) || GI_IS_INTERFACE_INFO(info)) && G_IS_OBJECT(argument->v_pointer)) {
        result = wrapObject(env, G_OBJECT(argument->v_pointer), transfer != GI_TRANSFER_NOTHING);
      } else if (GI_IS_STRUCT_INFO(info) || GI_IS_UNION_INFO(info) || GI_IS_OBJECT_INFO(info)) {
        if (gi_registered_type_info_get_g_type(GI_REGISTERED_TYPE_INFO(info)) == G_TYPE_VALUE) {
          result = fromGValue(env, static_cast<GValue*>(argument->v_pointer));
          if (transfer != GI_TRANSFER_NOTHING) {
            g_value_unset(static_cast<GValue*>(argument->v_pointer));
            g_free(argument->v_pointer);
          }
        } else {
          result = wrapBoxed(env, argument->v_pointer, info, transfer != GI_TRANSFER_NOTHING);
        }
      }
      gi_base_info_unref(info);
      return result;
    }
    default:
      return number(env, numberOf(argument, tag));
  }
}

// ---- callbacks

struct Closure {
  napi_env env;
  GICallableInfo* info;
  napi_ref function;
  ffi_cif cif;
  ffi_closure* closure;
  GIScopeType scope;
};

void freeClosure(void* data) {
  auto* closure = static_cast<Closure*>(data);
  napi_delete_reference(closure->env, closure->function);
  gi_callable_info_destroy_closure(closure->info, closure->closure);
  gi_base_info_unref(closure->info);
  delete closure;
}

void callClosure(ffi_cif*, void* result, void** values, void* data) {
  auto* closure = static_cast<Closure*>(data);
  const auto env = closure->env;
  napi_handle_scope scope;
  napi_open_handle_scope(env, &scope);
  std::vector<napi_value> arguments;
  for (guint i = 0; i < guint(gi_callable_info_get_n_args(closure->info)); i++) {
    const auto arg = gi_callable_info_get_arg(closure->info, i);
    const auto type = gi_arg_info_get_type_info(arg);
    guint closureIndex = 0;
    const bool userData = gi_arg_info_get_closure_index(arg, &closureIndex) && closureIndex == i;
    if (!userData && gi_arg_info_get_direction(arg) == GI_DIRECTION_IN)
      arguments.push_back(toJS(env, type, static_cast<GIArgument*>(values[i]), GI_TRANSFER_NOTHING, -1));
    gi_base_info_unref(type);
    gi_base_info_unref(arg);
  }
  napi_value function, returned = nullptr;
  napi_get_reference_value(env, closure->function, &function);
  const bool called = napi_call_function(env, undefined(env), function, arguments.size(), arguments.data(), &returned) == napi_ok;
  if (!called) report(env);
  const auto resultType = gi_callable_info_get_return_type(closure->info);
  const auto tag = gi_type_info_get_tag(resultType);
  if (tag != GI_TYPE_TAG_VOID) {
    GIArgument value{};
    Cleanup cleanup;
    Failure failure;
    if (called) fromJS(env, returned, resultType, gi_callable_info_get_caller_owns(closure->info), true, &value, cleanup, failure);
    // ffi widens small integer results to a full register
    if (tag == GI_TYPE_TAG_BOOLEAN) *static_cast<ffi_sarg*>(result) = value.v_boolean;
    else if (tag == GI_TYPE_TAG_FLOAT) *static_cast<float*>(result) = value.v_float;
    else if (tag == GI_TYPE_TAG_DOUBLE) *static_cast<double*>(result) = value.v_double;
    else if (isNumeric(tag) && tag != GI_TYPE_TAG_INT64 && tag != GI_TYPE_TAG_UINT64 && tag != GI_TYPE_TAG_GTYPE)
      *static_cast<ffi_sarg*>(result) = ffi_sarg(numberOf(&value, tag));
    else std::memcpy(result, &value, sizeof(void*));
  }
  gi_base_info_unref(resultType);
  napi_close_handle_scope(env, scope);
  if (closure->scope == GI_SCOPE_TYPE_ASYNC) freeClosure(closure);
}

// ---- JavaScript to C

bool fromJS(napi_env env, napi_value value, GITypeInfo* type, GITransfer transfer, bool nullable, GIArgument* out,
            Cleanup& cleanup, Failure& failure, gsize* length, GIScopeType scope, void** made) {
  const auto tag = gi_type_info_get_tag(type);
  std::memset(out, 0, sizeof *out);
  if (missing(env, value) && (gi_type_info_is_pointer(type) || tag == GI_TYPE_TAG_UTF8 || tag == GI_TYPE_TAG_FILENAME)) {
    if (!nullable && tag != GI_TYPE_TAG_ARRAY) {
      failure.message = "a value is required";
      return false;
    }
    if (length) *length = 0;
    return true;
  }
  switch (tag) {
    case GI_TYPE_TAG_VOID:
      return true;
    case GI_TYPE_TAG_BOOLEAN:
      out->v_boolean = truthy(env, value);
      return true;
    case GI_TYPE_TAG_UNICHAR: {
      const auto string = utf8(env, value);
      out->v_uint32 = string.empty() ? 0 : g_utf8_get_char(string.c_str());
      return true;
    }
    case GI_TYPE_TAG_UTF8:
    case GI_TYPE_TAG_FILENAME:
      out->v_pointer = g_strdup(utf8(env, value).c_str());
      if (transfer == GI_TRANSFER_NOTHING) cleanup.push_back([pointer = out->v_pointer] { g_free(pointer); });
      return true;
    case GI_TYPE_TAG_ARRAY: {
      bool typed = false, array = false;
      napi_is_typedarray(env, value, &typed);
      napi_is_array(env, value, &array);
      if (gi_type_info_get_array_type(type) != GI_ARRAY_TYPE_C || (!typed && !array)) {
        failure.message = "an array is required";
        return false;
      }
      if (typed) {
        size_t count, offset;
        void* bytes;
        napi_value buffer;
        napi_typedarray_type kind;
        napi_get_typedarray_info(env, value, &kind, &count, &bytes, &buffer, &offset);
        auto* data = static_cast<char*>(g_malloc0(count + 1));
        if (count) std::memcpy(data, bytes, count);
        out->v_pointer = data;
        if (length) *length = count;
        if (transfer == GI_TRANSFER_NOTHING) cleanup.push_back([data] { g_free(data); });
        return true;
      }
      const auto item = gi_type_info_get_param_type(type, 0);
      const auto size = elementSize(item);
      const bool inline_ = inlineSize(item) > 0;
      uint32_t count = 0;
      napi_get_array_length(env, value, &count);
      auto* data = static_cast<char*>(g_malloc0((count + 1) * size));
      const auto itemTransfer = transfer == GI_TRANSFER_EVERYTHING ? GI_TRANSFER_EVERYTHING : GI_TRANSFER_NOTHING;
      bool ok = true;
      for (uint32_t i = 0; i < count && ok; i++) {
        napi_value entryValue;
        napi_get_element(env, value, i, &entryValue);
        GIArgument entry{};
        ok = fromJS(env, entryValue, item, inline_ ? GI_TRANSFER_NOTHING : itemTransfer, true, &entry, cleanup, failure);
        if (!inline_) std::memcpy(data + i * size, &entry, size);
        else if (entry.v_pointer) std::memcpy(data + i * size, entry.v_pointer, size);
      }
      gi_base_info_unref(item);
      out->v_pointer = data;
      if (length) *length = count;
      if (transfer != GI_TRANSFER_EVERYTHING) cleanup.push_back([data] { g_free(data); });
      return ok;
    }
    case GI_TYPE_TAG_GLIST:
    case GI_TYPE_TAG_GSLIST: {
      bool array = false;
      napi_is_array(env, value, &array);
      if (!array) {
        failure.message = "an array is required";
        return false;
      }
      const auto item = gi_type_info_get_param_type(type, 0);
      uint32_t count = 0;
      napi_get_array_length(env, value, &count);
      std::vector<void*> items;
      bool ok = true;
      for (uint32_t i = 0; i < count && ok; i++) {
        napi_value entryValue;
        napi_get_element(env, value, i, &entryValue);
        GIArgument entry{};
        ok = fromJS(env, entryValue, item, GI_TRANSFER_NOTHING, true, &entry, cleanup, failure);
        items.push_back(entry.v_pointer);
      }
      gi_base_info_unref(item);
      if (tag == GI_TYPE_TAG_GLIST) {
        GList* list = nullptr;
        for (auto it = items.rbegin(); it != items.rend(); ++it) list = g_list_prepend(list, *it);
        out->v_pointer = list;
        if (transfer == GI_TRANSFER_NOTHING) cleanup.push_back([list] { g_list_free(list); });
      } else {
        GSList* list = nullptr;
        for (auto it = items.rbegin(); it != items.rend(); ++it) list = g_slist_prepend(list, *it);
        out->v_pointer = list;
        if (transfer == GI_TRANSFER_NOTHING) cleanup.push_back([list] { g_slist_free(list); });
      }
      return ok;
    }
    case GI_TYPE_TAG_INTERFACE: {
      const auto info = gi_type_info_get_interface(type);
      const auto done = [&](bool ok) {
        gi_base_info_unref(info);
        return ok;
      };
      if (GI_IS_ENUM_INFO(info)) {
        setNumber(out, gi_enum_info_get_storage_type(GI_ENUM_INFO(info)), real(env, value));
        return done(true);
      }
      if (GI_IS_CALLBACK_INFO(info)) {
        napi_valuetype kind;
        napi_typeof(env, value, &kind);
        if (kind != napi_function) {
          failure.message = "a function is required";
          return done(false);
        }
        auto* closure = new Closure{env, GI_CALLABLE_INFO(gi_base_info_ref(info)), nullptr, {}, nullptr, scope};
        napi_create_reference(env, value, 1, &closure->function);
        closure->closure = gi_callable_info_create_closure(GI_CALLABLE_INFO(info), &closure->cif, callClosure, closure);
        out->v_pointer = gi_callable_info_get_closure_native_address(GI_CALLABLE_INFO(info), closure->closure);
        if (made) *made = closure;
        if (scope == GI_SCOPE_TYPE_CALL) cleanup.push_back([closure] { freeClosure(closure); });
        return done(true);
      }
      const auto wrapped = unwrap(env, value);
      if (!wrapped && GI_IS_REGISTERED_TYPE_INFO(info) &&
          gi_registered_type_info_get_g_type(GI_REGISTERED_TYPE_INFO(info)) == G_TYPE_VALUE) {
        auto* gvalue = g_new0(GValue, 1);
        cleanup.push_back([gvalue] {
          if (G_IS_VALUE(gvalue)) g_value_unset(gvalue);
          g_free(gvalue);
        });
        out->v_pointer = gvalue;
        return done(toGValue(env, value, gvalue, failure));
      }
      if (!wrapped) {
        failure.message = std::string("a ") + gi_base_info_get_name(info) + " is required";
        return done(false);
      }
      out->v_pointer = wrapped->pointer;
      if (transfer != GI_TRANSFER_NOTHING) {
        if (wrapped->isObject) g_object_ref(wrapped->pointer);
        else if (wrapped->gtype == G_TYPE_VARIANT) g_variant_ref(static_cast<GVariant*>(wrapped->pointer));
        else if (G_TYPE_IS_BOXED(wrapped->gtype) && wrapped->gtype != G_TYPE_BOXED) out->v_pointer = g_boxed_copy(wrapped->gtype, wrapped->pointer);
      }
      return done(true);
    }
    default:
      if (isNumeric(tag)) {
        setNumber(out, tag, real(env, value));
        return true;
      }
      failure.message = "this argument type cannot cross from JavaScript";
      return false;
  }
}

// ---- GValue

napi_value fromGValue(napi_env env, const GValue* value, bool takeObject) {
  const auto type = G_VALUE_TYPE(value);
  switch (G_TYPE_FUNDAMENTAL(type)) {
    case G_TYPE_BOOLEAN: return boolean(env, g_value_get_boolean(value));
    case G_TYPE_CHAR: return number(env, g_value_get_schar(value));
    case G_TYPE_UCHAR: return number(env, g_value_get_uchar(value));
    case G_TYPE_INT: return number(env, g_value_get_int(value));
    case G_TYPE_UINT: return number(env, g_value_get_uint(value));
    case G_TYPE_LONG: return number(env, double(g_value_get_long(value)));
    case G_TYPE_ULONG: return number(env, double(g_value_get_ulong(value)));
    case G_TYPE_INT64: return number(env, double(g_value_get_int64(value)));
    case G_TYPE_UINT64: return number(env, double(g_value_get_uint64(value)));
    case G_TYPE_FLOAT: return number(env, g_value_get_float(value));
    case G_TYPE_DOUBLE: return number(env, g_value_get_double(value));
    case G_TYPE_ENUM: return number(env, g_value_get_enum(value));
    case G_TYPE_FLAGS: return number(env, g_value_get_flags(value));
    case G_TYPE_STRING: return text(env, g_value_get_string(value));
    case G_TYPE_OBJECT:
    case G_TYPE_INTERFACE: {
      const auto object = g_value_get_object(value);
      return object ? wrapObject(env, G_OBJECT(object), takeObject) : null(env);
    }
    case G_TYPE_BOXED:
    case G_TYPE_VARIANT: {
      const auto pointer = G_TYPE_FUNDAMENTAL(type) == G_TYPE_BOXED ? g_value_get_boxed(value) : g_value_get_variant(value);
      const auto info = pointer ? gi_repository_find_by_gtype(repository, type) : nullptr;
      if (!info) return null(env);
      const auto result = wrapBoxed(env, pointer, info, false);
      gi_base_info_unref(info);
      return result;
    }
    default:
      return null(env);
  }
}

// sets a typed GValue, or types an empty one from the JavaScript value
bool toGValue(napi_env env, napi_value value, GValue* out, Failure& failure) {
  napi_valuetype kind;
  napi_typeof(env, value, &kind);
  if (!G_IS_VALUE(out)) {
    const auto wrapped = unwrap(env, value);
    if (kind == napi_boolean) g_value_init(out, G_TYPE_BOOLEAN);
    else if (kind == napi_number) g_value_init(out, G_TYPE_DOUBLE);
    else if (kind == napi_string) g_value_init(out, G_TYPE_STRING);
    else if (wrapped) g_value_init(out, wrapped->isObject ? G_OBJECT_TYPE(wrapped->pointer) : wrapped->gtype);
    else {
      failure.message = "this value has no GValue type";
      return false;
    }
  }
  const auto type = G_VALUE_TYPE(out);
  switch (G_TYPE_FUNDAMENTAL(type)) {
    case G_TYPE_BOOLEAN: g_value_set_boolean(out, truthy(env, value)); break;
    case G_TYPE_CHAR: g_value_set_schar(out, gint8(real(env, value))); break;
    case G_TYPE_UCHAR: g_value_set_uchar(out, guint8(real(env, value))); break;
    case G_TYPE_INT: g_value_set_int(out, gint(real(env, value))); break;
    case G_TYPE_UINT: g_value_set_uint(out, guint(real(env, value))); break;
    case G_TYPE_LONG: g_value_set_long(out, glong(real(env, value))); break;
    case G_TYPE_ULONG: g_value_set_ulong(out, gulong(real(env, value))); break;
    case G_TYPE_INT64: g_value_set_int64(out, gint64(real(env, value))); break;
    case G_TYPE_UINT64: g_value_set_uint64(out, guint64(real(env, value))); break;
    case G_TYPE_FLOAT: g_value_set_float(out, float(real(env, value))); break;
    case G_TYPE_DOUBLE: g_value_set_double(out, real(env, value)); break;
    case G_TYPE_ENUM: g_value_set_enum(out, gint(real(env, value))); break;
    case G_TYPE_FLAGS: g_value_set_flags(out, guint(real(env, value))); break;
    case G_TYPE_STRING: g_value_set_string(out, missing(env, value) ? nullptr : utf8(env, value).c_str()); break;
    case G_TYPE_OBJECT:
    case G_TYPE_INTERFACE:
    case G_TYPE_BOXED:
    case G_TYPE_VARIANT: {
      const auto wrapped = unwrap(env, value);
      const auto pointer = wrapped ? wrapped->pointer : nullptr;
      if (G_TYPE_FUNDAMENTAL(type) == G_TYPE_BOXED) g_value_set_boxed(out, pointer);
      else if (G_TYPE_FUNDAMENTAL(type) == G_TYPE_VARIANT) {
        if (!missing(env, value) && (!wrapped || wrapped->gtype != G_TYPE_VARIANT)) {
          failure.message = "a GLib.Variant is required";
          return false;
        }
        g_value_set_variant(out, static_cast<GVariant*>(pointer));
      } else g_value_set_object(out, pointer);
      break;
    }
    default:
      failure.message = std::string("cannot set a ") + g_type_name(type) + " from JavaScript";
      return false;
  }
  return true;
}

// ---- invocation

struct ArgState {
  GIArgInfo* arg = nullptr;
  GITypeInfo* type = nullptr;
  GIDirection direction = GI_DIRECTION_IN;
  bool hidden = false;
  GIArgument value{};
  GIArgument storage{};

  bool needsBuffer() const {
    // glib 2.90 also marks numeric outputs caller-allocated. storage already holds the number.
    return direction == GI_DIRECTION_OUT && gi_arg_info_is_caller_allocates(arg) &&
           !isNumeric(gi_type_info_get_tag(type));
  }
};

GClosure* dbusHandler(napi_env env, napi_value value, GIFunctionInfo* info, GIArgInfo* arg) {
  const auto* name = gi_base_info_get_name(GI_BASE_INFO(arg));
  if (!name || !std::string_view(name).ends_with("_closure")) return nullptr;
  napi_valuetype kind;
  if (napi_typeof(env, value, &kind) != napi_ok || kind != napi_function) return nullptr;
  const std::string_view symbol = gi_function_info_get_symbol(info);
  const bool legacy = symbol == "g_dbus_connection_register_object_with_closures";
  if (!legacy && symbol != "g_dbus_connection_register_object_with_closures2" &&
      symbol != "g_bus_own_name_with_closures" && symbol != "g_bus_own_name_on_connection_with_closures" &&
      symbol != "g_bus_watch_name_with_closures" && symbol != "g_bus_watch_name_on_connection_with_closures")
    return nullptr;
  // only the original registration transfers its invocation reference to the handler.
  return jsClosure(env, value, legacy && std::string_view(name) == "method_call_closure");
}

napi_value invoke(napi_env env, GIFunctionInfo* info, Wrapped* instance, size_t count, napi_value* values) {
  const auto callable = GI_CALLABLE_INFO(info);
  const auto n = guint(gi_callable_info_get_n_args(callable));
  std::vector<ArgState> args(n);
  for (guint i = 0; i < n; i++) {
    args[i].arg = gi_callable_info_get_arg(callable, i);
    args[i].type = gi_arg_info_get_type_info(args[i].arg);
    args[i].direction = gi_arg_info_get_direction(args[i].arg);
  }
  const auto resultType = gi_callable_info_get_return_type(callable);
  Cleanup cleanup;
  const auto finish = [&] {
    for (auto& run : cleanup) run();
    for (auto& state : args) {
      gi_base_info_unref(state.type);
      gi_base_info_unref(state.arg);
    }
    gi_base_info_unref(resultType);
  };
  const auto lengthIndex = [](GITypeInfo* type, guint* index) {
    return gi_type_info_get_tag(type) == GI_TYPE_TAG_ARRAY && gi_type_info_get_array_length_index(type, index);
  };
  for (guint i = 0; i < n; i++) {
    guint other = 0;
    if (lengthIndex(args[i].type, &other)) args[other].hidden = true;
    if (gi_arg_info_get_closure_index(args[i].arg, &other) && other != i) args[other].hidden = true;
    if (gi_arg_info_get_destroy_index(args[i].arg, &other)) args[other].hidden = true;
  }
  guint resultLength = G_MAXUINT;
  if (lengthIndex(resultType, &resultLength)) args[resultLength].hidden = true;
  else resultLength = G_MAXUINT;

  size_t index = 0;
  for (guint i = 0; i < n; i++) {
    auto& state = args[i];
    if (state.hidden || state.direction == GI_DIRECTION_OUT) continue;
    const auto value = index < count ? values[index] : undefined(env);
    index++;
    if (gi_type_info_get_tag(state.type) == GI_TYPE_TAG_INTERFACE) {
      if (auto* handler = dbusHandler(env, value, info, state.arg)) {
        g_closure_ref(handler);
        g_closure_sink(handler);
        state.value.v_pointer = handler;
        cleanup.push_back([handler] { g_closure_unref(handler); });
        continue;
      }
    }
    gsize length = 0;
    void* closure = nullptr;
    Failure failure;
    if (!fromJS(env, value, state.type, gi_arg_info_get_ownership_transfer(state.arg), gi_arg_info_may_be_null(state.arg),
                &state.value, cleanup, failure, &length, gi_arg_info_get_scope(state.arg), &closure)) {
      const std::string message = std::string(gi_base_info_get_name(GI_BASE_INFO(info))) + " " +
                                  gi_base_info_get_name(GI_BASE_INFO(state.arg)) + ": " + failure.message;
      finish();
      napi_throw_type_error(env, nullptr, message.c_str());
      return nullptr;
    }
    guint other = 0;
    if (lengthIndex(state.type, &other)) setNumber(&args[other].value, gi_type_info_get_tag(args[other].type), double(length));
    if (closure) {
      if (gi_arg_info_get_closure_index(state.arg, &other)) args[other].value.v_pointer = closure;
      if (gi_arg_info_get_destroy_index(state.arg, &other)) args[other].value.v_pointer = reinterpret_cast<void*>(freeClosure);
    }
  }
  std::vector<GIArgument> in, out;
  if (instance) {
    GIArgument self{};
    self.v_pointer = instance->pointer;
    if (instance->isObject && gi_callable_info_get_instance_ownership_transfer(callable) == GI_TRANSFER_EVERYTHING)
      g_object_ref(self.v_pointer);
    in.push_back(self);
  }
  for (auto& state : args) {
    if (state.direction == GI_DIRECTION_IN) {
      in.push_back(state.value);
      continue;
    }
    if (state.direction == GI_DIRECTION_INOUT) state.storage = state.value;
    GIArgument pointer{};
    if (state.needsBuffer()) {
      const auto size = inlineSize(state.type);
      state.storage.v_pointer = g_malloc0(size ? size : sizeof(GIArgument));
      pointer.v_pointer = state.storage.v_pointer;
    } else {
      pointer.v_pointer = &state.storage;
    }
    if (state.direction == GI_DIRECTION_INOUT) in.push_back(pointer);
    out.push_back(pointer);
  }
  GIArgument returned{};
  GError* failure = nullptr;
  if (!gi_function_info_invoke(info, in.data(), in.size(), out.data(), out.size(), &returned, &failure)) {
    finish();
    if (failure) throwGError(env, failure);
    else napi_throw_error(env, nullptr, "the call failed");
    return nullptr;
  }
  std::vector<napi_value> results;
  if (gi_type_info_get_tag(resultType) != GI_TYPE_TAG_VOID && !gi_callable_info_skip_return(callable)) {
    const gssize length = resultLength == G_MAXUINT
        ? -1 : gssize(numberOf(&args[resultLength].storage, gi_type_info_get_tag(args[resultLength].type)));
    results.push_back(toJS(env, resultType, &returned, gi_callable_info_get_caller_owns(callable), length));
  }
  for (guint i = 0; i < n; i++) {
    auto& state = args[i];
    if (state.direction == GI_DIRECTION_IN || state.hidden) continue;
    gssize length = -1;
    guint other = 0;
    if (lengthIndex(state.type, &other))
      length = gssize(numberOf(args[other].direction == GI_DIRECTION_IN ? &args[other].value : &args[other].storage,
                               gi_type_info_get_tag(args[other].type)));
    if (state.needsBuffer()) {
      const auto interface = gi_type_info_get_interface(state.type);
      results.push_back(wrapBoxed(env, state.storage.v_pointer, interface, true));
      if (interface) gi_base_info_unref(interface);
    } else {
      results.push_back(toJS(env, state.type, &state.storage, gi_arg_info_get_ownership_transfer(state.arg), length));
    }
  }
  finish();
  if (results.empty()) return undefined(env);
  if (results.size() == 1) return results[0];
  napi_value array;
  napi_create_array_with_length(env, results.size(), &array);
  for (size_t i = 0; i < results.size(); i++) napi_set_element(env, array, uint32_t(i), results[i]);
  return array;
}

// ---- signals

struct SignalClosure {
  GClosure closure;
  napi_env env;
  napi_ref function;
  bool takeInvocation;
};

void marshalSignal(GClosure* closure, GValue* result, guint count, const GValue* values, gpointer, gpointer) {
  auto* signal = reinterpret_cast<SignalClosure*>(closure);
  const auto env = signal->env;
  napi_handle_scope scope;
  napi_open_handle_scope(env, &scope);
  std::vector<napi_value> arguments;
  for (guint i = 0; i < count; i++)
    arguments.push_back(fromGValue(env, &values[i], signal->takeInvocation && i == 6));
  napi_value function, returned = nullptr;
  napi_get_reference_value(env, signal->function, &function);
  if (napi_call_function(env, undefined(env), function, arguments.size(), arguments.data(), &returned) != napi_ok) {
    report(env);
  } else if (result && G_IS_VALUE(result)) {
    Failure failure;
    if (!toGValue(env, returned, result, failure)) std::fprintf(stderr, "%s\n", failure.message.c_str());
  }
  napi_close_handle_scope(env, scope);
}

GClosure* jsClosure(napi_env env, napi_value function, bool takeInvocation) {
  auto* closure = reinterpret_cast<SignalClosure*>(g_closure_new_simple(sizeof(SignalClosure), nullptr));
  closure->env = env;
  closure->takeInvocation = takeInvocation;
  napi_create_reference(env, function, 1, &closure->function);
  g_closure_set_marshal(&closure->closure, marshalSignal);
  g_closure_add_finalize_notifier(&closure->closure, nullptr, [](gpointer, GClosure* closure) {
    auto* signal = reinterpret_cast<SignalClosure*>(closure);
    napi_delete_reference(signal->env, signal->function);
  });
  return &closure->closure;
}

napi_value connect(napi_env env, Wrapped* self, size_t count, napi_value* values) {
  napi_valuetype nameType = napi_undefined, functionType = napi_undefined;
  if (count >= 2) {
    napi_typeof(env, values[0], &nameType);
    napi_typeof(env, values[1], &functionType);
  }
  if (nameType != napi_string || functionType != napi_function) {
    napi_throw_type_error(env, nullptr, "connect takes a signal name and a function");
    return nullptr;
  }
  const auto name = utf8(env, values[0]);
  guint id = 0;
  GQuark detail = 0;
  if (!g_signal_parse_name(name.c_str(), self->gtype, &id, &detail, TRUE)) {
    napi_throw_error(env, nullptr, ("no signal " + name + " on " + g_type_name(self->gtype)).c_str());
    return nullptr;
  }
  return number(env, double(g_signal_connect_closure_by_id(self->pointer, id, detail, jsClosure(env, values[1]), FALSE)));
}

// ---- namespace members

napi_value load(napi_env env, napi_callback_info callback) {
  napi_value self;
  void* data;
  auto values = arguments(env, callback, &self, &data);
  if (values.size() < 3) {
    napi_throw_type_error(env, nullptr, "gi takes a namespace, version and name");
    return nullptr;
  }
  const auto ns = utf8(env, values[0]);
  const auto version = utf8(env, values[1]);
  const auto name = utf8(env, values[2]);
  GError* failure = nullptr;
  if (!gi_repository_require(repository, ns.c_str(), version.c_str(), GIRepositoryLoadFlags(0), &failure)) {
    throwGError(env, failure);
    return nullptr;
  }
  const auto info = gi_repository_find_by_name(repository, ns.c_str(), name.c_str());
  if (!info) {
    napi_throw_error(env, nullptr, (ns + "." + name + " is not in the installed " + ns + " " + version).c_str());
    return nullptr;
  }
  napi_value result;
  if (GI_IS_FUNCTION_INFO(info)) {
    napi_create_function(env, name.c_str(), name.size(), callEntry, new Entry{GI_FUNCTION_INFO(info), false, false}, &result);
    return result;
  }
  if (GI_IS_REGISTERED_TYPE_INFO(info)) {
    const auto gtype = gi_registered_type_info_get_g_type(GI_REGISTERED_TYPE_INFO(info));
    result = classFor(env, gtype == G_TYPE_NONE || gtype == G_TYPE_INVALID ? 0 : gtype, info);
  } else {
    result = undefined(env);
  }
  gi_base_info_unref(info);
  return result;
}
}  // namespace

void install(napi_env env, napi_value exports) {
  if (!repository) {
    repository = gi_repository_dup_default();
    wrapperQuark = g_quark_from_static_string("one-gi-wrapper");
  }
  napi_value function;
  napi_create_function(env, "gi", NAPI_AUTO_LENGTH, load, nullptr, &function);
  napi_set_named_property(env, exports, "gi", function);
}
}  // namespace peach::gi

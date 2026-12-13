#pragma once

#include <node_api.h>

namespace peach::gi {
// adds exports.gi(namespace, version, name), which returns an introspected
// GNOME class, function or constant by name
void install(napi_env env, napi_value exports);
}

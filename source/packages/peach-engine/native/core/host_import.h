#ifndef PEACH_CORE_HOST_IMPORT_H_
#define PEACH_CORE_HOST_IMPORT_H_
#if !defined(__wasm__) || defined(__EMSCRIPTEN__) || defined(PEACH_GUEST)
#include <emscripten/emscripten.h>
#endif

#ifndef PEACH_HOST_IMPORT

// the guest uses typed declarations checked against its link policy. emscripten
// resolves them to Module[name]; a native host answers peach_host_invoke, which
// receives the name and arguments as doubles.
#ifdef PEACH_GUEST
#include "peach_guest_host_imports.h"
#define PEACH_HOST_IMPORT(ret, name, params, args) PEACH_GUEST_HOST_##name(ret, params)
#elif defined(__EMSCRIPTEN__)
#ifdef PEACH_CLOSURE_EMSCRIPTEN_SHIM
#define PEACH_HOST_IMPORT(ret, name, params, args) \
  static ret name params { __builtin_trap(); }
#else
// EM_JS spelled out with weak records, so a header can declare an import that
// several sources include, as the native form's static function allows
#ifndef PEACH_HOST_CENSUS
#define PEACH_HOST_IMPORT(ret, name, params, args)                                  \
  extern "C" {                                                                      \
  ret name params __attribute__((import_name(#name)));                              \
  __attribute__((weak, visibility("hidden"))) void* __em_js_ref_##name = (void*)&name; \
  EMSCRIPTEN_KEEPALIVE __attribute__((weak, section("em_js"), aligned(1))) char       \
      __em_js__##name[] = #params "<::>{ return Module['" #name "'] " #args "; }";    \
  }
#else
// the engine keeps each import's javascript name and counts every call in a
// static wrapper (host_census.h, read with peach_host_js_census)
#include "host_census.h"
#define PEACH_HOST_IMPORT(ret, name, params, args)                                       \
  extern "C" {                                                                           \
  ret peach_js_import__##name params __attribute__((import_name(#name)));                \
  __attribute__((weak, visibility("hidden"))) void* __em_js_ref_##name =                 \
      (void*)&peach_js_import__##name;                                                   \
  EMSCRIPTEN_KEEPALIVE __attribute__((weak, section("em_js"), aligned(1))) char            \
      __em_js__##name[] = #params "<::>{ return Module['" #name "'] " #args "; }";         \
  }                                                                                      \
  static ret name params {                                                               \
    static const uint32_t peachCensusSlot = ::peach::host_census::slot(#name);            \
    ::peach::host_census::count(peachCensusSlot);                                        \
    return peach_js_import__##name args;                                                 \
  }
#endif
#endif
#elif defined(__wasm__)
#define PEACH_HOST_IMPORT(ret, name, params, args) \
  extern "C" ret name params __attribute__((import_module("env"), import_name(#name)));
#else
#include <cstdint>
#include <type_traits>

extern "C" double peach_host_invoke(const char* name, const double* args, int count);

namespace peach::host {
template <typename T> double number(T value) {
  if constexpr (std::is_pointer_v<T>) return static_cast<double>(reinterpret_cast<uintptr_t>(value));
  else return static_cast<double>(value);
}
template <typename R> R result(double value) {
  if constexpr (std::is_void_v<R>) return;
  else if constexpr (std::is_pointer_v<R>) return reinterpret_cast<R>(static_cast<uintptr_t>(value));
  else return static_cast<R>(value);
}
template <typename R, typename... T> R invoke(const char* name, T... values) {
  const double args[] = {number(values)..., 0};
  return result<R>(peach_host_invoke(name, args, sizeof...(T)));
}
template <typename R, typename... T>
R invokeDirect(double (*fn)(const double*, int), T... values) {
  const double args[] = {number(values)..., 0};
  return result<R>(fn(args, sizeof...(T)));
}
}
#define PEACH_HOST_ARGUMENTS(...) __VA_OPT__(, ) __VA_ARGS__
#ifdef PEACH_HOST_DIRECT_DISPATCH
#define PEACH_HOST_IMPORT(ret, name, params, args)                                        \
  extern "C" double peach_host_import__##name(const double* argv, int argc);              \
  static ret name params {                                                                \
    return peach::host::invokeDirect<ret>(&peach_host_import__##name PEACH_HOST_ARGUMENTS args); \
  }
#else
#define PEACH_HOST_IMPORT(ret, name, params, args) \
  static ret name params { return peach::host::invoke<ret>(#name PEACH_HOST_ARGUMENTS args); }
#endif
#endif
#endif

#ifndef PEACH_GUEST
#define PEACH_LEGACY_HOST_IMPORT PEACH_HOST_IMPORT
#endif
#endif

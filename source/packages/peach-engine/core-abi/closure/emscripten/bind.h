#pragma once

// declarations only: reaching an embind value fails the native and wasm links.
#include <cstddef>
#define PEACH_EMBIND_SHIM 1
namespace emscripten {
class val {
 public:
  template <typename T> explicit val(T&&);
  static val array();
  static val object();
  static val null();
  static val global(const char*);
  bool isNull() const;
  bool isUndefined() const;
  val typeOf() const;
  void throw_() const;
  template <typename... T> val new_(T...) const;
  template <typename R, typename... T> R call(const char*, T...) const;
  template <typename T> T as() const;
  template <typename T> val operator[](T) const;
  template <typename K, typename V> void set(K, V) const;
  template <typename... T> val operator()(T...) const;
};
template <typename... T> void function(T...) {}
struct allow_raw_pointers {};
template <typename T> struct class_ {
  explicit class_(const char*) {}
  template <typename... Args, typename... P> class_& constructor(P...) { return *this; }
  template <typename... Args> class_& function(Args...) { return *this; }
};
}
#define EMSCRIPTEN_BINDINGS(name) static void unused_binding_##name()

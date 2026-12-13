#pragma once
#include <JavaScriptCore/JavaScript.h>
#include <jsi/jsi.h>

namespace margelo::nitro::one {
// the JavaScriptCore under One's jsi::Runtime: jsi::castInterface<IJavaScriptCore>(&runtime).
// it and its context live as long as that runtime; a reload makes a new runtime on a new context.
// main thread only, like the runtime.
struct IJavaScriptCore : facebook::jsi::ICast {
  static constexpr facebook::jsi::UUID uuid{0xcaa9af5a, 0xf741, 0x11f1, 0xbfb7, 0xc58662012a12};

  // borrowed: never release it
  virtual JSGlobalContextRef globalContext() = 0;
  // runs the promise reactions, timers and React updates that javascript queued when native
  // code called into it. call it after that call returns, with no javascript below it.
  virtual void runTasks() = 0;

 protected:
  ~IJavaScriptCore() = default;
};
}

#pragma once
#include <JavaScriptCore/JavaScript.h>

// the host runs Nitro through these hooks, registered by PeachNitro.cpp from inside
// libpeach or from the libpeachnitro add-on an app with Nitro packages loads first
extern "C" {
struct peach_android_nitro {
  // returns the context's jsi::Runtime, or null after logging why
  void* (*install)(JSGlobalContextRef context, void* host, void (*wake)(void* host),
      void (*splash)(void* host, bool hold, bool fade), double width, double height,
      bool hasHingeSensor, float hingeAngle);
  void (*window)(double width, double height);
  void (*hinge)(float angle);
};
void peach_android_set_nitro(const peach_android_nitro* hooks);
}

#pragma once

#include <JavaScriptCore/JavaScript.h>
#include <jni.h>

namespace peach::java {
struct Host {
  JSGlobalContextRef context;
  JavaVM* vm;
  void* user;
  jobject (*activity)(void* user);
  // a callback's thrown error, then the turn that drains what a callback queued
  void (*report)(void* user, JSValueRef error);
  void (*turn)(void* user);
};

// installs globalThis.__oneJava, which reaches any public Java API by name
void install(JNIEnv* env, const Host& host);
}

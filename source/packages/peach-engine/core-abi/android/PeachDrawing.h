#pragma once

#include "../native/jsi/JscRuntime.h"
#include "../core/core.h"
#include "include/core/SkPicture.h"
#include <functional>
#include <jni.h>
#include <map>

namespace peach::android {
class Drawing {
 public:
  using Post = std::function<void(std::function<void()>)>;

  Drawing(JSGlobalContextRef context, Post post);
  JSValueRef api(double density, peach_core* core);
  void picture(peach_node node, JSValueRef value);
  bool raster(JNIEnv* env, peach_node node, jobject bitmap, float density) const;

  std::map<peach_node, sk_sp<SkPicture>> views;

 private:
  JscRuntime runtime_;
  Post post_;
};
}

#pragma once

#include "../../native/core/markdown/markdown_values.h"
#include "../value/jsc.h"

namespace peach::markdown {

class JscMarkdownBridge {
 public:
  using Value = JSValueRef;

  JscMarkdownBridge(JSContextRef context, JSValueRef* error)
      : context_(context), error_(error) {}

  JSObjectRef object() { return JSObjectMake(context_, nullptr, nullptr); }
  JSObjectRef array(size_t) { return JSObjectMakeArray(context_, 0, nullptr, error_); }
  Value text(std::string_view data) {
    return peach_values_jsc::text(context_, std::string(data));
  }
  Value number(double data) { return JSValueMakeNumber(context_, data); }
  Value boolean(bool data) { return JSValueMakeBoolean(context_, data); }
  void put(JSObjectRef target, const char* name, Value data) {
    const auto key = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(context_, target, key, data, kJSPropertyAttributeNone, error_);
    JSStringRelease(key);
  }
  void put(JSObjectRef target, size_t index, Value data) {
    JSObjectSetPropertyAtIndex(context_, target, index, data, error_);
  }

 private:
  JSContextRef context_;
  JSValueRef* error_;
};

}  // namespace peach::markdown

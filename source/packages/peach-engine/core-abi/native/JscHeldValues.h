#pragma once

#include <JavaScriptCore/JavaScript.h>

#include <cstddef>
#include <vector>

namespace peach::jsc {

// javascript values on their way into a call or an array. the collector never looks
// inside a vector, so making a later value could free the ones before it
class HeldValues {
 public:
  HeldValues(JSContextRef context, size_t count) : context_(context) { values_.reserve(count); }
  HeldValues(const HeldValues&) = delete;
  HeldValues& operator=(const HeldValues&) = delete;
  ~HeldValues() {
    for (const auto value : values_) JSValueUnprotect(context_, value);
  }

  void add(JSValueRef value) {
    JSValueProtect(context_, value);
    values_.push_back(value);
  }
  const JSValueRef* data() const { return values_.data(); }
  size_t size() const { return values_.size(); }

 private:
  JSContextRef context_;
  std::vector<JSValueRef> values_;
};

}  // namespace peach::jsc

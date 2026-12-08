#pragma once

#include "../../native/core/markdown/markdown_values.h"

#include <node_api.h>

namespace peach::markdown {

class NapiMarkdownBridge {
 public:
  using Value = napi_value;

  explicit NapiMarkdownBridge(napi_env environment) : env_(environment) {}

  Value object() {
    Value result = nullptr;
    napi_create_object(env_, &result);
    return result;
  }
  Value array(size_t length) {
    Value result = nullptr;
    napi_create_array_with_length(env_, length, &result);
    return result;
  }
  Value text(std::string_view data) {
    Value result = nullptr;
    napi_create_string_utf8(env_, data.data(), data.size(), &result);
    return result;
  }
  Value number(double data) {
    Value result = nullptr;
    napi_create_double(env_, data, &result);
    return result;
  }
  Value boolean(bool data) {
    Value result = nullptr;
    napi_get_boolean(env_, data, &result);
    return result;
  }
  void put(Value target, const char* name, Value data) {
    napi_set_named_property(env_, target, name, data);
  }
  void put(Value target, size_t index, Value data) {
    napi_set_element(env_, target, index, data);
  }

 private:
  napi_env env_;
};

}  // namespace peach::markdown

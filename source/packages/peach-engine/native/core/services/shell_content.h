#ifndef PEACH_SHELL_CONTENT_H_
#define PEACH_SHELL_CONTENT_H_

#include "service_value.h"

namespace peach::services {
class ShellContent {
  Value apps_ = Value::object(), publications_ = Value::object();
  Value sources_ = Value::object(), revisions_ = Value::object(), stamps_ = Value::object();
  double nextStamp_ = 0;
  double revise(const std::string& app);
 public:
  Value call(const Value& command);
};
}

#endif

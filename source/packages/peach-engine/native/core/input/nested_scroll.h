#pragma once

#include <vector>

#include "../peach_core.h"

namespace peach::input {

class NestedScrolling {
 public:
  struct Point { double x = 0, y = 0; };
  class Host {
   public:
    virtual peach_node parent(peach_node node) = 0;
    virtual Point origin(peach_node node) = 0;
    virtual void invoke(const peach_nested_scroll_event& event, peach_nested_scroll_result& result) = 0;
    virtual ~Host() = default;
  };

  peach_status dispatch(const peach_nested_scroll_event& request, peach_nested_scroll_result& result, Host& host);
  void retire(peach_node node, Host& host);
  void clear(Host& host);

 private:
  struct Session {
    peach_node target, parent, child;
    uint32_t type, axes;
  };
  Session* session(peach_node target, uint32_t type);
  void stop(const Session& session, Host& host);
  std::vector<Session> sessions_;
  uint32_t closing_ = 0;
};

}  // namespace peach::input

#pragma once

#include "../native/PeachHostFrameClock.h"

namespace peach::linux_host {

struct Runtime {
  void* user;
  void (*frame)(void*, double time, double refreshInterval);
  void (*requestFrame)(void*);
  void (*wakeRuntime)(void*);
};

struct Addon {
  void (*armFrame)(bool);
  bool (*turn)(double);
  double (*frame)(double, bool&);
  int (*iterate)(void*, void (*)(void*), void (*)(void*));
  host::FrameClock clock;
};

}  // namespace peach::linux_host

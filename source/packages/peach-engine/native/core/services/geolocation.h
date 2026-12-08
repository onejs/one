#ifndef PEACH_GEOLOCATION_H_
#define PEACH_GEOLOCATION_H_
#include "service_future.h"
#include "service_map.h"
#include <optional>
namespace peach::services {
struct LocationHost {
  peach_service_scheduler scheduler;
  std::function<uint64_t(double, std::function<void()>)> arm;
  std::function<void(uint64_t)> cancel;
};
class Geolocation : public std::enable_shared_from_this<Geolocation> {
  using Notify = std::function<std::optional<std::string>(const Value&)>;
  LocationHost host_;
  Value custom_ = Value::null();
  uint64_t nextWatch_ = 1, nextRequest_ = 1;
  OrderedMap<Notify> watchers_;
  struct Pending { Future future; uint64_t timer; };
  OrderedMap<Pending> pending_;
 public:
  explicit Geolocation(LocationHost host) : host_(std::move(host)) {}
  Value status() const { return record({{"ok", true}, {"source", custom_.truthy() ? "custom" : "default"}, {"fix", custom_.truthy() ? custom_ : Value()}}); }
  Reply set(Value fix);
  Value clear() { custom_ = Value::null(); return status(); }
  Future current();
  std::pair<uint64_t, std::optional<std::string>> watch(Notify notify);
  void unwatch(uint64_t id) { watchers_.erase(std::to_string(id)); }
};
}
#endif

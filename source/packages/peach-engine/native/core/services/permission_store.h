#ifndef PEACH_SERVICE_PERMISSION_STORE_H_
#define PEACH_SERVICE_PERMISSION_STORE_H_
#include "peach_core_permissions.h"
#include "permission_types.h"
#include "preferences.h"
#include "service_map.h"
#include <memory>

namespace peach::services {
using Listener = std::function<std::optional<std::string>(const Value&)>;
class PermissionStore : public std::enable_shared_from_this<PermissionStore> {
  peach_permission_host host_;
  OrderedMap<Value> apps_, permissions_, session_;
  struct Accuracy { Value value; double sequence; };
  OrderedMap<Accuracy> accuracy_;
  std::unordered_map<std::string, Future> pending_;
  std::unordered_map<std::string, double> tokens_;
  double sequence_ = 0;
  Future ready_;
  struct Subscription { std::string scope, app; uint64_t identity, id, group; Listener listener; };
  OrderedMap<Subscription> subscriptions_;
  uint64_t subscriptionSequence_ = 0, groupSequence_ = 2, eventSequence_ = 0;
  Future io(peach_permission_io operation, Value arguments = {});
  Future resolved(Value value = {}) const;
  Future rejected(std::optional<std::string> error) const;
  Future afterReady(std::function<Future()> operation);
  Future emit(const std::string& app, const std::string& platform);
  Future emitApps();
  Future emitPlatforms(const std::string& app, const Value& platforms);
  Value snapshot(const std::string& app, const std::string& platform) const;
  Value appList() const;
  double claim(const std::string& key);
  bool current(const std::string& key, double token) const;
  Future registerApp(Value app, bool replace);
  Future check(std::string app, std::string platform, std::string kind);
  Future set(std::string app, std::string platform, std::string kind, Value mutation, int notificationOptions = -1);
  Future request(Value arguments);
  Future requestAlwaysLocation(Value arguments, Value state);
  Future install(std::string app, std::string platform);
  Future boot(Value arguments);
  Future notifications(Value arguments);
  Future expire(std::string app);
  Future reconcile(std::string app);
  Future refresh(std::string app);
  Future setting(Value arguments);
  Future reset(std::string app, Value platform, bool removeApp);
 public:
  explicit PermissionStore(peach_permission_host host);
  peach_service_scheduler scheduler() const { return host_.scheduler; }
  void initialize();
  Future call(peach_permission_operation operation, Value arguments);
  peach_permission_subscription subscribe(std::string scope, std::string app, uint64_t identity, Listener listener);
  void unsubscribe(peach_permission_subscription subscription);
};

class PermissionMemory {
  OrderedMap<Value> apps_, permissions_;
  double revision_ = 0;
 public:
  explicit PermissionMemory(const Value& snapshot);
  Reply call(peach_permission_io operation, const Value& arguments);
};
}
#endif

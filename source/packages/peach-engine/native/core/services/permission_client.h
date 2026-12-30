#ifndef PEACH_PERMISSION_CLIENT_H_
#define PEACH_PERMISSION_CLIENT_H_
#include "permission_types.h"
#include "service_future.h"
#include "service_map.h"
namespace peach::services {
struct PermissionClientHost {
  peach_service_scheduler scheduler;
  std::function<Future(Value)> perform;
  std::function<std::string()> platform;
  std::function<Value()> scope;
  std::function<Reply()> captureRoutes;
  std::function<void(std::string)> warning;
  std::function<Value(Value)> retainRoute;
};
using ClientNotify = std::function<std::optional<std::string>(const Value&)>;
class ClientListeners {
  struct Entry { uint64_t sequence; ClientNotify notify; };
  OrderedMap<Entry> entries_;
  uint64_t sequence_ = 0;
 public:
  void add(uint64_t identity, ClientNotify notify) { const auto key = std::to_string(identity); if (!entries_.get(key)) entries_.set(key, {++sequence_, std::move(notify)}); }
  void erase(uint64_t identity) { entries_.erase(std::to_string(identity)); }
  bool empty() const { return entries_.size() == 0; }
  std::optional<std::string> publish(const Value& value);
};
struct ClientSubscription { std::function<void()> unsubscribe; };
class PermissionClient : public std::enable_shared_from_this<PermissionClient> {
  PermissionClientHost host_;
  OrderedMap<Value> statuses_;
  OrderedMap<double> revisions_;
  OrderedMap<std::shared_ptr<ClientListeners>> apps_;
  ClientListeners catalogListeners_, routeListeners_;
  Value catalog_ = Value::null(), route_ = Value::null();
  double catalogRevision_ = 0;
  std::optional<Future> initialCatalog_;
  bool capturing_ = false;
  void retain(const Value& snapshot);
  Reply capture();
  Future request(Value operation, std::string kind, std::string field);
 public:
  explicit PermissionClient(PermissionClientHost host) : host_(std::move(host)) {}
  Future call(unsigned operation, Value arguments);
  Reply readStatus(std::string app, std::string kind, bool notificationSettings = false);
  Reply initialRoute();
  Reply startCapture() { return capture(); }
  Reply openRoute(Value route);
  Reply routeEvent(Value detail);
  Reply settingsChanged(Value snapshot);
  Reply appsChanged(Value apps);
  std::shared_ptr<ClientSubscription> subscribeApp(std::string app, uint64_t identity, ClientNotify notify);
  std::pair<std::shared_ptr<ClientSubscription>, std::optional<std::string>> subscribeCatalog(uint64_t identity, ClientNotify notify);
  std::pair<std::shared_ptr<ClientSubscription>, std::optional<std::string>> subscribeRoute(uint64_t identity, ClientNotify notify);
};
}
#endif

#ifndef PEACH_SERVICE_PERMISSION_OPERATIONS_H_
#define PEACH_SERVICE_PERMISSION_OPERATIONS_H_
#include "permission_store.h"
namespace peach::services {
enum class PermissionOperationIO { Present, LimitedPhotos, Shell };
struct PermissionOperationHost {
  std::function<Reply(const Value&)> resolve;
  std::function<Future(PermissionOperationIO, Value)> request;
  Value presenter;
};
struct PermissionBootApplication {
  Value seed;
  std::string app;
  std::optional<Future> application;
};
class PermissionOperationScope {
 public:
  std::shared_ptr<PermissionBootApplication> pending;
  void hold(Value seed, std::string app) { pending = seed.truthy() && !app.empty() ? std::make_shared<PermissionBootApplication>(PermissionBootApplication{std::move(seed), std::move(app), {}}) : nullptr; }
};
class PermissionOperations : public std::enable_shared_from_this<PermissionOperations> {
  std::shared_ptr<PermissionStore> store_;
  std::shared_ptr<PermissionOperationScope> scope_;
  PermissionOperationHost host_;
  peach_service_scheduler scheduler_;
  Future resolved(Value value = {}) const { return Future::resolved(scheduler_, std::move(value)); }
  Future rejected(std::optional<std::string> error) const { return Future::rejected(scheduler_, std::move(error)); }
  Future call(peach_permission_operation operation, Value arguments) { return store_->call(operation, std::move(arguments)); }
  Future run(Value operation);
  Future requestPermission(Value app, Value permission);
 public:
  PermissionOperations(std::shared_ptr<PermissionStore> store, std::shared_ptr<PermissionOperationScope> scope, PermissionOperationHost host, peach_service_scheduler scheduler) : store_(std::move(store)), scope_(std::move(scope)), host_(std::move(host)), scheduler_(scheduler) {}
  Future execute(Value operation);
};
}
#endif

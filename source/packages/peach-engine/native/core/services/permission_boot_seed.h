#ifndef PEACH_SERVICE_PERMISSION_BOOT_SEED_H_
#define PEACH_SERVICE_PERMISSION_BOOT_SEED_H_
#include "permission_store.h"
namespace peach::services {
struct PermissionBootInbox {
  std::function<Reply()> read;
  std::function<Reply()> erase;
  std::function<Reply(const Value&)> parse;
};
Reply parseBootSeed(const Value& value);
Value peekBootSeed(const PermissionBootInbox& host);
Future consumeBootSeed(const std::shared_ptr<PermissionStore>& store, const PermissionBootInbox& host, peach_service_scheduler scheduler);
}
#endif

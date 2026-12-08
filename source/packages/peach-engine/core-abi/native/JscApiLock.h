#pragma once
#include "embed.h"

namespace peach {
class JscApiLock {
public:
  explicit JscApiLock(JSContextRef context) : context_(context) { bun_embed_lock(context_); }
  ~JscApiLock() { bun_embed_unlock(context_); }
  JscApiLock(const JscApiLock&) = delete;
  JscApiLock& operator=(const JscApiLock&) = delete;
private:
  JSContextRef context_;
};
}

#pragma once

#include <JavaScriptCore/JavaScript.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif
JSGlobalContextRef bun_embed_create(int argc, const char* const* argv);
void bun_embed_destroy(void);
int bun_embed_run_entry(JSValueRef* exception);
void bun_embed_tick(void);
double bun_embed_next_timeout(void);
int bun_embed_poll_fd(void);
void bun_embed_lock(JSContextRef context);
void bun_embed_unlock(JSContextRef context);
void* bun_embed_drop_locks(JSContextRef context);
void bun_embed_grab_locks(void* dropper);
void bun_embed_collect_idle(void);
void bun_embed_collect_full(void);
void bun_embed_set_worker_started(void (*started)(JSGlobalContextRef context, uint32_t id, void* user), void* user);
void bun_embed_post(uint32_t id, void (*task)(JSGlobalContextRef context, void* data), void* data);
#ifdef __cplusplus
}
#endif

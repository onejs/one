#pragma once

#include <JavaScriptCore/JavaScript.h>

extern "C" JSGlobalContextRef bun_embed_create(int argc, const char* const* argv);
extern "C" int bun_embed_run_entry(JSValueRef* exception);
extern "C" void bun_embed_tick();
extern "C" double bun_embed_next_timeout();
extern "C" int bun_embed_poll_fd();
extern "C" void bun_embed_lock(JSContextRef context);
extern "C" void bun_embed_unlock(JSContextRef context);

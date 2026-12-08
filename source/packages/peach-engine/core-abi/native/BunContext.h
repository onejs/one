#pragma once
#include <exception>
#include "embed.h"

namespace peach {
// bun's startup installs its cli crash handler as the process terminate handler, which drops an
// uncaught exception's reason and throw backtrace from the system crash report. the host keeps its own.
inline JSGlobalContextRef createBunContext(int argc, const char* const* argv) {
  const std::terminate_handler host = std::get_terminate();
  JSGlobalContextRef context = bun_embed_create(argc, argv);
  std::set_terminate(host);
  return context;
}
}

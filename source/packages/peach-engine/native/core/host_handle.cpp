#ifndef PEACH_GUEST
#include "host_handle.h"

#include <unordered_map>

namespace {
std::unordered_map<peach_handle, uint32_t>& handleRefs() {
  static auto* refs = new std::unordered_map<peach_handle, uint32_t>();
  return *refs;
}
}  // namespace

peach_handle peach::retainHandle(peach_handle handle PEACH_HANDLE_SITE_PARAMS) {
#ifdef PEACH_HOST_CENSUS_SITES_ON
  (void)site;
  (void)line;
#endif
  if (!handle) return 0;
  auto& count = handleRefs()[handle];
  if (count == 0) count = 1;
  ++count;
  return handle;
}

void peach::releaseHandle(peach_handle handle PEACH_HANDLE_SITE_PARAMS) {
#ifdef PEACH_HOST_CENSUS_SITES_ON
  (void)site;
  (void)line;
#endif
  if (!handle) return;
  auto& refs = handleRefs();
  const auto it = refs.find(handle);
  if (it == refs.end()) return;
  if (it->second <= 1) refs.erase(it);
  else --it->second;
}

bool peach::sameHandle(peach_handle a, peach_handle b) { return a == b; }
#endif

#ifndef PEACH_CORE_HOST_HANDLE_H_
#define PEACH_CORE_HOST_HANDLE_H_
#include <cstdint>
#include <utility>

#include "host_census.h"

// a local profiling build names the native line behind each retain and release
#ifdef PEACH_HOST_CENSUS_SITES_ON
#define PEACH_HANDLE_SITE , const char* site = __builtin_FILE(), int line = __builtin_LINE()
#define PEACH_HANDLE_SITE_PARAMS , const char* site, int line
#define PEACH_HANDLE_SITE_ARGS , site, line
#else
#define PEACH_HANDLE_SITE
#define PEACH_HANDLE_SITE_PARAMS
#define PEACH_HANDLE_SITE_ARGS
#endif

// an opaque handle id owned natively by C++; 0 is no handle.
typedef uint32_t peach_handle;

namespace peach {
// adds an owner to `handle` and returns it
peach_handle retainHandle(peach_handle handle PEACH_HANDLE_SITE);
// drops one owner
void releaseHandle(peach_handle handle PEACH_HANDLE_SITE);
// whether two handles identify the same entry; 0 holds none
bool sameHandle(peach_handle a, peach_handle b);

// owns one reference to a held object: copies retain, destruction releases
class HostHandle {
 public:
  HostHandle() = default;
#ifdef PEACH_HOST_CENSUS_SITES_ON
  // a release is charged to the line that made this owner
  explicit HostHandle(peach_handle adopted PEACH_HANDLE_SITE)
      : id_(adopted), site_(site), line_(line) {}
  HostHandle(const HostHandle& other PEACH_HANDLE_SITE)
      : id_(other.id_ ? retainHandle(other.id_, site, line) : 0), site_(site), line_(line) {}
  HostHandle(HostHandle&& other) noexcept
      : id_(std::exchange(other.id_, 0)), site_(other.site_), line_(other.line_) {}
  HostHandle& operator=(HostHandle other) noexcept {
    std::swap(id_, other.id_);
    std::swap(site_, other.site_);
    std::swap(line_, other.line_);
    return *this;
  }
  ~HostHandle() {
    if (id_) releaseHandle(id_, site_, line_);
  }
#else
  explicit HostHandle(peach_handle adopted) : id_(adopted) {}
  HostHandle(const HostHandle& other) : id_(other.id_ ? retainHandle(other.id_) : 0) {}
  HostHandle(HostHandle&& other) noexcept : id_(std::exchange(other.id_, 0)) {}
  HostHandle& operator=(HostHandle other) noexcept {
    std::swap(id_, other.id_);
    return *this;
  }
  ~HostHandle() {
    if (id_) releaseHandle(id_);
  }
#endif
  peach_handle id() const { return id_; }
  // gives up ownership without releasing
  peach_handle take() { return std::exchange(id_, 0); }
  explicit operator bool() const { return id_ != 0; }

 private:
  peach_handle id_ = 0;
#ifdef PEACH_HOST_CENSUS_SITES_ON
  const char* site_ = nullptr;
  int line_ = 0;
#endif
};
}
#endif

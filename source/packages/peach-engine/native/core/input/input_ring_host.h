#ifndef PEACH_CORE_INPUT_INPUT_RING_HOST_H_
#define PEACH_CORE_INPUT_INPUT_RING_HOST_H_

// native host interface for the shared-memory input ring and its spill/overflow
// ordering queue (owned by input_ring_wasm.cpp). neighbour subsystems read and
// publish ring/spill state directly through these C++ symbols without JS.

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace peach::input_ring::host {

inline constexpr int kStatusNeedsDrainCoreEvents = 1;
inline constexpr int kStatusWokeTenantScroll = 2;
inline constexpr int kStatusNeedsShellEffects = 4;
inline constexpr int kStatusNeedsShellScrollFrame = 8;
inline constexpr int kStatusTenantPointerIdle = 32;
inline constexpr int kStatusNeedsSurfaceBind = 64;
inline constexpr int kStatusRetryOnInboxSpace = 128;
inline constexpr int kStatusOverflowAcks = 1024;

inline constexpr int kOpEnqueueOverflow = 20;
inline constexpr int kOpTakeOverflowAck = 27;

struct OverflowRecord {
  int kind = 0;
  int32_t fence = 0;
  double ack = 0;
  std::vector<double> payload;
};

// drain shared-memory ring and spill-ordered overflow records for `handle`;
// returns a bitmask of kStatus* flags.
int drain(int handle, double now_ms);

// enqueue a spill record fenced at the ring's current port_applied cursor.
bool enqueue_overflow(int handle, int kind, double ack, const double* payload, size_t words);

// writes a record into the ring a consumer bound as `publisher`'s event inbox
// (input ring op 28), retaining overflow in delivery order.
bool write_to_publisher(uint64_t publisher, int kind, const double* payload, size_t words);
bool flush_publisher_events();

// the write cursor of the shell-scroll inbox bound to `handle` (input ring op 5),
// 0 when none; the inbox's reader drains it on its next frame
int32_t shell_scroll_inbox_written(int handle);
// the ui worker's page pointer ring; a remote viewer's keeps its scroll control
// packets for the display socket instead of forwarding pointers to a tenant
void bind_ui_pointer_routing(int handle, bool remote);
// the packets a remote viewer's ui worker wrote since the last take (surface
// length, surface, packet length, packet each)
std::span<const double> take_remote_control_packets();
void bind_ui_mounted_surface(int handle, uint32_t surface, uint32_t generation);
bool flush_ui_pointer_inbox(int handle);

// pop the next completed overflow ack id for `handle`, or -1 when empty.
double take_overflow_ack(int handle);

void set_tenant_owner(int handle, int owner);
void set_tenant_clock(int handle, double time_origin_ms);
// the frame clock less the page's pointer clock, for an app-surface ring's gesture arena
void set_app_seam_clock(int handle, double frame_less_sample_ms);
void set_tenant_surface(int handle, std::string_view id, int surface, int root_slot,
                        double generation, double half_width, double half_height);
void set_accessibility_root(int handle, int root_slot, uint32_t root_generation);

}  // namespace peach::input_ring::host

#endif

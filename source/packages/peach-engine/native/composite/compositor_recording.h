#ifndef PEACH_COMPOSITE_COMPOSITOR_RECORDING_H_
#define PEACH_COMPOSITE_COMPOSITOR_RECORDING_H_

#include <array>
#include <cstdint>
#include <string>
#include <vector>

struct peach_service_value;

namespace peach::composite {
void recordMipBuild(uint64_t pixels, double ms);
void recordScrollObservation(peach_service_value sample);
}

namespace peach_composite {
inline constexpr double kFrameProductionBudgetMs = 8.0;
}

// Step 7 native recording: WorldRealizeLog, CompositorTraceRecorder,
// CompositorFrameProfile, and CanvasKit RenderProfile.
// All recording state, ring buffers, percentile math, and summary
// serialization live in C++ inside the CanvasKit WASM module.

extern "C" {

// WorldRealizeLog
void peach_rec_world_note_pass();
void peach_rec_world_note_realized(double realizeMs, const uint8_t* entryPayload);
const uint8_t* peach_rec_world_summary(int enabled);
void peach_rec_world_reset();

// CompositorTraceRecorder
int peach_rec_trace_enabled();
const uint8_t* peach_rec_trace_press_test_id();
const uint8_t* peach_rec_trace_layout_test_id();
void peach_rec_trace_start(double limit, const uint8_t* optionsPayload);
const uint8_t* peach_rec_trace_stop();
void peach_rec_trace_push(const uint8_t* samplePayload);
const uint8_t* peach_rec_trace_read_scroll();
void peach_rec_trace_note_paint(const uint8_t* payload);
int peach_rec_trace_has_scroll_backing(const uint8_t* stampPayload);
void peach_rec_trace_note_presentation(const uint8_t* payload);
void peach_rec_trace_arm_press(const uint8_t* payload);
void peach_rec_trace_mark_tree_arrival(const uint8_t* payload);
void peach_rec_trace_mark_paint(const uint8_t* payload);

// CompositorFrameProfile
void peach_rec_profile_set_flags(int active, int presentationFrames);
int peach_rec_profile_get_flags();
void peach_rec_profile_note_input();
void peach_rec_profile_note_scroll_drag_start(double epochMs);
double peach_rec_profile_note_timer_armed(double handleId, double delayMs, double epochNowMs);
void peach_rec_profile_note_timer_settled(double handleId, int fired, double epochNowMs);
void peach_rec_profile_note_demand_wake(int coalesced, double epochNowMs);
void peach_rec_profile_note_admission(int depth);
void peach_rec_profile_note_interval(double intervalMs);
void peach_rec_profile_note_work_time(double workMs);
void peach_rec_profile_note_clock_tick(int source);
void peach_rec_profile_note_produced_frame(int source);
void peach_rec_profile_note_phase(int phase, double durationMs);
void peach_rec_profile_begin_native_tick();
double peach_rec_profile_phase_begin();
void peach_rec_profile_phase_end(int phase, double startMs);
void peach_rec_profile_note_capture_activity(double durationMs);
void peach_rec_profile_note_ck_flush(double startedAt, double endedAt);
void peach_rec_profile_open_frame(double intervalMs, int source, double demandEpoch,
                                  int intrinsicDemandBefore);
double peach_rec_profile_close_frame(const uint8_t* closedPayload);
// device pixels a paint or compose can change, and the frame they sit in; the next present takes them
void peach_rec_profile_note_damage(double damagedPixels, double framePixels);
// a walk drew a live view's picture; it counts once the surface that drew it presents
void peach_rec_profile_note_live_view(const char* view, uint64_t revision);
void peach_rec_profile_close_surface(uint32_t surface, bool painted);
// a paint redrew unchanged content at full quality after motion ended
void peach_rec_profile_note_settle();
void peach_rec_profile_record_native_tick(uint64_t frameNumber, double intervalMs, double rafMs,
                                          double startedAtMs, double endedAtMs, double timeOriginMs,
                                          double presentedAtMs, double appTreeUpdates,
                                          double paints, double presentedSurfaces, int deferred,
                                          std::vector<std::string> presentedSurfaceIds,
                                          const std::vector<uint32_t>& presentedSurfaceKeys,
                                          double canvaskitFlushes, double scrollSlotApplies,
                                          uint32_t demandBefore, uint32_t demandAfter, bool didPaint,
                                          bool motionPending, bool idleAnimationTick, uint32_t appProgress,
                                          const std::array<double, 15>& scrollSlotHolds,
                                          double scrollSlotY, int gpuOutstanding,
                                          int frameStatus, int needsJsAt);
void peach_rec_profile_reset(double demandEpoch, double scrollSlotApplies,
                             double scrollMessageApplies, double appTreeUpdatesApplied);
const uint8_t* peach_rec_profile_summary(double frameSequenceAfter);
const uint8_t* peach_rec_profile_native_receipts_after(double sequence);

// CanvasKit RenderProfile
void peach_rp_start();
const uint8_t* peach_rp_stop();
const uint8_t* peach_rp_read();
int peach_rp_enabled();
double peach_rp_profile_number();
double peach_rp_frames();
int peach_rp_layer_sample_count();
int peach_rp_boundary_sample_count();
void peach_rp_frame_start();
void peach_rp_count(const uint8_t* namePayload, double delta);
void peach_rp_count_surface(const uint8_t* payload, double delta);
void peach_rp_flatten_reject(int reasons);
void peach_rp_flatten_closure_chunks(int count);
void peach_rp_save_layer(const uint8_t* payload);
void peach_rp_apply_changes(const uint8_t* payload);

}

#endif

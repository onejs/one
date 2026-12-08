#ifndef PEACH_CORE_INPUT_PAGE_HOST_RELAY_H_
#define PEACH_CORE_INPUT_PAGE_HOST_RELAY_H_

// Native owner for page-host keyboard/text-input routing, edit-id sequencing,
// virtual surface registration, AppState transition synthesis, Duo fold
// coalescing, render activity diffing, and lockstep frame sequencing.
// Replaces the per-message and per-frame state machines deleted from
// render-worker/host.ts.

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace peach::input {

enum class FocusOwner : int32_t {
  kNone = 0,
  kTenant = 1,
  kShell = 2,
  kGuest = 3,
};

enum KeyTag : int32_t {
  kKeyTagUnknown = 0,
  kKeyTagProcess = 1,
  kKeyTagDead = 2,
  kKeyTagUnidentified = 3,
  kKeyTagEnter = 4,
  kKeyTagEscape = 5,
  kKeyTagTab = 6,
  kKeyTagArrowLeft = 7,
  kKeyTagArrowRight = 8,
  kKeyTagArrowUp = 9,
  kKeyTagArrowDown = 10,
  kKeyTagHome = 11,
  kKeyTagEnd = 12,
  kKeyTagA = 13,
  kKeyTagC = 14,
  kKeyTagX = 15,
  kKeyTagV = 16,
  kKeyTagBackspace = 17,
};

enum KeyFlag : int32_t {
  kKeyFlagMeta = 1 << 0,
  kKeyFlagCtrl = 1 << 1,
  kKeyFlagShift = 1 << 2,
  kKeyFlagAlt = 1 << 3,
  kKeyFlagComposing = 1 << 4,
  kKeyFlagAltGraph = 1 << 5,
  kKeyFlagCaptureFocused = 1 << 6,
  kKeyFlagCaptureEmpty = 1 << 7,
};

enum NormalizedKeyAction : int32_t {
  kKeyActionIgnore = 0,
  kKeyActionKeyboard = 1,
  kKeyActionInsertLineBreak = 2,
  kKeyActionDeleteBackward = 3,
  kKeyActionSelectAllAndKeyboard = 4,
};

struct NormalizedKeyResult {
  NormalizedKeyAction action = kKeyActionIgnore;
  KeyTag tag = kKeyTagUnknown;
  bool mod = false;
  bool shift = false;
  bool alt = false;
};

enum AppStateCode : int32_t {
  kAppStateActive = 0,
  kAppStateInactive = 1,
  kAppStateBackground = 2,
};

struct AppStateTransition {
  bool changed = false;
  bool emit_inactive_first = false;
  AppStateCode next_state = kAppStateActive;
  bool next_focused = true;
};

struct DuoFoldWireState {
  double progress = 0.0;
  bool active = false;
  bool ready = false;
  double rest = 0.0;

  bool operator==(const DuoFoldWireState&) const = default;
};

struct RenderActivityState {
  bool busy = false;
  bool animating = false;
  uint32_t frame_token = 0;

  bool operator==(const RenderActivityState&) const = default;
};

class PageHostRelay {
 public:
  // Keyboard / text-input ownership and edit-id sequencing.
  void setFocusOwner(FocusOwner owner, bool focused);
  FocusOwner activeFocusOwner() const;
  bool isTextFocused() const;
  int32_t nextEditId();
  bool acceptTextInputState(FocusOwner owner, bool focused, int32_t edit_id, bool composing);
  bool isComposing() const { return composing_; }

  // Normalizes a single hardware keydown into one action + normalized modifiers.
  NormalizedKeyResult normalizeKeyEvent(int32_t key_code, KeyTag tag, int32_t flags) const;

  // Virtual surface registry & visibility state.
  bool registerSurface(uint32_t surface_hash, double width, double height, double dpr,
                       uint64_t root = 0);
  uint64_t surfaceRoot(uint32_t surface_hash) const;
  bool unregisterSurface(uint32_t surface_hash);
  bool setSurfaceVisible(uint32_t surface_hash, bool visible);
  bool hasSurface(uint32_t surface_hash) const;
  int32_t surfaceCount() const;

  // AppState transition synthesis (including iOS active -> inactive -> background).
  AppStateTransition applyAppState(bool ios_platform, AppStateCode next_state, bool focused);

  // Duo fold coalescing with in-flight acknowledgment gating.
  bool updateDuoFold(const DuoFoldWireState& next, DuoFoldWireState* out_send);
  bool ackDuoFold(DuoFoldWireState* out_send);

  // Render activity diffing.
  bool updateRenderActivity(const RenderActivityState& next);
  RenderActivityState renderActivity() const { return render_activity_; }

  // Lockstep vsync sequencing.
  bool beginLockstep(double epoch_ms);
  void endLockstep();
  bool isLockstepActive() const { return lockstep_active_; }
  int32_t nextLockstepAckId();
  bool matchLockstepAck(int32_t ack_id, int32_t frame_index);

  void reset();

 private:
  struct VirtualSurfaceEntry {
    double width = 0;
    double height = 0;
    uint64_t root = 0;
    double dpr = 1.0;
    bool visible = false;
  };

  bool shell_focused_ = false;
  bool guest_focused_ = false;
  bool tenant_focused_ = false;
  bool composing_ = false;
  int32_t next_edit_id_ = 1;
  int32_t latest_edit_id_ = 0;

  std::unordered_map<uint32_t, VirtualSurfaceEntry> surfaces_;

  bool has_app_state_ = false;
  AppStateCode last_app_state_ = kAppStateActive;
  bool last_app_focused_ = true;

  bool has_posted_duo_fold_ = false;
  DuoFoldWireState last_posted_duo_fold_{};
  bool duo_fold_in_flight_ = false;
  bool has_pending_duo_fold_ = false;
  DuoFoldWireState pending_duo_fold_{};

  RenderActivityState render_activity_{};

  bool lockstep_active_ = false;
  double lockstep_epoch_ms_ = 0.0;
  int32_t next_lockstep_ack_id_ = 1;
  int32_t pending_lockstep_ack_id_ = 0;
  int32_t last_lockstep_ack_id_ = 0;
  int32_t last_lockstep_frame_index_ = -1;
};

PageHostRelay& pageHostRelay();

}  // namespace peach::input

extern "C" {

void peach_page_host_set_focus_owner(int32_t owner, int32_t focused);
int32_t peach_page_host_active_focus_owner(void);
int32_t peach_page_host_next_edit_id(void);
int32_t peach_page_host_accept_text_state(int32_t owner, int32_t focused, int32_t edit_id,
                                          int32_t composing);
// Packs: bits 0..7 = KeyTag, bit 8 = mod, bit 9 = shift, bit 10 = alt,
// bits 12..15 = NormalizedKeyAction. Returns 0 when ignored.
int32_t peach_page_host_normalize_key(int32_t key_code, int32_t key_tag, int32_t flags);
int32_t peach_page_host_register_surface(uint32_t surface_hash, int32_t width, int32_t height,
                                         double dpr);
int32_t peach_page_host_unregister_surface(uint32_t surface_hash);
int32_t peach_page_host_set_surface_visible(uint32_t surface_hash, int32_t visible);
int32_t peach_page_host_surface_count(void);
// Bit 0: changed, bit 1: emit_inactive_first.
int32_t peach_page_host_apply_app_state(int32_t ios_platform, int32_t next_state, int32_t focused);
int32_t peach_page_host_update_duo_fold(double progress, int32_t active, int32_t ready,
                                        double rest);
int32_t peach_page_host_ack_duo_fold(void);
int32_t peach_page_host_update_render_activity(int32_t busy, int32_t animating,
                                               uint32_t frame_token);
int32_t peach_page_host_begin_lockstep(double epoch_ms);
void peach_page_host_end_lockstep(void);
int32_t peach_page_host_next_lockstep_ack(void);
int32_t peach_page_host_match_lockstep_ack(int32_t ack_id, int32_t frame_index);
void peach_page_host_reset(void);

}  // extern "C"

#endif  // PEACH_CORE_INPUT_PAGE_HOST_RELAY_H_

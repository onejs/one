#include "page_host_relay.h"

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define PEACH_PAGE_HOST_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define PEACH_PAGE_HOST_EXPORT
#endif

namespace peach::input {

PageHostRelay& pageHostRelay() {
  static PageHostRelay instance;
  return instance;
}

void PageHostRelay::setFocusOwner(FocusOwner owner, bool focused) {
  switch (owner) {
    case FocusOwner::kShell:
      if (shell_focused_ != focused) latest_edit_id_ = 0;
      shell_focused_ = focused;
      break;
    case FocusOwner::kGuest:
      if (guest_focused_ != focused) latest_edit_id_ = 0;
      guest_focused_ = focused;
      break;
    case FocusOwner::kTenant:
      if (focused && !tenant_focused_ && guest_focused_) {
        guest_focused_ = false;
        latest_edit_id_ = 0;
      }
      tenant_focused_ = focused;
      break;
    case FocusOwner::kNone:
      shell_focused_ = false;
      guest_focused_ = false;
      tenant_focused_ = false;
      composing_ = false;
      latest_edit_id_ = 0;
      break;
  }
}

FocusOwner PageHostRelay::activeFocusOwner() const {
  if (shell_focused_) return FocusOwner::kShell;
  if (guest_focused_) return FocusOwner::kGuest;
  if (tenant_focused_) return FocusOwner::kTenant;
  return FocusOwner::kNone;
}

bool PageHostRelay::isTextFocused() const {
  return shell_focused_ || guest_focused_ || tenant_focused_;
}

int32_t PageHostRelay::nextEditId() {
  const int32_t id = next_edit_id_++;
  latest_edit_id_ = id;
  return id;
}

bool PageHostRelay::acceptTextInputState(FocusOwner owner, bool focused, int32_t edit_id,
                                         bool composing) {
  setFocusOwner(owner, focused);
  if (owner == FocusOwner::kTenant && (shell_focused_ || guest_focused_)) {
    return false;
  }
  if (focused && latest_edit_id_ > 0 && (edit_id <= 0 || edit_id < latest_edit_id_)) {
    return false;
  }
  if (focused && edit_id > 0) {
    latest_edit_id_ = 0;
  }
  if (edit_id <= 0 || !focused) {
    latest_edit_id_ = 0;
    composing_ = false;
  } else {
    composing_ = composing;
  }
  return true;
}

NormalizedKeyResult PageHostRelay::normalizeKeyEvent(int32_t key_code, KeyTag tag,
                                                     int32_t flags) const {
  NormalizedKeyResult result{};
  if (key_code == 229 || (flags & kKeyFlagComposing) != 0) return result;
  if (tag == kKeyTagProcess || tag == kKeyTagDead || tag == kKeyTagUnidentified) {
    return result;
  }

  const bool meta = (flags & kKeyFlagMeta) != 0;
  const bool ctrl = (flags & kKeyFlagCtrl) != 0;
  const bool shift = (flags & kKeyFlagShift) != 0;
  const bool alt = (flags & kKeyFlagAlt) != 0;
  const bool alt_graph = (flags & kKeyFlagAltGraph) != 0;
  const bool capture_focused = (flags & kKeyFlagCaptureFocused) != 0;
  const bool capture_empty = (flags & kKeyFlagCaptureEmpty) != 0;
  const bool mod = (meta || ctrl) && !alt_graph;

  // Mobile keyboards skip beforeinput for Backspace when the hidden capture input is empty.
  if (tag == kKeyTagBackspace && !meta && !ctrl && !alt && capture_focused && capture_empty) {
    result.action = kKeyActionDeleteBackward;
    result.tag = kKeyTagBackspace;
    return result;
  }

  if (tag == kKeyTagEnter) {
    if (!mod && capture_focused) {
      result.action = kKeyActionInsertLineBreak;
      result.tag = kKeyTagEnter;
      result.shift = shift;
      result.alt = alt;
      return result;
    }
    result.action = kKeyActionKeyboard;
    result.tag = kKeyTagEnter;
    result.mod = mod;
    result.shift = shift;
    result.alt = alt;
    return result;
  }

  if (tag == kKeyTagEscape || tag == kKeyTagTab || tag == kKeyTagArrowLeft ||
      tag == kKeyTagArrowRight || tag == kKeyTagArrowUp || tag == kKeyTagArrowDown ||
      tag == kKeyTagHome || tag == kKeyTagEnd) {
    result.action = kKeyActionKeyboard;
    result.tag = tag;
    result.mod = mod;
    result.shift = shift;
    result.alt = alt;
    return result;
  }

  if (mod && !alt && (tag == kKeyTagA || tag == kKeyTagC || tag == kKeyTagX || tag == kKeyTagV)) {
    result.action = (tag == kKeyTagA) ? kKeyActionSelectAllAndKeyboard : kKeyActionKeyboard;
    result.tag = tag;
    result.mod = true;
    result.shift = shift;
    return result;
  }

  return result;
}

bool PageHostRelay::registerSurface(uint32_t surface_hash, double width, double height,
                                    double dpr, uint64_t root) {
  if (!surface_hash) return false;
  surfaces_.insert_or_assign(surface_hash, VirtualSurfaceEntry{
      width, height, root, dpr > 0.0 ? dpr : 1.0, true});
  return true;
}

uint64_t PageHostRelay::surfaceRoot(uint32_t surface_hash) const {
  const auto it = surfaces_.find(surface_hash);
  return it == surfaces_.end() ? 0 : it->second.root;
}

bool PageHostRelay::unregisterSurface(uint32_t surface_hash) {
  return surfaces_.erase(surface_hash) > 0;
}

bool PageHostRelay::setSurfaceVisible(uint32_t surface_hash, bool visible) {
  const auto it = surfaces_.find(surface_hash);
  if (it == surfaces_.end()) return false;
  const bool changed = it->second.visible != visible;
  it->second.visible = visible;
  return changed;
}

bool PageHostRelay::hasSurface(uint32_t surface_hash) const {
  return surfaces_.find(surface_hash) != surfaces_.end();
}

int32_t PageHostRelay::surfaceCount() const {
  return static_cast<int32_t>(surfaces_.size());
}

AppStateTransition PageHostRelay::applyAppState(bool ios_platform, AppStateCode next_state,
                                                bool focused) {
  AppStateTransition out{};
  if (has_app_state_ && last_app_state_ == next_state && last_app_focused_ == focused) {
    return out;
  }
  out.changed = true;
  out.emit_inactive_first =
      ios_platform && last_app_state_ == kAppStateActive && next_state == kAppStateBackground;
  out.next_state = next_state;
  out.next_focused = focused;
  has_app_state_ = true;
  last_app_state_ = next_state;
  last_app_focused_ = focused;
  return out;
}

bool PageHostRelay::updateDuoFold(const DuoFoldWireState& next, DuoFoldWireState* out_send) {
  const DuoFoldWireState& baseline =
      has_pending_duo_fold_ ? pending_duo_fold_ : last_posted_duo_fold_;
  if ((has_pending_duo_fold_ || has_posted_duo_fold_) && baseline == next) {
    return false;
  }
  pending_duo_fold_ = next;
  has_pending_duo_fold_ = true;
  if (duo_fold_in_flight_) return false;
  duo_fold_in_flight_ = true;
  last_posted_duo_fold_ = pending_duo_fold_;
  has_posted_duo_fold_ = true;
  has_pending_duo_fold_ = false;
  if (out_send) *out_send = last_posted_duo_fold_;
  return true;
}

bool PageHostRelay::ackDuoFold(DuoFoldWireState* out_send) {
  duo_fold_in_flight_ = false;
  if (!has_pending_duo_fold_) return false;
  if (has_posted_duo_fold_ && last_posted_duo_fold_ == pending_duo_fold_) {
    has_pending_duo_fold_ = false;
    return false;
  }
  duo_fold_in_flight_ = true;
  last_posted_duo_fold_ = pending_duo_fold_;
  has_posted_duo_fold_ = true;
  has_pending_duo_fold_ = false;
  if (out_send) *out_send = last_posted_duo_fold_;
  return true;
}

bool PageHostRelay::updateRenderActivity(const RenderActivityState& next) {
  if (render_activity_ == next) return false;
  render_activity_ = next;
  return true;
}

bool PageHostRelay::beginLockstep(double epoch_ms) {
  if (lockstep_active_) return false;
  lockstep_active_ = true;
  lockstep_epoch_ms_ = epoch_ms;
  pending_lockstep_ack_id_ = 0;
  last_lockstep_ack_id_ = 0;
  last_lockstep_frame_index_ = -1;
  return true;
}

void PageHostRelay::endLockstep() {
  lockstep_active_ = false;
  pending_lockstep_ack_id_ = 0;
  last_lockstep_ack_id_ = 0;
  last_lockstep_frame_index_ = -1;
}

int32_t PageHostRelay::nextLockstepAckId() {
  if (!lockstep_active_) return 0;
  pending_lockstep_ack_id_ = next_lockstep_ack_id_++;
  return pending_lockstep_ack_id_;
}

bool PageHostRelay::matchLockstepAck(int32_t ack_id, int32_t frame_index) {
  if (!lockstep_active_ || pending_lockstep_ack_id_ != ack_id || ack_id <= 0) return false;
  pending_lockstep_ack_id_ = 0;
  last_lockstep_ack_id_ = ack_id;
  last_lockstep_frame_index_ = frame_index;
  return true;
}

void PageHostRelay::reset() {
  shell_focused_ = false;
  guest_focused_ = false;
  tenant_focused_ = false;
  composing_ = false;
  next_edit_id_ = 1;
  latest_edit_id_ = 0;
  surfaces_.clear();
  has_app_state_ = false;
  last_app_state_ = kAppStateActive;
  last_app_focused_ = true;
  has_posted_duo_fold_ = false;
  duo_fold_in_flight_ = false;
  has_pending_duo_fold_ = false;
  render_activity_ = {};
  endLockstep();
}

}  // namespace peach::input

extern "C" {

PEACH_PAGE_HOST_EXPORT void peach_page_host_set_focus_owner(int32_t owner, int32_t focused) {
  peach::input::pageHostRelay().setFocusOwner(static_cast<peach::input::FocusOwner>(owner),
                                              focused != 0);
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_active_focus_owner(void) {
  return static_cast<int32_t>(peach::input::pageHostRelay().activeFocusOwner());
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_next_edit_id(void) {
  return peach::input::pageHostRelay().nextEditId();
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_accept_text_state(int32_t owner, int32_t focused,
                                                                 int32_t edit_id,
                                                                 int32_t composing) {
  return peach::input::pageHostRelay().acceptTextInputState(
             static_cast<peach::input::FocusOwner>(owner), focused != 0, edit_id, composing != 0)
             ? 1
             : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_normalize_key(int32_t key_code, int32_t key_tag,
                                                             int32_t flags) {
  const auto r = peach::input::pageHostRelay().normalizeKeyEvent(
      key_code, static_cast<peach::input::KeyTag>(key_tag), flags);
  if (r.action == peach::input::kKeyActionIgnore) return 0;
  return (static_cast<int32_t>(r.tag) & 0xff) | (r.mod ? (1 << 8) : 0) |
         (r.shift ? (1 << 9) : 0) | (r.alt ? (1 << 10) : 0) |
         ((static_cast<int32_t>(r.action) & 0xf) << 12);
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_register_surface(uint32_t surface_hash,
                                                                int32_t width, int32_t height,
                                                                double dpr) {
  return peach::input::pageHostRelay().registerSurface(surface_hash, width, height, dpr) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_unregister_surface(uint32_t surface_hash) {
  return peach::input::pageHostRelay().unregisterSurface(surface_hash) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_set_surface_visible(uint32_t surface_hash,
                                                                   int32_t visible) {
  return peach::input::pageHostRelay().setSurfaceVisible(surface_hash, visible != 0) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_surface_count(void) {
  return peach::input::pageHostRelay().surfaceCount();
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_apply_app_state(int32_t ios_platform,
                                                               int32_t next_state,
                                                               int32_t focused) {
  const auto t = peach::input::pageHostRelay().applyAppState(
      ios_platform != 0, static_cast<peach::input::AppStateCode>(next_state), focused != 0);
  return (t.changed ? 1 : 0) | (t.emit_inactive_first ? 2 : 0);
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_update_duo_fold(double progress, int32_t active,
                                                               int32_t ready, double rest) {
  peach::input::DuoFoldWireState next{progress, active != 0, ready != 0, rest};
  return peach::input::pageHostRelay().updateDuoFold(next, nullptr) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_ack_duo_fold(void) {
  return peach::input::pageHostRelay().ackDuoFold(nullptr) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_update_render_activity(int32_t busy,
                                                                      int32_t animating,
                                                                      uint32_t frame_token) {
  return peach::input::pageHostRelay().updateRenderActivity(
             {busy != 0, animating != 0, frame_token})
             ? 1
             : 0;
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_begin_lockstep(double epoch_ms) {
  return peach::input::pageHostRelay().beginLockstep(epoch_ms) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT void peach_page_host_end_lockstep(void) {
  peach::input::pageHostRelay().endLockstep();
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_next_lockstep_ack(void) {
  return peach::input::pageHostRelay().nextLockstepAckId();
}

PEACH_PAGE_HOST_EXPORT int32_t peach_page_host_match_lockstep_ack(int32_t ack_id,
                                                                  int32_t frame_index) {
  return peach::input::pageHostRelay().matchLockstepAck(ack_id, frame_index) ? 1 : 0;
}

PEACH_PAGE_HOST_EXPORT void peach_page_host_reset(void) {
  peach::input::pageHostRelay().reset();
}

}  // extern "C"

#pragma once

#include "../../native/core/bridge_commit.h"
#include "../../native/core/value_codec.h"
#include "PeachCoreOp.h"

#include <cmath>
#include <optional>
#include <span>
#include <string_view>
#include <type_traits>

// the app's calls into the core, answered once for every native host
// (specs/peach/core-abi/core-calls.md). a host installs one javascript entry
// that hands each call the core answers here and keeps only its platform calls.
namespace peach::core_calls {

using Value = peach::services::Value;

// node and recognizer handles use 53 bits, resources use 32 (peach_core.h)
template<class Handle = peach_node>
inline Handle handleFromNumber(double value) {
  constexpr double limit = std::is_same_v<Handle, peach_resource> ? UINT32_MAX : 9007199254740991.0;
  return value > 0 && value <= limit && value == std::floor(value) ? static_cast<Handle>(value) : 0;
}

// the command kinds also cross jni to PeachMount
struct ScrollCommand {
  enum Kind { To = 0, End = 1, Flash = 2, SeekEnd = 3 };
  peach_node node;
  Kind kind;
  double x = 0, y = 0;
  bool animated = false;
};

inline std::optional<ScrollCommand> scrollCommand(std::string_view op, const auto& number) {
  using Command = ScrollCommand;
  if (op == "scrollTo" || op == "animateScroll")
    return Command{handleFromNumber(number(1)), Command::To, number(2), number(3),
                   op == "animateScroll" || number(4) != 0};
  if (op == "scrollToEnd") {
    // mode 2 follows the end while it moves
    const double mode = number(2);
    return Command{handleFromNumber(number(1)), mode == 2 ? Command::SeekEnd : Command::End,
                   0, 0, mode != 0};
  }
  if (op == "flashScrollIndicators") return Command{handleFromNumber(number(1)), Command::Flash};
  return std::nullopt;
}

// what the core borrows from the host that installed the javascript entry
struct Host {
  void* user = nullptr;
  // calls a javascript function the app handed in (a function value); false when it threw,
  // which the host has reported
  bool (*invoke)(void* user, const Value& function, std::span<const Value> args, Value& result) = nullptr;
  // puts selected text on the platform clipboard
  void (*copy)(void* user, std::string_view text) = nullptr;
  // scroll options and releases a transaction committed, for a platform scroll host
  const ScrollCommitObserver* scrolls = nullptr;
  // runs just before a transaction commits
  void (*beforeCommit)(void* user, peach_txn* txn) = nullptr;
  // a transaction ended: committed, or abandoned when false
  void (*transactionEnded)(void* user, bool committed) = nullptr;
  // registers a font face with the platform text system, for a host that draws text itself; the
  // core then records the family. without it the core's painter takes the face
  bool (*registerFont)(void* user, std::span<const uint8_t> bytes) = nullptr;
  // focus moved, by a focus call or a focus change the core reports
  void (*focusMoved)(void* user) = nullptr;
  // sees each batch an event drain takes before the app does; keeps the events it delivers first
  // and returns their count. the drain refills until the app's buffer is full or the queue is empty
  size_t (*drained)(void* user, peach_event* events, size_t count) = nullptr;
};

// binds a core's calls to its host; detach drops its transactions and held functions
void attach(peach_core* core, const Host& host);
void detach(peach_core* core);
// release the active surface's transaction and focus callback before destroying it
void detachSurface(peach_core* core, peach_surface surface);

struct VideoSnapshot {
  double currentTime;
  double duration;
  double width;
  double height;
  double rate;
  bool paused;
  bool playing;
  bool muted;
  bool loop;
  bool playsInline;
  bool seeking;
  bool ended;
};

void publishVideoState(peach_core* core, peach_node node, const VideoSnapshot& snapshot);
void clearVideoState(peach_core* core, peach_node node);

// whether the core answers `op`; the host answers every other code
bool answers(uint32_t op);
// the op's name, for a host's error text
const char* name(uint32_t op);

// answers one call for `surface`; a failure returns its status with the detail in the core's last
// error. a host with several surfaces calls with `surface` active, since focus is per surface
peach_status call(peach_core* core, peach_surface surface, uint32_t op,
                  std::span<const Value> args, Value& result);

// why the table itself refused the last call; empty when the core refused it
std::string_view refused();

// the open transaction on `surface`, or null
peach_txn* transaction(peach_core* core, peach_surface surface);

}  // namespace peach::core_calls

#pragma once

namespace peach::scroll {

enum class ShellControl {
  scroll, claim, cancel, release, end_drag, momentum_begin, momentum_end, refresh,
};

namespace control_packet {
enum Lane { kKind, kSurface, kGeneration, kPointer, kNode, kPayload };
enum ScrollLane { kTimed = kPayload, kDrive, kPhase, kRefused, kX, kY, kPull, kEdge };
constexpr int kShortSample = 16;
constexpr int kEdgeSample = 26;
}

}

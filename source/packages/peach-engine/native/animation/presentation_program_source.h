#ifndef PEACH_ANIMATION_PRESENTATION_PROGRAM_SOURCE_H_
#define PEACH_ANIMATION_PRESENTATION_PROGRAM_SOURCE_H_

#include "kernel.h"
#include <optional>
#include <span>

namespace peach_animation {
struct PresentationProgramSource {
  std::span<const peach_kernel_ir::Instruction> code;
  std::span<const double> pool;
  std::span<const int32_t> inputSlots;
  std::span<const int32_t> sharedVersionSlots;
  double endEpoch;
  // clock followed by the values used in the latest coherent evaluation
  std::span<const double> sampledInputs;
};

// borrows a matching live program until it retires. sampledInputs is empty before a valid
// sample or after an incoherent read and changes when the same program samples again.
std::optional<PresentationProgramSource> presentationProgramSource(int id, double serial);
}
#endif

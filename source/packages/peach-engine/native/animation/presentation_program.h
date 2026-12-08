#ifndef PEACH_ANIMATION_PRESENTATION_PROGRAM_H_
#define PEACH_ANIMATION_PRESENTATION_PROGRAM_H_

#include "kernel.h"
#include <cstdint>
#include <span>

namespace peach_animation {
int sampleRetainedPresentation(int owner, int programOwner, std::span<const int> viewKeys, double epoch);

int installExpressionProgram(const std::vector<peach_kernel_ir::Instruction>& code,
                             const std::vector<double>& pool, double end,
                             const int32_t* bindings, const double* watchedValues,
                             bool presentationClock = false);
int checkPresentationPrograms(double transitionMs, double presentationMs);
uintptr_t stepPresentationAnimations(double epochMs, int stepDrives, double presentationMs);
}
#endif

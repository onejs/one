#ifndef PEACH_CONTROLLERS_GLASS_MORPH_H_
#define PEACH_CONTROLLERS_GLASS_MORPH_H_

#include <vector>

namespace peach_glass_morph_frame {
constexpr int kHeader = 9, kRole = 15, kFrame = 18;
constexpr double kReferenceSpringResponse = 0.5;
constexpr double kPersistentRoleMs = 1100;
void retire(int slot);
bool hasAny();
bool hasContainer(int slot);
bool hasAnyActive(double now);
void activeSlots(double now, std::vector<int>& out);
void sample(const double* input, int count, double* output);
}

#endif
